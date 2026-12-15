#include "realtime_codec.h"

#include <array>
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <vector>

extern "C" {
#include "realtime_codec_core.h"
}

#include "runtime.h"
#include "settings.h"
#include "gfx/codec_hud.h"

namespace rt {
namespace {

// the addresses of every edition (config/<id>/symbols.txt). PAL rev 0 from the first audit; USA, Japan and Korea
// found from PAL's functions by their instructions (one twin each, the same length; the pause
// routines at the same distance from the actor scheduler). Korea runs Japan's module.
struct Addresses {
    u32 scheduler;  // the actor scheduler: 12 levels of actors, a level skipped while (its pause word & the mask)
    u32 actorLists;  // the 12 levels, 0x44 bytes each; +0x40 the level's pause word
    u32 pauseMask;  // the game's pause mask (bit 1: the radio)
    u32 codecEntry, codecActorTick, codecPartyVoiceReset, codecDialogueParse;
    u32 pauseClear;  // mask &= ~r3
    u32 releaseCaller;  // the codec's own pauseClear(1): its call is over
    u32 snapshotCaller;  // XfbToTexture's caller when the codec takes its background
    const char* stack;  // the codec's chain under that caller
    u32 gclState;  // the script interpreter's state (0xF8 bytes: the command's parameter pointer, its stacks)
    u32 pads;  // the game's two tables of 4 controllers (0x2C each, +0x28 flags), written by the level-0 daemon
    u32 dgStop;  // the draw trigger: the codec's opening swaps 1 in (MGS1's DG_StopMainChanlSystem), its close swaps back
    u32 dgClose;  // the renderer's channels +0x1278 (the codec's close, 7F248D30 in PAL, clears it and +0x1280)
    u32 gameStatus;  // GM_GameStatus (in play 0x800; the codec's opening ORs in 0xF and more: 0x100C0F)
};
// the codec's chain under XfbToTexture's caller, as describeAddr prints it
#if defined(MGSTT_REGION_PAL)
constexpr const char* kSnapshotStack = "7F24EA48 < 7F24EAF0 < 7F248C18";
#elif defined(MGSTT_REGION_JAPAN)
constexpr const char* kSnapshotStack = "7F1947CC < 7F194874 < 7F18E938";
#else
constexpr const char* kSnapshotStack = "7F194674 < 7F19471C < 7F18E7E0";
#endif
const Addresses A{gameSym("ActorScheduler"),
                  gameSym("ActorLists"),
                  gameSym("PauseMask"),
                  gameSym("CodecEntry"),
                  gameSym("CodecActorTick"),
                  gameSym("CodecPartyVoiceReset"),
                  gameSym("CodecDialogueParse"),
                  gameSym("PauseClear"),
                  gameSym("CodecReleaseLR"),
                  gameSym("CodecSnapshotLR"),
                  kSnapshotStack,
                  gameSym("GclState"),
                  gameSym("PadTables"),
                  gameSym("DrawStop"),
                  gameSym("DrawClose"),
                  gameSym("HudWindowFlags")};
constexpr u32 kRadioPause = 1;
constexpr u32 kLevels = 12, kLevelSize = 0x44;

// The live call: 0 none; 1 the codec's screen is up (the game paused, as the original: the tuner, the incoming call's
// ring); 2 its first vox.dat read came (the voice of the first line: the script has built the dialogue - R5 released
// the actors before that and the script read a null pointer); 3 the actors run under the call.
std::atomic<int> livePhase{0};
std::atomic<u32> voiceAt{0};
std::atomic<bool> activeCall{false};
std::atomic<bool> showOnHud{true};
u32 s_cleared = 0;  // the levels released in the second pass
std::array<u32, 12> s_levelWords{};  // the levels' pause words before the second pass
constexpr u32 kGclStateBytes = 0xF8,
              kGclStackBytes = 0x28;  // (the interpreter's state; its call stack under the lists)
std::array<u8, kGclStateBytes + kGclStackBytes> s_gcl{};
// (a FATAL reading 0 from an area's actor running its script under the call, 7F3E9E6C < ... < 7F0FB4BC) the
// interpreter as the game's actors have it in play (idle: no codec), taken each frame of play; the released levels run
// with it and the call's own goes back after them. MGSTT_CODEC_LIVE_GCL_PLAY=0: they run with the call's (as before)
std::array<u8, kGclStateBytes + kGclStackBytes> s_gclPlay{};
bool s_gclPlaySeen = false;
constexpr u32 kPadEntries = 8, kPadEntry = 0x2C, kPadButtons = 0x28;  // (two tables of 4; +0x28 the flags, kept)
std::array<u8, kPadEntries * kPadButtons> s_pads{};
bool s_padsHidden = false;
u32 s_dgSavedW[5] = {};
u32 s_dgPlayW[5] = {0, 0, 1, 1, 1};  // (the renderer's words as the game last had them in play, no codec open)
bool s_dgPlaySeen = false;
u32 envU32(const char* name, u32 fallback);
u32 s_statusCleared = 0;  // the GM_GameStatus bits taken off for the live call (MGSTT_CODEC_LIVE_STATUS)
bool s_dgForced = false;  // the draw trigger let go for the live call (the world drawn behind it)

// the codec's opening (7F24AD78 in PAL) swaps 1 into the
// draw trigger and its close (7F248D30) swaps the old value back: no world drawn under the codec. Live, the trigger is
// let go (the world drawn behind the HUD); back to the original view or a hold, the codec's value again. The exit
// trigger is the codec's own pause release (A.releaseCaller). MGSTT_CODEC_LIVE_DRAW=0: the trigger left alone.
void drawTriggerLive(bool live) {
    static const bool on = !(rt::envGet("MGSTT_CODEC_LIVE_DRAW") && rt::envGet("MGSTT_CODEC_LIVE_DRAW")[0] == '0');
    if (!on) return;
    // (MGSTT_CODEC_LIVE_DIFF: the renderer before the codec and with it) the codec's opening turns the main
    // channel off (channel 1 +0x384: 1 -> 0, MGS1's DG_StopMainChanlSystem), puts -1 in channels 2 and 3 +0x388, sets
    // +0x1280 and the codec-only draw mode (dgStop, 7F12ADE0 then draws only objects with bit 0x8000). Live: the
    // values the game has in play; the codec's own back for its original view.
    const u32 base = A.dgClose - 0x1278;  // (the renderer's channels, 0x3B4 each)
    // (the world's channel is the first one, base +0x384 = 80597080 in the diff; the 0x3B4 put there before
    // lit the codec's own channel instead - RenderView ran on 805970B0 only and the world stayed black)
    const u32 at[5] = {A.dgStop, base + 0x1280, base + 0x384, base + 2 * 0x3B4 + 0x388, base + 3 * 0x3B4 + 0x388};
    // (9398 world draws a frame at the heliport, 511 in play)
    // the play values are the area's own, taken every frame of play with no codec (realtimeCodecSchedulerBegin): the
    // fixed {0,0,1,1,1} of the first test area lit channels 2 and 3 where the heliport has other values.
    // MGSTT_CODEC_LIVE_PLAYW=0: the fixed values
    static const bool areaValues =
        !(rt::envGet("MGSTT_CODEC_LIVE_PLAYW") && rt::envGet("MGSTT_CODEC_LIVE_PLAYW")[0] == '0');
    u32 play[5] = {0, 0, 1, 1, 1};
    if (areaValues && s_dgPlaySeen)
        for (int i = 0; i < 5; ++i) play[i] = s_dgPlayW[i];
    if (live) {
        if (!s_dgForced) {
            for (int i = 0; i < 5; ++i) {
                s_dgSavedW[i] = rd32(at[i]);
                wr32(at[i], play[i]);
            }
            s_dgForced = true;
            logf("codec", "live: the renderer's words %X %X %X %X %X (the codec's) -> %X %X %X %X %X (%s)",
                 s_dgSavedW[0], s_dgSavedW[1], s_dgSavedW[2], s_dgSavedW[3], s_dgSavedW[4], play[0], play[1], play[2],
                 play[3], play[4], areaValues && s_dgPlaySeen ? "the area's in play" : "fixed");
            // GM_GameStatus: the codec's opening ORs in 0xF, which keeps the game's HUD (the item boxes, the
            // life) off: taken off while live, so the HUD is drawn as in play; the codec's close takes them off anyway.
            // MGSTT_CODEC_LIVE_STATUS=<mask>: other bits (0: no HUD under the call)
            static const u32 statusMask = envU32("MGSTT_CODEC_LIVE_STATUS", 0xF);
            s_statusCleared = rd32(A.gameStatus) & statusMask;
            if (statusMask) {
                wr32(A.gameStatus, rd32(A.gameStatus) & ~statusMask);
                logf("codec", "live: game status %08X, bits %08X off", rd32(A.gameStatus) | s_statusCleared,
                     s_statusCleared);
            }
            logf("codec",
                 "live: the draw trigger let go (%X %X %X %X %X -> as in play): the world drawn behind the call vi=%u",
                 s_dgSavedW[0], s_dgSavedW[1], s_dgSavedW[2], s_dgSavedW[3], s_dgSavedW[4], viRetraceCount());
        }
    } else if (s_dgForced) {
        for (int i = 0; i < 5; ++i) wr32(at[i], s_dgSavedW[i]);
        wr32(A.gameStatus, rd32(A.gameStatus) | s_statusCleared);
        s_statusCleared = 0;
        s_dgForced = false;
        logf("codec", "live: the draw trigger back to the codec's vi=%u", viRetraceCount());
    }
}
std::atomic<u32> s_startAAt{0}, s_incomingAt{0};  // the last retrace with START + A down / the incoming call's prompt
std::atomic<int> s_kind{
    0};  // 0 none, 1 an incoming call answered, 2 a call the game opened itself, 3 the player's codec
u32 s_liveAt = 0;  // the retrace the actors began to run under the call
std::atomic<bool> s_hold{false};  // a danger came during the live call: the actors wait again (the original pause)
std::string s_callStage;  // the stage the call began in
// an alert or
// an evasion under the live call: the codec's own actor and its voice wait, the game goes on; back to sneaking or caution:
// they go on from where they were. MGSTT_CODEC_LIVE_ALERT_PAUSE=0: not paused
std::atomic<bool> s_alertPaused{false};
std::atomic<u32> s_toggles{0};  // (input.cpp: the buttons held at a switch of view)
u32 s_frozenActor = 0;
u32 s_liveAtFirst =
    0;  // (test: MGSTT_CODEC_TEST_ALERT counts from here)  // the codec's actor whose function is held at 0 for the codec's pass

void wr32be(u8* p, u32 v) {
    p[0] = u8(v >> 24);
    p[1] = u8(v >> 16);
    p[2] = u8(v >> 8);
    p[3] = u8(v);
}
u32 rd32be(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]; }

u32 envU32(const char* name, u32 fallback) {
    const char* v = rt::envGet(name);
    return v && *v ? u32(strtoul(v, nullptr, 0)) : fallback;
}

struct Trace {
    std::mutex mutex;
    MgsRtCodecPolicy policy{};
    u32 sequence = 0;
    bool open = false;
    std::array<u64, 96> textures{};
    size_t textureCount = 0;
    u32 actor = 0;
    u32 actorPhase = 0;
    u32 track = 0;
    u32 actorLines = 0;
};

Trace& trace() {
    static Trace instance;
    return instance;
}

std::string levelWords() {
    std::string out;
    char b[16];
    for (u32 i = 0; i < kLevels; ++i) {
        snprintf(b, sizeof b, "%s%X", i ? " " : "", peekGuest32(A.actorLists + i * kLevelSize + 0x40));
        out += b;
    }
    return out;
}

// each level's actors (their update routines), for the log: which levels may run under a call
void logLevelActors() {
    for (u32 i = 0; i < kLevels; ++i) {
        std::string line;
        u32 actor = peekGuest32(A.actorLists + i * kLevelSize), n = 0;
        char b[24];
        while (actor && n < 24) {
            snprintf(b, sizeof b, " %08X", peekGuest32(actor + 4));
            line += b;
            actor = peekGuest32(actor);
            ++n;
        }
        logf("codec", "level %u pause %X: %u actors:%s", i, peekGuest32(A.actorLists + i * kLevelSize + 0x40), n,
             line.c_str());
    }
}

}  // namespace

void diffLog();  // (MGSTT_CODEC_LIVE_DIFF, below)

bool realtimeCodecTracing() {
    static const bool enabled = envFlag("MGSTT_REALTIME_CODEC_TRACE");
    return enabled;
}

// every edition; the secret menu's switch (codec_live=1, off by default) or MGSTT_REALTIME_CODEC=1, read each time
// (the menu changes it in the game). MGSTT_REALTIME_CODEC=0: off whatever the setting says.
bool realtimeCodecEnabled() {
    static const char* env = rt::envGet("MGSTT_REALTIME_CODEC");
    if (env && *env) return *env == '1';
    return settings::get().codecHud;
}

bool realtimeCodecHudActive() { return realtimeCodecOwnsCall() && showOnHud.load(); }

bool realtimeCodecOwnsCall() { return activeCall.load(); }

u32 realtimeCodecToggleCount() { return s_toggles.load(); }

bool realtimeCodecVoicePaused() {
    return s_alertPaused.load() && realtimeCodecLive();  // (the original view: its voice as the original)
}

bool realtimeCodecLive() { return livePhase.load() == 3 && activeCall.load() && showOnHud.load() && !s_hold.load(); }

// the HUD layout of the call's pieces: a mission call from its first picture (the game's frozen picture behind until its
// first voice), the player's own codec only once one of its calls is live (the tuner stays the original)
bool realtimeCodecHudLayout() {
    const int phase = livePhase.load();
    // (once the lines were over - s_hold - the tuner's pieces were still laid out as the card: not any more)
    return activeCall.load() && showOnHud.load() && !s_hold.load() &&
           (phase == 3 || (phase >= 1 && s_kind.load() != 3));
}

bool realtimeCodecToggleView() {
    if (!activeCall.load()) return false;
    const bool hud = !showOnHud.load();
    showOnHud.store(hud);
    s_toggles.fetch_add(1);
    logf("codec", "same call view=%s vi=%u", hud ? "hud" : "classic", viRetraceCount());
    return true;
}

u32 realtimeCodecSchedulerMask(u32 pauseMask) {
    return realtimeCodecLive() && pauseMask == kRadioPause ? 0u : pauseMask;
}

// The scheduler's pass with the radio's bit off its levels' pause words - only for the pass: the mask itself stays, so
// the script, the codec, its audio and its exit see the radio's pause as the original does. Other pause owners (the
// pause menu, a cinematic...) win: any other bit in the mask and nothing changes. MGSTT_CODEC_LIVE_SCHEDULER=0: the call
// is drawn live but the actors stay stopped (the game does not move).
bool realtimeCodecSchedulerBegin(u32 address) {
    if (address != A.scheduler) return false;
    if (!activeCall.load() && !codecShown() && gameInPlay()) {  // (the renderer's words in play: the live call's own)
        const u32 base = A.dgClose - 0x1278;
        const u32 at[5] = {A.dgStop, base + 0x1280, base + 0x384, base + 2 * 0x3B4 + 0x388, base + 3 * 0x3B4 + 0x388};
        // (only a frame the world is really drawn in: the main channel on, no codec-only mode - not the codec's opening)
        if (peekGuest32(at[0]) == 0 && peekGuest32(at[2]) == 1) {
            for (int i = 0; i < 5; ++i) s_dgPlayW[i] = peekGuest32(at[i]);
            s_dgPlaySeen = true;
        }
        for (u32 i = 0; i < kGclStateBytes; i += 4) wr32be(s_gclPlay.data() + i, peekGuest32(A.gclState + i));
        for (u32 i = 0; i < kGclStackBytes; i += 4)
            wr32be(s_gclPlay.data() + kGclStateBytes + i, peekGuest32(A.actorLists - kGclStackBytes + i));
        s_gclPlaySeen = true;
    }
    const int phase = livePhase.load();
    if (phase == 2 && activeCall.load()) {
        static const u32 delay = envU32("MGSTT_CODEC_LIVE_DELAY", 2);
        if (viRetraceCount() - voiceAt.load() >= delay) {
            livePhase.store(3);
            s_liveAt = viRetraceCount();
            s_liveAtFirst = s_liveAt;
            logf("codec", "live: the actors run under the call vi=%u (voice read at vi=%u) mask=%08X levels=%s",
                 viRetraceCount(), voiceAt.load(), peekGuest32(A.pauseMask), levelWords().c_str());
            logLevelActors();
            if (envFlag("MGSTT_CODEC_LIVE_DIFF")) diffLog();
        }
    }
    // (the danger policy, the part that can break the game) a new stage under the call - a door, a lift, a vent: the
    // codec's data lives in the stage's memory - stops the actors again for the rest of the call (the original pause:
    // the stage change waits for the call's end). MGSTT_CODEC_LIVE_STAGE_HOLD=0: not held.
    if (livePhase.load() == 3 && activeCall.load() && !s_hold.load()) {
        static const bool stageHold =
            !(rt::envGet("MGSTT_CODEC_LIVE_STAGE_HOLD") && rt::envGet("MGSTT_CODEC_LIVE_STAGE_HOLD")[0] == '0');
        const std::string stage = currentStage();
        if (stageHold && !s_callStage.empty() && stage != s_callStage) {
            s_hold.store(true);
            logf("codec", "live: the stage changes under the call (%s -> %s): the actors wait for its end vi=%u",
                 s_callStage.c_str(), stage.c_str(), viRetraceCount());
        }
    }
    if (livePhase.load() == 3 && activeCall.load() && showOnHud.load() && !s_hold.load()) {
        static const bool alertPause =
            !(rt::envGet("MGSTT_CODEC_LIVE_ALERT_PAUSE") && rt::envGet("MGSTT_CODEC_LIVE_ALERT_PAUSE")[0] == '0');
        int alert = gameAlertPhase();
        // MGSTT_CODEC_TEST_ALERT="<from>:<to>": an alert from <from> to <to> seconds after the call went live
        if (static const char* t = rt::envGet("MGSTT_CODEC_TEST_ALERT"); t && *t) {
            float a = 0, b = 0;
            if (sscanf(t, "%f:%f", &a, &b) == 2 && s_liveAtFirst) {
                const float sec = float(viRetraceCount() - s_liveAtFirst) / 60.f;
                if (sec >= a && sec < b) alert = 1;
            }
        }
        if (alertPause && !s_alertPaused.load() && (alert == 1 || alert == 2)) {
            s_alertPaused.store(true);
            logf("codec", "live: %s under the call: the codec and its voice wait, the game goes on vi=%u",
                 alert == 1 ? "an alert" : "an evasion", viRetraceCount());
        } else if (s_alertPaused.load() && alert != 1 && alert != 2) {
            s_alertPaused.store(false);
            s_liveAt = viRetraceCount();  // (the lines' end watched again from here: no face while it waited)
            logf("codec", "live: the chase is over (phase %d): the call goes on vi=%u", alert, viRetraceCount());
        }
    }
    // Snake down under a live call: the game's
    // death and Game Over do not run with the codec's actor alive over them - the original codec for the rest of the
    // call (its pause, as the original game), then the death goes on. MGSTT_CODEC_LIVE_DEATH_HOLD=0: as before
    if (livePhase.load() == 3 && activeCall.load() && !s_hold.load()) {
        static const bool deathHold =
            !(rt::envGet("MGSTT_CODEC_LIVE_DEATH_HOLD") && rt::envGet("MGSTT_CODEC_LIVE_DEATH_HOLD")[0] == '0');
        static int lastLife = -9999;  // (the life the death watch sees, logged when it changes)
        if (const int life = snakeLifeNow(); life != lastLife) {
            logf("codec", "live: Snake's life %d (was %d) vi=%u", life, lastLife, viRetraceCount());
            lastLife = life;
        }
        if (deathHold && snakeLifeNow() <= 0) {
            s_hold.store(true);
            s_alertPaused.store(false);
            logf("codec", "live: Snake is down under the call: the original codec for the rest of it vi=%u",
                 viRetraceCount());
        }
    }
    // (the exit trigger) the call's lines are over and the codec is back on its tuner (the player's codec: Snake may
    // call another frequency or leave) - its screen has no faces any more: the original codec again, paused, for its
    // own exit. A call the game opened closes itself a moment later (pauseClear, realtimeCodecClosed).
    // MGSTT_CODEC_LIVE_LINES_END=0: not watched (the tuner's pieces over the running game).
    if (realtimeCodecLive() && !s_alertPaused.load() && viRetraceCount() - s_liveAt > 120) {
        static const bool linesEnd =
            !(rt::envGet("MGSTT_CODEC_LIVE_LINES_END") && rt::envGet("MGSTT_CODEC_LIVE_LINES_END")[0] == '0');
        const u64 age = gfx::codecLivePortraitAge();
        if (linesEnd && age > 45) {
            s_hold.store(true);
            logf("codec", "live: the call's lines are over (no face for %llu frames): the original codec again vi=%u",
                 (unsigned long long)age, viRetraceCount());
        }
    }
    static const bool schedulerOn =
        !(rt::envGet("MGSTT_CODEC_LIVE_SCHEDULER") && rt::envGet("MGSTT_CODEC_LIVE_SCHEDULER")[0] == '0');
    drawTriggerLive(activeCall.load() && realtimeCodecLive() && realtimeCodecEnabled() && schedulerOn &&
                    rd32(A.pauseMask) == kRadioPause);
    if (!realtimeCodecLive() || !realtimeCodecEnabled()) return false;
    static const bool scheduler =
        !(rt::envGet("MGSTT_CODEC_LIVE_SCHEDULER") && rt::envGet("MGSTT_CODEC_LIVE_SCHEDULER")[0] == '0');
    if (!scheduler) return false;
    const u32 mask = rd32(A.pauseMask);
    if (mask != kRadioPause) {
        static u32 lastOther = 0;
        if (mask != lastOther)
            logf("codec", "live: another pause owner (mask %08X): the actors wait vi=%u", mask, viRetraceCount());
        lastOther = mask;
        return false;
    }
    static u32 passes = 0;
    // MGSTT_CODEC_LIVE_QLOG=<n> (diagnosis, PAL): the renderer's object queue count (80583994) every n passes
    static const u32 qlog = envU32("MGSTT_CODEC_LIVE_QLOG", 0);
    if (qlog && passes % qlog == 0)
        logf("codec", "live: queue %u objects, list %08X %08X vi=%u", peekGuest32(0x80583994), peekGuest32(0x80583990),
             peekGuest32(0x80583998), viRetraceCount());
    if (passes++ % 300 == 0) logf("codec", "live: scheduler pass %u vi=%u", passes, viRetraceCount());
    return true;
}

// (the actors released in the same pass ran script commands while the call's script - its own fiber,
// halfway through a command - kept the interpreter's state: its next parameter read a null pointer, FATAL at 7F24C740,
// as R5's) the scheduler runs four times, in the levels' own order: 0 (the daemon: it reads the controllers), 1 (the
// codec - with the controllers hidden; the original view
// gets them again), the released levels 2-10 (the game: Snake, the guards, the camera; the interpreter's state kept
// before them and put back after them, so the call's script finds its command as it left it), then 11. MGS1's decomp
// (menu/radio.c): the radio opens with GV_PauseLevel |= 1 and closes clearing it; a level runs when (its word & the
// mask) == 0. MGSTT_CODEC_LIVE_LEVELS=<mask>: which paused levels run (default all); MGSTT_CODEC_LIVE_PADS=1: the codec
// gets the controllers too (a press skips its lines again).
void realtimeCodecSchedulerGroup(int group) {
    static const u32 levels = envU32("MGSTT_CODEC_LIVE_LEVELS", 0xFFF);
    static const bool gclPlay =
        !(rt::envGet("MGSTT_CODEC_LIVE_GCL_PLAY") && rt::envGet("MGSTT_CODEC_LIVE_GCL_PLAY")[0] == '0');
    static const bool padsToCodec = envFlag("MGSTT_CODEC_LIVE_PADS");
    if (s_frozenActor) {  // (the codec's pass is over: its actor gets its function back)
        if (rd32(s_frozenActor + 4) == 0) wr32(s_frozenActor + 4, A.codecActorTick);
        s_frozenActor = 0;
    }
    if (group == 1 && s_alertPaused.load()) {  // (the scheduler skips an actor whose function is 0: 7F0FBA8C in PAL)
        for (u32 i = 0; i < kLevels && !s_frozenActor; ++i)
            for (u32 actor = rd32(A.actorLists + i * kLevelSize), n = 0; actor && n < 256; actor = rd32(actor), ++n)
                if (rd32(actor + 4) == A.codecActorTick) {
                    s_frozenActor = actor;
                    wr32(actor + 4, 0);
                    break;
                }
    }
    if (group == 0) {
        s_cleared = 0;
        for (u32 i = 0; i < kLevels; ++i) s_levelWords[i] = rd32(A.actorLists + i * kLevelSize + 0x40);
    }
    if (s_padsHidden) {  // (after the codec's level: the controllers back for the game)
        for (u32 n = 0; n < kPadEntries; ++n)
            for (u32 i = 0; i < kPadButtons; i += 4)
                wr32(A.pads + n * kPadEntry + i, rd32be(s_pads.data() + n * kPadButtons + i));
        s_padsHidden = false;
    }
    if (group == 3 &&
        s_dgForced) {  // (the renderer's daemon is in level 11: the play values, whatever the codec's level wrote)
        const u32 base = A.dgClose - 0x1278;
        wr32(A.dgStop, 0), wr32(base + 0x1280, 0), wr32(base + 0x384, 1);
    }
    if (group == 3) {  // (the released levels are done: the call's script gets its interpreter back)
        if (s_gclPlaySeen && gclPlay) {  // (the game's side kept for the next pass)
            for (u32 i = 0; i < kGclStateBytes; i += 4) wr32be(s_gclPlay.data() + i, rd32(A.gclState + i));
            for (u32 i = 0; i < kGclStackBytes; i += 4)
                wr32be(s_gclPlay.data() + kGclStateBytes + i, rd32(A.actorLists - kGclStackBytes + i));
        }
        for (u32 i = 0; i < kGclStateBytes; i += 4) wr32(A.gclState + i, rd32be(s_gcl.data() + i));
        for (u32 i = 0; i < kGclStackBytes; i += 4)
            wr32(A.actorLists - kGclStackBytes + i, rd32be(s_gcl.data() + kGclStateBytes + i));
    }
    for (u32 i = 0; i < kLevels; ++i) {
        const int g = i == 0 ? 0 : i == 1 ? 1 : i <= 10 ? 2 : 3;
        const u32 word = s_levelWords[i];
        bool run = g == group && !(word & kRadioPause);
        if (g == group && (word & kRadioPause) && group == 2 && (levels & (1u << i))) {
            run = true;
            s_cleared |= 1u << i;
        }
        wr32(A.actorLists + i * kLevelSize + 0x40, run ? word & ~kRadioPause : word | kRadioPause);
    }
    if (group == 1 && !padsToCodec) {
        for (u32 n = 0; n < kPadEntries; ++n)
            for (u32 i = 0; i < kPadButtons; i += 4) {
                const u32 at = A.pads + n * kPadEntry + i;
                wr32be(s_pads.data() + n * kPadButtons + i, rd32(at));
                wr32(at, 0);
            }
        s_padsHidden = true;
    }
    if (group == 2) {
        for (u32 i = 0; i < kGclStateBytes; i += 4) wr32be(s_gcl.data() + i, rd32(A.gclState + i));
        for (u32 i = 0; i < kGclStackBytes; i += 4)
            wr32be(s_gcl.data() + kGclStateBytes + i, rd32(A.actorLists - kGclStackBytes + i));
        if (s_gclPlaySeen && gclPlay) {  // (the game's actors get the interpreter as in play)
            for (u32 i = 0; i < kGclStateBytes; i += 4) wr32(A.gclState + i, rd32be(s_gclPlay.data() + i));
            for (u32 i = 0; i < kGclStackBytes; i += 4)
                wr32(A.actorLists - kGclStackBytes + i, rd32be(s_gclPlay.data() + kGclStateBytes + i));
        }
        static u32 logged = 0;
        if (logged++ == 0)
            logf("codec", "live: four passes, levels released %03X, the controllers hidden from the codec: %s",
                 s_cleared, padsToCodec ? "no (MGSTT_CODEC_LIVE_PADS=1)" : "yes");
    }
}

void realtimeCodecSchedulerEnd() {
    if (s_frozenActor) {
        if (rd32(s_frozenActor + 4) == 0) wr32(s_frozenActor + 4, A.codecActorTick);
        s_frozenActor = 0;
    }
    for (u32 i = 0; i < kLevels; ++i) wr32(A.actorLists + i * kLevelSize + 0x40, s_levelWords[i]);
    s_cleared = 0;
}

void realtimeCodecIncomingPrompt() { s_incomingAt.store(viRetraceCount() | 1u); }

// MGSTT_CODEC_LIVE_DIFF=1 (diagnosis): the renderer's words before the codec (START + A) and once the call is live
struct DiffRange {
    u32 at, bytes;
};
constexpr DiffRange kDiff[] = {{0x80588000, 0x1000}, {0x80596CFC, 0x1290}, {0x80556C00, 0x200}};
std::vector<u32> s_diffBefore;
void diffTake(std::vector<u32>& out) {
    out.clear();
    for (const auto& r : kDiff)
        for (u32 i = 0; i < r.bytes; i += 4) out.push_back(peekGuest32(r.at + i));
}
void diffLog() {
    if (s_diffBefore.empty()) return;
    std::vector<u32> now;
    diffTake(now);
    size_t k = 0, n = 0;
    for (const auto& r : kDiff)
        for (u32 i = 0; i < r.bytes; i += 4, ++k)
            if (now[k] != s_diffBefore[k] && n++ < 120)
                logf("codec", "diff %08X: %08X -> %08X", r.at + i, s_diffBefore[k], now[k]);
    logf("codec", "diff: %zu words changed", n);
}

void realtimeCodecPad(bool startA) {
    static bool was = false;
    if (startA) s_startAAt.store(viRetraceCount() | 1u);
    static const bool diff = envFlag("MGSTT_CODEC_LIVE_DIFF");
    if (diff && startA && !was && !activeCall.load()) diffTake(s_diffBefore);
    if (startA && !was && !activeCall.load())
        gfx::codecPlayFrameLogArm();  // (MGSTT_CODEC_LIVE_DRAWLOG: the play frame too)
    was = startA;
}

// (511 world draws a frame at the heliport in play,
// 9500 under the live call, piling up over its first 20 s) the codec's opening (7F24AEF0 in PAL) frees every object's
// draw packets (7F123D04): its own screen does not need the world. Live, the world is drawn and they were built again
// every frame without the ones before going. With the live Codec on, the opening keeps them (the original view draws only
// the codec's objects anyway). MGSTT_CODEC_LIVE_KEEP_PACKETS=0: freed as the original. PAL for now.
const u32 kFreePackets = gameSym("FreePackets"), kCodecOpening = gameSym("CodecOpening"),
          kCodecOpeningEnd = gameSym("CodecOpeningEnd");
bool realtimeCodecSkipsFunction(u32 address, const Ctx& context) {
    if (!kFreePackets || address != kFreePackets || !realtimeCodecEnabled()) return false;
    static const bool keep =
        !(rt::envGet("MGSTT_CODEC_LIVE_KEEP_PACKETS") && rt::envGet("MGSTT_CODEC_LIVE_KEEP_PACKETS")[0] == '0');
    if (!keep || context.lr < kCodecOpening || context.lr >= kCodecOpeningEnd) return false;
    logf("codec", "the codec's opening keeps the world's draw packets (lr %08X) vi=%u", context.lr, viRetraceCount());
    return true;
}

bool realtimeCodecTracksFunction(u32 address) {
    return (kFreePackets && address == kFreePackets) || address == A.scheduler || address == A.codecEntry ||
           address == A.codecActorTick || address == A.codecPartyVoiceReset || address == A.codecDialogueParse ||
           address == A.pauseClear;
}

void realtimeCodecFunctionEntry(u32 address, const Ctx& context) {
    if (address == A.pauseClear) {
        if (context.lr == A.releaseCaller && context.r[3] == kRadioPause && activeCall.exchange(false)) {
            logf("codec", "native call released vi=%u (live phase %d)", viRetraceCount(), livePhase.load());
            realtimeCodecClosed();
        }
        return;
    }
    if (!realtimeCodecTracing() || address == A.scheduler) return;
    auto& s = trace();
    std::lock_guard lock(s.mutex);
    if (s.actorLines >= 160) return;

    const u32 owner = context.r[3];
    if (address == A.codecActorTick) {
        // The audit verifies these loads. Log the words verbatim while tracing audio ownership.
        if ((owner & 3u) || owner < 0x80000000u || owner > 0x81800000u - 0x224u) return;
        const u32 track = peekGuest32(owner + 0x1D8u);
        const u32 phase = peekGuest32(owner + 0x1DCu);
        if (owner == s.actor && track == s.track && phase == s.actorPhase) return;
        s.actor = owner;
        s.track = track;
        s.actorPhase = phase;
        logf("codec-v81", "actor vi=%u disc=%d object=%08X phase=%u track-word=%08X lr=%08X", viRetraceCount(),
             discNumber() + 1, owner, phase, track, context.lr);
    } else {
        logf("codec-v81", "routine vi=%u disc=%d pc=%08X r3=%08X r4=%08X lr=%08X", viRetraceCount(), discNumber() + 1,
             address, owner, context.r[4], context.lr);
    }
    ++s.actorLines;
}

void realtimeCodecOpened(u32 caller, u32 background, bool black) {
    const bool inspect = realtimeCodecTracing() || realtimeCodecEnabled();
    const auto stack = inspect ? guestBacktrace() : std::string{};
    if (realtimeCodecEnabled() && caller == A.snapshotCaller && !black && stack.find(A.stack) != std::string::npos) {
        // Keep manually opened Codec calls in the native view;
        // the mission's calls - one answered at its CALL prompt, or one the game opens
        // itself - go live; the codec the player opens is the original (F8 / the pad's toggle: live inside one of its
        // calls). MGSTT_CODEC_LIVE_ANY=1: every call live.
        const u32 now = viRetraceCount(), incoming = s_incomingAt.load(), startA = s_startAAt.load();
        const int kind = incoming && s32(now - incoming) < 1200 ? 1 : (startA && s32(now - startA) < 90 ? 3 : 2);
        s_kind.store(kind);
        static const bool any = envFlag("MGSTT_CODEC_LIVE_ANY");
        // the mission's calls in the game unless the menu's option says
        // the original window; the player's own codec the original (F8 / L3+R3: live)
        showOnHud.store(any || (kind != 3 && !settings::get().codecMissionNative));
        s_hold.store(false);
        s_alertPaused.store(false);
        s_callStage = currentStage();
        activeCall.store(true);
        livePhase.store(1);
        logf("codec", "call kind: %s (prompt %d, start+a %d retraces ago) -> %s",
             kind == 1   ? "incoming, answered"
             : kind == 2 ? "opened by the game"
                         : "the player's codec",
             incoming ? int(now - incoming) : -1, startA ? int(now - startA) : -1,
             showOnHud.load() ? "live" : "the original codec");
        logf("codec", "native call captured vi=%u view=%s pause=%08X levels=%s", viRetraceCount(),
             showOnHud.load() ? "hud" : "classic", peekGuest32(A.pauseMask), levelWords().c_str());
    } else if (realtimeCodecEnabled()) {
        logf("codec", "codec background not the call's (caller %08X, black %d): the original screen; stack %s", caller,
             int(black), stack.c_str());
    }
    gfx::codecHudBegin();
    if (!realtimeCodecTracing()) return;
    auto& s = trace();
    std::lock_guard lock(s.mutex);
    mgs_rtcodec_reset(&s.policy);
    s.open = true;
    s.textureCount = 0;
    logf("codec-v81", "open call=%u vi=%u disc=%d caller=%08X xfb=%08X black=%d binding=unqualified", ++s.sequence,
         viRetraceCount(), discNumber() + 1, caller, background, int(black));
    logf("codec-v81", "open stack call=%u %s", s.sequence, stack.c_str());
}

void realtimeCodecClosed() {
    activeCall.store(false);
    s_dgForced = false;  // (the codec's close swapped its own value back)
    s_statusCleared = 0;
    if (livePhase.exchange(0) == 3)
        logf("codec", "live: the call ended, the game goes on as the original vi=%u", viRetraceCount());
    gfx::codecHudEnd();
    if (!realtimeCodecTracing()) return;
    auto& s = trace();
    std::lock_guard lock(s.mutex);
    s.open = false;
    mgs_rtcodec_reset(&s.policy);
    logf("codec-v81", "close call=%u vi=%u disc=%d textures=%zu", s.sequence, viRetraceCount(), discNumber() + 1,
         s.textureCount);
}

void realtimeCodecDiscRead(u64 offset, u32 bytes, u32 destination) {
    if (!realtimeCodecTracing() && !activeCall.load()) return;
    const std::string path = discFileAt(offset);
    std::string_view name = path;
    const auto slash = name.find_last_of("/\\");
    if (slash != std::string_view::npos) name.remove_prefix(slash + 1);
    name = name.substr(0, name.find("+0x"));
    if (name != "codec.dat" && name != "face.dat" && name != "vox.dat") return;

    if (name == "vox.dat" && activeCall.load()) {
        int one = 1;
        if (livePhase.compare_exchange_strong(one, 2)) {
            voiceAt.store(viRetraceCount());
            logf("codec", "live: the call's first voice read vi=%u (%s, %X bytes)", viRetraceCount(), path.c_str(),
                 bytes);
        }
    }
    if (!realtimeCodecTracing()) return;
    auto& s = trace();
    std::lock_guard lock(s.mutex);
    logf("codec-v81", "read scope=%s call=%u vi=%u disc=%d file=%s offset=%08llX bytes=%X dst=%08X",
         s.open ? "screen" : "outside", s.open ? s.sequence : 0, viRetraceCount(), discNumber() + 1, path.c_str(),
         static_cast<unsigned long long>(offset), bytes, destination);
}

void realtimeCodecTexture(u32 address, u32 format, u32 width, u32 height, u64 hash) {
    auto& s = trace();
    std::lock_guard lock(s.mutex);
    // This identifies candidates by size only. A native cue must establish ownership before HUD playback.
    const bool incoming = width == 330 && height == 14 && format == 14;
    if ((!s.open && !incoming) || s.textureCount == s.textures.size()) return;
    for (size_t i = 0; i < s.textureCount; ++i)
        if (s.textures[i] == hash) return;
    s.textures[s.textureCount++] = hash;
    logf("codec-v81", "texture-candidate call=%u vi=%u addr=%08X fmt=%u size=%ux%u hash=%016llX",
         s.open ? s.sequence : 0, viRetraceCount(), address, format, width, height,
         static_cast<unsigned long long>(hash));
}

}  // namespace rt
