# The runtime

What the recompiled code runs on, and what the port adds. A file's first line says what it is.

- `hw/`: the console's devices. `gfx/`: the picture and the menus. `vr/`: the VR Missions. `content/`: the extra content
  the game installs by itself. Each has its own README.

| Subject | Files |
| --- | --- |
| Starting and ending | `main.cpp`, `main_discs.cpp`, `main_report.cpp`, `update.cpp`, `platform_linux.cpp` |
| The processor | `cpu.cpp`, `cpu_math.cpp`, `interp.cpp`, `code_patch.cpp`, `sjlj.cpp`, `cpu_check.cpp`, `cpu_speed.cpp` |
| Memory, threads, time | `memory.cpp`, `vm.cpp`, `threads.cpp`, `events.cpp`, `savestate.cpp` |
| Hooks into the game (`hle_*`) | `hle_game.cpp`, `hle_controls.cpp`, `hle_hud_text.cpp`, `hle_options.cpp`, `hle_memory_card.cpp`, `hle_card_ten.cpp`, `hle_title_camera.cpp`, `hle_os.cpp`, `camera_style.cpp`, `cover.cpp`, `posture.cpp`, `guards.cpp`, `camera_cones.cpp`, `weapon_wheel.cpp`, `codec_lines.cpp`, `codec_answer.cpp`, `realtime_codec.cpp`, `pal_timing.cpp`, `cut60_route.cpp` |
| Sound | `audio.cpp`, `audio_source.cpp`, `effect_sound.cpp`, `voice_pack.cpp`, `scene_sound.cpp` |
| Cutscenes | `cut_trim.cpp`, `scene_remake.cpp`, `scene_list.cpp`, `scene_library.cpp` |
| Mods and files of the disc | `file_mods.cpp`, `file_mods_build.cpp`, `file_mods_read.cpp`, `mods.cpp`, `characters.cpp`, `stage_pack.cpp`, `pack_table.cpp`, `codes.cpp` |
| Saves | `card_image.cpp`, `save_sync.cpp`, `dev_saves.cpp`, `dolphin_import.cpp` |
| Settings | `settings.cpp`, `settings_table.cpp` |
| Controls | `input.cpp`, `input_poll.cpp`, `input_pad.cpp`, `input_keyboard.cpp`, `gyro.cpp`, `hotkeys.cpp` |
| Achievements and the network | `achievements.cpp`, `achievements_vr.cpp`, `ra_web_login.cpp`, `http.cpp`, `discord_presence.cpp` |
| The log | `log_writer.cpp`, `sysinfo.cpp`, `stage_area.cpp`, `profiler.cpp` |

`runtime.h` is what all of them share; `*_internal.h` is what the parts of one subject share. Tables of data end in .inc.
