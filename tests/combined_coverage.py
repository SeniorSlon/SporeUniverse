"""Recompute the combined line floor from native evidence and current fast tests."""
import argparse
import ast
from functools import cache
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys

from e2e import CASES, ROOT, combine, confirm, git, native_lines, required, validate

RECORD = "tests/combined_coverage.json"


def runner_source(tree):
    source = git("show", f"{tree}:tests/e2e.py")
    lines = source.splitlines(keepends=True)
    # The path classifier selects CI requirements. It does not run the game.
    for node in ast.parse(source).body:
        if isinstance(node, ast.FunctionDef) and node.name == "required":
            del lines[node.lineno - 1:node.end_lineno]
            break
    return "".join(lines).encode("utf8")


@cache
def inputs(tree, driver=None):
    # The evidence file itself, documentation and host-side checks must not
    # invalidate a game run. Track game sources, build, drivers and fixtures.
    names = ["src", "assets", "build.cmd", "ModInfo.xml", "native_dialogue.py", "package.py",
             "tests/fixtures", "tests/core_probe.inl", "tests/atlas_trace.py",
             "tests/e2e_runner.py", "tests/e2e_cases.json"]
    names.extend(name for name in git("ls-tree", "-r", "--name-only", tree, "--", "tests").splitlines()
                 if name.endswith("_e2e.py") and not name.startswith("tests/test_"))
    # These two entry points are independent. Keep every shared helper
    # (including core_campaign) in the fingerprint for every scenario.
    if driver:
        # A plan-only edit changes the published fingerprint below, but it
        # cannot change a finished run. Keep every case argument and check.
        names.remove("tests/e2e_cases.json")
        for entry in ("atlas_lineage", "wheel_campaign"):
            if driver != entry:
                names = [name for name in names if name != f"tests/{entry}_e2e.py"]
    manifest = subprocess.check_output(["git", "ls-tree", "-rz", tree, "--", *names], cwd=ROOT)
    manifest = b"".join(row + b"\0" for row in manifest.split(b"\0")
                        if row and not row.partition(b"\t")[2].startswith(b"assets/design/"))
    if not manifest:
        raise ValueError("Cannot identify E2E inputs")
    manifest += runner_source(tree)
    if driver:
        registry = json.loads(git("show", f"{tree}:tests/e2e_cases.json"))
        registry.pop("routes", None)
        manifest += json.dumps(registry, sort_keys=True).encode("utf8")
    return hashlib.sha256(manifest).hexdigest()


def source_sizes():
    # MSVC can map the end of a function to the final empty line.
    return {name: (ROOT / name).read_bytes().count(b"\n") + 1
            for name in git("ls-files", "-z", "src").strip("\0").split("\0")}


def pack(lines):
    groups = []
    for n in sorted(lines):
        if groups and groups[-1][1] + 1 == n:
            groups[-1][1] = n
        else:
            groups.append([n, n])
    return ",".join(str(a) if a == b else f"{a}-{b}" for a, b in groups)


def expand(encoded, limit):
    numbers = set()
    last = 0
    for part in encoded.split(",") if encoded else []:
        a, separator, b = part.partition("-")
        first, end = int(a), int(b if separator else a)
        if not last < first <= end <= limit:
            raise ValueError(f"Invalid line range {part}")
        numbers.update(range(first, end + 1))
        last = end
    return numbers


def compare(current, previous):
    for hit, size in (current, previous):
        if type(hit) is not int or type(size) is not int or not 0 < hit <= size:
            raise ValueError("Invalid or empty combined counts")
    if current[0] * previous[1] < previous[0] * current[1]:
        raise ValueError(f"Combined coverage fell from {previous} to {current}. "
                         "Restore coverage and rerun the affected tests.")


def validate_run(case, report):
    sha = report.get("dll_sha256", "")
    if (report.get("case") != case or report.get("status") != "passed"
            or not re.fullmatch("[0-9a-f]{64}", sha) or sha != report.get("installed")):
        raise ValueError(f"{case}: failed run or DLL mismatch. Rerun with --game.")
    confirm(0, report["checks"], [*CASES[case][2], "driver.complete"])


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def evidence(fingerprint):
    latest = {}
    for path in (ROOT / "build/e2e").glob("*/*/report.json"):
        report = json.loads(path.read_text(encoding="utf8"))
        case = report["case"]
        if case not in CASES or report["finished"] <= latest.get(case, (0,))[0]:
            continue
        if not re.fullmatch("[0-9a-f]{40}", report["tree"]):
            raise ValueError(f"Invalid tree in {path}")
        if report.get("status") == "passed" and "files" not in report:
            continue  # Functional-only release runs do not replace measured runs.
        if subprocess.run(["git", "cat-file", "-e", report["tree"] + "^{tree}"], cwd=ROOT,
                          stderr=subprocess.DEVNULL).returncode:
            continue  # Unrelated or expired local checkout.
        driver = CASES[case][0]
        if inputs(report["tree"], driver) == inputs("HEAD", driver):
            latest[case] = report["finished"], report, path.parent
    missing = CASES.keys() - latest.keys()
    if missing:
        raise ValueError(f"Missing current native runs: {sorted(missing)}. Run with --game.")
    data = {"inputs": fingerprint, "lines": {}, "cases": {}}
    for case, (_, report, folder) in sorted(latest.items()):
        validate_run(case, report)
        if (digest(folder / "LivingPlanet.dll") != report["installed"]
                or digest(folder.parent / "LivingPlanet-core-e2e.dll") != report["probe_sha256"]):
            raise ValueError(f"{case}: archived DLL changed")
        files = native_lines(folder / "native.xml")
        if files != report.get("files"):
            raise ValueError(f"{case}: coverage XML differs from the report")
        lines = {name: pack(executable) for name, (executable, _) in files.items()}
        if data["lines"] and lines != data["lines"]:
            raise ValueError(f"{case}: inconsistent native mappings. Use the same build configuration.")
        data["lines"] = lines
        data["cases"][case] = {
            "dll": report["installed"], "checks": CASES[case][2],
            "hits": {name: pack(hit) for name, (_, hit) in files.items() if hit},
        }
    return data


def totals(native, fast, fingerprint):
    if native["inputs"] != fingerprint:
        raise ValueError("Native coverage is stale. Rerun all registered cases and record the results.")
    if native["cases"].keys() != CASES.keys():
        raise ValueError("Incomplete scenario set. Rerun missing cases.")
    sizes = source_sizes()
    files = {name: (expand(encoded, sizes[name]), set()) for name, encoded in native["lines"].items()}
    for case, item in native["cases"].items():
        if not re.fullmatch("[0-9a-f]{64}", item["dll"]) or item["checks"] != CASES[case][2]:
            raise ValueError(f"{case}: invalid DLL or checkpoint list")
        if not any(item["hits"].values()):
            raise ValueError(f"{case}: no native hits")
        for name, encoded in item["hits"].items():
            lines, hit = files[name]
            current = expand(encoded, sizes[name])
            if not current <= lines:
                raise ValueError(f"{case}: hits outside executable lines in {name}")
            hit.update(current)
    for name, (lines, hit) in fast.items():
        target, covered = files.setdefault(name, (set(), set()))
        target.update(lines)
        covered.update(hit)
    return [sum(len(hit) for _, hit in files.values()), sum(len(lines) for lines, _ in files.values())]


def verify_claims(body, tree, cases, data):
    lines = set(body.splitlines())
    for case in sorted(cases):
        if f"E2E-run: {case} {tree} {data['cases'][case]['dll']}" not in lines:
            raise ValueError(f"{case}: paste the exact line from combined_coverage.py local for this tree.")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("action", choices=["record", "check", "local"])
    cli.add_argument("base")
    cli.add_argument("--event", type=Path)
    args = cli.parse_args()
    validate()
    if git("status", "--porcelain", "--untracked-files=all"):
        raise ValueError("Use a clean committed checkout before assessing coverage.")
    base = git("rev-parse", "--verify", "--end-of-options", args.base + "^{commit}")
    tree = git("rev-parse", "HEAD^{tree}")
    previous = None
    if git("ls-tree", base, "--", RECORD):
        prior = json.loads(git("show", f"{base}:{RECORD}"))
        previous = prior["combined"]
        compare(previous, previous)
    path = ROOT / RECORD
    changes = git("diff", "--name-only", "--no-renames", "-z", base, "HEAD").strip("\0").split("\0")
    if args.action == "check" and previous:
        if all(name.lower().endswith(".md") for name in changes):
            print("Markdown only. Combined floor unchanged.")
            return
    fingerprint = inputs(tree)
    if args.action == "record":
        data = evidence(fingerprint)
    else:
        stored = json.loads(path.read_text(encoding="utf8"))
        data = stored
        if args.action == "local" and data["native"] != evidence(fingerprint):
            raise ValueError("Native evidence differs from the latest local runs. Record again.")
        data = data["native"]
    if previous and inputs(base) == fingerprint and prior["native"]["lines"] != data["lines"]:
        raise ValueError("Executable native lines changed on identical inputs. Check build configuration.")
    fast = json.loads((ROOT / "build/fast-lines.json").read_text(encoding="utf8"))
    combined = totals(data, combine([fast], tree), fingerprint)
    compare(combined, previous if previous is not None else combined)
    if args.action == "record":
        path.write_text(json.dumps({"combined": combined, "native": data}, indent=2, sort_keys=True)
                        + "\n", encoding="utf8")
    elif stored["combined"] != combined:
        raise ValueError("Stored combined counts differ from measured counts. Refresh the record.")
    if args.event:
        body = json.loads(args.event.read_text(encoding="utf8"))["pull_request"]["body"] or ""
        verify_claims(body, tree, required(changes), data)
    message = (f"Combined coverage {combined[0]}/{combined[1]} ({combined[0]/combined[1]:.4%}) "
               f"from fast tests and {len(CASES)} Spore scenarios. Base: {previous or 'initial measurement'}.")
    print(message)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf8") as output:
            print(message, file=output)
    if args.action == "local":
        for case, item in data["cases"].items():
            print(f"E2E-run: {case} {tree} {item['dll']}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"Combined coverage check failed: {error}")
