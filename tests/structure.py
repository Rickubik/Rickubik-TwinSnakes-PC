#!/usr/bin/env python3
"""Measures the shape of our own source: long files, long functions, fixed paths, loose game addresses, copied code,
folders no README tells about, READMEs that point at nothing, changes to third-party code without a reason, downloads not held to a SHA-256 and MGSTT_ keys read around their gate. Only the standard library; reads what git tracks.

  structure.py [--root FOLDER] [--json FILE] [--list] [--limit RULE=N]     prints one line per rule; leaves with 1 when a rule is broken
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
# Windows' own folders and the examples given to the player (in the eight languages) are no path of a computer that builds
EXAMPLES = "Windows|Jogos|Games|Giochi|Jeux|Juegos|Spiele|MGS Twin Snakes|Program Files|Users\\\\\\\\?Name"
PATH = re.compile(r"(?<![A-Za-z0-9_])(?:[A-Z]:(?:/|\\\\?)(?!%s|[0-3][0-7]{2})[A-Za-z0-9_.{]|/mnt/[a-z]/|/home/[a-z]|/Users/[A-Za-z])" % EXAMPLES)
ADDRESS = re.compile(r"\b0x(?:8[01][0-9A-Fa-f]{6}|7[EF][0-9A-Fa-f]{6})[uU]?\b")
# the tests of what a report leaves out are made of such paths
ABOUT_PATHS = ("tests/launcher-security/", "tests/launcher-report/", "tests/release/")
# numbers that only look like an address of the game's
NOT_ADDRESS = {
    0x80000000: "where memory starts, and a sign bit", 0x81800000: "where it ends", 0x7FFFFFFF: "a mask", 0x7F800000: "a float's exponent", 0x7F7F7F7F: "a mask",
    0x7E000000: "where virtual memory starts", 0x7F000000: "where a module's virtual memory starts",
    0x80000001: "a CPUID leaf, a mask", 0x80000004: "a test of a branch", 0x7FFFFFFC: "a test of a branch", 0x7FFFFF00: "a mask",
    0x801F0100: "an instruction", 0x80630000: "an instruction", 0x811C9DC5: "FNV-1a's start", 0x80DEB1FE: "SHA-256's constant",
    0x81C2C92E: "SHA-256's constant", 0x80F3A001: "the DSP's mail", 0x80F3C002: "the DSP's mail", 0x80F3A002: "the DSP's mail",
    0x80F3B002: "the DSP's mail", 0x80F3D001: "the DSP's mail", 0x8071FEED: "the DSP's mail",
    **{0x7E5C5220 + i + 16 * k: "the port's own mark in the command stream" for i in (0, 1) for k in range(3)},
}
# the one place each program reads its MGSTT_ keys, or a key whose name it is given, from the environment (cpu_check.cpp runs before anything else can)
GATES = ("common/environment.h", "launcher/src/Env.cs", "runtime/cpu_check.cpp")
KEY_READ = re.compile(r"""(?:\bgetenv|GetEnvironmentVariable[AW]?|_dupenv_s|SDL_getenv\w*)\s*\(\s*(?:L?"MGSTT_|(?!L?")\w)""")
# the only files that open a connection: each holds what it brings to a SHA-256 (docs/INSTALL-FOLDER.md, Network), or is RetroAchievements'
NETWORK = re.compile(r"WebRequest\.Create|\bHttpClient\b|\bWebClient\b|\bTcpClient\b|WinHttpOpen\b|InternetOpen|URLDownloadToFile|curl_easy_init|openConnection\(")
CONNECT = ("launcher/src/Updater.cs", "launcher/src/DataPacks.cs", "game/src/runtime/http.cpp", "mgstt/GameActivity.java",  # (http.cpp's, on Android)
           "mgstt/StartActivity.java")                      # (a developer's own disc images, from the addresses in a file of theirs)
LISTS = re.compile(r"(?m)^[ \t]*(?:using [\w.= ]+;|#[ \t]*include\b.*)$")          # what a file uses is no copy of another's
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
        toks = [(m.group(), m.start()) for m in TOKEN.finditer(LISTS.sub(lambda m: " " * len(m.group()), blank(text)))]
        lines = [0]
        for m in re.finditer("\n", text):
            lines.append(m.end())
        import bisect
        tokens[name] = [(t, bisect.bisect_right(lines, p)) for t, p in toks]
    for name, toks in tokens.items():
        words = [t for t, _ in toks]
        named = [0]                 # how many names there are before each place
        for w in words:
            named.append(named[-1] + w.isidentifier())
        i = 0
        while i + size <= len(words):
            if named[i + size] - named[i] < size // 4:        # (rows of numbers are data)
                i += 1
                continue
            key = hashlib.sha1("\0".join(words[i:i + size]).encode()).digest()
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


def told(root, folder):
    """a README of its own, or a line in the one above it"""
    if (root / folder / "README.md").is_file():
        return True
    up = root / folder
    while up != root:
        up = up.parent
        if (up / "README.md").is_file():
            return re.search(r"`(?:[\w./-]*/)?%s/[^`]*`" % re.escape(Path(folder).name), (up / "README.md").read_text(encoding="utf-8")) is not None
    return False


def dead_links(root, names):
    """what a README names and is not there: links, and names in backticks that look like a file or a folder"""
    out, there = [], {n.rsplit("/", 1)[-1] for n in names}
    for n in names:
        if not n.endswith(".md") or "/extern/aurora/" in n or "/extern/rcheevos/" in n or not (root / n).is_file():
            continue
        text = (root / n).read_text(encoding="utf-8")
        for m in re.finditer(r"\]\((?!https?:|#|mailto:|(?:\.\./)+issues/)([^)#\s]+)", text):
            if not (root / n).parent.joinpath(m.group(1)).exists():
                out.append((n, text.count("\n", 0, m.start()) + 1, m.group(1)))
        if n.endswith("README.md") and n != "README.md":
            for m in re.finditer(r"`([\w.-]+(?:/[\w.-]+)*/?)`", text):
                word = m.group(1)
                looks = word.endswith("/") or re.search(r"\.(cpp|h|hpp|inc|cs|py|ps1|md|txt|json|cmake|java)$", word)
                places = [(root / n).parent, root, root / "game/src", root / "game/src/runtime", root / "game/extern/aurora"]
                if looks and not any((p / word).exists() for p in places) and not ("/" not in word and word in there):
                    out.append((n, text.count("\n", 0, m.start()) + 1, word))
    return out


def third_party(root, names):
    """files that are not the ones of the version they came from and have no line in game/extern/README.md, and lines too many"""
    folder = root / "game/extern"
    if not (folder / "bases.json").is_file():
        return [("game/extern/bases.json", "missing")]
    lines = set(re.findall(r"`([\w./-]+)`", (folder / "README.md").read_text(encoding="utf-8")))
    out = []
    for part, base in json.loads((folder / "bases.json").read_text(encoding="utf-8")).items():
        head = "game/extern/%s/" % part
        mine = [n[len(head):] for n in names if n.startswith(head) and (root / n).is_file()]
        for n in mine:
            data = (folder / part / n).read_bytes()
            ids = [hashlib.sha1(b"blob %d\0" % len(d) + d).hexdigest() for d in ([data] if b"\0" in data else [data, data.replace(b"\r\n", b"\n")])]
            changed = base["files"].get(n) not in ids
            if changed != (n in lines and part == "aurora"):
                out.append((head + n, "changed, and no line says why" if changed else "a line for it, and it is the original"))
    return out


def third_party_list(root):
    """docs/THIRD-PARTY.md as game/tools/third_party.py writes it from what the build reads, or why not"""
    r = subprocess.run([sys.executable, str(root / "game/tools/third_party.py"), "--check"], capture_output=True, text=True, encoding="utf-8")
    return [] if r.returncode == 0 else [((r.stdout + r.stderr).strip().splitlines() or ["game/tools/third_party.py: missing"])[-1]]


def loose_downloads(root, names):
    """what the build or CI takes from the network without saying which bytes: no SHA-256, or an action by its tag (a commit says)"""
    out = []
    for n in names:
        if n.endswith(("CMakeLists.txt", ".cmake")) and "NodProvider" not in n:      # (nod reads discs in Aurora's own way: never built here)
            text = (root / n).read_text(encoding="utf-8")
            for m in re.finditer(r"FetchContent_Declare\(([^)]*)\)", text):
                if not re.search(r"URL_HASH SHA256=[0-9a-fA-F]{64}|\$\{_\w+_held\}|dawn/archive/\$\{AURORA_DAWN_REF\}", m.group(1)):
                    out.append((n, text.count("\n", 0, m.start()) + 1, m.group(1).split()[0]))
        elif n.startswith(".github/workflows/") and (root / n).is_file():
            text = (root / n).read_text(encoding="utf-8")
            out += [(n, text.count("\n", 0, m.start()) + 1, m.group(1)) for m in re.finditer(r"uses: *(\S+)", text) if not re.search(r"@[0-9a-f]{40}$", m.group(1))]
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
            if PATH.search(l) and not n.startswith(ABOUT_PATHS):
                r["fixed_paths"].append((n, i, l.strip()[:120]))
        if n.startswith("game/src"):
            for i, l in enumerate(blank(t).split("\n"), 1):
                r["loose_addresses"] += [(n, i, m.group()) for m in ADDRESS.finditer(l) if int(m.group().rstrip("uU"), 16) not in NOT_ADDRESS]
    code = {n: t for n, t in text.items() if Path(n).suffix in BRACES and not TABLE.search(n)}
    r["clones"] = sorted(clones(code), key=lambda x: -x[4])
    folders = {str(Path(n).parent).replace("\\", "/") for n in ours} | {p for n in ours for p in [str(x).replace("\\", "/") for x in Path(n).parents] if p != "."}
    folders = {f for f in folders if f.startswith(("game/src", "game/tools", "game/config", "game/platforms", "launcher", "tests", "tools")) and "/java" not in f and "/res" not in f}
    r["folders"] = len(folders)
    r["folders_untold"] = sorted(f for f in folders if not told(root, f))
    r["dead_links"] = dead_links(root, names)
    r["third_party_untold"] = third_party(root, names)
    r["third_party_list"] = third_party_list(root)
    r["loose_downloads"] = loose_downloads(root, names)
    r["loose_environment"] = [(n, i, l.strip()[:120]) for n, t in text.items() if n.startswith(("game/src", "launcher/src")) and not n.endswith(GATES)
                              for i, l in enumerate(t.split("\n"), 1) if KEY_READ.search(l)]
    r["loose_network"] = [(n, i, l.strip()[:120]) for n, t in text.items() if n.startswith(("game/src", "game/platforms", "launcher/src")) and not n.endswith(CONNECT)
                          for i, l in enumerate(t.split("\n"), 1) if NETWORK.search(l.split("//")[0])]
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
    for rule in ("long_files", "long_functions", "fixed_paths", "loose_addresses", "clones", "folders_untold", "dead_links", "third_party_untold", "third_party_list", "loose_downloads", "loose_environment", "loose_network"):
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
