# Launcher and installer

One C# source, two names: `MGSTT.exe` (the launcher) and `Instalar-MGSTT.exe` (the installer). .NET Framework 4.8, part of
Windows 10 and 11.

- `build.ps1` builds both into `bin`, with Visual Studio Build Tools (Roslyn). Same source, same file, in any folder.
  The artwork is not in the repository: `build.ps1 -Art <folder>` puts it in; without it the backdrop is plain.
- `build.ps1 -Tests` builds a copy, into `bin-tests`, that accepts the tests' local server. Never for a release.
- `src/`: the source: [src/README.md](src/README.md). `res/`: the icon.
- Tests: `../tests/run-launcher.ps1`.

Every problem the player can meet has an error code (`src/Err.cs`, [docs/ERRORS.md](../docs/ERRORS.md)), and everything
downloaded is checked by SHA-256. No package has profiles, discs, saves or keys in it.
