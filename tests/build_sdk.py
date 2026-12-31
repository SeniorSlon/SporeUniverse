"""Reuse only a complete Release Win32 SDK library for the pinned revision."""

import hashlib
from pathlib import Path
import subprocess
import sys


def fingerprint(library, revision):
    return f"{revision} {hashlib.sha256(library.read_bytes()).hexdigest()}\n"


def ensure_library(sdk, revision, stamp):
    library = sdk / "lib/Release/SporeModAPIBase.lib"
    if stamp.is_file() and library.is_file() and library.stat().st_size:
        if stamp.read_bytes() == fingerprint(library, revision).encode():
            return

    stamp.unlink(missing_ok=True)
    library.unlink(missing_ok=True)
    project = sdk / "Spore ModAPI/Spore ModAPI.vcxproj"
    subprocess.run(["msbuild", str(project), "/t:Rebuild", "/p:Configuration=Release",
                    "/p:Platform=Win32", "/p:PlatformToolset=v143", "/m:3", "/v:quiet"], check=True)
    if not library.is_file() or not library.stat().st_size:
        raise RuntimeError(f"MSBuild produced no usable {library}. Check the Release Win32 output path.")
    temporary = stamp.with_suffix(".tmp")
    temporary.write_bytes(fingerprint(library, revision).encode())
    temporary.replace(stamp)


if __name__ == "__main__":
    ensure_library(Path(sys.argv[1]), sys.argv[2], Path("build/sdk-cache.txt"))
