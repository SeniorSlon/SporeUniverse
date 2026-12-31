from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from build_sdk import ensure_library


class SdkCacheTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.sdk = Path(folder.name)
        self.library = self.sdk / "lib/Release/SporeModAPIBase.lib"
        self.library.parent.mkdir(parents=True)
        self.stamp = self.sdk / "sdk-cache.txt"
        runner = patch("build_sdk.subprocess.run")
        self.build = runner.start()
        self.addCleanup(runner.stop)
        self.build.side_effect = self.rebuild

    def rebuild(self, command, *, check):
        self.assertTrue(check)
        self.assertIn("/t:Rebuild", command)
        self.assertFalse(self.stamp.exists())
        self.assertFalse(self.library.exists())
        self.library.write_bytes(b"library")

    def test_cache_tracks_revision_and_output(self):
        self.library.write_bytes(b"legacy")
        for revision, calls in [("A", 1), ("A", 1), ("B", 2), ("B", 2)]:
            ensure_library(self.sdk, revision, self.stamp)
            self.assertEqual(self.build.call_count, calls)
        self.library.unlink()
        ensure_library(self.sdk, "B", self.stamp)
        self.assertEqual(self.build.call_count, 3)
        for calls, data in enumerate([b"", b"corrupt"], 4):
            self.library.write_bytes(data)
            ensure_library(self.sdk, "B", self.stamp)
            self.assertEqual(self.build.call_count, calls)

    def test_failure_invalidates_previous_success_even_on_rollback(self):
        ensure_library(self.sdk, "A", self.stamp)
        self.build.side_effect = subprocess.CalledProcessError(1, "msbuild")
        with self.assertRaises(subprocess.CalledProcessError):
            ensure_library(self.sdk, "B", self.stamp)
        self.assertFalse(self.stamp.exists())
        self.library.write_bytes(b"library")
        self.build.side_effect = self.rebuild
        ensure_library(self.sdk, "A", self.stamp)
        self.assertEqual(self.build.call_count, 3)

    def test_success_without_output_is_rejected(self):
        for effect in (None, lambda *a, **kw: self.library.touch()):
            self.build.side_effect = effect
            with self.assertRaisesRegex(RuntimeError, "Release Win32"):
                ensure_library(self.sdk, "A", self.stamp)
            self.assertFalse(self.stamp.exists())
