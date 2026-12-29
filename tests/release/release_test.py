#!/usr/bin/env python3
"""A release made from made-up files (tools/release): the same twice, everything in it as its lists say, and refused when it
should be; then sent to a GitHub of its own, on this computer.

  release_test.py <empty folder> [--instead <folder>]      a program of the same name there is tested in its place
"""
import hashlib
import http.server
import io
import json
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import threading
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/release"))
if "--instead" in sys.argv:
    sys.path.insert(0, sys.argv[sys.argv.index("--instead") + 1])
import forbidden  # noqa: E402
import pack  # noqa: E402
import platforms  # noqa: E402
import publish  # noqa: E402

checks = failures = 0


def check(ok, what):
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print("FAIL", what)


def refused(what, f, *words):
    try:
        f()
        check(False, what + ": was not refused")
    except (pack.Refused, publish.Refused) as e:
        check(all(w in str(e) for w in words), "%s: refused for something else: %s" % (what, e))


def sha(data):
    return hashlib.sha256(data).hexdigest()


def zipped(files):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for n, d in files.items():
            z.writestr(n, d)
    return out.getvalue()


def write(p, data):
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(data if isinstance(data, bytes) else data.encode())
    return p


class Place:
    """a source with one commit, the release before, what was built since, and release.json"""
    def __init__(self, work):
        self.work, self.root = work, work / "source"
        self.list = json.dumps(dict(packs=[dict(name=n, region="") for n in ("hd", "ps1-music", "caixa3d")] + [dict(name="patch-cam-PAL", region="PAL"), dict(name="film", region="", local=True)])).encode()
        self.content = json.dumps(dict(format=1, manifest="list-2.json", sha256=sha(self.list), url="https://server.invalid")).encode()
        write(self.root / "game/content.json", self.content), write(work / "list-2.json", self.list)
        write(self.root / "game/src/runtime/content/content.cpp", 'choices() {\n    {"textures", {"hd"}},\n    {"audio", {"ps1-music", "patch-cam-"}}\n}\n')
        write(self.root / "game/VERSION", "2.1.15\n"), write(self.root / platforms.NOTICES, "whose what is")
        for a in (["init", "-q", "-b", "main"], ["config", "user.name", "Test"], ["config", "user.email", "test@example.invalid"], ["config", "commit.gpgsign", "false"], ["config", "core.autocrlf", "false"], ["add", "-A"], ["commit", "-q", "-m", "all"]):
            subprocess.run(["git", "-C", str(self.root), *a], check=True, capture_output=True)
        self.commit = pack.git("rev-parse", "HEAD", root=self.root)
        self.stamp = b"MZ program 2.1.15 (" + self.commit[:10].encode() + b") " + sha(self.list).encode() + b" "
        old = {"MGSTT.exe": b"MZ the launcher", "bin/MGSTT.exe": b"MZ the host", "bin/tools/zstd.exe": b"MZ zstd", "Data/Config/content.json": b"{}"}
        old.update({"bin/mgstt_%s.dll" % e: b"MZ " + e.encode() for e in pack.EDITIONS})
        art = {"bin/icons/1.png": b"\x89PNG one", "bin/sons/a.wav": b"RIFF a"}
        rows = [dict(path=p, sha256=sha(d), region="", bytes=len(d)) for p, d in sorted({**old, **art}.items())]
        manifest = json.dumps(dict(version="2.1", files=rows, discs=[]))
        names = {"MGSTT.exe": "MGSTT.exe", "bin/MGSTT.exe": "MGSTT-game.exe", "bin/tools/zstd.exe": "zstd.exe", "Data/Config/content.json": "content.json",
                 **{"bin/mgstt_%s.dll" % e: "mgstt_%s.dll" % e for e in pack.EDITIONS}}
        before = work / "v2.1.14"
        for p, n in names.items():
            write(before / n, old[p])
        write(before / pack.LIST, json.dumps(dict(version="2.1.14", notes="old", files=[
            dict(path=p, bytes=len(old[p]), sha256=sha(old[p]), url="https://x/v2.1.14/" + n, **({"region": pack.EDITIONS[p[10:-4]]} if "mgstt_" in p else {})) for p, n in names.items()])))
        write(before / "MGSTT-2.1.14-Instalador.zip", zipped({"MGSTT-2.1.14/Instalar-MGSTT.exe": b"MZ installer", "MGSTT-2.1.14/payload/manifest.json": manifest,
                                                              "MGSTT-2.1.14/payload/dados-manifesto.txt": b"list-1.json\n" + b"0" * 64 + b"\n", "MGSTT-2.1.14/payload/dados-url.txt": b"https://old.invalid\n",
                                                              **{"MGSTT-2.1.14/payload/" + p: d for p, d in {**old, **art}.items()}}))
        portable = {p: d for p, d in {**old, **art}.items() if p != pack.CONTENT}
        write(before / "MGSTT-2.1.14-RecompLauncher.zip", zipped({"bin/": b"", "manifest.json": json.dumps(dict(version="2.1", files=[r for r in rows if r["path"] != pack.CONTENT], discs=[])), "recomplauncher.json": b"{}", **portable}))
        linux = {"MGSTT": b"\x7FELF host", "vr/changes.bin": b"old", "sons/a.wav": b"RIFF a", "LICENCAS/" + platforms.NOTICES: b"old", **{"mgstt_" + e: b"\x7FELF old" for e in pack.EDITIONS}}
        write(before / "MGSTT-2.1.14-Linux-x86_64.tar.gz", self.tar(linux, "MGSTT-2.1.14-Linux/"))
        if shutil.which("mksquashfs"):
            self.image(before / "MGSTT-2.1.14-x86_64.AppImage", linux)
        write(before / "SHA256SUMS.txt", "".join("%s  %s\n" % (sha(p.read_bytes()), p.name) for p in sorted(before.iterdir())))
        self.new = {"MGSTT.exe": self.stamp + b"launcher", "bin/MGSTT.exe": self.stamp + b"host", **{"bin/mgstt_%s.dll" % e: self.stamp + e.encode() for e in pack.EDITIONS}, "bin/vr/changes.bin": b"changes", pack.CONTENT: self.content}
        write(work / "launcher/MGSTT.exe", self.new["MGSTT.exe"]), write(work / "launcher/Instalar-MGSTT.exe", self.stamp + b"installer")
        write(work / "win/host/MGSTT.exe", self.new["bin/MGSTT.exe"]), write(work / "changes.bin", b"changes"), write(work / "notes.txt", "What is new.\n")
        for e in pack.EDITIONS:
            write(work / "win" / e / ("mgstt_%s.dll" % e), self.new["bin/mgstt_%s.dll" % e])
        self.linux = work / "linux.tar.gz"
        self.give(self.tar({"MGSTT": b"\x7FELF"}))
        write(work / "linux/GGSEA4/MGSTT", self.stamp + b"host")
        for e in pack.EDITIONS:
            write(work / "linux" / e / ("mgstt_" + e), self.stamp + e.encode())
        self.config = dict(previous="v2.1.14", windows="win", launcher="launcher", notes="notes.txt", files={"bin/vr/changes.bin": {"from": "changes.bin", "asset": "vr-changes.bin"}},
                           also={"MGSTT-{version}-Linux-x86_64.tar.gz": "linux.tar.gz"})
        self.n = 0

    def give(self, data):
        """a package made elsewhere, and what platforms.py leaves beside it"""
        write(self.linux, data), write(Path(str(self.linux) + ".json"), json.dumps(dict(version="2.1.15", commit=self.commit, sha256=sha(data))))

    def image(self, to, files):
        """an AppImage: a program with a section for its digest, and a folder after it"""
        for n, d in files.items():
            write(self.work / "AppDir" / ("" if n.startswith("LICENCAS/") else "bin") / n, d)
        write(self.work / "AppDir/AppRun", "#!/bin/sh\n"), write(self.work / "AppDir/bin/gone.txt", "of the last one alone"), write(self.work / "AppDir/lib/libz.so.1", b"z")
        subprocess.run(["mksquashfs", self.work / "AppDir", self.work / "folder", "-noappend", "-quiet", "-no-progress"], check=True, capture_output=True)
        names, digest = b"\0.digest_md5\0.names\0", b"\xAB" * 16
        head = bytearray(b"\x7FELF" + bytes(60)) + digest + names + bytes(4)
        rows = [bytes(64), struct.pack("<IIQQQQ", 1, 1, 0, 0, 64, 16) + bytes(24), struct.pack("<IIQQQQ", 13, 3, 0, 0, 80, len(names)) + bytes(24)]
        struct.pack_into("<Q", head, 0x28, len(head))
        struct.pack_into("<HHH", head, 0x3A, 64, 3, 2)
        write(to, bytes(head) + b"".join(rows) + (self.work / "folder").read_bytes())

    @staticmethod
    def tar(files, top="MGSTT/"):
        out = io.BytesIO()
        with tarfile.open(fileobj=out, mode="w:gz") as t:
            for n, d in files.items():
                i = tarfile.TarInfo(top + n)
                i.size = len(d)
                t.addfile(i, io.BytesIO(d))
        return out.getvalue()

    def make(self, **changed):
        self.n += 1
        c = write(self.work / "release.json", json.dumps({**self.config, **changed}))
        out = self.work / ("out%d" % self.n)
        pack.Release(c, out, self.root).make()
        return out


def packages(p):
    one, two = p.make(), p.make()
    a, b = ({f.name: f.read_bytes() for f in x.iterdir()} for x in (one, two))
    check(a == b and len(a) == 15, "the same input gives the same files (%d)" % len(a))
    sums = dict(reversed(l.split()) for l in a["SHA256SUMS.txt"].decode().splitlines())
    check(set(sums) == set(a) - {"SHA256SUMS.txt"} and all(sha(a[n]) == s for n, s in sums.items()), "SHA256SUMS.txt has every file")
    said = json.loads(a["MGSTT-2.1.15-build.json"])
    check(said["commit"] == p.commit and said["before"] == "2.1.14" and all(sha(a[n]) == f["sha256"] for n, f in said["files"].items()), "build.json: the commit and the files")
    update = json.loads(a[pack.LIST])
    rows = {f["path"]: f for f in update["files"]}
    check(update["version"] == "2.1.15" and update["notes"] == "What is new." and len(rows) == 9, "the update: its version, its notes and nine files")
    for path, f in rows.items():
        asset = f["url"].rsplit("/", 1)[1]
        check(sha(a[asset]) == f["sha256"] and len(a[asset]) == f["bytes"] and "/v2.1.15/" in f["url"] and (path not in p.new or a[asset] == p.new[path]), "the update's " + path)
    check("filesNoAvx2" not in update, "nothing for processors without AVX2 when nothing is given")
    check(rows["bin/mgstt_GGSJA4-KO.dll"]["region"] == "KO" and "region" not in rows["bin/vr/changes.bin"], "each edition's module has its region")
    for kind, inner in (("Instalador", "MGSTT-2.1.15/payload/"), ("RecompLauncher", "")):
        with zipfile.ZipFile(io.BytesIO(a["MGSTT-2.1.15-%s.zip" % kind])) as z:
            manifest = {f["path"]: f for f in json.loads(z.read(inner + "manifest.json"))["files"]}
            check(set(manifest) == (set(p.new) if inner else set(p.new) - {pack.CONTENT}) | {"bin/tools/zstd.exe", "bin/icons/1.png", "bin/sons/a.wav"}, kind + ": the manifest's files")
            pins = {n[len(inner):]: z.read(n).decode().split() for n in z.namelist() if n.rsplit("/", 1)[1:] and "dados-" in n}
            check(pins == ({"dados-manifesto.txt": ["list-2.json", sha(p.list)], "dados-url.txt": ["https://server.invalid"]} if inner else {}), kind + ": the list of the game's content, beside the payload and nowhere else")
            check(inner != "" or pack.CONTENT not in z.namelist(), kind + ": what only the launcher reads is not in it")
            for path, f in manifest.items():
                check(sha(z.read(inner + path)) == f["sha256"] and (path not in p.new or z.read(inner + path) == p.new[path]), "%s: %s" % (kind, path))
            check(z.namelist() == sorted(z.namelist()) and not any("2.1.14" in n for n in z.namelist()), kind + ": in order, and nothing of the last version's name")
    return one


def without_avx2(p):
    """a module for any processor: a download of its own, in no package"""
    made = {e: write(p.work / "win" / e / ("mgstt_%s_base.dll" % e), p.stamp + b"any " + e.encode()) for e in pack.EDITIONS}
    out = p.make(base=True)
    update = json.loads((out / pack.LIST).read_text(encoding="utf-8"))
    rows = {f["path"]: f for f in update["filesNoAvx2"]}
    check(set(rows) == {"bin/mgstt_%s_base.dll" % e for e in pack.EDITIONS} and len(update["files"]) == 9, "a list of its own beside the update's files")
    for e, f in made.items():
        r = rows["bin/" + f.name]
        check((r["region"], r["sha256"], r["bytes"]) == (pack.EDITIONS[e], sha(f.read_bytes()), f.stat().st_size) and (out / f.name).read_bytes() == f.read_bytes() and
              r["url"].endswith("/v2.1.15/" + f.name), "%s: its module" % e)
    for kind in ("Instalador", "RecompLauncher"):
        with zipfile.ZipFile(out / ("MGSTT-2.1.15-%s.zip" % kind)) as z:
            check(not any("_base" in n for n in z.namelist()), kind + ": not in it")
    made["GGSJA4"].write_bytes(b"MZ of another day")
    refused("one that does not say its commit", lambda: p.make(base=True), "mgstt_GGSJA4_base.dll", p.commit[:10])
    made["GGSJA4"].unlink()
    refused("one that is not there", lambda: p.make(base=True), "mgstt_GGSJA4_base.dll")


def refusals(p):
    dll = p.work / "win/GGSPA4/mgstt_GGSPA4.dll"
    good = dll.read_bytes()

    def with_(path, data, what, *words, **changed):
        was = path.read_bytes()
        put = p.give if path == p.linux else path.write_bytes
        put(data)
        refused(what, lambda: p.make(**changed), *words)
        put(was)
    with_(dll, b"MZ of another day", "a module that does not say its commit", "mgstt_GGSPA4.dll", p.commit[:10])
    with_(dll, good + b"(0123456789 + local changes)", "one made with changes not committed", "mgstt_GGSPA4.dll")
    with_(p.root / "game/VERSION", b"2.1.16\n", "a source with changes", "not committed")
    with_(dll, good.replace(sha(p.list).encode(), b"0" * 64), "a module that asks for another list of content", "mgstt_GGSPA4.dll", "another list")
    given = {pack.CONTENT: {"from": "given/content.json", "asset": "content.json"}, **p.config["files"]}
    descriptor = write(p.work / "given/content.json", p.content)
    check((p.make(files=given, content="list-2.json") / "content.json").read_bytes() == p.content, "a descriptor given beside is the one that goes, when it says the same")
    with_(descriptor, p.content.replace(b"list-2", b"list-3"), "a descriptor that is not the source's", "another list", files=given)
    pin = write(p.work / "given/dados-manifesto.txt", "list-1.json\n" + "0" * 64)
    refused("a pin beside it that names another list", lambda: p.make(files=given), "different lists")
    pin.unlink()
    with_(p.work / "list-2.json", p.list + b" ", "a list that is not the one named", "not the list", content="list-2.json")
    source, cpp = p.root / "game/src/runtime/content/content.cpp", "choices() {\n    {\"textures\", {\"hd\"}},\n    {\"audio\", {\"ps1-old\"}}\n}\n"
    was = source.read_bytes()
    source.write_text(cpp, encoding="utf-8", newline="\n")
    r = pack.Release(write(p.work / "release.json", json.dumps({**p.config, "content": "list-2.json"})), p.work / "none", p.root)
    refused("a program that does not know a pack", r.content, "does not know ps1-music", "ps1-old is not on it")
    source.write_bytes(was)
    with_(p.work / "v2.1.14/zstd.exe", b"MZ zstq", "a last release with a bit changed", "zstd.exe")
    with_(dll, good + b"\0C:\\Users\\Someone\\source\\x.cpp\0", "a module with its maker's folder", "whoever built it")
    with_(dll, good + "D:\\Users\\Someone\\x.cpp\0".encode("utf-16-le"), "the same in Windows' letters", "whoever built it")
    with_(p.linux, p.tar({"lib/key.txt": b"-----BEGIN RSA PRIVATE KEY-----\nx"}), "a key in the Linux package", "a private key")
    with_(p.linux, p.tar({"rt.zip": zipped({"GGSPA4_A.raw": bytes(8192 * 64)})}), "a save in a package inside a package", "a save")
    with_(p.linux, zipped({"assets/rt.zip": zipped({"GGSPA4_A.raw": bytes(8192 * 64)})}), "a save in an app's own package", "a save", also={"MGSTT-{version}-Android.apk": "linux.tar.gz"})
    beside = Path(str(p.linux) + ".json")
    with_(beside, beside.read_bytes().replace(p.commit.encode(), b"0" * 40), "a package made from another commit", "linux.tar.gz", p.commit[:10])
    with_(beside, b"{}", "a package that says nothing of itself", "linux.tar.gz")
    with_(beside, beside.read_bytes().replace(sha(p.linux.read_bytes()).encode(), b"0" * 64), "a package that changed since", "platforms.py")
    film = bytes(range(256)) * 4
    known = write(p.work / "discs.json", json.dumps({sha(film): "demo.dat"}))
    with_(p.linux, p.tar({"x.bin": film}), "the game's own file, by its content", "demo.dat", discs="discs.json")
    known.unlink()
    write(p.root / "game/VERSION", "2.1.14\n")
    subprocess.run(["git", "-C", str(p.root), "commit", "-q", "-am", "back"], check=True)
    refused("a version that is out already", p.make, "2.1.14")
    subprocess.run(["git", "-C", str(p.root), "reset", "-q", "--hard", p.commit], check=True)
    before = p.work / "out-there"
    before.mkdir()
    c = write(p.work / "release.json", json.dumps(p.config))
    refused("a folder that is there already", lambda: pack.Release(c, before, p.root).make(), "there already")


def linux(p):
    """the Linux packages: the same twice, the new programs and what was asked for in both, the rest as it was"""
    if not shutil.which("mksquashfs"):
        return
    changes = "vr/changes.bin=%s" % (p.work / "changes.bin")

    def make(name, *given):
        return platforms.Package(p.work / "v2.1.14", p.work / "linux", p.work / name, given, p.root).make("linux")
    one, two = make("linux1", changes), make("linux2", changes)
    check([f.read_bytes() for f in one] == [f.read_bytes() for f in two] and len(one) == 2, "the same input gives the same Linux packages")
    check(sorted(f.name for f in (p.work / "linux1").iterdir()) == ["MGSTT-2.1.15-Linux-x86_64.tar.gz", "MGSTT-2.1.15-Linux-x86_64.tar.gz.json", "MGSTT-2.1.15-x86_64.AppImage", "MGSTT-2.1.15-x86_64.AppImage.json"], "two packages, each with its word")
    want = {"MGSTT": p.stamp + b"host", "vr/changes.bin": b"changes", "sons/a.wav": b"RIFF a", "LICENCAS/" + platforms.NOTICES: b"whose what is", **{"mgstt_" + e: p.stamp + e.encode() for e in pack.EDITIONS}}
    with tarfile.open(one[0]) as t:
        got = {i.name: (t.extractfile(i).read(), i.mode, i.uid) for i in t}
    check({n: d for n, (d, _, _) in got.items()} == {"MGSTT-2.1.15-Linux/" + n: d for n, d in want.items()}, "the archive's files")
    check(all((m == 0o755) == ("MGSTT-2.1.15-Linux/" + "MGSTT" == n or "/mgstt_" in n) and u == 0 for n, (_, m, u) in got.items()), "programs run, and nothing is anyone's")
    data = one[1].read_bytes()
    start = data.index(b"hsqs")
    check(data[64:80] == bytes(16) and data[:64] == (p.work / "v2.1.14/MGSTT-2.1.14-x86_64.AppImage").read_bytes()[:64], "the AppImage starts as the last one, without its digest")
    subprocess.run(["unsquashfs", "-no-progress", "-o", str(start), "-d", p.work / "seen", one[1]], check=True, capture_output=True)
    seen = {f.relative_to(p.work / "seen").as_posix(): f.read_bytes() for f in (p.work / "seen").rglob("*") if f.is_file()}
    check(seen == {"AppRun": b"#!/bin/sh\n", "lib/libz.so.1": b"z", **{("" if n.startswith("LICENCAS") else "bin/") + n: d for n, d in want.items()}}, "the AppImage's files, and none of the last one's alone")
    shutil.copyfile(one[0], p.linux), shutil.copyfile(str(one[0]) + ".json", str(p.linux) + ".json")
    check((p.make() / one[0].name).read_bytes() == one[0].read_bytes(), "pack.py takes it")
    program = p.work / "linux/GGSJA4/mgstt_GGSJA4"
    program.write_bytes(b"\x7FELF of another day")
    refused("a Linux program that does not say its commit", lambda: make("linux3"), "mgstt_GGSJA4")
    program.write_bytes(b"\x7FELF " + p.stamp.replace(sha(p.list).encode(), b"0" * 64))
    refused("a Linux program that asks for another list of content", lambda: make("linux4"), "mgstt_GGSJA4", "another list")


def contents():
    for name, data, why in (("a/disc.bin", b"GGSPA4" + bytes(22) + forbidden.DISC, "a disc image"), ("x.bin", b"RVZ\x01" + bytes(99), "a disc image (RVZ)"), ("x.bin", b"MGST\x06\0\0\0", "a save state"),
                            ("x", b"GGSEA4" + bytes(0x40 - 6 + 0x2000), "a save of the game"), ("x.keystore", b"x", "a name of"), ("x", b"token=ghp_" + b"a1B2" * 9 + b" ", "an access key"),
                            ("x", b"in /home/someone/src/a.c", "a folder of"), ("x", b"c:/users/someone/a", "a folder of")):
        check(any(w.startswith(why) for w in forbidden.look(name, data, {})), "%s is told as %s" % (name, why))
    for data in (b"C:\\Users\\Public\\x", b"/home/user/x/y", b"C:\\Users\\%s\\x", b"-----BEGIN CERTIFICATE-----", b"ghp_short", b"usr/share/home/x/y", b"C:\\Users\\Name\\MGSTT"):
        check(not forbidden.look("a.txt", data, {}), "%r may be published" % data)


def discs(work):
    """a disc made here: what --learn writes of it is what a package is held to"""
    a, b, names = b"A" * 100, b"B" * 200, b"\0one.dat\0two.dat\0"
    table = struct.pack(">3I", 1 << 24, 0, 3) + struct.pack(">3I", 1, 0x3000, len(a)) + struct.pack(">3I", 9, 0x4000, len(b)) + names
    d = bytearray(0x5000)
    d[0:6], d[0x1C:0x20], d[0x420:0x42C] = b"GGSPA4", forbidden.DISC, struct.pack(">3I", 0x1000, 0x2000, len(table))
    d[0x1000:0x1004], d[0x1090:0x1094] = struct.pack(">I", 0x100), struct.pack(">I", 0x80)
    d[0x1100:0x1180], d[0x2000:0x2000 + len(table)], d[0x3000:0x3064], d[0x4000:0x40C8] = b"P" * 128, table, a, b
    disc = write(work / "disc.iso", bytes(d))
    r = subprocess.run([sys.executable, forbidden.__file__, "--learn", work / "known.json", disc], capture_output=True, text=True)
    known = json.loads((work / "known.json").read_text(encoding="utf-8"))
    check(r.returncode == 0 and known.get(sha(a)) == "one.dat" and known.get(sha(b)) == "two.dat" and "main.dol" in known.values(), "a disc's files are learnt")
    write(work / "given/x.bin", b)
    r = subprocess.run([sys.executable, forbidden.__file__, "--discs", work / "known.json", work / "given"], capture_output=True, text=True)
    check(r.returncode == 1 and "two.dat" in r.stdout, "and found in a folder")
    (work / "nothing").mkdir()
    r = subprocess.run([sys.executable, forbidden.__file__, work / "nothing"], capture_output=True, text=True)
    check(r.returncode == 1, "nothing to look at is no pass")


class FakeGitHub(http.server.ThreadingHTTPServer):
    """as much of GitHub's API as publish.py uses"""
    def __init__(self):
        self.releases, self.latest, self.spoil, self.ids = [], None, "", 0
        super().__init__(("127.0.0.1", 0), Handler)
        self.add("v2.1.14", False)
        self.latest = "v2.1.14"

    def add(self, tag, draft, body=""):
        self.ids += 1
        self.releases.append(dict(id=self.ids, tag_name=tag, draft=draft, body=body, assets=[], html_url="http://x/" + tag))
        return self.releases[-1]


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def answer(self, value, code=200):
        data = json.dumps(value).encode()
        self.send_response(code)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def body(self):
        return self.rfile.read(int(self.headers.get("Content-Length") or 0))

    def any(self):
        s, data = self.server, self.body()
        if self.headers["Authorization"] != "Bearer word":
            return self.answer({}, 401)
        m = re.search(r"/releases/(\d+)/assets\?name=(.+)$", self.path)
        release = next((r for r in s.releases if re.search(r"/releases/%d\b" % r["id"], self.path)), None)
        if self.command == "GET":
            return self.answer(s.releases)
        if self.command == "DELETE":
            n = int(self.path.rsplit("/", 1)[1])
            for r in s.releases:
                r["assets"] = [a for a in r["assets"] if a["id"] != n]
            return self.answer({})
        if m:
            s.ids += 1
            if m[2] == s.spoil:
                data = data[:-1] + b"?"
            release["assets"].append(dict(id=s.ids, name=m[2], size=len(data), state="uploaded", digest="sha256:" + sha(data)))
            return self.answer({}, 201)
        values = json.loads(data)
        if self.command == "POST":
            return self.answer(s.add(values["tag_name"], values["draft"], values["body"]), 201)
        if values.pop("make_latest", "") == "true":
            s.latest = release["tag_name"]
        release.update(values)
        self.answer(release)
    do_GET = do_POST = do_PATCH = do_DELETE = any


def publishing(p, folder):
    s = FakeGitHub()
    threading.Thread(target=s.serve_forever, daemon=True).start()
    api = "http://127.0.0.1:%d" % s.server_port
    g = publish.GitHub(folder, api, api, "word")
    refused("a check with nothing sent", g.check, "not there")
    s.spoil = "vr-changes.bin"
    g.draft("The notes")
    r = s.releases[-1]
    check(r["draft"] and s.latest == "v2.1.14" and len(r["assets"]) == 15, "a draft with every file, and the latest is still the one before")
    check(g.check()[1] == ["vr-changes.bin"], "a file that arrived different is told")
    refused("a release with a file that differs", lambda: g.publish(p.commit, "The notes"), "vr-changes.bin")
    s.spoil = ""
    g.draft("The notes")
    check(g.check()[1] == [] and len(r["assets"]) == 15, "sent again, only that one, and all is right")
    refused("another commit", lambda: g.publish("0" * 40, "The notes"), p.commit)
    refused("a short commit", lambda: g.publish(p.commit[:10], "The notes"), "whole")
    check(r["draft"], "it is a draft all along")
    g.publish(p.commit, "The notes")
    check(not r["draft"] and s.latest == "v2.1.15" and r["target_commitish"] == p.commit, "public, the latest, at its commit")
    refused("a draft over a public one", lambda: g.draft("x"), "public already")
    g.back("2.1.14")
    check(s.latest == "v2.1.14" and r["draft"], "taken back: the one before is the latest again")
    refused("back to one that is not there", lambda: g.back("2.1.13"), "2.1.13")
    (folder / "zstd.exe").write_bytes(b"changed")
    refused("a folder that changed since", g.check, "zstd.exe")
    refused("a word GitHub does not know", lambda: publish.GitHub(folder, api, api, "other").release(), "401")
    s.shutdown()


def main():
    work = Path(sys.argv[1])
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    p = Place(work / "a place with spaces, \u00e9")
    folder = packages(p)
    without_avx2(p)
    refusals(p)
    linux(p)
    contents()
    discs(work)
    publishing(p, folder)
    print("%d checks, %d fail" % (checks, failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
