"""Plan isolated Spore tests, record verified outcomes and merge source line sets."""
import argparse
import ast
from collections import defaultdict
import json
import os
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
REGISTRY = json.loads((ROOT / "tests/e2e_cases.json").read_text(encoding="utf8"))
CASES = REGISTRY["cases"]
ROUTES = {name: cases for group, cases in REGISTRY["routes"].items() for name in group.split()}
GAPS = {name: reason for group, reason in REGISTRY["gaps"].items() for name in group.split()}
PROBE = ROOT / "build/LivingPlanet-core-e2e.dll"


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT).decode("utf8").rstrip("\r\n")


def complete_rows(path, offset=0):
    """Yield byte positions and complete records. Leave the unfinished tail on disk."""
    if not path.exists():
        return
    with path.open("rb") as stream:
        if offset:
            # The initial offset may fall inside a record from an earlier session.
            stream.seek(offset - 1)
            if stream.read(1) != b"\n" and not stream.readline().endswith(b"\n"):
                return
        for raw in stream:
            if not raw.endswith(b"\n"):
                break
            yield stream.tell(), raw.decode("utf8").rstrip("\r\n")


def archived_home(path):
    first = next(complete_rows(path), None)
    if first is None or len(first[1].split()) != 7:
        raise ValueError("Missing complete campaign identity in session-1.log. Choose a finished archive.")
    return first[1].split()[5]


def core_state(path):
    fields = [""] * 7
    for _, line in complete_rows(path):
        fields = line.split()
    return fields if len(fields) == 7 else [""] * 7


def checkpoint(name):
    print("E2E-check", name, flush=True)


def parse_game_args(parser):
    args = parser.parse_args()
    if not __debug__:
        parser.error("Game checks need Python assertions. Remove -O or -OO and unset PYTHONOPTIMIZE.")
    return args


def probe_option(parser):
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--built-probe", action="store_const", const=PROBE,
                           help="Use the freshly built diagnostic DLL")
    selection.add_argument("--coverage-probe", dest="built_probe", type=Path,
                           help="Instrumented copy prepared by tests/e2e.py")


def markers(source):
    return {node.args[0].value for node in ast.walk(ast.parse(source))
            if isinstance(node, ast.Call) and isinstance(node.func, ast.Name)
            and node.func.id == "checkpoint" and len(node.args) == 1
            and isinstance(node.args[0], ast.Constant)}


def validate():
    if not CASES:
        raise ValueError("E2E registry is empty")
    for case, (driver, args, checks) in CASES.items():
        source = (ROOT / f"tests/{driver}_e2e.py").read_text(encoding="utf8")
        if not checks or not set(checks + ["driver.complete"]) <= markers(source):
            raise ValueError(f"{case}: missing checkpoint in {driver}")
        if not all(isinstance(arg, str) for arg in args):
            raise ValueError(f"{case}: invalid arguments")
    for name, cases in ROUTES.items():
        if not cases or not set(cases) <= CASES.keys() or name in GAPS:
            raise ValueError(f"Invalid E2E route: {name}")


def required(paths):
    cases = set()
    for path in paths:
        if path.startswith("src/"):
            name = Path(path[4:]).with_suffix("").as_posix()
            if name not in ROUTES:
                raise ValueError(f"unmapped {path}: {GAPS.get(name, 'new functionality')}. "
                                 "Add a scenario and route in tests/e2e_cases.json.")
            cases.update(ROUTES[name])
        elif path.startswith("assets/design/"):
            continue  # Review illustrations are not packaged with the game.
        elif path.startswith("assets/") or path == "native_dialogue.py":
            cases.add("wheel")
    return cases


def plan(base):
    validate()
    if git("status", "--porcelain", "--untracked-files=all"):
        raise ValueError("Commit changes before planning E2E. The comparison uses HEAD.")
    base = git("rev-parse", "--verify", "--end-of-options", base + "^{commit}")
    paths = git("diff", "--no-renames", "--name-only", "-z", base, "HEAD").strip("\0").split("\0")
    tree = git("rev-parse", "HEAD^{tree}")
    cases = required(paths)
    lines = ["## Spore E2E", f"Suggested scenarios for tree {tree}"]
    old_paths = set(git("ls-tree", "-r", "--name-only", base, "tests").splitlines())
    registry = "tests/e2e_cases.json"
    if registry in old_paths:
        previous = json.loads(git("show", f"{base}:{registry}"))
        for name, (_, _, checks) in previous["cases"].items():
            if name not in CASES or not set(checks) <= set(CASES[name][2]):
                raise ValueError(f"Removed E2E outcome in {name}. Preserve its checkpoint in the registry.")
        for group, names in previous["routes"].items():
            for stem in group.split():
                if not set(names) <= set(ROUTES.get(stem, [])):
                    raise ValueError(f"Removed E2E requirement for {stem}. Preserve existing routes.")
    for case in sorted(cases):
        driver, _, checks = CASES[case]
        lines.append(f"- {case} ({driver}) — {', '.join(checks)}")
    if cases:
        lines.append("Optional: python tests/e2e.py run " + " ".join(sorted(cases)))
    if not cases:
        lines.append("N/A — no gameplay paths changed.")
    text = "\n".join(lines)
    print(text)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf8") as summary:
            print(text, file=summary)
    return 0


def confirm(code, observed, expected):
    if code:
        raise ValueError(f"Game driver exited with {code}. See the run log.")
    missing = set(expected) - set(observed)
    if missing:
        raise ValueError(f"Missing verified outcomes: {sorted(missing)}")


def native_lines(path):
    result = defaultdict(lambda: (set(), set()))
    for item in ET.parse(path).iterfind("./packages/package/classes/class"):
        source = Path(item.attrib["filename"])
        if not source.is_relative_to(ROOT / "src"):
            continue
        name = source.relative_to(ROOT).as_posix()
        for line in item.iterfind("./lines/line"):
            number = int(line.attrib["number"])
            result[name][0].add(number)
            if int(line.attrib["hits"]) > 0:
                result[name][1].add(number)
    if not any(hit for _, hit in result.values()):
        raise ValueError("empty native coverage: check the x86 runtime, PDB and collector")
    return {name: [sorted(lines), sorted(hit)] for name, (lines, hit) in result.items()}


def combine(reports, tree):
    files = defaultdict(lambda: (set(), set()))
    for report in reports:
        if report.get("tree") != tree or report.get("status") != "passed" or not report.get("files"):
            raise ValueError("Stale, failed or empty report. Rerun coverage on this tree.")
        for name, (lines, hit) in report["files"].items():
            if not set(hit) <= set(lines):
                raise ValueError(f"Hits outside the measured lines: {name}")
            files[name][0].update(lines)
            files[name][1].update(hit)
    return files


def summary(reports):
    tree = git("rev-parse", "HEAD^{tree}")
    data = [json.loads(path.read_text(encoding="utf8")) for path in reports]
    files = combine(data, tree)
    for name, (lines, hit) in sorted(files.items()):
        print(f"{name}: {len(hit)}/{len(lines)}")
    total = sum(len(lines) for lines, _ in files.values())
    covered = sum(len(hit) for _, hit in files.values())
    if not total:
        raise ValueError("No measured lines")
    print(f"Union: {covered}/{total} ({covered / total:.2%})")


def audit():
    validate()
    tree = git("rev-parse", "HEAD^{tree}")
    latest = {}
    for path in (ROOT / "build/e2e").glob("*/*/report.json"):
        result = json.loads(path.read_text(encoding="utf8"))
        case = result["case"]
        if result["tree"] == tree and result["finished"] > latest.get(case, {}).get("finished", 0):
            latest[case] = result
    passed = 0
    for name, (driver, args, checks) in CASES.items():
        status = latest.get(name, {}).get("status", "not run")
        passed += status == "passed"
        print(f"{name} [{status}] ({driver}): {', '.join(checks)}")
    print(f"Current tree: {passed}/{len(CASES)} registered scenarios passed ({passed/len(CASES):.1%})")
    for group, reason in REGISTRY["gaps"].items():
        print(f"Gap: {group} — {reason}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    choose = sub.add_parser("plan")
    choose.add_argument("base")
    sub.add_parser("audit")
    execute = sub.add_parser("run")
    execute.add_argument("cases", nargs="+", choices=sorted(CASES))
    for key in ("fixture", "archive", "surface", "emergence", "game"):
        execute.add_argument("--" + key, type=lambda path: Path(path).resolve())
    execute.add_argument("--planet", type=int, help="Atlas planet ID for landing or flood (1..4294967295)")
    union = sub.add_parser("merge")
    union.add_argument("reports", nargs="+", type=Path)
    options = parser.parse_args()
    if options.command == "plan":
        return plan(options.base)
    if options.command == "run":
        from e2e_runner import run
        return run(options)
    if options.command == "merge":
        return summary(options.reports)
    audit()


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf8")
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.CalledProcessError, ET.ParseError) as exc:
        sys.exit(f"E2E: {exc}")
