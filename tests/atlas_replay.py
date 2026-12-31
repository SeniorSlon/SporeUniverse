"""Prepare the isolated SporeLivingPlanet copy before a lineage replay."""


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
