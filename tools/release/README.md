# Making a release

A release is the one before it with what changed put in: its files are known by their SHA-256, and what nobody touched is
the same byte for byte. Only Python's own library is used.

```
python tools/release/pack.py <release.json> <new folder>      every package, the update's files, SHA256SUMS.txt
python tools/release/forbidden.py <package or folder>...      what may never be published: the game's files, saves, keys
python tools/release/publish.py <folder> draft                on GitHub, seen only by who runs the project
python tools/release/publish.py <folder> check                every file there against the ones here
python tools/release/publish.py <folder> publish <commit>     public, after the same check
python tools/release/publish.py <folder> back <version>       the version before is the latest again, this one a draft
```

`pack.py` refuses a program that does not name the commit the source is at, a source with changes not committed, and
anything `forbidden.py` finds. The same input gives the same packages.

What `<release.json>` has (its paths are looked for from its own folder):

| Key | What it is |
| --- | --- |
| `previous` | the folder with the last release's files and their checksums |
| `windows` | `host/MGSTT.exe` and `<edition>/mgstt_<edition>.dll` |
| `launcher` | `launcher/bin`, after `launcher/build.ps1` |
| `notes` | a text file: what the launcher says of the update |
| `files` | optional: `{"bin/x": {"from": "x", "asset": "x"}}`, other files of the installation, new or changed |
| `also` | optional: `{"MGSTT-{version}-Linux-x86_64.tar.gz": "<file>"}`, packages made elsewhere |
| `discs` | optional: what `forbidden.py --learn` wrote of the discs, kept out of the repository |

`tests/release/` makes one of each from made-up files, and publishes it to a server of its own.
