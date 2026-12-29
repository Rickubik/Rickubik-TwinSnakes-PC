# What is known about each edition's program

- One folder per edition: `GGSEA4/` (USA), `GGSPA4/` (Europe), `GGSJA4/` (Japan) and `GGSJA4-KO/` (Japan with the Korean
  patch). In each, `symbols.txt` names addresses (the runtime asks for them by name, `gameSym`), `layout.txt` lists
  the linked module and `hooks.txt` the functions the runtime replaces and the calls placed around single instructions.
- `addresses.h`: the addresses the runtime uses that have no name of the game's, per edition.
- `vr_addresses.inc`: the same for the VR Missions.

No address of the game is written anywhere else (`tests/structure.py`, rule `loose_addresses`).
