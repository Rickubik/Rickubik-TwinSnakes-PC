// The game module: The Twin Snakes' hooks (config/GGSEA4/hooks.txt) and the addresses the
// runtime needs from the game.
//
// The port's options (logo skip, widescreen, cutscene timing, the codec, cheats) hook the game at
// the addresses identified here.
#include "hle_game_internal.h"

namespace rt {

// An address named in config/<id>/symbols.txt (functions and data the runtime uses), or 0
// when it has not been identified: callers then leave out what needs it.
u32 gameSym(const char* name) {
    for (const SymName* s = g_symNames; s->name; s++)
        if (!strcmp(s->name, name)) return s->addr;
    return 0;
}

// OSLink(module r3, bss r4): the game's code is a module (shared/mgso.rel) the recompiler linked
// ahead of time at the addresses layout.txt names (g_relModules). Its code refers to its bss in
// thousands of places, so the game has to link it exactly there: the module is copied to a fixed
// virtual address, the bss comes from the heap. Any other address would run code that does not
// match the module, so that stops with a message instead.

void hle_OSLink(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("OSLink"));
    if (!orig) fatal("hle_OSLink: OSLink is not hooked at its symbols.txt address");
    const u32 module = c.r[3], bss = c.r[4];
    const u32 id = rd32(module), bssSize = rd32(module + 0x20);
    logf("boot", "OSLink: module %u at %08X, bss %08X (%u bytes)", id, module, bss, bssSize);
    bool linked = false;
    for (const RelModule* m = g_relModules; m->path; m++) linked |= m->addr == module;
    if (!linked) logf("boot", "module %u at %08X is not recompiled: it runs in the interpreter", id, module);
    orig(c);
    // a bss elsewhere than the build linked it for (the heap differs, or a patched disc's module
    // is another size): the code that uses it runs in the interpreter (layout.txt has the address)
    codepatch::moduleLinked(module, bss);
    u32 patched = 0, kept = 0;
    for (const DataPatch* d = g_dataPatches; linked && d->addr; d++) {
        const bool same = rd32(d->addr) == d->from;  // (another value: a patched disc's own)
        if (same) wr32(d->addr, d->to);
        (same ? patched : kept)++;
    }
    if (patched || kept) logf("boot", "60 Hz timing: %u data words set, %u left as the disc has them", patched, kept);
    hudWordsLinked(module);
}

std::string stageName(const char* sym);

// --- Skip intro logos (the setting) -----------------------------------------------------------
// From power-on the game shows its logos for ~13 s (Konami, Konami Computer Entertainment Japan,
// Silicon Knights, Dolby Pro Logic II; in the title stage n_title, after the boot stage init),
// then checks the memory card (it may ask the player something: a card to format), then plays the
// intro (stage demo50a, ~4 min) and only then shows the title screen. Start does nothing during
// the logos; the intro the game skips by itself on Start (to the title).
// With the setting on, the player sees none of it: from power-on to the title screen nothing is
// drawn (gx_bridge.cpp: black frames) and the sound is silent. The logos run flat out - retraces
// at kSkipHz, the sound clock and disc reads as fast - until the game
// first sends the memory card a command (its check: never during the logos). The check runs at
// normal speed: if the intro has not begun loading kCardAskRetraces later, the game is asking the
// player something (a card to format) and the picture and sound come back for it. Once the intro
// has loaded it runs flat out again with Start pressed for the player until the game leaves it,
// and the picture comes back when the title stage has loaded. Measured with the player's card:
// the card check at 19.2 s of the game's time from power-on (~1,150 retraces), the intro's load
// begun ~0.3 s after it.
constexpr int kSkipHz = 600;
// A scene's cut (cut_trim.cpp) goes faster: what it leaves out is up to a minute long. Sound, disc and retraces in step and
// every picture opened: with the sound's clock ahead, or fewer pictures, the scene stood still for good (both measured).
// Lab: MGSTT_CUT_HZ
int cutHz() {
    static const char* const asked = envGet("MGSTT_CUT_HZ");
    return asked ? std::clamp(atoi(asked), 60, 9600) : 2400;
}
constexpr u32 kLogoRetracesMax = 3000;  // (a safety net: 50 s of the game's time)
constexpr u32 kCardAskRetraces = 90;  // 1.5 s at normal speed
constexpr u32 kTitleRetracesMax = 600;  // the title's load: shown after 10 s whatever happens
constexpr int kIntroPressesMax = 20;  // Start pressed every 30 retraces, 20 times at most
enum class BootSkip { Unset, Logos, CardCheck, Intro, Title, Done };
BootSkip s_boot = BootSkip::Unset;
bool s_hide = false;  // nothing drawn (the boot is being skipped)
bool s_fast = false;  // retraces, sound and disc at s_fastHz
int s_fastHz = kSkipHz;
bool s_mute = false;
bool cinematicSkip() { return s_hide; }
int s_pace = 1;  // x1, x2, x4 (cinematicSpeed, below)
int cinematicPace() { return s_hide || s_fast ? 1 : s_pace; }
bool bootToTitle() {
    static const bool on = rt::envGet("MGSTT_BOOT_TO_TITLE") && !strcmp(rt::envGet("MGSTT_BOOT_TO_TITLE"), "1");
    return on;
}

namespace gfx {
void applyVsync();  // (menu_draw.cpp)
}
// Applies s_fast and s_mute (after a change).
void bootApply() {
    const double speed = s_fast ? s_fastHz * 1001.0 / 60000.0 : 1.0;
    viSetRate(s_fast ? s_fastHz : settings::appliedFps(settings::get().fps));
    setAudioSpeed(speed, s_mute);
    setDvdBoost(speed);
    gfx::applyVsync();
}

void bootShow(const char* why) {
    input::holdStartForGame(false);
    s_hide = s_fast = s_mute = false;
    bootApply();
    s_boot = BootSkip::Done;
    logf("skip", "%s", why);
}

// The cut of the remake's over-the-top moments (cut_trim.cpp): the same unseen, silent run, faster still, never while
// the boot is being skipped
bool cinematicFastForward(bool on) {
    if (s_boot != BootSkip::Done && s_boot != BootSkip::Unset) return false;
    if (s_hide == on && s_fast == on && s_mute == on) return true;
    s_hide = s_fast = s_mute = on;
    s_fastHz = on ? cutHz() : kSkipHz;
    bootApply();
    return true;
}

// The scene library's x1 / x2 / x4 (scene_library.cpp): the retraces, the sound's clock and the disc together, so the
// demo's clock (it follows the sound), its subtitles and its pictures keep in step - seen and heard, only while a
// library scene plays (0: back to the game's own rate). Never while the boot is skipped or a cut runs.
bool cinematicSpeed(int speed) {
    s_pace = 1;
    if (s_boot != BootSkip::Done && s_boot != BootSkip::Unset) return false;
    if (s_fast || s_hide) return false;
    const int k = speed == 2 || speed == 4 ? speed : 1;
    const int base = settings::appliedFps(settings::get().fps);
    viSetRate(speed == 0 || k == 1 ? base : base * k);
    setAudioSpeed(k == 1 ? 1.0 : double(k), false);
    setDvdBoost(k == 1 ? 1.0 : double(k));
    s_pace = k;
    logf("scenes", "speed x%d", k);
    return true;
}

namespace gfx {
bool loadingSceneTitleReturn();  // (loading_scene.cpp)
bool loadingSceneActive();
void titleReturnPresent(bool hidden);  // (gx_bridge.cpp)
}  // namespace gfx

void bootSkipTick() {
    static u32 since = 0, startCard = 0;
    static int presses = 0;
    static bool asked = false;
    // back to the main menu: the loading scene's pictures while the skip draws none, and while
    // it fades out over the title (the title's first 0.43 s made no picture : the scene stood still)
    if (gfx::loadingSceneTitleReturn() && gfx::loadingSceneActive()) gfx::titleReturnPresent(s_hide);
    if (s_boot == BootSkip::Done) return;
    const u32 now = viRetraceCount();
    if (s_boot == BootSkip::Unset) {
        if (!settings::get().skipLogos && !bootToTitle()) {
            s_boot = BootSkip::Done;
            return;
        }
        s_boot = BootSkip::Logos;
        since = now;
        startCard = cardCommandCount();
        s_hide = s_fast = s_mute = true;
        bootApply();
        logf("skip", "skipping the logos and the intro (%s)",
             bootToTitle() ? "back to the main menu from the pause menu" : "Skip intro logos");
        return;
    }
    const std::string a = stageName("StageSlotA"), b = stageName("StageSlotB");
    // (before the first "init" the record holds what memory had - "<x" on the Japanese disc,
    // which ended the skip as a stage past the intro; anything before init is still the boot)
    static bool sawInit = false;
    if (a == "init") sawInit = true;
    const bool boot = !sawInit || a.empty() || a == "init" || a == "n_title";
    const u32 n = now - since;
    switch (s_boot) {
    case BootSkip::Logos:
        if (cardCommandCount() != startCard) {
            logf("skip", "logos skipped: the memory card check after %u retraces (%.1f s of the game's time)", n,
                 n * 1001.0 / 60000.0);
            s_fast = false;
            bootApply();
            s_boot = BootSkip::CardCheck;
            since = now;
        } else if (!boot && a != "demo50a") {
            bootShow(("stage " + a + " before the intro: nothing to skip").c_str());
        } else if (n > kLogoRetracesMax) {
            bootShow("the logos did not end in time: left to play");
        } else if (a == "demo50a") {
            s_boot = BootSkip::CardCheck;  // (the intro came first: taken at the next retrace)
            since = now;
        }
        return;
    case BootSkip::CardCheck:
        // (the check may wait for the player for any time; the intro follows it)
        if (a == "demo50a") {
            s_boot = BootSkip::Intro;
            since = now;
            presses = 0;
            s_hide = s_fast = s_mute = true;
            bootApply();
        } else if (!boot) {
            bootShow(("stage " + a + " before the intro: nothing to skip").c_str());
        } else if (!asked && n > kCardAskRetraces) {
            asked = true;
            s_hide = s_mute = false;
            bootApply();
            logf("skip", "the memory card check is asking something: shown");
        }
        return;
    case BootSkip::Intro: {
        if (a != "demo50a") {
            input::holdStartForGame(false);
            logf("skip", "intro skipped (Start pressed %d time%s): stage %s", presses, presses == 1 ? "" : "s",
                 a.c_str());
            s_fast = s_mute = false;  // (the title's music may begin while it loads)
            bootApply();
            s_boot = BootSkip::Title;
            since = now;
            return;
        }
        if (b != "demo50a") return;  // (loading: Start waits until it has loaded)
        const u32 t = n % 30;
        if (t == 0) {
            if (presses == kIntroPressesMax) {
                bootShow("the intro did not take Start: left to play");
                return;
            }
            presses++;
        }
        input::holdStartForGame(t < 8);
        return;
    }
    case BootSkip::Title:
        if (a == b) bootShow(("title screen shown: stage " + a).c_str());
        else if (n > kTitleRetracesMax) bootShow("the title took long to load: shown");
        return;
    default: return;
    }
}

// The area the game has loaded: two stage records in the module's bss (StageSlotA / StageSlotB in
// symbols.txt; the module's data points at them from 0x7F493638) hold its name at +0x30 -
// "area01a" at the dock, "area02a_helipad" and the like elsewhere. Which of the two is the
// current one and which the next is not known yet: the log names both when they differ. Read
// from MEM1 directly (fixed addresses: the bss is checked at OSLink), never through the VM.
std::string stageName(const char* sym) {
    if (realtimeCodecKeepsArea()) sym = "StageSlotB";  // (slot A has a name already whose area is not to come yet)
    const u32 a = gameSym(sym);
    if (!a) return {};
    const u8* p = physPtr((a + 0x30) & 0x01FFFFFFu, 24);
    if (!p) return {};
    std::string s;
    for (int i = 0; i < 24 && p[i]; i++) {
        if (p[i] < 0x20 || p[i] > 0x7E) return {};  // not a name (yet)
        s += char(p[i]);
    }
    return s;
}

// Stage names say what kind of moment it is (seen in a run: init at boot, n_title for the title
// and its menus, demo50a the intro, demo01a the opening cutscene, area01a the dock in play).
const char* stageKind(const std::string& n) {
    if (n == "init") return "booting";
    if (n.rfind("n_", 0) == 0) return "title and menus";
    if (n.rfind("demo", 0) == 0) return "cutscene";
    if (n.rfind("area", 0) == 0) return "in play";
    return "";
}

}  // namespace rt

// --- save states ----------------------------------------------------------------------------
#include "savestate.h"
namespace rt {
void hleSaveState(state::Writer& w) {
    w.section("HLE ");
    w.pod(u32(s_codec));
    w.pod(viRetraceCount() - s_codecAt);
}
void hleLoadState(state::Reader& r) {
    r.section("HLE ");
    s_codec = r.get<u32>() != 0;
    s_codecAt = viRetraceCount() - r.get<u32>();  // (the retraces are the state's own already: hwLoadState)
    realtimeCodecStateLoaded();
}
void hleAfterLoad() {}
}  // namespace rt
