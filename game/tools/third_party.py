#!/usr/bin/env python3
"""docs/THIRD-PARTY.md: every piece that is not this project's, its version, its license, and the bytes it is held to. Read
from what the build itself reads, so that the list cannot say another version than the one that is built.

  third_party.py           writes it
  third_party.py --check   leaves with 1 when it is not what would be written (tests/structure.py asks the same)
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PAGE = "docs/THIRD-PARTY.md"
AURORA = "game/extern/aurora/"

# the name CMake has for it: (its own name, its license, what it is for). One that is not here is an error: a new piece has a license too
KNOWN = {
    "dawn": ("Dawn and Tint, with the DirectX Shader Compiler on Windows", "BSD-3-Clause; NCSA (the compiler)", "Direct3D 12 and Vulkan through WebGPU"),
    "sdl3": ("SDL 3", "Zlib", "windows, sound, controllers"),
    "imgui": ("Dear ImGui", "MIT", "the menu, and what is drawn over the picture"),
    "abseil-cpp": ("Abseil", "Apache-2.0", "containers"),
    "xxhash": ("xxHash", "BSD-2-Clause", "names of textures, checksums of save states"),
    "fmt": ("fmt", "MIT", "text"),
    "ZLIB": ("zlib-ng", "Zlib", "PNG, GCZ, texture packs"),
    "PNG": ("libpng", "libpng-2.0", "pictures"),
    "Freetype": ("FreeType", "FTL", "the letters"),
    "sqlite3": ("SQLite", "public domain", "the shaders' cache"),
    "zstd": ("Zstandard", "BSD-3-Clause", "RVZ, save states, packs"),
    "tracy": ("Tracy", "BSD-3-Clause", "measures while developing; off in every package"),
    "nlohmann_json": ("JSON for Modern C++", "MIT", "the controllers' profiles"),
}
NOT_BUILT = {"rmlui", "aurora_nod", "nod_prebuilt", "SDL"}      # (Aurora's options this project has off, and SDL as source: the same version as the package)
# programs the installer has with it, as their makers release them
SHIPPED = [("Zstandard", "zstd.exe", "1.5.7", "https://github.com/facebook/zstd", "BSD-3-Clause"), ("Xdelta", "xdelta.exe", "3.1.0", "https://github.com/jmacd/xdelta", "Apache-2.0"),
           ("XZ Utils", "xzdec.exe, liblzma-5.dll", "5.8.4", "https://tukaani.org/xz/", "0BSD")]


def version(url):
    """what a download's address says it is"""
    name = url.rsplit("/", 1)[1]
    m = re.search(r"/download/v?([\d.]+\d)/", url) or re.search(r"v?(\d+(?:\.\d+)+\w*(?:-docking)?)\.(?:tar|zip)", name)
    if m:
        return m[1]
    m = re.search(r"amalgamation-(\d)(\d\d)(\d\d)\d\d\.zip", name)       # (SQLite's way: 3510300 is 3.51.3)
    if m:
        return "%d.%d.%d" % tuple(int(x) for x in m.groups())
    raise ValueError("no version in " + url)


def rows(root=ROOT):
    """(name, version, license, what for, where from, [(which package, its SHA-256)])"""
    out, unknown = [], []
    versions = (root / AURORA / "cmake/AuroraDependencyVersions.cmake").read_text(encoding="utf-8")
    for k, site in (("dawn", "https://github.com/encounter/dawn"), ("sdl3", "https://github.com/libsdl-org/SDL")):
        v = re.search(r'AURORA_%s_VERSION "([^"]+)"' % k.upper(), versions)[1]
        sums = re.findall(r"set\(_aurora_sha256_%s_%s_(\S+) ([0-9a-f]{64})\)" % (k, re.escape(v)), versions)
        out.append((*KNOWN[k][:1], v.lstrip("v"), *KNOWN[k][1:], site, sums))
    for p in sorted((root / AURORA).rglob("*.cmake")) + sorted((root / AURORA).rglob("CMakeLists.txt")) + [root / "game/CMakeLists.txt"]:
        for m in re.finditer(r"FetchContent_Declare\(\s*(\S+)([^)]*)\)", p.read_text(encoding="utf-8")):
            url, held = re.search(r"URL\s+\"?([^\s\"]+)", m[2]), re.search(r"URL_HASH SHA256=([0-9A-Fa-f]{64})", m[2])
            if m[1] in NOT_BUILT or m[1] in ("dawn", "dawn_prebuilt", "sdl3_prebuilt"):
                continue
            if m[1] not in KNOWN or not url or not held:
                unknown.append(m[1])
                continue
            out.append((KNOWN[m[1]][0], version(url[1]), *KNOWN[m[1]][1:], re.sub(r"/(archive|releases)/.*", "", url[1]), [("source", held[1].lower())]))
    if unknown:
        raise ValueError("no license is told, or no bytes, for " + ", ".join(sorted(set(unknown))))
    return sorted(out, key=lambda r: r[0].lower())


def page(root=ROOT):
    bases = json.loads((root / "game/extern/bases.json").read_text(encoding="utf-8"))
    kept = {m[1]: (m[2], m[3]) for m in re.finditer(r"^\| `(\w+)/` \| \[[^]]*\]\([^)]*\), (\S+) \| (.+?) \|", (root / "game/extern/README.md").read_text(encoding="utf-8"), re.M)}
    out = ["# Third-party software", "", "Written by `python game/tools/third_party.py` from what the build reads; not to be changed by hand. The licenses' whole texts are in",
           "`LICENSES_AND_NOTICES.txt`.", "", "## Kept in the source", "", "| What | Version | License | From |", "| --- | --- | --- | --- |"]
    out += ["| %s | %s | %s | %s |" % (n, kept[n][1], kept[n][0], bases[n]["from"]) for n in sorted(bases)]
    out += ["", "## Downloaded by the build", "", "A download whose SHA-256 is another stops the build.", "", "| What | Version | License | For | From |", "| --- | --- | --- | --- | --- |"]
    all_ = rows(root)
    out += ["| %s | %s | %s | %s | %s |" % r[:5] for r in all_]
    out += ["", "| What | Package | SHA-256 |", "| --- | --- | --- |"]
    out += ["| %s | %s | `%s` |" % (r[0].split(" and ")[0], which, held) for r in all_ for which, held in r[5]]
    out += ["", "## Programs the installer has with it", "", "As their makers release them.", "", "| What | Files | Version | License | From |", "| --- | --- | --- | --- | --- |"]
    out += ["| %s | %s | %s | %s | %s |" % (n, f, v, l, u) for n, f, v, u, l in SHIPPED]
    return "\n".join(out) + "\n"


def main():
    to, text = ROOT / PAGE, page()
    if "--check" in sys.argv:
        same = to.is_file() and to.read_text(encoding="utf-8") == text
        print(PAGE + (": as the build has it" if same else ": not what the build has; run game/tools/third_party.py"))
        return 0 if same else 1
    to.write_text(text, encoding="utf-8", newline="\n")
    print("%s: %d downloaded" % (PAGE, len(rows())))
    return 0


if __name__ == "__main__":
    sys.exit(main())
