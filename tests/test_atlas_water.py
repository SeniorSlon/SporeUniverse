from types import SimpleNamespace
import unittest
from unittest.mock import Mock

from atlas_water import set_water


class WaterControls(unittest.TestCase):
    def scenario(self, initial, *frames):
        run = Mock()
        run.frame.return_value.water = initial
        samples = iter(frames)

        def await_frame(label, condition):
            for water, coverage in samples:
                frame = SimpleNamespace(water=water, water_coverage=coverage)
                if condition(frame):
                    return frame
            raise TimeoutError(label)

        def event(name, action, *, expect_submerged):
            self.assertEqual(name, "atlas-terraformed")
            self.assertTrue(expect_submerged)
            action()
            return run.trace

        run.await_frame.side_effect = await_frame
        run.event.side_effect = event
        return run

    def test_flood(self):
        for start, end in ((.96, 1.), (.9, 1.), (.96, .995)):
            with self.subTest(start=start, end=end):
                run = self.scenario(start, (end, .8), (end, 1.))
                self.assertIs(set_water(run, 1.), run.trace)
                run.hud.assert_called_once_with(1140, 287)

    def test_stalled_below_target(self):
        run = self.scenario(.96, (.96, 1.))
        with self.assertRaisesRegex(TimeoutError, "water level"):
            set_water(run, 1.)

    def test_coverage_must_follow_level(self):
        run = self.scenario(.96, (1., .8), (1., .8))
        with self.assertRaisesRegex(TimeoutError, "coverage"):
            set_water(run, 1.)

    def test_already_flooded_has_no_change_event(self):
        run = self.scenario(1., (1., 1.))
        self.assertIsNone(set_water(run, 1.))
        run.hud.assert_not_called()

    def test_drain_multiple_steps(self):
        run = self.scenario(.3, (.2, .3), (.1, .2), (.1, .1))
        self.assertIs(set_water(run, .1), run.trace)
        self.assertEqual(run.hud.call_count, 2)
        run.hud.assert_called_with(888, 287)
