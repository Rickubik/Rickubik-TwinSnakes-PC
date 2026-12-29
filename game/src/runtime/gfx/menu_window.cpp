// The settings menu: the window, the pause menu and the footer.
#include "menu_internal.h"
#include "../audio_source.h"
#include "../effect_sound.h"

#include <set>

// ---------------------------------------------------------------------------------------
// the window
// ---------------------------------------------------------------------------------------
namespace rt::gfx {
namespace menu_impl {

void switchSection(int i) {
    if (i == s_section) return;
    browseClose();
    s_section = i;
    s_scrollToSel = true;
    s_confirmQuit = false;
    s_confirmReset = false;
    s_confirmLauncher = false;
    s_textEditing = false;
    s_pendingCapture = -1;
    s_pendingHotkey = -1;
    hotkeys::captureCancel();
}

// the controller's Back: down now, and whether another button went down meanwhile (menuEvent)
bool s_backDown = false, s_backChord = false;
// a short message at the top of the screen (save states)
std::string s_toast;
u64 s_toastTb = 0;
double s_toastSecs = 2.5;

// a small key cap: the button that does something here
[[maybe_unused]] void keyCap(ImDrawList* dl, ImVec2 c, const char* text, bool lit) {
    const float px = 17.f * s_ui;
    const float tw = textWidth(s_font, px, text, 1.f * s_ui);
    const ImVec2 half(std::max(tw * 0.5f + 10.f * s_ui, 20.f * s_ui), 15.f * s_ui);
    const ImVec2 a(c.x - half.x, c.y - half.y), b(c.x + half.x, c.y + half.y);
    dl->AddRectFilled(a, b, lit ? alpha(kAmber, 200) : IM_COL32(6, 22, 28, 220), 6.f * s_ui);
    dl->AddRect(a, b, lit ? kGold : alpha(kGold, 140), 6.f * s_ui, 0, 1.5f * s_ui);
    drawText(dl, s_font, px, ImVec2(c.x - tw * 0.5f, c.y - px * 0.55f), lit ? IM_COL32(0, 20, 12, 255) : kGold, text,
             1.f * s_ui);
}

// the tabs: the names across the top, the active one bright with a cyan
// underline that slides to it; LB / RB (Q / E) in small frames at the ends
float s_ulX = -1.f, s_ulW = 0.f;  // the underline (eased towards the active tab)
void tabBar() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float avail = ImGui::GetContentRegionAvail().x;
    const float h = 44.f * s_ui, capW = 58.f * s_ui, gap = 26.f * s_ui;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float tabsX = p.x + capW + gap, tabsW = avail - 2.f * (capW + gap);
    // the names at one size, smaller where all of them do not fit
    float px = 24.f * s_ui, tr = 1.5f * s_ui;
    float total = 0.f, ws[SectionCount];
    for (int i = 0; i < SectionCount; i++) total += textWidth(s_font, px, kSectionNames[i], tr);
    const float room = tabsW - gap * float(SectionCount - 1);
    if (total > room) {
        px *= room / total;
        tr *= room / total;
    }
    total = 0.f;
    for (int i = 0; i < SectionCount; i++) total += (ws[i] = textWidth(s_font, px, kSectionNames[i], tr));
    const float spread = SectionCount > 1 ? std::max(gap, (tabsW - total) / float(SectionCount - 1)) : 0.f;
    float x = tabsX + std::max(0.f, (tabsW - total - spread * float(SectionCount - 1)) * 0.5f);
    const float dt = std::min(ImGui::GetIO().DeltaTime, 0.1f);
    for (int i = 0; i < SectionCount; i++) {
        const ImVec2 a(x - spread * 0.5f, p.y), b(x + ws[i] + spread * 0.5f, p.y + h);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(b.x - a.x, h)) && s_captureRow < 0) switchSection(i);
        const bool hot = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool on = s_section == i;
        drawText(dl, s_font, px, ImVec2(x, p.y + h * 0.5f - px * 0.55f),
                 on ? kSelText : (hot ? kText : IM_COL32(110, 150, 155, 255)), kSectionNames[i], tr,
                 on ? alpha(kAmber, 40) : 0);
        if (on) {
            const float tx = x - 10.f * s_ui, tw = ws[i] + 20.f * s_ui, e = std::min(1.f, dt * 16.f);
            if (s_ulX < 0.f) s_ulX = tx, s_ulW = tw;
            s_ulX += (tx - s_ulX) * e;
            s_ulW += (tw - s_ulW) * e;
        }
        x += ws[i] + spread;
    }
    dl->AddRectFilled(ImVec2(s_ulX, p.y + h - 4.f * s_ui), ImVec2(s_ulX + s_ulW, p.y + h - 1.f * s_ui),
                      alpha(kAmber, 242));
    const float cy = p.y + h * 0.5f;
    auto cap = [&](float cx, const char* text, bool lit) {
        const float cpx = 17.f * s_ui, tw = textWidth(s_font, cpx, text, 1.f * s_ui);
        const ImVec2 a(cx - tw * 0.5f - 9.f * s_ui, cy - 14.f * s_ui), b(cx + tw * 0.5f + 9.f * s_ui, cy + 14.f * s_ui);
        if (lit) dl->AddRectFilled(a, b, alpha(kHolo, 60));
        dl->AddRect(a, b, alpha(IM_COL32(110, 165, 172, 255), 153), 0.f, 0, 1.f);
        drawText(dl, s_font, cpx, ImVec2(cx - tw * 0.5f, cy - cpx * 0.55f), IM_COL32(150, 200, 205, 255), text,
                 1.f * s_ui);
    };
    cap(p.x + capW * 0.5f, s_usingPad ? padName(lang::t("LB"), "L1") : "Q",
        s_navKey[NavPrevTab].held || ImGui::IsKeyDown(ImGuiKey_Q));
    cap(p.x + avail - capW * 0.5f, s_usingPad ? padName(lang::t("RB"), "R1") : "E",
        s_navKey[NavNextTab].held || ImGui::IsKeyDown(ImGuiKey_E));
    const float ruleY = p.y + h + 10.f * s_ui;
    dl->AddLine(ImVec2(p.x, ruleY), ImVec2(p.x + avail, ruleY), kLine, 1.f);
    ImGui::SetCursorScreenPos(ImVec2(p.x, ruleY + 12.f * s_ui));
}

// --- the pause menu, the Konami code and the secret menu --------------------------
// Back on the controller (F1 on the keyboard) opens the pause menu: a small panel, PAUSE, a red rule, red highlighted rows, what is changed
// while playing. SETTINGS there opens the full menu (B comes back). The Konami code at PRESS START
// plays the game's alert and opens the separate secret menu.
std::atomic<bool> s_exitWanted{false};  // the exit dialog asked for (the window closed, the pause menu's QUIT GAME)
bool s_pause = false;  // the pause menu is up (s_open too)
bool s_fromPause = false;  // the full menu came from the pause menu: B goes back to it
int s_pauseSel = 0;
int s_pauseConfirm = -1;  // the row waiting for its second press (restart, quit)
double s_secretT0 = -10.0;  // when the code was accepted (the animation)
KonamiSequence s_konamiKeys;
std::map<SDL_JoystickID, KonamiPad> s_konamiPads;

bool s_codecAsked = false;  // (the CODEC row: the codec, sent when the menu closes)
bool s_mapAsked = false;  // (the MAP row, the game's map - Start + B - sent when the menu closes)
double s_mapTransitionAt = -100.0;  // (when the MAP row sent the map: its opening transition, screenTransitionDraw)

// --- the full menu's footer: ---------------------------------
// RESTORE DEFAULTS, SAVE and BACK in three framed strips under the description; SAVE becomes SAVE AND RESTART when a
// change only applies at the next start (the program restarts by itself). Changes made in the full menu apply at
// once but are NOT SAVED until SAVE; leaving with them asks UNSAVED SETTINGS. SAVE THEM? - YES saves, NO puts back
// what was there when the page opened. The status (SETTINGS SAVED / RESTART NEEDED / NOT SAVED) sits at the hint
// line's right, in the old amber. Not in the launcher, the installer or the secret menu (those save at once).
settings::Settings s_snap;  // the settings when the full menu opened, or when they were last saved
bool s_unsaved = false;
int s_footConfirm = -1;  // RESTORE DEFAULTS waits for a second press
int s_prompt = 0;  // the unsaved-settings question: 0 none, 1 YES chosen, 2 NO chosen
u64 s_savedAt = 0;  // (SETTINGS SAVED, for a moment)
bool footerMode() { return !s_launcher && !s_install && !s_pause; }
void settingsSnapshot() {
    s_snap = settings::get();
    s_unsaved = false;
    s_footSel = -1;
    s_footConfirm = -1;
    s_prompt = 0;
}
// what this session started with (the first frame's settings)
const settings::Settings& bootSettings() {
    static const settings::Settings b = settings::get();
    return b;
}
// the folders of file mods switched off, in no order (off and on again only moves a name to the end); the Spanish dub's
// (voice-es) counts while that dub is the one chosen: it is not used otherwise
std::set<std::string> modsSwitchedOff(const settings::Settings& s) {
    std::set<std::string> off;
    for (size_t at = 0; at < s.modsOff.size();) {
        const size_t end = std::min(s.modsOff.find('|', at), s.modsOff.size());
        const std::string name = s.modsOff.substr(at, end - at);
        if (!name.empty() && (name != "voice-es" || s.voiceLanguage == "es")) off.insert(name);
        at = end + 1;
    }
    return off;
}
// a change that applies only at the next start: the 4x MSAA's 2x supersampling, the graphics API, the shaders
// compiled up front, the file mods, the language (the game's own text comes from the disc's files), the Spanish dub, the
// disc it starts from, the texture packs loaded up front
bool restartBound() {
    const settings::Settings &s = settings::get(), &b = bootSettings();
    return (s.msaa >= 4) != (b.msaa >= 4) || s.backend != b.backend || s.precompileShaders != b.precompileShaders ||
           (s.modsOff != b.modsOff && modsSwitchedOff(s) != modsSwitchedOff(b)) || s.language != b.language ||
           (s.voiceLanguage == "es") != (b.voiceLanguage == "es") ||
           s.startDisc != b.startDisc || s.prefetchTextures != b.prefetchTextures;
}
void secretSaveNow(settings::Settings& s) {
    settings::save();
    s_snap = s;
    s_unsaved = false;
    s_savedAt = SDL_GetTicks();
    toast(lang::t("SETTINGS SAVED"), 2.0);
    logf("menu", "secret menu: settings saved");
}
void settingsSaveNow(settings::Settings& s) {
    settings::save();
    s_snap = s;
    s_unsaved = false;
    s_savedAt = SDL_GetTicks();
    logf("menu", "settings saved%s", restartBound() ? ": restarting for what needs the next start" : "");
    if (restartBound()) resetGame();
}
// NO: what was there when the page opened (or was last saved)
void settingsRevert(settings::Settings& s) {
    const bool tex = s.customTextures != s_snap.customTextures || s.pliskinFace != s_snap.pliskinFace ||
                     s.codecFaces != s_snap.codecFaces || s.skin1998 != s_snap.skin1998 ||
                     s.texturesFolder != s_snap.texturesFolder || s.language != s_snap.language;
    const bool icon = s.icon != s_snap.icon;
    s = s_snap;
    s_unsaved = false;
    applyDisplaySettings();
    if (tex) mods::reloadTexMods();
    if (icon) iconApply(s.icon, false);
    logf("menu", "settings: the unsaved changes put back");
}
// RESTORE DEFAULTS: the package's settings (its preset), the discs and the language kept; saved, then a restart
void settingsDefaults(settings::Settings& s) {
    settings::Settings d;
    d.discPath = s.discPath;
    d.disc2Path = s.disc2Path;
    d.language = s.language;
    d.voiceLanguage = s.voiceLanguage;
    d.ps1Voices = s.ps1Voices;
    d.ps1Effects = s.ps1Effects;
    d.launcher = s.launcher;
    d.skipLogos = s.skipLogos;
    d.startDisc = s.startDisc;
    d.achievements = s.achievements;
    d.raUser = s.raUser;
    d.raToken = s.raToken;
    d.mantisCard = s.mantisCard;
    d.mantisSaves = s.mantisSaves;
    // (the player's saves: where the memory card goes to other computers, and the save states' rows)
    d.saveSync = s.saveSync;
    d.saveSyncFolder = s.saveSyncFolder;
    d.saveStates = s.saveStates;
    d.stateSlot = s.stateSlot;
    d.contentOffered = s.contentOffered;
    d.preset = s.preset;
    if (s.preset >= 1) applyPreset(d, s.preset);
    s = d;
    logf("menu", "settings: restored to the defaults (preset %d)", s.preset);
    settings::save();
    resetGame();
}
// leaving the full menu (B, BACK, Esc, F1, the controller's Back) with unsaved changes asks first; false: asked
bool s_promptClose = false;  // the question held a close of the whole menu (not a step back to the pause menu)
bool settingsMayLeave(bool closeAll) {
    if ((!footerMode() && !s_secret) || !s_unsaved || s_prompt) return !s_prompt;
    s_prompt = 1;
    s_promptClose = closeAll;
    logf("menu", "settings: unsaved changes - the question (YES saves, NO puts them back)");
    return false;
}
// the question answered: YES saves (and restarts when a change needs it), NO puts back; then the leave it held.
// false: the menu closes
bool promptAnswer(settings::Settings& s) {
    const bool yes = s_prompt == 1;
    s_prompt = 0;
    logf("menu", "settings: the unsaved question - %s", yes ? "YES" : "NO");
    if (yes) settingsSaveNow(s);
    else settingsRevert(s);
    if (s_promptClose || !s_fromPause) return false;
    s_pause = true;
    s_secret = false;
    if (s_section >= SectionCount) s_section = Graphics;
    return true;
}
const char* footerHelp() {
    if (s_footSel == 0)
        return lang::t(
            "Back to the package's settings (the discs, the language and the RetroAchievements account stay), "
            "save and restart the game.");
    if (s_footSel == 1)
        return restartBound() ? lang::t("Save and restart the game by itself to apply what needs a restart.")
                              : lang::t("Save the settings. Nothing that changed needs a restart.");
    return lang::t("Back to where you came from. Unsaved changes are asked about.");
}

// the game's "!": DSP ADPCM from bank001 (the disc's shared/audio/banks), decoded once on a worker
std::atomic<int> s_alertState{0};  // 0 not loaded, 1 loading, 2 ready, 3 not found
std::vector<int16_t> s_alertPcm;  // stereo, interleaved
int s_alertRate = 0;
SDL_AudioStream* s_alertStream = nullptr;
std::atomic<bool> s_alertWanted{false};  // asked for while it was loading (played as soon as it is ready)

std::vector<int16_t> dspDecode(const std::string& spd, u32 startNib, u32 endNib, const int16_t* coefs) {
    std::vector<int16_t> out;
    int h1 = 0, h2 = 0;
    for (u32 n = startNib; n <= endNib;) {
        if (n % 16 < 2) {
            n += 2 - n % 16;
            continue;
        }
        const size_t fr = n / 16;
        if (fr * 8 + 8 > spd.size()) break;
        const u8 ps = u8(spd[fr * 8]);
        const int pred = (ps >> 4) & 7, scale = 1 << (ps & 15);
        const int c1 = coefs[2 * pred], c2 = coefs[2 * pred + 1];
        const u8 byte = u8(spd[fr * 8 + (n % 16) / 2]);
        int nib = n % 2 == 0 ? byte >> 4 : byte & 15;
        if (nib >= 8) nib -= 16;
        int v = (nib * scale * 2048 + 1024 + c1 * h1 + c2 * h2) >> 11;
        v = std::clamp(v, -32768, 32767);
        out.push_back(int16_t(v));
        h2 = h1;
        h1 = v;
        n++;
    }
    return out;
}

void alertLoad(std::string path) {
    std::string err, spt, spd;
    auto img = disc::open(path, err);
    if (!img || !disc::readFile(*img, "shared/audio/banks/bank001.spt", spt, err) ||
        !disc::readFile(*img, "shared/audio/banks/bank001.spd", spd, err) || spt.size() < 4) {
        logf("menu", "secret menu: the game's alert sound not found (%s)", err.c_str());
        s_alertState = 3;
        return;
    }
    auto be32 = [&](size_t o) {
        return u32(u8(spt[o])) << 24 | u32(u8(spt[o + 1])) << 16 | u32(u8(spt[o + 2])) << 8 | u32(u8(spt[o + 3]));
    };
    const u32 count = be32(0);
    const size_t coefBase = 4 + size_t(count) * 28;
    std::vector<int16_t> ch[2];
    int rate = 0;
    for (int k = 0; k < 2; k++) {
        const u32 i = 218 + u32(k);
        if (i >= count || coefBase + (i + 1) * 46 > spt.size()) break;
        const size_t r = 4 + size_t(i) * 28;
        rate = int(be32(r + 4));
        int16_t coefs[16];
        for (int c = 0; c < 16; c++)
            coefs[c] = int16_t(u16(u8(spt[coefBase + i * 46 + 2 * c])) << 8 | u8(spt[coefBase + i * 46 + 2 * c + 1]));
        ch[k] = dspDecode(spd, be32(r + 20), be32(r + 16), coefs);
    }
    if (ch[0].empty() || rate <= 0) {
        logf("menu", "secret menu: the game's alert sound could not be read");
        s_alertState = 3;
        return;
    }
    if (ch[1].empty()) ch[1] = ch[0];
    const size_t n = std::min(ch[0].size(), ch[1].size());
    s_alertPcm.resize(n * 2);
    for (size_t i = 0; i < n; i++) {
        s_alertPcm[2 * i] = ch[0][i];
        s_alertPcm[2 * i + 1] = ch[1][i];
    }
    s_alertRate = rate;
    logf("menu", "secret menu: the game's alert sound, %zu samples at %d Hz", n, rate);
    s_alertState = 2;
    // the first time the code was finished, the sound was only being loaded and never played: play it now
    if (s_alertWanted.exchange(false)) alertPlay();
}

void alertPlay() {
    if (envFlag("MGSTT_NO_AUDIO")) return;  // (tests: silent)
    if (s_alertState == 0) {
        std::string path = s_discPath.empty() ? settings::get().discPath : s_discPath;
        if (path.empty()) {
            s_alertState = 3;
            return;
        }
        s_alertState = 1;
        s_alertWanted = true;
        std::thread(alertLoad, path).detach();
        return;
    }
    if (s_alertState == 1) {
        s_alertWanted = true;
        return;
    }
    if (s_alertState != 2) return;
    if (!s_alertStream) {
        SDL_AudioSpec spec{SDL_AUDIO_S16, 2, s_alertRate};
        s_alertStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!s_alertStream) {
            logf("menu", "secret menu: no audio stream for the alert (%s)", SDL_GetError());
            s_alertState = 3;
            return;
        }
        SDL_ResumeAudioStreamDevice(s_alertStream);
    }
    const float v = float(std::clamp(settings::get().volume, 0, 100)) / 100.f;
    SDL_SetAudioStreamGain(s_alertStream, v * v);
    SDL_ClearAudioStream(s_alertStream);
    SDL_PutAudioStreamData(s_alertStream, s_alertPcm.data(), int(s_alertPcm.size() * sizeof(int16_t)));
}

// the "!" loaded ahead (the Konami code's first key), not played
void alertPreload() {
    if (s_alertState != 0 || envFlag("MGSTT_NO_AUDIO")) return;
    const std::string path = s_discPath.empty() ? settings::get().discPath : s_discPath;
    if (path.empty()) return;
    s_alertState = 1;
    std::thread(alertLoad, path).detach();
}

// The exit dialog's PSX sounds with the ps1-menu-se mod on:
// the PlayStation game's "!" (SE 83) as it opens, its gunshot (SE 102) on OK. false: not there (the game's own then).
// With PSX SOUND EFFECTS on (effect_sound.h) the "!" is that game's too, the mod or no mod.
std::vector<int16_t> s_psxSe[2];
int s_psxSeState = 0;  // 0 not tried, 1 ready, 2 off or missing
SDL_AudioStream* s_psxSeStream = nullptr;
bool psxSePlay(int which) {
    if (s_psxSeState == 0) {
        s_psxSeState = 2;
        if (psxMenuSeOn() && psxMenuSePcm("ps1se_083.wav", s_psxSe[0]) && psxMenuSePcm("ps1se_102.wav", s_psxSe[1]))
            s_psxSeState = 1;
        logf("menu", "exit dialog: PSX sounds %s", s_psxSeState == 1 ? "ready" : "off");
    }
    std::vector<int16_t> alert;
    if (which == 0 && audiosource::effects())
        if (const EffectSound* e = effectSoundNumber(83))
            for (const s16 x : e->samples) alert.insert(alert.end(), 2, x);
    if (s_psxSeState != 1 && alert.empty()) return false;
    if (envFlag("MGSTT_NO_AUDIO")) return true;  // (tests: silent)
    if (!s_psxSeStream) {
        SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 32000};
        s_psxSeStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!s_psxSeStream) return false;
        SDL_ResumeAudioStreamDevice(s_psxSeStream);
    }
    const float v = float(std::clamp(settings::get().volume, 0, 100)) / 100.f;
    SDL_SetAudioStreamGain(s_psxSeStream, v * v);
    SDL_ClearAudioStream(s_psxSeStream);
    const std::vector<int16_t>& play = alert.empty() ? s_psxSe[which] : alert;
    SDL_PutAudioStreamData(s_psxSeStream, play.data(), int(play.size() * sizeof(int16_t)));
    return true;
}

// the game's own menu sounds on our menus' actions: bank001 196 = cursor (moves, tabs, values),
// 195 = back, 197 = confirm, read from the disc like the "!"; with the ps1-menu-se mod on, the PlayStation cursor and back
// in place of 196/195 - exactly what the game's title menus do then (hw/ax_dsp.cpp psxse). With PSX SOUND EFFECTS on, all
// three are the PlayStation's, from that moment on. MGSTT_MENU_SE=0: silent as before.
enum MenuSe { SeCursor, SeBack, SeConfirm, SeCount };
struct MenuSePcm {
    std::vector<int16_t> pcm;  // interleaved when stereo
    int rate = 0, channels = 1;
};
MenuSePcm s_menuSe[SeCount];
std::atomic<int> s_menuSeState{0};  // 0 not loaded, 1 loading, 2 ready, 3 not there
SDL_AudioStream* s_menuSeStream = nullptr;

void menuSeLoad(std::string path) {
    std::string err, spt, spd;
    auto img = disc::open(path, err);
    if (!img || !disc::readFile(*img, "shared/audio/banks/bank001.spt", spt, err) ||
        !disc::readFile(*img, "shared/audio/banks/bank001.spd", spd, err) || spt.size() < 4) {
        logf("menu", "menu sounds: bank001 not found (%s)", err.c_str());
        s_menuSeState = 3;
        return;
    }
    auto be32 = [&](size_t o) {
        return u32(u8(spt[o])) << 24 | u32(u8(spt[o + 1])) << 16 | u32(u8(spt[o + 2])) << 8 | u32(u8(spt[o + 3]));
    };
    const u32 count = be32(0);
    const size_t coefBase = 4 + size_t(count) * 28;
    const u32 ids[SeCount] = {196, 195, 197};
    for (int k = 0; k < SeCount; k++) {
        const u32 i = ids[k];
        if (i >= count || coefBase + (i + 1) * 46 > spt.size()) continue;
        const size_t r = 4 + size_t(i) * 28;
        int16_t coefs[16];
        for (int c = 0; c < 16; c++)
            coefs[c] = int16_t(u16(u8(spt[coefBase + i * 46 + 2 * c])) << 8 | u8(spt[coefBase + i * 46 + 2 * c + 1]));
        s_menuSe[k].pcm = dspDecode(spd, be32(r + 20), be32(r + 16), coefs);
        s_menuSe[k].rate = int(be32(r + 4));
        s_menuSe[k].channels = 1;
    }
    const bool psx = psxMenuSeOn();
    if (psx) {
        const char* files[2] = {"ps1se_031.wav", "ps1se_033.wav"};
        for (int k = 0; k < 2; k++) {
            std::vector<int16_t> lr;
            if (psxMenuSePcm(files[k], lr) && !lr.empty()) s_menuSe[k] = MenuSePcm{std::move(lr), 32000, 2};
        }
    }
    logf("menu", "menu sounds: cursor %zu, back %zu, confirm %zu samples (%s)", s_menuSe[0].pcm.size(),
         s_menuSe[1].pcm.size(), s_menuSe[2].pcm.size(),
         psx ? "the PlayStation cursor and back: ps1-menu-se on" : "the game's own");
    s_menuSeState = 2;
}

// true: ready; the first call (the menu's first frame) starts reading them, so the first move already sounds
bool menuSeReady() {
    static const bool off =
        (rt::envGet("MGSTT_MENU_SE") && atoi(rt::envGet("MGSTT_MENU_SE")) == 0) || envFlag("MGSTT_NO_AUDIO");
    if (off) return false;
    if (s_menuSeState == 0) {
        const std::string path = s_discPath.empty() ? settings::get().discPath : s_discPath;
        if (path.empty()) return false;  // (the launcher before a disc is chosen: tried again later)
        s_menuSeState = 1;
        std::thread(menuSeLoad, path).detach();
    }
    return s_menuSeState == 2;
}

void menuSePlay(MenuSe which) {
    if (!menuSeReady()) return;
    static constexpr int kTheirs[SeCount] = {31, 33, 32};  // the PlayStation's cursor, exit and select
    const EffectSound* const theirs = audiosource::effects() ? effectSoundNumber(kTheirs[which]) : nullptr;
    const MenuSePcm& own = s_menuSe[which];
    const std::vector<int16_t>& pcm = theirs ? theirs->samples : own.pcm;
    const int rate = theirs ? 32000 : own.rate, channels = theirs ? 1 : own.channels;
    if (pcm.empty() || rate <= 0) return;
    const SDL_AudioSpec spec{SDL_AUDIO_S16, channels, rate};
    if (!s_menuSeStream) {
        s_menuSeStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!s_menuSeStream) {
            logf("menu", "menu sounds: no audio stream (%s)", SDL_GetError());
            s_menuSeState = 3;
            return;
        }
        SDL_ResumeAudioStreamDevice(s_menuSeStream);
    }
    const auto& st = settings::get();
    const float v = float(std::clamp(st.volume, 0, 100)) / 100.f,
                e = float(std::clamp(st.volumeEffects, 0, 100)) / 100.f;
    SDL_ClearAudioStream(s_menuSeStream);  // (a new move cuts the last one short, as the game's menus do)
    SDL_SetAudioStreamFormat(s_menuSeStream, &spec, nullptr);
    SDL_SetAudioStreamGain(s_menuSeStream, v * v * e * e);
    SDL_PutAudioStreamData(s_menuSeStream, pcm.data(), int(pcm.size() * sizeof(int16_t)));
}

// this frame's menu actions -> their sound (after pollNav). confirm=false: the caller has its own (the exit dialog)
void menuNavSounds(bool confirm) {
    if (!menuSeReady()) return;
    if (s_nav[NavBack]) menuSePlay(SeBack);
    else if (confirm && s_nav[NavAccept]) menuSePlay(SeConfirm);
    else if (s_nav[NavUp] || s_nav[NavDown] || s_nav[NavLeft] || s_nav[NavRight] || s_nav[NavPrevTab] ||
             s_nav[NavNextTab])
        menuSePlay(SeCursor);
}

void secretOpen() {
    logf("menu", "PRESS START: Konami secret menu opened");
    s_secret = true;
    s_pause = false;
    s_fromPause = false;
    s_section = Cheats;
    secretSelect(SecretPage::Main);
    s_scrollToSel = true;
    s_secretT0 = double(SDL_GetTicks()) / 1000.0;
    alertPlay();
}

// the text placement: the letters' caps centred on cy
float capTop(float px) {
    const float asc = s_font ? std::round(s_font->Ascent) : kFontPx * 0.8f;
    return (asc - kMgsCap * kFontPx) / kFontPx * px;
}
void textMid(ImDrawList* dl, ImFont* font, float px, float x, float cy, ImU32 col, const char* text, float room = 0.f,
             float tracking = 0.f, ImU32 glow = 0) {
    if (room > 0.f) {
        const float w = textWidth(font, px, text, tracking);
        if (w > room && w > 0.f) {
            tracking *= room / w;
            px *= room / w;
        }
    }
    drawText(dl, font, px, ImVec2(x, cy - capTop(px) - kMgsCap * px * 0.5f), col, text, tracking, glow);
}

// The own text placement, 1:1: its bitmap Options letters were drawn
// h pixels tall per 14-row cell from the cell's top y; the same letters are
// s_font's (mgsGlyphsAdd), so h becomes the size whose capitals are as tall and the cell's top gives their middle.
float oldPx(float h) { return h * float(s_mgsBase - s_mgsCapTop) / (14.f * kMgsCap); }
float oldWidth(float h, const char* text) { return textWidth(s_font, oldPx(h), text); }
void oldText(ImDrawList* dl, float k, ImVec2 o, float x, float y, float h, const char* text, ImU32 col, float fit) {
    const float px = oldPx(h) * k * fit;
    const float cy = o.y + (y + (float(s_mgsCapTop) + float(s_mgsBase - s_mgsCapTop) * 0.5f) * h / 14.f) * k;
    drawText(dl, s_font, px, ImVec2(o.x + x * k, cy - capTop(px) - kMgsCap * px * 0.5f), col, text);
}

// The pause menu with its sliders, 1:1:
// the 1280x720 canvas at one scale, the 800x576 panel at 240,72, PAUSE 34 tall, the red rule, rows 21 tall every 40
// (36 when they would not fit), the red band and bar on the selected row, the values right-aligned, the sliders'
// tracks, the hint 16 tall). Its rows are the old ones this port has (no brightness, fog or VSYNC here), plus the
// save states (when on) and SETTINGS (the full menu). QUIT GAME opens the exit dialog, as it did. Returns false
// when it closed.
int s_pauseTold = -100;  // (automated runs) the frame the panel was last drawn in
struct PauseRow {
    int id;
    const char* label;
};
enum {
    PResume,
    PCodec,
    PMap,
    PSave,
    PLoad,
    PSlot,
    PPort,
    PVolume,
    PFog,
    PSubs,
    PCamera,
    PFps,
    PBezel,
    PSettings,
    PReport,
    PMenu,
    PQuit
};
namespace {
void pauseRows(settings::Settings& s, std::vector<PauseRow>& rows) {
    rows.push_back({PResume, "RESUME"});
    // the controller's Back opens this menu: the MGS2 layout's codec (its View) is here, in play
    if (s.buttonLayout == 0 && gameInPlay()) rows.push_back({PCodec, "CODEC"});
    // the game's map, in play (its Start + B, sent as the menu closes)
    if (gameInPlay()) rows.push_back({PMap, "MAP"});
    if (s.saveStates) {
        rows.push_back({PSave, "SAVE STATE"});
        rows.push_back({PLoad, "LOAD STATE"});
        rows.push_back({PSlot, "SLOT"});
    }
    // GAME's Controller
    // port here too: Psycho Mantis' fight is changed to port 2 without leaving the game (settings::controllerPort)
    rows.push_back({PPort, "CONTROLLER PORT"});
    rows.push_back({PVolume, "VOLUME"});
    rows.push_back({PSubs, "SUBTITLES"});
    if (input::cameraModOn()) rows.push_back({PCamera, "CAMERA"});
    rows.push_back({PFps, "FPS COUNTER"});
    if (s.aspect == settings::Aspect::R4_3) rows.push_back({PBezel, "4:3 BEZEL"});
    rows.push_back({PSettings, "SETTINGS"});
    if (reportPossible()) rows.push_back({PReport, "REPORT A PROBLEM"});
    rows.push_back({PMenu, "RETURN TO MAIN MENU"});
    rows.push_back({PQuit, "QUIT GAME"});
}

// glass: a dark teal pane, lighter at the top, a sheen over its upper part, a fine frost
void drawPausePanel(float k, const ImVec2& o, ImDrawList* dl, float since, float ease, auto& A, float pw, float ph,
                    float px, float py, auto& P) {
    dl->AddRectFilledMultiColor(P(px, py), P(px + pw, py + ph), A(IM_COL32(14, 30, 34, 214), ease),
                                A(IM_COL32(14, 30, 34, 214), ease), A(IM_COL32(2, 9, 11, 228), ease),
                                A(IM_COL32(2, 9, 11, 228), ease));
    dl->AddRectFilledMultiColor(P(px, py), P(px + pw, py + ph * 0.42f), A(IM_COL32(190, 235, 235, 20), ease),
                                A(IM_COL32(190, 235, 235, 20), ease), A(IM_COL32(190, 235, 235, 0), ease),
                                A(IM_COL32(190, 235, 235, 0), ease));
    {
        static float grain[260][3];
        static bool made = false;
        if (!made) {
            made = true;
            u32 r = 0x9E3779B9u;
            for (auto& g : grain)
                for (float& v : g) {
                    r ^= r << 13, r ^= r >> 17, r ^= r << 5;
                    v = float(r % 10000u) / 10000.f;
                }
        }
        for (const auto& g : grain)
            dl->AddRectFilled(P(px + 4.f + g[0] * (pw - 8.f), py + 4.f + g[1] * (ph - 8.f)),
                              P(px + 5.2f + g[0] * (pw - 8.f), py + 5.2f + g[1] * (ph - 8.f)),
                              A(IM_COL32(200, 240, 240, 10 + int(g[2] * 14.f)), ease));
    }
    // the FOX HOUND mark in the middle, modest and faint
    {
        int fw = 0, fh = 0;
        if (const ImTextureID fox = foxhoundTexture(fw, fh); fox && fw > 0 && fh > 0) {
            const float sh = ph * 0.46f, sw = sh * float(fw) / float(fh);
            const float fx = px + (pw - sw) * 0.5f, fy = py + 76.f + (ph - 76.f - 44.f - sh) * 0.5f;
            dl->AddImage(fox, P(fx, fy), P(fx + sw, fy + sh), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f),
                         A(IM_COL32(120, 170, 175, 26), ease));
        }
    }
    // the frame: teal edges, a lighter top edge, red corner marks
    const ImU32 edge = A(IM_COL32(120, 165, 165, 220), ease);
    dl->AddRectFilled(P(px, py), P(px + pw, py + 1.2f), A(IM_COL32(170, 215, 215, 235), ease));
    dl->AddRectFilled(P(px, py + ph - 1.2f), P(px + pw, py + ph), edge);
    dl->AddRectFilled(P(px, py), P(px + 1.2f, py + ph), edge);
    dl->AddRectFilled(P(px + pw - 1.2f, py), P(px + pw, py + ph), edge);
    {
        const ImU32 red = A(IM_COL32(210, 30, 30, 235), ease);
        const float L = 22.f, w = 2.4f;
        const float xs[2] = {px, px + pw}, ys[2] = {py, py + ph};
        for (int cx = 0; cx < 2; cx++)
            for (int cy = 0; cy < 2; cy++) {
                const float x = xs[cx], y = ys[cy], sx = cx ? -1.f : 1.f, sy = cy ? -1.f : 1.f;
                dl->AddRectFilled(P(std::min(x, x + sx * L), std::min(y, y + sy * w)),
                                  P(std::max(x, x + sx * L), std::max(y, y + sy * w)), red);
                dl->AddRectFilled(P(std::min(x, x + sx * w), std::min(y, y + sy * L)),
                                  P(std::max(x, x + sx * w), std::max(y, y + sy * L)), red);
            }
    }
    {
        const char* title = lang::t("PAUSE");
        const float th = 34.f;
        oldText(dl, k, o, 640.f - oldWidth(th, title) * 0.5f, py + 22.f, th, title,
                A(IM_COL32(214, 236, 236, 255), ease));
    }
    // the red rule, and a light running along it as the menu opens
    dl->AddRectFilled(P(px + 30.f, py + 68.f), P(px + pw - 30.f, py + 70.f), A(IM_COL32(150, 12, 12, 230), ease));
    if (since < 0.6f) {
        const float u = std::clamp(since / 0.45f, 0.f, 1.f), cx = px + 30.f + (pw - 60.f) * u, half = 70.f;
        const float fade = 1.f - std::clamp((since - 0.45f) / 0.15f, 0.f, 1.f);
        dl->AddRectFilledMultiColor(P(cx - half, py + 67.f), P(cx, py + 71.f), A(IM_COL32(255, 120, 120, 0), 1.f),
                                    A(IM_COL32(255, 170, 170, 230), fade), A(IM_COL32(255, 170, 170, 230), fade),
                                    A(IM_COL32(255, 120, 120, 0), 1.f));
        dl->AddRectFilledMultiColor(P(cx, py + 67.f), P(cx + half * 0.4f, py + 71.f),
                                    A(IM_COL32(255, 170, 170, 230), fade), A(IM_COL32(255, 120, 120, 0), 1.f),
                                    A(IM_COL32(255, 120, 120, 0), 1.f), A(IM_COL32(255, 170, 170, 230), fade));
    }
}

void pauseRowValue(settings::Settings& s, std::vector<PauseRow>& rows, const char* (&onoff)[2], int i, bool on,
                   std::string& v, int& slider, int& at) {
    switch (rows[size_t(i)].id) {
    case PVolume:
        v = std::to_string(s.volume) + "%";
        slider = 1, at = s.volume;
        break;
    case PSubs: v = std::string("< ") + onoff[s.subtitlesVisible ? 1 : 0] + " >"; break;
    case PCamera:
        v = std::string("< ") + lang::t(cameraPickName(cameraPicked())) + " >";
        break;
    case PFps:
        v = std::string("< ") + (!s.showFps ? onoff[0] : lang::t(s.fpsCorner == 1 ? "TOP LEFT" : "TOP RIGHT")) +
            " >";
        break;
    case PBezel:
        v = std::string("< ") + lang::t(kBezelNames[std::clamp(s.bezel, 0, kBezelCount - 1)]) + " >";
        break;
    case PSave:
        if (on && s_pauseConfirm == i) v = lang::t("A: CONFIRM");
        break;
    case PSlot: {
        const std::string holds = state::slotInfo(s.stateSlot);
        v = "< " + std::to_string(s.stateSlot) + "   " + (holds.empty() ? std::string(lang::t("EMPTY")) : holds) + " >";
        break;
    }
    case PPort: {
        static const char* const kPorts[] = {"PORT 1", "PORT 2", "PORT 3", "PORT 4"};
        v = std::string("< ") + lang::t(kPorts[std::clamp(s.controllerPort, 1, 4) - 1]) + " >";
        break;
    }
    case PMenu:
        if (on && s_pauseConfirm == i) v = lang::t("A: CONFIRM");
        break;
    default: break;
    }
}

// what the selected row does (press: its button; dx: left or right)
std::optional<bool> pauseAct(settings::Settings& s, int dx, int heldDx, bool press, int id) {
    switch (id) {
    case PResume:
        if (press) return false;
        break;
    case PReport:  // (the game stays paused behind the report's window)
        if (press) reportStart();
        break;
    case PCodec:
        if (press) {
            s_codecAsked = true;
            return false;
        }
        break;
    case PMap:
        if (press) {
            s_mapAsked = true;
            return false;
        }
        break;
    case PSave:
        if (press) {
            if (state::slotTaken(s.stateSlot) && s_pauseConfirm != s_pauseSel) {
                s_pauseConfirm = s_pauseSel;
                break;
            }
            s_pauseConfirm = -1;
            state::request(state::Op::Save, s.stateSlot);
            return false;
        }
        break;
    case PLoad:
        if (press) {
            state::request(state::Op::Load, s.stateSlot);
            return false;
        }
        break;
    case PSlot:
        if (dx || press) {
            s.stateSlot = (s.stateSlot - 1 + (dx < 0 ? state::kSlots - 1 : 1)) % state::kSlots + 1;
            s_changed = true;
        }
        break;
    case PPort:
        if (dx || press) {
            s.controllerPort = (std::clamp(s.controllerPort, 1, 4) - 1 + (dx < 0 ? 3 : 1)) % 4 + 1;
            s_changed = true;
            logf("menu", "pause: controller on port %d", s.controllerPort);
        }
        break;
    case PVolume:
        if (heldDx) {
            s.volume = std::clamp(s.volume + heldDx * 5, 0, 100);
            s_changed = true;
        }
        break;
    case PFog:
        if (heldDx) {
            s.fogStrength = std::clamp(s.fogStrength + heldDx * 5, 0, 100);
            s_changed = true;
        }
        break;
    case PSubs:
        if (dx || press) {
            s.subtitlesVisible = !s.subtitlesVisible;
            s_changed = true;
        }
        break;
    case PCamera:  // (seen as the game goes on: it is held meanwhile)
        if (dx || press) cameraPick(cameraBeside(cameraPicked(), dx < 0 ? -1 : 1), "pause menu");
        break;
    case PFps:  // off, top right, top left
        if (dx || press) {
            int st = !s.showFps ? 0 : s.fpsCorner == 0 ? 1 : 2;
            st = (st + (dx < 0 ? 2 : 1)) % 3;
            s.showFps = st != 0;
            if (st) s.fpsCorner = st - 1;
            s_changed = true;
        }
        break;
    case PBezel:
        if (dx || press) {
            s.bezel = (s.bezel + (dx < 0 ? kBezelCount - 1 : 1)) % kBezelCount;
            s_changed = true;
        }
        break;
    case PSettings:
        if (press) {
            s_pause = false;
            s_fromPause = true;
            if (s_section >= SectionCount) s_section = Graphics;
            s_scrollToSel = true;
            settingsSnapshot();
        }
        break;
    case PMenu:  // (a second A: the game starts over, at the title)
        if (press) {
            if (s_pauseConfirm != s_pauseSel) {
                s_pauseConfirm = s_pauseSel;
            } else {
                logf("menu", "pause: back to the main menu (the game starts over, at the title screen)");
                resetGame(false, true);
                return false;
            }
        }
        break;
    case PQuit:  // (the exit dialog, as the window's X)
        if (press) {
            logf("menu", "pause: quit game - the exit dialog");
            s_exitWanted = true;
            return false;
        }
        break;
    default: break;
    }
    return std::nullopt;
}
}  // namespace

bool drawPause(settings::Settings& s, float t) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 disp = io.DisplaySize;
    const float k = std::min(disp.x / 1280.f, disp.y / 720.f);
    const ImVec2 o((disp.x - 1280.f * k) * 0.5f, (disp.y - 720.f * k) * 0.5f);
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // the opening: 0.22 s from the first frame it is drawn again (a frame's gap: it was closed)
    static int lastFrame = -100;
    static double openedAt = 0.0;
    const int frame = ImGui::GetFrameCount();
    if (frame - lastFrame > 2) openedAt = ImGui::GetTime();
    lastFrame = frame;
    const float since = float(ImGui::GetTime() - openedAt);
    const float e0 = std::clamp(since / 0.22f, 0.f, 1.f);
    const float ease = 1.f - (1.f - e0) * (1.f - e0) * (1.f - e0);
    auto A = [](ImU32 c, float f) {  // (a colour with its alpha scaled)
        const u32 a = u32(std::clamp(float(c >> 24) * f, 0.f, 255.f));
        return (c & 0x00FFFFFFu) | (a << 24);
    };
    dl->AddRectFilled(ImVec2(0, 0), disp, A(IM_COL32(0, 0, 0, 150), ease));

    std::vector<PauseRow> rows;
    pauseRows(s, rows);
    const int n = int(rows.size());
    s_pauseSel = std::clamp(s_pauseSel, 0, n - 1);

    const bool accept = s_nav[NavAccept];
    if (s_nav[NavBack]) return false;
    if (s_nav[NavUp] || s_nav[NavDown]) {
        s_pauseSel = (s_pauseSel + (s_nav[NavUp] ? n - 1 : 1)) % n;
        s_pauseConfirm = -1;
    }
    if (automatedRun()) {  // (the lab's scripts go by the row's name)
        static std::string told;
        const std::string now = std::string(rows[size_t(s_pauseSel)].label) + (s_pauseConfirm == s_pauseSel ? ", asked again" : "");
        if (told != now || frame - s_pauseTold > 2) logf("menu", "pause: on %s", now.c_str()), told = now;
        s_pauseTold = frame;
    }

    // the panel: as tall as its rows (the hint never meets the last one), centred; it rises 10 px as it opens
    const float pitch = n > 11 ? std::min(36.f, 500.f / float(n - 1)) : 40.f, h = 21.f;
    const float pw = 800.f, ph = std::min(680.f, 88.f + float(n - 1) * pitch + h + 7.f + 64.f);
    const float px = 240.f, py = (720.f - ph) * 0.5f + (1.f - ease) * 10.f;
    auto P = [&](float x, float y) { return ImVec2(o.x + x * k, o.y + y * k); };
    drawPausePanel(k, o, dl, since, ease, A, pw, ph, px, py, P);
    const char* onoff[2] = {lang::t("OFF"), lang::t("ON")};
    int clicked = -1, clickDir = 0;
    for (int i = 0; i < n; i++) {
        // (the rows come in one after another, each 15 ms after the one above, sliding 14 px from the left)
        const float re = std::clamp((since - 0.04f - 0.015f * float(i)) / 0.16f, 0.f, 1.f);
        const float ra = 1.f - (1.f - re) * (1.f - re), slide = (1.f - ra) * -14.f;
        const float y = py + 88.f + float(i) * pitch;
        const ImVec2 a = P(px + 18.f, y - 7.f), b = P(px + pw - 18.f, y + h + 7.f);
        if ((io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f) && ImGui::IsMouseHoveringRect(a, b, false))
            s_pauseSel = i;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(a, b, false)) {
            clicked = i;
            clickDir = io.MousePos.x < (a.x + b.x) * 0.5f ? -1 : 1;
        }
        const bool on = i == s_pauseSel;
        if (on) {  // (the red band fades to the right: glass behind it)
            dl->AddRectFilledMultiColor(a, b, A(IM_COL32(120, 0, 0, 170), ra), A(IM_COL32(120, 0, 0, 60), ra),
                                        A(IM_COL32(120, 0, 0, 60), ra), A(IM_COL32(120, 0, 0, 170), ra));
            dl->AddRectFilled(a, P(px + 22.f, y + h + 7.f), A(IM_COL32(200, 24, 24, 240), ra));
        }
        const ImU32 c = A(on ? IM_COL32(255, 236, 236, 255) : IM_COL32(150, 200, 200, 255), ra);
        const float lx = px + 44.f + slide;
        std::string v;
        int slider = 0, lo = 0, hi = 100, at = 0;
        pauseRowValue(s, rows, onoff, i, on, v, slider, at);
        const char* label = lang::t(rows[size_t(i)].label);
        if (slider) {  // the label, a track with its fill and knob, the number at the right
            // (the old volume went to 150%: its knob never reached the number; ours ends at 100%, so the track stops
            // short of the number when they would touch)
            const float vw = oldWidth(h, v.c_str()), x0 = px + pw - 300.f,
                        x1 = std::min(px + pw - 120.f, px + pw - 44.f - vw - 16.f);
            const float cy = y + h * 0.5f;
            const float frac = std::clamp(hi > lo ? float(at - lo) / float(hi - lo) : 0.f, 0.f, 1.f);
            const float lw = oldWidth(h, label), room = x0 - 24.f - (px + 44.f),
                        f = lw > room && lw > 0.f ? room / lw : 1.f;
            oldText(dl, k, o, lx, y, h, label, c, f);
            dl->AddRectFilled(P(x0, cy - 2.f), P(x1, cy + 2.f), A(IM_COL32(60, 40, 40, 220), ra));
            dl->AddRectFilled(P(x0, cy - 2.f), P(x0 + (x1 - x0) * frac, cy + 2.f),
                              A(on ? IM_COL32(230, 40, 40, 240) : IM_COL32(170, 60, 60, 240), ra));
            dl->AddRectFilled(P(x0 + (x1 - x0) * frac - 4.f, cy - 9.f), P(x0 + (x1 - x0) * frac + 4.f, cy + 9.f),
                              A(on ? IM_COL32(255, 236, 236, 255) : IM_COL32(150, 200, 200, 200), ra));
            oldText(dl, k, o, px + pw - 44.f - vw, y, h, v.c_str(), c);
        } else {  // the label and the value share the row; when they do not fit both narrow together
            const float lw = oldWidth(h, label), vw = v.empty() ? 0.f : oldWidth(h, v.c_str());
            const float room = pw - 88.f - (v.empty() ? 0.f : 24.f),
                        f = lw + vw > room && lw + vw > 0.f ? room / (lw + vw) : 1.f;
            oldText(dl, k, o, lx, y, h, label, c, f);
            if (!v.empty()) oldText(dl, k, o, px + pw - 44.f - vw * f, y, h, v.c_str(), c, f);
        }
    }
    {
        const char* hint =
            s_pauseConfirm >= 0 && rows[size_t(s_pauseSel)].id == PSave ? lang::t("THE STATE IN THIS SLOT IS REPLACED")
            : s_pauseConfirm >= 0 ? lang::t("UNSAVED PROGRESS IS LOST")
            : rows[size_t(s_pauseSel)].id == PReport ? lang::t("A: SAVES THIS MOMENT AND OPENS THE REPORT (BETA)")
                                                     : lang::t("A: OK   B: BACK   < >: ADJUST");
        const float hh = 16.f, hw = oldWidth(hh, hint), hf = hw > pw - 60.f ? (pw - 60.f) / hw : 1.f;
        dl->AddRectFilled(P(px + 30.f, py + ph - 46.f), P(px + pw - 30.f, py + ph - 45.f),
                          A(IM_COL32(120, 165, 165, 90), ease));
        oldText(dl, k, o, 640.f - hw * hf * 0.5f, py + ph - 34.f, hh, hint, A(IM_COL32(150, 190, 190, 255), ease), hf);
    }

    // the selected row's change
    int dx = s_navFirst[NavRight] ? 1 : s_navFirst[NavLeft] ? -1 : 0;
    const int heldDx = (s_nav[NavRight] ? 1 : 0) - (s_nav[NavLeft] ? 1 : 0);
    bool press = accept;
    if (clicked >= 0) {
        s_pauseSel = clicked;
        press = true;
        dx = clickDir;
    }
    const int id = rows[size_t(s_pauseSel)].id;
    if (s_pauseConfirm >= 0 && s_pauseConfirm != s_pauseSel) s_pauseConfirm = -1;
    if (auto done = pauseAct(s, dx, heldDx, press, id)) return *done;
    (void)t;
    return true;
}

// The secret menu's arrival: the screen flashes red, the game's "!" pops up over it, then the menu
// opens from the middle (drawn over the menu, on the foreground)
void secretIntro(float now) {
    float e = now - float(s_secretT0);
    // MGSTT_SECRET_INTRO_AT=<seconds> (automated runs): the animation held at that moment, for screenshots
    if (const char* at = rt::envGet("MGSTT_SECRET_INTRO_AT"); at && automatedRun()) e = float(atof(at));
    if (e < 0.f || e > 1.1f) return;
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const float ui = std::clamp(disp.y / 1080.f, 0.6f, 3.f);
    // the menu revealed from the middle line between 0.35 and 0.85 s
    const float open = std::clamp((e - 0.35f) / 0.5f, 0.f, 1.f);
    const float half = disp.y * 0.5f * (1.f - open * open * (3.f - 2.f * open));
    if (half > 0.5f) {
        fg->AddRectFilled(ImVec2(0, 0), ImVec2(disp.x, half), IM_COL32(0, 0, 0, 255));
        fg->AddRectFilled(ImVec2(0, disp.y - half), disp, IM_COL32(0, 0, 0, 255));
        fg->AddRectFilled(ImVec2(0, half - 2.f * ui), ImVec2(disp.x, half), IM_COL32(255, 40, 40, 200));
        fg->AddRectFilled(ImVec2(0, disp.y - half), ImVec2(disp.x, disp.y - half + 2.f * ui),
                          IM_COL32(255, 40, 40, 200));
    }
    // the red flash
    if (e < 0.3f) fg->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(200, 0, 0, int(150.f * (1.f - e / 0.3f))));
    // glitch bars
    if (e > 0.1f && e < 0.7f) {
        unsigned seed = unsigned(e * 60.f) * 2654435761u;
        for (int i = 0; i < 6; i++) {
            seed = seed * 1103515245u + 12345u;
            const float y = float(seed % 1000u) / 1000.f * disp.y;
            const float h = (2.f + float((seed >> 10) % 12u)) * ui;
            fg->AddRectFilled(ImVec2(0, y), ImVec2(disp.x, y + h), IM_COL32(255, 60, 60, 60));
        }
    }
    // the "!": pops in (overshoot), holds, fades
    if (e < 0.95f) {
        const float pop = e < 0.25f ? e / 0.25f : 1.f;
        const float sc = pop < 1.f ? 0.3f + 1.0f * pop : 1.f + 0.15f * std::max(0.f, 1.f - (e - 0.25f) / 0.15f);
        const float a = e < 0.7f ? 1.f : std::max(0.f, 1.f - (e - 0.7f) / 0.25f);
        const float H = 280.f * ui * sc, W = H * 0.2f;
        const ImVec2 c(disp.x * 0.5f, disp.y * 0.42f);
        const ImU32 red = IM_COL32(255, 40, 40, int(255 * a)), edge = IM_COL32(255, 255, 255, int(200 * a));
        const float bar0 = c.y - H * 0.5f, bar1 = c.y + H * 0.22f, dot0 = c.y + H * 0.32f, dot1 = c.y + H * 0.5f;
        for (int g = 3; g >= 1; g--)  // (a glow)
            fg->AddRectFilled(ImVec2(c.x - W * 0.5f - float(g) * 6.f * ui, bar0 - float(g) * 6.f * ui),
                              ImVec2(c.x + W * 0.5f + float(g) * 6.f * ui, dot1 + float(g) * 6.f * ui),
                              IM_COL32(255, 30, 30, int(28 * a)), W * 0.3f);
        fg->AddRectFilled(ImVec2(c.x - W * 0.5f, bar0), ImVec2(c.x + W * 0.5f, bar1), red, W * 0.15f);
        fg->AddRectFilled(ImVec2(c.x - W * 0.5f, dot0), ImVec2(c.x + W * 0.5f, dot1), red, W * 0.15f);
        fg->AddRect(ImVec2(c.x - W * 0.5f, bar0), ImVec2(c.x + W * 0.5f, bar1), edge, W * 0.15f, 0, 3.f * ui);
        fg->AddRect(ImVec2(c.x - W * 0.5f, dot0), ImVec2(c.x + W * 0.5f, dot1), edge, W * 0.15f, 0, 3.f * ui);
    }
}

// the secret menu switches off like an old TV: the screen is covered at once
// (nothing behind shows), the picture squeezes into a bright line, the line into a dot, the dot fades, and only then
// what follows comes up out of the black. Drawn on the foreground whatever follows. MGSTT_SECRET_OUTRO=0: none.
constexpr float kOutroLen = 0.95f;
void secretOutro(float now, float t0) {
    static const bool off = rt::envGet("MGSTT_SECRET_OUTRO") && atoi(rt::envGet("MGSTT_SECRET_OUTRO")) == 0;
    const float e = now - t0;
    if (off || e < 0.f || e > kOutroLen) return;
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const float ui = std::clamp(disp.y / 1080.f, 0.6f, 3.f), cx = disp.x * 0.5f, cy = disp.y * 0.5f;
    auto ease = [](float x) {
        x = std::clamp(x, 0.f, 1.f);
        return x * x * (3.f - 2.f * x);
    };
    if (e < 0.55f) {
        fg->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 0, 0, 255));  // (from the first frame: nothing behind shows)
        if (e < 0.24f) {  // the picture squeezed to the middle line: a phosphor band, brighter as it thins
            const float k = ease(e / 0.24f), half = std::max(1.5f * ui, cy * (1.f - k));
            const int a = int(70.f + 185.f * k);
            fg->AddRectFilled(ImVec2(0, cy - half), ImVec2(disp.x, cy + half), IM_COL32(190, 255, 215, a));
            for (float y = cy - half; y < cy + half; y += 3.f * ui)  // (scanlines through it)
                fg->AddRectFilled(ImVec2(0, y), ImVec2(disp.x, y + 1.f * ui), IM_COL32(0, 0, 0, 60));
            fg->AddRectFilled(ImVec2(0, cy - half - 2.f * ui), ImVec2(disp.x, cy - half), IM_COL32(255, 40, 40, 160));
            fg->AddRectFilled(ImVec2(0, cy + half), ImVec2(disp.x, cy + half + 2.f * ui), IM_COL32(255, 40, 40, 160));
        } else if (e < 0.40f) {  // the line shrinks to a dot
            const float k = ease((e - 0.24f) / 0.16f), w = std::max(3.f * ui, cx * (1.f - k));
            fg->AddRectFilled(ImVec2(cx - w, cy - 1.5f * ui), ImVec2(cx + w, cy + 1.5f * ui),
                              IM_COL32(235, 255, 240, 255));
            fg->AddRectFilled(ImVec2(cx - w * 1.04f, cy - 5.f * ui), ImVec2(cx + w * 1.04f, cy + 5.f * ui),
                              IM_COL32(120, 255, 170, 60));
        } else {  // the dot fades
            const float k = ease((e - 0.40f) / 0.15f), r = (3.f + 4.f * (1.f - k)) * ui;
            fg->AddCircleFilled(ImVec2(cx, cy), r * 2.2f, IM_COL32(120, 255, 170, int(70.f * (1.f - k))));
            fg->AddCircleFilled(ImVec2(cx, cy), r, IM_COL32(240, 255, 245, int(255.f * (1.f - k))));
        }
    } else {  // then what follows comes up out of the black
        const float k = ease((e - 0.55f) / (kOutroLen - 0.55f));
        fg->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 0, 0, int(255.f * (1.f - k))));
    }
}

struct SecretSnd {
    std::vector<int16_t> pcm;
    int rate = 0, ch = 0;
};
SecretSnd s_secretMusic, s_tvOff;
std::atomic<int> s_secretSndState{0};  // 0 not loaded, 1 loading, 2 ready, 3 off
SDL_AudioStream* s_secretMusicStream = nullptr;
SDL_AudioStream* s_tvOffStream = nullptr;
size_t s_secretMusicPos = 0;
int s_secretPhase = 0;  // 0 none, 1 up (its music), 2 switching off, 3 the game's music coming back
float s_secretPhaseT0 = 0.f, s_secretMusicGain = 0.f, s_gameMusicLevel = 1.f;

bool secretMusicOff() {
    static const bool off =
        (rt::envGet("MGSTT_SECRET_MUSIC") && atoi(rt::envGet("MGSTT_SECRET_MUSIC")) == 0) || envFlag("MGSTT_NO_AUDIO");
    return off;
}
void secretSoundsLoad() {
    const char* base = SDL_GetBasePath();
    const std::string dir = std::string(base ? base : "") + "sons/";
    const bool m = mp3Decode(dir + "menu_secreto.mp3", s_secretMusic.pcm, s_secretMusic.rate, s_secretMusic.ch);
    const bool t = mp3Decode(dir + "tv_desligando.mp3", s_tvOff.pcm, s_tvOff.rate, s_tvOff.ch);
    logf("menu", "secret menu sounds: music %s (%d Hz, %d ch, %.1f s), TV off %s", m ? "ready" : "MISSING",
         s_secretMusic.rate, s_secretMusic.ch,
         m ? double(s_secretMusic.pcm.size()) / std::max(1, s_secretMusic.ch) / s_secretMusic.rate : 0.0,
         t ? "ready" : "MISSING");
    s_secretSndState = 2;
}
void secretSoundsPreload() {
    if (secretMusicOff() || s_secretSndState != 0) return;
    s_secretSndState = 1;
    std::thread(secretSoundsLoad).detach();
}
SDL_AudioStream* secretOpenStream(const SecretSnd& s) {
    const SDL_AudioSpec spec{SDL_AUDIO_S16, s.ch, s.rate};
    SDL_AudioStream* st = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (st) SDL_ResumeAudioStreamDevice(st);
    return st;
}
// Menu track 0021, read through the untouched disc image rather than the mod overlay.
struct CaseMusic {
    SecretSnd sound;
    size_t loopBegin = 0, loopEnd = 0, pos = 0;
    std::atomic<int> state{0};
    SDL_AudioStream* stream = nullptr;
    float gain = 0.f;
    bool wasActive = false;
} s_caseMusic;

void caseMusicLoad(std::string path) {
    std::string err, raw;
    auto img = disc::open(path, err);
    std::vector<int16_t> pcm[2];
    unsigned rate = 0;
    size_t from = 0, until = 0;
    for (int ch = 0; img && ch < 2; ++ch) {
        const std::string name = ch ? "shared/audio/stream/0021R" : "shared/audio/stream/0021L";
        if (!disc::readFile(*img, name, raw, err) || raw.size() < 0x68 || raw.size() > 16 * 1024 * 1024) break;
        const auto be16 = [&](size_t p) { return u16(u16(u8(raw[p])) << 8 | u8(raw[p + 1])); };
        const auto be32 = [&](size_t p) { return u32(be16(p)) << 16 | be16(p + 2); };
        const u32 count = be32(4), sr = be32(8);
        if (count < 16 || size_t(count + 1ull) / 2 > raw.size() - 0x60 || sr < 8000 || sr > 96000 ||
            (ch != 0 && sr != rate))
            break;
        int16_t coef[16];
        for (size_t i = 0; i < std::size(coef); ++i) coef[i] = int16_t(be16(0x1c + i * 2));
        std::string frames = raw.substr(0x60);
        frames.resize((frames.size() + 7) & ~size_t(7), '\0');
        pcm[ch] = dspDecode(frames, 2, count - 1, coef);
        if (!ch) {
            rate = sr;
            const auto sample = [](u32 n) { return size_t(n / 16) * 14 + (n % 16 > 2 ? n % 16 - 2 : 0); };
            if (be16(0xc) && be32(0x10) < be32(0x14) && be32(0x14) < count) {
                from = sample(be32(0x10));
                until = sample(be32(0x14)) + 1;
            }
        }
    }
    const size_t n = std::min(pcm[0].size(), pcm[1].size());
    if (n < rate / 2 || rate == 0) {
        logf("menu", "case music: original track could not be read");
        s_caseMusic.state = 3;
        return;
    }
    auto& s = s_caseMusic;
    s.sound.rate = int(rate);
    s.sound.ch = 2;
    s.sound.pcm.resize(n * 2);
    for (size_t i = 0; i < n; ++i) {
        s.sound.pcm[2 * i] = pcm[0][i];
        s.sound.pcm[2 * i + 1] = pcm[1][i];
    }
    s.loopEnd = 2 * (until > from && until <= n ? until : n);
    s.loopBegin = 2 * (until > from && until <= n ? from : 0);
    logf("menu", "case music: original disc track 0021 ready (%d Hz stereo, %zu frames)", rate, n);
    s.state = 2;
}
void caseMusicPreload() {
    static const bool off =
        (rt::envGet("MGSTT_CASE_MUSIC") && atoi(rt::envGet("MGSTT_CASE_MUSIC")) == 0) || envFlag("MGSTT_NO_AUDIO");
    if (off || s_caseMusic.state != 0) return;
    const std::string path = s_discPath.empty() ? settings::get().discPath : s_discPath;
    if (path.empty()) return;
    s_caseMusic.state = 1;
    std::thread(caseMusicLoad, path).detach();
}
void caseMusicFrame(bool active, float dt) {
    auto& s = s_caseMusic;
    if (active && !s.wasActive) {
        caseMusicPreload();
        logf("menu", "case music: entering case");
    } else if (!active && s.wasActive) {
        logf("menu", "case music: leaving case, restoring the active menu music");
    }
    s.wasActive = active;
    // the theme ~6% lower and faded out / in around the page's CD battle
    // (case_web.cpp caseWebThemeGain; MGSTT_CASE_CX=0: 1, as before). Every frame, with or without the stream.
    const float caseTheme = caseWebThemeGain(dt);
    if (active && s.state == 2 && !s.stream) {
        s.stream = secretOpenStream(s.sound);
        s.pos = 0;
        if (!s.stream) s.state = 3;
        else logf("menu", "case music: original playing, active menu ducked");
    }
    if (!s.stream) return;
    const auto& st = settings::get();
    const float volume = float(st.volume * st.volume) / 10000.f * float(st.volumeMusic * st.volumeMusic) / 10000.f;
    const float step = std::clamp(dt, 0.f, 0.1f) / 0.24f;
    s.gain = std::clamp(s.gain + (active ? step : -step), 0.f, 1.f);
    SDL_SetAudioStreamGain(s.stream, s.gain * volume * caseTheme);
    if (!active && s.gain <= 0.f) {
        SDL_DestroyAudioStream(s.stream);
        s.stream = nullptr;
        return;
    }
    const int queue = SDL_GetAudioStreamQueued(s.stream);
    if (queue >= 0 && queue < s.sound.rate) {
        const size_t n = std::min(s.loopEnd - s.pos, size_t(s.sound.rate / 2));
        if (n && SDL_PutAudioStreamData(s.stream, s.sound.pcm.data() + s.pos, int(n * sizeof(int16_t)))) {
            s.pos += n;
            if (s.pos == s.loopEnd) s.pos = s.loopBegin;
        }
    }
}

// every frame (menuDraw): what the secret menu's sound does now; secretNow: it is up; closed: it closed this frame
void secretAudioFrame(bool secretNow, bool closed, float now) {
    if (secretMusicOff()) {
        axMusicDuck(1.f - s_caseMusic.gain);
        return;
    }
    const auto& st = settings::get();
    const float master = float(std::clamp(st.volume, 0, 100)) / 100.f;
    const float musicVol = master * master * float(st.volumeMusic * st.volumeMusic) / 10000.f;
    const float fxVol = master * master * float(st.volumeEffects * st.volumeEffects) / 10000.f;
    const float dt = 1.f / 60.f;
    if (secretNow && s_secretPhase != 1) {
        s_secretPhase = 1;
        s_secretPhaseT0 = now;
        secretSoundsPreload();
    }
    if (closed && s_secretPhase == 1) {
        s_secretPhase = 2;
        s_secretPhaseT0 = now;
        if (s_secretSndState == 2 && !s_tvOff.pcm.empty()) {
            if (!s_tvOffStream) s_tvOffStream = secretOpenStream(s_tvOff);
            if (s_tvOffStream) {
                SDL_ClearAudioStream(s_tvOffStream);
                SDL_SetAudioStreamGain(s_tvOffStream, fxVol);
                SDL_PutAudioStreamData(s_tvOffStream, s_tvOff.pcm.data(), int(s_tvOff.pcm.size() * sizeof(int16_t)));
            }
        }
        logf("menu", "secret menu: closed - its music stops, the TV switches off");
    }
    if (s_secretPhase == 2 && now - s_secretPhaseT0 >= kOutroLen) {
        s_secretPhase = 3;
        s_secretPhaseT0 = now;
    }
    // the game's music: down while the secret menu is up and while it switches off, back up after the black
    const float target = s_secretPhase == 1 || s_secretPhase == 2 ? 0.f : 1.f;
    const float rate = target < s_gameMusicLevel ? dt / 0.35f : dt / 0.8f;
    s_gameMusicLevel = target < s_gameMusicLevel ? std::max(target, s_gameMusicLevel - rate)
                                                 : std::min(target, s_gameMusicLevel + rate);
    axMusicDuck(s_gameMusicLevel * (1.f - s_caseMusic.gain));
    if (s_secretPhase == 3 && s_gameMusicLevel >= 1.f) s_secretPhase = 0;
    // its music: in after the "!" (1.2 s), faded in; cut quickly as it closes
    const bool play =
        s_secretPhase == 1 && now - s_secretPhaseT0 >= 1.2f && s_secretSndState == 2 && !s_secretMusic.pcm.empty();
    const float want = play ? 1.f : 0.f;
    s_secretMusicGain = want > s_secretMusicGain ? std::min(want, s_secretMusicGain + dt / 1.2f)
                                                 : std::max(want, s_secretMusicGain - dt / 0.12f);
    if (play && !s_secretMusicStream) {
        s_secretMusicStream = secretOpenStream(s_secretMusic);
        s_secretMusicPos = 0;
    }
    if (!s_secretMusicStream) return;
    SDL_SetAudioStreamGain(s_secretMusicStream, s_secretMusicGain * musicVol * (1.f - s_caseMusic.gain));
    if (s_secretMusicGain <= 0.f && !play) {  // (stopped: from the start next time)
        SDL_DestroyAudioStream(s_secretMusicStream);
        s_secretMusicStream = nullptr;
        return;
    }
    // about a second queued ahead, looping the file
    const int frameBytes = s_secretMusic.ch * 2, second = s_secretMusic.rate * frameBytes;
    const size_t total = s_secretMusic.pcm.size();
    while (SDL_GetAudioStreamQueued(s_secretMusicStream) < second) {
        const size_t n = std::min(total - s_secretMusicPos, size_t(s_secretMusic.rate * s_secretMusic.ch / 4));
        SDL_PutAudioStreamData(s_secretMusicStream, s_secretMusic.pcm.data() + s_secretMusicPos,
                               int(n * sizeof(int16_t)));
        s_secretMusicPos += n;
        if (s_secretMusicPos >= total) s_secretMusicPos = 0;
    }
}

// the achievement's sound, the project's own MP3s in
// bin\sons (conquista_ps3/xbox/steam/switch.mp3; the Switch one cut to 2.0-3.0 s, 8 ms fades at the cut), decoded on a
// thread once achievements are on; played as the toast comes in. settings ra_sound: 0 none, 1 PS3, 2 Xbox, 3 Steam, 4 Switch.
SecretSnd s_achSnd[5];
std::atomic<int> s_achSndState{0};  // 0 not loaded, 1 loading, 2 ready
SDL_AudioStream* s_achStream = nullptr;
int s_achStreamKind = -1;
// measured (WebAudio): the Switch file is silent up to 2.90 s,
// its first sound 2.90-3.55 s, a second at 4.0 s - the 2.0-3.0 s cut was mostly silence and the attack cut off. Now every
// file: its leading silence off, the first sound up to the first 0.4 s gap (the Switch from 2 s: its first sound; Xbox's
// 11.6 s file ends after its chime), then levelled to the PlayStation one (the loudness of the audible part: Xbox was
// 2.5x, Steam 19x quieter) with a soft limiter, 8 ms fades at the ends. MGSTT_ACH_SND_RAW=1: the files as they are.
void achSoundFit(SecretSnd& s, double fromSec, float targetRms) {
    if (s.rate <= 0 || s.ch <= 0 || s.pcm.empty() || envFlag("MGSTT_ACH_SND_RAW")) return;
    const size_t ch = size_t(s.ch), frames = s.pcm.size() / ch, win = size_t(s.rate / 100);  // (10 ms windows)
    auto mono = [&](size_t i) {
        float v = 0.f;
        for (size_t c = 0; c < ch; c++) v += float(s.pcm[i * ch + c]);
        return v / float(ch) / 32768.f;
    };
    std::vector<float> env;
    for (size_t w0 = 0; w0 + win <= frames; w0 += win) {
        double e = 0.0;
        for (size_t i = w0; i < w0 + win; i++) e += double(mono(i)) * mono(i);
        env.push_back(float(std::sqrt(e / double(win))));
    }
    if (env.empty()) return;
    const size_t w0 = std::min(env.size() - 1, size_t(fromSec * 100.0));
    const float top = *std::max_element(env.begin() + ptrdiff_t(w0), env.end());
    const float th = std::max(top * 0.02f, 0.0004f);  // (-34 dB under the loudest 10 ms)
    size_t a = w0;
    while (a < env.size() && env[a] < th) a++;
    if (a >= env.size()) return;
    size_t e = a, quiet = 0;
    for (size_t i = a; i < env.size(); i++) {
        if (env[i] < th * 0.5f) {
            if (++quiet >= 40) break;  // (0.4 s of silence)
        } else {
            quiet = 0;
            e = i + 1;
        }
    }
    const size_t fa = a > 0 ? (a - 1) * win : 0, fb = std::min(frames, (e + 2) * win);
    std::vector<int16_t> out(s.pcm.begin() + ptrdiff_t(fa * ch), s.pcm.begin() + ptrdiff_t(fb * ch));
    // the loudness of what is heard (samples over 1 % of the peak), levelled to the target
    float peak = 0.f;
    for (int16_t v : out) peak = std::max(peak, std::fabs(float(v) / 32768.f));
    double sum = 0.0;
    size_t n = 0;
    for (int16_t v : out) {
        const float x = float(v) / 32768.f;
        if (std::fabs(x) > peak * 0.01f) sum += double(x) * x, n++;
    }
    const float rms = n ? float(std::sqrt(sum / double(n))) : 0.f;
    const float gain = targetRms > 0.f && rms > 0.f ? std::clamp(targetRms / rms, 0.1f, 40.f) : 1.f;
    const size_t of = out.size() / ch, fade = std::min(of / 2, size_t(s.rate / 125));
    for (size_t i = 0; i < of; i++)
        for (size_t c = 0; c < ch; c++) {
            float x = float(out[i * ch + c]) / 32768.f * gain;
            const float ax = std::fabs(x);
            if (ax > 0.8f) x = std::copysign(0.8f + 0.19f * std::tanh((ax - 0.8f) / 0.19f), x);  // (soft limiter)
            const float f = i < fade ? float(i) / float(fade) : i >= of - fade ? float(of - 1 - i) / float(fade) : 1.f;
            out[i * ch + c] = int16_t(std::clamp(x * f, -1.f, 1.f) * 32767.f);
        }
    logf("ra", "achievement sound: %.2f-%.2f s kept, level x%.2f", double(fa) / s.rate, double(fb) / s.rate,
         double(gain));
    s.pcm = std::move(out);
}
void achSoundsLoad() {
    const char* base = SDL_GetBasePath();
    const std::string dir = std::string(base ? base : "") + "sons/";
    static const char* const kFiles[5] = {nullptr, "conquista_ps3.mp3", "conquista_xbox.mp3", "conquista_steam.mp3",
                                          "conquista_switch.mp3"};
    float target = 0.f;
    for (int k = 1; k < 5; k++) {
        SecretSnd& s = s_achSnd[k];
        const bool ok = mp3Decode(dir + kFiles[k], s.pcm, s.rate, s.ch);
        if (ok) {
            achSoundFit(s, k == 4 ? 2.0 : 0.0, target);
            if (k == 1 && !s.pcm.empty()) {  // (the PlayStation one sets the level the others are brought to)
                float peak = 0.f;
                for (int16_t v : s.pcm) peak = std::max(peak, std::fabs(float(v) / 32768.f));
                double sum = 0.0;
                size_t n = 0;
                for (int16_t v : s.pcm) {
                    const float x = float(v) / 32768.f;
                    if (std::fabs(x) > peak * 0.01f) sum += double(x) * x, n++;
                }
                target = n ? float(std::sqrt(sum / double(n))) : 0.f;
            }
        }
        logf("ra", "achievement sound %s: %s (%.2f s)", kFiles[k], ok ? "ready" : "MISSING",
             ok && s.rate && s.ch ? double(s.pcm.size()) / s.ch / s.rate : 0.0);
    }
    s_achSndState = 2;
}
void achSoundsPreload() {
    if (envFlag("MGSTT_NO_AUDIO") || s_achSndState != 0) return;
    s_achSndState = 1;
    std::thread(achSoundsLoad).detach();
}
void achSoundPlay(int kind) {
    if (kind < 1 || kind > 4 || envFlag("MGSTT_NO_AUDIO")) return;
    achSoundsPreload();
    if (s_achSndState != 2 || s_achSnd[kind].pcm.empty()) return;
    const auto& st = settings::get();
    const float master = float(std::clamp(st.volume, 0, 100)) / 100.f;
    // its own volume (0-200 %), under the master
    const float va = float(std::clamp(st.volumeAchievements, 0, 200)) / 100.f;
    const float fxVol = master * master * va * va;
    if (s_achStream && s_achStreamKind != kind) {  // (the files' rates / channels may differ)
        SDL_DestroyAudioStream(s_achStream);
        s_achStream = nullptr;
    }
    if (!s_achStream) {
        s_achStream = secretOpenStream(s_achSnd[kind]);
        s_achStreamKind = kind;
    }
    if (!s_achStream) return;
    SDL_ClearAudioStream(s_achStream);
    SDL_SetAudioStreamGain(s_achStream, fxVol);
    SDL_PutAudioStreamData(s_achStream, s_achSnd[kind].pcm.data(), int(s_achSnd[kind].pcm.size() * sizeof(int16_t)));
}

}  // namespace menu_impl
}  // namespace rt::gfx
