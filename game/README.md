# The game

- `CMakeLists.txt` builds one edition at a time; `VERSION` is the release's number, the launcher's too.
- `config/`: what the recompiler and the runtime know about each edition's program (addresses, hooks). Every game
  address of the port is here: [config/README.md](config/README.md).
- `src/`: the port's own code: [src/README.md](src/README.md).
- `platforms/`: what a system asks for besides the program. Only Android needs something.
- `platforms/android/`: the system's own part of the Android app, in Java: the start screen where the discs are picked
  and SDL's activity, with their texts in each language. The game itself stays C++.
- `res/`: the Windows program's icon, manifest and version information.
- `tools/`: `build_info.cmake` writes the commit into the program at every build, `gen_diff.py` tells what changed in the recompiler's
  output, `third_party.py` writes `docs/THIRD-PARTY.md` (each piece's version, license and SHA-256), `third_party_notices.py` the
  licences' file of a package, `vr_changes.py` what a version changes in the published VR content. `tools/licenses/`
  has the licences that do not come with their source.
- `extern/`: third-party code kept in the tree, with this project's changes: [extern/README.md](extern/README.md).
