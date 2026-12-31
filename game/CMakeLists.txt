cmake_minimum_required(VERSION 3.25)
project(MGSTT LANGUAGES C CXX)
if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(MGSTT_DEFS _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
set(MGSTT_UNIFIED_BUILD ON CACHE BOOL "Universal host and region modules" FORCE)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR (WIN32 AND NOT MSVC))
    message(FATAL_ERROR "MGSTT builds for 64-bit Windows (clang-cl) and Linux (clang)")
endif()
if(NOT WIN32 AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "The recompiled code needs clang: -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++")
endif()
# Linux: programs at a fixed address, as on Windows (save states keep return addresses, savestate.h)
if(ANDROID)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)  # (a library there: android/start.cpp gives it its address)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fexperimental-library>)  # (std::jthread in its C++ library)
    add_link_options(-fexperimental-library)
elseif(NOT WIN32)
    set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
    add_compile_options(-fno-pie)
    add_link_options(-no-pie)
endif()
# The same program from the same source, whatever folder it is built in: no path of this computer's goes into it (a piece
# given by its folder, FETCHCONTENT_SOURCE_DIR_<NAME>, is named as the downloaded one)
set(maps "${CMAKE_SOURCE_DIR}=." "${CMAKE_BINARY_DIR}=build")
get_cmake_property(given CACHE_VARIABLES)
list(FILTER given INCLUDE REGEX "^FETCHCONTENT_SOURCE_DIR_.")
foreach(name ${given})
    if(${name})
        string(REPLACE "FETCHCONTENT_SOURCE_DIR_" "" piece ${name})
        string(TOLOWER ${piece} piece)
        list(APPEND maps "${${name}}=build/_deps/${piece}-src")
    endif()
endforeach()
foreach(map ${maps})
    if(MSVC)
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/clang:-ffile-prefix-map=${map}>")
    else()
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-ffile-prefix-map=${map}>")
    endif()
endforeach()
# (Windows) no class carries its name: that of one in a nameless namespace has a sum of its file's whole path in it. Nothing
# here asks for a class's name or kind as it runs. The second is for std::function, which keeps the name of what it was given;
# it changes std::function itself, so everything of C++ linked in has to be built with it (Dawn is a DLL, spoken to in C).
if(MSVC)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/GR->")
    add_compile_definitions("$<$<COMPILE_LANGUAGE:CXX>:_HAS_STATIC_RTTI=0>")
endif()
# (Linux) the whole program watched for reads and writes out of place and for what C++ leaves undefined, except the
# generated code, which only goes through the game's own memory: slow, to be played by a test
option(MGSTT_SANITIZE "AddressSanitizer and UndefinedBehaviorSanitizer in the runtime and in Aurora" OFF)
if(MGSTT_SANITIZE)
    add_compile_options(-g1 -fno-omit-frame-pointer -fsanitize=address,undefined)
    add_link_options(-fsanitize=address,undefined)
endif()
# CMake's RelWithDebInfo for MSVC-style compilers inlines only functions marked inline (/Ob1):
# the bridge's small helpers (vertexSize, isPalette, cmdLength, ...) and Aurora's stayed calls
# on paths taken for every draw. Full inlining, as in Release.
string(REPLACE "/Ob1" "/Ob2" CMAKE_C_FLAGS_RELWITHDEBINFO "${CMAKE_C_FLAGS_RELWITHDEBINFO}")
string(REPLACE "/Ob1" "/Ob2" CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")

# --- Aurora (renderer, window, input): extern/aurora, MIT ---------------------------------
# The game's own SDK code runs recompiled, so only Aurora's renderer and platform layer are
# used: no DVD (we read the disc), no THP, no memory card (EXI is ours).
set(AURORA_ENABLE_DVD OFF CACHE BOOL "" FORCE)
set(AURORA_ENABLE_THP OFF CACHE BOOL "" FORCE)
set(AURORA_ENABLE_CARD OFF CACHE BOOL "" FORCE)
set(AURORA_ENABLE_RMLUI OFF CACHE BOOL "" FORCE)
set(AURORA_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(AURORA_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/aurora EXCLUDE_FROM_ALL SYSTEM)  # (SYSTEM: its headers are not ours to warn about)

# The game's own main.dol, or the user's disc image (ISO/GCM/RVZ/WIA) it is read from; never
# committed. Defaults to the first that exists of the usual places.
set(MGSTT_GAME_ID "GGSEA4" CACHE STRING "the disc the game is recompiled from: GGSEA4 (USA), GGSJA4 (Japan; also the Korean patch), GGSPA4 (Europe); config/<ID> holds its layout, hooks and symbols")
set(_mgstt_dol_default "${CMAKE_SOURCE_DIR}/orig/GGSEA4/sys/main.dol")
foreach(_c orig/GGSEA4/sys/main.dol orig/GGSEA4.iso orig/GGSEA4.rvz)
    if(EXISTS "${CMAKE_SOURCE_DIR}/${_c}")
        set(_mgstt_dol_default "${CMAKE_SOURCE_DIR}/${_c}")
        break()
    endif()
endforeach()
set(MGSTT_DOL "${_mgstt_dol_default}" CACHE FILEPATH "disc 1 image (ISO/GCM/RVZ/WIA/GCZ) or main.dol of the edition MGSTT_GAME_ID names")
set(MGSTT_GEN_FILES 96 CACHE STRING "number of generated code files")
# Generated files are large: cap how many compile at once (memory).
set(MGSTT_GEN_JOBS 12 CACHE STRING "parallel compiles of generated code")
set_property(GLOBAL APPEND PROPERTY JOB_POOLS mgstt_gen=${MGSTT_GEN_JOBS})


# Our own sources (not the generated code, not extern/) must compile without a warning: what the public CI asks for
option(MGSTT_STRICT "warnings in our own sources are errors" OFF)
set(_mgstt_strict)
if(MGSTT_STRICT)
    if(MSVC)
        set(_mgstt_strict /clang:-Wall /clang:-Wextra -Werror)
    else()
        set(_mgstt_strict -Wall -Wextra -Werror)
    endif()
endif()

# --- recompiler -------------------------------------------------------------------------
add_executable(mgsrecomp
    src/recompiler/main.cpp
    src/recompiler/analysis.cpp
    src/recompiler/emit.cpp
    src/recompiler/regflow.cpp
    src/recompiler/ppc.cpp
    src/common/disc_image.cpp)
if (WIN32)
    target_sources(mgsrecomp PRIVATE res/mgstt.manifest)  # (a disc's name in any language)
endif()
target_compile_definitions(mgsrecomp PRIVATE ${MGSTT_DEFS})
target_compile_options(mgsrecomp PRIVATE ${_mgstt_strict})
target_link_libraries(mgsrecomp PRIVATE zstd::libzstd ZLIB::ZLIB)
if(WIN32)
    add_custom_command(TARGET mgsrecomp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:mgsrecomp> $<TARGET_FILE_DIR:mgsrecomp>
        COMMAND_EXPAND_LISTS VERBATIM)
endif()

# disc_compare <a> <b>: check the disc image reader (not built by default)
add_executable(disc_compare EXCLUDE_FROM_ALL src/common/disc_compare.cpp src/common/disc_image.cpp)
target_link_libraries(disc_compare PRIVATE zstd::libzstd ZLIB::ZLIB)

# --- generated code ---------------------------------------------------------------------
set(GEN_DIR "${CMAKE_BINARY_DIR}/gen")
set(GEN_SOURCES "${GEN_DIR}/table.cpp")
math(EXPR _last "${MGSTT_GEN_FILES} - 1")
foreach(i RANGE ${_last})
    string(LENGTH "${i}" _len)
    if(_len EQUAL 1)
        set(_n "00${i}")
    elseif(_len EQUAL 2)
        set(_n "0${i}")
    else()
        set(_n "${i}")
    endif()
    list(APPEND GEN_SOURCES "${GEN_DIR}/code_${_n}.cpp")
endforeach()
set(MGSTT_CONFIG_NAME "${MGSTT_GAME_ID}" CACHE STRING "config/<name>: the region's layout, hooks and symbols (GGSJA4-KO: the Korean patch on the Japanese disc)")
# (tests/instructions gives its own: the whole program then builds without a disc, which is how the public CI builds it)
set(MGSTT_CONFIG_DIR "${CMAKE_SOURCE_DIR}/config/${MGSTT_CONFIG_NAME}" CACHE PATH "the region's folder, when it is not config/<name>")
file(GLOB MGSTT_CONFIG "${MGSTT_CONFIG_DIR}/*.txt")
add_compile_definitions(MGSTT_GAME_ID="${MGSTT_GAME_ID}")
if(MGSTT_GAME_ID STREQUAL "GGSJA4")
    add_compile_definitions(MGSTT_REGION_JAPAN)
    if(MGSTT_CONFIG_NAME STREQUAL "GGSJA4-KO")
        add_compile_definitions(MGSTT_REGION_KOREAN)  # the Korean patch: its text, the menus in Korean
    endif()
elseif(MGSTT_GAME_ID STREQUAL "GGSPA4")
    add_compile_definitions(MGSTT_REGION_PAL)
endif()
set(_mgstt_recomp mgsrecomp)
set(_mgstt_recomp_dep mgsrecomp)
# Building for another system: the recompiler of a build for this one
set(MGSTT_RECOMPILER "" CACHE FILEPATH "mgsrecomp built for this computer (empty: the one of this build)")
if(MGSTT_RECOMPILER)
    set(_mgstt_recomp "${MGSTT_RECOMPILER}")
    set(_mgstt_recomp_dep "${MGSTT_RECOMPILER}")
endif()
# Guest registers kept in each translated function's locals (src/recompiler/emit.cpp); OFF keeps
# them in the Ctx throughout, as before (a comparison when something behaves differently)
option(MGSTT_REGCACHE "Recompiled functions keep guest registers in locals" ON)
set(_mgstt_recomp_args)
if(NOT MGSTT_REGCACHE)
    list(APPEND _mgstt_recomp_args --no-regcache)
endif()
# A test build of the register analysis (src/recompiler/regflow.h): changed or needed, slow
set(MGSTT_REGCHECK "" CACHE STRING "check the register analysis while the game runs: changed, needed (empty: no)")
if(MGSTT_REGCHECK)
    list(APPEND _mgstt_recomp_args --regcheck ${MGSTT_REGCHECK})
endif()
add_custom_command(
    OUTPUT ${GEN_SOURCES} "${GEN_DIR}/funcs.h"
    COMMAND ${_mgstt_recomp} "${MGSTT_DOL}" "${MGSTT_CONFIG_DIR}" "${GEN_DIR}" --files ${MGSTT_GEN_FILES} ${_mgstt_recomp_args}
    DEPENDS ${_mgstt_recomp_dep} "${MGSTT_DOL}" ${MGSTT_CONFIG}
    COMMENT "Recompiling main.dol"
    VERBATIM)

add_library(mgstt_game STATIC ${GEN_SOURCES})
set_target_properties(mgstt_game PROPERTIES JOB_POOL_COMPILE mgstt_gen)
target_compile_definitions(mgstt_game PRIVATE ${MGSTT_DEFS})
target_include_directories(mgstt_game PUBLIC src/runtime "${GEN_DIR}")
# clang-cl: generated code is huge and full of labels
if(MSVC)
    set(_mgstt_o2 /O2)
    set(_mgstt_no_cookies /GS-)
    set(_mgstt_clang "/clang:")  # (clang-cl takes clang's own options behind /clang:; without it they are ignored)
else()
    set(_mgstt_o2 -O2)
    set(_mgstt_no_cookies -fno-stack-protector)
    set(_mgstt_clang "")
endif()
target_compile_options(mgstt_game PRIVATE ${_mgstt_o2} -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable
    -fno-strict-aliasing ${_mgstt_no_cookies})
# MGSTT_ARCH: the x86-64 level the game and runtime code are compiled for. x86-64-v3 (Haswell /
# Zen and later: AVX2, FMA, MOVBE, BMI2, LZCNT) makes the PowerPC's fused multiply-adds one
# instruction instead of a call into the C library and big-endian loads/stores one MOVBE.
# Floating-point contraction stays off: the game's separate multiplies and adds round as on
# the GameCube. Empty: the compiler's baseline (any x86-64; ARM builds: always the baseline).
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set(MGSTT_ARCH "x86-64-v3" CACHE STRING "x86-64 level for the game and runtime code (empty: baseline)")
else()
    set(MGSTT_ARCH "" CACHE STRING "x86-64 level for the game and runtime code (empty: baseline)")
endif()
if(MGSTT_ARCH)
    set(_mgstt_arch "${_mgstt_clang}-march=${MGSTT_ARCH}")
endif()
set(_mgstt_fp "${_mgstt_clang}-ffp-contract=off")
target_compile_options(mgstt_game PRIVATE ${_mgstt_arch} ${_mgstt_fp})
if(MGSTT_SANITIZE)
    target_compile_options(mgstt_game PRIVATE -fno-sanitize=all)
endif()

# --- rcheevos (RetroAchievements client): extern/rcheevos, MIT ------------------------------
file(GLOB MGSTT_RCHEEVOS_SOURCES
    extern/rcheevos/src/rapi/*.c
    extern/rcheevos/src/rcheevos/*.c
    extern/rcheevos/src/rhash/*.c)
add_library(rcheevos STATIC ${MGSTT_RCHEEVOS_SOURCES}
    extern/rcheevos/src/rc_client.c
    extern/rcheevos/src/rc_compat.c
    extern/rcheevos/src/rc_util.c
    extern/rcheevos/src/rc_version.c)
target_include_directories(rcheevos PUBLIC extern/rcheevos/include)
target_compile_definitions(rcheevos PUBLIC RC_CLIENT_SUPPORTS_HASH PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MGSTT_SANITIZE)
    target_compile_options(rcheevos PRIVATE -fno-sanitize=undefined)  # (it adds nothing to null pointers, everywhere)
endif()

# --- runtime ----------------------------------------------------------------------------
set(MGSTT_RUNTIME_SOURCES
    src/runtime/env.cpp
    src/runtime/main.cpp
    src/runtime/main_discs.cpp
    src/runtime/main_report.cpp
    src/runtime/memory.cpp
    src/runtime/cpu.cpp
    src/runtime/cpu_math.cpp
    src/runtime/events.cpp
    src/runtime/threads.cpp
    src/runtime/sjlj.cpp
    src/runtime/vm.cpp
    src/runtime/interp.cpp
    src/runtime/audio.cpp
    src/runtime/codec_answer.cpp
    src/runtime/realtime_codec.cpp
    src/runtime/realtime_codec_core.c
    src/runtime/codec_dark.cpp
    src/runtime/codec_lines.cpp
    src/common/disc_image.cpp
    src/runtime/hw/ax_dsp.cpp
    src/runtime/log_writer.cpp
    src/runtime/sysinfo.cpp
    src/runtime/hle_os.cpp
    src/runtime/native_math.cpp
    src/runtime/hw/hw.cpp
    src/runtime/hw/hw_disc_pads.cpp
    src/runtime/hw/hw_card.cpp
    src/runtime/hw/hw_audio.cpp
    src/runtime/hw/gx_fifo.cpp
    src/runtime/gfx/gx_bridge.cpp
    src/runtime/gfx/gx_frames.cpp
    src/runtime/gfx/gx_vertex.cpp
    src/runtime/gfx/gx_textures.cpp
    src/runtime/gfx/gx_efb_copies.cpp
    src/runtime/gfx/gx_stream.cpp
    src/runtime/gfx/gx_menu_backgrounds.cpp
    src/runtime/gfx/gx_night_sky.cpp
    src/runtime/gfx/world_figure.cpp
    src/runtime/gfx/world_paint.cpp
    src/runtime/gfx/gx_ambient_occlusion.cpp
    src/runtime/gfx/gx_scene_picture.cpp
    src/runtime/gfx/pass_draw.cpp
    src/runtime/gfx/gx_menus.cpp
    src/runtime/gfx/gx_commands.cpp
    src/runtime/gfx/codec_hud.cpp
    src/runtime/gfx/wheel_draw.cpp
    src/runtime/gfx/tex_dump.cpp
    src/runtime/gfx/button_icons.cpp
    src/runtime/gfx/prompt_text.cpp
    src/runtime/gfx/png_file.cpp
    src/runtime/gfx/subtitles_hd.cpp
    src/runtime/input.cpp
    src/runtime/input_pad.cpp
    src/runtime/input_keyboard.cpp
    src/runtime/input_poll.cpp
    src/runtime/gyro.cpp
    src/runtime/settings.cpp
    src/runtime/settings_table.cpp
    src/runtime/hle_game.cpp
    src/runtime/hle_options.cpp
    src/runtime/hle_hud_text.cpp
    src/runtime/hle_memory_card.cpp
    src/runtime/hle_card_ten.cpp
    src/runtime/hle_title_camera.cpp
    src/runtime/hle_controls.cpp
    src/runtime/camera_style.cpp
    src/runtime/posture.cpp
    src/runtime/weapon_wheel.cpp
    src/runtime/cover.cpp
    src/runtime/camera_cones.cpp
    src/runtime/field_aids.cpp
    src/runtime/pickups.cpp
    src/runtime/guards.cpp
    src/runtime/mods.cpp
    src/runtime/codes.cpp
    src/runtime/code_patch.cpp
    src/runtime/file_mods.cpp
    src/runtime/dub_cuts.cpp
    src/runtime/file_mods_build.cpp
    src/runtime/file_mods_read.cpp
    src/runtime/voice_pack.cpp
    src/runtime/pack_table.cpp
    src/runtime/bytes.cpp
    src/runtime/characters.cpp
    src/runtime/card_image.cpp
    src/runtime/save_sync.cpp
    src/runtime/dolphin_import.cpp
    src/runtime/gfx/menu.cpp
    src/runtime/gfx/menu_input.cpp
    src/runtime/gfx/menu_rows.cpp
    src/runtime/gfx/menu_page_game.cpp
    src/runtime/gfx/menu_presets.cpp
    src/runtime/gfx/case_viewer.cpp
    src/runtime/gfx/art_pack.cpp
    src/runtime/gfx/menu_content.cpp
    src/runtime/dev_saves.cpp
    src/runtime/content/content.cpp
    src/runtime/content/json.cpp
    src/runtime/content/pack_streams.cpp
    src/runtime/content/vcdiff.cpp
    src/runtime/content/xz_stream.cpp
    src/runtime/gfx/menu_pages.cpp
    src/runtime/gfx/menu_achievements.cpp
    src/runtime/gfx/menu_theater.cpp
    src/runtime/gfx/menu_mods.cpp
    src/runtime/gfx/menu_discs.cpp
    src/runtime/gfx/menu_installer.cpp
    src/runtime/gfx/menu_page_mods.cpp
    src/runtime/gfx/menu_page_controls.cpp
    src/runtime/gfx/menu_window.cpp
    src/runtime/gfx/menu_exit.cpp
    src/runtime/gfx/menu_letters.cpp
    src/runtime/gfx/menu_events.cpp
    src/runtime/gfx/menu_draw.cpp
    src/runtime/gfx/input_overlay.cpp
    src/runtime/gfx/loading_scene.cpp
    src/runtime/gfx/menu_labels.cpp
    src/runtime/gfx/psx_gameover.cpp
    src/runtime/gfx/psx_title.cpp
    src/runtime/gfx/vr_title.cpp
    src/runtime/gfx/vr_pause.cpp
    src/runtime/gfx/vr_brief.cpp
    src/runtime/gfx/vr_end.cpp
    src/runtime/gfx/vr_hud.cpp
    src/runtime/gfx/vr_select.cpp
    src/runtime/gfx/detect_mark.cpp
    src/runtime/gfx/menu_mod_previews.cpp
    src/runtime/gfx/lang.cpp
    src/runtime/gfx/touch.cpp
    src/runtime/savestate.cpp
    src/runtime/state_file.cpp
    src/runtime/stage_pack.cpp
    src/runtime/vr/vr_core.cpp
    src/runtime/vr/vr_data.cpp
    src/runtime/vr/vr_giant.cpp
    src/runtime/vr/vr_lab.cpp
    src/runtime/vr/vr_menu.cpp
    src/runtime/vr/vr_music.cpp
    src/runtime/vr/vr_people.cpp
    src/runtime/vr/vr_powers.cpp
    src/runtime/vr/vr_sound.cpp
    src/runtime/vr/vr_show.cpp
    src/runtime/vr/vr_smoke.cpp
    src/runtime/vr/vr_air.cpp
    src/runtime/vr/vr_changes.cpp
    src/runtime/vr/vr_burst.cpp
    src/runtime/vr/vr_progress.cpp
    src/runtime/vr/vr_things.cpp
    src/runtime/vr/vr_records.cpp
    src/runtime/vr/vr_script.cpp
    src/runtime/vr/vr_select.cpp
    src/runtime/vr/vr_stage.cpp
    src/runtime/vr/vr_targets.cpp
    src/runtime/hotkeys.cpp
    src/runtime/achievements.cpp
    src/runtime/achievements_vr.cpp
    src/runtime/cpu_speed.cpp
    src/runtime/stage_area.cpp
    src/runtime/cut_trim.cpp
    src/runtime/audio_source.cpp
    src/runtime/effect_sound.cpp
    src/runtime/scene_list.cpp
    src/runtime/scene_remake.cpp
    src/runtime/scene_sound.cpp
    src/runtime/scene_library.cpp
    src/runtime/discord_presence.cpp
    src/runtime/ra_web_login.cpp
    src/runtime/http.cpp
    src/runtime/update.cpp
    src/runtime/profiler.cpp
    src/runtime/gfx/intro4k.cpp)
# one module per edition (mgstt_<config>.dll); the USA configuration also builds the executable that loads them.
# On Linux each edition is a program of its own, mgstt_<config>, which MGSTT starts: only a program has a fixed address
if(WIN32)
    list(APPEND MGSTT_RUNTIME_SOURCES
        src/runtime/shortcut_icons.cpp
        src/runtime/gfx/case_web.cpp
        src/runtime/gfx/menu_music.cpp
        src/runtime/gfx/installer_win.cpp)
    add_library(mgstt_runtime SHARED ${MGSTT_RUNTIME_SOURCES} src/unified/module_entry.cpp)
elseif(ANDROID)
    add_library(mgstt_runtime SHARED ${MGSTT_RUNTIME_SOURCES} src/runtime/platform_linux.cpp src/android/app.cpp)
    target_link_options(mgstt_runtime PRIVATE -Wl,-Bsymbolic -Wl,-z,max-page-size=16384)
    # (what the start screen needs before it, the same for every edition)
    add_library(mgstt_start SHARED src/android/start.cpp src/common/disc_image.cpp)
    target_link_libraries(mgstt_start PRIVATE zstd::libzstd ZLIB::ZLIB android)
    target_link_options(mgstt_start PRIVATE -Wl,-z,max-page-size=16384)
else()
    list(APPEND MGSTT_RUNTIME_SOURCES
        src/runtime/platform_linux.cpp)
    add_executable(mgstt_runtime ${MGSTT_RUNTIME_SOURCES})
endif()
# (compiled for any x86-64, MGSTT_ARCH empty: _base, which MGSTT.exe loads on a processor without AVX2)
if(MGSTT_ARCH OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set_target_properties(mgstt_runtime PROPERTIES OUTPUT_NAME "mgstt_${MGSTT_CONFIG_NAME}")
else()
    set_target_properties(mgstt_runtime PROPERTIES OUTPUT_NAME "mgstt_${MGSTT_CONFIG_NAME}_base")
endif()
if(WIN32)
    target_compile_definitions(mgstt_runtime PRIVATE MGSTT_UNIFIED_MODULE=1)
endif()
target_include_directories(mgstt_runtime PRIVATE src/runtime/hw src/runtime/gfx)
if(MGSTT_CONFIG_NAME STREQUAL "GGSPA4")
    target_sources(mgstt_runtime PRIVATE src/runtime/cut60_route.cpp src/runtime/pal_timing.cpp)
endif()
if(ANDROID)
elseif(MGSTT_CONFIG_NAME STREQUAL "GGSEA4" AND NOT WIN32)
    add_executable(mgstt_host src/unified/host_linux.cpp src/common/disc_image.cpp)
    set_target_properties(mgstt_host PROPERTIES OUTPUT_NAME MGSTT)
    target_link_libraries(mgstt_host PRIVATE zstd::libzstd ZLIB::ZLIB)
elseif(MGSTT_CONFIG_NAME STREQUAL "GGSEA4")
    add_executable(mgstt_host WIN32 src/unified/host.cpp src/common/disc_image.cpp res/mgstt.manifest)
    set_target_properties(mgstt_host PROPERTIES OUTPUT_NAME MGSTT)
    target_compile_definitions(mgstt_host PRIVATE ${MGSTT_DEFS})
    target_link_libraries(mgstt_host PRIVATE zstd::libzstd ZLIB::ZLIB shell32 user32 kernel32)
    target_link_options(mgstt_host PRIVATE /ENTRY:mainCRTStartup /STACK:16777216 /DYNAMICBASE:NO /BASE:0x130000000
        /Brepro)
    # The two programs a package shows the player (src/stub/stub.c): each starts MGSTT.exe in bin\ with its
    # arguments, the launcher's with --launcher
    add_executable(mgstt_stub_game WIN32 src/stub/stub.c)
    add_executable(mgstt_stub_launcher WIN32 src/stub/stub.c)
    target_compile_definitions(mgstt_stub_launcher PRIVATE MGSTT_LAUNCHER)
    set_target_properties(mgstt_stub_game PROPERTIES OUTPUT_NAME "MGS Twin Snakes")
    set_target_properties(mgstt_stub_launcher PROPERTIES OUTPUT_NAME "MGS Twin Snakes - Launcher")
    foreach(_t mgstt_stub_game mgstt_stub_launcher)
        target_compile_definitions(${_t} PRIVATE UNICODE _UNICODE ${MGSTT_DEFS})
        target_link_libraries(${_t} PRIVATE shell32 user32)
    endforeach()
endif()
target_include_directories(mgstt_runtime PRIVATE src/runtime "${GEN_DIR}")
target_include_directories(mgstt_runtime SYSTEM PRIVATE extern/aurora/lib)
# The resource packages' key (src/runtime/vfs_impl.inc): a private folder holding rkpak_key.inc
set(MGSTT_RKPAK_KEY_DIR "" CACHE PATH "folder with the private rkpak_key.inc (empty: packages are not read)")
if(MGSTT_RKPAK_KEY_DIR)
    target_include_directories(mgstt_runtime PRIVATE "${MGSTT_RKPAK_KEY_DIR}")
endif()
# The DEV saves built in (src/runtime/dev_saves.cpp): a private folder holding dev_saves.inc
set(MGSTT_DEV_SAVES_DIR "" CACHE PATH "folder with the private dev_saves.inc (empty: no DEV saves)")
if(MGSTT_DEV_SAVES_DIR)
    target_include_directories(mgstt_runtime PRIVATE "${MGSTT_DEV_SAVES_DIR}")
endif()
# The build's git commit for the session log (tools/build_info.cmake, every build; rewritten only
# when it changed)
set(MGSTT_BUILD_INFO_DIR "${CMAKE_BINARY_DIR}/build_info")
add_custom_target(mgstt_build_info ALL
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${MGSTT_BUILD_INFO_DIR}/build_info.h
            -P ${CMAKE_SOURCE_DIR}/tools/build_info.cmake
    BYPRODUCTS ${MGSTT_BUILD_INFO_DIR}/build_info.h)
foreach(_t mgstt_runtime mgstt_host mgstt_start)
    if(TARGET ${_t})
        add_dependencies(${_t} mgstt_build_info)
        target_include_directories(${_t} PRIVATE "${MGSTT_BUILD_INFO_DIR}")
    endif()
endforeach()
# The product version comes from VERSION
file(STRINGS "${CMAKE_SOURCE_DIR}/VERSION" MGSTT_VERSION LIMIT_COUNT 1)
# (the Windows files' version resource, res/mgstt.rc.in: 2.1.9 -> 2,1,9,0)
string(REGEX MATCHALL "[0-9]+" _mgstt_version_parts "${MGSTT_VERSION}")
list(APPEND _mgstt_version_parts 0 0 0 0)
list(SUBLIST _mgstt_version_parts 0 4 _mgstt_version_parts)
string(REPLACE ";" "," MGSTT_VERSION_RC "${_mgstt_version_parts}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/VERSION")
set_source_files_properties(src/runtime/update.cpp src/unified/host.cpp src/unified/host_linux.cpp src/android/start.cpp
    PROPERTIES COMPILE_DEFINITIONS "MGSTT_VERSION=\"${MGSTT_VERSION}\"")
# The content on the project's server that this version goes with: the list's name, its checksum and the server. The Windows
# launcher and installer read the same file from their packages (tools/release/pack.py); what the game installs itself has it here
file(READ "${CMAKE_SOURCE_DIR}/content.json" _mgstt_content)
foreach(_k manifest sha256 url)
    string(JSON _mgstt_content_${_k} GET "${_mgstt_content}" ${_k})
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/content.json")
set_source_files_properties(src/runtime/content/content.cpp PROPERTIES COMPILE_DEFINITIONS
    "MGSTT_CONTENT_LIST=\"${_mgstt_content_manifest}\";MGSTT_CONTENT_SHA256=\"${_mgstt_content_sha256}\";MGSTT_CONTENT_URL=\"${_mgstt_content_url}\"")
# Discord Rich Presence (discord_presence.cpp): the MGSTT application's ID from Discord's developer
# portal (empty: no Rich Presence) and the two buttons the profile shows
set(MGSTT_DISCORD_APP_ID "" CACHE STRING "Discord application ID for Rich Presence (empty: none)")
set(MGSTT_DISCORD_PROJECT_URL "https://github.com/Rickubik/Rickubik-TwinSnakes-PC" CACHE STRING "the Get MGSTT button's page (empty: no button)")
set(MGSTT_DISCORD_INVITE "https://discord.gg/Hh29Dy8FqV" CACHE STRING "the Community button's invite (empty: no button)")
set_source_files_properties(
    src/runtime/discord_presence.cpp
    PROPERTIES COMPILE_DEFINITIONS
    "MGSTT_DISCORD_APP_ID=\"${MGSTT_DISCORD_APP_ID}\";MGSTT_DISCORD_PROJECT_URL=\"${MGSTT_DISCORD_PROJECT_URL}\";MGSTT_DISCORD_INVITE=\"${MGSTT_DISCORD_INVITE}\"")
# Program icon: your own res/icon.ico (not in the repository) when it exists, else the project's
# own res/mgstt.ico (no game artwork; what public builds use: -DMGSTT_ICON=res/mgstt.ico).
if(EXISTS "${CMAKE_SOURCE_DIR}/res/icon.ico")
    set(_mgstt_icon_default "${CMAKE_SOURCE_DIR}/res/icon.ico")
else()
    set(_mgstt_icon_default "${CMAKE_SOURCE_DIR}/res/mgstt.ico")
endif()
set(MGSTT_ICON "${_mgstt_icon_default}" CACHE FILEPATH "program icon (.ico, Windows)")
if(WIN32 AND MGSTT_ICON)
    get_filename_component(_mgstt_icon "${MGSTT_ICON}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
    if(EXISTS "${_mgstt_icon}")
        configure_file(res/mgstt.rc.in "${CMAKE_BINARY_DIR}/mgstt.rc" @ONLY)
        configure_file("${_mgstt_icon}" "${CMAKE_BINARY_DIR}/mgstt.ico" COPYONLY)
        target_sources(mgstt_runtime PRIVATE "${CMAKE_BINARY_DIR}/mgstt.rc")
        foreach(_t mgstt_host mgstt_stub_game mgstt_stub_launcher)
            if(TARGET ${_t})
                target_sources(${_t} PRIVATE "${CMAKE_BINARY_DIR}/mgstt.rc")
            endif()
        endforeach()
        set_source_files_properties("${CMAKE_BINARY_DIR}/mgstt.rc" PROPERTIES OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/mgstt.ico")
        target_compile_definitions(mgstt_runtime PRIVATE MGSTT_HAS_ICON=1)
    endif()
endif()
target_compile_definitions(mgstt_runtime PRIVATE ${MGSTT_DEFS})
target_compile_options(mgstt_runtime PRIVATE ${_mgstt_arch} ${_mgstt_fp} ${_mgstt_strict})
target_link_libraries(mgstt_runtime PRIVATE mgstt_game aurora::core aurora::gx aurora::vi aurora::pad xxHash::xxhash zstd::libzstd
    ZLIB::ZLIB rcheevos PNG::PNG nlohmann_json::nlohmann_json)
if(WIN32)
    target_link_libraries(mgstt_runtime PRIVATE winmm dbghelp winhttp ws2_32 dxgi ole32 uuid shell32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(mgstt_runtime PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()
if(ANDROID)
    target_link_libraries(mgstt_runtime PRIVATE android log mediandk)
endif()
# /GS-: save states keep the guest threads' host stacks, also into a later session, whose
# stack cookies differ (the generated code is built without them too)
target_compile_options(mgstt_runtime PRIVATE -fno-strict-aliasing ${_mgstt_no_cookies})
# No ASLR: those stacks hold return addresses into the module (savestate.h)
if(WIN32)
    target_link_options(mgstt_runtime PRIVATE /DYNAMICBASE:NO /BASE:0x140000000 /Brepro)
endif()
# UTF-8 as the process code page (Windows 10 1903+): fopen and the A functions take the
# UTF-8 paths SDL gives (the program's folder, which may be anywhere: portable user folder)
if(WIN32)
    target_sources(mgstt_runtime PRIVATE res/mgstt.manifest)
endif()
# A CPU without MGSTT_ARCH's instructions gets a message box instead of a silent crash: the check
# is compiled for the baseline and runs before anything else (cpu_check.cpp)
if(WIN32 AND MGSTT_ARCH AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    target_sources(mgstt_runtime PRIVATE src/runtime/cpu_check.cpp)
    set_source_files_properties(src/runtime/cpu_check.cpp PROPERTIES
        COMPILE_OPTIONS "/clang:-march=x86-64" COMPILE_DEFINITIONS MGSTT_CPU_CHECK=1)
    target_link_options(mgstt_runtime PRIVATE /INCLUDE:mgsttCpuCheck)
endif()

# Dawn and SDL3 are DLLs on Windows: copy them next to the executable
if(WIN32)
include(extern/aurora/cmake/AuroraCopyRuntimeDLLs.cmake)
aurora_copy_runtime_dlls(mgstt_runtime)
if(TARGET mgstt_host)
    aurora_copy_runtime_dlls(mgstt_host)
endif()
endif()
