#!/usr/bin/env python3
"""The Linux and the Android packages, from the last release's and what was built since (README.md). Runs on Linux.

  platforms.py linux   <last release's folder> <built> <new folder> [<path in it>=<file>...]
  platforms.py android <last release's folder> <built> <new folder> [<path in it>=<file>...]

built: the folder with CMake's build folders, <edition> or <edition>-android. The Android one needs ANDROID_HOME (build-tools
35.0.0, platform 35, an NDK), a JDK, and the key it is signed with: MGSTT_KEYSTORE, MGSTT_KEYSTORE_PASSWORD.
"""
import gzip
import hashlib
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import zipfile
from datetime import datetime
from pathlib import Path

from pack import EDITIONS, LIST, ROOT, Refused, git, number, sha256

TOOLS, PLATFORM = "35.0.0", "android-35"
NOTICES = "LICENSES_AND_NOTICES.txt"


def run(*command, **more):
    r = subprocess.run([str(c) for c in command], capture_output=True, text=True, **more)
    if r.returncode:
        raise Refused("%s: %s" % (Path(str(command[0])).name, (r.stderr or r.stdout).strip()[-400:]))
    return r.stdout


def section(elf, name):
    """where a section of a 64-bit ELF file is in it, and its size"""
    table, size, count, names = struct.unpack_from("<Q", elf, 0x28) + struct.unpack_from("<HHH", elf, 0x3A)
    rows = [struct.unpack_from("<IIQQQQ", elf, table + i * size) for i in range(count)]
    for r in rows:
        at = rows[names][4] + r[0]
        if elf[at:elf.index(b"\0", at)] == name:
            return r[4], r[5]
    raise Refused("no section " + name.decode())


class Package:
    def __init__(self, previous, built, out, given=(), root=ROOT):
        self.previous, self.built, self.out, self.root = Path(previous), Path(built), Path(out), Path(root)
        self.given = {k: Path(v) for k, v in (g.split("=", 1) for g in given)}
        self.version = (self.root / "game/VERSION").read_text(encoding="utf-8").strip()
        self.before = json.loads((self.previous / LIST).read_text(encoding="utf-8"))["version"]
        self.commit = git("rev-parse", "--short=10", "HEAD", root=self.root)
        self.time = int(git("log", "-1", "--format=%ct", root=self.root))
        self.date = datetime.strptime(git("log", "-1", "--format=%cd", "--date=format:%Y %m %d %H %M %S", root=self.root), "%Y %m %d %H %M %S")
        if self.out.exists():
            raise Refused("%s is there already" % self.out)
        if git("status", "--porcelain", "--untracked-files=no", root=self.root):
            raise Refused("the source has changes that are not committed")
        if number(self.version) <= number(self.before):
            raise Refused("game/VERSION is %s, and %s is out already" % (self.version, self.before))
        self.work = self.out / "work"
        self.work.mkdir(parents=True)

    def last(self, name):
        """a package of the last release, as its checksums have it"""
        name = name % self.before
        sums = dict(reversed(l.split()) for l in (self.previous / "SHA256SUMS.txt").read_text(encoding="utf-8").splitlines())
        if sha256(self.previous / name) != sums.get(name):
            raise Refused("%s is not what the last release's SHA256SUMS.txt says" % name)
        return self.previous / name

    def program(self, path):
        data = path.read_bytes()
        content = json.loads((self.root / "game/content.json").read_text(encoding="utf-8"))["sha256"]
        if re.match(r"(lib)?mgstt_GGS", path.name) and content.encode() not in data:
            raise Refused("%s asks the server for another list than game/content.json's" % path.name)
        if self.commit.encode() not in data or b"local changes" in data:
            raise Refused("%s was not made from %s" % (path.name, self.commit))
        return data

    def said(self, package):
        """beside a package, what pack.py wants to know of it"""
        to = self.out / (package.name + ".json")
        to.write_text(json.dumps(dict(version=self.version, commit=git("rev-parse", "HEAD", root=self.root), sha256=sha256(package))) + "\n", encoding="utf-8", newline="\n")
        return package

    # ---- Linux
    def linux(self):
        top = "MGSTT-%s-Linux/"
        files, modes = {}, {}
        with tarfile.open(self.last("MGSTT-%s-Linux-x86_64.tar.gz")) as t:
            for i in t:
                if i.isfile():
                    n = i.name[len(top % self.before):]
                    files[n], modes[n] = t.extractfile(i).read(), 0o755 if i.mode & 0o100 else 0o644
        new = {"MGSTT": self.program(self.built / "GGSEA4/MGSTT"), "LICENCAS/" + NOTICES: (self.root / NOTICES).read_bytes()}
        new.update({"mgstt_" + e: self.program(self.built / e / ("mgstt_" + e)) for e in EDITIONS})
        new.update({n: p.read_bytes() for n, p in self.given.items()})
        files.update(new)
        modes = {n: 0o755 if n == "MGSTT" or n.startswith("mgstt_") else modes.get(n, 0o644) for n in files}
        archive = self.out / ("MGSTT-%s-Linux-x86_64.tar.gz" % self.version)
        with open(archive, "xb") as f, gzip.GzipFile("", "wb", 6, f, 0) as z, tarfile.open(fileobj=z, mode="w", format=tarfile.GNU_FORMAT) as t:
            for n in sorted(files):
                i = tarfile.TarInfo(top % self.version + n)
                i.size, i.mode, i.mtime, i.uname, i.gname = len(files[n]), modes[n], self.time, "root", "root"
                t.addfile(i, io.BytesIO(files[n]))
        return [self.said(archive), self.said(self.image(files, modes))]

    def image(self, files, modes):
        """the AppImage: the last one's start and folder, with these files in bin"""
        was = self.last("MGSTT-%s-x86_64.AppImage")
        data = was.read_bytes()
        table, size, count = struct.unpack_from("<Q", data, 0x28) + struct.unpack_from("<HH", data, 0x3A)
        start = table + size * count                    # (what starts an AppImage is an ELF file, and the folder comes after it)
        head = bytearray(data[:start])
        if data[start:start + 4] != b"hsqs":
            raise Refused("%s has no folder where its program ends" % was.name)
        at, long = section(head, b".digest_md5")
        head[at:at + long] = bytes(long)                # (the last one's digest: not this one's)
        folder = self.work / "AppDir"
        run("unsquashfs", "-no-progress", "-o", start, "-d", folder, was)
        shutil.rmtree(folder / "bin")
        for n, d in files.items():
            to = folder / ("LICENCAS" if n.startswith("LICENCAS/") else "bin") / n.replace("LICENCAS/", "", 1)
            to.parent.mkdir(parents=True, exist_ok=True)
            to.write_bytes(d)
            to.chmod(modes[n])
        for d, _, _ in os.walk(folder):
            os.chmod(d, 0o755)
        packed = self.work / "folder.squashfs"
        env = {k: v for k, v in os.environ.items() if k != "SOURCE_DATE_EPOCH"}
        run("mksquashfs", folder, packed, "-comp", "zstd", "-root-owned", "-noappend", "-no-xattrs", "-no-progress", "-mkfs-time", self.time, "-all-time", self.time, env=env)
        to = self.out / ("MGSTT-%s-x86_64.AppImage" % self.version)
        to.write_bytes(bytes(head) + packed.read_bytes())
        to.chmod(0o755)
        return to

    # ---- Android
    def zipped(self, to, files, stored=()):
        with zipfile.ZipFile(to, "x") as z:
            for n in sorted(files):
                i = zipfile.ZipInfo(n, self.date.timetuple()[:6])
                i.compress_type, i.create_system, i.external_attr = zipfile.ZIP_STORED if n.endswith(tuple(stored)) else zipfile.ZIP_DEFLATED, 0, 0
                z.writestr(i, files[n], compresslevel=6)
        return to

    def android(self):
        home, w = Path(os.environ["ANDROID_HOME"]), self.work
        tools, jar = home / "build-tools" / TOOLS, home / "platforms" / PLATFORM / "android.jar"
        strip = sorted(home.glob("ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip"))[-1]
        here, was = self.root / "game/platforms/android", self.last("MGSTT-%s-Android-arm64-teste.apk")
        code = int("%d%d%02d0" % (number(self.version) + (0,))[:3]) if len(number(self.version)) == 3 else 0
        old = int(re.search(r"versionCode='(\d+)'", run(tools / "aapt2", "dump", "badging", was))[1])
        if code <= old:
            raise Refused("version code %d is not above the last one's, %d" % (code, old))
        with zipfile.ZipFile(was) as z:
            icon = next(n for n in z.namelist() if n.endswith("/icon.png"))
            shutil.copytree(here / "res", w / "res")
            (w / "res/mipmap-xxhdpi").mkdir()
            (w / "res/mipmap-xxhdpi/icon.png").write_bytes(z.read(icon))
            with zipfile.ZipFile(io.BytesIO(z.read("assets/rt.zip"))) as r:
                assets = {n: r.read(n) for n in r.namelist() if not n.endswith("/")}
        assets.update({n: p.read_bytes() for n, p in self.given.items()})
        rt = self.zipped(w / "rt.zip", assets)
        run(tools / "aapt2", "compile", "--dir", w / "res", "-o", w / "res.zip")
        run(tools / "aapt2", "link", "-o", w / "base.apk", "-I", jar, "--manifest", here / "AndroidManifest.xml", "--min-sdk-version", 30, "--target-sdk-version", 35,
            "--version-code", code, "--version-name", self.version + "-teste", "--java", w / "gen", w / "res.zip")
        sdl = next(p for p in (self.built / (e + "-android/_deps/sdl-src/android-project/app/src/main/java") for e in EDITIONS) if p.is_dir())
        java = sorted(p for top in (here / "java", self.root / "game/extern/aurora/platforms/android/java", sdl, w / "gen") for p in top.rglob("*.java"))
        run("javac", "-nowarn", "-g:none", "-source", 17, "-target", 17, "-classpath", jar, "-d", w / "classes", *java)
        (w / "dex").mkdir()
        run(tools / "d8", "--release", "--min-api", 30, "--lib", jar, "--output", w / "dex", *sorted((w / "classes").rglob("*.class")))
        with zipfile.ZipFile(w / "base.apk") as z:
            files = {n: z.read(n) for n in z.namelist()}
        files["assets/rt.zip"], files["classes.dex"] = rt.read_bytes(), (w / "dex/classes.dex").read_bytes()
        for name, p in {"start": self.built / "GGSEA4-android/libmgstt_start.so", **{e: self.built / (e + "-android") / ("libmgstt_%s.so" % e) for e in EDITIONS}}.items():
            self.program(p)
            run(strip, "-o", w / p.name, p)
            files["lib/arm64-v8a/libmgstt_%s.so" % name] = (w / p.name).read_bytes()
        self.zipped(w / "whole.apk", files, stored=("resources.arsc", ".zip"))
        run(tools / "zipalign", "-p", 4, w / "whole.apk", w / "aligned.apk")
        to = self.out / ("MGSTT-%s-Android-arm64-teste.apk" % self.version)
        run(tools / "apksigner", "sign", "--v4-signing-enabled", "false", "--ks", os.environ["MGSTT_KEYSTORE"], "--ks-pass", "env:MGSTT_KEYSTORE_PASSWORD", "--out", to, w / "aligned.apk")
        who = [re.findall(r"certificate SHA-256 digest: (\w+)", run(tools / "apksigner", "verify", "--print-certs", p)) for p in (was, to)]
        if who[0] != who[1] or not who[0]:
            raise Refused("it is signed with another key: no phone would put it over the last one")
        if "application-debuggable" in run(tools / "aapt2", "dump", "badging", to):
            raise Refused("it can be debugged")
        return [self.said(to)]

    def make(self, what):
        made = {"linux": self.linux, "android": self.android}[what]()
        shutil.rmtree(self.work)
        return made


def main():
    if len(sys.argv) < 5 or sys.argv[1] not in ("linux", "android"):
        sys.exit(__doc__)
    try:
        made = Package(*sys.argv[2:5], sys.argv[5:]).make(sys.argv[1])
    except Refused as e:
        print("refused: %s" % e)
        return 1
    for p in made:
        print("%12d  %s  %s" % (p.stat().st_size, hashlib.sha256(p.read_bytes()).hexdigest(), p.name))
    return 0


if __name__ == "__main__":
    sys.exit(main())
