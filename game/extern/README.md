# Third-party code kept in the tree

| Folder | From | Version | Changed here |
| --- | --- | --- | --- |
| `aurora/` | [encounter/aurora](https://github.com/encounter/aurora), MIT | commit 377ed36c3c83 (4 November 2026) | yes, below |
| `rcheevos/` | [RetroAchievements/rcheevos](https://github.com/RetroAchievements/rcheevos), MIT | 12.5.0 | no: the files are the release's |

`bases.json` has the git id of every file as it is in those versions. `python tests/structure.py` compares: a file that
is not the original and has no line below fails, and so does a line for a file that is the original. Whatever else the
build uses (Dawn, SDL, ImGui...) is downloaded, at the versions in `aurora/cmake/AuroraDependencyVersions.cmake`.

## What is changed in Aurora, and why

Aurora runs games ported to its own API. This one keeps the game's own GX code, so its renderer is given whatever the
GameCube's was, and the port adds to it. In the code, `(our fork)` and `(project integration)` mark most of these.

### What the hardware does and the game relies on

| Change | Why | Files, in `aurora/` |
| --- | --- | --- |
| Normals without a binormal and tangent use the last ones sent; an identity position matrix; a missing texture coordinate; the number of texgens is checked; indirect coordinates without a texture | the game's lit and embossed surfaces came out wrong, or the shader did not compile | `lib/gx/shader.cpp`, `lib/gx/shader_info.cpp`, `lib/gx/gx.hpp` |
| Z freeze, cull all, the logic operations as blends, decals' depth, the viewport's depth range, lines' texture offset | states Aurora left out: shadows, marks on the floor and masks need them | `lib/gx/gx.cpp`, `lib/gx/regs.cpp` |
| Incomplete primitives and quads of three vertices are drawn as far as they go | the game sends them; the hardware does not stop | `lib/gx/command_processor.cpp` |
| The display copy is composed: several copies make one picture, each at its own address and scale; the picture stays from one frame to the next | the credits, the cutscenes' anti-aliased format and the underwater shots lost parts of the picture | `lib/dolphin/gx/GXFrameBuffer.cpp`, `lib/gfx/encoding.cpp`, `lib/gfx/frame_packet.hpp`, `lib/gfx/recording.cpp`, `lib/gfx/recording.hpp` |
| A copy into part of an earlier copy's texture keeps the rest; its edge is rounded as the pixels are drawn | the stealth camouflage was black from the neck down | `lib/gfx/tex_copy_conv.cpp`, `lib/gfx/tex_copy_conv.hpp` |
| Depth copies from a multisampled picture | MSAA with the game's depth effects | `lib/gfx/tex_copy_conv.cpp`, `lib/gfx/tex_copy_conv.hpp` |
| More room in a frame's buffers, and a draw that does not fit is dropped | a change of mode puts three of the game's frames in one: it was a fatal error | `lib/gfx/resources.hpp`, `lib/internal.hpp` |

### Wide screens

| Change | Why | Files, in `aurora/` |
| --- | --- | --- |
| The 3D view widened to the window's shape, 2D kept at its own; the HUD, its windows, gauges and marks go to the edges; pictures, letterboxes, the scope and the radar keep theirs | the game draws for 4:3 only, and tells none of these apart | `lib/gx/command_processor.cpp`, `lib/gx/fifo.cpp`, `lib/gx/fifo.hpp`, `include/dolphin/gx/GXAurora.h`, `lib/dolphin/gx/GXAurora.cpp` |
| A display aspect that is the game's, fixed, or the window's | the setting for it | `lib/gfx/efb.cpp`, `lib/gfx/efb.hpp`, `lib/window.cpp`, `lib/window.hpp` |

### Speed

| Change | Why | Files, in `aurora/` |
| --- | --- | --- |
| Pipelines built by several workers, without the parts of the key that change nothing; one shader for any state (ubershader) until a pipeline is ready | the picture stopped, or parts of it were missing, at everything seen for the first time | `lib/gfx/pipeline_cache.cpp`, `lib/gfx/pipeline_cache.hpp`, `lib/gx/pipeline.cpp`, `lib/gx/uber.cpp`, `lib/gx/uber.hpp`, `lib/gx/wgsl_helpers.hpp`, `cmake/aurora_gx.cmake`, `include/aurora/gfx.h` |
| Bind groups are made on the render worker only | Dawn's table of samplers has no lock: the program could fail at the title | `lib/gfx/resource_cache.cpp`, `lib/gfx/resource_cache.hpp` |
| What a controller is stays known while it is connected | asking SDL each time waited for its lock, up to hundreds of milliseconds | `lib/input/profiles.cpp` |

### Texture packs

| Change | Why | Files, in `aurora/` |
| --- | --- | --- |
| Textures read ahead into memory, or at once when asked; a floor of priority; mip levels made for packs without them; anisotropy; solid 8x8 textures never replaced | Dolphin's packs: no blurred first sight, a key that hides the pack, no shimmer at a distance | `include/aurora/texture.hpp`, `lib/gfx/texture_replacement.cpp`, `lib/gfx/texture.cpp`, `lib/gfx/texture.hpp`, `lib/gx/texture.cpp`, `lib/gx/texture.hpp`, `lib/gfx/dds_io.cpp` |

### The picture on its way to the display

| Change | Why | Files, in `aurora/` |
| --- | --- | --- |
| Colour correction and gamma of the console's displays | the setting for it | `lib/webgpu/gpu.cpp`, `lib/webgpu/gpu.hpp` |
| FSR 1, generated pictures, HDR, and the last picture dissolved into the next | the settings for them; the save list's flash | `lib/webgpu/fsr1.hpp`, `lib/webgpu/framegen.cpp`, `lib/webgpu/framegen.hpp`, `lib/webgpu/hdr.cpp`, `lib/webgpu/hdr.hpp`, `lib/webgpu/dissolve.cpp`, `lib/webgpu/dissolve.hpp`, `include/aurora/dissolve.h`, `include/aurora/aurora.h`, `lib/aurora.cpp`, `cmake/aurora_core.cmake` |
| The port says when a picture is shown, and may leave one out | an even pace, and the 30 a second mode | `lib/gfx/frame.cpp`, `lib/gfx/present_target.cpp`, `lib/gfx/present_target.hpp` |
| The time of each pass by the graphics card's own clock, told to the port when it asks | where the time goes on a slower card, without a profiler attached | `include/aurora/gfx.h`, `lib/gfx/encoding.cpp`, `lib/webgpu/gpu.cpp`, `lib/webgpu/gpu_prof.cpp`, `lib/webgpu/gpu_prof.hpp` |
| The picture sent to the display can be written to a file | tests that read what the player sees, with no window in front | `lib/gfx/present_picture.cpp`, `lib/gfx/present_picture.hpp` |
| ImGui's textures can be updated in place, and drawn added or screened | the port's menus are animated | `include/aurora/imgui.h`, `lib/imgui.cpp` |
| The copies of ImGui's lists are freed by ImGui, and an empty one is not copied | they came from `malloc` and went to `delete` (AddressSanitizer); a `memcpy` of nothing from nowhere (UndefinedBehaviorSanitizer) | `lib/imgui.cpp` |

### Systems

| Change | Why | Files, in `aurora/` |
| --- | --- | --- |
| A software adapter is recognised and refused unless asked for | without a driver the game started at one picture a second | `lib/aurora.cpp`, `lib/webgpu/gpu.cpp` |
| Missing vibration or motion sensors are a warning | they stopped the program on some systems | `lib/gamepad.cpp` |
| The game may read the keyboard itself | the port's own keyboard layouts | `include/aurora/pad.hpp` |
| Relative paths made whole on Android | SDL looks for them inside the app | `lib/io.cpp`, `lib/io.hpp`, `lib/dolphin/dvd/dvd.cpp`, `lib/rmlui/FileInterface_SDL.cpp`, `lib/imgui_config.cpp` |

### The build

| Change | Why | Files, in `aurora/` |
| --- | --- | --- |
| Every library downloaded is held to its SHA-256; without one the build stops | Dawn and SDL come built, and four of the downloads were taken as they came | `cmake/AuroraDependencyVersions.cmake`, `cmake/AuroraDawnProvider.cmake`, `cmake/AuroraSDL3Provider.cmake`, `extern/CMakeLists.txt` |

`README.md` and a comment in `lib/system_info.cpp` changed too: what they pointed to is not in this tree.
