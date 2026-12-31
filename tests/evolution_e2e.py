"""Play the Living Planet prototype through the native Spore window."""

import argparse
import ctypes as ct
from ctypes import wintypes as wt
from enum import IntEnum
import json
import math
import time

from e2e import parse_game_args
from first_season_e2e import Test, orientation

GENERIC_READ = 0x80000000
FILE_SHARE_READ = 1
FILE_SHARE_WRITE = 2
OPEN_EXISTING = 3
INVALID_HANDLE_VALUE = ct.c_void_p(-1).value
WM_RBUTTONDOWN, WM_RBUTTONUP, WM_MOUSEMOVE, WM_CANCELMODE = 0x0204, 0x0205, 0x0200, 0x001F
MK_RBUTTON = 2


class Voyage(IntEnum):
    READY = 1
    FLIGHT = 2
    ARRIVED = 4
    RESCUED = 5
    FREE_PLAY = 6


class EvolutionTest(Test):
    def reject_rescue_when_slot_is_locked(self):
        prefix = 'qa-fast-first-season-' if self.row().fast else 'qa-first-season-'
        slot = max(self.directory.glob(prefix+'*.sav'), key=lambda path: path.stat().st_mtime_ns)
        open_file = self.canvas.k.CreateFileW
        open_file.restype = wt.HANDLE
        open_file.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ct.c_void_p, wt.DWORD, wt.DWORD, wt.HANDLE]
        handle = open_file(str(slot), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, None, OPEN_EXISTING, 0, None)
        if handle == INVALID_HANDLE_VALUE:
            raise ct.WinError(ct.get_last_error())
        self.allow_save_failure = True
        try:
            self.action('rescue_captain')
            row = self.wait('failure exposes retry and preserves arrival', lambda r: r.save_retry and r.voyage == Voyage.ARRIVED)
            assert row.continue_planet is None
            self.screenshot('07-rescue-save-retry')
        finally:
            self.canvas.k.CloseHandle(handle)
            self.row()
            self.allow_save_failure = False

    def pulse(self, routes):
        for route in routes:
            before = self.row()
            self.action(route)
            # Wait for input to reach the running window even when its forecast stays valid.
            self.wait('new forecast', lambda row: row.tick > before.tick)
            if self.row().advance:
                break
        self.window()

    def test(self):
        startup = time.monotonic() + 30
        candidates = self.canvas.candidates()
        while not candidates and time.monotonic() < startup:
            time.sleep(.25)
            candidates = self.canvas.candidates()
        if not candidates:
            raise RuntimeError('Open Spore through ModAPI with QA tracing enabled')
        _, self.canvas.hwnd, self.canvas.pid = candidates[0]
        if not self.args.start_active:
            self.open('new')
        row = self.wait('evolution opening', lambda r: r.active and r.intro == 0 and getattr(r, 'evolution', False), 30)
        first_frame = row.rendered
        row = self.wait('stage has rendered several frames', lambda r: r.rendered > first_frame + 10 and r.native_skin)
        self.start = time.monotonic()
        self.report['accelerated'] = bool(row.fast)
        if self.args.expect_size:
            assert (row.width, row.height) == tuple(map(int, self.args.expect_size.split('x')))
        membrane = self.args.organ == 'membrane'
        if membrane:
            self.action('intro_next')
            self.wait('seed falls', lambda r: r.intro == 1)
            time.sleep(.7)
            self.screenshot('01-seed-fall')
            opening = self.row()
            at = (opening.width*.53, opening.height*.40)
            self.canvas.drag(at, (at[0]+72, at[1]+17))
            self.wait('camera can move during the opening', lambda r: abs(orientation(r)[0]-orientation(opening)[0]) > .12)
            self.canvas.tap('ENTER')
            self.wait('planet awakens', lambda r: r.intro == 2)
            self.action('intro_next')
        else:
            self.action('intro_skip')
        self.wait('first playable frame', lambda r: r.intro == -1 and not r.editing and r.thaw)
        self.screenshot('02-awakening')
        self.action('thaw')
        self.ready_at(1)
        self.action('edit_face')
        self.wait('optional face editor', lambda r: r.editing)
        self.screenshot('02-face-editor')
        self.canvas.tap('ENTER')
        self.wait('return to the same surface', lambda r: not r.editing and r.chapter == 1)
        self.canvas.tap('R')
        row = self.wait('overview', lambda r: abs(r.tx) < .03 and abs(r.ty) < .03, 5)
        dimensions = (row.width, row.height)
        center = (row.width * .5, row.height * .5)
        original = orientation(row)
        self.canvas.drag(center, (center[0] + 100, center[1] + 32))
        rotated = self.wait('camera changes yaw and pitch', lambda r: abs(orientation(r)[0] - original[0]) > .15 and
                            abs(orientation(r)[1] - original[1]) > .07, 5)
        assert rotated.chapter == row.chapter and rotated.selected == row.selected and not rotated.moving
        self.canvas.tap('R')
        row = self.wait('reset returns to original yaw', lambda r: abs(orientation(r)[0] - original[0]) < .018, 5)
        if membrane:
            self.canvas.mouse(WM_RBUTTONDOWN, *center, MK_RBUTTON)
            self.canvas.mouse(WM_CANCELMODE, 0, 0)
            self.canvas.mouse(WM_MOUSEMOVE, center[0]+125, center[1]+50, MK_RBUTTON)
            self.canvas.mouse(WM_RBUTTONUP, center[0]+125, center[1]+50)
            after_cancel = self.wait('camera after canceled drag', lambda r: r.tick > row.tick)
            assert abs(orientation(after_cancel)[0]-original[0]) < .018
        distance = math.dist((row.ex, row.ey, row.ez), (row.tx, row.ty, row.tz))
        self.canvas.wheel(*center, 240)
        self.wait('wheel approaches surface', lambda r: math.dist((r.ex, r.ey, r.ez), (r.tx, r.ty, r.tz)) < distance - .3, 5)
        self.canvas.tap('1')
        self.wait('first region gets camera focus', lambda r: r.selected == 0 and math.hypot(r.tx, r.ty) > .65, 5)
        self.action('ridge_region')
        self.wait('region list switches to the Ridge', lambda r: r.selected == 2, 5)
        assert dimensions == (self.row().width, self.row().height)
        self.screenshot('03-camera-focus')

        for _ in range(2):
            self.pulse(('split',))
        self.ready_at(2)
        self.action('membrane' if membrane else 'roots_trail')
        self.wait('functional organ', lambda r: r.organ == (2 if membrane else 1))
        if membrane:
            self.action('store')
        self.pulse(('delta_priority',))
        if membrane:
            self.action('release')
        self.pulse(('terrace_priority',))
        self.screenshot('04-evolved-organ')

        for routes in (('split',), ('delta_priority',), ('terrace_priority',)):
            self.pulse(routes)
        for _ in range(2):
            self.pulse(('delta_priority',))
        row = self.ready_at(5)
        if row.refuge:
            self.action('return_home')
        for _ in range(2):
            self.pulse(('split',))
        row = self.ready_at(7)
        assert (row.choose_ridge if membrane else row.choose_ford) is None
        self.action('choose_ford' if membrane else 'choose_ridge')
        routes = ('terrace_priority','delta_priority','terrace_priority','split','delta_priority') if membrane else (
            'terrace_priority','split','delta_priority','terrace_priority','split')
        for route in routes:
            self.pulse((route,))
        row = self.wait('convoy delivered, propulsion grows', lambda r: r.voyage == Voyage.READY)
        assert row.rescue_captain is None
        if row.prepare_voyage:
            self.action('prepare_voyage')
        row = self.wait('crew prepared', lambda r: r.storage >= 2 if membrane else r.crew_sheltered)
        reserve = row.storage
        self.action('course_map')
        row = self.wait('course map opened', lambda r: r.map_open)
        self.action('sunlit')
        self.action('surface')
        self.wait('exit preview without moving', lambda r: not r.map_open and r.voyage == Voyage.READY and r.course == 0)
        self.action('course_map')
        self.action('shadow')
        self.canvas.drag((row.width*.36,row.height*.39),(row.width*.47,row.height*.43))
        self.wait('course overview rotates without moving planet', lambda r: abs(r.map_rotation) > .15 and r.course == 0)
        self.screenshot('05-course-preview')
        if membrane:
            self.action('impulse')
        else:
            self.canvas.tap('ENTER')
        self.wait('planet is in flight', lambda r: r.voyage == Voyage.FLIGHT and .12 < r.voyage_progress < .75, 8)
        self.screenshot('06-departed-orbit')
        if self.args.resume_midway:
            self.canvas.tap('ESC')
            self.menu()
            self.open('continue_game')
            self.wait('flight resumed or arrived', lambda r: r.active and r.voyage in (Voyage.FLIGHT, Voyage.ARRIVED), 30)
        row = self.wait('arrived at Steve', lambda r: r.voyage == Voyage.ARRIVED and not r.map_open, 100)
        assert row.course == 1 and row.voyage_progress == 1
        assert abs(row.storage - (reserve-2 if membrane else reserve)) < .001
        if not membrane:
            assert row.delta == 0 and row.terrace == 8
        self.screenshot('07-rendezvous')
        if self.args.retry_rescue_save:
            self.reject_rescue_when_slot_is_locked()
        rescue_point = self.action('rescue_captain').rescue_captain
        rescued = self.wait('captain rescued', lambda r: r.voyage == Voyage.RESCUED and not r.save_retry)
        self.canvas.click_point(*rescue_point)
        settled = self.wait('state after repeated input', lambda r: r.tick > rescued.tick)
        assert settled.voyage == Voyage.RESCUED and settled.continue_planet is not None
        self.screenshot('08-rescued')
        rescued_tick = self.row().tick
        self.canvas.tap('F6')
        self.wait('completion survives reload', lambda r: self.events.get('restored', 0) > rescued_tick and r.voyage == Voyage.RESCUED)
        self.action('continue_planet')
        self.wait('same planet in free play', lambda r: r.chapter == 8 and r.voyage == Voyage.FREE_PLAY)
        self.screenshot('09-free-planet')
        self.action('course_map')
        if membrane:
            self.action('cold')
            self.canvas.tap('TAB')
            self.wait('cancel preview without picking a star', lambda r: not r.map_open and r.star == 0)
            self.action('course_map')
        self.action('warm' if membrane else 'cold')
        self.wait('destination confirmation is visible', lambda r: r.select_star is not None)
        self.screenshot('10-star-choice')
        self.action('select_star')
        star = 2 if membrane else 1
        self.wait('star selected', lambda r: r.star == star)
        self.screenshot('09-next-star')
        self.canvas.tap('ESC')
        self.menu()
        self.open('continue_game')
        self.wait('free play and star survive galaxy reload', lambda r: r.active and r.voyage == Voyage.FREE_PLAY and r.star == star)
        self.canvas.tap('ESC')
        self.menu()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--organ', choices=('membrane','roots'), required=True)
    parser.add_argument('--expect-size')
    parser.add_argument('--resume-midway', action='store_true')
    parser.add_argument('--start-active', action='store_true', help='start at the first intro page after a manual wheel entry')
    parser.add_argument('--retry-rescue-save', action='store_true')
    parser.add_argument('--output', required=True)
    run = EvolutionTest(parse_game_args(parser))
    try:
        run.test()
        run.report['passed'] = True
    finally:
        (run.output / 'report.json').write_text(json.dumps(run.report, indent=2), encoding='utf-8')
