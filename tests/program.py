#!/usr/bin/env python3
"""Builds the whole program, runtime and all, without a disc: tests/instructions writes a small main.dol in the game's
place. What this proves is that our sources compile without a warning and link, for one edition; the game is not in it.

  program.py <build folder> [--edition GGSPA4] [--jobs N] [-D NAME=VALUE]... [--same-as <another build folder>]

--same-as: the program must be the one built there, byte for byte, and have no path of the computer that built it: the same
source gives the same program in whatever folder (run it from a copy of the source in another place).
"""
import argparse
import hashlib
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EDITIONS = ("GGSEA4", "GGSPA4", "GGSJA4", "GGSJA4-KO")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder", type=Path)
    ap.add_argument("--edition", default="GGSPA4", choices=EDITIONS)
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--same-as", type=Path)
    ap.add_argument("-D", action="append", default=[], metavar="NAME=VALUE")
    o = ap.parse_args()
    folder = o.folder.resolve()
    folder.mkdir(parents=True, exist_ok=True)
    t = time.time()
    subprocess.run([sys.executable, ROOT / "tests/instructions/program.py", folder / "program"], check=True)
    clang = ("clang-cl", "clang-cl") if os.name == "nt" else ("clang", "clang++")
    options = {
        "CMAKE_BUILD_TYPE": "Release", "CMAKE_C_COMPILER": clang[0], "CMAKE_CXX_COMPILER": clang[1],
        "MGSTT_GAME_ID": o.edition.split("-")[0], "MGSTT_CONFIG_NAME": o.edition, "MGSTT_STRICT": "ON", "MGSTT_GEN_FILES": "8",
        "MGSTT_DOL": (folder / "program/main.dol").as_posix(), "MGSTT_CONFIG_DIR": (folder / "program/config").as_posix(),
    }
    options.update(d.split("=", 1) for d in o.D)
    build = folder / "build"
    subprocess.run(["cmake", "-S", ROOT / "game", "-B", build, "-G", "Ninja", *("-D%s=%s" % kv for kv in options.items())], check=True)
    subprocess.run(["cmake", "--build", build, "--target", "mgsrecomp", "mgstt_runtime", "--parallel", str(o.jobs)], check=True)
    made = [p for p in (build / ("mgstt_%s" % o.edition), build / ("mgstt_%s.dll" % o.edition)) if p.is_file()]
    if not made:
        print("nothing was linked")
        return 1
    data = made[0].read_bytes()
    print("%s: %d bytes, %s, %.0f s" % (made[0].name, len(data), hashlib.sha256(data).hexdigest(), time.time() - t))
    if o.same_as:
        other = (o.same_as / "build" / made[0].name).read_bytes()
        for where in (str(ROOT), str(folder)):
            if where.encode() in data or where.replace("\\", "/").encode() in data:
                print("it has a path of this computer's in it: " + where)
                return 1
        if other != data:
            at = next((i for i, (a, b) in enumerate(zip(data, other)) if a != b), min(len(data), len(other)))
            print("not the one of %s: %d and %d bytes, different from %#x on" % (o.same_as, len(data), len(other), at))
            return 1
        print("the same as in %s" % o.same_as)
    return 0


if __name__ == "__main__":
    sys.exit(main())
