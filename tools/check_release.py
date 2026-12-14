"""Check the mod's stable SemVer, release notes and installer contents."""
import argparse
import hashlib
import subprocess
from pathlib import Path
import re
import xml.etree.ElementTree as ET
from zipfile import BadZipFile, ZipFile

ROOT = Path(__file__).resolve().parents[1]
STABLE = r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}"


def check(root, tag=None, package=None):
    manifest = (root / "ModInfo.xml").read_bytes()
    mod = ET.fromstring(manifest)
    payload = ["LivingPlanet.dll", "LivingPlanetDialogue.package"]
    if mod.get("unique") != "LivingPlanetStage":
        raise ValueError("Expected LivingPlanetStage manifest")
    if sorted(el.text or "" for el in mod.findall("prerequisite")) != sorted(payload):
        raise ValueError("Installer prerequisites differ from the mod payload")
    version = mod.get("version", "")
    if not re.fullmatch(STABLE, version):
        raise ValueError(f"Expected stable MAJOR.MINOR.PATCH in ModInfo.xml, got {version!r}")
    notes = (root / "CHANGELOG.md").read_text(encoding="utf-8").splitlines()
    if "## Не выпущено" not in notes:
        raise ValueError("Missing unreleased section in CHANGELOG.md")
    if tag is not None:
        if tag != f"v{version}":
            raise ValueError(f"Requested {tag}, but ModInfo.xml declares {version}")
        for filename, label in (("README.md", "Версия"), ("README.en.md", "Version")):
            lines = (root / filename).read_text(encoding="utf-8").splitlines()
            versions = [line[len(label) + 1:] for line in lines if line.startswith(label + " ")]
            if versions != [version]:
                found = ", ".join(versions) or "(missing)"
                raise ValueError(f"{filename}: expected {version}, found {found}")
        unreleased = notes.index("## Не выпущено") + 1
        heading = next((i for i in range(unreleased, len(notes)) if notes[i].startswith("## ")), len(notes))
        if any(line.strip() for line in notes[unreleased:heading]):
            raise ValueError("Move unreleased entries into the candidate release notes")
        if heading == len(notes) or notes[heading] != f"## {version}":
            raise ValueError(f"The newest release heading must be '## {version}'")
        end = next((i for i in range(heading + 1, len(notes)) if notes[i].startswith("## ")), len(notes))
        if not any(line.strip() for line in notes[heading + 1:end]):
            raise ValueError(f"Empty release notes for {version}")
    if package is not None:
        with ZipFile(package) as archive:
            expected = ["ModInfo.xml", *payload]
            if sorted(archive.namelist()) != sorted(expected):
                raise ValueError("Unexpected, duplicate or missing installer entries")
            if archive.read("ModInfo.xml") != manifest:
                raise ValueError("Packaged ModInfo.xml differs from source")
            for name in expected[1:]:
                data = archive.read(name)
                if not data or data != (root / "build" / name).read_bytes():
                    raise ValueError(f"Installer differs from build/{name}")
    return version


def candidate_revision():
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=ROOT).rstrip(b"\r\n")

    if git("rev-parse", "--show-prefix"):
        raise ValueError("Candidate build requires the mod's own Git checkout or worktree.")
    if git("status", "--porcelain", "--untracked-files=all", "--ignore-submodules=none"):
        raise ValueError("Candidate build needs a clean checkout. Use a separate checkout of the PR commit.")
    return git("rev-parse", "HEAD").decode("ascii")


def build_candidate():
    revision = candidate_revision()
    subprocess.run(["cmd", "/c", "build.cmd", "release", "dll-only"], cwd=ROOT, check=True)
    digest = hashlib.sha256((ROOT / "build/LivingPlanet.dll").read_bytes()).hexdigest()
    if candidate_revision() != revision:
        raise ValueError("Revision changed during build. Rebuild the revision under review.")
    print(f"Commit {revision}\nLivingPlanet.dll SHA-256 {digest}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag")
    parser.add_argument("--package", type=Path)
    parser.add_argument("--build-dll", action="store_true", help="Build and identify the release DLL for a clean commit")
    args = parser.parse_args()
    if args.build_dll and (args.tag or args.package):
        parser.error("--build-dll is a separate build operation")
    try:
        if args.build_dll:
            build_candidate()
        else:
            print(check(ROOT, args.tag, args.package))
    except (ValueError, OSError, subprocess.CalledProcessError, ET.ParseError, BadZipFile) as error:
        parser.exit(1, f"Release check failed: {error}\n")
