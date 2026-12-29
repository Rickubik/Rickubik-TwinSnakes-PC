// The environment, through one gate, for the game and for the program that loads it.
// The keys a player's install uses pass always: the launcher gives the data folders, the window and the save menu's
// switches; the game sets the restart ones for itself. Every other key under MGSTT_ is a test's or a diagnosis' and is
// there only with MGSTT_DEV=1, so nothing left in a player's environment changes the game (DEVELOPMENT.md lists them;
// tests/environment). Names outside MGSTT_ (APPDATA, ...) pass.
#pragma once
#include <cstdlib>
#include <cstring>

namespace environment {

inline constexpr const char* kPlayerKeys[] = {
    "MGSTT_MODS_DIR",
    "MGSTT_TEXMODS_DIR",
    "MGSTT_TEXTURES_DIR",
    "MGSTT_CASE3D_DIR",
    "MGSTT_WINDOW",
    "MGSTT_LAUNCHER",
    "MGSTT_BOOT_TO_TITLE",
    "MGSTT_RELAUNCHED",
    "MGSTT_UPDATED_FROM",
    "MGSTT_SAVE_MENU",
    "MGSTT_SAVE_MENU_GLASS",
    "MGSTT_SAVE_MENU_GLASS_ALPHA",
    "MGSTT_SAVE_MENU_SECOND_COVER",
    "MGSTT_SAVE_MENU_PANEL",
    "MGSTT_SAVE_MENU_SCENE",
    "MGSTT_SAVE_MENU_MODEL",
    "MGSTT_SAVE_MENU_CONTINUOUS",
    "MGSTT_SAVE_MENU_COLOR",
    "MGSTT_SAVE_MENU_PACKET_SPLIT",
    "MGSTT_SAVE_MENU_ROW_REVEAL",
    "MGSTT_SAVE_MENU_ENTRY_SLIDE",
    "MGSTT_BASE_DIR",  // (Android: where the start screen unpacked the game's files)
    "MGSTT_NO_DESKTOP_ENTRY",  // (Linux: no menu entry for the AppImage)
};

inline bool set(const char* value) { return value && *value && strcmp(value, "0") != 0; }

inline const char* get(const char* name) {
    static const bool dev = set(getenv("MGSTT_DEV"));
    if (!dev && !strncmp(name, "MGSTT_", 6)) {
        bool player = false;
        for (const char* k : kPlayerKeys) player = player || !strcmp(name, k);
        if (!player) return nullptr;
    }
    return getenv(name);
}
inline bool on(const char* name) { return set(get(name)); }

}  // namespace environment
