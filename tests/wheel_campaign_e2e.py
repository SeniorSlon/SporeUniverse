"""Exercise the Universe entry from the stock galaxy menu on an isolated profile."""
import argparse
from e2e import checkpoint, probe_option
from contextlib import ExitStack
from pathlib import Path
import shutil
import subprocess
import time

from PIL import ImageChops, ImageStat

from core_campaign_e2e import (
    ATLAS, KIT, PROFILE, ROOT, Run, ea_logo, profile_lock, require_external_archive, substitute, wait,
)


class WheelRun(Run):
    def __init__(self, output, fixture):
        super().__init__(output, fixture)
        self.step = "start"
        self.gallery_log = ATLAS / "wheel-state.log"
        self.atlas_log = ATLAS / "galaxy-atlas.tsv"

    def until_step(self, label, observe, timeout=45):
        self.step = label
        print(label, flush=True)
        return wait(label, observe, timeout)

    def gallery(self):
        if not self.gallery_log.exists():
            return []
        rows = self.gallery_log.read_text().splitlines()
        return rows[-1].split() if rows else []

    def open_gallery(self):
        # A fresh offline profile can show logos or the registration overlay.
        self.step = "launch Spore"
        self.launch()

        def ready():
            if self.gallery()[:1] == ["gallery"]:
                return True
            image = self.shot()
            red, green, blue = image.getpixel((771, 87))
            if red > 170 and max(green, blue) < 120 and image.getpixel((472, 96))[2] > 150:
                self.click(771, 87)
            elif image.getpixel((658, 158))[0] > 130 and image.getpixel((658, 158))[1] < 105:
                # The compact registration form asks for confirmation on close.
                r, g, b = image.getpixel((585, 288))
                if r > 130 and g > 90 and r > b * 1.5:
                    self.click(590, 291)
                else:
                    self.click(658, 158)
            else:
                # The EA logo may pause partway through its fade-in.
                ea = ea_logo(image)
                red, green, blue = image.getpixel((345, 250))
                spore = (red < 40 and green > 65 and blue > green + 35
                         and min(image.getpixel((480, 270))) > 200)
                # The Maxis reel can pause on this bright frame after a restart.
                red, green, blue = image.getpixel((20, 65))
                maxis = min(red, green, blue) > 80 and blue > red and min(image.getpixel((480, 270))) > 210
                if ea or spore or maxis:
                    self.focus()
                    self.canvas.tap("ESC")
            time.sleep(1)
            return False

        self.until_step("open stock galaxy menu", ready, 120)

    def saves(self, pattern):
        return {file.name: file.read_bytes() for file in (PROFILE / "Games/Game0").glob(pattern)
                if file.is_file()}

    def atlas_events(self):
        if not self.atlas_log.exists():
            return []
        return [row.partition("\t")[2] for row in self.atlas_log.read_text().splitlines()]

    def restart(self, session):
        self.step = f"restart after {session}"
        self.stop()
        shutil.move(self.log, self.output / f"{session}.log")
        shutil.move(self.gallery_log, self.output / f"{session}-gallery.log")
        self.open_gallery()

    def select_star(self, label, point, expected):
        def select():
            row = self.gallery()
            if expected(row):
                return row
            if row == ["gallery"]:
                self.focus()
                self.click(*point)
                # A startup frame can expose the menu before the star accepts input.
                time.sleep(2)
            return None

        return self.until_step(label, select)

    def wheel(self, point):
        return self.select_star("open stage wheel with Space unlocked", point,
                                lambda row: row[:2] == ["wheel", "1"])

    def card(self, point, kind, home=None):
        row = self.select_star(f"open {kind} save card", point,
                               lambda row: row[:2] == ["card", kind] and
                               (home is None or row[2] == home))
        return row[2]

    def check_preview(self, name):
        self.step = "check moving galaxy and stock Space rollover"
        self.focus()
        self.hover(520, 323)
        time.sleep(.9)
        space = self.shot()
        space.save(self.output / f"{name}-space.png")
        self.hover(477, 337)
        time.sleep(.9)
        first = self.shot()
        first.save(self.output / f"{name}-galaxy.png")
        time.sleep(1)
        second = self.shot()
        second.save(self.output / f"{name}-rotation.png")
        disc = (455, 245, 505, 291)
        for frame in (first, second):
            core = frame.crop((477, 265, 483, 271)).convert("L")
            assert ImageStat.Stat(core).mean[0] > 150, "Missing luminous galaxy core"
            assert ImageStat.Stat(frame.crop(disc).convert("L")).mean[0] < 140, "White preview"
        for other in (space, second):
            delta = ImageChops.difference(first.crop(disc), other.crop(disc))
            assert max(ImageStat.Stat(delta).mean) > 4, "Static or unrestored wheel preview"

    def run_wheel(self, free_star, existing_star):
        self.open_gallery()
        before = self.saves("*.spo")
        before_wheel = self.saves("*")
        assert "Segeld.spo" in before, "Segeld fixture slot is missing"

        self.wheel(free_star)
        self.check_preview("initial")
        self.shot().save(self.output / "wheel-before-cancel.png")
        self.click(480, 312)
        self.until_step("cancel stage wheel", lambda: self.gallery() == ["gallery"])
        assert self.saves("*") == before_wheel, "Cancelling the wheel changed the native galaxy files"
        assert not list(ATLAS.glob("galaxy-stage-*.sav")), "Cancelling the wheel created an Atlas save"
        checkpoint("wheel.cancel")

        self.wheel(free_star)
        self.check_preview("reopened")
        self.shot().save(self.output / "wheel-reopened.png")
        self.click(477, 337)
        self.until_step("meet Steve before Space starts", lambda: self.gallery() == ["steve", "arrival"])
        self.canvas.tap("ESC")
        self.until_step("return to the selected wheel", lambda: self.gallery()[:2] == ["wheel", "1"])
        trace = ATLAS / "native-solar-launch.tsv"
        assert "native-boot-requested" not in trace.read_text(), "Esc dispatched the Space button"
        assert not self.log.exists(), "Esc from Steve's invitation started Space"
        assert self.saves("*") == before_wheel, "Esc from Steve's invitation changed native saves"
        assert not list(ATLAS.glob("galaxy-stage-*.sav")), "Esc created an Atlas save"
        self.click(477, 337)
        self.until_step("reopen Steve's invitation", lambda: self.gallery() == ["steve", "arrival"])
        self.shot().save(self.output / "prologue.png")
        self.canvas.image().save(self.output / "prologue-native.png")
        def advance(page):
            self.click(600, 625, atlas_hud=True)
            self.until_step(f"read Steve's {page}", lambda: self.gallery() == ["steve", page])
        advance("offer")
        advance("choice")
        for page, y in [("worlds", 413), ("body", 465)]:
            self.click(600, y, atlas_hud=True)
            self.until_step(f"ask about {page}", lambda: self.gallery() == ["steve", page])
            self.shot().save(self.output / f"answer-{page}.png")
            advance("choice")
        self.shot().save(self.output / "choices.png")
        assert not self.log.exists(), "Questions started Space before acceptance"
        assert "native-boot-requested" not in trace.read_text(), "Questions dispatched the Space button"
        self.step = "accept Steve's invitation in the prologue"
        self.click(600, 517, atlas_hud=True)
        self.until_step("arrive at the Atlas from the wheel", lambda: self.state()[4] == "1", 180)
        home = self.state()[5]
        assert home.isdecimal() and int(home), "The Atlas did not report a home planet"

        self.shot().save(self.output / "atlas.png")
        self.verify_star_chart(home)
        self.step = "save the campaign and return to the galaxy"
        before_save = len(self.atlas_events())
        self.click(1110, 38, atlas_hud=True)
        self.until_step("write Atlas checkpoint",
                        lambda: "atlas-manual-save" in self.atlas_events()[before_save:])
        checkpoint_file = ATLAS / f"galaxy-stage-{home}.sav"
        original = checkpoint_file.read_bytes()
        self.confirm_atlas_exit(cancel=True)
        assert "atlas-stage-exit-saved" not in self.atlas_events()[before_save:]
        # The isolated slot must survive a failure to open its temporary file.
        temporary = checkpoint_file.with_suffix(".sav.tmp")
        temporary.mkdir()
        try:
            self.click(1110, 38, atlas_hud=True)
            self.until_step("report failed write", lambda: "atlas-save-failed" in self.atlas_events()[before_save:])
            assert checkpoint_file.read_bytes() == original
            assert self.atlas_events()[before_save:].count("atlas-manual-save") == 1
            self.canvas.image().save(self.output / "write-error.png")
        finally:
            temporary.rmdir()
        self.click(600, 320, atlas_hud=True)
        self.until_step("repeat manual save", lambda: self.atlas_events()[before_save:].count("atlas-manual-save") == 2)
        self.confirm_atlas_exit()
        self.until_step("return through the native save flow",
                        lambda: trace.exists() and "native-return-complete" in trace.read_text(), 60)
        after = self.saves("*.spo")
        assert before.items() <= after.items(), "Creating a campaign changed an existing save"
        assert len(after.keys() - before.keys()) == 1, "Expected exactly one new native save"

        self.restart("first-session")
        old_home = self.card(existing_star, "stock")
        assert old_home != home, "The old card points to the new campaign"
        self.shot().save(self.output / "existing-card.png")
        self.click(479, 312)
        self.until_step("close existing card after restart", lambda: self.gallery() == ["gallery"])
        self.card(free_star, "universe", home)
        self.shot().save(self.output / "universe-card.png")
        before_resume = len(self.atlas_events())
        self.click(585, 270)

        def resumed():
            events = self.atlas_events()[before_resume:]
            if "atlas-load-failed" in events:
                raise RuntimeError("Spore could not load the Atlas checkpoint")
            return "atlas-available" in events and self.state()[4:6] == ["1", home]

        self.until_step("resume the same Atlas home planet", resumed, 180)
        checkpoint("wheel.reload")
        self.shot().save(self.output / "atlas-reopened.png")

        self.restart("universe-reloaded")
        self.card(existing_star, "stock", old_home)
        self.click(585, 270)
        self.until_step("resume the existing Space slot",
                        lambda: self.state()[4:6] == ["0", old_home], 180)
        print(f"Passed for Universe home {home} and existing Space home {old_home}", flush=True)
        checkpoint("wheel.old-slot")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--free-star", nargs=2, type=int, default=(468, 377), metavar=("X", "Y"))
    parser.add_argument("--existing-star", nargs=2, type=int, default=(747, 257), metavar=("X", "Y"))
    probe_option(parser)
    parser.add_argument("--output", type=Path, default=ROOT / "build/wheel-e2e",
                        help="Directory for the isolated run archives")
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run with Python assertions enabled")
    output = args.output.resolve() / time.strftime("%Y%m%d-%H%M%S")
    dll_target = KIT / "mLibs/LivingPlanet.dll"
    try:
        for replaced in (PROFILE, ATLAS, dll_target):
            require_external_archive(output, replaced)
    except ValueError as error:
        parser.error(str(error))
    fixture = ROOT / "tests/fixtures/segeld"
    if not args.built_probe:
        subprocess.run(["cmd", "/c", "build.cmd", "core-e2e"], cwd=ROOT, check=True)
    dll = args.built_probe or ROOT / "build/LivingPlanet-core-e2e.dll"
    if not dll.is_file():
        parser.error(f"Missing probe: {dll}")
    (output / "creations").mkdir(parents=True)
    print(f"Captures and logs: {output}", flush=True)
    run = WheelRun(output, fixture)
    with profile_lock(), ExitStack() as stack:
        for path, source in [(PROFILE, fixture / "Spore"), (ATLAS, None),
                             (dll_target, dll)]:
            stack.enter_context(substitute(path, source, output / path.name, launch_stopped=run.launch_stopped))
        (ATLAS / "e2e.flag").touch()
        (ATLAS / "wheel-e2e.flag").touch()
        try:
            run.run_wheel(args.free_star, args.existing_star)
        except Exception:
            print(f"Failed at: {run.step}. Gallery: {run.gallery()}. Space: {run.state()}", flush=True)
            if run.canvas:
                try:
                    run.shot().save(output / "failure.png")
                except Exception as error:
                    print(f"Screenshot unavailable: {error}", flush=True)
            raise
        finally:
            run.stop()


if __name__ == "__main__":
    main()
    checkpoint("driver.complete")
