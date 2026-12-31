"""Water controls for the isolated lineage flooding scenario."""


def set_water(run, target):
    tolerance = .01
    last_change = None
    current = run.frame()
    while abs(current.water - target) > tolerance:
        before = current.water
        x = 1140 if before < target else 888
        last_change = run.event("atlas-terraformed", lambda: run.hud(x, 287), expect_submerged=True)
        current = run.await_frame(
            f"water level to change from {before:.1%} toward {target:.1%}",
            lambda f: abs(f.water - target) <= tolerance or abs(f.water - before) > .05,
        )
    run.await_frame(f"independent global water coverage near {target:.1%}",
                    lambda f: abs(f.water_coverage - target) < .035)
    return last_change
