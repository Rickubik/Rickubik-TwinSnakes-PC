#!/usr/bin/env python3
"""What changed in the recompiler's output, in a page: functions that came, went or differ, and the instructions whose
translation is another, each with an example.

  gen_diff.py <folder before> <folder after> [--list]      two folders mgsrecomp wrote; --list: every function's name

Where a function is in the files, and its number in the table, do not count. Leaves with 1 when anything differs.
"""
import re
import sys
from collections import Counter
from pathlib import Path

START = re.compile(r"^void (f_[0-9A-F]{8}\w*)\(Ctx& c\) \{$", re.M)
WORD = re.compile(r"^ *// ([0-9A-F]{8}): ([0-9A-F]{8})$")
NUMBER = re.compile(r"g_fnFlags\[\d+\]|(?<=fnEntry\(c, )(0x[0-9A-F]+u), \d+")
MAIN = {3: "twi", 7: "mulli", 8: "subfic", 10: "cmplwi", 11: "cmpwi", 12: "addic", 13: "addic.", 14: "addi", 15: "addis", 16: "bc", 17: "sc", 18: "b", 20: "rlwimi", 21: "rlwinm",
        23: "rlwnm", 24: "ori", 25: "oris", 26: "xori", 27: "xoris", 28: "andi.", 29: "andis.", 32: "lwz", 33: "lwzu", 34: "lbz", 35: "lbzu", 36: "stw", 37: "stwu", 38: "stb",
        39: "stbu", 40: "lhz", 41: "lhzu", 42: "lha", 43: "lhau", 44: "sth", 45: "sthu", 46: "lmw", 47: "stmw", 48: "lfs", 49: "lfsu", 50: "lfd", 51: "lfdu", 52: "stfs", 53: "stfsu",
        54: "stfd", 55: "stfdu", 56: "psq_l", 57: "psq_lu", 60: "psq_st", 61: "psq_stu"}


def functions(folder):
    """name: its text, without what depends on where it is"""
    out = {}
    for p in sorted(Path(folder).glob("code_*.cpp")):
        text = p.read_text(encoding="utf-8")
        for m in START.finditer(text):
            end = text.index("\n}\n", m.end())
            out[m[1]] = NUMBER.sub(lambda n: n[1] + ", #" if n[1] else "g_fnFlags[#]", text[m.end():end])
    if not out:
        sys.exit("%s has no code of mgsrecomp's" % folder)
    return out


def instructions(body):
    """(address, word): the lines it became; before the first, the function's own"""
    out, key = {("", ""): []}, ("", "")
    for line in body.split("\n"):
        m = WORD.match(line)
        if m:
            key = (m[1], m[2])
            out[key] = []
        else:
            out[key].append(line.strip())
    return {k: "\n".join(x for x in v if x) for k, v in out.items()}


def kind(word):
    if not word:
        return "the function's start"
    w = int(word, 16)
    op = w >> 26
    return MAIN.get(op) or "%d/%d" % (op, w >> 1 & (0x1F if op in (4, 59, 63) and w >> 1 & 0x10 else 0x3FF))


def compare(before, after):
    a, b = functions(before), functions(after)
    changed = [n for n in a if n in b and a[n] != b[n]]
    kinds, example, moved = Counter(), {}, 0
    for n in changed:
        x, y = instructions(a[n]), instructions(b[n])
        moved += set(x) != set(y)
        for k in x:
            if k in y and x[k] != y[k]:
                kinds[kind(k[1])] += 1
                example.setdefault(kind(k[1]), (n, k, x[k], y[k]))
    return dict(before=len(a), after=len(b), new=sorted(set(b) - set(a)), gone=sorted(set(a) - set(b)), changed=changed, other_instructions=moved, kinds=kinds, example=example)


def report(r, whole=False):
    out = ["functions: %d before, %d after; %d new, %d gone, %d the same, %d changed" % (r["before"], r["after"], len(r["new"]), len(r["gone"]), r["before"] - len(r["gone"]) - len(r["changed"]), len(r["changed"]))]
    if r["other_instructions"]:
        out.append("%d of those changed have other instructions, not another translation of the same" % r["other_instructions"])
    for k, n in r["kinds"].most_common():
        name, (at, word), x, y = r["example"][k]
        out += ["", "%s: %d places, as in %s%s" % (k, n, name, " at %s (%s)" % (at, word) if at else "")]
        out += ["  - " + l for l in x.split("\n")[:4]] + ["  + " + l for l in y.split("\n")[:4]]
    for title in ("new", "gone", "changed"):
        names = r[title]
        if names:
            out += ["", "%s: %s" % (title, " ".join(names if whole else names[:12]) + ("" if whole or len(names) <= 12 else " and %d more" % (len(names) - 12)))]
    return "\n".join(out)


if __name__ == "__main__":
    folders = [a for a in sys.argv[1:] if a != "--list"]
    if len(folders) != 2:
        sys.exit(__doc__)
    result = compare(*folders)
    print(report(result, "--list" in sys.argv))
    sys.exit(1 if result["new"] or result["gone"] or result["changed"] else 0)
