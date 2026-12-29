#!/usr/bin/env python3
"""The Dawn package the game is built with, for the tests that draw: the version and the SHA-256 are the build's own
(game/extern/aurora/cmake/AuroraDependencyVersions.cmake). Prints the folder to give as MGSTT_DAWN.

  dawn.py <folder> [--package FILE]      FILE: one downloaded before
"""
import argparse
import hashlib
import platform
import re
import sys
import tarfile
import urllib.request
from pathlib import Path

VERSIONS = Path(__file__).resolve().parents[1] / "game/extern/aurora/cmake/AuroraDependencyVersions.cmake"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder", type=Path)
    ap.add_argument("--package", type=Path)
    o = ap.parse_args()
    text = VERSIONS.read_text(encoding="utf-8")
    version = re.search(r'AURORA_DAWN_VERSION "([^"]+)"', text).group(1)
    system = "%s-%s" % (platform.system().lower(), platform.machine().lower())
    want = re.search(r"_aurora_sha256_dawn_%s_%s ([0-9a-f]{64})" % (re.escape(version), re.escape(system)), text)
    if not want:
        sys.exit("no Dawn package is known for %s" % system)
    if o.package:
        data = o.package.read_bytes()
    else:
        with urllib.request.urlopen("https://github.com/encounter/dawn/releases/download/%s/dawn-%s.tar.gz" % (version, system), timeout=120) as r:
            data = r.read()
    got = hashlib.sha256(data).hexdigest()
    if got != want.group(1):
        sys.exit("Dawn %s for %s is not the one expected: %s" % (version, system, got))
    o.folder.mkdir(parents=True, exist_ok=True)
    package = o.folder / "dawn.tar.gz"
    package.write_bytes(data)
    with tarfile.open(package) as t:
        t.extractall(o.folder, filter="data")
    package.unlink()
    made = next((p.parent.parent for p in sorted(o.folder.rglob("webgpu")) if p.parent.name == "include"), None)
    if not made:
        sys.exit("no include/webgpu in the package")
    print(made.as_posix())


if __name__ == "__main__":
    main()
