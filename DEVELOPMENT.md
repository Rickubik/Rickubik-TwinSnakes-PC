# Development

## Layout

- `game/src/recompiler`: finds the functions of `main.dol` and of the linked module without symbols and
  writes one C++ function per PowerPC function.
- `game/src/runtime`: the console's hardware (CPU state, memory, video, disc, controllers, memory card,
  audio DSP), the menus, mods and save states.
- `game/config/<edition>`: what the recompiler needs to know about each edition. `symbols.txt` names
  addresses (the runtime reads them through `gameSym`), `layout.txt` lists the linked module, and
  `hooks.txt` lists functions the runtime replaces and the runtime calls placed around single
  instructions (`inject before|after <address> <statement>`).
- `game/extern`: Aurora (with this project's renderer changes) and rcheevos, kept in the tree.
- `launcher/`: the launcher and the installer.

## Commits

- One focused change per commit, subject in English as a Conventional Commit: `type(scope): summary`,
  with `feat`, `fix`, `perf`, `refactor`, `docs`, `test`, `build`, `ci` or `chore`.
- A body when the reason is not obvious: what changed and why.

## Style

Format the code you change with `git clang-format` (C and C++: `game/.clang-format`; C#:
`launcher/.clang-format`). Editors read `.editorconfig`.

## Tests

`tests/run-launcher.ps1` builds the launcher and runs its tests; CI runs it on every push. The game is
checked by playing each edition: boot, menus, saves, both discs and cutscenes.

## Environment keys

The game reads its environment through one function, `rt::envGet` (`game/src/runtime/main.cpp`). A
player's install uses only the keys in `kPlayerKeys`, which the launcher passes:

| Key | What it does |
| --- | --- |
| `MGSTT_MODS_DIR`, `MGSTT_TEXMODS_DIR`, `MGSTT_TEXTURES_DIR` | the package's mod, texture mod and texture pack folders |
| `MGSTT_CASE3D_DIR` | the 3D game case's files |
| `MGSTT_WINDOW` | the window's size, e.g. `1280x720` |
| `MGSTT_SAVE_MENU*` | the save menu over the title's snakes |
| `MGSTT_LAUNCHER`, `MGSTT_BOOT_TO_TITLE`, `MGSTT_RELAUNCHED` | set by the game itself when it restarts |

Every other `MGSTT_` key is a test or diagnostic switch and is read only when `MGSTT_DEV=1` is set too, so
nothing left in a player's environment changes the game. Test runs set `MGSTT_DEV=1` with their own keys
(`tests/run-launcher.ps1` does).

## Private build inputs

Release packages read their resource archives with a key that is not part of this repository: pass the
folder holding `rkpak_key.inc` as `-DMGSTT_RKPAK_KEY_DIR`. Without it the game runs from loose files.
The launcher's artwork and sounds are not in the repository either: `launcher\build.ps1 -Art <folder>` embeds
them; without them the launcher uses its plain backdrop.

## What stays out of the repository

Disc images and anything extracted from them, generated code, saves and memory cards, keys and tokens, and
built binaries.
