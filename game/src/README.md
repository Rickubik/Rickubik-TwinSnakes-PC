# The port's code

- `recompiler/`: `mgsrecomp`, which turns the player's `main.dol` and the linked module into C++. `analysis.cpp` finds
  the functions, `ppc.cpp` reads instructions, `emit.cpp` writes C++, `regflow.cpp` works out which registers a function
  hands over, `main.cpp` runs it all.
- `runtime/`: the console, the menus and everything the port adds: [runtime/README.md](runtime/README.md).
- `common/`: what the recompiler, the runtime and the programs that start them share: disc images (`disc_image.cpp`),
  which edition a disc is (`edition.h`), linking a module (`rel_link.h`), what the processor lacks (`cpu_level.h`), and
  `disc_compare.cpp`, a small program that compares two discs.
- `unified/`: `MGSTT.exe`, one program for every edition (`host.cpp`; `host_linux.cpp` on Linux), and the entry point of
  each edition's module (`module_entry.cpp`).
- `stub/`: the small Windows programs that start the game or the installer from the package's folder.
- `android/`: the game as an Android library: its entry point and what it asks of the system.
