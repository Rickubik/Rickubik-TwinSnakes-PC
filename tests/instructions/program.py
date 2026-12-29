#!/usr/bin/env python3
"""Writes a small main.dol with a function for every instruction form the game uses (forms.txt), each with many operands,
and what the test needs to call them. mgsrecomp translates it; instructions_test runs both the translation and the
interpreter from the same state and compares everything.

  program.py <out folder>                      main.dol, config/hooks.txt, cases.inc
  program.py --forms <generated code>...       forms.txt from the code mgsrecomp wrote for the game's editions
"""
import random
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TEXT = 0x80004000
EACH = 24           # functions per form
MIXED = 600         # functions of several instructions
BLR, NOP = 0x4E800020, 0x60000000
A_FORMS_4 = {10, 11, 12, 13, 14, 15, 18, 20, 21, 23, 24, 25, 26, 28, 29, 30, 31}
A_FORMS_63 = {18, 20, 21, 22, 23, 25, 26, 28, 29, 30, 31}


def form(w):
    """the name of an instruction's form"""
    p, x10, x5, rc = w >> 26, w >> 1 & 0x3FF, w >> 1 & 31, w & 1
    dot = "." if rc else ""
    spr = (w >> 16 & 31) | (w >> 11 & 31) << 5
    if p == 31:
        return "31.%d%s" % (x10, dot) + (" spr%d" % spr if x10 in (339, 467) else " tbr%d" % spr if x10 == 371 else "")
    if p == 19:
        return "19.%d" % x10 + (" bo%d lk%d" % (w >> 21 & 31, rc) if x10 in (16, 528) else "")
    if p == 16:
        return "16 bo%d lk%d aa%d" % (w >> 21 & 31, rc, w >> 1 & 1)
    if p == 18:
        return "18 lk%d aa%d" % (rc, w >> 1 & 1)
    if p == 59:
        return "59.%d%s" % (x5, dot)
    if p == 63:
        return ("63.%da" % x5 if x5 in A_FORMS_63 else "63.%d" % x10) + dot
    if p == 4:
        if x5 in A_FORMS_4:
            return "4.%da%s" % (x5, dot)
        if (w >> 1 & 0x3F) in (6, 7, 38, 39):
            return "4.%dx" % (w >> 1 & 0x3F)
        return "4.%d%s" % (x10, dot)
    return "%d%s" % (p, dot if p in (20, 21, 23) else "")


class Case:
    """one function: its words, the register that holds an address, the one that holds an index, where LR and CTR point"""

    def __init__(self, words, base=-1, index=-1, helper=False):
        self.words, self.base, self.index, self.helper = words, base, index, helper


def make(name, rng, link):
    """a function around one instruction of the form; link: the address of a function to call"""
    m = re.match(r"(\d+)(?:\.(\d+)([ax]?))?(\.)?", name)
    p, x, kind, rc = int(m[1]), int(m[2] or 0), m[3], bool(m[4])
    field = {k: int(v) for k, v in re.findall(r"(bo|lk|aa|spr|tbr)(\d+)", name)}
    d, a, b, c = (rng.randrange(32) for _ in range(4))
    imm = rng.choice([0, 1, 0x7FFF, 0x8000, 0xFFFF, rng.randrange(65536), rng.randrange(65536)])
    word = p << 26 | d << 21 | a << 16

    def alone(w, **k):
        return Case([w, BLR], **k)
    if 32 <= p <= 55 or p in (56, 57, 60, 61):          # loads and stores with a displacement
        a = rng.randrange(1, 32)
        update = p in (33, 35, 37, 39, 41, 43, 45, 49, 51, 53, 55, 57, 61)
        while p < 48 and d == a and (update or p == 47):
            d = rng.randrange(32)
        if p in (46, 47):
            d = rng.randrange(1, 32)
            a = rng.randrange(1, d) if d > 1 else 1
            if a >= d:
                d, a = 31, 5
            return alone(p << 26 | d << 21 | a << 16 | (rng.randrange(-32, 32) * 4 & 0xFFFF), base=a)
        if p >= 56:
            return alone(p << 26 | d << 21 | a << 16 | rng.randrange(2) << 15 | rng.randrange(8) << 12 | (rng.randrange(-200, 200) & 0xFFF), base=a)
        return alone(p << 26 | d << 21 | a << 16 | (rng.randrange(-300, 300) & 0xFFFF), base=a)
    if p == 31 and x in LOADS_X or (p == 4 and (kind == "x" or x == 1014)):
        update = p == 31 and x in UPDATE_X or p == 4 and x in (38, 39)
        a = rng.randrange(1, 32) if update or rng.random() < .7 else 0
        while b == a or (b == 0 and a == 0):
            b = rng.randrange(32)
        while update and x in LOAD_UPDATE_X and d == a:
            d = rng.randrange(32)
        w = p << 26 | d << 21 | a << 16 | b << 11
        w |= rng.randrange(2) << 10 | rng.randrange(8) << 7 | x << 1 if kind == "x" else x << 1 | rc
        return alone(w, base=a, index=b) if a else alone(w, base=b)
    if p == 31:
        if x in (339, 371, 467):
            s = field.get("spr", field.get("tbr"))
            return alone(p << 26 | d << 21 | (s & 31) << 16 | (s >> 5) << 11 | x << 1)
        if x == 144:
            return alone(word & ~(31 << 16) | rng.choice([0xFF, 0x80, 1, rng.randrange(256)]) << 12 | x << 1)
        if x in (0, 32):
            return alone(p << 26 | rng.randrange(8) << 23 | a << 16 | b << 11 | x << 1)
        if x in (598, 566):
            return alone(p << 26 | x << 1)
        if x in (19, 83, 146):
            return alone(p << 26 | d << 21 | x << 1)
        if x in (210, 595):
            return alone(p << 26 | d << 21 | rng.randrange(16) << 16 | x << 1)
        if x == 306:
            return alone(p << 26 | b << 11 | x << 1)
        if x in (104, 200, 202, 232, 234, 26, 922, 954):
            b = 0
        if x == 824:
            b = rng.randrange(32)
        return alone(p << 26 | d << 21 | a << 16 | b << 11 | x << 1 | rc)
    if p in (20, 21, 23):
        return alone(word | b << 11 | c << 6 | rng.randrange(32) << 1 | rc)
    if p in (10, 11):
        return alone(p << 26 | rng.randrange(8) << 23 | a << 16 | imm)
    if p == 3:
        return alone(p << 26 | rng.randrange(32) << 21 | a << 16 | imm)
    if p == 17:
        return alone(0x44000002)
    if 7 <= p <= 15 or 24 <= p <= 29:
        return alone(word | imm)
    if p == 16:
        two = lambda r, v: 14 << 26 | r << 21 | v
        return Case([p << 26 | field["bo"] << 21 | rng.randrange(32) << 16 | 12, two(3, 1), BLR, two(3, 2), BLR])
    if p == 18:
        if not field["lk"]:
            return Case([p << 26 | 12, 14 << 26 | 3 << 21 | 1, BLR, 14 << 26 | 3 << 21 | 2, BLR])
        keep = 31 << 26 | 30 << 21 | 8 << 16 | 339 << 1       # mflr r30 ... mtlr r30
        back = 31 << 26 | 30 << 21 | 8 << 16 | 467 << 1
        go = 0x100 | 3 | p << 26 if field["aa"] else None
        return Case([keep, go or ("bl", link), back, BLR])
    if p == 19:
        if x == 16 and field["lk"]:
            return Case([31 << 26 | 30 << 21 | 8 << 16 | 339 << 1, p << 26 | field["bo"] << 21 | x << 1 | 1,
                         31 << 26 | 30 << 21 | 8 << 16 | 467 << 1, BLR], helper=True)
        if x == 16:
            return Case([p << 26 | field["bo"] << 21 | rng.randrange(32) << 16 | x << 1, 14 << 26 | 3 << 21 | 5, BLR])
        if x == 528:
            w = p << 26 | field["bo"] << 21 | x << 1 | field["lk"]
            return Case([31 << 26 | 30 << 21 | 8 << 16 | 339 << 1, w, 31 << 26 | 30 << 21 | 8 << 16 | 467 << 1, BLR] if field["lk"] else [w], helper=True)
        if x in (50, 150):
            return alone(p << 26 | x << 1)
        return alone(word | b << 11 | x << 1)
    if p == 59:
        return alone(word | (0 if x == 25 else b << 11) | (c << 6 if x not in (18, 20, 21, 24) else 0) | x << 1 | rc)
    if p in (4, 63) and kind == "a":
        no_c = x in (18, 20, 21, 24, 26)
        no_b = x in (12, 13, 25)
        no_a = x in (24, 26)
        return alone(p << 26 | d << 21 | (0 if no_a else a << 16) | (0 if no_b else b << 11) | (0 if no_c else c << 6) | x << 1 | rc)
    if (p, x) in ((63, 0), (63, 32), (4, 0), (4, 32), (4, 64), (4, 96)):
        return alone(p << 26 | rng.randrange(8) << 23 | a << 16 | b << 11 | x << 1)
    if p == 63 and x in (38, 70):
        return alone(p << 26 | rng.randrange(3, 32) << 21 | x << 1 | rc)
    if p == 63 and x == 583:
        return alone(p << 26 | d << 21 | x << 1 | rc)
    if p == 63 and x == 711:
        return alone(p << 26 | rng.randrange(256) << 17 | b << 11 | x << 1 | rc)
    if p == 63 or p == 4:
        return alone(p << 26 | d << 21 | (a << 16 if p == 4 and x >= 528 else 0) | b << 11 | x << 1 | rc)
    raise SystemExit("no operands for form " + name)


LOAD_UPDATE_X = {55, 119, 311, 375, 567, 631}
UPDATE_X = LOAD_UPDATE_X | {183, 247, 439, 695, 759}
LOADS_X = UPDATE_X | {20, 23, 87, 150, 151, 215, 279, 343, 407, 534, 535, 599, 662, 663, 727, 790, 918, 983,
                      54, 86, 246, 278, 470, 982, 1014}
MIX = ["7", "8", "10", "11", "12", "13", "14", "15", "20", "21", "21.", "24", "26", "28", "31.0", "31.10", "31.24", "31.26", "31.28", "31.28.",
       "31.32", "31.40", "31.75", "31.138", "31.202", "31.235", "31.266", "31.316", "31.444", "31.444.", "31.536", "31.824", "31.922", "31.954",
       "59.18", "59.20", "59.21", "59.25", "59.28", "59.29", "63.0", "63.12", "63.40", "63.72", "63.264", "4.12a", "4.29a", "4.528", "4.624",
       "4.21a", "19.449", "19.193", "31.19", "31.339 spr8", "31.339 spr9", "31.467 spr9"]


def mixed(rng, link):
    """several instructions with branches over some of them: what the registers kept in locals must carry across"""
    words = []
    for _ in range(rng.randrange(4, 14)):
        r = rng.random()
        if r < .16:
            words.append((16 << 26 | rng.choice([12, 4]) << 21 | rng.randrange(32) << 16, rng.randrange(2, 6)))
        elif r < .2:
            words += [31 << 26 | 30 << 21 | 8 << 16 | 339 << 1, ("bl", link), 31 << 26 | 30 << 21 | 8 << 16 | 467 << 1]
        else:
            words.append(make(rng.choice(MIX), rng, link).words[0])
    n = len(words)
    words = [w[0] | min(w[1], n - i) * 4 if isinstance(w, tuple) and w[0] != "bl" else w for i, w in enumerate(words)]
    return Case(words + [BLR])


def write(out):
    names = [l.strip() for l in (HERE / "forms.txt").read_text(encoding="utf-8").splitlines() if l.strip() and l[0] != "#"]
    rng = random.Random(2115)
    helper = [14 << 26 | 4 << 21 | 4 << 16 | 77, 24 << 26 | 5 << 21 | 6 << 16 | 1, BLR]          # addi r4,r4,77; ori r6,r5,1
    text, cases = list(helper), []
    for i, name in enumerate(names + ["mixed"] * MIXED):
        for k in range(1 if name == "mixed" else EACH):
            c = mixed(rng, TEXT) if name == "mixed" else make(name, rng, TEXT)
            at = TEXT + 4 * len(text)
            for w in c.words:
                if isinstance(w, tuple):
                    w = 18 << 26 | (w[1] - (TEXT + 4 * len(text))) & 0x3FFFFFC | 1
                text.append(w)
            shown = form(c.words[0]) if name != "mixed" and not isinstance(c.words[0], tuple) else name
            if len(c.words) == 2 and shown != name:
                raise SystemExit("%s became %s (%08X)" % (name, shown, c.words[0]))
            cases.append((at, min(i, len(names)), c.base, c.index, int(c.helper)))
    out = Path(out)
    (out / "config").mkdir(parents=True, exist_ok=True)
    body = struct.pack(">%dI" % len(text), *text)
    head = bytearray(0x100)
    struct.pack_into(">I", head, 0, 0x100)
    struct.pack_into(">I", head, 0x48, TEXT)
    struct.pack_into(">I", head, 0x90, len(body))
    struct.pack_into(">I", head, 0xE0, TEXT)
    (out / "main.dol").write_bytes(bytes(head) + body)
    (out / "config/hooks.txt").write_text("".join("entry %08X\n" % c[0] for c in cases), encoding="utf-8")
    (out / "cases.inc").write_text("static const char* const kForms[] = {\n%s};\nstatic const Case kCases[] = {\n%s};\n" % (
        "".join('    "%s",\n' % n for n in names + ["mixed"]), "".join("    {0x%08Xu, %d, %d, %d, %d},\n" % c for c in cases)), encoding="utf-8")
    print("%d forms, %d functions, %d words" % (len(names), len(cases), len(text)))


def forms(folders):
    used = set()
    for folder in folders:
        for f in Path(folder).glob("code_*.cpp"):
            for w in re.findall(r"// [0-9A-F]{8}: ([0-9A-F]{8})$", f.read_text(encoding="utf-8"), re.M):
                used.add(int(w, 16))
    names = sorted({form(w) for w in used}, key=lambda k: (int(re.match(r"\d+", k)[0]), k))
    old = (HERE / "forms.txt").read_text(encoding="utf-8")
    (HERE / "forms.txt").write_text("".join(l + "\n" for l in old.splitlines() if l.startswith("#")) + "".join(n + "\n" for n in names), encoding="utf-8", newline="\n")
    print(len(names), "forms")


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "--forms":
        forms(sys.argv[2:])
    elif len(sys.argv) == 2:
        write(sys.argv[1])
    else:
        sys.exit(__doc__)
