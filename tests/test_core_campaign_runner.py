from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch
from zipfile import ZipFile

import core_campaign_e2e as core


class CoreCampaignRunnerChecks(unittest.TestCase):
    def setUp(self):
        temporary = TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def test_release_uses_installer_dialogue_and_restores_original(self):
        package = "LivingPlanetDialogue.package"
        build = self.root / "build"
        build.mkdir()
        (build / "LivingPlanet-core-e2e.dll").write_bytes(b"probe")
        (build / package).write_bytes(b"stale loose build")
        installer = build / "LivingPlanet.sporemod"
        with ZipFile(installer, "w") as archive:
            archive.writestr(package, b"release candidate")

        fixture = self.root / "fixture"
        (fixture / "Spore").mkdir(parents=True)
        kit = self.root / "kit"
        (kit / "mLibs").mkdir(parents=True)
        data = self.root / "Data"
        data.mkdir()
        expansion = self.root / "DataEP1"
        expansion.mkdir()

        def data_directory(edition):
            return {"SPORE": data, "SPORE_EP1": expansion}[edition]

        for had_original, run_fails in [(True, False), (True, True), (False, False), (False, True)]:
            with self.subTest(had_original=had_original, run_fails=run_fails):
                target = (data if had_original else expansion) / package
                if had_original:
                    target.write_bytes(b"installed release")

                def inspect_active_package():
                    self.assertEqual(target.read_bytes(), b"release candidate")
                    if run_fails:
                        raise RuntimeError("fixture run failed")

                run = Mock(canvas=None)
                run.launch_stopped.return_value = True
                run.run.side_effect = inspect_active_package
                with (patch.multiple(core, ROOT=self.root, KIT=kit, PROFILE=self.root / "profile",
                                     ATLAS=self.root / "atlas"),
                      patch.object(core, "Run", return_value=run),
                      patch.object(core, "running", return_value=False),
                      patch.object(core, "spore_data_directory", side_effect=data_directory),
                      patch.object(core.time, "strftime", return_value=f"{had_original}-{run_fails}")):
                    if run_fails:
                        with self.assertRaisesRegex(RuntimeError, "fixture run failed"):
                            core.execute(fixture, built_probe=True, installer=installer)
                    else:
                        core.execute(fixture, built_probe=True, installer=installer)
                run.stop.assert_called_once()
                if had_original:
                    self.assertEqual(target.read_bytes(), b"installed release")
                    target.unlink()
                else:
                    self.assertFalse(target.exists())

    def test_release_refuses_ambiguous_or_interrupted_package_substitution(self):
        expansion = self.root / "DataEP1"
        expansion.mkdir()
        base = self.root / "Data"
        base.mkdir()
        installed = base / core.DIALOGUE_PACKAGE
        installed.write_bytes(b"base package")
        duplicate = expansion / core.DIALOGUE_PACKAGE
        duplicate.write_bytes(b"expansion package")
        with patch.object(core, "spore_data_directory", side_effect=[expansion, base]):
            with self.assertRaisesRegex(ValueError, "duplicate"):
                core.dialogue_installation()
        backup, _ = core.substitution_paths(installed)
        installed.rename(backup)
        with patch.object(core, "spore_data_directory", side_effect=[expansion, base]):
            with self.assertRaisesRegex(RuntimeError, "Recover the interrupted dialogue package"):
                core.dialogue_installation()
        self.assertEqual(backup.read_bytes(), b"base package")
        self.assertEqual(duplicate.read_bytes(), b"expansion package")

    def test_release_refuses_missing_or_empty_dialogue_package(self):
        archive_path = self.root / "LivingPlanet.sporemod"
        with ZipFile(archive_path, "w") as archive:
            archive.writestr("LivingPlanet.dll", b"release")
        with self.assertRaisesRegex(ValueError, "Expected one LivingPlanetDialogue.package"):
            core.installer_dialogue(archive_path)
        with ZipFile(archive_path, "a") as archive:
            archive.writestr(core.DIALOGUE_PACKAGE, b"")
        with self.assertRaisesRegex(ValueError, "Empty LivingPlanetDialogue.package"):
            core.installer_dialogue(archive_path)

    def test_after_decline_requires_new_manual_save_before_reload(self):
        log = self.root / "galaxy-atlas.tsv"
        save = self.root / "galaxy-stage-42.sav"
        for autosaved, result in ((False, b"atlas-manual-save"), (True, b"atlas-manual-save"),
                                  (True, b"atlas-save-failed"), (True, None)):
            with self.subTest(autosaved=autosaved, result=result):
                save.unlink(missing_ok=True)
                if autosaved:
                    save.write_bytes(b"already autosaved")
                log.write_bytes(b"1\tatlas-manual-save\n2\tatlas-save-failed\n3\tatlas-available\n")
                run = core.Run(self.root, self.root)
                run.start = Mock()
                run.until = Mock()
                run.space_ready = Mock()
                run.enter = Mock()
                run.canvas = Mock()
                run.stop = Mock()
                run.verify_reload = Mock()

                def click(x, y, *, atlas_hud=False):
                    if (x, y, atlas_hud) != (1093, 592, True) or result is None:
                        return
                    if result == b"atlas-manual-save":
                        save.write_bytes(b"manual change")
                    with log.open("ab") as stream:
                        stream.write(b"4\t" + result + b"\n")

                def poll(label, predicate):
                    if label != "return to menu" and not predicate():
                        raise TimeoutError(label)

                run.click = Mock(side_effect=click)
                with (patch.object(core, "ATLAS", self.root),
                      patch.object(core, "wait", side_effect=poll),
                      patch.object(core.time, "sleep")):
                    if result == b"atlas-manual-save":
                        run.after_decline("42", set())
                        run.verify_reload.assert_called_once_with("42", set())
                    else:
                        error_type = RuntimeError if result else TimeoutError
                        with self.assertRaisesRegex(error_type, "manual Atlas save.*42"):
                            run.after_decline("42", set())
                        run.verify_reload.assert_not_called()
                        run.click.assert_called_once()
