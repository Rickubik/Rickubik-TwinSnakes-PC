# The VR Missions

The PlayStation game's "VR Missions" inside The Twin Snakes. `vr.h` says what the rest of the runtime calls.

- `vr_core.cpp`: a mission's course. `vr_data.cpp`: what each one is made of ("missions.txt", made from the player's own
  disc). `vr_script.cpp`: the special missions' programs. `vr_stage.cpp`: the packs the game loads.
- In the room: `vr_targets.cpp`, `vr_things.cpp`, `vr_giant.cpp`, `vr_burst.cpp`, `vr_air.cpp`, `vr_smoke.cpp`,
  `vr_show.cpp`.
- Who plays: `vr_people.cpp`, `vr_powers.cpp`, `vr_player.h`.
- Screens and progress: `vr_menu.cpp`, `vr_select.cpp`, `vr_progress.cpp`, `vr_records.cpp`, `vr_awards.h`.
- Sound: `vr_music.cpp`, `vr_sound.cpp`. `vr_changes.cpp`: what a version changes in the published content.
- `vr_guest.h`: the game's memory and functions. `vr_lab.cpp`: test runs only (`MGSTT_DEV=1`, `MGSTT_VR_LAB=1`).
