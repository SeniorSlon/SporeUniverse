"""Drive the sixth stage through Spore's own window and capture its renderer."""
import argparse
import ctypes as ct
from ctypes import wintypes as wt
from contextlib import contextmanager
import json
import os
from pathlib import Path
import secrets
import time
from types import SimpleNamespace
from e2e import parse_game_args
from PIL import Image, ImageStat

KEYS = {"ENTER": 13, "F9": 0x78, "ESC": 0x1B, "F6": 0x75, "F7": 0x76, "F8": 0x77, "SPACE": 0x20, "TAB": 0x09,
        "LEFT": 0x25, "UP": 0x26, "RIGHT": 0x27, "DOWN": 0x28}
EXTENDED_KEYS = {"LEFT", "UP", "RIGHT", "DOWN"}

# Fixed colors in the stock registration dialog's logo, Login button and close
# button. Its center can be a blank browser view or a filled registration form.
# These are offsets on the reference 1280 x 720 canvas, anchored to its center.
ACCOUNT_CHROME = (
    (-79, -208, (0, 109, 184)),
    (-37, -211, (0, 124, 196)),
    (-14, -200, (224, 228, 230)),
    (55, -199, (12, 172, 156)),
    (297, -204, (147, 127, 38)),
    (326, -201, (140, 122, 37)),
    (355, -226, (230, 76, 71)),
)


def registration_dialog_scale(image):
    width, height = image.size
    # The game can scale its UI or keep the original size on a larger canvas.
    for scale in {height / 720, 1.0}:
        matches = 0
        radius = max(1, round(scale))
        for dx, dy, expected in ACCOUNT_CHROME:
            x, y = round(width / 2 + scale * dx), round(height / 2 + scale * dy)
            if not (radius <= x < width - radius and radius <= y < height - radius):
                continue
            patch = image.crop((x - radius, y - radius, x + radius + 1, y + radius + 1))
            actual = ImageStat.Stat(patch).median
            if max(abs(a - b) for a, b in zip(actual, expected)) <= 18:
                matches += 1
        if matches >= 5:
            return scale
    return None


def registration_dialog_visible(image):
    return registration_dialog_scale(image) is not None


class Desktop:
    def __init__(self, pid=None):
        self.u = ct.WinDLL("user32", use_last_error=True)
        self.k = ct.WinDLL("kernel32", use_last_error=True)
        self.callback = ct.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
        # Set signatures explicitly. HWND and process handles can be 64-bit.
        functions = [
            (self.u, "EnumWindows", wt.BOOL, [self.callback, wt.LPARAM]),
            (self.u, "GetWindowThreadProcessId", wt.DWORD, [wt.HWND, ct.POINTER(wt.DWORD)]),
            (self.u, "GetClassNameW", ct.c_int, [wt.HWND, wt.LPWSTR, ct.c_int]),
            (self.u, "PostMessageW", wt.BOOL, [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]),

            (self.u, "IsWindowVisible", wt.BOOL, [wt.HWND]),

            (self.u, "GetClientRect", wt.BOOL, [wt.HWND, ct.POINTER(wt.RECT)]),




            (self.u, "MapVirtualKeyW", wt.UINT, [wt.UINT, wt.UINT]),

            (self.k, "GetCurrentThreadId", wt.DWORD, []),
            (self.k, "OpenProcess", wt.HANDLE, [wt.DWORD, wt.BOOL, wt.DWORD]),
            (self.k, "QueryFullProcessImageNameW", wt.BOOL,
             [wt.HANDLE, wt.DWORD, wt.LPWSTR, ct.POINTER(wt.DWORD)]),
            (self.k, "CloseHandle", wt.BOOL, [wt.HANDLE]),
        ]
        for library, name, result, args in functions:
            fn = getattr(library, name)
            fn.restype, fn.argtypes = result, args
        try:
            self.u.SetProcessDpiAwarenessContext(ct.c_void_p(-4))
        except AttributeError:
            self.u.SetProcessDPIAware()
        self.pid = pid
        self.hwnd = None

    def is_canvas(self, hwnd):
        buf = ct.create_unicode_buffer(64)
        return self.u.GetClassNameW(hwnd, buf, len(buf)) > 0 and buf.value == "Canvas"

    def candidates(self):
        found = []

        @self.callback
        def visit(hwnd, _):
            if not self.u.IsWindowVisible(hwnd):
                return True
            pid = wt.DWORD()
            self.u.GetWindowThreadProcessId(hwnd, ct.byref(pid))
            if self.pid is not None and pid.value != self.pid:
                return True
            handle = self.k.OpenProcess(0x1000, False, pid.value)
            if not handle:
                return True
            try:
                buffer = ct.create_unicode_buffer(2048)
                size = wt.DWORD(len(buffer))
                if not self.k.QueryFullProcessImageNameW(handle, 0, buffer, ct.byref(size)):
                    return True
                if Path(buffer.value).name.casefold() != "sporeapp.exe":
                    return True
                if not self.is_canvas(hwnd):
                    return True
                rect = wt.RECT()
                if self.u.GetClientRect(hwnd, ct.byref(rect)):
                    found.append((rect.right * rect.bottom, hwnd, pid.value))
            finally:
                self.k.CloseHandle(handle)
            return True

        self.u.EnumWindows(visit, 0)
        if len({pid for _, _, pid in found}) > 1:
            raise RuntimeError("Multiple Spore processes are visible. Select the intended one with --pid.")
        return sorted(found, reverse=True)

    @contextmanager
    def held(self, *keys):
        pressed = []
        try:
            for key in keys:
                self.key(key, True)
                pressed.append(key)
            yield
        finally:
            for key in reversed(pressed):
                self.key(key, False)

    def tap(self, key):
        with self.held(key):
            time.sleep(.18)
        time.sleep(.15)

class BackgroundCanvas(Desktop):
    def __init__(self, pid, directory, deadline):
        super().__init__(pid)
        self.directory, self.deadline = directory, deadline

    def check_target(self):
        owner = wt.DWORD()
        self.u.GetWindowThreadProcessId(self.hwnd, ct.byref(owner))
        if not self.pid or owner.value != self.pid or not self.is_canvas(self.hwnd):
            raise RuntimeError("The verified SporeApp.exe Canvas window closed or changed owner.")

    def key(self, name, down):
        self.check_target()
        vk = KEYS[name] if name in KEYS else ord(name)
        scan = self.u.MapVirtualKeyW(vk, 0) & 0xFF
        bits = 1 | (scan << 16) | (int(name in EXTENDED_KEYS) << 24)
        if not down:
            bits |= (1 << 30) | (1 << 31)
        if not self.u.PostMessageW(self.hwnd, 0x100 if down else 0x101, vk, bits):
            raise ct.WinError(ct.get_last_error())

    @contextmanager
    def hold_action(self,index):
        self.check_target()
        rect=wt.RECT()
        if not self.u.GetClientRect(self.hwnd,ct.byref(rect)):raise ct.WinError(ct.get_last_error())
        scale=min(1.8,max(.56,min(rect.right/1080,rect.bottom/720)))
        x=int(rect.right*.5+(-192+95*index)*scale)
        y=int(rect.bottom-41*scale)
        point=x|(y<<16)
        self.u.PostMessageW(self.hwnd,0x200,0,point)
        if not self.u.PostMessageW(self.hwnd,0x201,1,point):raise ct.WinError(ct.get_last_error())
        try:yield
        finally:self.u.PostMessageW(self.hwnd,0x202,0,point)

    def click_point(self,x,y):
        self.check_target()
        rect = wt.RECT()
        if not self.u.GetClientRect(self.hwnd, ct.byref(rect)):
            raise ct.WinError(ct.get_last_error())
        point = int(x) | (int(y) << 16)
        self.u.PostMessageW(self.hwnd,0x200,0,point)
        for message, buttons in ((0x201, 1), (0x202, 0)):
            if not self.u.PostMessageW(self.hwnd, message, buttons, point):
                raise ct.WinError(ct.get_last_error())
            time.sleep(.12)

    def image(self):
        self.check_target()
        nonce = secrets.token_hex(8)
        request = self.directory / "capture.request"
        pending = self.directory / ("capture-" + nonce + ".request")
        bitmap = self.directory / ("capture-" + nonce + ".bmp")
        if bitmap.exists():
            raise RuntimeError("A capture already exists with the new request nonce.")
        published = False
        with pending.open("x", encoding="ascii") as f:
            f.write(nonce)
        try:
            earliest = pending.stat().st_mtime_ns
            # On Windows rename fails if an existing request owns this mailbox.
            until = min(self.deadline, time.monotonic() + 12)
            while True:
                try:
                    pending.rename(request)
                    break
                except FileExistsError:
                    self.check_target()
                    if time.monotonic() >= until:
                        raise TimeoutError("Spore capture mailbox remained busy") from None
                    time.sleep(.025)
            published = True
            until = min(self.deadline, time.monotonic() + 12)
            issue = "the renderer has not written the requested BMP"
            while time.monotonic() < until:
                self.check_target()
                try:
                    if bitmap.stat().st_mtime_ns < earliest:
                        issue = "the BMP predates its request"
                    else:
                        with Image.open(bitmap, formats=["BMP"]) as frame:
                            return frame.convert("RGB")
                except FileNotFoundError:
                    pass
                except (OSError, ValueError) as exc:
                    issue = str(exc)  # Writer can still be completing a large BMP.
                time.sleep(.08)
            raise TimeoutError(f"Spore frame capture {nonce} failed: {issue}")
        finally:
            pending.unlink(missing_ok=True)
            if published:
                try:
                    if request.read_text(encoding="ascii").strip() == nonce:
                        request.unlink(missing_ok=True)
                except FileNotFoundError:
                    pass
                bitmap.unlink(missing_ok=True)



FIELDS = """tick event active rendered clock phase target selected shore distance aligned docked adaptation dna party missions imports_home imports_away home_port other_port flight progress deliveries history native animated skin zoom focus editor kind amount test fast water destination roads food ore chart1 chart2 charter1 charter2 sailing field intro coast refuge rescue_distance evacuated shielded seeded restored sun_distance menu_button menu_x menu_y harvest skiff_travel heat moisture assistance assistance_ready dock_home stray""".split()


class Campaign:
    def __init__(self, output, pid=None):
        self.root = Path(os.environ["LOCALAPPDATA"]) / "SporeLivingPlanet"
        self.output = output
        output.mkdir(parents=True, exist_ok=True)
        self.trace = self.root / "sector-session.tsv"
        self.pos = self.trace.stat().st_size if self.trace.exists() else 0
        self.buffer = ""
        self.last = None
        self.start = time.monotonic()
        self.deadline = self.start + 1500
        self.canvas = BackgroundCanvas(pid, self.root, self.deadline)
        self.notes = []
        self.finished_gameplay = None
        self.speed = 1
        self.stage_start = None
        self.passed = False
        self.step = "startup"

    def row(self):
        if self.trace.exists():
            with self.trace.open(encoding="ascii") as file:
                file.seek(self.pos)
                text = self.buffer + file.read()
                self.pos = file.tell()
            *lines, self.buffer = text.split("\n")
            for line in lines:
                vals = line.strip().split("\t")
                if len(vals) != len(FIELDS):
                    continue
                self.last = SimpleNamespace(**{k: (v if k == "event" else float(v)) for k,v in zip(FIELDS,vals)})
                if self.last.active and self.last.stray:
                    raise RuntimeError("A resident escaped its scaled stage transform")
                if self.last.event in ("save_failed","invalid_save"):
                    raise RuntimeError(self.last.event)
        return self.last

    def wait(self, label, match, seconds=30):
        self.step = label
        until = min(self.deadline, time.monotonic() + seconds)
        while time.monotonic() < until:
            r = self.row()
            if r and match(r):
                return r
            time.sleep(.07)
        raise TimeoutError(label + " " + str(vars(self.last) if self.last else "no trace"))

    def mark(self, label, picture=True):
        r = self.row()
        print(label, round(r.clock,1), "s", flush=True)
        self.notes.append({"milestone":label,"wall_s":round(time.monotonic()-self.start,2),**vars(r)})
        if picture:
            img = self.canvas.image()
            if registration_dialog_visible(img) or max(ImageStat.Stat(img.resize((64,48))).stddev)<4:
                raise RuntimeError("Canvas obscured in " + label)
            img.save(self.output / (label+".png"))

    def key(self, key):
        self.canvas.tap(key)
        time.sleep(.16)
        return self.row()

    def menu(self):
        r=self.wait("galaxy menu",lambda r:r.event=="menu",100)
        until=time.monotonic()+65
        while time.monotonic()<until:
            img=self.canvas.image()
            width,height=img.size
            scale=height/720
            if registration_dialog_visible(img):
                # Dismiss only the stock offline-registration prompt. Do not persist the checkbox.
                confirm=img.getpixel((round(width/2+220*scale),round(height/2+39*scale)))
                if confirm[0]>110 and confirm[1]>85 and confirm[2]<95:
                    self.canvas.click_point(width/2+220*scale,height/2+42*scale)
                else:self.canvas.click_point(width/2+355*scale,height/2-226*scale)
            else:
                rail=img.crop((6,round(77*scale),round(61*scale),round(152*scale)))
                is_highlighted=any(r>170 and g>145 and b<125 for r,g,b in rail.getdata())
                if is_highlighted:
                    return self.wait("stock stage button",lambda r:r.event=="menu" and r.menu_button,15)
            time.sleep(.5)
        raise TimeoutError("Spore did not show its galaxy menu")

    def tour(self, form, fresh):
        until = time.monotonic()+100
        while time.monotonic()<until:
            windows = self.canvas.candidates()
            if windows:
                _, self.canvas.hwnd,self.canvas.pid=windows[0]
                break
            time.sleep(.25)
        self.menu()
        self.mark("00-menu")
        self.stage_start=time.monotonic()
        if fresh:
            self.key("F9")
        else:
            self.canvas.click_point(self.row().menu_x,self.row().menu_y)
        r=self.wait("intro",lambda r:r.active and r.intro>0 and r.rendered>2,30)
        if not r.test: raise RuntimeError("E2E requires isolated sector-test.flag")
        self.speed=18 if r.fast else 1
        self.mark("01-intro")
        if r.fast:self.key("ENTER")
        self.wait("playing",lambda r:r.active and not r.intro,25)
        self.key("3");self.key("T");self.key("1");self.key("R")
        self.key("Z")
        self.wait("surface and explorers",lambda r:r.zoom>2.9 and r.destination==0 and r.native>0 and r.animated>0 and r.skin==1,20)
        self.mark("02-settlement")
        self.wait("first road and DNA",lambda r:r.dna>=25,150/self.speed+12)
        self.key("Z");self.key("M")
        self.wait("editor",lambda r:r.editor)
        self.mark("03-evolution")
        self.key(str(form))
        self.wait("organ",lambda r:r.adaptation==form)
        if form==2:self.key("TAB")
        for order in (0,1):
            r=self.row(); peer=int(r.target)
            if peer==2 and not int(r.roads)&4:
                self.key("3");self.key("T");self.key("R");self.key("C")
                self.wait("mineral road",lambda s:int(s.roads)&4,190/self.speed+10)
            self.contact(peer,order)
            if self.row().phase==15:
                self.help_neighbour()
            else:
                self.exchange(peer,order)
            if 11<=self.row().phase<=14:
                self.disaster()
                if not self.row().docked:self.contact(peer,order)
                self.exchange(peer,order)
            if not self.row().docked and not getattr(self.row(),"chart"+str(peer)):self.contact(peer,order)
            self.survey(peer)
            if 11<=self.row().phase<=14:self.disaster()
            self.mark(f"07-chart-{peer}")
            if order==0:self.key("TAB")
        self.wait("autonomous launch",lambda r:r.flight,120/self.speed+15)
        self.mark("08-cargo")
        departure=self.row()
        r=self.key("ESC")
        self.menu()
        self.canvas.click_point(self.row().menu_x,self.row().menu_y)
        r=self.wait("resume in flight",lambda r:r.active and r.flight,15)
        if not r.amount or r.kind not in (1,2) or (r.kind,r.amount)!=(departure.kind,departure.amount) or r.progress<departure.progress:
            raise AssertionError("Cargo manifest/progress changed while reloading in flight")
        self.key("V")
        if self.row().flight:self.mark("08b-freighter")
        self.wait("autonomous delivery",lambda r:r.phase==7,110/self.speed+15)
        self.finished_gameplay = time.monotonic()
        self.mark("09-arrival")
        self.key("J");self.mark("10-chronicle")
        self.key("J");self.key("ESC")
        self.wait("final main menu",lambda r:r.event=="menu",45)
        self.passed=True

    def navigate(self,label,arrived,timeout):
        until=time.monotonic()+timeout
        next_order=0
        while time.monotonic()<until:
            row=self.row()
            if arrived(row):return row
            if not row.sailing and time.monotonic()>=next_order:
                self.key("W")
                next_order=time.monotonic()+2
            time.sleep(.12)
        raise TimeoutError(label+" "+str(vars(self.row())))

    def disaster(self):
        r=self.row()
        if r.docked:self.key("X")
        self.mark("07b-frost")
        if not r.evacuated:
            shore=3 if int(self.row().coast)!=3 else 2
            self.key(str(shore+1));self.key("T");self.key("R");self.key("R");self.key("C")
            self.wait("residents escaping the ice",lambda r:r.refuge>=0,15)
            self.key("Z");self.mark("07c-refuge");self.key("Z")
            self.wait("evacuation",lambda r:r.evacuated,220/self.speed+15)
        if not self.row().shielded:
            self.navigate("rescue range",lambda r:r.rescue_distance<2.18,250/self.speed+10)
            self.key("G");self.wait("scientists rescued",lambda r:r.shielded)
            self.mark("07d-skiff")
        if not self.row().seeded:
            self.navigate("warm current",lambda r:r.sun_distance<3.4,260/self.speed+12)
            self.key(str(int(self.row().coast)+1))
            for attempt in range(100):
                if attempt in (0,5):self.key("T");self.key("R")
                self.key("E")
                if self.row().seeded:break
            self.wait("port reseeded",lambda r:r.seeded,15)
        self.wait("two harvests",lambda r:r.harvest>=2,190/self.speed+15)
        peer=int(self.row().target)
        if not self.row().docked:self.contact(peer,2)
        self.key("E")
        self.wait("traffic restored",lambda r:r.restored,90/self.speed+15)
        self.mark("07e-reopening")

    def contact(self,peer,order):
        cutoff=3.35 if self.row().adaptation==2 else 2.95
        for attempt in range(7):
            self.navigate("approach inhabited shores",
                          lambda r:r.distance<cutoff-.05 and not r.sailing,220/self.speed+15)
            self.key(str(int(self.row().shore)+1))
            with (self.canvas.hold_action(2) if order<2 and self.row().phase==2 else self.canvas.held("Q")):
                until=time.monotonic()+min(13,30/self.speed+4)
                while time.monotonic()<until:
                    row=self.row()
                    if row.aligned and row.distance<cutoff:
                        self.key("B")
                        break
                    if row.shore!=row.selected or row.distance>=cutoff:break
                    time.sleep(.09)
            if self.row().docked:
                self.mark(f"04-contact-{peer}" if order<2 else "07f-relief-port")
                return
        raise TimeoutError("Could not keep the inhabited shores aligned")

    def help_neighbour(self):
        row=self.wait("physical encounter",lambda r:r.phase==15)
        self.key(str(int(row.dock_home)+1))
        before=self.row().assistance
        self.mark("06-encounter")
        assert self.row().assistance==before
        captured=False
        with self.canvas.held("SPACE"):
            until=time.monotonic()+110/self.speed+22
            while time.monotonic()<until:
                row=self.row()
                if 11<=row.phase<=14 and row.assistance==1:break
                if not row.assistance_ready:
                    self.key("T" if row.adaptation==1 or row.heat<.34 else "R")
                if not captured and .15<row.assistance<.85:
                    self.mark("06-organ-in-use")
                    captured=True
                time.sleep(.08)
            else:raise TimeoutError(f"Assistance stalled {vars(self.row())}")
        assert captured
        self.mark("06-assisted",False)

    def exchange(self,peer,order):
        export="G" if peer==1 else "F"
        imp="F" if peer==1 else "G"
        for attempt in range(65):
            r=self.row()
            if 11<=r.phase<=14:return
            # Finish the port at each end; the supplies have a real consignee.
            if r.home_port>=.999 and r.other_port>=.999 and getattr(r,"charter"+str(peer)):
                return
            if r.party:
                self.wait("expedition returns",lambda s:not s.party,55/self.speed+8)
                continue
            first_crew=not int(r.missions)&1
            if first_crew and r.focus!=0:
                self.key("V")
                self.wait("home before embarking",lambda frame:frame.focus==0,3)
            if first_crew:key="E"
            elif r.imports_away<15:key=export
            elif r.imports_home<15 or r.field==3:key=imp
            else:
                if r.field==2 and not any(n["milestone"]==f"06-field-{peer}" for n in self.notes):
                    self.key("V");self.key("Z");self.mark(f"06-field-{peer}");self.key("Z");self.key("V")
                # Observe harbour and camp work while crews build.
                time.sleep(4/self.speed+.22)
                continue
            self.key(key)
            if first_crew and self.row().party:
                self.key("V")
                self.wait("embarked",lambda r:r.focus==2,4)
                self.mark(f"05-caravan-{peer}")
        raise RuntimeError("Supply or construction stalled "+str(vars(self.row())))

    def survey(self,peer):
        self.key("X");self.wait("undocked",lambda r:not r.docked)
        self.key("S");self.wait("survey altitude",lambda r:6<=r.distance<=12 and not r.sailing,60/self.speed+12)
        self.key(str(1 if peer==1 else 3))
        with self.canvas.held("Q"):
            for _ in range(16):
                self.key("B")
                if getattr(self.row(),"chart"+str(peer)):return
        raise RuntimeError("Chart unsurveyed")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",type=Path,required=True)
    parser.add_argument("--pid", type=int, help="Reuse the specified Spore test process")
    parser.add_argument("--form",type=int,choices=(1,2),default=1)
    parser.add_argument("--fresh",action="store_true",help="Use new-sector entry, retaining all old slots")
    args=parse_game_args(parser)
    run=Campaign(args.output,args.pid)
    try:
        run.tour(args.form,args.fresh)
    except Exception as error:
        run.notes.append({"error":str(error),"step":run.step})
        print(str(error),flush=True)
        if run.canvas.hwnd:
            try:run.canvas.image().save(run.output/"failure.png")
            except (OSError,RuntimeError):pass
    finally:
        (run.output/"results.json").write_text(json.dumps({"passed":run.passed,"speed":run.speed,"elapsed_s":round(time.monotonic()-run.start,2),
            "menu_to_delivery_s":round(run.finished_gameplay-run.stage_start,2) if run.finished_gameplay else None,
            "checks":run.notes},indent=2),encoding="utf-8")
    return 0 if run.passed else 1

if __name__=="__main__":
    raise SystemExit(main())
