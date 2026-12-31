import io
import os
import subprocess
from pathlib import Path
import runpy
import sys
from types import SimpleNamespace
from unittest.mock import Mock, patch
import shutil
import struct
from tempfile import TemporaryDirectory
import unittest
from contextlib import nullcontext

from atlas_replay import check_surface, surface_home
from slot_card import slot_home


class SurfaceFixture(unittest.TestCase):
    def setUp(self):
        environment = patch.dict(os.environ)
        environment.start()
        self.addCleanup(environment.stop)
        os.environ.pop("SPORE_ATLAS_CLEAN_RUN", None)
        os.environ.pop("SPORE_ATLAS_RESUME_PLANET", None)
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.game = self.root / "Spore/Games/Game0"
        self.game.mkdir(parents=True)
        self.atlas = self.root / "SporeLivingPlanet"
        self.atlas.mkdir()
        self.slot = self.game / "Renamed.spo"
        self.save = self.atlas / "galaxy-stage-7012388.sav"

    def copy_slot(self):
        shutil.copyfile(Path(__file__).parent / "fixtures/segeld/Spore/Games/Game0/Segeld.spo", self.slot)

    def test_slot_and_campaign_identity(self):
        with self.assertRaisesRegex(ValueError, "Missing Space slot"):
            surface_home(self.root, 42)
        self.slot.write_bytes(b"DBPF")
        with self.assertRaisesRegex(ValueError, "Renamed.spo"):
            surface_home(self.root, 42)
        self.copy_slot()
        self.assertEqual(slot_home(self.slot), 7012388)
        other = self.atlas / "galaxy-stage-42.sav"
        other.write_bytes(b'GALAXY1 1\n42 "Ocean" 0.5 0.5 0 0 0 0 0 0 .5 1 0 0\n')
        with self.assertRaisesRegex(ValueError, "galaxy-stage-7012388"):
            surface_home(self.root, 42)
        other.rename(self.save)
        self.assertEqual(surface_home(self.root, 42), 7012388)
        with self.assertRaisesRegex(ValueError, "atlas-clean-run"):
            surface_home(self.root, 42, clean_run=True)
        clean = self.atlas / "atlas-clean-run"
        clean.mkdir()
        self.save.rename(clean / self.save.name)
        self.assertEqual(surface_home(self.root, 42, clean_run=True), 7012388)
        for value in ("1", ""):
            with self.subTest(clean=value), patch.dict(os.environ, {"SPORE_ATLAS_CLEAN_RUN": value}):
                self.assertEqual(check_surface(self.root, 42), 7012388)

    def test_truncated_index_after_snapshot(self):
        self.copy_slot()
        data = bytearray(self.slot.read_bytes())
        count, = struct.unpack_from("<I", data, 36)
        struct.pack_into("<I", data, 36, count + 1)
        self.slot.write_bytes(data)
        with self.assertRaisesRegex(ValueError, r"Renamed\.spo.*Incomplete DBPF index"):
            check_surface(self.root, 42)

    def test_access_error_names_the_busy_file_and_allows_retry(self):
        self.copy_slot()
        self.save.write_text('GALAXY1 1 42 "World" .5 .5 0 0 0 0 0 0 .5 1 0 0')
        original_open = Path.open
        for busy in (self.slot, self.save):
            def open_copy(path, *args, **kwargs):
                if path == busy:
                    raise PermissionError(13, "Permission denied", str(path))
                return original_open(path, *args, **kwargs)

            with self.subTest(busy=busy.name), patch.object(Path, "open", open_copy):
                with self.assertRaisesRegex(ValueError, "Permission denied.*check read permissions") as result:
                    check_surface(self.root, 42)
                self.assertIn(busy.name, str(result.exception))
                self.assertNotIn("Truncated slot", str(result.exception))
            self.assertEqual(check_surface(self.root, 42), 7012388)

    def test_valid_slot_does_not_depend_on_reopening_the_directory(self):
        self.copy_slot()
        self.save.write_text('GALAXY1 1 42 "World" .5 .5 0 0 0 0 0 0 .5 1 0 0')
        with patch.object(Path, "glob", side_effect=AssertionError("glob hides read errors")), patch(
            "atlas_replay.os.scandir", wraps=os.scandir
        ) as scans:
            self.assertEqual(check_surface(self.root, 42), 7012388)
            self.assertEqual(sum(Path(call.args[0]) == self.game for call in scans.call_args_list), 1)

    def test_access_error_while_checking_directories(self):
        scan = os.scandir

        def visit(folder):
            if Path(folder) == self.game:
                raise PermissionError(13, "Permission denied", str(folder))
            return scan(folder)

        with patch("atlas_replay.os.scandir", side_effect=visit):
            with self.assertRaisesRegex(ValueError, "Game0.*check read permissions"):
                check_surface(self.root, 42)

    def test_read_failure_without_filename_identifies_the_open_file(self):
        self.copy_slot()
        self.save.write_text('GALAXY1 1 42 "World" .5 .5 0 0 0 0 0 0 .5 1 0 0')
        original_open = Path.open
        for busy in (self.slot, self.save):
            def open_copy(path, *args, **kwargs):
                if path == busy:
                    # Windows byte-range locks can let open succeed and fail during read.
                    stream = Mock()
                    failure = PermissionError(13, "Permission denied")
                    stream.read.side_effect = failure
                    stream.__iter__ = Mock(side_effect=failure)
                    return nullcontext(stream)
                return original_open(path, *args, **kwargs)

            with self.subTest(busy=busy.name), patch.object(Path, "open", open_copy):
                with self.assertRaisesRegex(ValueError, "Permission denied.*check read permissions") as result:
                    check_surface(self.root, 42)
                self.assertIn(str(busy), str(result.exception))
            self.assertEqual(check_surface(self.root, 42), 7012388)

    def test_busy_neighbor_cannot_hide_an_ambiguous_planet(self):
        import e2e

        self.copy_slot()
        neighbor = self.game / "Second.spo"
        other_save = self.atlas / "galaxy-stage-7.sav"
        self.write_card(0x01654c05, path=neighbor, home=7)
        for save in (self.save, other_save):
            save.write_text('GALAXY1 1 42 "World" .5 .5 0 0 0 0 0 0 .5 1 0 0')
        script, main, core = self.load_cli()
        original_open = Path.open
        for busy, failure in ((neighbor, PermissionError), (other_save, OSError)):
            def open_copy(path, *args, **kwargs):
                if path == busy:
                    raise failure(5, "Read failed", str(path))
                return original_open(path, *args, **kwargs)

            with self.subTest(busy=busy.name), patch.object(Path, "open", open_copy), patch(
                "subprocess.run", side_effect=AssertionError("build started")
            ), patch("e2e_runner.clean_revision", side_effect=AssertionError("runner started")):
                direct = [script, "--surface-fixture", str(self.root), "--planet", "42"]
                with patch.object(sys, "argv", direct), patch.object(sys, "stderr", io.StringIO()) as errors:
                    with self.assertRaises(SystemExit) as result:
                        main()
                    self.assertEqual(result.exception.code, 2)
                    self.assertIn(busy.name, errors.getvalue())
                    core.profile_lock.assert_not_called()
                    core.substitute.assert_not_called()
                batch = ["e2e.py", "run", "wheel", "flood", "--surface", str(self.root), "--planet", "42"]
                with patch.object(sys, "argv", batch), self.assertRaisesRegex(ValueError, "Read failed") as result:
                    e2e.main()
                self.assertIn(busy.name, str(result.exception))
            with self.assertRaisesRegex(ValueError, "multiple campaigns"):
                check_surface(self.root, 42)

    def write_card(self, mode, *, path=None, home=7012388):
        # Keep the same home snapshot for both stages. Put the game header
        # last and vary the attribute table from the compressed Segeld fixture.
        snapshot = bytes.fromhex("057a58cf00000025") + struct.pack(">II", 0, home) + bytes(29)
        records = [(0x03275728, 0, 0x0179d304, snapshot)]
        if mode is not None:
            fields = struct.pack(">5I", 2, 0x04162d8a, 8, 0x04162d8c, 4) + bytes(8) + struct.pack(">I", mode)
            header = struct.pack(">II", 0x01a80d26, len(fields)) + fields
            records.append((0x01897c18, 0x01897c18, 0x01897c18, header))
        data = bytearray(96)
        index = bytearray(4)
        for kind, group, instance, record in records:
            index += struct.pack("<8I", kind, group, 0, instance, len(data), len(record), len(record), 0)
            data += record
        struct.pack_into("<II", data, 0, 0x46504244, 3)
        struct.pack_into("<III", data, 36, len(records), 0, len(index))
        struct.pack_into("<I", data, 64, len(data))
        (path or self.slot).write_bytes(data + index)

    def test_space_stage_required_before_build_and_profile_lock(self):
        import e2e

        self.save.write_text('GALAXY1 1 42 "World" .5 .5 0 0 0 0 0 0 .5 1 0 0')
        space, civilization = 0x01654c05, 0x01654c04
        self.write_card(space)
        self.assertEqual(check_surface(self.root, 42), 7012388)
        script, main, core = self.load_cli()
        with patch("subprocess.run", side_effect=AssertionError("build started")):
            for mode, reason in ((civilization, "not at the Space stage"), (None, "Missing saved game header")):
                self.write_card(mode)
                for flags in ([], ["--built-probe"], ["--coverage-probe", "coverage.dll"]):
                    direct = [script, "--surface-fixture", str(self.root), "--planet", "42", *flags]
                    with self.subTest(mode=mode, flags=flags), patch.object(sys, "argv", direct), patch.object(
                        sys, "stderr", io.StringIO()
                    ) as errors:
                        with self.assertRaises(SystemExit) as result:
                            main()
                        self.assertEqual(result.exception.code, 2)
                        self.assertIn(reason, errors.getvalue())
                        core.profile_lock.assert_not_called()
                        core.substitute.assert_not_called()
                batch = ["e2e.py", "run", "wheel", "landing", "--surface", str(self.root), "--planet", "42"]
                with patch.object(sys, "argv", batch), self.assertRaisesRegex(ValueError, reason):
                    e2e.main()

    def test_id_range_and_world_table(self):
        self.copy_slot()
        for planet in (-1, 0, 2**32):
            with self.subTest(planet=planet), self.assertRaisesRegex(ValueError, "uint32"):
                surface_home(self.root, planet)
        self.save.write_bytes(b'GALAXY1 1 4294967295 "World 42" 0.5 0.5 0 0 0 0 0 0 .5 1 0 0')
        self.assertEqual(surface_home(self.root, 2**32 - 1), 7012388)
        with self.assertRaisesRegex(ValueError, "Planet 42 absent"):
            surface_home(self.root, 42)

    def test_campaign_integer_limits_identify_the_save(self):
        self.copy_slot()
        fields = ' "World" .5 .5 0 0 0 0 0 0 .5 1 0 0'
        for too_large in ("4294967296", "9" * 5000):
            for count, key, reason in (("1", too_large, "planet ID"), (too_large, "42", "world count")):
                self.save.write_text(f"GALAXY1 {count} {key}{fields}")
                with self.subTest(length=len(too_large), field=reason), self.assertRaisesRegex(
                    ValueError, rf"Invalid {reason} in .*galaxy-stage-7012388\.sav"
                ):
                    check_surface(self.root, 42)
        padding = "0" * 5000
        self.save.write_text(f"GALAXY1 {padding}1 {padding}42{fields}")
        self.assertEqual(check_surface(self.root, 42), 7012388)

    def test_second_world_after_ecosystem_fields(self):
        self.copy_slot()
        fields = ' "World" .5 .5 0 0 0 0 0 0 .5 1 0 0 .5 0 0 0 0 42 0 0 0 17 0'
        branches = " 0 .5 .5 0 0" * 3
        for version, suffix in ((4, branches), (5, branches + " 0"), (6, branches + " 0"),
                                (7, branches + " 0 1"), (17, " 3"), (18, " 3")):
            with self.subTest(version=version):
                record = fields + suffix
                self.save.write_text(f"GALAXY{version} 2\n42{record}\n47{record}\n")
                self.assertEqual(surface_home(self.root, 47), 7012388)

    def test_active_profile_and_atlas_are_not_archives(self):
        for variable, name in (("APPDATA", "Spore"), ("LOCALAPPDATA", "SporeLivingPlanet")):
            with self.subTest(variable=variable), patch.dict("os.environ", {variable: str(self.root)}):
                with self.assertRaisesRegex(ValueError, f"offline copy of {name} "):
                    check_surface(self.root, 42)

    def link_to(self, link, target):
        if os.name == "nt":
            subprocess.run(["cmd", "/d", "/c", "mklink", "/J", str(link), str(target)],
                           check=True, capture_output=True)
            self.addCleanup(link.rmdir)
        else:
            link.symlink_to(target, target_is_directory=True)

    def test_nested_link_to_active_game_is_not_an_archive(self):
        active = self.root / "live"
        target = active / "Spore/Games/Game0"
        target.mkdir(parents=True)
        self.link_to(self.game.parent / "linked", target)
        with patch.dict("os.environ", {"APPDATA": str(active)}):
            with self.assertRaisesRegex(ValueError, "offline copy of Spore "):
                check_surface(self.root, 42)

    @unittest.skipUnless(os.name == "nt", "Windows short names")
    def test_short_name_cannot_hide_active_atlas(self):
        import ctypes

        active = self.root / "live"
        target = active / "SporeLivingPlanet"
        target.mkdir(parents=True)
        short = ctypes.create_unicode_buffer(32768)
        length = ctypes.windll.kernel32.GetShortPathNameW(str(target), short, len(short))
        if not 0 < length < len(short) or Path(short.value).name == target.name:
            self.skipTest("8.3 aliases are disabled on this volume")
        self.link_to(self.atlas / "link", Path(short.value))
        with patch.dict("os.environ", {"LOCALAPPDATA": str(active)}):
            with self.assertRaisesRegex(ValueError, "offline copy of SporeLivingPlanet "):
                check_surface(self.root, 42)

    def test_junction_chain_through_profile_is_not_offline(self):
        active = self.root / "live"
        profile = active / "Spore"
        profile.mkdir(parents=True)
        external = self.root / "external"
        external.mkdir()
        bridge = profile / "bridge"
        self.link_to(bridge, external)
        self.link_to(self.game / "link", bridge)
        with patch.dict("os.environ", {"APPDATA": str(active)}):
            with self.assertRaisesRegex(ValueError, "offline copy of Spore "):
                check_surface(self.root, 42)

    def test_legacy_and_modern_world_tables(self):
        self.copy_slot()
        world = '42 "Segeld" .5 .5 0 0 0 0 0 0 .5 1 0 0'
        lineage = " .5 0 0 0 0 42 0 0 0"
        self.save.write_text("GALAXY2 1 " + world + lineage + " 0")
        self.assertEqual(surface_home(self.root, 42), 7012388)
        self.save.write_text("GALAXY1 2 " + world + " " + world)
        with self.assertRaisesRegex(ValueError, "duplicate planet"):
            surface_home(self.root, 42)
        # Synthetic prefix and tail: only world IDs may match the target.
        self.save.write_text("GALAXY17 1\n" + world + lineage + " 17 0 3\n0\n1\n17 \"Home\" 0 0\n")
        self.assertEqual(surface_home(self.root, 42), 7012388)
        with self.assertRaisesRegex(ValueError, "Planet 17 absent"):
            surface_home(self.root, 17)
        (self.game / "Other.spo").touch()
        shutil.copyfile(self.save, self.atlas / "galaxy-stage-7.sav")
        with patch("atlas_replay.slot_home", side_effect=[7, 7012388]):
            with self.assertRaisesRegex(ValueError, "multiple campaigns"):
                surface_home(self.root, 42)

    def test_header_whitespace_matches_native_tokens(self):
        self.copy_slot()
        world = '42 "Ocean" .5 .5 0 0 0 0 0 0 .5 1 0 0'
        self.save.write_text("\n GALAXY1\n\t1  " + world)
        self.assertEqual(check_surface(self.root, 42), 7012388)
        self.save.write_text("GALAXY1 2 " + world + "\n" + world.replace("42", "43"))
        self.assertEqual(check_surface(self.root, 43), 7012388)
        for separator, reason in (("\u00a0", "Invalid world count"), ("\n\u00a0", "Invalid planet ID")):
            self.save.write_text("GALAXY1 1" + separator + world, encoding="utf8")
            with self.assertRaisesRegex(ValueError, reason):
                check_surface(self.root, 42)

    def test_invalid_raw_id_stops_batch_before_build(self):
        import e2e

        self.copy_slot()
        for version in (1, 17):
            fields = ' "A \\"quoted\\" world" .5 .5 0 0 0 0 0 0 .5 1 0 0'
            if version == 17:
                fields += " .5 0 0 0 0 42 0 0 0 17 0 3"
            for key in ('"42"', r"4\2", "４２", "٤٢"):
                self.save.write_text(f"GALAXY{version} 2\n1{fields}\n{key}{fields}\n", encoding="utf8")
                args = ["e2e.py", "run", "landing", "--surface", str(self.root), "--planet", "42"]
                with self.subTest(version=version, key=key), patch.object(sys, "argv", args), patch(
                    "subprocess.run", side_effect=AssertionError("build started")
                ), self.assertRaisesRegex(ValueError, "Invalid planet ID"):
                    e2e.main()

    def test_unclosed_name_cannot_supply_a_world_id(self):
        import e2e

        self.copy_slot()
        for version in (1, 17):
            fields = " .5 .5 0 0 0 0 0 0 .5 1 0 0"
            if version == 17:
                fields += " .5 0 0 0 0 42 0 0 0 17 0 3"
            self.save.write_text(f'GALAXY{version} 2\n1 "Ocean{fields}\n42 Beach{fields}\n')
            args = ["e2e.py", "run", "landing", "--surface", str(self.root), "--planet", "42"]
            with self.subTest(version=version), patch.object(sys, "argv", args), patch(
                "subprocess.run", side_effect=AssertionError("build started")
            ), self.assertRaisesRegex(ValueError, "Invalid quoted planet name"):
                e2e.main()

    def test_bad_header_and_incomplete_worlds(self):
        self.copy_slot()
        old = b'42 "Ocean" 0.5 0.5 0 0 0 0 0 0 0 0 0 0\n'
        for contents, reason in (
            (b"", "Invalid campaign header"),
            (b"GALAXY1 1\n42 \xff", "Invalid UTF-8 in .*galaxy-stage-7012388"),
            (b"GALAXY19 0\n", "Invalid campaign header"),
            (b"GALAXY1 1\n42", "Incomplete planet record"),
            (b"GALAXY17 1\n" + old, "Incomplete planet record"),
            (b"GALAXY18 1\n" + old, "Incomplete planet record"),
            (b"GALAXY1 1\n" + old.replace(b"0.5", b"0_0"), "Invalid planet data"),
            (b"GALAXY1 1\n" + old.replace(b"0.5", b"NaN"), "Invalid planet data"),
        ):
            with self.subTest(contents=contents):
                self.save.write_bytes(contents)
                with self.assertRaisesRegex(ValueError, reason):
                    surface_home(self.root, 42)

    def load_cli(self):
        pil = SimpleNamespace(Image=None, ImageChops=None)
        core = Mock(Run=object, ATLAS=self.root / "active", ROOT=self.root,
                    PROFILE=self.root / "profile", KIT=self.root / "kit")
        core.running.return_value = False
        script = str(Path(__file__).with_name("atlas_lineage_e2e.py"))
        with patch.dict(sys.modules, PIL=pil, core_campaign_e2e=core):
            return script, runpy.run_path(script)["main"], core

    def test_planet_help(self):
        import e2e

        script, main, _ = self.load_cli()
        for entry, command in ((main, [script]), (e2e.main, ["e2e.py", "run"])):
            with self.subTest(command=command), patch.object(sys, "argv", [*command, "--help"]), patch.object(
                sys, "stdout", io.StringIO()
            ) as help_text, self.assertRaises(SystemExit) as result:
                entry()
            self.assertEqual(result.exception.code, 0)
            self.assertIn("1..4294967295", help_text.getvalue())
            if entry is main:
                self.assertIn("10% and 90%", " ".join(help_text.getvalue().split()))

    def test_cli_refuses_before_build_or_profile_access(self):
        script, main, core = self.load_cli()
        for flags in ([], ["--built-probe"]):
            args = [script, "--surface-fixture", str(self.root), "--planet", "42", *flags]
            with self.subTest(flags=flags), patch.object(sys, "argv", args), patch(
                "subprocess.run"
            ) as build, patch.object(sys, "stderr", io.StringIO()) as errors:
                with self.assertRaises(SystemExit) as result:
                    main()
                self.assertEqual(result.exception.code, 2)
                self.assertIn("Missing Space slot", errors.getvalue())
                build.assert_not_called()
                core.profile_lock.assert_not_called()
                core.substitute.assert_not_called()

    def test_directory_access_and_zero_have_distinct_cli_errors(self):
        import e2e

        script, main, core = self.load_cli()
        original_stat = Path.stat
        for directory in (self.game, self.atlas, None):
            def stat_copy(path, *args, **kwargs):
                if path == directory:
                    raise PermissionError(13, "Permission denied", str(path))
                return original_stat(path, *args, **kwargs)

            reason = "check read permissions" if directory else "uint32"
            planet = "42" if directory else "0"
            with self.subTest(directory=directory), patch.object(Path, "stat", stat_copy), patch(
                "subprocess.run", side_effect=AssertionError("build started")
            ), patch("e2e_runner.clean_revision", side_effect=AssertionError("runner started")):
                for flags in ([], ["--built-probe"], ["--coverage-probe", "coverage.dll"]):
                    args = [script, "--surface-fixture", str(self.root), "--planet", planet, *flags]
                    with patch.object(sys, "argv", args), patch.object(sys, "stderr", io.StringIO()) as errors:
                        with self.assertRaises(SystemExit) as result:
                            main()
                        self.assertEqual(result.exception.code, 2)
                        self.assertIn(reason, errors.getvalue())
                        if directory:
                            self.assertIn(directory.name, errors.getvalue())
                        core.profile_lock.assert_not_called()
                        core.substitute.assert_not_called()
                args = ["e2e.py", "run", "flood", "--surface", str(self.root), "--planet", planet]
                with patch.object(sys, "argv", args), self.assertRaisesRegex(ValueError, reason):
                    e2e.main()

    def test_missing_directory_names_the_copy(self):
        script, main, core = self.load_cli()
        args = [script, "--surface-fixture", str(self.root), "--planet", "42"]
        for directory in (self.game, self.atlas):
            directory.rmdir()
            with self.subTest(missing=directory.name), patch.object(sys, "argv", args), patch.object(
                sys, "stderr", io.StringIO()
            ) as errors, patch("subprocess.run", side_effect=AssertionError("build started")):
                with self.assertRaises(SystemExit) as result:
                    main()
                self.assertEqual(result.exception.code, 2)
                self.assertIn(str(directory.resolve()), errors.getvalue())
                core.profile_lock.assert_not_called()
                core.substitute.assert_not_called()
            directory.mkdir()

    def test_cli_forwards_both_ids_and_repeat_count(self):
        self.copy_slot()
        self.save.write_text('GALAXY1 1 42 "World" .5 .5 0 0 0 0 0 0 .5 1 0 0')
        script, main, core = self.load_cli()
        core.ATLAS.mkdir()
        core.profile_lock.return_value = nullcontext()
        core.substitute.side_effect = lambda *args, **kwargs: nullcontext()
        args = [script, "--surface-fixture", str(self.root), "--planet", "42", "--repeat-landings", "3", "--built-probe"]
        driver = Mock()
        with patch.dict(main.__globals__, LineageRun=driver), patch.object(sys, "argv", args), patch(
            "subprocess.run", side_effect=AssertionError("unexpected build")
        ):
            main()
        from e2e import PROBE

        self.assertEqual([call.args[:2] for call in core.substitute.call_args_list], [
            (core.PROFILE, self.root / "Spore"),
            (core.ATLAS, self.atlas),
            (core.KIT / "mLibs/LivingPlanet.dll", PROBE),
        ])
        driver.return_value.replay_landings.assert_called_once_with(42, 3, 7012388)
        driver.return_value.stop.assert_called_once()

    def test_both_entry_points_reject_automatic_navigation_before_build(self):
        import e2e

        self.copy_slot()
        self.save.write_text('GALAXY1 1 42 "World" .5 .5 0 0 0 0 0 0 .5 1 0 0')
        self.assertEqual(check_surface(self.root, 42), 7012388)
        script, main, core = self.load_cli()
        with patch.dict(os.environ, {"SPORE_ATLAS_RESUME_PLANET": "43"}), patch(
            "subprocess.run", side_effect=AssertionError("build started")
        ):
            direct = [script, "--surface-fixture", str(self.root), "--planet", "42"]
            with patch.object(sys, "argv", direct), patch.object(sys, "stderr", io.StringIO()) as errors:
                with self.assertRaises(SystemExit) as result:
                    main()
                self.assertEqual(result.exception.code, 2)
                self.assertIn("Unset SPORE_ATLAS_RESUME_PLANET", errors.getvalue())
                core.profile_lock.assert_not_called()
                core.substitute.assert_not_called()
            batch = ["e2e.py", "run", "wheel", "flood", "--surface", str(self.root), "--planet", "42"]
            with patch.object(sys, "argv", batch), self.assertRaisesRegex(ValueError, "Unset SPORE_ATLAS_RESUME_PLANET"):
                e2e.main()

    def test_batch_rejects_surface_before_any_job_or_build(self):
        import e2e
        import e2e_runner

        for cases in (["landing"], ["flood"], ["wheel", "landing", "flood"]):
            for planet, reason in ((42, "Missing Space slot"), (2**32, "uint32")):
                args = ["e2e.py", "run", *cases, "--surface", str(self.root), "--planet", str(planet)]
                with self.subTest(cases=cases, planet=planet), patch.object(sys, "argv", args), patch.object(
                    e2e_runner, "clean_revision", side_effect=AssertionError("runner started")
                ), patch("subprocess.run", side_effect=AssertionError("build started")), patch.object(
                    e2e_runner, "run_case", side_effect=AssertionError("job started")
                ), self.assertRaisesRegex(ValueError, reason):
                    e2e.main()

    def launch_driver(self):
        # Keep Run.start and its real retry loop, without opening a Win32 window.
        pil = SimpleNamespace(Image=None, ImageChops=None, ImageStat=None)
        modules = dict(PIL=pil, _winapi=Mock(), msvcrt=Mock(), first_season_e2e=Mock())
        folders = dict(LOCALAPPDATA=str(self.root), APPDATA=str(self.root), ProgramData=str(self.root))
        with patch.dict(sys.modules, modules), patch.dict(os.environ, folders):
            core = runpy.run_path(str(Path(__file__).with_name("core_campaign_e2e.py")))
            core["Run"].start.__globals__["running"] = lambda: False
            core["wait"] = lambda label, observe: observe()
            sys.modules["core_campaign_e2e"] = SimpleNamespace(**core)
            driver = runpy.run_path(str(Path(__file__).with_name("atlas_lineage_e2e.py")))["LineageRun"]
        run = driver(self.root, self.root)
        run.launch = Mock()
        run.load = Mock()
        run.shot = Mock()
        return run

    def test_late_log_does_not_displace_first_completed_session(self):
        from e2e import archived_home

        run = self.launch_driver()
        run.stop = Mock(side_effect=run.log.touch)

        def load():
            if run.launch.call_count == 1:
                raise TimeoutError("slot")
            run.log.write_text("map 0 0 0 1 7012388 -1\n", encoding="ascii")

        run.load.side_effect = load
        with patch("sys.stdout", io.StringIO()):
            self.assertIsNone(run.start())
        self.assertEqual(run.launch.call_count, 2)
        self.assertEqual(run.state()[5], "7012388")
        self.assertIsNone(run.start())
        self.assertEqual(archived_home(self.root / "session-1.log"), "7012388")
        self.assertFalse((self.root / "session-2.log").exists())

    def test_retry_uses_only_the_current_launch(self):
        log = self.atlas / "galaxy-atlas.tsv"
        ship = self.atlas / "core-ship.log"
        request = self.atlas / "lineage-replay-system.request"
        for first in ("atlas-available", "atlas-load-failed"):
            log.unlink(missing_ok=True)
            run = self.launch_driver()
            run.state = Mock(return_value=["map", "0", "0", "0", "1", "7012388", "0"])
            run.play = Mock()
            run.event = Mock()
            run.wait_event = Mock()

            def finish_first():
                with log.open("a", encoding="utf8") as stream:
                    stream.write(f"1\t{first}\n1\tatlas-universe-open\n")
                # The timed-out launch may still write while it is shutting down.
                run.log.write_text("late state")
                ship.write_text("late ship")

            run.stop = Mock(side_effect=finish_first)
            run.load.side_effect = [TimeoutError("slot"), None]

            def poll(label, observe):
                if request.exists():
                    raise TimeoutError("star requested")
                self.assertIsNone(observe())
                with log.open("a", encoding="utf8") as stream:
                    stream.write("2\tatlas-available\n")
                return observe()

            with self.subTest(first=first), patch.dict(type(run).replay_landings.__globals__, wait=poll):
                with self.assertRaisesRegex(TimeoutError, "star requested"):
                    run.replay_landings(42, 1, 7012388)
                self.assertEqual(run.launch.call_count, 2)
                run.stop.assert_called_once()
                self.assertFalse(run.log.exists())
                self.assertFalse(ship.exists())
                self.assertEqual(run.wait_event.call_args.args[1].events(), ["atlas-available"])
                self.assertEqual(request.read_text(encoding="ascii"), "42")
            request.unlink(missing_ok=True)
            run.log.unlink(missing_ok=True)

    def test_only_the_matching_loaded_slot_reaches_system_selection(self):
        run = self.launch_driver()
        run.state = Mock(return_value=["map", "0", "0", "0", "1", "43", "0"])
        run.wait_event = Mock()
        for active in ("0", "1"):
            run.state.return_value[4] = active
            with self.subTest(active=active), self.assertRaisesRegex(AssertionError, "Loaded home 43, expected 7012388"):
                run.replay_landings(42, 1, 7012388)
        run.wait_event.assert_not_called()
        request = self.atlas / "lineage-replay-system.request"
        self.assertFalse(request.exists())
        log = self.atlas / "galaxy-atlas.tsv"
        run.play = Mock()
        run.event = Mock()
        run.await_frame = Mock(side_effect=TimeoutError("waiting for world"))

        def emit(event):
            with log.open("a", encoding="utf8") as stream:
                stream.write(f"1\t{event}\n")

        run.load.side_effect = lambda: emit("atlas-load-failed")
        for context in ("map", "system", "other"):
            log.unlink(missing_ok=True)
            run.state.return_value = [context, "0", "0", "0", "1", "7012388", "0"]
            with self.subTest(context=context), self.assertRaisesRegex(AssertionError, "atlas-load-failed.*7012388"):
                run.replay_landings(42, 1, 7012388)
            run.play.assert_not_called()
            run.event.assert_not_called()
            run.wait_event.assert_not_called()
            run.await_frame.assert_not_called()
            self.assertFalse(request.exists())
        log.unlink()
        emit("atlas-available")  # A previous launch does not confirm this one.
        run.load.side_effect = None
        run.state.side_effect = [
            [""] * 7, ["map", "0", "0", "0", "0", "7012388", "0"],
            ["map", "0", "0", "0", "1", "7012388", "0"],
            ["map", "0", "0", "0", "0", "7012388", "0"],
            ["map", "0", "0", "0", "1", "7012388", "0"],
        ]

        def poll(label, observe):
            if not request.exists():
                self.assertIsNone(observe())
                self.assertIsNone(observe())
                self.assertIsNone(observe())
                emit("atlas-available")
                self.assertIsNone(observe())  # Right slot and new event, still inactive.
            return observe()

        with patch.dict(type(run).replay_landings.__globals__, wait=poll):
            with self.assertRaisesRegex(TimeoutError, "waiting for world"):
                run.replay_landings(42, 1, 7012388)
        self.assertEqual(run.wait_event.call_args.args[0], "atlas-universe-open")
        self.assertEqual(request.read_text(encoding="ascii"), "42")
