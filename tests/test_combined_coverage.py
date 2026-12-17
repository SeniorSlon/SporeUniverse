import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import combined_coverage as gate
import e2e


class CombinedTests(unittest.TestCase):
    def test_routes_cover_observed_native_lines(self):
        record = json.loads((gate.ROOT / gate.RECORD).read_text(encoding="utf8"))["native"]
        for name in record["lines"]:
            stem = Path(name).relative_to("src").with_suffix("").as_posix()
            if stem in e2e.GAPS:
                continue
            with self.subTest(name=name):
                planned = e2e.required([name])
                hits = {case: gate.expand(run["hits"].get(name, ""), 1000000)
                        for case, run in record["cases"].items()}
                covered = set().union(*(hits[case] for case in planned))
                missing = set().union(*hits.values()) - covered
                self.assertFalse(missing, f"Extend E2E routes for {name} lines {gate.pack(missing)}")

    def test_pr_claim_must_match_the_measured_dll(self):
        data = {"cases": {"wheel": {"dll": "a" * 64}}}
        claim = "E2E-run: wheel tree " + "a" * 64
        gate.verify_claims(claim + "\r\n", "tree", {"wheel"}, data)
        for bad in ("", claim.replace("tree", "old"), claim[:-1] + "b"):
            with self.assertRaisesRegex(ValueError, "exact line"):
                gate.verify_claims(bad, "tree", {"wheel"}, data)

    def test_driver_scope_preserves_shared_inputs(self):
        drivers = ["atlas_lineage", "wheel_campaign", "core_campaign", "game"]
        paths = [f"tests/{name}_e2e.py" for name in drivers]
        with patch.object(gate, "git", side_effect=lambda op, *args: "{}" if op == "show" else "\n".join(paths)), \
                patch.object(gate.subprocess, "check_output", return_value=b"manifest") as tree:
            for name in drivers[:3]:
                gate.inputs("fake-tree", name)
                files = tree.call_args.args[0]
                for driver, path in zip(drivers, paths):
                    self.assertEqual(path in files, driver in (name, "core_campaign", "game"))

    def test_runner_source_ignores_only_the_path_classifier(self):
        base = 'def required(paths):\n    return set()\n\ndef checkpoint(name):\n    print(name)\n'
        with patch.object(gate, "git", side_effect=[base, base.replace("set()", "set(paths)"),
                                                  base.replace("print(name)", "print('changed')")]):
            original = gate.runner_source("base")
            self.assertEqual(original, gate.runner_source("classifier"))
            self.assertNotEqual(original, gate.runner_source("checkpoint"))

    def test_only_routing_edits_can_reuse_identical_driver_runs(self):
        def read(op, key, *args):
            if op == "ls-tree":
                return "tests/atlas_lineage_e2e.py"
            if key.endswith(":tests/e2e.py"):
                return "def checkpoint(name):\n    print(name)"
            version = key.split(":")[0]
            return json.dumps({"routes": {"module": [version]},
                               "cases": {"test": ["driver", ["--a" if version == "args" else "--b"],
                                                  ["new" if version == "checks" else "old"]]}})
        with patch.object(gate, "git", side_effect=read), \
                patch.object(gate.subprocess, "check_output", return_value=b"source"):
            first = gate.inputs("original", "atlas_lineage")
            self.assertEqual(first, gate.inputs("routes", "atlas_lineage"))
            self.assertNotEqual(first, gate.inputs("args", "atlas_lineage"))
            self.assertNotEqual(first, gate.inputs("checks", "atlas_lineage"))

    def test_design_assets_do_not_change_native_inputs(self):
        preview = b"100644 blob original\tassets/universe-wheel-preview.png\0"
        design = b"100644 blob illustration\tassets/design/issue-115/editor.png\0"
        with patch.object(gate, "git", return_value=""), patch.object(
            gate.subprocess, "check_output", side_effect=[preview, design + preview, preview.replace(b"original", b"changed")]
        ):
            original = gate.inputs("old-assets")
            self.assertEqual(original, gate.inputs("design-assets"))
            self.assertNotEqual(original, gate.inputs("game-assets"))

    def test_exact_floor_including_gain_above_ninety(self):
        gate.compare([9, 10], [90, 100])
        gate.compare([91, 100], [9, 10])
        with self.assertRaisesRegex(ValueError, "fell"):
            gate.compare([99999, 100000], [1, 1])
        with self.assertRaises(ValueError):
            gate.compare([0, 0], [9, 10])

    def test_missing_failed_or_wrong_build_cannot_replace_complete_run(self):
        case = "wheel"
        report = dict(status="passed", installed="a" * 64, dll_sha256="a" * 64,
                      checks=[*gate.CASES[case][2], "driver.complete"], case=case)
        gate.validate_run(case, report)
        for bad in [dict(status="failed"), dict(installed="b"*64), dict(checks=[]),
                    dict(case="core"), dict(dll_sha256="")]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                gate.validate_run(case, report | bad)

    def test_range_round_trip_and_invalid_numbers(self):
        lines = {1, 2, 3, 6, 10, 11}
        self.assertEqual(gate.expand(gate.pack(lines), 11), lines)
        self.assertEqual(gate.expand("", 11), set())
        for bad in ("0", "11-12", "8-3", "4,4", "3-4,2"):
            with self.assertRaises(ValueError):
                gate.expand(bad, 11)

    def test_union_and_tampering(self):
        with patch.object(gate, "CASES", {"one": (None, [], ["ok"])}), \
                patch.object(gate, "source_sizes", return_value={"src/a.h": 6}):
            native = {"inputs": "x", "lines": {"src/a.h": "1-4"},
                      "cases": {"one": {"dll": "a"*64, "checks": ["ok"],
                                        "hits": {"src/a.h": "1-2"}}}}
            fast = {"src/a.h": [[2, 3, 5], [2, 3]], "tool.py": [[1], [1]]}
            self.assertEqual(gate.totals(native, fast, "x"), [4, 6])
            with self.assertRaisesRegex(ValueError, "stale"):
                gate.totals(native, fast, "y")
            for bad in [{"cases": {}}, {"lines": {"src/a.h": "2-4"}}]:
                with self.assertRaises(ValueError):
                    gate.totals(native | bad, fast, "x")

    def test_ci_recomputes_counts_and_rejects_a_smaller_denominator(self):
        data = {"inputs": "x", "lines": {"src/a.h": "1-4"},
                "cases": {"one": {"dll": "a" * 64, "checks": ["ok"],
                                  "hits": {"src/a.h": "1-2"}}}}
        prior = {"native": data, "combined": [3, 4]}
        git_results = {"status": "", "rev-parse": "id", "ls-tree": "entry",
                       "show": json.dumps(prior), "diff": "tests/a.py"}
        with TemporaryDirectory() as folder, patch.object(gate, "ROOT", Path(folder)), \
                patch.object(gate, "validate"), patch.object(gate, "inputs", return_value="x"), \
                patch.object(gate, "git", side_effect=lambda cmd, *args: git_results[cmd]), \
                patch.object(gate, "CASES", {"one": (None, [], ["ok"])}), \
                patch.object(gate, "source_sizes", return_value={"src/a.h": 4}), \
                patch("sys.argv", ["gate", "check", "base"]), patch.object(gate.os, "environ", {}):
            record = gate.ROOT / gate.RECORD
            record.parent.mkdir()
            fast = gate.ROOT / "build/fast-lines.json"
            fast.parent.mkdir()
            record.write_text(json.dumps(prior))
            for hits, error in [([3], None), ([3, 4], "counts differ"), ([1], "fell")]:
                fast.write_text(json.dumps({"status": "passed", "tree": "id",
                                            "files": {"src/a.h": [[1, 2, 3, 4], hits]}}))
                if error:
                    with self.assertRaisesRegex(ValueError, error):
                        gate.main()
                else:
                    gate.main()
            data["lines"]["src/a.h"] = "1-3"
            record.write_text(json.dumps(prior))
            legacy = json.loads(git_results["show"])
            legacy["native"]["inputs"] = "old-format"
            for base_record in (git_results["show"], json.dumps(legacy)):
                git_results["show"] = base_record
                with self.assertRaisesRegex(ValueError, "Executable native lines"):
                    gate.main()
