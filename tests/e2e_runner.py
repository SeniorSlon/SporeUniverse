"""Run registered cases on a freshly built DLL. Never publish raw profiles or logs."""
from contextlib import contextmanager, nullcontext
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
import uuid

from e2e import CASES, PROBE, ROOT, confirm, git, native_lines, validate


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


@contextmanager
def runtime(source, game):
    # Steam may not inherit the launcher's PATH. Never replace an existing runtime.
    if not (game / "SporeApp.exe").is_file():
        raise ValueError("Select the SporebinEP1 directory containing SporeApp.exe")
    target = game / "static_covrun32.dll"
    expected = digest(source)
    out = target.open("xb")
    try:
        with out:
            out.write(source.read_bytes())
        yield
    finally:
        if digest(target) != expected:
            raise ValueError(f"Runtime changed during collection. Inspect {target} before retrying.")
        target.unlink()


def collector():
    tool = shutil.which("Microsoft.CodeCoverage.Console.exe")
    if not tool:
        finder = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
        matches = subprocess.check_output([finder, "-products", "*", "-utf8", "-find",
            r"Common7\IDE\Extensions\Microsoft\CodeCoverage.Console\Microsoft.CodeCoverage.Console.exe"],
            encoding="utf8").splitlines()
        if not matches:
            raise ValueError("Install Microsoft.CodeCoverage.Console for native C++ coverage.")
        tool = matches[0]
    return tool


def clean_revision():
    if git("status", "--porcelain", "--untracked-files=all"):
        raise ValueError("Commit changes before recording E2E results. Use a clean checkout.")
    return git("rev-parse", "HEAD"), git("rev-parse", "HEAD^{tree}")


def arguments(case, options):
    driver, template, checks = CASES[case]
    values = {name: value for name, value in vars(options).items() if value is not None}
    try:
        args = [arg.format(**values) for arg in template]
    except KeyError as exc:
        raise ValueError(f"{case} requires --{exc.args[0]}") from None
    if case == "core" and options.fixture:
        args.append(str(options.fixture))
    if case == "core" and "installer" in values:
        args.extend(("--installer", str(values["installer"])))
    return [sys.executable, "-u", f"tests/{driver}_e2e.py", *args], checks


def run_case(case, command, checks, revision, probe, game, folder):
    folder.mkdir()
    report = dict(case=case, commit=revision[0], tree=revision[1], status="failed",
                  checks=[], probe_sha256=digest(probe))
    started = time.monotonic()
    try:
        context = nullcontext()
        dll = probe
        if game:
            tool = collector()
            session = uuid.uuid4().hex
            dll = folder / "LivingPlanet.dll"
            subprocess.run([tool, "instrument", probe, "-id", session, "-o", dll], check=True)
            context = runtime(folder / "static_covrun32.dll", game)
            command = [tool, "collect", "-id", session, "-f", "cobertura",
                       "-o", folder / "native.xml", *command]
        report["dll_sha256"] = digest(dll)
        command += ["--coverage-probe", str(dll)]
        with context, (folder / "driver.log").open("w", encoding="utf8") as log:
            with subprocess.Popen(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, encoding="utf8", errors="replace",
                                  env=dict(os.environ, PYTHONIOENCODING="utf8")) as process:
                for line in process.stdout:
                    log.write(line)
                    print(line, end="", flush=True)
                    if line.startswith("E2E-check "):
                        report["checks"].append(line.split()[1])
                    if line.startswith("E2E-DLL "):
                        report["installed"] = line.split()[1]
                code = process.wait()
        confirm(code, report["checks"], [*checks, "driver.complete"])
        if report.get("installed") != report["dll_sha256"]:
            raise ValueError("The game did not receive the expected diagnostic DLL.")
        if clean_revision() != revision:
            raise ValueError("Revision changed during E2E. Rerun on the final commit.")
        if game:
            report["files"] = native_lines(folder / "native.xml")
        report["status"] = "passed"
    finally:
        report["finished"] = time.time()
        report["seconds"] = round(time.monotonic() - started, 2)
        (folder / "report.json").write_text(json.dumps(report, indent=2), encoding="utf8")
    print(f"E2E-run: {case} {revision[1]} {report['dll_sha256']}")


def run(options):
    validate()
    jobs = [(case, *arguments(case, options)) for case in dict.fromkeys(options.cases)]
    if "flood" in options.cases or "landing" in options.cases:
        if options.planet < 1:
            raise ValueError("--planet must be positive")
    if options.game and not (options.game / "SporeApp.exe").is_file():
        raise ValueError("--game must point to SporebinEP1 containing SporeApp.exe")
    from core_campaign_e2e import running
    if running():
        raise ValueError("Close Spore before running E2E.")
    revision = clean_revision()
    folder = ROOT / "build/e2e" / uuid.uuid4().hex
    folder.mkdir(parents=True)
    print(f"Local reports: {folder}", flush=True)
    env = os.environ.copy()
    if options.game:
        env["CL"] = "/Z7"
        env["LINK"] = "/DEBUG:FULL /PROFILE /OPT:NOICF"
    subprocess.run(["cmd", "/c", "build.cmd", "core-e2e", "dll-only"], cwd=ROOT, env=env, check=True)
    if clean_revision() != revision:
        raise ValueError("The checkout changed while building the diagnostic DLL.")
    probe = folder / PROBE.name
    shutil.copyfile(PROBE, probe)
    if options.game:
        shutil.copyfile(PROBE.with_suffix(".pdb"), probe.with_suffix(".pdb"))
    for case, command, checks in jobs:
        run_case(case, command, checks, revision, probe, options.game, folder / case)
