"""Exercise the Atlas lineage in a running Spore instance using an isolated Segeld slot."""
import argparse
from e2e import checkpoint, probe_option
from contextlib import ExitStack
from dataclasses import dataclass
from enum import IntEnum
from pathlib import Path
import shutil
import subprocess
import time

from PIL import Image, ImageChops

from atlas_replay import check_surface, prepare_replay
from atlas_trace import AtlasTrace
from atlas_water import set_water
from core_campaign_e2e import ATLAS, KIT, PROFILE, ROOT, Run, profile_lock, running, substitute, wait


class Stage(IntEnum):
    CELL = 0
    CREATURE = 1
    TRIBE = 2
    CIVILIZATION = 3
    SPACE = 4


@dataclass
class Frame:
    planet: int
    playing: int
    ocean: int
    sow: int
    terraform: int
    count: int
    stage: int
    temperature: float
    air: float
    water: float
    plants: int
    rendered: int
    camera: int
    herd: int
    nest_members: int
    native_visible: int
    water_coverage: float
    branch_visible: int


@dataclass(frozen=True)
class WatchedLineage:
    planet: int
    founder: int
    herd: int
    species: int
    group: int
    stage: int
    count: int

    @property
    def identity(self):
        return self.planet, self.founder, self.herd, self.species, self.group


def inventory_page_text(image):
    # Glyphs are bright while the translucent panel and orbit behind them can change.
    gray = image.convert("L")
    boxes = [(260, y, 465, y + 12) for y in (155, 197, 239, 281, 323, 365)]
    boxes.append((350, 417, 385, 436))  # Page counter in the normalized 960 x 540 capture.
    return [set(i for i, value in enumerate(gray.crop(box).tobytes()) if value > 150) for box in boxes]


def same_inventory_text(first, second):
    return bool(first) and len(first & second) >= .9 * len(first | second)


class LineageRun(Run):
    def frame(self):
        state = ATLAS / "lineage-state.tsv"
        if state.exists():
            rows = state.read_text().splitlines()
            for row in reversed(rows[-2:]):
                values = row.split()
                if len(values) == len(Frame.__annotations__):
                    return Frame(*(kind(value) for kind, value in zip(Frame.__annotations__.values(), values)))
        return None

    def await_frame(self, label, condition, timeout=30):
        def match():
            self.canvas.check_target()
            current = self.frame()
            return current if current and condition(current) else None
        return wait(label, match, timeout)

    def hud(self, x, y):
        self.click(x, y, atlas_hud=True)

    def event(self, name, action, timeout=40, *, expect_submerged=False):
        trace = AtlasTrace(ATLAS / "galaxy-atlas.tsv")
        action()
        self.wait_event(name, trace, timeout, expect_submerged=expect_submerged)
        return trace

    def wait_event(self, name, trace, timeout=40, *, expect_submerged=False):
        def observed():
            self.canvas.check_target()
            events = trace.events()
            if "atlas-population-view-unavailable" in events and not expect_submerged:
                raise AssertionError(f"Surface initialization failed: {events[-5:]}")
            return name in events
        wait(name, observed, timeout)
        print(name, flush=True)

    def play(self, enabled, *, on_map=False):
        f = self.frame()
        if bool(f.playing) != enabled:
            x, y = (40, 640) if on_map else (916, 200) if f.ocean else (1015, 437)
            self.hud(x, y)
            self.await_frame("time control", lambda frame: bool(frame.playing) == enabled)

    def select_neighbor(self, x):
        before = self.await_frame("current planet", lambda f: f.planet).planet
        self.event("atlas-world-selected", lambda: self.hud(x, 118))
        return self.await_frame("neighbor selected", lambda f: f.planet and f.planet != before)

    def capture_stage(self, target, stage, name):
        request = ATLAS / "lineage-hud.request"
        with request.open("x", encoding="ascii") as stream:
            stream.write(f"{target} {stage.value}")
        wait("render the selected planet and stage in the HUD", lambda: not request.exists())
        with Image.open(ATLAS / "lineage-hud.bmp") as frame:
            frame.save(self.output / name)

    def prepare_world(self):
        self.event("atlas-planet-editor-open", lambda: self.hud(935, 592))
        self.event("atlas-planet-created", lambda: self.hud(1093, 580))
        frame = self.await_frame("empty created planet", lambda f: f.sow and f.count == 0)
        self.hud(1015, 518)
        self.await_frame("terraform panel", lambda f: f.terraform)
        for attr, y, low, high in (("temperature", 177, .25, .34), ("air", 232, .56, .76),
                                  ("water", 287, .4, .65)):
            for _ in range(12):
                before = getattr(self.frame(), attr)
                if low <= before <= high:
                    break
                self.hud(1140 if before < low else 888, y)
                self.await_frame(attr, lambda f: abs(getattr(f, attr) - before) > .01)
            else:
                raise AssertionError(f"Terraforming failed for {attr}")
        self.hud(1015, 518)
        self.await_frame("return to orbital controls", lambda f: f.sow)
        return frame.planet

    def visible_descendants(self, label):
        request = ATLAS / "lineage-layer.request"

        def check_pixels():
            request.touch(exist_ok=False)
            wait("paired captures around the colony draw call", lambda: not request.exists(), 8)
            with Image.open(ATLAS / "lineage-before.bmp") as before, Image.open(ATLAS / "lineage-after.bmp") as after:
                # Both images come from the same frame. Ignore the area behind the HUD.
                region = (0, 0, int(after.width * .68), after.height)
                difference = ImageChops.difference(before.convert("RGB"), after.convert("RGB")).crop(region)
                changed = difference.convert("L").point(lambda level: 255 if level >= 8 else 0)
                if changed.histogram()[255] < 64:
                    return False
                difference.save(self.output / f"{label}-models.png")
                return True

        wait("visible pixels from land descendants", check_pixels, 20)
        self.shot().save(self.output / f"{label}.png")

    def wait_editor(self, filename="emergence-editor.png"):
        def editor_ready():
            im = self.shot()
            r, g, b = im.getpixel((949, 532))
            return g > 110 and g > r * 1.4 and g > b * 1.25
        wait("native editor save control", editor_ready, 35)
        self.shot().save(self.output / filename)

    def edit_descendant(self, name="Atlas Shore", filename="emergence-edited.png"):
        # Paint the land appearance and save a named copy through the native editor.
        self.click(510, 15)
        time.sleep(.8)
        self.click(620, 93)
        time.sleep(1)
        self.click(480, 528)
        time.sleep(.4)
        for ch in name:
            self.canvas.u.PostMessageW(self.canvas.hwnd, 0x102, ord(ch), 1)
        self.click(555, 528)
        time.sleep(.6)
        self.shot().save(self.output / filename)
        self.click(949, 532)

    def check_surface_editor(self, target, herd):
        self.event("atlas-planet-inventory-open", lambda: self.hud(1000, 628))
        self.hud(613, 120)  # The checkpoint's land lineage is the first species row.

        def discard():
            self.click(932, 532)
            time.sleep(.5)
            self.click(592, 302)

        def save():
            self.edit_descendant("Atlas Shore Revisited", "surface-editor-edited.png")

        for label, finish, result in (
            ("cancel", discard, "atlas-editor-return-no-new-creature"),
            ("save", save, "atlas-emergence-appearance-saved"),
        ):
            self.event("atlas-editor-open", lambda: self.hud(855, 212))
            self.wait_editor(f"surface-editor-{label}.png")
            self.event(result, finish, 90)
            request = ATLAS / "lineage-surface.request"
            request.touch(exist_ok=False)
            wait("surface probe writes a fresh snapshot after " + label, lambda: not request.exists())
            self.await_frame("fresh surface state and same herd after " + label, lambda f:
                             f.planet == target and f.herd == herd and
                             f.rendered == Stage.CREATURE)
            self.shot().save(self.output / f"surface-return-{label}.png")
            if label == "cancel":
                checkpoint("surface.cancel")
            else:
                checkpoint("surface.save")

    def delayed_landing(self):
        # Only the test DLL reads these flags. The native landing and all UI remain active.
        hold = ATLAS / "lineage-hold-terrain.flag"
        flat = ATLAS / "lineage-flat-heights.flag"
        hold.touch(exist_ok=False)
        try:
            flat.touch(exist_ok=False)
            try:
                self.event("atlas-native-terrain-missing", lambda: self.hud(935, 476), 50)
                self.event("atlas-native-height-samples-pending", hold.unlink)
            finally:
                flat.unlink()
        finally:
            hold.unlink(missing_ok=True)
        self.await_frame("land models appear when the terrain becomes ready",
                         lambda f: f.rendered == Stage.CREATURE)

    def replay_landings(self, planet, repeats, home):
        trace = self.start(trace_path=ATLAS / "galaxy-atlas.tsv")

        def resumed():
            state = self.state()
            # A different Space slot may have no Atlas campaign to resume.
            if state[5] and state[5] != str(home):
                raise AssertionError(f"Loaded home {state[5]}, expected {home}. Check the replay slot position.")
            # The mode can be active even when readCampaign refused the save.
            events = trace.events()
            if "atlas-load-failed" in events:
                raise AssertionError(f"atlas-load-failed for home {home}. Check galaxy-stage-{home}.sav "
                                     "in the replay copy and restore a complete campaign.")
            return state if state[4] == "1" and state[5] and "atlas-available" in events else None

        state = wait(f"Atlas campaign for home {home}. Check the replay save and slot position", resumed)
        if state[0] == "map":
            self.wait_event("atlas-universe-open", trace)
            self.play(False, on_map=True)
            self.event("atlas-galaxy-entered", lambda: self.hud(525, 640))
            destination = ATLAS / "lineage-replay-system.request"
            destination.write_text(str(planet), encoding="ascii")
            wait("select the checkpoint planet's star", lambda: not destination.exists())
            self.event("atlas-system-entered", lambda: self.hud(525, 640))
        self.await_frame("selected world", lambda f: f.planet)
        self.play(False)
        if self.state()[0] == "other":
            self.event("atlas-stock-surface-orbit-restored", lambda: self.hud(1093, 476))
        seen = set()
        while self.frame().planet != planet:
            before = self.frame().planet
            if before in seen:
                raise AssertionError("Replay planet missing from the current system")
            seen.add(before)
            self.select_neighbor(1146)
        initial = self.frame()
        if initial.stage != Stage.CREATURE or initial.count <= 0 or initial.herd < 0:
            raise AssertionError(f"Replay needs living land descendants: {initial}")
        for attempt in range(1 + repeats):
            started = time.monotonic()
            self.canvas.deadline = started + 180
            if attempt:
                self.delayed_landing()
            elif self.state()[0] == "system":
                if self.expect_submerged:
                    flooded = "Суша не найдена. В терраформировании уменьши воду, чтобы обнажить берег."
                    self.event("atlas-stock-landing-arrived", lambda: self.hud(935, 476))
                    self.await_frame("terrain and population ready", lambda f: f.rendered == Stage.CREATURE and f.water_coverage >= 0)
                    self.hud(1015, 518)
                    self.await_frame("open water control", lambda f: f.terraform)
                    flood_trace = set_water(self, 1.)
                    if flood_trace is None:
                        raise AssertionError("Flooding requires an initially exposed coast")
                    self.await_frame("submerged habitat", lambda f: f.rendered < 0 and f.herd == initial.herd)
                    self.wait_event(flooded, flood_trace, expect_submerged=True)
                    self.shot().save(self.output / "submerged.png")
                    set_water(self, .1)
                    self.await_frame("descendants on exposed land", lambda f: f.rendered == Stage.CREATURE)
                    self.shot().save(self.output / "water-10.png")
                    set_water(self, .9)
                    self.shot().save(self.output / "water-90.png")
                    checkpoint("flood.recovery")
                    set_water(self, .1)
                    self.hud(1015, 518)
                else:
                    self.event("atlas-stock-landing-arrived", lambda: self.hud(935, 476))
            landed = self.await_frame("herd rendered", lambda f: f.rendered == Stage.CREATURE)
            native_required = self.require_native_herd or landed.nest_members > 0
            if native_required:
                self.await_frame("living members at the lineage nest", lambda f: f.nest_members > 0)
            self.hud(935, 476)
            focus = self.await_frame("focused herd", lambda f: f.planet == planet and
                                    f.herd == initial.herd and (f.native_visible or
                                    (not native_required and f.rendered == Stage.CREATURE and f.camera and f.branch_visible)))
            if focus.native_visible:
                self.shot().save(self.output / f"landing-{attempt + 1}.png")
            else:
                self.visible_descendants(f"landing-{attempt + 1}")
            self.event("atlas-stock-surface-orbit-restored", lambda: self.hud(1093, 476))

            print(f"Landing {attempt + 1} completed in {time.monotonic() - started:.1f}s (PID {self.canvas.pid})", flush=True)

        checkpoint("landing.repeat")

    def resume_emergence(self, target, *, inventory_return=False, surface_editor=False):
        trace = AtlasTrace(ATLAS / "galaxy-atlas.tsv")
        self.start()
        self.until("saved Atlas campaign", lambda state: state[4] == "1")
        self.wait_event("atlas-universe-open", trace)
        self.event("atlas-galaxy-entered", lambda: self.hud(525, 640))
        self.event("atlas-system-entered", lambda: self.hud(525, 640))
        self.await_frame("system ready", lambda f: f.planet)
        self.play(False)
        seen = set()
        while self.frame().planet != target:
            current = self.frame().planet
            if current in seen:
                raise AssertionError("Checkpoint planet missing")
            seen.add(current)
            self.select_neighbor(1146)
        self.await_frame("living cell checkpoint", lambda f: f.stage == Stage.CELL and f.count > 0 and f.plants > 0)
        if inventory_return:
            self.check_inventory_return(target)
        else:
            self.observe_emergence(target, surface_editor=surface_editor)

    def check_inventory_return(self, target):
        self.event("atlas-planet-inventory-open", lambda: self.hud(1000, 628))
        self.hud(613, 120)  # Species tab.
        time.sleep(.7)
        first = inventory_page_text(self.shot())
        if not all(first):
            raise AssertionError("The checkpoint needs six named species and multiple pages")

        self.hud(825, 538)
        def second_page():
            frame = self.shot()
            text = inventory_page_text(frame)
            if all(text) and all(not same_inventory_text(a, b) for a, b in zip(first, text)):
                frame.save(self.output / "inventory-page-two.png")
                return text
        second = wait("six different species and a different page counter", second_page)

        trace = self.event("atlas-flora-editor-open", lambda: self.hud(855, 212))
        self.wait_event("atlas-editor-original-name-restored", trace)
        # Spore can change focus when entering a native editor.
        if not self.focus():
            raise RuntimeError("Cannot focus the verified plant editor window")
        self.wait_editor()
        def discard_plant():
            self.click(932, 532)
            time.sleep(.6)
            self.click(592, 302)
        self.event("atlas-flora-editor-return-no-copy", discard_plant)
        self.await_frame("return to the same inventory planet", lambda f: f.planet == target)

        def page_matches(expected, filename):
            frame = self.shot()
            if all(same_inventory_text(a, b) for a, b in zip(expected, inventory_page_text(frame))):
                frame.save(self.output / filename)
                return True
            return False
        wait("same six species and page after cancellation",
             lambda: page_matches(second, "inventory-restored.png"))

        checkpoint("inventory.return")
        self.hud(695, 120)  # Journal tab.
        wait("journal replaces species rows", lambda: all(
            not same_inventory_text(a, b) for a, b in zip(second[:-1], inventory_page_text(self.shot())[:-1])))
        self.hud(613, 120)
        wait("species tab starts again on its first page",
             lambda: page_matches(first, "inventory-tab-reset.png"))
        checkpoint("inventory.reset")
        print(f"Inventory restored on planet {target} after cancelling the plant editor", flush=True)

    def run(self, prepare=False):
        self.start()
        self.until("fixture enters Space", lambda row: row[0] == "map")
        self.event("atlas-universe-open", lambda: self.command("atlas"))
        self.event("atlas-galaxy-entered", lambda: self.hud(525, 640))
        self.event("atlas-system-entered", lambda: self.hud(525, 640))
        self.await_frame("system controls", lambda f: f.planet)
        self.play(False)
        target = self.prepare_world()
        self.event("atlas-cell-seeded", lambda: self.hud(935, 550))
        self.await_frame("automatic ocean preview", lambda f: f.planet == target and f.ocean)
        self.event("atlas-orbit-restored", lambda: self.hud(1100, 201))
        self.hud(1015, 518)
        self.await_frame("open ecological tools", lambda f: f.terraform)
        self.event("atlas-staff-of-life-t3", lambda: self.hud(935, 550), 100)
        self.await_frame("living food web", lambda f: f.planet == target and f.plants > 0)
        self.event("atlas-stock-surface-orbit-restored", lambda: self.hud(1093, 476))
        self.await_frame("orbital controls restored after liftoff", lambda f: f.planet == target and f.sow and not f.terraform)
        if prepare:
            self.event("atlas-manual-save", lambda: self.hud(1093, 592))
            self.stop()
            (self.output / "emergence-planet.txt").write_text(str(target), encoding="ascii")
            return
        self.observe_emergence(target, full=True)

    def observe_emergence(self, target, full=False, *, surface_editor=False):
        self.event("atlas-cells-open", lambda: self.hud(935, 476))
        self.await_frame("cells rendered", lambda f: f.planet == target and f.ocean and
                         f.rendered == Stage.CELL and f.count > 0)
        self.shot().save(self.output / "01-ocean.png")
        self.event("atlas-editor-open", lambda: self.play(True), 150)
        self.wait_editor()
        if self.keep_default:
            def keep_appearance():
                self.click(932, 532)
                time.sleep(.5)
                self.click(592, 302)
            self.event("atlas-editor-return-no-new-creature", keep_appearance)
            checkpoint("editor.cancel")
        else:
            self.event("atlas-emergence-appearance-saved", self.edit_descendant, 90)
            checkpoint("editor.save")
        def living_herd(f):
            return f.planet == target and f.count > 0 and f.herd >= 0 and f.rendered == Stage.CREATURE
        if self.state()[0] == "system" and not living_herd(self.frame()):
            self.event("atlas-stock-landing-arrived", lambda: self.hud(935, 476))
        first = self.await_frame("descendants rendered on land", living_herd, 55)
        self.play(False)
        self.await_frame("native nest occupied by the player's descendants",
                         lambda f: f.planet == target and f.nest_members > 0)
        if surface_editor:
            self.check_surface_editor(target, first.herd)
            return
        self.hud(935, 476)
        self.await_frame("native camera can pick a living member of this herd",
                         lambda f: f.planet == target and f.herd == first.herd and f.native_visible)
        self.shot().save(self.output / "02-creatures-and-nest.png")
        if not full:
            return
        self.event("atlas-stock-surface-orbit-restored", lambda: self.hud(1093, 476))
        self.event("atlas-stock-landing-arrived", lambda: self.hud(935, 476))
        self.await_frame("same herd after second landing", lambda f: living_herd(f) and f.herd == first.herd)
        checkpoint("herd.reentry")
        self.shot().save(self.output / "03-second-landing.png")
        self.event("atlas-stock-surface-orbit-restored", lambda: self.hud(1093, 476))
        # Observe development from a neighboring planet. Opening the creature
        # editor on later transitions is optional when its world is not selected.
        home = self.state()[5]
        (ATLAS / "lineage-watch.request").write_text(str(target), encoding="ascii")
        def watched():
            self.canvas.check_target()
            path = ATLAS / "lineage-watched.tsv"
            if path.exists():
                rows = path.read_bytes().split(b"\n")
                if len(rows) >= 2:
                    values = rows[-2].split()
                    if len(values) == len(WatchedLineage.__annotations__):
                        return WatchedLineage(*map(int, values))
            return None
        initial = wait("record the founder, herd slot and species", watched)
        identity = initial.identity
        if initial.planet != target or not initial.founder or initial.herd != first.herd or not initial.species:
            raise AssertionError(f"Missing lineage identity: {initial}")

        def reached(stage):
            current = watched()
            if current is None:
                return False
            if current.identity != identity or not current.count:
                raise AssertionError(f"Lineage changed before {stage.name}: {current}")
            return current.stage == stage

        for stage in (Stage.TRIBE, Stage.CIVILIZATION, Stage.SPACE):
            self.select_neighbor(1146)
            self.play(True)
            wait(stage.name, lambda: reached(stage), 300)
            self.play(False)
            self.select_neighbor(890)
            self.await_frame(stage.name + " in planet overview", lambda f: f.planet == target and
                             f.herd == first.herd and f.stage == stage and f.count > 0)
            self.capture_stage(target, stage, f"{stage.name.lower()}.png")
            print(f"{stage.name}: {watched()}", flush=True)
        self.event("atlas-manual-save", lambda: self.hud(1093, 592))
        self.stop()
        shutil.move(ATLAS / "lineage-watched.tsv", self.output / "lineage-before-reload.tsv")
        shutil.move(ATLAS / "lineage-state.tsv", self.output / "frames-before-reload.tsv")
        trace = AtlasTrace(ATLAS / "galaxy-atlas.tsv")
        self.start()
        self.until("reloaded same campaign in Atlas", lambda state: state[4] == "1" and state[5] == home)
        self.wait_event("atlas-universe-open", trace)
        self.event("atlas-galaxy-entered", lambda: self.hud(525, 640))
        self.event("atlas-system-entered", lambda: self.hud(525, 640))
        self.await_frame("reloaded solar system with planet controls", lambda f: f.planet)
        self.play(False)
        seen = set()
        while (f := self.frame()).planet != target:
            if f.planet in seen:
                raise AssertionError("Saved planet missing after reload")
            seen.add(f.planet)
            self.select_neighbor(1146)
        self.await_frame("same spacefaring herd after reload", lambda f: f.stage == Stage.SPACE and
                         f.herd == first.herd and f.count > 0)
        wait("founder, herd and appearance after process restart", lambda: reached(Stage.SPACE))
        checkpoint("lineage.reload")
        self.capture_stage(target, Stage.SPACE, "space-reloaded.png")
        print(f"SPACE after restart: {watched()}", flush=True)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    probe_option(cli)
    modes = cli.add_mutually_exclusive_group()
    modes.add_argument("--prepare-emergence", action="store_true", help="Archive the orbit just before emergence")
    modes.add_argument("--from-emergence", type=Path, metavar="RUN", help="Replay through the occupied nest")
    modes.add_argument("--surface-fixture", type=Path,
                     help="Replay an offline copy containing Spore and SporeLivingPlanet")
    cli.add_argument("--planet", type=int, help="Atlas planet ID in the replay system (1..4294967295)")
    cli.add_argument("--expect-submerged", action="store_true",
                     help="Flood the coast, measure ocean coverage at 10%% and 90%%, and expose land again")
    cli.add_argument("--require-native-herd", action="store_true",
                     help="Require a visible living member of the seeded native herd on every surface replay landing")
    cli.add_argument("--repeat-landings", type=int, default=1, metavar="N",
                     help="Repeat the delayed landing from orbit N times in the same game process")
    cli.add_argument("--keep-default-appearance", action="store_true",
                     help="Exercise emergence by leaving the default appearance in the editor")
    cli.add_argument("--inventory-return", action="store_true",
                     help="Check the second species page and plant editor cancellation at an emergence checkpoint")
    cli.add_argument("--surface-editor", action="store_true",
                     help="After emergence, reopen the land lineage from the surface and cancel, then save")
    args = cli.parse_args()
    if not __debug__:
        cli.error("Run with Python assertions enabled")
    if args.inventory_return and (not args.from_emergence or args.keep_default_appearance):
        cli.error("--inventory-return requires --from-emergence and its own editor scenario")
    if args.surface_editor and (not args.from_emergence or args.inventory_return or args.keep_default_appearance):
        cli.error("--surface-editor requires --from-emergence and its own editor scenario")
    target = None
    if args.from_emergence:
        marker = args.from_emergence / "emergence-planet.txt"
        if not marker.is_file() or not marker.read_text(encoding="ascii").strip().isdecimal():
            cli.error("Missing emergence checkpoint planet")
        target = int(marker.read_text(encoding="ascii"))
    if args.prepare_emergence and args.keep_default_appearance:
        cli.error("--keep-default-appearance requires an editor run")
    if args.repeat_landings < 1 or (args.repeat_landings != 1 and not args.surface_fixture):
        cli.error("--repeat-landings requires a surface fixture and a positive count")
    if args.keep_default_appearance and args.surface_fixture:
        cli.error("--keep-default-appearance applies to the full lineage run")
    if args.require_native_herd and not args.surface_fixture:
        cli.error("--require-native-herd requires a surface replay")
    if args.expect_submerged and not args.surface_fixture:
        cli.error("--expect-submerged requires a surface replay")
    if bool(args.surface_fixture) != (args.planet is not None):
        cli.error("--surface-fixture and --planet are required together")
    replay = args.surface_fixture or args.from_emergence
    fixture = replay.resolve() if replay else ROOT / "tests/fixtures/segeld"
    atlas_source = fixture / "SporeLivingPlanet" if replay else None
    if atlas_source == ATLAS:
        cli.error(f"Use an offline copy of the Atlas instead of {atlas_source}.")
    if args.surface_fixture:
        try:
            home = check_surface(fixture, args.planet)
        except (OSError, ValueError) as error:
            cli.error(str(error))
    elif not (fixture / "Spore/Games/Game0").is_dir():
        cli.error(f"Missing {fixture / 'Spore/Games/Game0'}. Copy the saved game including its .spo file.")
    elif atlas_source and not atlas_source.is_dir():
        cli.error(f"Missing {atlas_source}. Copy the Atlas campaign from this slot.")
    if running():
        cli.error("Close Spore before running the isolated slot")
    if not args.built_probe:
        subprocess.run(["cmd", "/c", "build.cmd", "core-e2e"], cwd=ROOT, check=True)
    output = ROOT / "build/lineage-e2e" / time.strftime("%Y%m%d-%H%M%S")
    output.mkdir(parents=True)
    (output / "creations").mkdir()
    run = LineageRun(output, fixture)
    run.keep_default = args.keep_default_appearance
    run.expect_submerged = args.expect_submerged
    run.require_native_herd = args.require_native_herd
    with ExitStack() as stack:
        stack.enter_context(profile_lock())
        for path, source in ((PROFILE, fixture / "Spore"), (ATLAS, atlas_source),
                             (KIT / "mLibs/LivingPlanet.dll", args.built_probe or ROOT / "build/LivingPlanet-core-e2e.dll")):
            stack.enter_context(substitute(path, source, output / path.name, launch_stopped=run.launch_stopped))
        if replay:
            prepare_replay(ATLAS)
        (ATLAS / "e2e.flag").touch()
        try:
            if args.surface_fixture:
                run.replay_landings(args.planet, args.repeat_landings, home)
            elif args.from_emergence:
                run.resume_emergence(target, inventory_return=args.inventory_return, surface_editor=args.surface_editor)
            else:
                run.run(args.prepare_emergence)
        except Exception:
            if run.canvas and running():
                try:
                    run.shot().save(output / "failure.png")
                except (OSError, RuntimeError, TimeoutError) as error:
                    print(f"Failure screenshot unavailable: {error}")
            raise
        finally:
            run.stop()


if __name__ == "__main__":
    main()
    checkpoint("driver.complete")
