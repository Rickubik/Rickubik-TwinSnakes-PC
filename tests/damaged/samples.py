#!/usr/bin/env python3
"""samples.py <folder>: .xz files as the xz program writes them, each with what is in it (<name>.xz, <name>.bin)."""
import lzma
import random
import sys
from pathlib import Path


def main():
    to = Path(sys.argv[1])
    to.mkdir(parents=True, exist_ok=True)
    rng = random.Random(20261229)
    words = [bytes(rng.choices(range(97, 123), k=rng.randint(2, 9))) for _ in range(300)]
    text = b" ".join(rng.choices(words, k=20000))
    noise = rng.randbytes(70000)
    # (positions that matter: records of 4 bytes, where lp and pb count)
    records = b"".join((i * 37 % 5000).to_bytes(4, "big") for i in range(20000))

    def xz(data, check=lzma.CHECK_CRC64, **options):
        return lzma.compress(data, format=lzma.FORMAT_XZ, check=check, filters=[{"id": lzma.FILTER_LZMA2, **options}])

    samples = {
        "text": (text, xz(text, preset=6)),
        "records": (records, xz(records, lzma.CHECK_CRC32, preset=6, lc=0, lp=2, pb=2)),
        "small-window": (text + noise[:5000] + text, xz(text + noise[:5000] + text, lzma.CHECK_NONE, preset=1, dict_size=4096, lc=1, lp=3, pb=0)),
        "stored": (noise, xz(noise, lzma.CHECK_SHA256, preset=0)),
        "runs": (b"\0" * 300000 + b"ab" * 40000, xz(b"\0" * 300000 + b"ab" * 40000, preset=9, dict_size=1 << 20)),
        "two-streams": (text + records, xz(text, preset=3) + xz(records, lzma.CHECK_NONE, preset=6)),
        "empty": (b"", xz(b"", preset=6)),
    }
    for name, (data, packed) in samples.items():
        assert lzma.decompress(packed) == data
        (to / (name + ".bin")).write_bytes(data)
        (to / (name + ".xz")).write_bytes(packed)


if __name__ == "__main__":
    main()
