"""Check the mod's stable SemVer, release notes and installer contents."""
import argparse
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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag")
    parser.add_argument("--package", type=Path)
    args = parser.parse_args()
    try:
        print(check(ROOT, args.tag, args.package))
    except (ValueError, OSError, ET.ParseError, BadZipFile) as error:
        parser.exit(1, f"Release check failed: {error}\n")
