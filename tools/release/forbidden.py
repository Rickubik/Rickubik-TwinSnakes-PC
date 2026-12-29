#!/usr/bin/env python3
"""What may never be in a package: the game's own files, disc images, saves, keys, and the folders of whoever built it.

  forbidden.py [--discs FILE] <package or folder>...      each finding on a line; leaves with 1 when there is one
  forbidden.py --learn FILE <disc 1> [<disc 2>...]        writes the SHA-256 of every file on those discs (ISO), for --discs

Looks into zip, apk, tar.gz and what they hold. FILE has only checksums, but stays out of the repository all the same.
"""
import argparse
import hashlib
import io
import json
import re
import struct
import sys
import tarfile
import zipfile
from pathlib import Path

DISC = b"\xC2\x33\x9F\x3D"
STARTS = {b"RVZ\x01": "a disc image (RVZ)", b"WIA\x01": "a disc image (WIA)", b"CISO": "a disc image (CISO)", b"\x01\xC0\x0B\xB1": "a disc image (GCZ)",
          b"MGST\x06\x00\x00\x00": "a save state", b"\xFE\xED\xFE\xED": "a key store"}
NAMES = re.compile(r"(?i)(?:\.(?:gci|gcs|raw|sav|mgsstate|iso|gcm|rvz|wia|gcz|ciso|keystore|jks|p12|pfx|pem|key)|(?:^|/)(?:\.env|client_secret[^/]*\.json|rkpak_key\.inc|settings\.ini))$")
# (some letters each has, looked for first: a search through 750 MB takes seconds, a pattern minutes), the pattern, what it is
TEXTS = [
    ((b"PRIVATE KEY-----",), re.compile(rb"-----BEGIN (?:[A-Z]+ )?PRIVATE KEY-----"), "a private key"),
    ((b"ghp_", b"gho_", b"ghu_", b"ghs_", b"ghr_", b"github_pat_", b"AIza", b"AKIA", b"xoxb-", b"xoxp-"),
     re.compile(rb"\b(?:gh[pousr]_[A-Za-z0-9]{36}|github_pat_[A-Za-z0-9_]{60,}|AIza[A-Za-z0-9_-]{35}|AKIA[A-Z0-9]{16}|xox[bp]-[0-9A-Za-z-]{20,})"), "an access key"),
    ((b":\\Users", b":\\\\Users", b":/Users", b":\\users", b":/users"),
     re.compile(rb"(?i)[a-z]:[\\/]{1,2}Users[\\/]{1,2}(?!Public\b|Name\b|<|%|\.)[^\\/\0\"<>|:*?\r\n]{1,40}[\\/]"), "a folder of whoever built it"),
    ((b"\\\0U\0s\0e\0r\0s\0\\",),
     re.compile(rb"(?i)[a-z]\0:\0(?:\\\0){1,2}U\0s\0e\0r\0s\0(?:\\\0){1,2}(?!P\0u\0b\0l\0i\0c\0)(?:[^\\\0]\0){1,40}\\\0"), "a folder of whoever built it"),
    ((b"/home/",), re.compile(rb"(?<![\w/.])/home/(?!user\b|name\b|deck\b|runner\b|\w*%)[a-z][\w.-]{1,30}/[\w./-]{2,}"), "a folder of whoever built it"),
]
LEAST = 64          # (an empty or tiny file of the game's equals many others)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def disc_files(path):
    """(name, bytes) of every file of a GameCube disc (ISO), its program too"""
    with open(path, "rb") as f:
        head = f.read(0x440)
        if head[0x1C:0x20] != DISC:
            raise ValueError("%s is not a GameCube disc" % path)
        dol, fst, size = struct.unpack(">3I", head[0x420:0x42C])
        f.seek(dol)
        d = f.read(0x100)
        end = max([0x100] + [struct.unpack_from(">I", d, 4 * i)[0] + struct.unpack_from(">I", d, 0x90 + 4 * i)[0] for i in range(18)])
        f.seek(dol)
        yield "main.dol", f.read(end)
        f.seek(fst)
        table = f.read(size)
        count = struct.unpack_from(">I", table, 8)[0]
        for i in range(1, count):
            kind, at, n = struct.unpack_from(">3I", table, 12 * i)
            if not kind >> 24:
                name = table[12 * count + (kind & 0xFFFFFF):].split(b"\0", 1)[0].decode("latin-1")
                f.seek(at)
                yield name, f.read(n)


def look(name, data, discs):
    """why a file may not be published, each reason once"""
    why = []
    if NAMES.search(name):
        why.append("a name of a save, a disc or a key")
    if data[0x1C:0x20] == DISC and data[:3].isalnum():
        why.append("a disc image")
    if data[:3] == b"GGS" and data[4:6] == b"A4" and len(data) % 0x2000 == 0x40:
        why.append("a save of the game")
    why += [w for start, w in STARTS.items() if data.startswith(start)]
    for letters, pattern, w in TEXTS:
        m = pattern.search(data) if any(x in data for x in letters) else None
        if m and w not in why:
            why.append("%s (%s)" % (w, m.group().replace(b"\0", b"").decode("latin-1")[:24] + "..."))
    if len(data) >= LEAST and sha256(data) in discs:
        why.append("the game's own file " + discs[sha256(data)])
    return why


def inside(name, data):
    """the files of a package, those of a package in it too"""
    if data[:4] == b"PK\x03\x04":
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            for i in z.infolist():
                if not i.is_dir():
                    yield from inside(name + " > " + i.filename, z.read(i))
    elif data[:2] == b"\x1F\x8B" and name.endswith((".tar.gz", ".tgz")):
        with tarfile.open(fileobj=io.BytesIO(data)) as t:
            for i in t:
                if i.isfile():
                    yield from inside(name + " > " + i.name, t.extractfile(i).read())
    else:
        yield name, data


def check(paths, discs=None, known=()):
    """(findings, how many files were looked at); `known`: SHA-256 of files looked at before"""
    found, seen = [], set(known)
    n = 0
    for path in map(Path, paths):
        files = sorted(p for p in path.rglob("*") if p.is_file()) if path.is_dir() else [path]
        for p in files:
            name = p.relative_to(path).as_posix() if path.is_dir() else p.name
            for inner, data in inside(name, p.read_bytes()):
                n += 1
                h = sha256(data) + ("" if NAMES.search(inner) is None else inner)
                if h not in seen:
                    seen.add(h)
                    found += [(inner, w) for w in look(inner, data, discs or {})]
    return found, n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--discs", type=Path)
    ap.add_argument("--learn", type=Path)
    ap.add_argument("paths", nargs="+")
    o = ap.parse_args()
    if o.learn:
        known = json.loads(o.learn.read_text(encoding="utf-8")) if o.learn.is_file() else {}
        for p in o.paths:
            before = len(known)
            for name, data in disc_files(p):
                if len(data) >= LEAST:
                    known.setdefault(sha256(data), name)
            print("%s: %d files not seen before" % (p, len(known) - before))
        o.learn.write_text(json.dumps(known, indent=0), encoding="utf-8")
        return 0
    found, n = check(o.paths, json.loads(o.discs.read_text(encoding="utf-8")) if o.discs else None)
    for name, why in found:
        print("%s: %s" % (name, why))
    print("%d files, %d that may not be published" % (n, len(found)))
    return 1 if found or not n else 0


if __name__ == "__main__":
    sys.exit(main())
