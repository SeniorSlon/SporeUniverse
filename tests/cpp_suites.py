"""Discover fast suites. SDK-linked suites run in build.cmd after the DLL build."""
import json
from pathlib import Path
import subprocess

SDK_SUITES = {"campaign_format_tests.cpp", "planet_inventory_tests.cpp"}


def suites(root):
    manifest = root / "tests/cpp_sources.json"
    # Revisions before the manifest used these two link dependencies in build.cmd.
    extra = json.loads(manifest.read_text(encoding="utf8")) if manifest.exists() else {
        "season_tests.cpp": ["src/season.cpp"],
        "season_camera_tests.cpp": ["src/season_camera.cpp"],
    }
    for path in sorted((root / "tests").glob("*_tests.cpp")):
        if path.name not in SDK_SUITES:
            yield path.relative_to(root).as_posix(), extra.get(path.name, [])


def run_fast(root):
    for test, sources in suites(root):
        exe = f"build/{Path(test).stem}.exe"
        print(f"Running {test}", flush=True)
        subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/W4",
                        "/DNOMINMAX", test, *sources, "/Fobuild\\", f"/Fe{exe}"],
                       cwd=root, check=True)
        subprocess.run([exe], cwd=root, check=True)


if __name__ == "__main__":
    run_fast(Path(__file__).resolve().parents[1])
