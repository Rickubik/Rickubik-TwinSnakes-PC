#!/usr/bin/env python3
"""vr_changes.py <published vr folder> <new vr folder> <changes.bin> [zstd program]

Makes the file src/runtime/vr/vr_changes.cpp reads: the files of the VR Missions content this version changes, each as its
difference from the published one (zstd --patch-from). The same input gives the same file."""
import os, struct, subprocess, sys, tempfile, zlib


def files(folder):
    return {os.path.relpath(os.path.join(a, f), folder).replace(os.sep, "/"): os.path.join(a, f) for a, _, fs in os.walk(folder) for f in fs}


def read(path):
    with open(path, "rb") as f:
        return f.read()


def main():
    old, new, out = sys.argv[1:4]
    zstd = sys.argv[4] if len(sys.argv) > 4 else "zstd"
    a, b = files(old), files(new)
    if set(a) - set(b):
        sys.exit("files gone: %s" % sorted(set(a) - set(b))[:5])
    found = []
    with tempfile.TemporaryDirectory() as tmp:
        for name in sorted(b):
            x, y = read(a[name]) if name in a else b"", read(b[name])
            if x == y:
                continue
            if name.count("/") != 1 or len(name) > 39:
                sys.exit("cannot be changed here: " + name)
            z, back = os.path.join(tmp, "z"), os.path.join(tmp, "back")
            by = ["--patch-from=" + a[name]] if name in a else []  # (a new file: whole)
            subprocess.run([zstd, "-q", "-f", "-19", "--no-check", *by, b[name], "-o", z], check=True)
            subprocess.run([zstd, "-q", "-f", "-d", *by, z, "-o", back], check=True)
            if read(back) != y:
                sys.exit("does not come back as it was: " + name)
            found.append((name, x, y, read(z)))
    at = 16 + 64 * len(found)
    head, body = b"MGSTTVRC" + struct.pack("<II", 1, len(found)), b""
    for name, x, y, z in found:
        head += struct.pack("<40s6I", name.encode(), zlib.crc32(x), zlib.crc32(y), len(x), len(y), at + len(body), len(z))
        body += z
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "wb") as f:
        f.write(head + body)
    print("%d files, %d bytes" % (len(found), len(head + body)))


if __name__ == "__main__":
    main()
