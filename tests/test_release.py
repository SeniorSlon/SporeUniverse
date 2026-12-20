from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

from tools import check_release
from tools.check_release import ROOT, check


class ReleaseChecks(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.manifest = self.root / "ModInfo.xml"
        self.template = (ROOT / "ModInfo.xml").read_text(encoding="utf8")
        self.set_version("4.8.43")
        (self.root / "README.md").write_text("Версия 4.8.43\n", encoding="utf8")
        (self.root / "README.en.md").write_text("Version 4.8.43\n", encoding="utf8")
        self.notes = self.root / "CHANGELOG.md"
        self.notes.write_text("## Не выпущено\n\n## 4.8.43\n\n- Fix repeat entry.\n", encoding="utf8")
        build = self.root / "build"
        build.mkdir()
        self.package = build / "LivingPlanet.sporemod"
        with ZipFile(self.package, "w") as archive:
            archive.write(self.manifest, self.manifest.name)
            for name in ["LivingPlanet.dll", "LivingPlanetDialogue.package"]:
                (build / name).write_bytes(b"test")
                archive.write(build / name, name)

    def set_version(self, version):
        import xml.etree.ElementTree as ET
        mod = ET.fromstring(self.template)
        mod.set("version", version)
        ET.ElementTree(mod).write(self.manifest, encoding="utf-8")

    def test_packaging_entrypoint(self):
        icons = Path("assets/ui/map-actions.png")
        (self.root / icons.parent).mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / icons, self.root / icons)
        for file in ["native_dialogue.py", "package.py"]:
            shutil.copyfile(ROOT / file, self.root / file)
        subprocess.run([sys.executable, str(self.root / "package.py")], check=True,
                       capture_output=True)
        check(self.root, "v4.8.43", self.package)
        with ZipFile(self.package) as archive:
            resources = archive.read("LivingPlanetDialogue.package")
        self.assertEqual(resources[:4], b"DBPF")
        count = struct.unpack_from("<I", resources, 36)[0]
        offset = struct.unpack_from("<I", resources, 64)[0] + 8
        entries = {}
        for i in range(count):
            kind, group, ident, start, _, length = struct.unpack_from("<6I", resources, offset + i * 28)
            entries[kind, group, ident] = resources[start:start + length]
        import native_dialogue as dialogue
        expected = (*dialogue.contact_resources(), dialogue.flora_paint_manifest(), dialogue.flora_editor_setup())
        self.assertEqual(count, 5)
        sprite = entries.pop((0x2F7D0004, 0x31A44893, 0xA135137A))
        self.assertEqual(sprite, (ROOT / icons).read_bytes())
        self.assertEqual(struct.unpack_from(">II", sprite, 16), (1143, 651))
        self.assertEqual(entries, {(kind, group, ident): data for kind, group, ident, data in expected})

    def test_wrong_mod_and_missing_unreleased_heading(self):
        self.manifest.write_text(self.template.replace("LivingPlanetStage", "Other"), encoding="utf8")
        with self.assertRaisesRegex(ValueError, "LivingPlanetStage"):
            check(self.root)
        self.set_version("4.8.43")
        self.notes.write_text("## 4.8.43", encoding="utf8")
        with self.assertRaisesRegex(ValueError, "Missing unreleased"):
            check(self.root)

    def test_missing_prerequisite(self):
        self.manifest.write_text(self.template.replace("<prerequisite>LivingPlanet.dll</prerequisite>", ""),
                                 encoding="utf8")
        with self.assertRaises(ValueError):
            check(self.root)

    def test_release(self):
        self.assertEqual(check(self.root, "v4.8.43", self.package), "4.8.43")

    def test_stale_player_guide(self):
        for filename, label in (("README.md", "Версия"), ("README.en.md", "Version")):
            with self.subTest(filename=filename):
                guide = self.root / filename
                guide.write_text(f"{label} 4.8.42", encoding="utf8")
                with self.assertRaises(ValueError) as error:
                    check(self.root, "v4.8.43")
                self.assertEqual(str(error.exception), f"{filename}: expected 4.8.43, found 4.8.42")
                guide.write_text(f"{label} 4.8.43", encoding="utf8")

    def test_noncanonical_version(self):
        for version in ["4.08.43", "4.8", "4.8.43.0", "4.8.43-preview"]:
            with self.subTest(version=version):
                self.set_version(version)
                with self.assertRaises(ValueError):
                    check(self.root)

    def test_mismatched_tag(self):
        with self.assertRaises(ValueError):
            check(self.root, "v4.8.42")

    def test_missing_release_notes(self):
        self.notes.write_text("## Не выпущено", encoding="utf8")
        with self.assertRaises(ValueError):
            check(self.root, "v4.8.43")

    def test_unreleased_work_cannot_reuse_old_tag(self):
        self.notes.write_text("## Не выпущено\n- Fix\n## 4.8.43\n- Old release", encoding="utf8")
        with self.assertRaisesRegex(ValueError, "unreleased entries"):
            check(self.root, "v4.8.43")

    def test_empty_release_section(self):
        self.notes.write_text("## Не выпущено\n## 4.8.43\n## 4.8.42\n- Old release", encoding="utf8")
        with self.assertRaisesRegex(ValueError, "Empty release notes"):
            check(self.root, "v4.8.43")

    def test_stale_manifest(self):
        self.set_version("4.8.44")
        with self.assertRaises(ValueError):
            check(self.root, package=self.package)

    def test_stale_dll(self):
        (self.root / "build/LivingPlanet.dll").write_bytes(b"changed")
        with self.assertRaises(ValueError):
            check(self.root, package=self.package)

    def test_extra_payload(self):
        with ZipFile(self.package, "a") as archive:
            archive.writestr("surprise.txt", b"extra")
        with self.assertRaises(ValueError):
            check(self.root, package=self.package)

class CandidateCheckout(unittest.TestCase):
    def test_candidate_stops_if_revision_changes_during_build(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(check_release, "ROOT", Path(tmp)):
            (Path(tmp) / "build").mkdir()
            (Path(tmp) / "build/LivingPlanet.dll").write_bytes(b"candidate")
            with patch.object(check_release, "candidate_revision", side_effect=["base", "new"]), \
                    patch.object(subprocess, "run") as run:
                with self.assertRaisesRegex(ValueError, "Revision changed"):
                    check_release.build_candidate()
                run.assert_called_once_with(["cmd", "/c", "build.cmd", "release", "dll-only"],
                                            cwd=Path(tmp), check=True)

    def test_checkout_worktree_and_nested_copy(self):
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp) / "Мод"
            linked = Path(tmp) / "Рабочая копия"
            subprocess.run(["git", "init", "-q", repo], check=True)
            subprocess.run(["git", "-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                            "commit", "--no-gpg-sign", "--allow-empty", "-qm", "fixture"], cwd=repo, check=True)
            subprocess.run(["git", "worktree", "add", "-q", "--detach", linked], cwd=repo, check=True)
            head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=repo).decode("ascii").strip()
            for root in (repo, linked):
                with self.subTest(root=root), patch.object(check_release, "ROOT", root):
                    self.assertEqual(check_release.candidate_revision(), head)

            nested = repo / "Копия"
            nested.mkdir()
            with patch.object(check_release, "ROOT", nested), patch.object(subprocess, "run", wraps=subprocess.run) as run:
                with self.assertRaisesRegex(ValueError, "own Git checkout"):
                    check_release.build_candidate()
                self.assertFalse(any(call.args[0][0] == "cmd" for call in run.call_args_list))
