from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from atlas_trace import AtlasTrace


class AtlasTraceChecks(unittest.TestCase):
    def test_flood_diagnostic_must_be_new_and_complete(self):
        diagnostic = "Суша не найдена."
        encoded = diagnostic.encode("utf8")
        with TemporaryDirectory() as temp:
            path = Path(temp) / "galaxy-atlas.tsv"
            path.write_bytes(b"1\t" + encoded + b"\r\n2")
            trace = AtlasTrace(path)
            with path.open("ab", buffering=0) as log:
                log.write(b"\t" + encoded + b"\r\n3\twrong diagnostic\r\n")
                self.assertNotIn(diagnostic, trace.events())
                log.write(b"4\t" + encoded[:1])
                self.assertNotIn(diagnostic, trace.events())
                log.write(encoded[1:])
                self.assertNotIn(diagnostic, trace.events())
                log.write(b"\r\n")
                self.assertIn(diagnostic, trace.events())

    def test_first_action_can_create_the_trace(self):
        with TemporaryDirectory() as temp:
            path = Path(temp) / "galaxy-atlas.tsv"
            trace = AtlasTrace(path)
            self.assertEqual(trace.events(), [])
            path.write_bytes(b"1\tatlas-terraformed\n")
            self.assertEqual(trace.events(), ["atlas-terraformed"])
