#!/usr/bin/env python3
"""Measures the shape of our own source: long files, long functions, fixed paths, loose game addresses, copied code and
folders without a README. Only the standard library; reads what git tracks.

  structure.py [--root FOLDER] [--json FILE] [--list]     prints one line per rule; leaves with 1 when a rule is broken
"""
import argparse
import hashlib
import json
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

MAX_FILE = 1500
MAX_FUNCTION = 150
CLONE_TOKENS = 100
CODE = {".cpp", ".c", ".h", ".hpp", ".inc", ".cs", ".java", ".py", ".ps1", ".cmake", ".sh"}
BRACES = {".cpp", ".c", ".h", ".hpp", ".inc", ".cs", ".java"}
OURS = ("game/src/", "game/tools/", "game/platforms/", "game/CMakeLists.txt", "launcher/", "tests/", "tools/", ".github/")
# a table is data: its length is no complexity
TABLE = re.compile(r"(_table|_tables|tables|Lang)\.(inc|cs|cpp)$|\.inc$")
# text shown to the player, and Windows' own folders, are no path of the computer that builds
PATH = re.compile(r"(?<![A-Za-z0-9_])(?:[A-Z]:(?:/|\\\\?)(?!Windows)[A-Za-z0-9_.{]|/mnt/[a-z]/|/home/[a-z]|/Users/[A-Za-z])")
ADDRESS = re.compile(r"\b0x(?:8[01][0-9A-Fa-f]{6}|7[EF][0-9A-Fa-f]{6})[uU]?\b")
TOKEN = re.compile(r"[A-Za-z_]\w*|\d[\w.']*|\"\"|''|[^\s\w]")
NOT_FUNCTION = {"if", "for", "while", "switch", "catch", "using", "lock", "foreach", "fixed", "return", "sizeof", "do", "else"}


def blank(text):
    """the source with comments and the contents of strings replaced by spaces: same lines, same columns"""
    out, i, n = [], 0, len(text)

    def skip(end, keep=1):
        nonlocal i
        out.append(text[i:i + keep] + re.sub(r"[^\n]", " ", text[i + keep:end]))
        i = end
    while i < n:
        c, two = text[i], text[i:i + 2]
        if two == "//":
            e = text.find("\n", i)
            skip(n if e < 0 else e, 0)
        elif two == "/*":
            e = text.find("*/", i + 2)
            skip(n if e < 0 else e + 2, 0)
        elif c == "R" and text[i:i + 2] == 'R"' and not (i and (text[i - 1].isalnum() or text[i - 1] == "_")):
            m = re.match(r'R"([^(\s]*)\(', text[i:i + 24])
            e = text.find(")" + m.group(1) + '"', i) if m else -1
            skip(n if e < 0 else e + len(m.group(1)) + 2, 0)
            out.append('""')
        elif two == '@"' or text[i:i + 3] == '$@"' or text[i:i + 3] == '@$"':
            e = i + (2 if two == '@"' else 3)
            while e < n and not (text[e] == '"' and text[e:e + 2] != '""'):
                e += 2 if text[e:e + 2] == '""' else 1
            skip(min(n, e + 1), 0)
        elif c == '"' or (c == "'" and not (i and text[i - 1].isalnum())):
            e = i + 1
            while e < n and text[e] != c and text[e] != "\n":
                e += 2 if text[e] == "\\" else 1
            skip(min(n, e + 1), 1)
        else:
            out.append(c)
            i += 1
    return "".join(out)


def functions(text):
    """(name, first line, lines) of each function body in a source with braces; lambdas belong to the function they are in"""
    code = blank(text)
    found, stack, start = [], [], 0
    line = 1
    for i, c in enumerate(code):
        if c == "\n":
            line += 1
        elif c in ";":
            if not stack or stack[-1] is None:
                start = i + 1
        elif c == "{":
            head = code[start:i]
            name = None
            if not any(stack):
                m = re.search(r"([~\w]+)\s*\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\)\s*(?:const|noexcept|override|final|&|\s|->\s*[\w:<>,*& ]+|where [^{]*|:(?!:)[^;]*)*$", head)
                if m and m.group(1) not in NOT_FUNCTION and "=" not in head[:m.start()].rsplit("\n\n", 1)[-1].replace("operator=", "").replace("==", ""):
                    name = (m.group(1), line)
            stack.append(name)
            if not any(stack):
                start = i + 1
        elif c == "}":
            if stack:
                name = stack.pop()
                if name:
                    found.append((name[0], name[1], line - name[1] + 1))
            if not any(stack):
                start = i + 1
    return found


def python_functions(text):
    import ast
    return [(n.name, n.lineno, (n.end_lineno or n.lineno) - n.lineno + 1) for n in ast.walk(ast.parse(text))
            if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))]


def clones(files, size=CLONE_TOKENS):
    """runs of the same tokens in two places: (file, line, file, line, lines)"""
    seen, out, tokens = {}, [], {}
    for name, text in files.items():
        toks = [(m.group(), m.start()) for m in TOKEN.finditer(blank(text))]
        lines = [0]
        for m in re.finditer("\n", text):
            lines.append(m.end())
        import bisect
        tokens[name] = [(t, bisect.bisect_right(lines, p)) for t, p in toks]
    for name, toks in tokens.items():
        words = [t for t, _ in toks]
        i = 0
        while i + size <= len(words):
            window = words[i:i + size]
            if sum(w.isidentifier() for w in window) < size // 4:        # (rows of numbers are data)
                i += 1
                continue
            key = hashlib.sha1("\0".join(window).encode()).digest()
            if key in seen and not (seen[key][0] == name and i - seen[key][1] < size):
                other, j = seen[key]
                k = size
                ow = [t for t, _ in tokens[other][j:j + 20000]]
                while i + k < len(words) and k < len(ow) and words[i + k] == ow[k]:
                    k += 1
                out.append((name, toks[i][1], other, tokens[other][j][1], toks[i + k - 1][1] - toks[i][1] + 1))
                i += k
                continue
            seen.setdefault(key, (name, i))
            i += 1
    return out


def measure(root):
    names = subprocess.run(["git", "-C", str(root), "ls-files", "-co", "--exclude-standard"], capture_output=True, text=True, encoding="utf-8", check=True).stdout.splitlines()
    ours = [n for n in names if n.startswith(OURS) and (Path(n).suffix in CODE or n.endswith("CMakeLists.txt")) and (root / n).is_file()]
    text = {n: (root / n).read_text(encoding="utf-8-sig", errors="replace") for n in ours}
    r = {"files": len(ours), "lines": sum(t.count("\n") + 1 for t in text.values())}
    r["long_files"] = sorted(((n, t.count("\n") + 1) for n, t in text.items() if t.count("\n") + 1 > MAX_FILE and not TABLE.search(n)), key=lambda x: -x[1])
    longf = []
    for n, t in text.items():
        fs = functions(t) if Path(n).suffix in BRACES and not n.endswith(".inc") else python_functions(t) if n.endswith(".py") else []
        longf += [(n, a, b, c) for a, b, c in fs if c > MAX_FUNCTION]
    r["long_functions"] = sorted(longf, key=lambda x: -x[3])
    r["fixed_paths"], r["loose_addresses"] = [], []
    for n, t in text.items():
        for i, l in enumerate(t.split("\n"), 1):
            if PATH.search(l) and "qa-path-ok" not in l:
                r["fixed_paths"].append((n, i, l.strip()[:120]))
            if n.startswith("game/src/runtime"):
                r["loose_addresses"] += [(n, i, m.group()) for m in ADDRESS.finditer(l.split("//")[0])]
    code = {n: t for n, t in text.items() if Path(n).suffix in BRACES and not TABLE.search(n)}
    r["clones"] = sorted(clones(code), key=lambda x: -x[4])
    folders = {str(Path(n).parent).replace("\\", "/") for n in ours} | {p for n in ours for p in [str(x).replace("\\", "/") for x in Path(n).parents] if p != "."}
    folders = {f for f in folders if f.startswith(("game/src", "game/tools", "game/config", "game/platforms", "launcher", "tests", "tools")) and "/java" not in f and "/res" not in f}
    r["folders"] = len(folders)
    r["folders_without_readme"] = sorted(f for f in folders if not (root / f / "README.md").is_file())
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    ap.add_argument("--json", type=Path)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--limit", action="append", default=[], metavar="RULE=N", help="how many a rule may still have (default 0)")
    o = ap.parse_args()
    r = measure(o.root)
    limit = {k: int(v) for k, v in (x.split("=") for x in o.limit)}
    bad = 0
    print("%d files, %d lines" % (r["files"], r["lines"]))
    for rule in ("long_files", "long_functions", "fixed_paths", "loose_addresses", "clones", "folders_without_readme"):
        n, top = len(r[rule]), limit.get(rule, 0)
        bad += n > top
        print("%-4s %-24s %d (limit %d)" % ("ok" if n <= top else "FAIL", rule, n, top))
        if o.list or n > top:
            for x in r[rule][:400 if o.list else 12]:
                print("      ", *(x if isinstance(x, tuple) else (x,)))
    if o.json:
        o.json.write_text(json.dumps(r, indent=1, ensure_ascii=False), encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
