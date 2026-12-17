from dataclasses import replace
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from campaign_orbit import ORBIT_FIELDS, read_orbit, require_hud_climate, require_restored_orbit


def snapshot(*, planet=43, null=False, terraforming=True,
             hud=("Температура  60%", "Атмосфера  70%", "Вода  55%")):
    orbit = "1" if null else "0 140 89.6 140 0 0 0 0 1 0"
    return (f"901 7 19 {planet} {int(terraforming)} .6 .7 .55 .6 .7 .55 {orbit} | {planet} | {planet}|"
            + ("\t".join(hud) if terraforming else "")).encode("utf-8")


class CampaignOrbitTests(unittest.TestCase):
    def setUp(self):
        folder = TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.trace = Path(folder.name) / "campaign-orbit.tsv"

    def frame(self, **fields):
        self.trace.write_bytes(snapshot(**fields) + b"\r\n")
        return read_orbit(self.trace)

    def test_requires_current_complete_snapshot(self):
        stale = snapshot(planet=42)
        fresh = snapshot(planet=43)
        self.trace.write_bytes(stale + b"\n" + stale[:17])
        offset = self.trace.stat().st_size
        self.assertIsNone(read_orbit(self.trace, after=offset))
        with self.trace.open("ab") as stream:
            stream.write(stale[17:] + b"\n")
        self.assertIsNone(read_orbit(self.trace, after=offset))
        with self.trace.open("ab") as stream:
            stream.write(fresh + b"\r\n" + stale[:17])
        self.assertEqual(read_orbit(self.trace, after=offset).planet, 43)

    def test_reads_and_checks_literal_hud_even_with_correct_scores(self):
        saved = self.frame()
        self.assertEqual(saved.hud_labels, ("Температура  60%", "Атмосфера  70%", "Вода  55%"))
        require_hud_climate("before save", saved, saved.climate)
        require_restored_orbit(42, saved, saved)
        stale_card = self.frame(hud=("Температура  60%", "Атмосфера  70%", "Вода  45%"))
        with self.assertRaisesRegex(AssertionError, "before save.*55%.*45%"):
            require_hud_climate("before save", stale_card, saved.climate)
        with self.assertRaisesRegex(AssertionError, "Restored planet card.*55%.*45%"):
            require_restored_orbit(42, saved, stale_card)

    def test_water_shows_whole_percent_reached(self):
        below = self.frame(hud=("Температура  60%", "Атмосфера  70%", "Вода  24%"))
        at_threshold = self.frame(hud=("Температура  60%", "Атмосфера  70%", "Вода  25%"))
        require_hud_climate("below threshold", below, (.6, .7, .249))
        require_hud_climate("at threshold", at_threshold, (.6, .7, .2499999702))
        with self.assertRaisesRegex(AssertionError, "below threshold.*24%.*25%"):
            require_hud_climate("below threshold", at_threshold, (.6, .7, .249))

    def test_rejects_null_or_changed_stable_orbit(self):
        saved = self.frame()
        missing_orbit = self.frame(null=True)
        self.assertIsNone(missing_orbit.orbit)
        with self.assertRaisesRegex(AssertionError, "non-null orbit"):
            require_restored_orbit(42, saved, missing_orbit)
        for field in ("plane normal.x", "eccentricity", "period"):
            with self.subTest(field=field):
                changed = list(saved.orbit)
                changed[ORBIT_FIELDS.index(field)] += .125
                with self.assertRaisesRegex(AssertionError, field):
                    require_restored_orbit(42, saved, replace(saved, orbit=tuple(changed)))

    def test_normal_orbit_frame_still_has_climate_without_terraform_labels(self):
        frame = self.frame(terraforming=False)
        self.assertFalse(frame.terraforming)
        self.assertEqual(frame.climate, (.6, .7, .55))
        self.assertEqual(frame.hud_labels, ())

    def test_rejects_completed_snapshot_without_hud_fields(self):
        no_hud = snapshot().rsplit(b"|", 1)[0]
        self.trace.write_bytes(no_hud + b"\n")
        with self.assertRaisesRegex(ValueError, "Invalid orbit snapshot"):
            read_orbit(self.trace)
