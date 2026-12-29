#!/usr/bin/env python3
"""A release on GitHub, always a draft first (README.md).

  publish.py <folder> draft | check | publish <commit> | back <version>      [--api URL --token WORD, for the tests]

The key is the one git already has on this computer: it is never written anywhere. MGSTT-<version>-notes.md beside the
folder, or --notes FILE, is the page's text.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

REPOSITORY = "Rickubik/Rickubik-TwinSnakes-PC"


class Refused(Exception):
    pass


def git_token():
    r = subprocess.run(["git", "credential", "fill"], input="protocol=https\nhost=github.com\n\n", capture_output=True, text=True, timeout=60,
                       env=dict(os.environ, GCM_INTERACTIVE="never", GIT_TERMINAL_PROMPT="0"))
    k = [l[9:] for l in r.stdout.splitlines() if l.startswith("password=")]
    if not k:
        raise Refused("git has no access to GitHub kept on this computer")
    return k[0]


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(1 << 20):
            h.update(block)
    return "sha256:" + h.hexdigest()


class GitHub:
    def __init__(self, folder, api="https://api.github.com", uploads="https://uploads.github.com", token=None, repository=REPOSITORY):
        self.folder, self.api, self.uploads, self.token = Path(folder), api, uploads, token or git_token()
        self.base = "/repos/%s/releases" % repository
        sums = (self.folder / "SHA256SUMS.txt").read_text(encoding="utf-8")
        self.sums = {n: "sha256:" + s for s, n in (l.split() for l in sums.splitlines())}
        self.sums["SHA256SUMS.txt"] = digest(self.folder / "SHA256SUMS.txt")
        self.version = json.loads((self.folder / "mgstt-update.json").read_text(encoding="utf-8"))["version"]

    def ask(self, method, path, body=None, kind="application/json", length=None, host=None):
        head = {"Authorization": "Bearer " + self.token, "User-Agent": "generic-client", "Accept": "application/vnd.github+json"}
        if body is not None:
            head["Content-Type"] = kind
        if length is not None:
            head["Content-Length"] = str(length)
        try:
            with urllib.request.urlopen(urllib.request.Request((host or self.api) + path, body, head, method=method), timeout=900) as r:
                data = r.read()
        except urllib.error.HTTPError as e:
            raise Refused("%s %s: HTTP %d %s" % (method, path.split("?")[0], e.code, e.read()[:200].decode("utf-8", "replace")))
        return json.loads(data) if data else None

    def send(self, method, path, **values):
        return self.ask(method, path, json.dumps(values).encode())

    def release(self, version=None):
        tag = "v" + (version or self.version)
        return next((r for r in self.ask("GET", self.base + "?per_page=50") if r["tag_name"] == tag), None)

    def here(self):
        """the folder is what its own list says"""
        bad = [n for n in self.sums if not (self.folder / n).is_file() or digest(self.folder / n) != self.sums[n]]
        bad += sorted({p.name for p in self.folder.iterdir()} - set(self.sums))
        if bad:
            raise Refused("not as in SHA256SUMS.txt: " + ", ".join(bad))

    def check(self):
        """what differs between GitHub's files and the ones here"""
        self.here()
        r = self.release()
        if not r:
            raise Refused("v%s is not there" % self.version)
        there = {a["name"]: a for a in r["assets"]}
        bad = [n for n, s in self.sums.items() if n not in there or there[n]["state"] != "uploaded" or there[n].get("digest") != s
               or there[n]["size"] != (self.folder / n).stat().st_size]
        return r, sorted(bad) + sorted(set(there) - set(self.sums))

    def draft(self, notes):
        self.here()
        r = self.release() or self.send("POST", self.base, tag_name="v" + self.version, target_commitish="main", name="MGSTT " + self.version, body=notes, draft=True)
        if not r["draft"]:
            raise Refused("v%s is public already" % self.version)
        there = {a["name"]: a for a in r["assets"]}
        for name in sorted(self.sums):
            p = self.folder / name
            if name in there:
                if there[name]["state"] == "uploaded" and there[name].get("digest") == self.sums[name]:
                    continue
                self.ask("DELETE", "%s/assets/%d" % (self.base, there[name]["id"]))
            with open(p, "rb") as f:
                self.ask("POST", "%s/%d/assets?name=%s" % (self.base, r["id"], urllib.parse.quote(name)), f, "application/octet-stream", p.stat().st_size, self.uploads)
            print("sent", name, flush=True)

    def publish(self, commit, notes):
        if not re.fullmatch(r"[0-9a-f]{40}", commit):
            raise Refused("the whole commit is wanted, 40 letters")
        made = json.loads((self.folder / ("MGSTT-%s-build.json" % self.version)).read_text(encoding="utf-8"))["commit"]
        if made != commit:
            raise Refused("these files were made from %s" % made)
        r, bad = self.check()
        if bad:
            raise Refused("GitHub does not have what is here: " + ", ".join(bad))
        r = self.send("PATCH", "%s/%d" % (self.base, r["id"]), draft=False, make_latest="true", target_commitish=commit, body=notes)
        print("public:", r["html_url"])

    def back(self, version):
        """for those who have not updated yet, the version before is the latest again; this one is seen by nobody else"""
        before, this = self.release(version), self.release()
        if not before or before["draft"] or not this:
            raise Refused("v%s is not public" % version)
        self.send("PATCH", "%s/%d" % (self.base, before["id"]), make_latest="true")
        self.send("PATCH", "%s/%d" % (self.base, this["id"]), draft=True)
        print("the latest is v%s; v%s is a draft" % (version, self.version))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder", type=Path)
    ap.add_argument("step", choices=("draft", "check", "publish", "back"))
    ap.add_argument("what", nargs="?", default="")
    ap.add_argument("--notes", type=Path)
    ap.add_argument("--api")
    ap.add_argument("--token")
    o = ap.parse_args()
    try:
        g = GitHub(o.folder, *([o.api, o.api] if o.api else []), **({"token": o.token} if o.token else {}))
        notes = o.notes or o.folder.parent / ("MGSTT-%s-notes.md" % g.version)
        if o.step in ("draft", "publish") and not notes.is_file():
            raise Refused("no notes: %s" % notes)
        if o.step == "draft":
            g.draft(notes.read_text(encoding="utf-8"))
        elif o.step == "publish":
            g.publish(o.what, notes.read_text(encoding="utf-8"))
        elif o.step == "back":
            g.back(o.what)
        if o.step in ("draft", "check"):
            _, bad = g.check()
            if bad:
                raise Refused("they differ: " + ", ".join(bad))
            print("%d files on GitHub, all as here" % len(g.sums))
    except Refused as e:
        print("refused: %s" % e)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
