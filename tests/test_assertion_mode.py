import os
from pathlib import Path
import subprocess
import sys
import unittest


# Stop at the first driver call, before it can access a window or profile.
ENTRY_PROBE = """
import runpy
import sys
from types import SimpleNamespace

sys.modules["PIL"] = SimpleNamespace(Image=None, ImageStat=None)
sys.argv = sys.argv[1:]

def stop_at_driver(frame, event, arg):
    if event != "call":
        return
    code = frame.f_code
    if code.co_filename.endswith("native_solar_e2e.py") and code.co_name == "run":
        raise SystemExit("driver reached")
    if code.co_name == "__init__" and code.co_filename.endswith(("first_season_e2e.py", "game_e2e.py")):
        raise SystemExit("driver reached")

sys.setprofile(stop_at_driver)
runpy.run_path(sys.argv[0], run_name="__main__")
"""


class AssertionMode(unittest.TestCase):
    def test_drivers_reject_optimization_before_input(self):
        for driver in ("native_solar", "game", "first_season", "evolution", "planet_flight"):
            args = [driver + "_e2e.py", "--pid", "0", "--output", "unused"]
            if driver not in ("native_solar", "game"):
                args.extend(["--organ", "membrane"])
            for mode in ("normal", "-O", "-OO", "PYTHONOPTIMIZE"):
                with self.subTest(driver=driver, mode=mode):
                    env = os.environ.copy()
                    env.pop("PYTHONOPTIMIZE", None)
                    if mode == "PYTHONOPTIMIZE":
                        env["PYTHONOPTIMIZE"] = "1"
                    flags = [mode] if mode in ("-O", "-OO") else []
                    result = subprocess.run(
                        [sys.executable, *flags, "-c", ENTRY_PROBE, *args],
                        cwd=Path(__file__).parent, env=env, capture_output=True, text=True, timeout=15,
                    )
                    if mode == "normal":
                        self.assertEqual(result.stderr.strip(), "driver reached")
                    else:
                        self.assertEqual(result.returncode, 2, result.stderr)
                        self.assertIn("PYTHONOPTIMIZE", result.stderr)
                        self.assertNotIn("driver reached", result.stderr)
