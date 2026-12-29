# Development

## Layout

| Folder | What it is | More |
| --- | --- | --- |
| `game/src/recompiler/` | finds the functions of `main.dol` and of the linked module without symbols, and writes one C++ function for each PowerPC function | [game/src](game/src/README.md) |
| `game/src/runtime/` | the console's hardware (CPU state, memory, video, disc, controllers, memory card, audio DSP), the menus, mods and save states | [game/src/runtime](game/src/runtime/README.md) |
| `game/config/` | every address of the game's: each edition's names, layout and hooks | [game/config](game/config/README.md) |
| `game/extern/` | Aurora and rcheevos, with every change to them and why | [game/extern](game/extern/README.md) |
| `launcher/` | the launcher and the installer | [launcher](launcher/README.md) |
| `tests/` | what is checked without a disc | [tests](tests/README.md) |

## Commits

- One focused change per commit, subject in English as a Conventional Commit: `type(scope): summary`,
  with `feat`, `fix`, `perf`, `refactor`, `docs`, `test`, `build`, `ci` or `chore`.
- A body when the reason is not obvious: what changed and why.

## Style

`python tests/format.py --fix` leaves every C, C++ and C# file as clang-format 22.1.8 does (`game/.clang-format`,
`launcher/.clang-format`, `tests/.clang-format`); CI fails for one that is not. Editors read `.editorconfig`.

## Tests

`python tests/run.py` runs everything that needs no disc; [tests/README.md](tests/README.md) has each test and the
other commands. CI (`.github/workflows/ci.yml`) runs the same commands on every push, on clean Linux and Windows
computers, and builds the four editions. The rest is checked by playing each edition: boot, menus, saves, both discs
and cutscenes.

## Building on Windows

Windows 10 or 11, 64-bit, with:

- Visual Studio Build Tools 2022 or newer, with the C++ workload (the Windows SDK, `cl`'s libraries, `rc`)
- LLVM (`clang-cl`, `lld-link`): 22 builds the releases, and CI's Linux uses 18
- CMake 3.25 or newer, Ninja and Git, and a connection: the build downloads its libraries, each one held to its SHA-256

In *x64 Native Tools Command Prompt for VS*, with your own dump of disc 1 (ISO, GCM, RVZ, WIA or GCZ):

```
cmake -S game -B build/GGSPA4 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl ^
  -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_LINKER=lld-link -DMGSTT_GAME_ID=GGSPA4 -DMGSTT_CONFIG_NAME=GGSPA4 -DMGSTT_DOL=<disc 1>
cmake --build build/GGSPA4
powershell -File launcher/build.ps1
```

| Edition | `MGSTT_GAME_ID` | `MGSTT_CONFIG_NAME` | Also needs |
| --- | --- | --- | --- |
| USA | GGSEA4 | GGSEA4 | |
| Europe | GGSPA4 | GGSPA4 | |
| Japan | GGSJA4 | GGSJA4 | |
| Korean patch | GGSJA4 | GGSJA4-KO | the patched Japanese disc |

The result is `mgstt_<edition>.dll`, which `MGSTT.exe` (built with the USA edition) loads. Building the recompiled game
takes memory: `-DMGSTT_GEN_JOBS=3` keeps it to three of the large files at a time. Without a disc,
`python tests/program.py <folder> --edition GGSPA4` builds and links everything around a stand-in program, as CI does.

## Releases

`tools/release/` makes every package of a release from the last one and what changed, refuses what may not be published
and sends it to GitHub as a draft first: `tools/release/README.md`.

## Environment keys

The game reads its environment through one gate, `game/src/common/environment.h`. A player's install uses only the
keys in `kPlayerKeys`, which the launcher passes:

| Key | What it does |
| --- | --- |
| `MGSTT_MODS_DIR`, `MGSTT_TEXMODS_DIR`, `MGSTT_TEXTURES_DIR` | the package's mod, texture mod and texture pack folders |
| `MGSTT_CASE3D_DIR` | the 3D game case's files |
| `MGSTT_WINDOW` | the window's size, e.g. `1280x720` |
| `MGSTT_SAVE_MENU*` | the save menu over the title's snakes |
| `MGSTT_LAUNCHER`, `MGSTT_BOOT_TO_TITLE`, `MGSTT_RELAUNCHED`, `MGSTT_UPDATED_FROM` | set by the game itself when it restarts |
| `MGSTT_BASE_DIR` | Android: where the start screen unpacked the game's files |
| `MGSTT_NO_DESKTOP_ENTRY` | Linux: `1`, no menu entry for the AppImage |

Every other `MGSTT_` key is a test or diagnostic switch and is read only when `MGSTT_DEV=1` is set too, so
nothing left in a player's environment changes the game. All of the launcher's are such switches
(`launcher/src/Env.cs`). Test runs set `MGSTT_DEV=1` with their own keys (`tests/run-launcher.ps1` does).

Useful ones for a test run: `MGSTT_SET` (`key=value;...`, settings for this run only), `MGSTT_INPUT_FILE` (a
file whose new lines are controller input) and `MGSTT_PICTURE` (a file that receives the picture on
display, menus included, each time `<file>.ask` appears). The log has a performance line every 30 seconds.

## Processors without AVX2

Each edition's module is built for processors with AVX2, FMA, BMI2 and MOVBE. Configured with an empty
`MGSTT_ARCH`, the build makes `mgstt_<edition>_base.dll`, for any x86-64 processor, which `MGSTT.exe` loads
where those instructions are missing. `MGSTT_CPU_BASE=1` (with `MGSTT_DEV=1`) loads it on any processor.

## Linux

The game also builds on x86-64 Linux with clang, and is still being tested there: no release has it yet. On
Ubuntu 24.04 the packages are `clang lld cmake ninja-build pkg-config zlib1g-dev libpng-dev libfreetype-dev`,
the X11, Wayland and sound development packages SDL asks for, and a Vulkan driver.

```
cmake -S game -B build/GGSEA4 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ -DMGSTT_GAME_ID=GGSEA4 -DMGSTT_CONFIG_NAME=GGSEA4 -DMGSTT_DOL=<disc 1>
cmake --build build/GGSEA4
```

Each edition is a program of its own, `mgstt_<edition>`, at a fixed address, as save states need. `MGSTT`, built
with the USA edition, reads the discs given to it and goes on as the right one:
`MGSTT --play --disc <disc 1> --disc2 <disc 2>`. What differs between the systems is in `runtime/os.h`,
`runtime/platform_linux.cpp` and under `_WIN32` where a file talks to the system itself. Without `--play` the game's
own launcher opens first (the settings, the discs and the extra content). Not there yet: the remade opening movies
(the disc's own play).
`MGSTT_SOFTWARE_GPU=1` (with `MGSTT_DEV=1`) accepts a Vulkan driver that draws on the processor, for tests on a
computer without a graphics card.

`-DMGSTT_SANITIZE=ON` puts AddressSanitizer and UndefinedBehaviorSanitizer in the runtime and in Aurora (not in the generated
code, which only goes through the game's own memory). It is slow and meant to be played by a test; what they see goes to the
error output.

64-bit ARM builds the same way, with a toolchain file for `aarch64-linux-gnu` and, when building on x86-64,
`CMAKE_CROSSCOMPILING_EMULATOR` set to QEMU (the recompiler runs during the build).

On a Steam Deck the game asks SteamOS for the CPU's full speed while it runs (`steamosctl`; the setting
`full_cpu_speed`) and gives the governor it found back when it ends, after a crash too.

## Extra content (Linux, Android)

Where there is no Windows installer, the launcher's GAME page has **Extra content**: the same packs from the same
server as the installer (`dados-2.1.11-vr24-rc1-full.json`, held to its SHA-256), chosen one by one, downloaded with resume, checked by SHA-256 and placed in
the user folder. The language mods are made from the player's own disc files and the server's patches (VCDIFF).
The readers are the game's own: `runtime/content/` (xz with LZMA2, zstd, VCDIFF, the packs' stream). The page opens
by itself on the first start. `MGSTT_CONTENT_TEST=<item>[,<item>]` (with `MGSTT_DEV=1`) installs those by itself and
quits: `textures`, `mods`, `audio`, `faces`, `art`.

## Android

Android 11 or newer on 64-bit ARM, with Vulkan 1.1. The game stays C++: `game/platforms/android` holds only the
system's own part in Java (the start screen, where the discs are picked, and SDL's activity). Each edition is a
library, `libmgstt_<edition>.so`, loaded by `libmgstt_start.so` at a fixed address, as save states need. Build with
the Android NDK's CMake toolchain (`-DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30`), pointing
`MGSTT_RECOMPILER` at a recompiler built for the computer that builds; the targets are `mgstt_runtime` and
`mgstt_start`.

## Private build inputs

Release packages read their resource archives with a key that is not part of this repository: pass the
folder holding `rkpak_key.inc` as `-DMGSTT_RKPAK_KEY_DIR`. Without it the game runs from loose files.
The launcher's artwork and sounds are not in the repository either: `launcher\build.ps1 -Art <folder>` embeds
them; without them the launcher uses its plain backdrop.

## What stays out of the repository

Disc images and anything extracted from them, generated code, saves and memory cards, keys and tokens, and
built binaries.
