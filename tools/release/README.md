# Making a release

A release is the one before it with what changed put in: its files are known by their SHA-256, and what nobody touched is
the same byte for byte. Only Python's own library is used.

```
python3 tools/release/platforms.py linux|android ...           on Linux: the .tar.gz and the AppImage, or the APK
python tools/release/pack.py <release.json> <new folder>      every other package, the update's files, SHA256SUMS.txt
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
| `base` | optional, `true`: also `<edition>/mgstt_<edition>_base.dll` (CMake with `MGSTT_ARCH` empty), which the launcher downloads on a processor without AVX2; it is in no package |
| `launcher` | `launcher/bin`, after `launcher/build.ps1` |
| `notes` | a text file: what the launcher says of the update |
| `content` | optional: the list itself that `game/content.json` names, as it is on the server: its checksum is taken, and each of its packs has to be one `content.cpp` knows |
| `files` | optional: `{"bin/x": {"from": "x", "asset": "x"}}`, other files of the installation, new or changed |
| `also` | optional: `{"MGSTT-{version}-Linux-x86_64.tar.gz": "<file>"}`, what `platforms.py` made, with the note it leaves beside each |
| `discs` | optional: what `forbidden.py --learn` wrote of the discs, kept out of the repository |

The game's content (mods, voices, textures) is on the project's server, and a version goes with one list of it: the one
`game/content.json` names, with its checksum. CMake puts it in the programs (Linux, Android and the RecompLauncher's fetch
their content themselves), and `pack.py` in the Windows installation (`Data\Config\content.json`, for the launcher) and beside the
installer's payload (`payload\dados-manifesto.txt` and `payload\dados-url.txt`, which are never installed). A program made for another list is refused.

`platforms.py` takes the last release's package too, and puts in it the programs of `<built>/<edition>` (CMake's build
folders) and any `<path in it>=<file>` it is given. The AppImage needs `squashfs-tools`; the APK needs `ANDROID_HOME`, a JDK
and the key (`MGSTT_KEYSTORE`, `MGSTT_KEYSTORE_PASSWORD`), and is refused when the last one was signed with another.

`tests/release/` makes one of each from made-up files, and publishes it to a server of its own.
