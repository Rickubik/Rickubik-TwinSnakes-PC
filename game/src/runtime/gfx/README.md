# The picture and the menus

- The GX bridge: `gx_bridge.cpp` feeds the game's graphics commands to Aurora. Its parts: `gx_commands.cpp`,
  `gx_stream.cpp`, `gx_vertex.cpp`, `gx_textures.cpp`, `gx_efb_copies.cpp`, `gx_frames.cpp`; and what the port draws among
  them: `gx_menus.cpp`, `gx_menu_backgrounds.cpp`, `gx_night_sky.cpp`, `gx_ambient_occlusion.cpp`,
  `gx_scene_picture.cpp`, `world_paint.cpp`. `pass_draw.cpp` is how one of our own drawings goes into Aurora's pass.
- The settings menu (F1): `menu.cpp`, `menu_window.cpp`, `menu_draw.cpp`, `menu_rows.cpp`, `menu_input.cpp`,
  `menu_events.cpp`; a file for each page (`menu_page_game.cpp`, `menu_page_controls.cpp`, `menu_page_mods.cpp`,
  `menu_pages.cpp`, `menu_presets.cpp`, `menu_mods.cpp`, `menu_discs.cpp`, `menu_achievements.cpp`, `menu_content.cpp`,
  `menu_installer.cpp`, `menu_theater.cpp`, `menu_exit.cpp`). `lang.cpp` has the texts in eight languages.
- The game's own texts redrawn: `menu_letters.cpp`, `menu_labels.cpp`, `subtitles_hd.cpp`, `prompt_text.cpp`,
  `button_icons.cpp`, `strokes.h`.
- Over the picture: `codec_hud.cpp`, `detect_mark.cpp`, `wheel_draw.cpp`, `input_overlay.cpp`, `touch.cpp`.
- Whole screens: `loading_scene.cpp`, `intro4k.cpp`, `psx_title.cpp`, `psx_gameover.cpp`, `case_viewer.cpp`,
  `case_web.cpp`, `art_pack.cpp`; the VR Missions' ones are `vr_*.cpp`, drawn with `vr_canvas.h`.
- `tex_dump.cpp` and `png_file.cpp`: textures' names, decoded pictures and PNG files.
