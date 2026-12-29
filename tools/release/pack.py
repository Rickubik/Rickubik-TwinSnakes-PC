#!/usr/bin/env python3
"""Every package of a release, from the last one's and what changed (README.md).

  pack.py <release.json> <new folder>
"""
import hashlib
import json
import os
import re
import subprocess
import sys
import zipfile
from pathlib import Path

import forbidden

ROOT = Path(__file__).resolve().parents[2]
SITE = "https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/download/v%s/"
WINDOWS_ONLY = {"caixa3d"}                   # a pack the programs that fetch their content themselves have no use for (a web page)
EDITIONS = {"GGSEA4": "USA", "GGSPA4": "PAL", "GGSJA4": "JAP", "GGSJA4-KO": "KO"}
LIST = "mgstt-update.json"
CONTENT = "Data/Config/content.json"        # which list of the server this version goes with: game/content.json, in the Windows installation


class Refused(Exception):
    pass


def sha256(path):
    """of a file, read twice: memory that changes a bit on the way is found here and not by a player"""
    sums = []
    for _ in range(2):
        h = hashlib.sha256()
        with open(path, "rb") as f:
            while block := f.read(1 << 20):
                h.update(block)
        sums.append(h.hexdigest())
    if sums[0] != sums[1]:
        raise Refused("%s was read differently twice" % path)
    return sums[0]


def git(*a, root=ROOT):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, check=True).stdout.strip()


def number(version):
    return tuple(int(n) for n in re.findall(r"\d+", version))


def compact(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")


class Release:
    def __init__(self, config, out, root=ROOT):
        self.c = json.loads(Path(config).read_text(encoding="utf-8"))
        self.here, self.out, self.root = Path(config).resolve().parent, Path(out), Path(root)
        self.version = (self.root / "game/VERSION").read_text(encoding="utf-8").strip()
        self.commit = git("rev-parse", "--short=10", "HEAD", root=self.root)
        self.date = tuple(int(n) for n in git("log", "-1", "--format=%cd", "--date=format:%Y %m %d %H %M %S", root=self.root).split())
        self.previous = self.at(self.c["previous"])
        self.old = json.loads((self.previous / LIST).read_text(encoding="utf-8"))
        self.discs = json.loads(self.at(self.c["discs"]).read_text(encoding="utf-8")) if "discs" in self.c else None
        self.looked = set()         # what the last release already published is not looked at again
        self.changed = {}           # its path in the installation: (the file, the name it is downloaded by, its edition)
        self.base = {}              # the same, only for processors without AVX2: downloaded there, in no package

    def at(self, path):
        return self.here / path

    def gather(self):
        if git("status", "--porcelain", "--untracked-files=no", root=self.root):
            raise Refused("the source has changes that are not committed")
        if number(self.version) <= number(self.old["version"]):
            raise Refused("game/VERSION is %s, and %s is out already" % (self.version, self.old["version"]))
        sums = dict(reversed(l.split()) for l in (self.previous / "SHA256SUMS.txt").read_text(encoding="utf-8").splitlines())
        bad = [n for n, s in sums.items() if sha256(self.previous / n) != s]
        if bad:
            raise Refused("the last release is not what its SHA256SUMS.txt says: " + ", ".join(bad))
        win, launcher = self.at(self.c["windows"]), self.at(self.c["launcher"])
        self.changed["MGSTT.exe"] = (launcher / "MGSTT.exe", "MGSTT.exe", "")
        self.changed["bin/MGSTT.exe"] = (win / "host/MGSTT.exe", "MGSTT-game.exe", "")
        for e, region in EDITIONS.items():
            self.changed["bin/mgstt_%s.dll" % e] = (win / e / ("mgstt_%s.dll" % e), "mgstt_%s.dll" % e, region)
            if self.c.get("base"):
                n = "mgstt_%s_base.dll" % e
                self.base["bin/" + n] = (win / e / n, n, region)
        for p in [launcher / "Instalar-MGSTT.exe"] + [f for f, _, _ in [*self.changed.values(), *self.base.values()]]:
            if not p.is_file():
                raise Refused("%s is not there" % p)
            if self.commit.encode() not in p.read_bytes() or b"local changes" in p.read_bytes():
                raise Refused("%s was not made from %s" % (p.name, self.commit))
        for path, f in self.c.get("files", {}).items():
            self.changed[path] = (self.at(f["from"]), f["asset"], f.get("region", ""))
        self.content()
        found, _ = forbidden.check([f for f, _, _ in [*self.changed.values(), *self.base.values()]], self.discs)
        if found:
            raise Refused("; ".join("%s: %s" % x for x in found))

    def content(self):
        """The list of the game's content on the server: one for the launcher, the installer and the programs that fetch it themselves (Linux, Android, the RecompLauncher's)"""
        here = self.root / "game/content.json"
        given = self.changed.setdefault(CONTENT, (here, "content.json", ""))[0]
        want = json.loads(here.read_text(encoding="utf-8"))
        if json.loads(given.read_text(encoding="utf-8")) != want:
            raise Refused("%s is not the source's game/content.json: the programs ask for another list" % given)
        self.pins = {"dados-manifesto.txt": "%s\n%s\n" % (want["manifest"], want["sha256"]), "dados-url.txt": want["url"] + "\n"}
        for name, text in self.pins.items():
            beside = given.parent / name
            if given != here and beside.is_file() and beside.read_text(encoding="utf-8").split() != text.split():
                raise Refused("%s and %s name different lists" % (beside, given.name))
        for path, (f, _, _) in [*self.changed.items(), *self.base.items()]:
            if "/mgstt_" in path and want["sha256"].encode() not in f.read_bytes():
                raise Refused("%s asks the server for another list than game/content.json's" % f.name)
        if "content" in self.c:         # the list itself: what is in it has to be known to the programs
            data = self.at(self.c["content"]).read_bytes()
            if hashlib.sha256(data).hexdigest() != want["sha256"]:
                raise Refused("%s is not the list game/content.json names" % self.c["content"])
            source = (self.root / "game/src/runtime/content/content.cpp").read_text(encoding="utf-8")
            packs = {p["name"]: p for p in json.loads(data)["packs"]}
            unknown = [n for n, p in packs.items() if '"%s"' % n not in source and not p.get("region") and not p.get("local") and n not in WINDOWS_ONLY]
            gone = [n for n in re.findall(r'"([\w-]+)"', re.search(r"choices\(\) \{.*?\n\}", source, re.S)[0]) if "-" in n and not n.endswith("-") and n not in packs]
            if unknown or gone:
                raise Refused("content.cpp does not go with the list: " + "; ".join(["it does not know " + n for n in unknown] + [n + " is not on it" for n in gone]))

    # ---- what the launcher downloads
    def row(self, path, source, asset, region, was=None):
        to = self.out / asset
        to.write_bytes(source.read_bytes())
        s = sha256(to)
        if s != sha256(source) or (was and s != was):
            raise Refused("%s did not come out equal" % asset)
        return dict(path=path, bytes=to.stat().st_size, sha256=s, url=SITE % self.version + asset, **({"region": region} if region else {}))

    def update(self):
        rows, old = [], {f["path"]: f for f in self.old["files"]}
        for path in list(old) + [p for p in self.changed if p not in old]:
            if path in self.changed:
                rows.append(self.row(path, *self.changed[path]))
            else:
                asset = old[path]["url"].rsplit("/", 1)[1]
                rows.append(self.row(path, self.previous / asset, asset, old[path].get("region", ""), old[path]["sha256"]))
        more = dict(filesNoAvx2=[self.row(path, *f) for path, f in self.base.items()]) if self.base else {}
        notes = self.at(self.c["notes"]).read_text(encoding="utf-8").strip()
        (self.out / LIST).write_text(json.dumps(dict(version=self.version, notes=notes, files=rows, **more), ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")

    # ---- the packages: the last one's files, those that changed in their place
    def package(self, kind, top, inner, more):
        """top: the folder everything is in; inner: where the installation's files are in it; more: files of its own"""
        with zipfile.ZipFile(self.previous / ("MGSTT-%s-%s.zip" % (self.old["version"], kind))) as was:
            before, after = top % self.old["version"], top % self.version
            names = {n[len(before):]: n for n in was.namelist()}
            for i in was.infolist():
                if not i.is_dir():
                    self.looked.add(hashlib.sha256(was.read(i)).hexdigest())
            manifest = json.loads(was.read(names[inner + "manifest.json"]))
            rows = {f["path"]: f for f in manifest["files"]}
            blank = {k: "" for k in manifest["files"][0]}
            changed = {p: f for p, (f, _, _) in self.changed.items() if p != CONTENT or p in rows}      # (only the Windows launcher reads it)
            new = {inner + p: f.read_bytes() for p, f in changed.items()}
            new.update(more)
            for path, f in changed.items():
                rows[path] = {**rows.get(path, blank), "path": path, "sha256": sha256(f), "bytes": f.stat().st_size}
            manifest["files"] = sorted(rows.values(), key=lambda f: f["path"])
            to = self.out / ("MGSTT-%s-%s.zip" % (self.version, kind))
            with zipfile.ZipFile(to, "x") as z:
                for name in sorted(set(names) | set(new)):
                    data = compact(manifest) if name == inner + "manifest.json" else new[name] if name in new else was.read(names[name])
                    i = zipfile.ZipInfo(after + name, self.date)
                    i.compress_type, i.create_system, i.external_attr = zipfile.ZIP_DEFLATED, 0, 0
                    z.writestr(i, data, compresslevel=6)
        with zipfile.ZipFile(to) as z:
            for f in manifest["files"]:
                data = z.read(after + inner + f["path"])
                if len(data) != f["bytes"] or hashlib.sha256(data).hexdigest() != f["sha256"]:
                    raise Refused("%s in %s is not what its manifest says" % (f["path"], to.name))
        return to

    def finish(self, made):
        for name, source in self.c.get("also", {}).items():
            to, source = self.out / name.format(version=self.version), self.at(source)
            beside = Path(str(source) + ".json")
            says = json.loads(beside.read_text(encoding="utf-8")) if beside.is_file() else {}
            if (says.get("version"), says.get("commit")) != (self.version, git("rev-parse", "HEAD", root=self.root)):
                raise Refused("%s was not made from %s, or does not say so" % (source.name, self.commit))
            to.write_bytes(source.read_bytes())
            if sha256(to) != says["sha256"]:
                raise Refused("%s is not what platforms.py made" % to.name)
            made.append(to)
        found, n = forbidden.check(made, self.discs, self.looked)
        if found:
            raise Refused("; ".join("%s: %s" % x for x in found[:9]))
        files = sorted(p for p in self.out.iterdir())
        said = dict(version=self.version, commit=git("rev-parse", "HEAD", root=self.root), date=git("log", "-1", "--format=%cI", root=self.root), before=self.old["version"],
                    changed=sorted(self.changed), files={p.name: dict(bytes=p.stat().st_size, sha256=sha256(p)) for p in files}, **self.c.get("about", {}))
        build = self.out / ("MGSTT-%s-build.json" % self.version)
        build.write_text(json.dumps(said, ensure_ascii=False, indent=1) + "\n", encoding="utf-8", newline="\n")
        (self.out / "SHA256SUMS.txt").write_text("".join("%s  %s\n" % (sha256(p), p.name) for p in sorted(files + [build])), encoding="utf-8", newline="\n")
        return n

    def make(self):
        if self.out.exists():
            raise Refused("%s is there already" % self.out)
        self.gather()
        self.out.mkdir(parents=True)
        self.update()
        # (the pins are the installer's own, beside its payload: they are in no manifest, and nothing puts them in an installation)
        own = {"Instalar-MGSTT.exe": (self.at(self.c["launcher"]) / "Instalar-MGSTT.exe").read_bytes(), **{"payload/" + n: t.encode() for n, t in self.pins.items()}}
        made = [self.package("Instalador", "MGSTT-%s/", "payload/", own),
                self.package("RecompLauncher", "%.0s", "", {})]
        return self.finish(made)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    r = Release(sys.argv[1], sys.argv[2])
    try:
        n = r.make()
    except Refused as e:
        print("refused: %s" % e)
        return 1
    for p in sorted(r.out.iterdir()):
        print("%12d  %s" % (p.stat().st_size, p.name))
    print("%s from %s: %d files of its packages looked at, none that may not be published" % (r.version, r.commit, n))
    return 0


if __name__ == "__main__":
    sys.exit(main())
