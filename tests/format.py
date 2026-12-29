#!/usr/bin/env python3
"""Every C, C++ and C# file of ours as clang-format leaves it, by the .clang-format of its folder. One version of the
program, since each formats a little differently: LLVM's own, or `pip install -r tests/requirements.txt`.

  format.py [--fix] [file...]
"""
import argparse
import concurrent.futures as futures
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VERSION = "22.1.8"
OURS = ("game/src/", "launcher/src/", "tests/")
# written by a program, or a picture made of numbers
MADE = {"game/src/runtime/gfx/mgs_menu_glyphs.h", "game/src/runtime/gfx/subtitle_layout_pal.h", "tests/launcher-decoders/Vectors.cs"}


def program():
    for p in (os.environ.get("CLANG_FORMAT"), shutil.which("clang-format"), r"C:\Program Files\LLVM\bin\clang-format.exe"):
        if p and Path(p).exists():
            m = re.search(r"version ([\d.]+)", subprocess.run([p, "--version"], capture_output=True, text=True).stdout)
            if m and m.group(1) == VERSION:
                return p
    sys.exit("needs clang-format " + VERSION)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="*")
    ap.add_argument("--fix", action="store_true")
    o = ap.parse_args()
    clang = program()
    names = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-co", "--exclude-standard"], capture_output=True, text=True, encoding="utf-8", check=True).stdout.splitlines()
    names = [n for n in names if n.startswith(OURS) and Path(n).suffix in (".cpp", ".c", ".h", ".cs") and n not in MADE and (ROOT / n).is_file()]
    if o.files:
        names = [n for n in names if n in {Path(f).as_posix() for f in o.files}]

    def one(n):
        p = ROOT / n
        was = p.read_bytes()
        r = subprocess.run([clang, "--style=file", str(p)], capture_output=True)
        if r.returncode:
            return n, r.stderr.decode(errors="replace")[:200]
        if r.stdout.replace(b"\r\n", b"\n") == was.replace(b"\r\n", b"\n"):
            return n, ""
        if o.fix:
            p.write_bytes(r.stdout.replace(b"\r\n", b"\n"))
        return n, "formatted" if o.fix else "not as clang-format leaves it"
    with futures.ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 4)) as pool:
        bad = [x for x in pool.map(one, names) if x[1]]
    for n, why in bad:
        print("%s: %s" % (n, why))
    print("%d files, %d %s" % (len(names), len(bad), "formatted" if o.fix else "to format"))
    return 1 if bad and not o.fix else 0


if __name__ == "__main__":
    sys.exit(main())
