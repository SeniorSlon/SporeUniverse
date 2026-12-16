"""Measure both revisions in disposable trees with the same compiler and interpreter."""
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from cpp_suites import suites

ROOT = Path(__file__).resolve().parents[1]
GOAL = 90
# SDK, rendering and native lifecycle code require a game session.
GAME = set("""
fauna galaxy_camera galaxy_camera_native galaxy_native_herds galaxy_planet_native galaxy_planet_preview
galaxy_surface galaxy_universe galaxy_wildlife_view game_window mod native_galaxy native_menu
native_save_card native_solar scene season_view space_skin terrain3d
""".split())


@dataclass
class FileCoverage:
    lines: set[int]
    missing: set[int]
    branches: list[str]


def changed_lines(diff):
    lines = set()
    for start, length in re.findall(r"^@@ -[0-9,]+ \+(\d+)(,\d+)? @@", diff, re.M):
        first = int(start)
        lines.update(range(first, first + (int(length[1:]) if length else 1)))
    return lines


def ratio(hit, total):
    return f"{hit}/{total} ({100 * hit / total:.2f}%)" if total else "N/A"


def totals(files):
    total = sum(len(f.lines) for f in files.values())
    if not total:
        raise ValueError("No executable lines measured. Check compiler and coverage inputs.")
    return total - sum(len(f.missing) for f in files.values()), total


def report(base, head, changes):
    old, size = totals(base)
    hit, total = totals(head)
    errors = []
    if hit * size < old * total:
        errors.append("Overall coverage fell. Restore coverage of existing code.")
    rows = []
    added = covered = 0
    for name, file in sorted(head.items()):
        diff = file.lines & changes.get(name, set())
        missed = diff & file.missing
        added += len(diff)
        covered += len(diff - missed)
        def numbers(lines):
            return ", ".join(map(str, sorted(lines))) or "—"
        rows.append(f"| `{name}` | {ratio(len(file.lines - file.missing), len(file.lines))} "
                    f"| {ratio(len(diff - missed), len(diff))} | {numbers(missed)} "
                    f"| {numbers(file.missing)} | {', '.join(file.branches) or '—'} |")
    if covered * 100 < GOAL * added:
        errors.append(f"Changed lines below {GOAL}%. Test the missing lines listed below.")
    gap = max(0, (GOAL * total + 99) // 100 - hit)
    return "\n".join([
        f"Overall {ratio(old, size)} → {ratio(hit, total)} · {gap} more lines to reach {GOAL}%",
        f"Changed executable lines {ratio(covered, added)} · minimum {GOAL}%",
        "", *errors, "",
        "| File | Overall | Changed | Missed changes | All missed lines | Uncovered branches |",
        "|---|---|---|---|---|---|", *rows, "",
        "Scope: Python release tools and fast C++ models. SDK and game-only paths require "
        "the matching Spore E2E scenario (see docs/releases.md).",
    ]), errors


def python_files(root):
    return sorted(p.relative_to(root).as_posix()
                  for folder in (root, root / "tools") for p in folder.glob("*.py"))


def measure_python(root):
    cov = [sys.executable, "-m", "coverage"]
    # Packaging tests use copies of the scripts. Exercise the original paths here,
    # in the disposable checkout, with an inert stand-in for the compiled DLL.
    (root / "build/LivingPlanet.dll").write_bytes(b"fixture")
    for args in (["-m", "unittest", "discover", "-s", "tests"], ["tools/check_release.py"],
                 ["package.py"]):
        subprocess.run([*cov, "run", "--branch", "--append", *args], cwd=root, check=True)
    paths = python_files(root)
    subprocess.run([*cov, "json", "-o", "build/lines.json", *paths], cwd=root, check=True)
    data = json.loads((root / "build/lines.json").read_text(encoding="utf8"))["files"]
    files = {}
    for name, item in data.items():
        missing = set(item["missing_lines"])
        files[Path(name).as_posix()] = FileCoverage(
            missing | set(item["executed_lines"]), missing,
            [f"{a} → {b if b > 0 else 'exit'}" for a, b in item["missing_branches"]])
    if set(files) != set(paths):
        raise ValueError("Python report omitted release files. Check coverage configuration.")
    return files


def cpp_files(root):
    return {p.relative_to(root).as_posix() for p in (root / "src").rglob("*")
            if p.suffix in {".cpp", ".h", ".hpp", ".cc"} and p.stem not in GAME
            and p.parent != root / "src/universe"}


def add_lcov(root, paths, data, files, branches):
    current = None
    for line in data.splitlines():
        if line.startswith("SF:"):
            path = Path(line[3:])
            current = None
            if path.is_relative_to(root):
                name = path.relative_to(root).as_posix()
                if name in paths:
                    current = files.setdefault(name, FileCoverage(set(), set(), []))
        elif current is not None and line.startswith("DA:"):
            number, count = map(int, line[3:].split(",")[:2])
            if not count and number not in current.lines:
                current.missing.add(number)
            if count:
                current.missing.discard(number)
            current.lines.add(number)
        elif current is not None and line.startswith("BRDA:"):
            number, block, branch, count = line[5:].split(",")
            key = name, f"{number}#{block}.{branch}"
            branches[key] = branches.get(key, False) or count not in {"0", "-"}


def measure_cpp(root):
    paths = cpp_files(root)
    files = {}
    branches = {}

    def execute(test, sources):
        stem = Path(test).stem
        exe = f"build/{stem}.exe"
        profile = f"build/{stem}.profraw"
        subprocess.run(["clang-cl", "/nologo", "/EHsc", "/std:c++17", "/utf-8", "/DNOMINMAX",
                        "/clang:-fprofile-instr-generate", "/clang:-fcoverage-mapping",
                        test, *sources, "/Fobuild\\", f"/Fe{exe}"], check=True, cwd=root)
        subprocess.run([str(root / exe)], cwd=root, check=True,
                       env=dict(os.environ, LLVM_PROFILE_FILE=str(root / profile)))
        # Each executable has its own main and can have unrelated static functions
        # with the same name. Combine source locations, not raw counters.
        subprocess.run(["llvm-profdata", "merge", "-sparse", profile, "-o", "build/test.profdata"],
                       cwd=root, check=True)
        args = ["llvm-cov", "export", "-format=lcov", "-instr-profile=build/test.profdata",
                exe, "src"]
        add_lcov(root, paths, subprocess.check_output(args, cwd=root, encoding="utf8"),
                 files, branches)

    for test, sources in suites(root):
        execute(test, sources)
    # LLVM only sees compiled translation units. Emit mappings for untouched files too.
    for index, name in enumerate(sorted(paths - files.keys())):
        probe = f"build/unloaded_{index}.cpp"
        (root / probe).write_text(f'#include "../{name}"\nint main() {{}}\n', encoding="utf8")
        execute(probe, [])
    for (name, branch), taken in branches.items():
        if not taken:
            files[name].branches.append(branch)
    if paths - files.keys():
        raise ValueError(f"Missing LLVM mappings. Add a model test for {sorted(paths - files.keys())}")
    return files


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT).decode("utf8", "replace").strip()


def measure(revision):
    print(f"Measuring {revision}", flush=True)
    with TemporaryDirectory() as folder:
        root = Path(folder).resolve()
        archive = root / "revision.zip"
        git("archive", "--format=zip", "-o", str(archive), revision)
        with ZipFile(archive) as source:
            source.extractall(root)
        (root / "build").mkdir()
        return measure_python(root) | measure_cpp(root)


def main(base_ref):
    base = git("rev-parse", "--verify", "--end-of-options", base_ref + "^{commit}")
    head = git("rev-parse", "HEAD")
    title = f"## Test coverage\n\nBase `{base}` · tested `{head}`\n\n"
    if "PR_HEAD" in os.environ:
        title += f"PR head `{os.environ['PR_HEAD']}`\n\n"
    paths = git("diff", "--no-renames", "--name-only", "-z", base, head).strip("\0").split("\0")
    errors = []
    if all(path.lower().endswith(".md") for path in paths):
        text = "N/A — documentation only."
    else:
        before = measure(base)
        after = measure(head)
        snapshot = {"tree": git("rev-parse", "HEAD^{tree}"), "status": "passed",
                    "files": {name: [sorted(f.lines), sorted(f.lines - f.missing)]
                              for name, f in after.items()}}
        changes = {name: changed_lines(git("diff", "--no-renames", "-U0", base, head, "--", name))
                   for name in after.keys() & set(paths)}
        text, errors = report(before, after, changes)
        if not errors:
            (ROOT / "build/fast-lines.json").write_text(json.dumps(snapshot), encoding="utf8")
        outside = sorted(path for path in paths if path.startswith("src/") and path not in before and path not in after)
        if outside:
            text += "\n\nOutside fast coverage - specify a game scenario in the PR for " + ", ".join(outside)
    print(title + text)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf8") as summary:
            print(title + text, file=summary)
    return int(bool(errors))


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf8")
    try:
        sys.exit(main(sys.argv[1]))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"Coverage measurement failed: {error}. Check the base revision, LLVM and test logs.")
