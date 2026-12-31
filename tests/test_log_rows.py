from pathlib import Path
import runpy
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import MagicMock, patch

from e2e import archived_home, complete_rows, core_state


class LogRows(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "trace"

    def append(self, data):
        with self.path.open("ab") as stream:
            stream.write(data)

    def test_last_complete_state(self):
        self.assertEqual(core_state(self.path), [""] * 7)
        self.append(b"map 0 0 0 1 42 8\r\nmap 0 0 0 1 42 1")
        self.assertEqual(core_state(self.path)[-1], "8")
        self.append(b"2\r")
        self.assertEqual(core_state(self.path)[-1], "8")
        self.append(b"\n")
        self.assertEqual(core_state(self.path)[-1], "12")
        self.append(b"bad row\n")
        self.assertEqual(core_state(self.path), [""] * 7)

    def test_archived_identity_requires_complete_first_row(self):
        self.append(b"map 0 0 0 1 42 1")
        with self.assertRaisesRegex(ValueError, "session-1.log"):
            archived_home(self.path)
        self.append(b"2\nmap 0 0 0 1 43 0\n")
        self.assertEqual(archived_home(self.path), "42")

    def test_append_during_skip_of_prior_session(self):
        self.append(b"old\xd0")
        with self.path.open("rb") as stream:
            reader = MagicMock(wraps=stream)
            reader.__iter__.side_effect = lambda: iter(stream)
            reader.__enter__.return_value = reader

            def append_after_eof():
                tail = stream.readline()
                with open(self.path, "ab") as out:
                    out.write(b"\xaf\nnext\n")
                return tail

            reader.readline.side_effect = append_after_eof
            with patch.object(Path, "open", return_value=reader):
                self.assertEqual(list(complete_rows(self.path, 4)), [])
        self.assertEqual(list(complete_rows(self.path, 4)), [(11, "next")])

    def test_session_boundary_and_partial_utf8(self):
        self.append(b"old")
        offset = self.path.stat().st_size
        self.append(b" tail\n\xd0")
        self.assertEqual(list(complete_rows(self.path, offset)), [])
        self.append(b"\xaf\n")
        self.assertEqual(list(complete_rows(self.path, offset)), [(self.path.stat().st_size, "Я")])

    def test_season_events_once_after_newline(self):
        # Load the real event parser without importing the Windows canvas or Pillow.
        canvas = SimpleNamespace(BackgroundCanvas=object, registration_dialog_scale=None)
        with patch.dict(sys.modules, game_e2e=canvas):
            season = runpy.run_path(str(Path(__file__).with_name("first_season_e2e.py")))
        driver = season["Test"]
        values = ["0"] * len(season["NUMERICAL"]) + ["-"] * len(season["CONTROLS"])

        def record(tick, event):
            fields = [str(tick), event, "1", "0", "0", "0"] + ["-"] * 4 + values
            return ("\t".join(fields) + "\r\n").encode()

        failure = record(2, "save_failed")
        for split in (0, 7, len(failure) - 1):
            with self.subTest(split=split):
                run = driver.__new__(driver)
                run.path, run.offset, run.state = self.path, 0, None
                run.events, run.allow_save_failure = {}, False
                self.path.write_bytes(record(1, "ready") + failure[:split])
                with patch.dict(driver.row.__globals__, read_row=MagicMock(wraps=season["read_row"])):
                    self.assertEqual(run.row().tick, 1)
                    self.assertEqual(run.row().tick, 1)
                    driver.row.__globals__["read_row"].assert_called_once()
                self.append(failure[split:] + record(3, "next"))
                with self.assertRaisesRegex(AssertionError, "save_failed"):
                    run.row()
                self.assertEqual(run.state.tick, 1)
                self.assertEqual(run.row().tick, 3)
                self.assertEqual(run.events, {"ready": 1, "next": 3})
                run.allow_save_failure = True
                self.append(record(4, "save_failed"))
                self.assertEqual(run.row().event, "save_failed")
                self.append(record(5, "invalid_save"))
                with self.assertRaisesRegex(AssertionError, "invalid_save"):
                    run.row()
                values[season["NUMERICAL"].index("stray")] = "1"
                self.append(record(6, "escaped"))
                with self.assertRaisesRegex(AssertionError, "escaped"):
                    run.row()
                values[season["NUMERICAL"].index("stray")] = "0"
