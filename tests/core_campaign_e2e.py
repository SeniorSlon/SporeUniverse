"""Local Steve encounter regression on the Segeld fixture (Windows)."""
import argparse
from e2e import archived_home, checkpoint, core_state, probe_option
import _winapi
from contextlib import ExitStack, contextmanager
import ctypes
from ctypes import wintypes
import hashlib
from pathlib import Path
import os
import msvcrt
import re
import shutil
import subprocess
import time

from PIL import Image, ImageChops, ImageStat
from atlas_trace import AtlasTrace
from first_season_e2e import Driver

ROOT = Path(__file__).resolve().parents[1]
ATLAS = Path(os.environ["LOCALAPPDATA"]) / "SporeLivingPlanet"
PROFILE = Path(os.environ["APPDATA"]) / "Spore"
KIT = Path(os.environ.get("SPORE_LAUNCHER", Path(os.environ["ProgramData"]) / "SPORE ModAPI Launcher Kit"))


def wait(label, observe, timeout=35):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        result = observe()
        if result:
            return result
        time.sleep(.35)
    raise TimeoutError(label)


def ea_logo(image):
    # Spore can pause mid-fade. Match the dark lettering inside the disc
    # relative to its brightness, even when the white is only 40/255.
    disc = min(*image.getpixel((480, 140)), *image.getpixel((600, 270)))
    return (disc > 15 and max(image.getpixel((454, 224))) < disc * .65
            and max(image.getpixel((480, 80))) < 35 and max(image.getpixel((480, 430))) < 35)


def running():
    rows = subprocess.check_output(["tasklist", "/fi", "IMAGENAME eq SporeApp.exe", "/fo", "csv", "/nh"])
    return b'"SporeApp.exe"' in rows


@contextmanager
def profile_lock():
    # All checkouts use the same Windows user profile and launcher DLL.
    with (ATLAS.parent / "SporeLivingPlanet-e2e.lock").open("a+b") as lock:
        lock.seek(0)
        try:
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError as error:
            raise RuntimeError("An isolated Spore playtest already owns the profile") from error
        if running():
            raise RuntimeError("Close Spore before switching test profiles")
        yield


def require_external_archive(archive, path):
    for protected in (path, path.with_name(path.name + ".before-universe-e2e"),
                      path.with_name(path.name + ".after-universe-e2e")):
        if archive.resolve().is_relative_to(protected.resolve()):
            raise ValueError(f"Choose an output directory outside {protected}")


@contextmanager
def substitute(path, source, archive, *, launch_stopped):
    require_external_archive(archive, path)
    backup = path.with_name(path.name + ".before-universe-e2e")
    staged = path.with_name(path.name + ".after-universe-e2e")
    if backup.exists():
        raise RuntimeError(f"Interrupted run: restore {backup} before starting")
    if staged.exists():
        raise RuntimeError(f"Previous test archive retained at {staged}; move it before starting")
    existed = path.exists()
    if existed:
        path.rename(backup)
    try:
        if source is None:
            path.mkdir()
        elif source.is_dir():
            shutil.copytree(source, path)
        else:
            shutil.copyfile(source, path)
            if path.name == "LivingPlanet.dll":
                print("E2E-DLL", hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
        yield
    finally:
        if not launch_stopped() or running():
            recovery = f"Original retained at {backup}." if existed else f"Test data retained at {path}."
            raise RuntimeError(f"Test launch has not stopped. Close the launcher and Spore before recovery. {recovery}")
        if path.exists():
            path.rename(staged)
        if existed:
            backup.rename(path)
        if staged.exists():
            try:
                shutil.move(staged, archive)
            except OSError as error:
                raise RuntimeError(f"Could not archive test data; it remains at {staged}") from error


class JobAccounting(ctypes.Structure):
    _fields_ = [(name, ctypes.c_longlong) for name in
                ("user_time", "kernel_time", "period_user_time", "period_kernel_time")] + [
                    (name, wintypes.DWORD) for name in
                    ("page_faults", "total_processes", "active_processes", "terminated_processes")]


class JobBasicLimits(ctypes.Structure):
    _fields_ = [
        ("process_time", ctypes.c_longlong), ("job_time", ctypes.c_longlong),
        ("flags", wintypes.DWORD), ("min_working_set", ctypes.c_size_t), ("max_working_set", ctypes.c_size_t),
        ("active_process_limit", wintypes.DWORD), ("affinity", ctypes.c_size_t),
        ("priority_class", wintypes.DWORD), ("scheduling_class", wintypes.DWORD),
    ]


class JobExtendedLimits(ctypes.Structure):
    _fields_ = [
        ("basic", JobBasicLimits), ("io_counters", ctypes.c_ulonglong * 6),
        ("process_memory_limit", ctypes.c_size_t), ("job_memory_limit", ctypes.c_size_t),
        ("peak_process_memory", ctypes.c_size_t), ("peak_job_memory", ctypes.c_size_t),
    ]


class LaunchJob:
    """Start the launcher in a Windows job before it can create Spore."""

    def __init__(self, args, cwd):
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
        kernel.CreateJobObjectW.restype = wintypes.HANDLE
        kernel.SetInformationJobObject.argtypes = [
            wintypes.HANDLE, ctypes.c_int, ctypes.POINTER(JobExtendedLimits), wintypes.DWORD]
        kernel.SetInformationJobObject.restype = wintypes.BOOL
        kernel.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
        kernel.AssignProcessToJobObject.restype = wintypes.BOOL
        kernel.IsProcessInJob.argtypes = [wintypes.HANDLE, wintypes.HANDLE, ctypes.POINTER(wintypes.BOOL)]
        kernel.IsProcessInJob.restype = wintypes.BOOL
        kernel.ResumeThread.argtypes = [wintypes.HANDLE]
        kernel.ResumeThread.restype = wintypes.DWORD
        kernel.TerminateJobObject.argtypes = [wintypes.HANDLE, wintypes.UINT]
        kernel.TerminateJobObject.restype = wintypes.BOOL
        kernel.QueryInformationJobObject.argtypes = [
            wintypes.HANDLE, ctypes.c_int, ctypes.POINTER(JobAccounting), wintypes.DWORD, ctypes.c_void_p]
        kernel.QueryInformationJobObject.restype = wintypes.BOOL
        self.kernel = kernel
        self.handle = kernel.CreateJobObjectW(None, None)
        if not self.handle:
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            limits = JobExtendedLimits()
            limits.basic.flags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
            if not kernel.SetInformationJobObject(
                    self.handle, 9, ctypes.byref(limits), ctypes.sizeof(limits)):  # JobObjectExtendedLimitInformation
                raise ctypes.WinError(ctypes.get_last_error())
            # CREATE_SUSPENDED prevents any child from escaping assignment.
            process, thread, _, _ = _winapi.CreateProcess(
                args[0], subprocess.list2cmdline(args), None, None, False, 0x4, None, str(cwd),
                subprocess.STARTUPINFO())
            try:
                if not kernel.AssignProcessToJobObject(self.handle, process) or kernel.ResumeThread(thread) != 1:
                    raise ctypes.WinError(ctypes.get_last_error())
            except BaseException:
                _winapi.TerminateProcess(process, 1)
                raise
            finally:
                _winapi.CloseHandle(thread)
                _winapi.CloseHandle(process)
        except BaseException:
            _winapi.CloseHandle(self.handle)
            raise

    def contains(self, pid):
        try:
            # PROCESS_QUERY_INFORMATION is enough to check job membership.
            process = _winapi.OpenProcess(0x0400, False, pid)
        except OSError:
            return False
        try:
            member = wintypes.BOOL()
            return bool(self.kernel.IsProcessInJob(process, self.handle, ctypes.byref(member)) and member.value)
        finally:
            _winapi.CloseHandle(process)

    def empty(self):
        accounting = JobAccounting()
        # JobObjectBasicAccountingInformation
        if not self.kernel.QueryInformationJobObject(
                self.handle, 1, ctypes.byref(accounting), ctypes.sizeof(accounting), None):
            raise ctypes.WinError(ctypes.get_last_error())
        return accounting.active_processes == 0

    def stop(self):
        if not self.kernel.TerminateJobObject(self.handle, 1):
            raise ctypes.WinError(ctypes.get_last_error())
        wait("isolated launcher and game exit", self.empty)
        _winapi.CloseHandle(self.handle)


class Run:
    def __init__(self, output, fixture):
        self.output = output
        self.fixture = fixture
        self.canvas = None
        self.job = None
        self.log = ATLAS / "core-state.log"

    def focus(self):
        hwnd = self.canvas.hwnd
        user = ctypes.windll.user32
        foreground = user.GetWindowThreadProcessId(user.GetForegroundWindow(), None)
        current = ctypes.windll.kernel32.GetCurrentThreadId()
        attached = foreground != current and user.AttachThreadInput(current, foreground, True)
        try:
            user.ShowWindow(hwnd, 9)
            user.BringWindowToTop(hwnd)
            user.SetForegroundWindow(hwnd)
        finally:
            if attached:
                user.AttachThreadInput(current, foreground, False)
        owner = ctypes.wintypes.DWORD()
        user.GetWindowThreadProcessId(user.GetForegroundWindow(), ctypes.byref(owner))
        return owner.value == self.canvas.pid

    def start(self, *, trace_path=None):
        if running():
            raise RuntimeError("Close the running game before this isolated playtest")
        for attempt in range(2):
            # The previous process may still write between the timeout and stop().
            if self.log.exists():
                # archived_home reads session-1.log from the first completed launch.
                prefix = "slot-timeout" if attempt else "session"
                number = 1
                while (self.output / f"{prefix}-{number}.log").exists():
                    number += 1
                shutil.move(self.log, self.output / f"{prefix}-{number}.log")
            (ATLAS / "core-ship.log").unlink(missing_ok=True)
            trace = AtlasTrace(trace_path) if trace_path is not None else None
            self.launch()
            try:
                self.load()
                return trace
            except TimeoutError:
                if attempt or self.log.exists():
                    raise
                self.shot().save(self.output / "slot-load-timeout.png")
                print("Slot did not open. Restarting the isolated game once.", flush=True)
                self.stop()

    def launch(self):
        if self.job or running():
            raise RuntimeError("Close Spore before starting the isolated launch")
        creations = str(self.output / "creations")
        if " " in creations:
            # The launcher forwards -userDataDir to Spore without preserving its quotes.
            short = ctypes.create_unicode_buffer(32768)
            length = ctypes.windll.kernel32.GetShortPathNameW(creations, short, len(short))
            if not 0 < length < len(short) or " " in short.value:
                raise RuntimeError("Run the E2E from a path without spaces or enable Windows short paths")
            creations = short.value
        self.job = LaunchJob([str(KIT / "Spore ModAPI Launcher.exe"), f"-userDataDir:{creations}/", "-w"], KIT)
        d = Driver(None, ATLAS, time.monotonic() + 600)
        _, d.hwnd, d.pid = wait(
            "Spore window in the isolated launch", lambda: [row for row in d.candidates() if self.job.contains(row[2])],
            90)[0]
        self.canvas = d
        self.focus()
        print("Waiting for fixture slot", flush=True)

    def stop(self):
        if self.job:
            self.job.stop()
            self.job = None
            wait("Spore exit", lambda: not running())
        self.canvas = None

    def launch_stopped(self):
        return self.job is None

    def shot(self):
        return self.canvas.image().resize((960, 540))

    def hover(self, x, y, *, atlas_hud=False):
        self.canvas.check_target()
        rect = ctypes.wintypes.RECT()
        ctypes.windll.user32.GetClientRect(self.canvas.hwnd, ctypes.byref(rect))
        if atlas_hud:
            # Same centered 1200 x 680 canvas as season_view::Layout.
            scale = max(.05, min(rect.right / 1200, rect.bottom / 680))
            px = round(rect.right / 2 + (x - 600) * scale)
            py = round(rect.bottom / 2 + (y - 340) * scale)
        else:
            px, py = round(x * rect.right / 960), round(y * rect.bottom / 540)
        pt = ctypes.wintypes.POINT(px, py)
        ctypes.windll.user32.ClientToScreen(self.canvas.hwnd, ctypes.byref(pt))
        ctypes.windll.user32.SetCursorPos(pt.x, pt.y)
        time.sleep(.12)
        return px, py

    def click(self, x, y, *, atlas_hud=False):
        self.canvas.click_point(*self.hover(x, y, atlas_hud=atlas_hud))

    def load(self):
        checked_shortcuts = False
        focused_slot_load = False

        def menu():
            nonlocal checked_shortcuts, focused_slot_load
            if self.log.exists() and self.log.stat().st_size:
                return True
            im = self.shot()
            # Skip the two startup logos within the existing slot-load timeout.
            if all(max(im.getpixel(point)) < 20 for point in [(10, 10), (30, 500)]):
                ea = ea_logo(im)
                red, green, blue = im.getpixel((345, 250))
                spore = (red < 40 and green > 65 and blue > green + 35
                         and min(im.getpixel((480, 270))) > 200)
                if ea or spore:
                    if not checked_shortcuts:
                        self.focus()
                        self.canvas.tap("ESC")
                    elif not focused_slot_load:
                        # The Spore logo also appears while a slot loads. Let this
                        # second screen finish in the verified game window.
                        focused_slot_load = self.focus()
                    return False
            # A fresh offline profile opens the optional account registration form.
            red, green, blue = im.getpixel((771, 87))
            if red > 170 and max(green, blue) < 120 and im.getpixel((472, 96))[2] > 150:
                self.click(771, 87)
                return False
            red, green, _ = im.getpixel((658, 158))
            if red > 130 and green < 105 and im.getpixel((590, 291))[1] > 90:
                if not checked_shortcuts:
                    self.canvas.tap("F8")
                    self.canvas.tap("F9")
                    checked_shortcuts = True
                    print("Checked archive shortcuts before loading the slot", flush=True)
                    return False
                self.click(658, 158)
                time.sleep(.6)
                self.click(590, 291)
            elif any(im.getpixel(point)[0] > 160 and im.getpixel(point)[2] < 120
                     for point in [(46, 64), (75, 104)]):
                self.click(747, 257)
                time.sleep(1.5)
            else:
                for x in (585, 650):
                    r, g, b = im.getpixel((x, 270))
                    if r < 135 and g > 155 and b > 170:
                        self.click(x, 270)
                        time.sleep(1)
                        break
            return False
        wait("load Segeld fixture slot", menu, 180)

    def space_ready(self):
        def hud():
            image = self.shot()
            return all(image.getpixel(point)[2] > 100 for point in [(10, 528), (38, 530), (950, 530)])
        wait("stock Space flight controls", hud)

    def state(self):
        return core_state(self.log)

    def until(self, label, predicate, timeout=35):
        print(label, flush=True)
        return wait(label, lambda: predicate(self.state()), timeout)

    def command(self, name):
        print(name, self.state(), flush=True)
        tmp = ATLAS / "core-command.tmp"
        tmp.write_text(name)
        tmp.rename(ATLAS / "core-command")
        wait(name, lambda: not (ATLAS / "core-command").exists())

    def enter(self):
        def zoom():
            if self.state()[:2] == ["system", "1"]:
                return True
            user = ctypes.windll.user32
            # Windows grants foreground activation to the thread handling the
            # last input. Attach briefly to the foreground queue for this step.
            focused = self.focus()
            self.click(480, 270)
            if focused:
                for _ in range(8):
                    user.mouse_event(0x800, 0, 0, 120, 0)
                    time.sleep(.1)
            else:
                # Route to Spore explicitly when Windows retains another foreground window.
                self.command("zoom")
            return False
        wait("enter core system", zoom)

    def stars(self, name):
        target = ATLAS / "stars.tsv"
        target.unlink(missing_ok=True)
        self.command("stars")
        wait("complete star snapshot", target.exists)
        snapshot = self.output / name
        shutil.copyfile(target, snapshot)
        rows = snapshot.read_text().splitlines()
        assert len(rows) > 1000 and len({r.split()[0] for r in rows}) == len(rows)
        return set(rows)

    def verify_ship(self, label):
        # The probe records the campaign model before entering the core and
        # the model actually submitted with Steve, once per invitation.
        path = ATLAS / "core-ship.log"
        def presented():
            rows = path.read_text().splitlines() if path.is_file() else []
            return rows if rows and rows[-1].startswith("draw ") else None
        rows = wait("player ship and Steve drawn", presented, 20)
        expected = next(row[4:] for row in reversed(rows) if row.startswith("ufo "))
        self.shot().save(self.output / f"ship-{label}.png")
        assert rows[-1][5:] == expected, f"Expected campaign UFO {expected}, got {rows[-1]}"

    def run(self):
        self.start()
        self.until("Space map", lambda s: s[0] == "map")
        self.space_ready()
        home = self.state()[5]
        assert self.state()[6] == "-1", "fixture must precede Steve's reward"
        before = self.stars("before.tsv")
        self.command("approach")
        self.until("core coordinates", lambda s: s[:2] == ["map", "1"])
        self.enter()
        self.command("leave")
        self.until("early exit", lambda s: s[:5] == ["map", "1", "0", "0", "0"])
        time.sleep(2)
        assert self.state()[3:5] == ["0", "0"], "premature invitation"
        checkpoint("core.early-exit")
        self.enter()
        self.click(480, 270)
        self.until("stock cinematic", lambda s: s[2] == "1" and s[3] == "0")

        def finish_movie():
            if self.state()[3] == "1":
                return True
            im = self.shot()
            arrow = (im.getpixel((x, y)) for x in range(937, 953) for y in range(517, 531))
            if sum(b > 80 and g > 65 and b > r * 1.25 for r, g, b in arrow) > 45:
                self.click(945, 524)
            return False
        wait("stock encounter and first invitation", finish_movie, 320)
        self.verify_ship("first")
        self.canvas.tap("3")
        self.until("decline", lambda s: s[3:5] == ["0", "0"])
        self.until("Steve awarded usable Staff of Life", lambda s: s[6] and int(s[6]) > 0)
        checkpoint("core.decline")
        def flight_controls():
            im = self.shot()
            if self.state()[2] == "0" and im.getpixel((38, 530))[2] > 100:
                return True
            # Stock tutorials can appear after the invitation. Their green
            # check accepts input only once the caption has finished opening.
            r, g, b = im.getpixel((945, 524))
            if g > 60 and g > r * 1.3 and g > b:
                self.click(945, 524)
            return False
        wait("flight controls after stock captions", flight_controls, 70)
        self.click(10, 528)

        def saved():
            im = self.shot()
            r, g, b = im.getpixel((610, 304))
            if g > 70 and g > r * 1.4 and g > b * 1.1:
                return True
            self.click(440, 312)
            return False
        wait("native save acknowledgement", saved)
        self.click(610, 304)
        self.stop()
        self.after_decline(home, before)

    def verify_star_chart(self, home):
        log = ATLAS / "galaxy-atlas.tsv"
        wait("Universe ready", lambda: log.exists() and "atlas-universe-open" in log.read_text())
        # StarG through BinaryMM. Exclude the core, black holes and disks even
        # when Steve handed over the campaign in the core itself.
        rows = self.stars("native-chart.tsv")
        expected = {int(row.split()[0]) for row in rows if 4 <= int(row.split()[-1]) <= 12}
        offset = len(log.read_text())
        catalogue = ATLAS / "chart-ids.txt"
        catalogue.unlink(missing_ok=True)
        (ATLAS / "chart-test.flag").touch()
        self.click(525, 640, atlas_hud=True)
        wait("open galaxy", lambda: "atlas-galaxy-entered" in log.read_text()[offset:])
        time.sleep(.8)
        events = log.read_text()[offset:]
        assert "atlas-chart-unavailable" not in events and "atlas-system-entered" not in events
        assert self.state()[4:6] == ["1", home]
        ids = list(map(int, catalogue.read_text().splitlines()))
        assert len(ids) == len(expected) and set(ids) == expected, "Star chart does not match the slot"
        self.canvas.image().save(self.output / "star-chart.png")
        self.click(120, 650, atlas_hud=True)
        wait("back to Universe", lambda: "atlas-universe-open" in log.read_text()[offset:])

    def after_decline(self, home, before):
        self.start()
        self.until("saved campaign and Staff of Life", lambda s: s[:2] == ["map", "1"] and s[5] == home and int(s[6]) > 0)
        self.space_ready()
        self.enter()
        self.until("repeat invitation inside core", lambda s: s[:5] == ["system", "1", "0", "1", "0"])
        self.verify_ship("repeat")
        for _ in range(3):
            self.canvas.tap("ENTER")
        self.until("Universe stage", lambda s: s[4] == "1" and s[5] == home)
        checkpoint("core.accept")
        time.sleep(1)
        self.verify_star_chart(home)
        self.click(1110, 38, atlas_hud=True)
        wait("atlas checkpoint", lambda: "atlas-manual-save" in (ATLAS / "galaxy-atlas.tsv").read_text())
        self.confirm_atlas_exit()
        launch = ATLAS / "native-solar-launch.tsv"
        wait("return to menu", lambda: launch.exists() and "native-return-complete" in launch.read_text())
        self.stop()
        self.verify_reload(home, before)

    def confirm_atlas_exit(self, *, saved=True, cancel=False):
        log = ATLAS / "galaxy-atlas.tsv"
        offset = len(log.read_text())
        if saved:
            self.click(600, 372, atlas_hud=True)
            self.click(1160, 38, atlas_hud=True)
            wait("pause menu", lambda: "atlas-menu-open" in log.read_text()[offset:])
        if cancel:
            self.canvas.image().save(self.output / "pause-menu.png")
        self.click(600, 352, atlas_hud=True)
        wait("exit confirmation", lambda: "atlas-exit-confirmation" in log.read_text()[offset:])
        if cancel:
            self.canvas.image().save(self.output / "confirm-exit.png")
            self.click(600, 372, atlas_hud=True)
            wait("cancel exit", lambda: "atlas-menu-closed" in log.read_text()[offset:])
            assert "atlas-stage-exiting" not in log.read_text()[offset:]
            return
        self.click(600, 320, atlas_hud=True)

    def verify_reload(self, home, before):
        self.start()
        self.until("reload Universe", lambda s: s[4] == "1" and s[5] == home)
        after = self.stars("reloaded.tsv")
        assert before == after, "star IDs, coordinates or types changed"
        history = self.fixture / "history.png"
        ref = Image.open(history).convert("RGB")
        def open_history():
            im = self.shot()
            box = (65, 225, 353, 355)
            delta = ImageChops.difference(im.crop(box), ref.crop(box))
            if max(ImageStat.Stat(delta).mean) < 8:
                im.save(self.output / "history.png")
                return True
            self.click(873, 32)
            time.sleep(.5)
            self.click(480, 226)
            time.sleep(1)
            return False
        wait("native history including old Space events and ascension", open_history)
        checkpoint("core.reload")
        print(f"Passed for campaign {home}, {len(before)} stars")

    def verify_corrupt_atlas(self, home):
        save = ATLAS / f"galaxy-stage-{home}.sav"
        good = save.read_bytes()
        header, world, remaining = good.split(b"\n", 2)
        version, count = header.split()
        if version not in (b"GALAXY17", b"GALAXY18") or int(count) < 1 or len(world) < 2:
            raise ValueError("The archived Atlas must contain a GALAXY17 or GALAXY18 world record")
        # A native survey can recreate a world with the same ID after a skipped load.
        name = re.match(rb'([0-9]+) "(?:[^"\\]|\\.)*" ', world)
        if name is None:
            raise ValueError("Cannot identify the first archived world")
        marked_world = name[1] + b' "Atlas recovery E2E" '
        world = marked_world + world[name.end():]
        good = b"\n".join((header, world, remaining))
        save.write_bytes(header + b"\n" + world[:len(world) // 2])
        digest = hashlib.sha256(save.read_bytes()).hexdigest()
        print(f"Truncated Atlas SHA-256 {digest}", flush=True)

        def unchanged(step):
            assert save.is_file(), f"Atlas disappeared {step}"
            assert hashlib.sha256(save.read_bytes()).hexdigest() == digest, f"Atlas changed {step}"

        atlas_log = ATLAS / "galaxy-atlas.tsv"
        launch_log = ATLAS / "native-solar-launch.tsv"
        self.start()
        self.until("open the damaged Atlas slot", lambda s: s[4:6] == ["1", home])
        wait("Atlas load refusal", lambda: atlas_log.exists() and "atlas-load-failed" in atlas_log.read_text())
        time.sleep(.5)
        self.shot().save(self.output / "atlas-load-error.png")
        unchanged("on entry")

        self.click(1110, 38, atlas_hud=True)  # Save location on the healthy Atlas HUD.
        self.click(1160, 38, atlas_hud=True)   # Menu, after the Save click has been processed.
        wait("Atlas menu", lambda: "atlas-menu-open" in atlas_log.read_text())
        unchanged("after the Save click")
        assert "atlas-manual-save" not in atlas_log.read_text()
        self.confirm_atlas_exit(saved=False)
        wait("return to main menu", lambda: launch_log.exists() and "native-return-complete" in launch_log.read_text())
        unchanged("after returning to the main menu")
        self.stop()
        unchanged("after closing Spore")
        checkpoint("save.refusal")
        shutil.copyfile(save, self.output / "atlas-truncated.sav")

        save.write_bytes(good)
        shutil.move(atlas_log, self.output / "atlas-damaged-session.tsv")
        self.start()
        self.until("reopen the repaired Atlas slot", lambda s: s[4:6] == ["1", home])
        wait("restored Atlas available", lambda: atlas_log.exists() and "atlas-available" in atlas_log.read_text())
        assert "atlas-load-failed" not in atlas_log.read_text()
        assert save.read_bytes() == good, "Restored Atlas changed on reopen"
        self.shot().save(self.output / "atlas-restored.png")
        self.click(1110, 38, atlas_hud=True)
        wait("save the restored Atlas", lambda: "atlas-manual-save" in atlas_log.read_text())
        saved_header, *saved_lines = save.read_bytes().split(b"\n")
        saved_count = int(saved_header.split()[1])
        assert any(line.startswith(marked_world) for line in saved_lines[:saved_count]), (
            "The marked world is missing after saving the restored Atlas"
        )
        print(f"Passed corrupt Atlas regression for campaign {home}", flush=True)
        checkpoint("save.restored")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", nargs="?", type=Path, default=ROOT / "tests/fixtures/segeld")
    replay = parser.add_mutually_exclusive_group()
    replay.add_argument("--after-decline", type=Path, metavar="RUN",
                        help="Resume an archived run saved after declining Steve")
    replay.add_argument("--replay-reload", type=Path, metavar="RUN",
                        help="Check only the final reload using a copy of an archived run and its diagnostic DLL")
    replay.add_argument("--corrupt-atlas", type=Path, metavar="RUN",
                        help="Check an archived Segeld Atlas with at least one world, using a fresh diagnostic DLL")
    probe_option(parser)
    args = parser.parse_args()
    if args.built_probe and (args.replay_reload or args.after_decline):
        parser.error("Checkpoint runs use the DLL from the selected archive")
    fixture = args.fixture.resolve()
    if args.corrupt_atlas:
        for name in ("SPORE_ATLAS_CLEAN_RUN", "SPORE_ATLAS_RESUME_PLANET"):
            if os.environ.get(name):
                parser.error(f"Unset {name} before testing the archived Atlas")
    else:
        for item in ["Spore/Games/Game0/Segeld.spo", "history.png"]:
            if not (fixture / item).is_file():
                parser.error(f"Missing fixture file: {item}")
    if running():
        parser.error("Close Spore before starting")
    if not __debug__:
        parser.error("Run with Python assertions enabled")
    (ROOT / "build").mkdir(exist_ok=True)
    with profile_lock():
        execute(fixture, args.replay_reload or args.after_decline or args.corrupt_atlas, args.built_probe,
                after_decline=args.after_decline is not None, corrupt_atlas=args.corrupt_atlas is not None)


def execute(fixture, replay=None, built_probe=False, *, after_decline=False, corrupt_atlas=False):
    profile = fixture / "Spore"
    atlas = None
    dll = built_probe if isinstance(built_probe, Path) else ROOT / "build/LivingPlanet-core-e2e.dll"
    if replay is None or corrupt_atlas:
        if built_probe:
            if not dll.is_file():
                raise FileNotFoundError(dll)
        else:
            subprocess.run(["cmd", "/c", "build.cmd", "core-e2e"], cwd=ROOT, check=True)
    if replay is not None:
        if corrupt_atlas:
            profile, atlas = replay / "Spore", replay / "SporeLivingPlanet"
        else:
            profile, atlas, dll = replay / "Spore", replay / "SporeLivingPlanet", replay / "LivingPlanet.dll"
        before = set() if corrupt_atlas else set((replay / "before.tsv").read_text().splitlines())
        home = archived_home(replay / "session-1.log")
        if ((not corrupt_atlas and len(before) <= 1000) or not home.isdecimal() or not atlas.is_dir()
                or (not after_decline and not (atlas / f"galaxy-stage-{home}.sav").is_file())
                or not (profile / "Games/Game0/Segeld.spo").is_file() or not dll.is_file()):
            raise ValueError("Incomplete archived Segeld run for the requested checkpoint")
    if running():
        raise RuntimeError("Close Spore before switching test profiles")
    output = ROOT / "build/core-e2e" / time.strftime("%Y%m%d-%H%M%S")
    output.mkdir(parents=True)
    if replay is None:
        (output / "creations").mkdir()
    else:
        shutil.copytree(replay / "creations", output / "creations")
        for name in ("session-1.log",) if corrupt_atlas else ("before.tsv", "session-1.log"):
            shutil.copyfile(replay / name, output / name)
    run = Run(output, fixture)
    with ExitStack() as stack:
        for path, source in [(PROFILE, profile), (ATLAS, atlas),
                             (KIT / "mLibs/LivingPlanet.dll", dll)]:
            stack.enter_context(substitute(path, source, output / path.name, launch_stopped=run.launch_stopped))
        (ATLAS / "e2e.flag").touch()
        try:
            if corrupt_atlas:
                for name in ("galaxy-atlas.tsv", "native-solar-launch.tsv", "core-command"):
                    (ATLAS / name).unlink(missing_ok=True)
                run.verify_corrupt_atlas(home)
            elif replay is None:
                run.run()
            elif after_decline:
                run.after_decline(home, before)
            else:
                run.verify_reload(home, before)
        except Exception:
            if run.canvas:
                try:
                    run.shot().save(output / "failure.png")
                except Exception as error:
                    print(f"Screenshot unavailable: {error}")
            raise
        finally:
            run.stop()


if __name__ == "__main__":
    main()
    checkpoint("driver.complete")
