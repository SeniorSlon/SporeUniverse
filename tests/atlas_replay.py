"""Prepare the isolated SporeLivingPlanet copy before a lineage replay."""

import math
import os
from pathlib import Path
import re
import stat

from slot_card import slot_home

UINT32_MAX = 0xffffffff


def prepare_replay(directory):
    # Only the working copy is disposable. Keep campaign saves and plant paints.
    patterns = (
        "core-command", "core-command.tmp", "stars.tmp", "stars.tsv",
        "wheel-e2e.flag", "wheel-state.log", "capture-*.request",
        "lineage-*.request", "lineage-*.flag", "lineage-*.bmp", "lineage-*.tsv",
        "capture.request", "capture-*.bmp", "capture-*.bmp.tmp", "native-surface-capture.flag",
        "galaxy-atlas.tsv", "core-state.log", "core-ship.log", "native-solar*.tsv", "render-probe.tsv",
    )
    for path in directory.iterdir():
        if any(path.match(pattern) for pattern in patterns):
            path.unlink()


def check_surface(fixture, planet):
    if os.environ.get("SPORE_ATLAS_RESUME_PLANET"):
        raise ValueError("Unset SPORE_ATLAS_RESUME_PLANET before replaying a surface slot. "
                         "Automatic navigation can select a system before the slot check.")
    # A read error is fatal even if another slot matches. substitute copies
    # both trees in full, and the unreadable file could hide another match.
    try:
        _require_directory(fixture / "Spore/Games/Game0", "Copy the saved game including its .spo file.")
        _require_directory(fixture / "SporeLivingPlanet", "Copy the Atlas campaign from this slot.")
        # GetEnvironmentVariableW(name, nullptr, 0) includes the terminating NUL.
        return surface_home(fixture, planet, clean_run="SPORE_ATLAS_CLEAN_RUN" in os.environ)
    except OSError as error:
        raise _read_failure(error, fixture) from error


def _read_failure(error, path):
    # A Windows read on an already open file may fail without a filename.
    detail = str(error) if error.filename else f"{error} ({path})"
    if isinstance(error, PermissionError):
        return ValueError(f"{detail}. Close any program using this copy, check read permissions and retry.")
    return ValueError(f"{detail}. Check that the copied files are still available and retry.")


def _require_directory(path, remedy):
    try:
        if stat.S_ISDIR(path.stat().st_mode):
            return
    except (FileNotFoundError, NotADirectoryError):
        pass
    raise ValueError(f"Missing {path}. {remedy}")


def _offline_slots(fixture, game):
    # substitute renames both active trees before copying. A junction into either
    # tree would disappear even if the top-level fixture itself was offline.
    roots = (("APPDATA", "Spore"), ("LOCALAPPDATA", "SporeLivingPlanet"))
    active = {Path(os.environ[var]) / name for var, name in roots if os.environ.get(var)}
    active |= {path.resolve() for path in active}
    identities = [path.stat() for path in active if path.exists()]
    # Collect cards while checking links. A second glob could silently suppress
    # an access error and report an empty slot directory.
    slots = []
    for _, name in roots:
        for path in _checked_files(fixture / name, active, identities, name, set()):
            if path.parent == game and path.match("*.spo"):
                slots.append(path)
    return sorted(slots)


def _require_offline(item, active, identities, name):
    # resolve() alone hides a chain that passes through an active tree.
    pending = item.absolute()
    seen = set()
    while pending not in seen:
        seen.add(pending)
        if any(pending.is_relative_to(root) or root.is_relative_to(pending) for root in active):
            raise ValueError(f"Use an offline copy of {name} for the surface replay. Check {item}.")
        current = Path(pending.anchor)
        for index, part in enumerate(pending.parts[1:], 2):
            current /= part
            info = current.lstat()
            # The same NTFS directory may be reached through a short 8.3 name.
            if any(os.path.samestat(info, root) for root in identities):
                raise ValueError(f"Use an offline copy of {name} for the surface replay. Check {item}.")
            junction = getattr(info, "st_reparse_tag", 0) == getattr(stat, "IO_REPARSE_TAG_MOUNT_POINT", -1)
            if stat.S_ISLNK(info.st_mode) or junction:
                target = os.readlink(current)
                if os.name == "nt":
                    target = target.replace("\\\\?\\UNC\\", "\\\\").removeprefix("\\\\?\\")
                pending = Path(os.path.abspath(current.parent / target)).joinpath(*pending.parts[index:])
                break
        else:
            resolved = current.resolve()
            if any(root.is_relative_to(resolved) for root in active):
                raise ValueError(f"Use an offline copy of {name} for the surface replay. Check {item}.")
            return resolved
    raise ValueError(f"Directory loop at {item}. Use an offline copy of {name}.")


def _checked_files(folder, active, identities, name, ancestors):
    resolved = _require_offline(folder, active, identities, name)
    if resolved in ancestors:
        raise ValueError(f"Directory loop at {folder}. Use an offline copy of {name}.")
    with os.scandir(folder) as entries:
        for entry in entries:
            path = Path(entry.path)
            if entry.is_dir():
                yield from _checked_files(path, active, identities, name, ancestors | {resolved})
            else:
                if entry.is_symlink():
                    _require_offline(path, active, identities, name)
                yield path


def surface_home(fixture, planet, *, clean_run=False):
    """Check slot/campaign identity and world membership before any build or profile change."""
    if not 1 <= planet <= UINT32_MAX:
        raise ValueError("--planet must be a positive uint32 ID (1..4294967295)")
    game = fixture / "Spore/Games/Game0"
    slots = _offline_slots(fixture, game)
    if not slots:
        raise ValueError(f"Missing Space slot in {game}. Copy the saved game including its .spo file.")
    folder = fixture / "SporeLivingPlanet"
    if clean_run:
        folder /= "atlas-clean-run"
    problems = []
    matches = set()
    for slot in slots:
        reading = slot
        try:
            home = slot_home(slot)
            campaign = folder / f"galaxy-stage-{home}.sav"
            reading = campaign
            try:
                regular = stat.S_ISREG(campaign.stat().st_mode)
            except FileNotFoundError:
                regular = False
            if not regular:
                raise ValueError(f"Missing {campaign} for {slot.name}. Copy the matching campaign.")
            if planet not in campaign_planets(campaign):
                raise ValueError(f"Planet {planet} absent from {campaign}. Check --planet and the slot.")
            matches.add(home)
        except OSError as error:
            raise _read_failure(error, reading) from error
        except UnicodeDecodeError:
            problems.append(f"Invalid UTF-8 in {campaign}. Copy the finished campaign again.")
        except ValueError as error:
            problems.append(str(error))
    if not matches:
        raise ValueError("No matching surface fixture. " + " ".join(problems))
    if len(matches) > 1:
        raise ValueError(f"Planet {planet} belongs to multiple campaigns. Use a copy with one matching slot.")
    return matches.pop()


_QUOTED = r'"(?:[^"\\]|\\.)*"'
_NUMBER = re.compile(r"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?")


def _tokens(text):
    # std::quoted applies only to names. Preserve raw IDs and numeric fields.
    return re.findall(_QUOTED + r"(?=\s|$)|\S+", text, flags=re.ASCII)


def _campaign_uint32(text, field, path):
    # Bound the conversion even on Python versions with no decimal digit limit.
    digits = text.lstrip("0") or "0"
    if text.isascii() and text.isdigit() and len(digits) <= 10:
        value = int(digits)
        if value <= UINT32_MAX:
            return value
    raise ValueError(f"Invalid {field} in {path}. Use a save with unsigned 32-bit decimal values.")


def campaign_planets(path):
    # Legacy formats through PlayerFounders have fixed-width world records.
    # Modern writeCampaign emits one world per line, then contacts and galaxies.
    # Full simulation validation belongs to readCampaign in campaign_format.cpp.
    with path.open(encoding="utf8") as stream:
        header = []
        for line in stream:
            line = line.strip(" \t\r\n\v\f")
            if line:
                header.extend(re.split(r"\s+", line, maxsplit=2 - len(header), flags=re.ASCII))
                if len(header) >= 2:
                    break
        if len(header) < 2 or not re.fullmatch(r"GALAXY(?:[1-9]|1[0-8])", header[0]):
            raise ValueError(f"Invalid campaign header in {path}. Use a supported galaxy save.")
        count = _campaign_uint32(header[1], "world count", path)
        version = int(header[0][len("GALAXY"):])
        fields = 12  # climate, species and population
        if version >= 2:
            fields += 9  # lineage
        if version >= 3:
            fields += 1  # galaxy
        if version >= 4:
            fields += 1  # ecosystem seed
        if version < 8:
            if version >= 4:
                fields += 3 * 5  # three founder branches
            fields += int(version >= 5) + int(version >= 7)  # staff and player founder
            tokens = iter(_tokens((header[2] + "\n" if len(header) == 3 else "") + stream.read()))
        else:
            fields += 1  # branch count before variable-length branch data
        worlds = set()
        for index in range(count):
            if version < 8:
                key, name = next(tokens, ""), next(tokens, "")
                prefix = [next(tokens, "") for _ in range(fields)]
            else:
                row = header[2] if index == 0 and len(header) == 3 else stream.readline()
                parts = _tokens(row)
                key, name = parts[:2] if len(parts) >= 2 else ("", "")
                prefix = parts[2:2 + fields]
            if not key:
                raise ValueError(f"Incomplete planet record in {path}. Copy the finished save.")
            key = _campaign_uint32(key, "planet ID", path)
            if '"' in name and not re.fullmatch(_QUOTED, name):
                raise ValueError(f"Invalid quoted planet name in {path}. Copy the finished save.")
            if not name or name == '""' or len(prefix) != fields or not all(prefix):
                raise ValueError(f"Incomplete planet record in {path}. Copy the finished save.")
            try:
                if not all(_NUMBER.fullmatch(field) and math.isfinite(float(field)) for field in prefix):
                    raise ValueError
            except ValueError as error:
                raise ValueError(f"Invalid planet data in {path}. Copy the finished save.") from error
            if key in worlds:
                raise ValueError(f"Found duplicate planet ID {key} in {path}. Copy the finished save.")
            worlds.add(key)
    return worlds
