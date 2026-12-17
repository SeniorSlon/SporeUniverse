from dataclasses import dataclass
from math import floor, isclose, isfinite
from typing import Optional

CLIMATE_TOLERANCE = 0.0002
CLIMATE_LABELS = ("Температура", "Атмосфера", "Вода")
ORBIT_FIELDS = ("semi-major axis", "period", "perihelion.x", "perihelion.y", "perihelion.z",
                "plane normal.x", "plane normal.y", "plane normal.z", "eccentricity")


@dataclass(frozen=True)
class OrbitFrame:
    pid: int
    home: int
    system: int
    planet: int
    terraforming: bool
    climate: tuple
    native_climate: tuple
    orbit: Optional[tuple]
    choices: tuple
    visible: tuple
    hud_labels: tuple


def read_orbit(path, *, after=0):
    try:
        with path.open("rb") as stream:
            if after:
                stream.seek(after - 1)
                if stream.read(1) != b"\n":
                    stream.readline()
            rows = stream.read().rsplit(b"\n", 2)
    except FileNotFoundError:
        return None
    if len(rows) < 2:
        return None
    # A row is usable only after the game finishes writing its newline.
    row = rows[-2].removesuffix(b"\r")
    try:
        numeric, selectable, rendered, labels = row.split(b"|")
        tokens = numeric.split()
        pid, home, system, planet, terraforming = map(int, tokens[:5])
        scores = tuple(map(float, tokens[5:11]))
        null_orbit = int(tokens[11])
        orbit_fields = tuple(map(float, tokens[12:]))
        choices = tuple(map(int, selectable.split()))
        visible = tuple(map(int, rendered.split()))
        hud_labels = tuple(labels.decode("utf-8").split("\t")) if labels else ()
        if (not pid or not home or planet not in choices or terraforming not in (0, 1)
                or null_orbit not in (0, 1) or len(scores) != 6
                or len(orbit_fields) != (0 if null_orbit else len(ORBIT_FIELDS))
                or len(hud_labels) != (len(CLIMATE_LABELS) if terraforming else 0)
                or not all(map(isfinite, scores + orbit_fields))):
            raise ValueError("unexpected orbit or HUD fields")
    except (IndexError, ValueError) as error:
        raise ValueError(f"Invalid orbit snapshot at {path}: {row!r}") from error
    return OrbitFrame(pid, home, system, planet, bool(terraforming), scores[:3], scores[3:],
                      None if null_orbit else orbit_fields, choices, visible, hud_labels)


def climate_matches(expected, observed):
    return len(expected) == len(observed) and all(
        isclose(a, b, rel_tol=0, abs_tol=CLIMATE_TOLERANCE) for a, b in zip(expected, observed))


def require_climate(label, frame, expected, *, native=False):
    actual = frame.native_climate if native else frame.climate
    if not climate_matches(expected, actual):
        raise AssertionError(f"{label}, slot {frame.home}, planet {frame.planet}: "
                             f"expected climate (temperature, air, water) {expected}, got {actual}")


def require_hud_climate(label, frame, expected):
    temperature, atmosphere, water = expected
    percents = (floor(temperature * 100 + 0.5), floor(atmosphere * 100 + 0.5), floor(water * 100 + 0.00001))
    fields = tuple((name, f"{percent}%") for name, percent in zip(CLIMATE_LABELS, percents))
    if not frame.terraforming or tuple(tuple(text.split()) for text in frame.hud_labels) != fields:
        raise AssertionError(f"{label}, slot {frame.home}, planet {frame.planet}: "
                             f"expected HUD labels {fields}, got {frame.hud_labels}")


def require_restored_orbit(destroyed, saved, actual):
    if (actual.home, actual.system, actual.planet) != (saved.home, saved.system, saved.planet):
        raise AssertionError(f"Expected slot/system/planet {(saved.home, saved.system, saved.planet)}, "
                             f"got {(actual.home, actual.system, actual.planet)}")
    if any(destroyed in listing or listing.count(saved.planet) != 1 for listing in (actual.choices, actual.visible)):
        raise AssertionError(f"Slot {saved.home}, system {saved.system}: expected planet {destroyed} absent and "
                             f"planet {saved.planet} once on the map and in the HUD, got map {actual.visible} "
                             f"and HUD {actual.choices}")
    if saved.orbit is None or actual.orbit is None:
        raise AssertionError(f"Slot {saved.home}, planet {saved.planet}: "
                             f"expected a non-null orbit {saved.orbit}, got {actual.orbit}")
    differences = [f"{name}: expected {before}, got {after}"
                   for name, before, after in zip(ORBIT_FIELDS, saved.orbit, actual.orbit)
                   if not isclose(before, after, rel_tol=0.00001, abs_tol=0.0001)]
    if differences:
        raise AssertionError(f"Slot {saved.home}, planet {saved.planet}: orbit mismatch: {', '.join(differences)}")
    require_climate("Restored campaign climate", actual, saved.climate)
    require_climate("Restored native orbit record", actual, saved.climate, native=True)
    require_hud_climate("Restored planet card", actual, saved.climate)
