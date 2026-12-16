from pathlib import Path
import io
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from cpp_suites import suites, run_fast
from coverage_report import FileCoverage, report, changed_lines, add_lcov, main


class SuiteChecks(unittest.TestCase):
    def test_discovery_extra_sources_and_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "tests").mkdir()
            for name in ("new_tests", "season_tests", "campaign_format_tests"):
                (root / f"tests/{name}.cpp").touch()
            self.assertEqual(list(suites(root)), [
                ("tests/new_tests.cpp", []), ("tests/season_tests.cpp", ["src/season.cpp"])])
            with patch("cpp_suites.subprocess.run", side_effect=[
                    None, subprocess.CalledProcessError(7, "new_tests.exe")]) as run:
                with self.assertRaises(subprocess.CalledProcessError):
                    run_fast(root)
                self.assertEqual(run.call_count, 2)
                self.assertTrue(run.call_args.kwargs["check"])


class CoverageChecks(unittest.TestCase):
    def test_llvm_shared_header_counts_each_line_once(self):
        files, branches = {}, {}
        root = Path.cwd()
        for first, second in [(0, 1), (1, 0), (0, 0)]:
            data = (f"SF:{root / 'src' / 'model.h'}\nDA:4,{first}\nDA:5,{second}\n"
                    f"BRDA:4,0,0,{first}\nBRDA:4,0,1,-\nend_of_record")
            add_lcov(root, {"src/model.h"}, data, files, branches)
        self.assertEqual(files["src/model.h"], FileCoverage({4, 5}, set(), []))
        self.assertEqual(branches, {("src/model.h", "4#0.0"): True, ("src/model.h", "4#0.1"): False})

    def test_docs_skip_measurement(self):
        with patch("coverage_report.git", side_effect=["base", "head", "README.md\0"]), \
                patch("coverage_report.measure") as measure, patch("sys.stdout", new_callable=io.StringIO) as out, \
                patch("coverage_report.os") as env:
            env.environ = {}
            self.assertEqual(main("base"), 0)
            self.assertIn("N/A", out.getvalue())
            measure.assert_not_called()

    def test_additions_and_deletions(self):
        self.assertEqual(changed_lines("@@ -0,0 +1,2 @@\n@@ -4 +6,0 @@\n@@ -8 +9 @@ f"),
                         {1, 2, 9})

    def test_threshold_and_branch_details(self):
        file = FileCoverage(set(range(1, 11)), {10}, ["9 → 10"])
        text, errors = report({"a.py": file}, {"a.py": file}, {"a.py": file.lines})
        self.assertFalse(errors)
        self.assertIn("9/10", text)
        self.assertIn("9 → 10", text)
        file.missing.add(8)
        text, errors = report({"a.py": file}, {"a.py": file}, {"a.py": file.lines})
        self.assertTrue(errors)
        self.assertIn("8, 10", text)

    def test_ratchet_above_goal_without_changed_lines(self):
        base = FileCoverage(set(range(10001)), set(), [])
        head = FileCoverage(base.lines, {1}, [])
        self.assertTrue(report({"a": base}, {"a": head}, {})[1])
        self.assertFalse(report({"a": head}, {"a": base}, {})[1])
        self.assertIn("N/A", report({"a": head}, {"a": head}, {})[0])

    def test_unloaded_file_and_no_measurement(self):
        empty = FileCoverage({1}, {1}, [])
        text, errors = report({"a": empty}, {"a": empty}, {"a": {1}})
        self.assertTrue(errors)
        self.assertIn("0/1", text)
        with self.assertRaises(ValueError):
            report({}, {}, {})
