# Tests without the game

Everything here runs without a disc. One command, on Windows or Linux:

```
python tests/run.py                 every test (python tests/run.py settings wheel-core: only those)
python tests/run.py --sanitize      the C++ ones with AddressSanitizer and UndefinedBehaviorSanitizer
python tests/run.py --mutants       a defect put into the code, one at a time (mutants.json): its test must fail
python tests/structure.py           the source's shape: long files and functions, fixed paths, loose addresses, copies,
                                    connections opened outside the files known for it, third-party pieces not in the list
python tests/format.py [--fix]      C, C++ and C# as clang-format leaves them
python tests/tidy.py <build folder>  clang-tidy over the game's own C++, with the rules of .clang-tidy
python tests/program.py <folder> --edition GGSPA4      the whole program, linked, without a disc and without a warning
```

They need Python 3.9 or newer and clang++; the launcher's need Windows with Visual Studio Build Tools. A test that cannot
run where it is says so: it never counts as passed. The two of the shaders draw with Dawn on Windows' software adapter:
set `MGSTT_DAWN` to the folder of the Dawn package the game's build downloaded, or to the one `tests/dawn.py` downloads
and prints. On Linux the tests of damaged files want zlib, zstd and xxhash (`zlib1g-dev libzstd-dev libxxhash-dev`).

| Test | What it checks |
| --- | --- |
| `instructions/` | every instruction form the game uses, recompiled and interpreted from the same state: same result |
| `gen-diff/` | the report of what changed in the recompiler's output (`game/tools/gen_diff.py`) |
| `recompiler/` | which registers a function hands over, against handing every one over, on random functions |
| `settings/` | every key of `settings.ini`: written, read back, and an invalid value left at its default |
| `save-sync/` | the memory card kept the same on two computers through a folder |
| `damaged/` | discs in every format, memory cards, save states, content packs, patches, tables: whole, cut in every place, with bytes changed |
| `environment/`, `launcher-environment/` | no test's key in the environment counts without `MGSTT_DEV=1` |
| `characters/` | the playable characters' packs; given discs, their own `stage.dat` too |
| `camera-frame/`, `camera-native/`, `crawl-camera/` | the free camera's geometry, and when the game's own has the picture |
| `screen-area/` | a phone's screen: how much larger the menus are on it, and every on-screen control whole, off the camera's hole and large enough for a finger, on 9 screens |
| `codec-state/` | where a Codec call is, one state at a time, who the controllers answer to in each and what may follow what |
| `crouch-walls/` | where a crouched Snake may go: against a wall, a crate off the floor and the corners of both, from every side, and always out again |
| `codec-ring/` | a call the Codec gets: when Select answers it, when it is answered for the player, and never twice |
| `dpad-keys/`, `stick-clicks/`, `posture-button/`, `wheel-core/`, `tap-or-hold/` | what a press comes to: the directions, L3 and R3 in a Codec call, crouching, the weapon wheel, a tap on its button |
| `dub-cuts/` | which cutscenes of the Spanish dub are read from the disc, and that a read across their ends takes each byte from the right one |
| `effect-sound/` | whose sound an effect gets, by the switches; an old pack's cries of other characters refused |
| `scene-versions/` | the names of a cutscene's versions and what each one stands for in the settings and in the packs |
| `extra-content/` | the game's own EXTRA CONTENT page, with a server made here: new, updated by what changed alone, damaged, removed (`extra-content/SDL3/`: the three of its headers it asks for) |
| `webview-calls/` | Windows: each function of the browser of the 3D box, called by its place in the table, as the browser itself does |
| `guest-math/`, `vertex-indices/` | the game's matrix sums and the largest index of a draw done many numbers at a time, against doing them one by one |
| `scene-end/` | when the 3D scene of a picture is complete, so that its shadows never fall over the HUD |
| `handheld/` | which computers are handheld ones, by what their maker wrote in them |
| `field-marks/` | the cones, the throw guide and the claymores' areas: how strong at each opacity, the five colours, and which claymores are Snake's; how much higher an item is shown, under what is over it, and its glow |
| `own-view/` | when the stick, the mouse and the gyro look around through Snake's eyes: on his feet, and crawling under something only with the view's button held |
| `palette-range/` | the entries of its palette a texture uses, part of its name in a texture pack: as one entry at a time has them |
| `tape-look/` | the mission briefing's tape: which draws are its lines, its bands and its bars, and that the picture, the time, the words and a fade are not |
| `throw-path/` | how a thrown grenade goes, for the guide that draws it |
| `vr-awards/` | the VR Missions' own achievements: rules, words and pictures |
| `framegen/`, `upscaler/` | the presentation's shaders: generated pictures, FSR 1, HDR |
| `recomplauncher/` | `recomplauncher.json` against its schema and the game's settings |
| `release/` | the packages of a release: the same twice, what is refused in them, and their way to GitHub as a draft first |
| `launcher-update/`, `launcher-packs/`, `launcher-content/` | downloads over a bad connection: cut, resumed, spoiled, refused; an update ended while its files changed places |
| `launcher-install/` | an install that cannot go on: no room, a full disk halfway, no permission, a file in use or damaged; nothing is left and the older version and the saves stay as they were |
| `launcher-decoders/` | the disc formats' decoders against the reference programs |
| `launcher-disc-content/`, `launcher-security/` | which discs are known, which packages are refused |
| `launcher-fandub/`, `launcher-spanish-voices/`, `launcher-save-import/` | what each importer refuses, and that a refusal changes nothing |
| `launcher-language/`, `launcher-windows/` | every text in the eight languages; every page drawn off the screen, with none cut or left in Portuguese |
| `launcher-report/` | the problem report: what goes in it, and that nothing personal does |

`common/` is what more than one test uses. `launcher-twice.ps1` builds the launcher in two folders: the same file.

A new test goes in a folder of its own, with a line above and one in `run.py`, and at least one defect in `mutants.json`.
