// The PSX Game Over (its hold and its art).
//
// With the PSX Game Over mod on (mods/ps1-game-over: its music and voice), the Game Over screen is the PlayStation
// one: the GAME OVER letters drawn by beams of light (600 pictures, 1280x720, frames/), then
// CONTINUE and EXIT, the one chosen pulsing cyan as on the PlayStation (the English or the PT-BR art,
// ps1_menu_<en|ptbr>_hd.png). The game's own Game Over runs underneath as it is - its timing, input, sounds and
// what CONTINUE / EXIT do - and is only covered: hle_game.cpp reads its actor (the state +0x3A2BC: 2 once a choice
// is confirmed; the choice +0x34: 0 CONTINUE, 1 EXIT) at each update and when it is freed.
//  - the pictures: one every 1/60 s from the actor's start (frame = 50 Hz ticks * 6 / 5), the last
//    one held; a worker thread decodes them ahead (gameover/frames/frame_NNNN.png next to the program), one
//    texture takes each in turn (aurora_imgui_update_texture);
//  - from picture 280 the pictures' own CONTINUE / EXIT are covered and the art drawn: the chosen one pulses
//    (a triangle of 64 steps, 3 a tick) after 234 ticks; a confirmed choice fades everything out in 25 ticks;
//  - an actor freed after a confirmed choice leaves black for 300 ms (no flash of the GameCube screen).
// In the picture's place (4:3 with side art: inside it), under this port's menus. MGSTT_PSX_GAMEOVER=0: off.
#include "../file_mods.h"
#include "../runtime.h"
#include "../settings.h"

#include <aurora/imgui.h>
#include <imgui.h>
#include "png_file.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace rt::gfx {
namespace {

constexpr int kFrames = 600, kW = 1280, kH = 720;

// --- the game's side (game thread) ---------------------------------------------------------------------------
std::atomic<u32> s_actor{0};       // the Game Over actor (0: none)
std::atomic<u32> s_state{0}, s_choice{0};
std::atomic<u64> s_begin{0}, s_confirm{0}, s_pulse{0};  // ms (SDL_GetTicks)
std::atomic<u64> s_freedAt{0};     // a confirmed Game Over's end (the black hold)
std::atomic<bool> s_newRun{false};  // a new Game Over: the texture still holds the last one's final picture
u32 s_lastState = 0, s_lastChoice = 0;

// --- assets ---------------------------------------------------------------------------------------------------
std::filesystem::path artDir() {
    const char* base = SDL_GetBasePath();
    return std::filesystem::path(base ? std::u8string(reinterpret_cast<const char8_t*>(base)) : u8"") / "gameover";
}


// the decoder: pictures [want, want + kAhead) kept decoded
constexpr int kAhead = 20;
std::mutex s_m;
std::condition_variable s_cv;
std::map<int, std::vector<u8>> s_ready;  // picture -> RGBA (opaque)
int s_want = -1;
bool s_quit = false, s_failed = false;

void decoder() {
    std::unique_lock lk(s_m);
    while (!s_quit) {
        int next = -1;
        if (s_want >= 0)
            for (int f = s_want; f < std::min(kFrames, s_want + kAhead); f++)
                if (!s_ready.count(f)) {
                    next = f;
                    break;
                }
        if (next < 0) {
            s_cv.wait(lk);
            continue;
        }
        lk.unlock();
        char name[64];
        snprintf(name, sizeof name, "frame_%04d.png", next + 1);
        std::vector<u8> rgba;
        int w = 0, h = 0;
        const bool ok = readPng(artDir() / "frames" / name, rgba, w, h) && w == kW && h == kH;
        if (ok)
            for (size_t i = 0; i < rgba.size(); i += 4) rgba[i + 3] = 255;  // (drawn opaque over black)
        lk.lock();
        if (!ok) {
            s_failed = true;
            logf("gfx", "PSX Game Over: %s cannot be read: the game's own Game Over", name);
            s_want = -1;
            continue;
        }
        s_ready[next] = std::move(rgba);
    }
}

struct Art {
    bool tried = false, ok = false;
    ImTextureID frame = 0, menu[2] = {0, 0};  // the picture; the CONTINUE / EXIT art (English, PT-BR)
    int shown = -1;
} s_art;

bool loadArt() {
    if (s_art.tried) return s_art.ok;
    s_art.tried = true;
    std::vector<u8> black(size_t(kW) * kH * 4, 0);
    for (size_t i = 3; i < black.size(); i += 4) black[i] = 255;
    const char* names[2] = {"ps1_menu_en_hd.png", "ps1_menu_ptbr_hd.png"};
    for (int i = 0; i < 2; i++) {
        std::vector<u8> rgba;
        int w = 0, h = 0;
        if (!readPng(artDir() / names[i], rgba, w, h) || w != 1024 || h != 256) {
            logf("gfx", "PSX Game Over: %s missing next to the program (gameover/): the game's own Game Over",
                 names[i]);
            return false;
        }
        s_art.menu[i] = aurora_imgui_add_texture(u32(w), u32(h), rgba.data());
    }
    if (!std::filesystem::exists(artDir() / "frames" / "frame_0001.png")) {
        logf("gfx", "PSX Game Over: gameover/frames missing next to the program: the game's own Game Over");
        return false;
    }
    s_art.frame = aurora_imgui_add_texture(kW, kH, black.data());
    std::thread(decoder).detach();  // (it waits for work; it ends with the program)
    s_art.ok = true;
    logf("gfx", "PSX Game Over: art ready (600 pictures decoded ahead on their own thread)");
    return true;
}

bool modOn() {
    static int on = -1;
    if (on < 0) {
        on = 0;
        if (const char* e = rt::envGet("MGSTT_PSX_GAMEOVER")) on = atoi(e) != 0;
        else
            for (const auto& m : filemods::list())
                if (m.name == "ps1-game-over") on = m.on;
    }
    return on != 0;
}

// the picture n into the texture (the decoder's, or the last one shown while it is not ready)
void showFrame(int n) {
    std::lock_guard lk(s_m);
    if (s_want != n) {
        s_want = n;
        for (auto it = s_ready.begin(); it != s_ready.end();) it = it->first < n ? s_ready.erase(it) : std::next(it);
        s_cv.notify_one();
    }
    if (s_art.shown == n) return;
    auto it = s_ready.find(n);
    if (it == s_ready.end()) {  // (not decoded yet: the nearest earlier one that is)
        for (int f = n - 1; f > s_art.shown && f >= 0; f--)
            if ((it = s_ready.find(f)) != s_ready.end()) break;
        if (it == s_ready.end()) return;
    }
    aurora_imgui_update_texture(s_art.frame, kW, kH, it->second.data());
    s_art.shown = it->first;
}

// the art of the language chosen:
// gameover/ps1_menu_<code>_hd.png (fr, de, it, es, ja, ko generated; pt-br is "ptbr"),
// loaded the first time that language shows it; English when a language has none
ImTextureID languageArt() {
    static std::map<std::string, ImTextureID> s_byLang;
    std::string code = settings::languageNow();
    if (code == "en" || code.empty()) return s_art.menu[0];
    if (code == "pt-br") return s_art.menu[1];
    if (const auto it = s_byLang.find(code); it != s_byLang.end()) return it->second ? it->second : s_art.menu[0];
    std::vector<u8> rgba;
    int w = 0, h = 0;
    ImTextureID tex = 0;
    if (readPng(artDir() / ("ps1_menu_" + code + "_hd.png"), rgba, w, h) && w == 1024 && h == 256)
        tex = aurora_imgui_add_texture(u32(w), u32(h), rgba.data());
    logf("gfx", "PSX Game Over: CONTINUE / EXIT in %s%s", code.c_str(), tex ? "" : " - no art for it: English");
    s_byLang[code] = tex;
    return tex ? tex : s_art.menu[0];
}

// CONTINUE (0) or EXIT (1): their places in a 1280x720 screen, cyan by the pulse
void glyph(ImDrawList* dl, ImVec2 o, float k, int option, u32 chosen, u32 pulse, ImTextureID art, float fade) {
    const u32 gradient = (pulse % 320u) / 5u;
    const u32 step = gradient < 32 ? gradient : 64 - gradient;
    const float shade = u32(option) == chosen ? 48.f + 4.f * float(step) : 48.f;
    const float color = std::clamp(shade * (148.f / 128.f) / 255.f * fade, 0.f, 1.f);
    const float x = (option ? 199.f : 70.f) * 4.1f - 10.f, y = 126.f * 2.9f - 13.2f;
    const float w = (option ? 64.f : 72.f) * 4.1f, h = 8.f * 2.9f;
    const ImVec2 uv0(0.f, option ? 128.f / 256.f : 0.f),
        uv1((option ? 768.f : 864.f) / 1024.f, (option ? 224.f : 96.f) / 256.f);
    dl->AddImage(art, ImVec2(o.x + x * k, o.y + y * k), ImVec2(o.x + (x + w) * k, o.y + (y + h) * k), uv0, uv1,
                 IM_COL32(0, int(color * 255.f + 0.5f), int(color * 255.f + 0.5f), 255));
}

}  // namespace

// --- hle_game.cpp (game thread) ---------------------------------------------------------------------------------
void psxGameOverUpdate(u32 actor, u32 state, u32 choice) {
    const u64 now = SDL_GetTicks();
    choice = choice ? 1u : 0u;
    if (actor != s_actor.load()) {
        s_begin = now;
        s_confirm = now;
        s_pulse = now;
        s_lastState = state;
        s_lastChoice = choice;
        s_freedAt = 0;
        s_actor = actor;
        s_newRun = true;
        logf("gfx", "PSX Game Over: the Game Over actor %08X", actor);
    }
    const u64 age50 = (now - s_begin.load()) / 20;
    if (state >= 2 && s_lastState < 2) s_confirm = now;
    if (choice != s_lastChoice || state != 1 || age50 < 234) s_pulse = now;
    s_lastState = state;
    s_lastChoice = choice;
    s_state = state;
    s_choice = choice;
}
void psxGameOverFreed(u32 actor) {
    if (actor != s_actor.load()) return;
    if (s_lastState >= 2) s_freedAt = SDL_GetTicks();  // (black a moment longer)
    s_actor = 0;
}

// --- menu.cpp menuDraw (each frame, before this port's own windows) ----------------------------------------------
void psxGameOverDraw() {
    const u32 actor = s_actor.load();
    const u64 now = SDL_GetTicks(), freed = s_freedAt.load();
    const bool hold = !actor && freed && now - freed < 300;
    if (!actor && !hold) return;
    if (!modOn() || !loadArt()) return;
    {
        std::lock_guard lk(s_m);
        if (s_failed) return;
    }
    // a new Game Over starts from black: the texture and
    // the decoded pictures of the last one go (its final picture was drawn until picture 0 was decoded: 2 frames of the
    // whole GAME OVER / CONTINUE). MGSTT_PSX_GO_RESET=0: as before.
    static const bool resetOn = !rt::envGet("MGSTT_PSX_GO_RESET") || atoi(rt::envGet("MGSTT_PSX_GO_RESET")) != 0;
    if (s_newRun.exchange(false) && resetOn) {
        static const std::vector<u8> black = [] {
            std::vector<u8> v(size_t(kW) * kH * 4, 0);
            for (size_t i = 3; i < v.size(); i += 4) v[i] = 255;
            return v;
        }();
        {
            std::lock_guard lk(s_m);
            s_ready.clear();
            s_want = -1;
        }
        aurora_imgui_update_texture(s_art.frame, kW, kH, black.data());
        s_art.shown = -1;
        logf("gfx", "PSX Game Over: a new one, from black");
    }
    ImGuiIO& io = ImGui::GetIO();
    const settings::Settings& s = settings::get();
    float x0 = 0.f, w = io.DisplaySize.x;
    if (s.aspect == settings::Aspect::R4_3) {
        w = std::min(io.DisplaySize.x, io.DisplaySize.y * 4.f / 3.f);
        x0 = (io.DisplaySize.x - w) * 0.5f;
    }
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled(ImVec2(x0, 0.f), ImVec2(x0 + w, io.DisplaySize.y), IM_COL32(0, 0, 0, 255));
    if (hold) return;
    const float k = std::min(w / float(kW), io.DisplaySize.y / float(kH));
    const ImVec2 o(x0 + (w - kW * k) * 0.5f, (io.DisplaySize.y - kH * k) * 0.5f);
    const u32 state = s_state.load(), choice = s_choice.load();
    const bool confirming = state >= 2;
    const u64 age50 = (now - s_begin.load()) / 20, fade50 = (now - s_confirm.load()) / 20;
    const int frame = confirming ? kFrames - 1 : int(std::min<u64>(kFrames - 1, age50 * 6 / 5));
    const float fade = confirming ? (fade50 >= 25 ? 0.f : 1.f - float(fade50) / 25.f) : 1.f;
    const u32 pulse = confirming                    ? 160u
                      : (state != 1 || age50 < 234) ? 0u
                                                    : u32(((now - s_pulse.load()) / 20 * 3) % 320);
    showFrame(frame);
    const int f = int(fade * 255.f + 0.5f);
    if (s_art.shown >= 0)
        dl->AddImage(s_art.frame, o, ImVec2(o.x + kW * k, o.y + kH * k), ImVec2(0, 0), ImVec2(1, 1),
                     IM_COL32(f, f, f, 255));
    if (frame >= 280) {
        dl->AddRectFilled(ImVec2(o.x + 275.f * k, o.y + 351.5f * k), ImVec2(o.x + 540.f * k, o.y + 376.f * k),
                          IM_COL32(0, 0, 0, 255));
        dl->AddRectFilled(ImVec2(o.x + 805.f * k, o.y + 351.5f * k), ImVec2(o.x + 1072.f * k, o.y + 376.f * k),
                          IM_COL32(0, 0, 0, 255));
        const ImTextureID art = languageArt();
        glyph(dl, o, k, 0, choice, pulse, art, fade);
        glyph(dl, o, k, 1, choice, pulse, art, fade);
    }
}

}  // namespace rt::gfx
