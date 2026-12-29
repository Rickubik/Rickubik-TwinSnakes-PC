#!/usr/bin/env python3
"""The report of what changed in the recompiler's output (game/tools/gen_diff.py), on code made here.   gen_diff_test.py <empty folder> [--instead <folder>]"""
import subprocess
import sys
from pathlib import Path

TOOL = Path(__file__).resolve().parents[2] / "game/tools/gen_diff.py"
if "--instead" in sys.argv:
    changed = Path(sys.argv[sys.argv.index("--instead") + 1]) / TOOL.name
    TOOL = changed if changed.is_file() else TOOL
checks = failures = 0


def check(ok, what):
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print("FAIL", what)


def function(at, number, *lines):
    return "void f_%08X(Ctx& c) {\n    if (g_fnFlags[%d]) [[unlikely]] {\n        if (fnEntry(c, 0x%08Xu, %d)) return;\n    }\n%s\n}\n" % (at, number, at, number, "\n".join("    " + l for l in lines))


def write(folder, *files):
    folder.mkdir(parents=True)
    for i, f in enumerate(files):
        (folder / ("code_%03d.cpp" % i)).write_text("// Generated\nnamespace rt {\n\n" + "\n".join(f) + "\n}\n", encoding="utf-8")
    return folder


def run(*a):
    r = subprocess.run([sys.executable, str(TOOL), *map(str, a)], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


work = Path(sys.argv[1])
ADD = ("// 80003100: 7C632A14", "r3 = r3 + r5;", "// 80003104: 4E800020", "return;")
one, two = function(0x80003100, 0, *ADD), function(0x80003200, 1, "// 80003200: 1C630003", "r3 = r3 * 3;", "// 80003204: 4E800020", "return;")
before = write(work / "before", [one, two])
code, text = run(before, write(work / "moved", [function(0x80003200, 0, "// 80003200: 1C630003", "r3 = r3 * 3;", "// 80003204: 4E800020", "return;")], [function(0x80003100, 1, *ADD)]))
check(code == 0 and "2 before, 2 after; 0 new, 0 gone, 2 the same, 0 changed" in text, "the same functions in other files, with other numbers: nothing changed")
after = write(work / "after", [function(0x80003100, 0, "// 80003100: 7C632A14", "r3 = addCarry(c, r3, r5);", "// 80003104: 4E800020", "return;"), function(0x80003300, 1, "// 80003300: 4E800020", "return;")])
code, text = run(before, after)
check(code == 1 and "1 new, 1 gone, 0 the same, 1 changed" in text, "one new, one gone, one changed")
check("31/266: 1 places, as in f_80003100 at 80003100 (7C632A14)" in text and "- r3 = r3 + r5;" in text and "+ r3 = addCarry(c, r3, r5);" in text, "the instruction, before and after")
check("new: f_80003300" in text and "gone: f_80003200" in text, "their names")
code, text = run(before, write(work / "longer", [function(0x80003100, 0, "// 80003100: 7C632A14", "r3 = r3 + r5;", "// 80003104: 38630001", "r3 = r3 + 1;"), two]))
check(code == 1 and "1 of those changed have other instructions" in text, "other instructions are told apart")
code, text = run(before, write(work / "nothing", []))
check(code not in (0,) and "no code" in text, "a folder without code is no answer")
print("%d checks, %d fail" % (checks, failures))
sys.exit(1 if failures else 0)
