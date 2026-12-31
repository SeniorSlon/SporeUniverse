from pathlib import Path
import shutil
from tempfile import TemporaryDirectory
import unittest

from atlas_replay import prepare_replay


class ReplayChecks(unittest.TestCase):
    def test_clean_and_interrupted_archives(self):
        stale = {
            "core-command", "core-command.tmp", "stars.tmp", "stars.tsv",
            "wheel-e2e.flag", "wheel-state.log", "capture-42.request",
            "lineage-hold-terrain.flag", "lineage-flat-heights.flag", "lineage-hud.request",
            "lineage-surface.request", "lineage-replay-system.request", "lineage-watch.request",
            "lineage-layer.request", "lineage-hud.bmp", "lineage-before.bmp", "lineage-after.bmp",
            "lineage-state.tsv", "lineage-watched.tsv", "galaxy-atlas.tsv", "core-state.log",
            "core-ship.log", "native-solar.tsv", "native-solar-launch.tsv", "native-solar-setup.tsv", "render-probe.tsv",
            "capture.request", "capture-42.bmp", "capture-42.bmp.tmp", "native-surface-capture.flag",
        }
        keep = {"galaxy-stage-42.sav", "plant-paints/blue.bmp", "atlas-clean-run/galaxy-stage-42.sav"}

        def snapshot(root):
            return {p.relative_to(root).as_posix(): p.read_bytes() for p in root.rglob("*") if p.is_file()}

        for interrupted in (False, True):
            with self.subTest(interrupted=interrupted), TemporaryDirectory() as root:
                source = Path(root) / "archive"
                for name in (keep | stale if interrupted else keep):
                    path = source / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_bytes(name.encode())
                original = snapshot(source)
                copy = shutil.copytree(source, Path(root) / "working")
                prepare_replay(copy)
                self.assertEqual(snapshot(copy), {name: original[name] for name in keep})
                for name in ("lineage-hold-terrain.flag", "lineage-hud.request"):
                    (copy / name).touch(exist_ok=False)
                self.assertEqual(snapshot(source), original)

    def test_unremovable_command_stops_preparation(self):
        with TemporaryDirectory() as root:
            command = Path(root) / "lineage-hud.request"
            command.mkdir()
            with self.assertRaises(OSError):
                prepare_replay(Path(root))
            self.assertTrue(command.is_dir())
