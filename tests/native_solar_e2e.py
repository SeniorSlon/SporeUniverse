"""Verify Living Planet using the actual Space Stage and Windows input."""

import argparse
import math
import os
from pathlib import Path
import time

from e2e import parse_game_args
from first_season_e2e import Driver


def run(pid, output):
    directory = Path(os.environ['LOCALAPPDATA']) / 'SporeLivingPlanet'
    trace = directory / 'native-solar.tsv'
    offset = trace.stat().st_size if trace.exists() else 0
    canvas = Driver(pid, directory, time.monotonic() + 120)
    _, canvas.hwnd, canvas.pid = canvas.candidates()[0]
    output.mkdir(parents=True, exist_ok=True)

    def wait(event, predicate=lambda _: True, timeout=14):
        nonlocal offset
        deadline = time.monotonic() + timeout
        latest = None
        while time.monotonic() < deadline:
            canvas.check_target()
            if trace.exists():
                with trace.open() as log:
                    log.seek(offset)
                    while line := log.readline():
                        offset = log.tell()
                        tag, *fields = line.split()
                        latest = fields
                        if tag == event and predicate(fields):
                            return fields
            time.sleep(.06)
        raise AssertionError((event, latest))

    def position(fields):
        return tuple(map(float, fields[2:5]))

    canvas.tap('F7')
    orbit = wait('orbit')
    assert orbit[0] != orbit[1]
    canvas.image().save(output / '01-orbit.png')
    with canvas.held('W'):
        fixed = wait('orbit')
    assert fixed[0:2] == orbit[0:2]
    canvas.tap('SPACE')
    start = wait('depart')
    with canvas.held('Q'):
        wait('flight', lambda f: abs(position(f)[2] - position(start)[2]) > float(f[7]) * .1)
    canvas.image().save(output / '02-departure.png')
    canvas.tap('R')
    with canvas.held('W'):
        arrived = wait('arrived', timeout=45)
    assert arrived[0:2] == orbit[0:2]
    assert math.dist(position(start), position(arrived)) > float(arrived[7])
    assert float(arrived[6]) <= float(arrived[7]) * 1.01
    canvas.image().save(output / '03-arrival.png')
    canvas.tap('ESC')
    wait('exit')
    canvas.image().save(output / '04-stock-camera.png')
    print('Native orbit, 3D steering, neighboring planet and stock camera restoration passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parse_game_args(parser)
    run(args.pid, args.output)
