"""Play both Living Planet flight routes using Spore's own window."""

import argparse
import ctypes as ct
from ctypes import wintypes as wt
from enum import IntEnum
import json
import math
import time

from e2e import parse_game_args
from evolution_e2e import FILE_SHARE_READ, FILE_SHARE_WRITE, GENERIC_READ, INVALID_HANDLE_VALUE, OPEN_EXISTING
from first_season_e2e import Test, orientation


class Phase(IntEnum):
    CATCH_SHIP = 0
    EVOLVE = 1
    TRIAL = 2
    RENDEZVOUS = 3
    RESCUED = 4
    FREE_PLAY = 5


class FlightTest(Test):
    def phase(self, expected, timeout=15):
        return self.wait(expected.name, lambda r: r.active and r.intro < 0 and r.flight_phase == expected, timeout)

    def newer(self, row):
        return self.wait('simulation advanced', lambda r: r.tick > row.tick, 5)

    def distance(self, row):
        return math.hypot(row.flight_tx - row.flight_x, row.flight_ty - row.flight_y)

    def chase(self, done, *, pulse=True):
        with self.canvas.held(*(['E'] if pulse else [])):
            return self.steer(done)

    def steer(self, done):
        deadline = time.monotonic() + 45
        while time.monotonic() < deadline:
            row = self.row()
            if done(row):
                return row
            dx, dy = row.flight_tx - row.flight_x, row.flight_ty - row.flight_y
            keys = ['D' if dx > 0 else 'A'] if abs(dx) > 25 else []
            if abs(dy) > 25:
                keys.append('S' if dy > 0 else 'W')
            if math.hypot(dx, dy) > 200:
                keys.append('SPACE')
            with self.canvas.held(*keys):
                row = self.newer(row)
        raise TimeoutError('could not catch moving target', vars(row))

    def locked_rescue(self):
        prefix = 'qa-fast-first-season-' if self.row().fast else 'qa-first-season-'
        slot = max(self.directory.glob(prefix + '*.sav'), key=lambda path: path.stat().st_mtime_ns)
        open_file = self.canvas.k.CreateFileW
        open_file.restype = wt.HANDLE
        open_file.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ct.c_void_p, wt.DWORD, wt.DWORD, wt.HANDLE]
        handle = open_file(str(slot), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, None, OPEN_EXISTING, 0, None)
        if handle == INVALID_HANDLE_VALUE:
            raise ct.WinError(ct.get_last_error())
        self.allow_save_failure = True
        try:
            self.action('flight_rescue')
            failed = self.wait('rescue can be retried', lambda r: r.flight_retry and r.flight_phase == Phase.RENDEZVOUS)
            assert failed.flight_continue is None
            self.screenshot('06-rescue-retry')
        finally:
            self.canvas.k.CloseHandle(handle)
            self.row()
            self.allow_save_failure = False

    def test(self):
        startup = time.monotonic() + 30
        candidates = self.canvas.candidates()
        while not candidates and time.monotonic() < startup:
            time.sleep(.25)
            candidates = self.canvas.candidates()
        if not candidates:
            raise RuntimeError('Open Spore with the isolated QA flags')
        _, self.canvas.hwnd, self.canvas.pid = candidates[0]
        if self.args.legacy_first:
            self.open('continue_game')
            self.wait('previous campaign still opens', lambda r: r.active and not hasattr(r, 'flight_phase'), 30)
            self.screenshot('00-previous-campaign')
            self.canvas.tap('ESC')
            self.menu()
        self.open('new')
        launch = self.wait('intro', lambda r: r.active and r.intro == 0, 35)
        assert launch.native_skin == 1 or self.wait('skin', lambda r: r.native_skin == 1)
        self.action('intro_next')
        self.wait('seed falls', lambda r: r.intro == 1)
        self.screenshot('01-falling-seed')
        self.canvas.tap('ENTER')
        self.wait('planet awakens', lambda r: r.intro == 2)
        self.action('intro_next')
        start = self.phase(Phase.CATCH_SHIP)
        assert not start.editing and self.distance(start) > start.flight_range
        self.canvas.tap('E')
        assert self.phase(Phase.CATCH_SHIP).flight_count == 0
        with self.canvas.held('RIGHT', 'SPACE'):
            moved = self.wait('planet moves from the opening orbit', lambda r: r.flight_x > start.flight_x + 48, 8)
        assert moved.flight_phase == Phase.CATCH_SHIP
        self.screenshot('02-direct-flight')
        self.chase(lambda r: r.flight_phase == Phase.EVOLVE)
        self.screenshot('03-evolution')
        self.action('flight_edit')
        editor = self.wait('planet editor opens', lambda r: r.editing, 8)
        self.canvas.drag((editor.width*.51, editor.height*.42), (editor.width*.61, editor.height*.49))
        turned = self.newer(editor)
        assert math.dist(orientation(editor), orientation(turned)) > .07
        self.screenshot('04-editor-camera')
        self.canvas.tap('ENTER')
        self.wait('editor returns to organ choice', lambda r: not r.editing and r.flight_phase == Phase.EVOLVE)
        root = self.args.organ == 'roots'
        if root:
            self.action('flight_roots')
        else:
            self.canvas.tap('2')
        trial = self.phase(Phase.TRIAL)
        assert trial.flight_organ == (1 if root else 2)
        assert trial.flight_range == (92 if root else 148)
        first = self.chase(lambda r: r.flight_count == 1)
        self.screenshot('05-organ-trial')
        self.canvas.tap('ESC')
        self.menu()
        self.open('continue_game')
        restored = self.phase(Phase.TRIAL)
        assert restored.flight_count == first.flight_count and restored.flight_organ == trial.flight_organ
        self.chase(lambda r: r.flight_phase == Phase.RENDEZVOUS)
        rendezvous = self.phase(Phase.RENDEZVOUS)
        assert rendezvous.flight_count == 3 and rendezvous.flight_score == 3
        assert not rendezvous.flight_can_rescue and rendezvous.flight_rescue is None
        self.canvas.tap('E')
        assert self.phase(Phase.RENDEZVOUS).flight_count == 3
        self.chase(lambda r: r.flight_can_rescue and r.flight_rescue, pulse=False)
        if self.args.retry_rescue:
            self.locked_rescue()
        self.chase(lambda r: r.flight_can_rescue and r.flight_rescue, pulse=False)
        if root:
            button = self.action('flight_rescue').flight_rescue
            assert self.phase(Phase.RESCUED).flight_continue != button
            self.canvas.click_point(*button)
            assert self.phase(Phase.RESCUED).flight_continue
        else:
            self.canvas.tap('E')
            self.phase(Phase.RESCUED)
        self.screenshot('07-captain-rescued')
        self.action('flight_continue')
        self.phase(Phase.FREE_PLAY)
        self.screenshot('08-destinations')
        self.action('flight_cold' if root else 'flight_warm')
        star = 1 if root else 2
        self.wait('destination changes', lambda r: r.flight_star == star)
        self.chase(lambda r: r.flight_score > 3)
        self.screenshot('09-next-star')
        self.canvas.tap('ESC')
        self.menu()
        self.open('continue_game')
        restored = self.phase(Phase.FREE_PLAY)
        assert restored.flight_star == star and restored.flight_score > 3
        self.canvas.tap('ESC')
        self.menu()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--organ', choices=('roots','membrane'), required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--legacy-first', action='store_true')
    parser.add_argument('--retry-rescue', action='store_true')
    run = FlightTest(parse_game_args(parser))
    try:
        run.test()
        run.report['passed'] = True
    finally:
        (run.output / 'report.json').write_text(json.dumps(run.report, indent=2), encoding='utf-8')
