"""Writes Vectors.cs: small files compressed by the reference programs (Python's own zstd, lzma and bz2), for the
launcher's decoders of disc images. Python 3.14 or later (compression.zstd). The data is made here, none is a game's."""
import base64
import bz2
import hashlib
import lzma
import random
from compression import zstd
from pathlib import Path


def data():
    r = random.Random(1998)
    words = ["snake", "otacon", "meryl", "codec", "radar", "cardboard", "box", "alert", "evasion", "clear", "\n", "."]
    text = " ".join(r.choice(words) for _ in range(9000)).encode()
    yield "text", text
    yield "one byte", b"\0" * 70000
    yield "noise", bytes(r.randrange(256) for _ in range(5000))
    yield "runs", b"".join(bytes([r.randrange(256)]) * r.choice((1, 3, 4, 5, 255, 259, 260, 1000)) for _ in range(300))
    yield "empty tail", text[:3000] + b"\0" * 40000 + text[:200]
    yield "one", b"x"
    rows = [bytes(r.randrange(256) for _ in range(16)) for _ in range(6)]      # (each row's fields come from one, two or three rows before)
    for _ in range(3000):
        k = r.randrange(1, 16)
        rows.append(rows[-r.choice((1, 2, 3, 5))][:k] + bytes([r.randrange(256)]) + rows[-r.choice((1, 2, 3))][k + 1:])
    yield "rows", b"".join(rows)
    yield "far copies", (lambda n: n + b"\1" * 60000 + n)(bytes(r.randrange(256) for _ in range(900)))


def main():
    out = []
    for name, d in data():
        made = [("zstd", zstd.compress(d, level), b"") for level in (1, 9, 19)]
        made += [("bzip2", bz2.compress(d, level), b"") for level in (1, 9)]
        for lc, lp, pb in ((3, 0, 2), (0, 2, 0)):
            f = {"id": lzma.FILTER_LZMA1, "dict_size": 1 << 20, "lc": lc, "lp": lp, "pb": pb}
            props = bytes([(pb * 5 + lp) * 9 + lc]) + (1 << 20).to_bytes(4, "little")
            made.append(("lzma", lzma.compress(d, lzma.FORMAT_RAW, filters=[f]), props))
            made.append(("lzma2", lzma.compress(d, lzma.FORMAT_RAW, filters=[{**f, "id": lzma.FILTER_LZMA2}]), b""))
        for codec, c, props in made:
            out.append('        new[] { "%s", "%s", "%d", "%s", "%s", "%s" },' % (
                name, codec, len(d), hashlib.sha256(d).hexdigest(), base64.b64encode(props).decode(), base64.b64encode(c).decode()))
    Path(__file__).with_name("Vectors.cs").write_text(
        "// written by vectors.py: what was compressed, the codec, its length and SHA-256, LZMA's properties, the bytes\n"
        "static class Vectors\n{\n    public static readonly string[][] All =\n    {\n" + "\n".join(out) + "\n    };\n}\n", newline="\n")


if __name__ == "__main__":
    main()
