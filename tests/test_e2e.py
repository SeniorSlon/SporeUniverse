import tempfile
from unittest.mock import patch
import unittest
from pathlib import Path

import e2e


class E2EChecks(unittest.TestCase):
    def test_registry_and_routes(self):
        e2e.validate()
        self.assertEqual(e2e.required(["README.md"]), set())
        self.assertEqual(e2e.required(["assets/design/issue-115/orbit.png"]), set())
        self.assertEqual(e2e.required(["assets/universe-wheel-preview.png"]), {"wheel"})
        self.assertIn("editor.cancel", e2e.required(["src/universe/editor.cpp"]))
        self.assertIn("save.recovery", e2e.required(["src/universe/persistence.cpp"]))
        self.assertIn("wheel", e2e.required(["src/native_menu.cpp"]))
        self.assertEqual(e2e.required(["src/galaxy_routes.h"]), {"lineage", "editor.cancel", "editor.surface"})
        self.assertRaisesRegex(ValueError, "Expedition arrival", e2e.required, ["src/galaxy_expedition.h"])
        self.assertRaisesRegex(ValueError, "unmapped", e2e.required, ["src/new_feature.cpp"])

    def test_routes_require_the_scenario_exercising_each_module(self):
        for path, existing, added in [
            ("src/galaxy_planet_preview.cpp", "landing", "lineage"),
            ("src/native_solar_entry.h", "core", "wheel"),
        ]:
            with self.subTest(path=path):
                cases = e2e.required([path])
                self.assertEqual(cases, {existing, added})

    def test_plan_suggests_scenarios_without_pr_evidence(self):
        with tempfile.TemporaryDirectory() as tmp:
            summary = Path(tmp) / "summary.md"
            with patch.object(e2e, "os", environ={"GITHUB_STEP_SUMMARY": str(summary)}), \
                    patch.object(e2e, "git", side_effect=["", "base", "src/native_menu.cpp", "tree", ""]):
                self.assertEqual(e2e.plan("main"), 0)
            text = summary.read_text(encoding="utf8")
            for case in ["core", "save.recovery", "wheel"]:
                self.assertIn(f"- {case} (", text)
            self.assertNotIn("ERROR", text)

    def test_plan_still_rejects_removed_checkpoints(self):
        previous = '{"cases":{"wheel":["wheel_campaign",[],["wheel.removed"]]},"routes":{}}'
        with patch.object(e2e, "git", side_effect=["", "base", "README.md", "tree",
                                                 "tests/e2e_cases.json", previous]):
            with self.assertRaisesRegex(ValueError, "Removed E2E outcome"):
                e2e.plan("main")

    def test_failure_and_missing_checkpoint_are_not_success(self):
        self.assertRaises(ValueError, e2e.confirm, 7, ["wheel.cancel"], ["wheel.cancel"])
        self.assertRaises(ValueError, e2e.confirm, 0, [], ["wheel.cancel"])
        e2e.confirm(0, ["wheel.cancel"], ["wheel.cancel"])

    def test_empty_coverage_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            xml = Path(tmp) / "coverage.xml"
            xml.write_text('<coverage line-rate="1"><packages/></coverage>')
            self.assertRaisesRegex(ValueError, "empty", e2e.native_lines, xml)

    def test_union_deduplicates_lines_and_rejects_old_tree(self):
        first = {"status": "passed", "tree": "a", "files": {"src/a.h": [[1, 2], [1]]}}
        second = {"status": "passed", "tree": "a", "files": {"src/a.h": [[1, 2, 3], [1, 2]]}}
        self.assertEqual(e2e.combine([first, second], "a")["src/a.h"], ({1, 2, 3}, {1, 2}))
        self.assertRaises(ValueError, e2e.combine, [first], "b")

class RunnerChecks(unittest.TestCase):
    def test_runtime_is_temporary_and_never_overwrites(self):
        from e2e_runner import runtime
        with tempfile.TemporaryDirectory() as tmp:
            game = Path(tmp)
            (game / "SporeApp.exe").touch()
            source = game / "source"
            source.write_bytes(b"runtime")
            target = game / "static_covrun32.dll"
            with self.assertRaises(RuntimeError), runtime(source, game):
                self.assertEqual(target.read_bytes(), b"runtime")
                raise RuntimeError("aborted")
            self.assertFalse(target.exists())
            target.write_bytes(b"existing")
            with self.assertRaises(FileExistsError), runtime(source, game):
                self.fail("existing file replaced")
            self.assertEqual(target.read_bytes(), b"existing")

    def test_sdk_is_excluded_and_duplicate_class_entries_are_merged(self):
        with tempfile.TemporaryDirectory() as tmp:
            xml = Path(tmp) / "native.xml"
            xml.write_text("<coverage><packages><package><classes>" + "".join(
                f'<class filename="{e2e.ROOT / file}"><lines><line number="5" hits="{hits}"/>'
                '</lines></class>' for file, hits in [("src/model.h", 0), ("src/model.h", 1),
                                                       (".deps/sdk.cpp", 1)])
                + "</classes></package></packages></coverage>", encoding="utf8")
            self.assertEqual(e2e.native_lines(xml), {"src/model.h": [[5], [5]]})

    def test_receipt_requires_installed_dll_cleanup_and_unchanged_commit(self):
        import json
        import sys
        from unittest.mock import patch
        from e2e_runner import run_case, digest
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            probe = root / "test.dll"
            probe.write_bytes(b"probe")
            for i, (dll, complete, head) in enumerate([
                    ("wrong", True, "head"), (digest(probe), False, "head"),
                    (digest(probe), True, "changed"), (digest(probe), True, "head")]):
                folder = root / str(i)
                code = f"print('E2E-DLL {dll}');print('E2E-check outcome')"
                if complete:
                    code += ";print('E2E-check driver.complete')"
                with patch("e2e_runner.clean_revision", return_value=(head, "tree")):
                    def run():
                        run_case("fake", [sys.executable, "-c", code], ["outcome"],
                                 ("head", "tree"), probe, None, folder)
                    if i < 3:
                        with self.assertRaises(ValueError):
                            run()
                    else:
                        run()
                report = json.loads((folder / "report.json").read_text())
                self.assertEqual(report["status"], "failed" if i < 3 else "passed")
