#!/usr/bin/env python3
"""clang-tidy over the game's own C++, with the rules of .clang-tidy: any warning fails.

  tidy.py <build folder> [--jobs N] [--part K/N] [--only TEXT]     the folder has CMake's compile_commands.json
                                                                    (tests/program.py makes one without a disc)
Aurora and the generated code are not looked at. CLANG_TIDY: which one to run.
A file with three defects of its own is looked at first, with the same rules: a tool that lets one pass proves nothing.
"""
import argparse
import concurrent.futures as futures
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SAID = re.compile(r"^(\S.*?):(\d+):(\d+): (?:warning|error): (.*) \[([\w.,-]+)\]$", re.M)

# the rule each of them must be told by
KNOWN = {
    "performance-unnecessary-value-param": "unsigned long long all(std::vector<int> v) { return v.size(); }",
    "bugprone-use-after-move": "size_t left(std::string s) { std::string t = std::move(s); return t.size() + s.size(); }",
    "clang-analyzer-core.NullDereference": "int first(int* p) { if (p) return 1; return *p; }",
}


def blind(tidy):
    """the known defects it does not tell"""
    with tempfile.TemporaryDirectory(prefix="tidy ") as d:
        f = Path(d) / "known.cpp"
        f.write_text("#include <string>\n#include <utility>\n#include <vector>\n" + "\n".join(KNOWN.values()) + "\n", encoding="utf-8")
        r = subprocess.run([tidy, "--quiet", "--config-file=" + str(ROOT / ".clang-tidy"), str(f), "--", "-std=c++20"], capture_output=True,
                           text=True, encoding="utf-8", errors="replace")
        said = {rule for m in SAID.finditer(r.stdout) for rule in m[5].split(",")}
        return [k for k in KNOWN if k not in said]


def ours(path, root=ROOT):
    """its name from game/src, or None"""
    path = os.path.normpath(path).replace("\\", "/")
    head = str(root).replace("\\", "/") + "/game/src/"
    return "game/src/" + path[len(head):] if path.lower().startswith(head.lower()) else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build", type=Path)
    ap.add_argument("--jobs", type=int, default=max(2, (os.cpu_count() or 4) // 3))
    ap.add_argument("--part", default="1/1")
    ap.add_argument("--only", default="")
    o = ap.parse_args()
    tidy = os.environ.get("CLANG_TIDY") or shutil.which("clang-tidy") or r"C:\Program Files\LLVM\bin\clang-tidy.exe"
    if missed := blind(tidy):
        sys.exit("the analyzer does not tell the defects put there for it: " + ", ".join(missed))
    commands = json.loads((o.build / "compile_commands.json").read_text(encoding="utf-8"))
    files = sorted({f for c in commands for f in [os.path.join(c["directory"], c["file"])] if ours(f) and o.only in ours(f)})
    k, n = map(int, o.part.split("/"))
    files, found, broken, t = files[k - 1::n], {}, [], time.time()
    if not files:
        sys.exit("no file of the game's in " + str(o.build))

    def one(f):
        r = subprocess.run([tidy, "-p", str(o.build), "--quiet", "--config-file=" + str(ROOT / ".clang-tidy"), "--header-filter=.*[/\\\\]game[/\\\\]src[/\\\\].*",
                            "--extra-arg=-DSDL_DISABLE_ANALYZE_MACROS", f],      # (under an analyzer SDL gives its functions other names)
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
        return f, r.returncode, r.stdout + r.stderr
    with futures.ThreadPoolExecutor(o.jobs) as pool:
        for f, code, text in pool.map(one, files):
            seen = 0
            for m in SAID.finditer(text):
                seen += 1
                if ours(m[1]):
                    found[(ours(m[1]), int(m[2]), int(m[3]), m[5].split(",")[0])] = m[4]
            if code and not seen or "clang-diagnostic-error" in text:
                broken.append((ours(f), next((line for line in text.splitlines() if "error" in line), text.strip()[-200:])))
    for (name, line, column, rule), what in sorted(found.items()):
        print("%s:%d:%d %s | %s" % (name, line, column, rule, what))
    for name, what in broken:
        print("not looked at: %s | %s" % (name, what[:200]))
    print("%d files, %d warnings, %d not looked at, %.0f s" % (len(files), len(found), len(broken), time.time() - t))
    return 1 if found or broken else 0


if __name__ == "__main__":
    sys.exit(main())
