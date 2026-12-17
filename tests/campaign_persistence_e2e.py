"""Check created orbits after restart or two Universe slots in the same Spore process."""
import argparse
from contextlib import ExitStack
from dataclasses import dataclass
import os
from pathlib import Path
import shutil
import subprocess
import time

from atlas_trace import AtlasTrace
from campaign_orbit import climate_matches, read_orbit, require_climate, require_hud_climate, require_restored_orbit
from core_campaign_e2e import ATLAS, KIT, PROFILE, ROOT, profile_lock, require_external_archive, substitute
from wheel_campaign_e2e import WheelRun

CLIMATE_CONTROLS = (("temperature", 177), ("atmosphere", 232), ("water", 287))


@dataclass(frozen=True)
class Slot:
    point: tuple
    home: int
    planet: int

    @classmethod
    def from_fields(cls, fields):
        x, y, home, planet = fields
        if not (0 <= x < 960 and 0 <= y < 540 and 0 < home <= 0xFFFFFFFF and 0 < planet <= 0xFFFFFFFF):
            raise ValueError("Slot needs X Y in the normalized 960×540 frame and positive 32-bit HOME PLANET IDs")
        return cls((x, y), home, planet)


class CampaignRun(WheelRun):
    def __init__(self, output, fixture):
        super().__init__(output, fixture)
        self.orbit_log = ATLAS / "campaign-orbit.tsv"
        self.launch_log = ATLAS / "native-solar-launch.tsv"

    def hud(self, x, y):
        self.click(x, y, atlas_hud=True)

    def event(self, expected, action=None, *, trace=None, related=None, timeout=45):
        if trace is None:
            trace = AtlasTrace(self.atlas_log)
        if action is not None:
            action()

        def completed():
            self.canvas.check_target()
            events = trace.events()
            failures = events if related is None else [*events, *related.events()]
            for failed in ("atlas-load-failed", "atlas-save-failed", "atlas-created-planet-restore-failed",
                           "atlas-stage-exit-interrupted", "native-return-left-to-player"):
                if failed in failures:
                    raise RuntimeError(f"Waiting for {expected}: {failed}")
            return expected in events

        self.until_step(expected, completed, timeout)
        return trace

    def frame(self, label, condition, *, after=0):
        def received():
            self.canvas.check_target()
            frame = read_orbit(self.orbit_log, after=after)
            return frame if frame and frame.pid == self.canvas.pid and condition(frame) else None

        try:
            return self.until_step(label, received)
        except TimeoutError as error:
            raise TimeoutError(f"{label}; last observed orbit: {read_orbit(self.orbit_log)}") from error

    def enter_first_system(self):
        self.event("atlas-galaxy-entered", lambda: self.hud(1093, 476))
        self.event("atlas-system-entered", lambda: self.hud(1093, 476))

    def select_planet(self, home, planet):
        start = self.frame(f"slot {home} orbit controls", lambda frame: frame.home == home)
        if planet not in start.choices:
            raise AssertionError(f"Slot {home}, system {start.system}: expected planet {planet} "
                                 f"in map choices, got {start.choices}")
        current = start
        for _ in start.choices:
            if current.planet == planet:
                return current
            previous = current.planet
            self.event("atlas-world-selected", lambda: self.hud(1146, 118))
            current = self.frame(f"slot {home}, planet after {previous}",
                                 lambda frame: frame.home == home and frame.system == start.system
                                 and frame.planet != previous)
        raise AssertionError(f"Slot {home}, system {start.system}: could not open card for planet {planet}; "
                             f"started at {start.planet}, choices {start.choices}")

    def create_planet(self, current):
        self.event("atlas-planet-editor-open", lambda: self.hud(935, 592))
        self.event("atlas-planet-created", lambda: self.hud(1093, 580))
        return self.frame("new created planet card",
                          lambda frame: frame.home == current.home and frame.system == current.system
                          and frame.planet not in current.choices)

    def terraform(self, current, controls):
        def same_planet(frame):
            return (frame.home, frame.system, frame.planet) == (current.home, current.system, current.planet)

        self.hud(1015, 518)
        self.frame(f"slot {current.home}, planet {current.planet} terraform controls",
                   lambda f: same_planet(f) and f.terraforming)
        expected = list(current.climate)
        for index in controls:
            name, y = CLIMATE_CONTROLS[index]
            raise_score = expected[index] <= 0.8
            expected[index] += 0.1 if raise_score else -0.1
            self.event("atlas-terraformed", lambda: self.hud(1140 if raise_score else 888, y))
            self.frame(f"slot {current.home}, planet {current.planet}: {name} should become {expected[index]:.4f}",
                       lambda f: same_planet(f) and climate_matches(expected, f.climate))
        self.hud(1015, 518)
        return self.frame(f"slot {current.home}, planet {current.planet} card after terraforming",
                          lambda f: same_planet(f) and not f.terraforming and climate_matches(expected, f.climate))

    def terraform_card(self, current, *, enabled):
        offset = self.orbit_log.stat().st_size
        self.hud(1015, 518)
        return self.frame(f"slot {current.home}, planet {current.planet} terraform card {'open' if enabled else 'closed'}",
                          lambda f: (f.home, f.system, f.planet) == (current.home, current.system, current.planet)
                          and f.terraforming == enabled, after=offset)

    def save(self, home):
        self.event("atlas-manual-save", lambda: self.hud(1093, 592))
        if not (ATLAS / f"galaxy-stage-{home}.sav").is_file():
            raise AssertionError(f"Slot {home}: manual save did not leave a campaign file")

    def return_to_gallery(self, home):
        self.event("atlas-menu-open", lambda: self.hud(1097, 41))
        self.event("native-return-complete", lambda: self.hud(600, 339),
                   trace=AtlasTrace(self.launch_log), related=AtlasTrace(self.atlas_log), timeout=90)
        self.until_step(f"slot {home} returns to the galaxy menu", lambda: self.gallery() == ["gallery"], 90)

    def run_created_orbit(self):
        trace = AtlasTrace(self.atlas_log)
        self.start()
        self.until("Segeld Space fixture", lambda row: row[0] == "map" and row[5].isdecimal())
        home = int(self.state()[5])
        self.command("atlas")
        self.event("atlas-universe-open", trace=trace)
        self.enter_first_system()
        initial = self.frame("Segeld first system", lambda frame: frame.home == home)
        first = self.create_planet(initial)
        second = self.create_planet(first)
        if second.orbit is None or second.orbit[0] <= 0:
            raise AssertionError(f"Slot {home}, planet {second.planet}: invalid created orbit {second.orbit}")
        changed = self.terraform(second, range(len(CLIMATE_CONTROLS)))

        victim = self.select_planet(home, first.planet)
        self.hud(1015, 518)
        self.frame(f"terraform controls for planet {victim.planet}",
                   lambda f: f.home == home and f.planet == victim.planet and f.terraforming)
        self.hud(1093, 550)
        self.event("atlas-planet-destroyed", lambda: self.hud(600, 281))
        self.frame(f"slot {home}: destroyed planet {first.planet} removed from the map",
                   lambda f: f.home == home and f.system == first.system and first.planet not in f.choices
                   and first.planet not in f.visible)
        survivor = self.select_planet(home, second.planet)
        saved = self.terraform_card(survivor, enabled=True)
        require_climate("Campaign climate before save", saved, changed.climate)
        require_hud_climate("Planet card before save", saved, changed.climate)
        self.shot().save(self.output / "survivor-before-exit.png")
        self.terraform_card(saved, enabled=False)
        self.save(home)
        self.return_to_gallery(home)
        self.stop()
        self.orbit_log.rename(self.output / "campaign-orbit-before-restart.tsv")
        self.gallery_log.rename(self.output / "gallery-before-restart.log")

        trace = AtlasTrace(self.atlas_log)
        self.start()
        self.event("atlas-available", trace=trace, timeout=90)
        self.event("atlas-universe-open", trace=trace)
        self.until(f"same Segeld campaign {home}", lambda row: row[4:6] == ["1", str(home)])
        self.enter_first_system()
        actual = self.terraform_card(self.select_planet(home, second.planet), enabled=True)
        require_restored_orbit(first.planet, changed, actual)
        self.shot().save(self.output / "survivor-reloaded.png")
        print(f"Slot {home}: destroyed {first.planet}, restored {actual.planet} "
              f"at orbit {actual.orbit} with climate {actual.climate}", flush=True)

    def open_slot(self, label, slot, pid):
        row = self.select_star(f"open slot {label} card for {slot.home}", slot.point,
                               lambda r: len(r) == 3 and r[:2] == ["card", "universe"])
        if row[2] != str(slot.home):
            raise AssertionError(f"Slot {label}: expected card for home {slot.home}, got {row[2]}")
        trace = self.event("atlas-available", lambda: self.click(585, 270), timeout=180)
        self.event("atlas-universe-open", trace=trace)
        self.until(f"slot {label}: campaign {slot.home}", lambda row: row[4:6] == ["1", str(slot.home)])
        self.enter_first_system()
        frame = self.select_planet(slot.home, slot.planet)
        if frame.pid != pid:
            raise AssertionError(f"Slot {label}, planet {slot.planet}: expected Spore PID {pid}, got {frame.pid}")
        return frame

    def run_slot_switching(self, slot_a, slot_b):
        self.open_gallery()
        pid = self.canvas.pid
        baseline_b = self.open_slot("B baseline", slot_b, pid)
        self.return_to_gallery(slot_b.home)
        baseline_a = self.open_slot("A baseline", slot_a, pid)
        if climate_matches(baseline_a.climate, baseline_b.climate):
            raise AssertionError(f"Use slots with distinct climates: {baseline_a.planet} in A and "
                                 f"{baseline_b.planet} in B both have {baseline_a.climate}")
        changed_a = self.terraform(baseline_a, (0,))
        self.save(slot_a.home)
        self.return_to_gallery(slot_a.home)

        initial_b = self.open_slot("B after A save", slot_b, pid)
        require_climate("B after A save", initial_b, baseline_b.climate)
        changed_b = self.terraform(initial_b, (2,))
        if climate_matches(changed_a.climate, changed_b.climate):
            raise AssertionError(f"Slots A and B have the same modified climate {changed_a.climate}")
        self.save(slot_b.home)
        self.return_to_gallery(slot_b.home)

        after_a = self.open_slot("A after B save", slot_a, pid)
        require_climate("A after B save", after_a, changed_a.climate)
        self.shot().save(self.output / "slot-a-reopened.png")
        self.return_to_gallery(slot_a.home)
        after_b = self.open_slot("B after A reopen", slot_b, pid)
        require_climate("B after A reopen", after_b, changed_b.climate)
        self.shot().save(self.output / "slot-b-reopened.png")
        print(f"Spore PID {pid}: A ({after_a.home}, {after_a.planet}) {after_a.climate}; "
              f"B ({after_b.home}, {after_b.planet}) {after_b.climate}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scenario", choices=("created-orbit", "slot-switching"))
    parser.add_argument("--fixture", type=Path, default=ROOT / "tests/fixtures/segeld")
    parser.add_argument("--slot-a", type=int, nargs=4, metavar=("X", "Y", "HOME", "PLANET"))
    parser.add_argument("--slot-b", type=int, nargs=4, metavar=("X", "Y", "HOME", "PLANET"))
    parser.add_argument("--built-probe", action="store_true", help="Use an already built diagnostic DLL")
    parser.add_argument("--output", type=Path, default=ROOT / "build/campaign-e2e")
    args = parser.parse_args()
    slots = ()
    fixture = args.fixture.resolve()
    if args.scenario == "slot-switching":
        if not args.slot_a or not args.slot_b:
            parser.error("slot-switching needs both --slot-a and --slot-b")
        try:
            slots = tuple(Slot.from_fields(fields) for fields in (args.slot_a, args.slot_b))
        except ValueError as error:
            parser.error(str(error))
        if slots[0].home == slots[1].home or slots[0].point == slots[1].point:
            parser.error("slots A and B must have different home IDs and gallery coordinates")
        for slot in slots:
            save = fixture / "SporeLivingPlanet" / f"galaxy-stage-{slot.home}.sav"
            if not save.is_file() or not save.stat().st_size:
                parser.error(f"missing campaign fixture {save}")
    elif args.slot_a or args.slot_b:
        parser.error("slot options are for slot-switching")
    saves = fixture / "Spore/Games/Game0"
    if slots and len(list(saves.glob("*.spo"))) < 2:
        parser.error(f"slot-switching needs two native Spore saves in {saves}")
    if not slots and not (saves / "Segeld.spo").is_file():
        parser.error(f"missing Segeld fixture in {saves}")
    for variable in ("SPORE_ATLAS_CLEAN_RUN", "SPORE_ATLAS_RESUME_PLANET"):
        if os.environ.get(variable):
            parser.error(f"unset {variable} for this campaign test")

    output = args.output.resolve() / time.strftime("%Y%m%d-%H%M%S")
    dll_target = KIT / "mLibs/LivingPlanet.dll"
    try:
        for path in (PROFILE, ATLAS, dll_target):
            require_external_archive(output, path)
        for source, live in ((fixture / "Spore", PROFILE), (fixture / "SporeLivingPlanet", ATLAS)):
            require_external_archive(output, source)
            if source.resolve().is_relative_to(live.resolve()):
                raise ValueError(f"Choose an offline fixture outside {live}")
    except ValueError as error:
        parser.error(str(error))
    if not args.built_probe:
        subprocess.run(["cmd", "/c", "build.cmd", "core-e2e", "dll-only"], cwd=ROOT, check=True)
    dll = ROOT / "build/LivingPlanet-core-e2e.dll"
    if not dll.is_file():
        parser.error(f"missing diagnostic DLL {dll}")

    (output / "creations").mkdir(parents=True)
    print(f"Captures and logs: {output}", flush=True)
    run = CampaignRun(output, fixture)
    with profile_lock(), ExitStack() as stack:
        for target, source in ((PROFILE, fixture / "Spore"), (ATLAS, None), (dll_target, dll)):
            stack.enter_context(substitute(target, source, output / target.name, launch_stopped=run.launch_stopped))
        for slot in slots:
            name = f"galaxy-stage-{slot.home}.sav"
            shutil.copyfile(fixture / "SporeLivingPlanet" / name, ATLAS / name)
        for flag in ("e2e.flag", "wheel-e2e.flag", "campaign-e2e.flag"):
            (ATLAS / flag).touch()
        try:
            if slots:
                run.run_slot_switching(*slots)
            else:
                run.run_created_orbit()
        except Exception:
            print(f"Failed at {run.step}. Gallery: {run.gallery()}. Space: {run.state()}", flush=True)
            if run.canvas:
                try:
                    run.shot().save(output / "failure.png")
                except (OSError, RuntimeError, TimeoutError) as error:
                    print(f"Failure screenshot unavailable: {error}", flush=True)
            raise
        finally:
            run.stop()


if __name__ == "__main__":
    main()
