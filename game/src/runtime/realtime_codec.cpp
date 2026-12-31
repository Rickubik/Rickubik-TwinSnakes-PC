#include "../../config/addresses.h"
#include "realtime_codec.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

extern "C" {
#include "realtime_codec_core.h"
}

#include "codec_answer.h"
#include "codec_state.h"
#include "posture.h"
#include "runtime.h"
#include "settings.h"
#include "gfx/codec_hud.h"
#include "hle_game_internal.h"

namespace rt {
std::string areaText();  // hle_options.cpp: "stage ..." or "loading stage ... from ..."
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
// the actors' mail, at the same distance from the scheduler in every edition (one object file): the daemon that hands a
// frame's messages over (only with no pause at all) and the routine an actor reads its own with (none under a pause)
const u32 kMailDaemon = A.scheduler + 0xB50, kMailRead = A.scheduler + 0x195C;
// the two boxes, in turn the one actors read and the one they write: 0x1010 bytes each, +0x800 how many messages
using addr::kMailBoxes;
u32 mailToRead() { return kMailBoxes + (rd32(kMailBoxes - 0x10) & 1) * 0x1010 + 0x800; }
int s_group = -1;  // the pass under way (realtimeCodecSchedulerGroup), -1 outside one
constexpr u32 kLevels = 12, kLevelSize = 0x44;

// The routine the scheduler's loop calls after each actor (a reset under way: the word it returns), in the game's main
// program: four instructions, lis / addi / lwz / blr, the same in every edition (the module's code is not in the
// game's memory, its main program's is). Anything else and the passes stay the game's own (realtimeCodecSchedulerPass).
using addr::kResetRead;
struct SchedulerCode {
    u32 resetWord = 0;
    bool ok = false;
};
const SchedulerCode& schedulerCode() {
    static const SchedulerCode code = [] {
        SchedulerCode r;
        const u32 fn = kResetRead;
        const u32 lis = peekGuest32(fn), addi = peekGuest32(fn + 4);
        if ((lis & 0xFFFF0000u) != 0x3C600000u || (addi & 0xFFFF0000u) != 0x38630000u ||
            peekGuest32(fn + 8) != 0x80630000u || peekGuest32(fn + 12) != 0x4E800020u)
            return r;
        r.resetWord = ((lis & 0xFFFFu) << 16) + u32(s32(s16(addi & 0xFFFFu)));
        r.ok = true;
        return r;
    }();
    return code;
}
// the codec's daemon: in level 1 in play as under a call; it opens the calls (CodecActorTick stops at the radio's bit)
// and hands the controllers to the call's screens. Its actor is CodecActorTick's r3.
u32 s_codecDaemon = 0;
bool playMaskOn() {
    static const bool on =
        !(rt::envGet("MGSTT_CODEC_LIVE_PLAYMASK") && rt::envGet("MGSTT_CODEC_LIVE_PLAYMASK")[0] == '0');
    return on;
}
bool livePasses() { return playMaskOn() && schedulerCode().ok; }

// The live call: 0 none; 1 the codec's screen is up (the game paused, as the original: the tuner, the incoming call's
// ring); 2 its first vox.dat read came (the voice of the first line: the script has built the dialogue - R5 released
// the actors before that and the script read a null pointer); 3 the actors run under the call.
std::atomic<int> livePhase{0};
std::atomic<u32> voiceAt{0};
std::atomic<bool> activeCall{false};
std::atomic<bool> showOnHud{true};
// The story's own call as a scene ends, in the scene's stage: there is no area behind it, only the scene's last picture
// (Snake with his hand to his ear, more often than not), which the Codec takes for its background. Live, the call's card
// and words go over that picture, whole; nothing runs under it, as in the original - the script goes on from this call
// (another scene, an area), so there is nothing to walk in either.
std::atomic<bool> s_overPicture{false};
bool s_passesOverPicture = false;  // as this frame's passes began: the call may end in one of them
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
// A call that the area's script waits for, with Snake where it wants him: the heliport as he comes off the lift (Campbell
// and Mei Ling, how the radar works, Liquid leaving). In the original nothing answers to him from the first word until the
// Hind is gone; live he walked off, opened the pause and hit guards, and the alert left the call waiting and the story
// with it. No button reaches the game while such a call talks (realtimeCodecHoldsInput) - and all do in an alert.
std::atomic<bool> s_scripted{false};
// From the end of one until the next begins or the area gives way to the scene (Mei Ling's words about the radar, half a
// minute): when that began. Not after a call its player took to the Codec's own screen, where the game's ways are his
std::atomic<u32> s_between{0};
u32 s_dgSavedW[5] = {};
u32 s_dgPlayW[5] = {0, 0, 1, 1, 1};  // (the renderer's words as the game last had them in play, no codec open)
bool s_dgPlaySeen = false;
u32 envU32(const char* name, u32 fallback);
u32 s_statusCleared = 0;  // the GM_GameStatus bits taken off for the live call (MGSTT_CODEC_LIVE_STATUS)
bool s_dgForced = false;  // the draw trigger let go for the live call (the world drawn behind it)

// The two words that say which parts of the HUD are shown (GM_GameStatus and the script's own after it: the life
// bar is its bit 8). The codec's opening keeps them (a stack of 8: how many, the script's, the first ones) and its close
// (kCodecClose) puts them back: under the original call the game stands still. Live it goes on: what the area's script
// showed or hid meanwhile was undone, and the life bar never came back after the arrival's call.
const u32 kHudScript = A.gameStatus + 4, kHudKept = A.gameStatus + 0x78, kHudKeptScript = A.gameStatus + 0x7C,
          kHudKeptStatus = A.gameStatus + 0x9C, kCodecClose = A.releaseCaller - 0x78;
int s_hudEntry = -1;  // the codec's entry in that stack, -1 no live call

// The codec's close is about to take the last entry: the words as the game has them now. A window opened over the call
// has its entry over the codec's: one place down, for its own close.
void hudAsTheGameHasIt() {
    const int count = int(rd32(kHudKept)), entry = std::exchange(s_hudEntry, -1);
    if (entry < 0 || count <= entry || count > 8) return;
    const u32 before = rd32(kHudKeptStatus + 4 * entry), codecs = 0x40F;  // (the bits the codec raises itself)
    const u32 status = (rd32(A.gameStatus) & ~codecs) | (before & codecs), script = rd32(kHudScript);
    logf("codec", "live: the HUD's words %08X %08X before the call, %08X %08X at its end (%d over it) vi=%u", before,
         rd32(kHudKeptScript + 4 * entry), status, script, count - 1 - entry, viRetraceCount());
    for (int i = entry; i + 1 < count; ++i)
        for (u32 list : {kHudKeptStatus, kHudKeptScript}) wr32(list + 4 * i, rd32(list + 4 * (i + 1)));
    wr32(kHudKeptStatus + 4 * (count - 1), status);
    wr32(kHudKeptScript + 4 * (count - 1), script);
}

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
        if (s_hudEntry < 0) s_hudEntry = int(rd32(kHudKept)) - 1;  // (the codec's own: nothing else opened yet)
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
        // The codec's conversation, a few frames into the call, raises one bit more, which the game's own HUD keeps to
        // (the map, the item and weapon boxes: none of them for the whole call), and its close takes it off: off as long as
        // the game runs under the call. It goes back with the others for the original view.
        // MGSTT_CODEC_LIVE_STATUS=0: left alone too
        constexpr u32 kConversation = 0x400;
        static const bool hudToo = envU32("MGSTT_CODEC_LIVE_STATUS", 0xF) != 0;
        if (hudToo && (rd32(A.gameStatus) & kConversation)) {
            if (!(s_statusCleared & kConversation))
                logf("codec", "live: the conversation's bit off (status %08X): the map and the boxes as in play vi=%u",
                     rd32(A.gameStatus), viRetraceCount());
            wr32(A.gameStatus, rd32(A.gameStatus) & ~kConversation);
            s_statusCleared |= kConversation;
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
std::atomic<u32> s_closedAt{0};  // the retrace the last call was over
std::atomic<int> s_kind{
    0};  // 0 none, 1 an incoming call answered, 2 a call the game opened itself, 3 the player's codec
u32 s_liveAt = 0;  // the retrace the actors began to run under the call
std::atomic<bool> s_hold{false};  // a danger came during the live call: the actors wait again (the original pause)
std::string s_callStage;  // the stage the call began in
std::atomic<u32> s_areaAsked{
    0};  // the game's word for the next area it asked for under a live call (areaWaitsForTheCall)
// an alert or
// an evasion under the live call: the codec's own actor and its voice wait, the game goes on; back to sneaking or caution:
// they go on from where they were. MGSTT_CODEC_LIVE_ALERT_PAUSE=0: not paused
std::atomic<bool> s_alertPaused{false};
// The chase over, the call does not just take its place on the screen again: it rings, as the game's own calls do. One the
// game answers by itself (its orders: the codec's kind of call 3 to 5) comes back after a moment's ring; one it leaves to
// the player (kind 2: he answered it, or he made the call) waits for the codec's button.
// MGSTT_CODEC_LIVE_RING=0: back at once, as before
std::atomic<u32> s_ringSince{0};  // the retrace it began to ring again, 0 not ringing
std::atomic<bool> s_answered{false};
std::atomic<bool> s_playersCall{false};  // his to answer
constexpr u32 kRingOnce = 90, kRingLong = 480,
              kRingAgain = 1800;  // retraces: before an order; a ring; until the next one
bool s_openedInChase = false;  // the call opened in an alert or an evasion: the original codec, never switched to live
// The live call and the enemies (its danger style).
// A (the one in use): an alert or an evasion during a live call freezes it and takes it off the screen - the codec's
// own actor and its voice wait, the game goes on - until Snake gets away: back to caution or sneaking (the guards back
// to their posts, the radar free again) the call comes back live from where it stopped. A call that opens during an
// alert or an evasion is the original codec, the game paused under it, and its view cannot be switched to live.
// B (MGSTT_CODEC_LIVE_STYLE=B, a test only, in no menu): any danger, caution included, at the call's opening or during
// it, gives the original codec for the rest of the call. MGSTT_CODEC_LIVE_ALERT_PAUSE=0: neither.
int dangerStyle() {  // 0 none, 1 A, 2 B
    static const int st = [] {
        const char* off = rt::envGet("MGSTT_CODEC_LIVE_ALERT_PAUSE");
        if (off && off[0] == '0') return 0;
        const char* e = rt::envGet("MGSTT_CODEC_LIVE_STYLE");
        return e && (e[0] == 'B' || e[0] == 'b') ? 2 : 1;
    }();
    return st;
}
bool chasePhase(int phase) { return phase == 1 || phase == 2; }  // (an alert or an evasion: the radar jammed)
const char* phaseName(int phase) {
    return phase == 1 ? "an alert" : phase == 2 ? "an evasion" : phase == 3 ? "a caution" : "sneaking";
}
bool dangerPhase(int phase) { return phase >= 1 && phase <= 3; }
// the phase that sends a call to the original codec at its opening, by style
bool openingDanger(int phase) {
    return dangerStyle() == 2 ? dangerPhase(phase) : dangerStyle() == 1 && chasePhase(phase);
}
std::atomic<u32> s_toggles{0};  // (input.cpp: the buttons held at a switch of view)
bool s_faceSeen = false;  // this call has shown a face (the lines-over watch waits for it)
u32 s_waitSince = 0;  // the retrace a line whose voice was cut began to wait in the game (waitingLine)
u32 s_linesOverAt = 0;  // the retrace its lines were over (its close awaited in the game)
u32 s_openedAt = 0;  // the retrace the call's screen opened
// The game opens some calls over a black picture: an area still coming up (the dock's first one, 0.4 s in), a scene
// cut. Such a call opens in the game too: the area comes up behind it, its actors running with the game's own pause
// (realtimeCodecSchedulerPass; it was a portrait over a black screen while the game master and the fade saw the radio's
// bit). Tests only: MGSTT_CODEC_LIVE_LIT=<thousandths> sends a call over a picture darker than that to the original
// codec, MGSTT_CODEC_LIVE_SETTLE=<retraces> one under that long into its area (20 and 120 were the defaults).
// MGSTT_CODEC_LIVE_SETTLE=<retraces>: another length (0: live from the area's start, as before)
std::string s_playStage;
u32 s_playSince = 0;
// Another pause of the game's own under the live call (a scene, a screen of its script): the actors stop for it, and the
// call went on over a frozen or black picture. It is the original codec from there on.
u32 s_otherPauseAt = 0;
// The player asked for the Codec's own screen (F8, L3+R3) with Snake on his feet: he crouches, his hand to his ear, the
// picture goes dark and the screen is there, at the word the call had come to. When he asked; and the dark, from and to
std::atomic<u32> s_leavingAt{0}, s_darkFrom{0}, s_lightFrom{0};
std::atomic<bool> s_leftByHand{false};  // (its end lights the picture again, Snake where he crouched)
constexpr u32 kDark = 15;  // frames
u32 s_togglesAtOpen = 0;  // the switches of view counted at that moment (a call switched by hand stays as chosen)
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

// every edition; GAME > GAMEPLAY's choice (codec_live=1, off by default) or MGSTT_REALTIME_CODEC=1, read each time
// (the menu changes it in the game). MGSTT_REALTIME_CODEC=0: off whatever the setting says.
bool realtimeCodecEnabled() {
    static const char* env = rt::envGet("MGSTT_REALTIME_CODEC");
    if (env && *env) return *env == '1';
    return settings::get().codecHud;
}

bool realtimeCodecHudActive() { return realtimeCodecOwnsCall() && showOnHud.load(); }

bool realtimeCodecOwnsCall() { return activeCall.load(); }

u32 realtimeCodecToggleCount() { return s_toggles.load(); }

// (pressed a moment before the call is up, or as it ends, they are still meant for it: not the camera's nor a state's)
bool realtimeCodecTakesKeys() {
    if (activeCall.load()) return true;
    if (!realtimeCodecEnabled()) return false;
    const u32 now = viRetraceCount(), startA = s_startAAt.load(), over = s_closedAt.load();
    return (startA && now - startA + 1 < 91) || (over && now - over + 1 < 31);
}

bool realtimeCodecVoicePaused() {
    return s_alertPaused.load() && realtimeCodecLive();  // (the original view: its voice as the original)
}

// the call a chase stopped rings again: its CALL on the screen (codec_hud.cpp). It blinks as the game's own does
bool realtimeCodecRings() { return s_ringSince.load() && realtimeCodecHidden(); }
bool realtimeCodecRingLit() {
    const u32 for_ = (viRetraceCount() - s_ringSince.load() + 1) % kRingAgain;
    return for_ >= kRingLong || for_ % 48 < 32;
}
bool realtimeCodecRingWaits() { return s_playersCall.load(); }
// the codec's button (START + A as the game has it) answers it: true from that press until it is let go, none of it the
// game's (START would open its pause screen)
bool realtimeCodecAnswers(bool startA) {
    static bool taken = false;
    if (!startA) return taken = false;
    if (!taken && realtimeCodecRings()) {
        taken = true;
        s_answered.store(true);
    }
    return taken;
}
// (style A) the live call frozen by a chase: nothing of it on the screen (codec_hud.cpp, gx_bridge codecLayerHidden)
bool realtimeCodecHidden() { return s_alertPaused.load() && realtimeCodecLive(); }
bool realtimeCodecLive() { return livePhase.load() == 3 && activeCall.load() && showOnHud.load() && !s_hold.load(); }

bool realtimeCodecOverPicture() { return s_overPicture.load() && realtimeCodecLive(); }

bool realtimeCodecBackgroundKept() { return activeCall.load() && livePhase.load() == 3 && !realtimeCodecLive(); }

// The call's state (codec_state.h): the one place that says who the controllers answer to while it is in the game
codec::State realtimeCodecState() {
    codec::Signals s;
    s.active = activeCall.load(), s.rings = s_incomingAt.load() && viRetraceCount() - s_incomingAt.load() < 150;
    s.wantsGame = showOnHud.load() && !s_hold.load(), s.runs = livePhase.load() == 3;
    s.overScene = s_overPicture.load(), s.scripted = s_scripted, s.alert = s_alertPaused.load();
    s.between = s_between.load() != 0, s.leaving = s_leavingAt.load() != 0;
    return codec::stateOf(s);
}

// A call bound for the game, before its lines run under it (phases 1 and 2: the game is
// paused, the codec reads the controllers): a press there skipped or hurried its first line. The controllers are
// held back from the game until the call is live (then the codec's pass never sees them), for at most 10 s (a call
// whose voice never comes is not left without them). The player's own codec (the tuner) keeps them. Held back as well
// for as long as the script waits for the call, or it goes over a scene's last picture: nothing there may answer.
// MGSTT_CODEC_LIVE_HOLD_INPUT=0: as before
bool realtimeCodecHoldsInput() {
    static const bool on =
        !(rt::envGet("MGSTT_CODEC_LIVE_HOLD_INPUT") && rt::envGet("MGSTT_CODEC_LIVE_HOLD_INPUT")[0] == '0');
    if (!on) return false;
    const codec::State state = realtimeCodecState();
    if (codec::ownersOf(state).pads != codec::Pads::kNobody) return false;
    return state != codec::State::kOpening || (s_kind.load() != 3 && viRetraceCount() - s_openedAt < 600);
}

// the HUD layout of the call's pieces: a mission call from its first picture (the game's frozen picture behind until its
// first voice), the player's own codec only once one of its calls is live (the tuner stays the original)
bool realtimeCodecHudLayout() {
    const int phase = livePhase.load();
    // (once the lines were over - s_hold - the tuner's pieces were still laid out as the card: not any more)
    return activeCall.load() && showOnHud.load() && !s_hold.load() &&
           (phase == 3 || (phase >= 1 && s_kind.load() != 3));
}

// what the call's dialogue actor is at: 4 a line that waits for a button, 5 a voice, 20 and 21 a question (Mei Ling's
// SAVE / DO NOT SAVE)
constexpr u32 kWaitsForPress = 4;
static u32 codecActor() {
    const u32 tick = A.codecDialogueParse + 0x7B4;
    for (u32 a = rd32(A.actorLists + kLevelSize), n = 0; a && n < 256; a = rd32(a), ++n)
        if (rd32(a + 4) == tick) return a;
    return 0;
}
static u32 dialogueState() {
    const u32 a = codecActor();
    return a ? rd32(a + 0x78) : 0;
}
// what the codec's screen does at the moment is a function of its actor's: this one is a conversation. (The tuner and
// the list of frequencies have theirs, and the state above is then the last conversation's)
#if defined(MGSTT_REGION_PAL)
constexpr u32 kTalking = 0x1D3C;  // before CodecDialogueParse
#else
constexpr u32 kTalking = 0x1DA0;
#endif
static bool talking() {
    const u32 a = codecActor();
    return a && rd32(a + 0x38) == A.codecDialogueParse - kTalking;
}
static bool callAsks() {
    const u32 state = dialogueState();
    return state == 20 || state == 21;
}

// (once a frame) what became of it, for the log and the lab
static void followState() {
    static codec::State before = codec::State::kIdle;
    const codec::State now = realtimeCodecState();
    if (now == before) return;
    logf("codec", "state: %s -> %s%s vi=%u", codec::kNames[int(before)], codec::kNames[int(now)],
         codec::follows(before, now) ? "" : " (NOT EXPECTED)", viRetraceCount());
    before = now;
}

bool realtimeCodecTalks() { return activeCall.load() && realtimeCodecEnabled() && talking() && !callAsks(); }

// the game's alert phase. MGSTT_CODEC_TEST_ALERT="<from>:<to>": an alert from <from> to <to> seconds after the call went live
static int alertUnderCall() {
    if (static const char* t = rt::envGet("MGSTT_CODEC_TEST_ALERT"); t && *t && s_liveAtFirst) {
        float a = 0, b = 0;
        const float sec = float(viRetraceCount() - s_liveAtFirst) / 60.f;
        if (sscanf(t, "%f:%f", &a, &b) == 2 && sec >= a && sec < b) return 1;
    }
    return gameAlertPhase();
}

bool realtimeCodecToggleView() {
    if (!activeCall.load() || !realtimeCodecEnabled()) return false;
    // (style A) not to live in an alert or an evasion, nor a call that opened in one: the original codec stays
    if (const int alert = alertUnderCall();
        !showOnHud.load() && dangerStyle() != 0 && (chasePhase(alert) || s_openedInChase)) {
        logf("codec", "live view refused: %s vi=%u", s_openedInChase ? "the call opened in a chase" : phaseName(alert),
             viRetraceCount());
        gfx::toast("NO LIVE CODEC DURING AN ALERT");
        return true;  // (the press is the codec's switch all the same: not passed to the game)
    }
    const bool hud = !showOnHud.load();
    if (hud && callAsks()) {
        logf("codec", "live view refused: the call asks something vi=%u", viRetraceCount());
        return true;
    }
    if (s_leavingAt.load()) return true;  // (on its way there)
    if (!hud && realtimeCodecLive() && !s_overPicture.load() && !s_alertPaused.load() && callPoseCan()) {
        s_leavingAt = viRetraceCount() | 1u;
        logf("codec", "live: the Codec's own screen asked for: he crouches first vi=%u", viRetraceCount());
        return true;
    }
    if (hud && s_leftByHand.exchange(false)) s_lightFrom = viRetraceCount() | 1u;
    showOnHud.store(hud);
    s_toggles.fetch_add(1);
    logf("codec", "same call view=%s vi=%u", hud ? "hud" : "classic", viRetraceCount());
    return true;
}

// (before a frame's actors) the way to the Codec's own screen: the pose, the dark, the screen. Never more than two seconds
static void leaveForTheScreen() {
    const u32 asked = s_leavingAt.load(), now = viRetraceCount();
    if (!asked) return;
    const bool live = realtimeCodecLive() && !s_alertPaused.load();
    if (live && !s_darkFrom.load() && (callPoseHeld() || s32(now - asked) > 90)) s_darkFrom = now | 1u;
    if (live && (!s_darkFrom.load() || s32(now - s_darkFrom.load()) < s32(kDark))) return;
    s_leavingAt = s_darkFrom = 0;
    if (!activeCall.load()) {  // (over before he was there)
        s_lightFrom = now | 1u;
        return;
    }
    s_leftByHand = true;
    s_lightFrom = now | 1u;
    showOnHud.store(false);
    s_toggles.fetch_add(1);
    logf("codec", "same call view=classic vi=%u", now);
}
float realtimeCodecDark() {
    const u32 now = viRetraceCount();
    if (const u32 from = s_darkFrom.load()) return std::clamp(float(s32(now - from) + 1) / kDark, 0.f, 1.f);
    if (const u32 from = s_lightFrom.load(); from && s32(now - from) < s32(kDark) && s32(now - from) >= -1)
        return 1.f - std::max(0.f, float(s32(now - from))) / kDark;
    return 0;
}

// The ring's sound, the game's own (its codec's daemon plays that one for a call that comes in): before a frame's actors
void realtimeCodecRing(const Ctx& c) {
    if (!realtimeCodecRings() || !gameSym("MenuSe")) return;
    static u32 last = 0;
    const u32 now = viRetraceCount(), since = (now - s_ringSince.load() + 1) % kRingAgain;
    if (now == last || since >= kRingLong || since % 48 != 1) return;
    last = now;
    cardGuestCall(c, gameSym("MenuSe"), {0, 0x3F, 0x58});
}

namespace {
void watchLiveCall() {
    if (s_overPicture.load()) return;  // (nobody moves under it: no chase, no death)
    if (livePhase.load() == 3 && activeCall.load() && showOnHud.load() && !s_hold.load()) {
        const int style = dangerStyle();
        const int alert = alertUnderCall();
        if (style == 2 && dangerPhase(alert)) {
            s_hold.store(true);
            s_alertPaused.store(false);
            logf("codec", "live: %s under the call: the game waits for the call's end (the original pause) vi=%u",
                 phaseName(alert), viRetraceCount());
        } else if (style == 1 && !s_alertPaused.load() && chasePhase(alert)) {
            s_alertPaused.store(true);
            logf("codec", "live: %s under the call: the call freezes and leaves the screen, the game goes on vi=%u",
                 phaseName(alert), viRetraceCount());
        } else if (s_alertPaused.load() && !chasePhase(alert)) {
            static const bool rings =
                !(rt::envGet("MGSTT_CODEC_LIVE_RING") && rt::envGet("MGSTT_CODEC_LIVE_RING")[0] == '0');
            const u32 now = viRetraceCount();
            if (rings && !s_ringSince.load()) {
                s_answered.store(false);
                s_ringSince.store(now | 1u);
                logf("codec", "live: the chase is over (%s): the call rings again, %s vi=%u", phaseName(alert),
                     s_playersCall.load() ? "for him to answer" : "an order: it is answered in a moment", now);
            }
            const bool his = s_playersCall.load() && !settings::get().codecAutoAnswer;
            if (!rings || s_answered.load() || (!his && now - s_ringSince.load() + 1 >= kRingOnce)) {
                s_alertPaused.store(false);
                s_liveAt = now;  // (the lines' end watched again from here: no face while it waited)
                logf("codec", "live: the call comes back live where it stopped vi=%u", now);
            }
        }
        if (!s_alertPaused.load() || chasePhase(alert)) s_ringSince.store(0);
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
}

// Another pause of the game's own under the call (the item and weapon windows, the pause screen: the game master
// opens them in the game's passes): with the scheduler's passes run here, the game's actors keep to it as they do in
// play (the window's own actor runs and closes it, the levels it stops stay stopped) and the call goes on in the game.
// (Before, the actors waited for the call's end with the window open, and the call went to the original codec.)
// MGSTT_CODEC_LIVE_PLAYMASK=0: as before.
std::optional<bool> otherPause(u32 mask) {
    if (mask != kRadioPause) {
        static u32 lastOther = 0;
        const bool kept = (mask & kRadioPause) && livePasses();
        if (mask != lastOther)
            logf("codec", "live: another pause owner (mask %08X): %s vi=%u", mask,
                 kept ? "the game's actors keep to it as in play, the call goes on" : "the actors wait",
                 viRetraceCount());
        lastOther = mask;
        if (kept) {
            s_otherPauseAt = 0;
        } else if (!(mask & kRadioPause) || gamePaused() ||
                   gfx::menuOpen()) {  // (the pause screen: the call waits live)
            s_otherPauseAt = 0;
            return false;
        } else {
            if (!s_otherPauseAt) {
                s_otherPauseAt = viRetraceCount() | 1u;
            } else if (viRetraceCount() - s_otherPauseAt >= 6) {
                s_hold.store(true);
                s_alertPaused.store(false);
                logf("codec",
                     "live: the game holds its own pause under the call: the original codec for the rest of it vi=%u",
                     viRetraceCount());
            }
            return false;
        }
    } else {
        s_otherPauseAt = 0;
    }
    return std::nullopt;
}
}  // namespace

// (the danger policy, the part that can break the game) a new area under the call - a door, a lift, a scene of the story - stops
// the actors again for the rest of the call. MGSTT_CODEC_LIVE_STAGE_HOLD=0: not held.
// The game itself does not hold the area back: in the original nobody moves under a call, so none is ever asked for in one. It
// lets go of every pause but the radio's and takes the area away, and who is paused by the radio - the codec and all of the
// world - is never told to go: the next area did not begin, a black screen for good. So what asks for it (kLoadWord) is
// kept here until the call is over, and then given back.
static bool holdsAreas() {
    static const bool on =
        !(rt::envGet("MGSTT_CODEC_LIVE_STAGE_HOLD") && rt::envGet("MGSTT_CODEC_LIVE_STAGE_HOLD")[0] == '0');
    return on;
}
static void areaWaitsForTheCall() {
    const u32 asked = rd32(addr::kLoadWord);
    if (!(rd32(A.pauseMask) & kRadioPause)) {
        const u32 kept = s_areaAsked.exchange(0);
        if (!kept) return;
        if (!asked) wr32(addr::kLoadWord, kept);
        logf("codec", "live: the call is over: the area asked for under it (%X) vi=%u", kept, viRetraceCount());
    } else if (asked && activeCall.load() && livePhase.load() == 3 && holdsAreas()) {
        s_areaAsked = asked;
        wr32(addr::kLoadWord, 0);
        logf("codec", "live: another area asked for (%X) under the call: it waits vi=%u", asked, viRetraceCount());
    }
}
// A way out of the area, or a scene, first has the game see no buttons: by its state's word and by marks on the first
// controller. With the call back in the Codec's own screen the one who put them out is stopped, and nobody could leave
// the call: until it is over, or live again, the buttons work.
static u32 s_noButtons = 0, s_noController = 0;  // what was taken off
static void buttonsForTheCall() {
    constexpr u32 kNoButtons = 0x08000000, kMarks = 0x28, kMasked = 0x12F;
    const u32 state = A.gameStatus - 8, marks = A.pads + kMarks;
    const bool itsScreen = activeCall.load() && livePhase.load() == 3 && !realtimeCodecLive();
    if (!itsScreen || !(rd32(A.pauseMask) & kRadioPause)) {
        if (s_noButtons) wr32(state, rd32(state) | s_noButtons);
        if (s_noController) wr32(marks, rd32(marks) | s_noController);
        s_noButtons = s_noController = 0;
        return;
    }
    const u32 out = rd32(state) & kNoButtons, masked = rd32(marks) & kMasked;
    if (!(out | masked)) return;
    if (!(s_noButtons | s_noController))
        logf("codec", "live: no buttons (state %X, controller %X) and the call to leave: they work until its end vi=%u",
             out, masked, viRetraceCount());
    s_noButtons |= out, s_noController |= masked;
    wr32(state, rd32(state) & ~kNoButtons), wr32(marks, rd32(marks) & ~kMasked);
}

bool realtimeCodecKeepsArea() { return s_areaAsked.load() != 0; }

// The scheduler's pass with the radio's bit off its levels' pause words - only for the pass: the mask itself stays, so
// the script, the codec, its audio and its exit see the radio's pause as the original does. Other pause owners (the
// pause menu, a cinematic...) win: any other bit in the mask and nothing changes. MGSTT_CODEC_LIVE_SCHEDULER=0: the call
// is drawn live but the actors stay stopped (the game does not move).
bool realtimeCodecSchedulerBegin(u32 address) {
    if (address != A.scheduler) return false;
    areaWaitsForTheCall();
    buttonsForTheCall();
    leaveForTheScreen();
    if (activeCall.load() && showOnHud.load() && !realtimeCodecEnabled()) {
        showOnHud.store(false);
        s_toggles.fetch_add(1);
        logf("codec", "live: switched off in the options under the call: the original codec vi=%u", viRetraceCount());
    }
    if (realtimeCodecLive() && callAsks()) {  // (nothing in the game could answer it)
        showOnHud.store(false);
        s_toggles.fetch_add(1);
        logf("codec", "live: the call asks something: the original codec vi=%u", viRetraceCount());
    }
    // (its true end: the next call, below; the stage; a chase; and never more than a minute and a half)
    if (const u32 since = s_between.load();
        since && (!gameInPlay() || currentStage() != s_callStage || s32(viRetraceCount() - since) > 5400 ||
                  (!activeCall.load() && openingDanger(gameAlertPhase()))))
        s_between = 0;
    followState();
    if (!activeCall.load()) {
        if (!callStage() || areaText().rfind("loading stage", 0) == 0) {
            s_playSince = 0;
        } else if (const std::string stage = currentStage(); !s_playSince || stage != s_playStage) {
            s_playStage = stage;
            s_playSince = viRetraceCount() | 1u;
        }
    }
    if (!activeCall.load() && !codecShown() && callStage()) {  // (the renderer's words in play: the live call's own)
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
        realtimeCodecPlayLevel1();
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
    if (livePhase.load() == 3 && activeCall.load() && !s_hold.load()) {
        const std::string stage = currentStage();
        // (a call right before an area change - a door, a lift - goes to the original codec as soon as the game starts
        // loading the next stage, before its memory is reused: "loading stage" in the state, slot A ahead of slot B)
        const bool loading = areaText().rfind("loading stage", 0) == 0;
        if (holdsAreas() && ((!s_callStage.empty() && stage != s_callStage) || loading || s_areaAsked)) {
            s_hold.store(true);
            s_alertPaused.store(false);  // (frozen in a chase and leaving through a door: the original codec, shown)
            logf("codec", "live: %s under the call (%s -> %s): the original codec, the actors wait for its end vi=%u",
                 loading || s_areaAsked ? "a stage load" : "the stage changes", s_callStage.c_str(), stage.c_str(),
                 viRetraceCount());
        }
    }
    watchLiveCall();
    // (the exit trigger) the call's lines are over and the codec is back on its tuner (the player's codec: Snake may
    // call another frequency or leave) - its screen has no faces any more: the original codec again, paused, for its
    // own exit. A call the game opened closes itself a moment later (pauseClear, realtimeCodecClosed).
    // MGSTT_CODEC_LIVE_LINES_END=0: not watched (the tuner's pieces over the running game).
    // (a call opened in the game watched from its first frame: its first face is a second or two away and the age
    // was the last call's) the lines are over only once this call has shown a face.
    // A call bound for the game ends in it: (the original codec came back for its exit - "back through the codec")
    // the call's own close (a call the game opened closes itself half a second after its last line) is waited for
    // MGSTT_CODEC_LIVE_CLOSE_WAIT retraces (180) with the game running and nothing of the codec drawn; only a call
    // that does not close by itself (the player's codec on its tuner) goes back to the original for its exit.
    if (!realtimeCodecLive()) s_waitSince = 0;
    if (realtimeCodecLive() && gfx::codecLivePortraitAge() <= 8) s_faceSeen = true;
    if (realtimeCodecLive() && !s_alertPaused.load() && s_faceSeen && viRetraceCount() - s_liveAt > 120) {
        static const bool linesEnd =
            !(rt::envGet("MGSTT_CODEC_LIVE_LINES_END") && rt::envGet("MGSTT_CODEC_LIVE_LINES_END")[0] == '0');
        static const u32 closeWait = envU32("MGSTT_CODEC_LIVE_CLOSE_WAIT", 180);
        const u64 age = gfx::codecLivePortraitAge();
        if (linesEnd && age > 45) {
            if (s_kind.load() != 3 && closeWait && !s_linesOverAt) {
                s_linesOverAt = viRetraceCount() | 1u;
                logf("codec",
                     "live: the call's lines are over (no face for %llu frames): its close awaited in the "
                     "game vi=%u",
                     (unsigned long long)age, viRetraceCount());
            } else if (s_kind.load() == 3 || !closeWait || viRetraceCount() - s_linesOverAt > closeWait) {
                s_hold.store(true);
                logf("codec",
                     "live: the call's lines are over (no face for %llu frames): the original codec for its "
                     "exit vi=%u",
                     (unsigned long long)age, viRetraceCount());
            }
        }
    }
    static const bool schedulerOn =
        !(rt::envGet("MGSTT_CODEC_LIVE_SCHEDULER") && rt::envGet("MGSTT_CODEC_LIVE_SCHEDULER")[0] == '0');
    // (the world drawn behind the call under another pause of the game's too: an item window open over it)
    const u32 maskNow = rd32(A.pauseMask);
    drawTriggerLive(activeCall.load() && !s_overPicture.load() && realtimeCodecLive() && realtimeCodecEnabled() &&
                    schedulerOn && (maskNow == kRadioPause || (livePasses() && (maskNow & kRadioPause))));
    if (!realtimeCodecLive() || !realtimeCodecEnabled()) return false;
    static const bool scheduler =
        !(rt::envGet("MGSTT_CODEC_LIVE_SCHEDULER") && rt::envGet("MGSTT_CODEC_LIVE_SCHEDULER")[0] == '0');
    if (!scheduler) return false;
    if (livePasses() && rd32(schedulerCode().resetWord)) return false;  // (a reset under way: the game's own loop)
    if (static bool told = false; !told) {
        told = true;
        if (livePasses())
            logf("codec", "live: the scheduler's passes run here, each actor with its side's pause (reset word %08X)",
                 schedulerCode().resetWord);
        else
            logf("codec", "live: the scheduler's own passes (%s)",
                 playMaskOn() ? "its code is not as expected: the radio's bit seen by every actor" : "PLAYMASK=0");
    }
    const u32 mask = rd32(A.pauseMask);
    if (auto done = otherPause(mask)) return *done;
    static u32 passes = 0;
    // MGSTT_CODEC_LIVE_QLOG=<n> (diagnosis, PAL): the renderer's object queue count (80583994) every n passes
    static const u32 qlog = envU32("MGSTT_CODEC_LIVE_QLOG", 0);
    if (qlog && passes % qlog == 0)
        logf("codec", "live: queue %u objects, list %08X %08X vi=%u", peekGuest32(addr::kRenderList + 4),
             peekGuest32(addr::kRenderList), peekGuest32(addr::kRenderList + 8), viRetraceCount());
    if (passes++ % 300 == 0) logf("codec", "live: scheduler pass %u vi=%u", passes, viRetraceCount());
    return true;
}

// (the actors released in the same pass ran script commands while the call's script - its own fiber,
// halfway through a command - kept the interpreter's state: its next parameter read a null pointer, FATAL at 7F24C740,
// as R5's) the scheduler runs five times, in the levels' own order: 0 (the daemon: it reads the controllers), 1 twice,
// the released levels 2-10 (the game: Snake, the guards; the interpreter's state as the game's actors have it in play,
// and the call's put back after them, so its script finds its command as it left it), then 11. MGS1's decomp
// (menu/radio.c): the radio opens with GV_PauseLevel |= 1 and closes clearing it; a level runs when (its word & the
// mask) == 0.
// Level 1 is not only the codec: (the camera stopped while Snake walked under a live call, the mod's and the game's
// alike) the controllers were hidden from the whole level - and from the game's own actors in it - to keep them from the
// codec. Its first pass runs the actors that were there in play (the codec's actors held: the scheduler skips an actor
// whose function is 0, 7F0FBA8C in PAL), with the controllers and the game's interpreter; the second only the actors
// the call brought (those not in level 1 in the last frame of play), without the controllers and with the call's
// interpreter. MGSTT_CODEC_LIVE_LEVELS=<mask>: which paused levels run (default all); MGSTT_CODEC_LIVE_PADS=1: the codec
// gets the controllers too (a press skips its lines again); MGSTT_CODEC_LIVE_SPLIT=0: level 1 in one pass, without
// the controllers (as before).
namespace {
std::vector<u32> s_playLevel1;  // level 1's actors in the last frame of play (no codec)
std::vector<u32> s_callActors;  // the ones the call brought (taken when it went live)
bool s_callActorsTaken = false;
std::vector<std::pair<u32, u32>> s_held;  // actors held for a pass: the actor, its function
std::vector<u32> level1Actors() {
    std::vector<u32> out;
    for (u32 a = rd32(A.actorLists + kLevelSize), n = 0; a && n < 256; a = rd32(a), ++n)
        if (rd32(a + 4)) out.push_back(a);
    return out;
}
void holdActor(u32 actor) {
    const u32 fn = rd32(actor + 4);
    if (!fn) return;
    s_held.push_back({actor, fn});
    wr32(actor + 4, 0);
}
void releaseHeld() {  // (only actors still in level 1: one the pass took away keeps its memory as it is)
    if (s_held.empty()) return;
    const std::vector<u32> now = [] {
        std::vector<u32> v;
        for (u32 a = rd32(A.actorLists + kLevelSize), n = 0; a && n < 256; a = rd32(a), ++n) v.push_back(a);
        return v;
    }();
    for (const auto& [actor, fn] : s_held)
        if (std::find(now.begin(), now.end(), actor) != now.end() && rd32(actor + 4) == 0) wr32(actor + 4, fn);
    s_held.clear();
}
bool isCallActor(u32 a) { return std::find(s_callActors.begin(), s_callActors.end(), a) != s_callActors.end(); }

// A press in the original view cuts a line's voice: the line then waits for another one (the dialogue actor's state 4; 5
// is a voice playing), which takes the talk to its end. In the game there is no button for it - the controllers are the
// game's - and the call stood there for good. It gets a press of its own, a frame long, once there was time to read.
int s_ownPress = 0;  // this frame: 2 the press, 1 its release, 0 nothing
void waitingLine() {
    s_ownPress = s_ownPress == 2 ? 1 : 0;
    if (dialogueState() != kWaitsForPress || s_alertPaused.load()) {
        s_waitSince = 0;
        return;
    }
    const u32 now = viRetraceCount();
    if (!s_waitSince) s_waitSince = now | 1u;
    if (now + 1 - s_waitSince < u32(gfx::codecLiveTextReading() * 60.f)) return;
    s_ownPress = 2;
    s_waitSince = 0;
    logf("codec", "live: a line with its voice cut: read, and on vi=%u", now);
}
// the controllers' tables as the call's actors see them: nothing, or that press (held +4, gone down +8, let go +0xC,
// how far +0x1C)
u32 callPadWord(u32 i) {
    if (s_ownPress == 2) return i == 4 || i == 8 ? 0x80u : i == 0x1C ? 0xFFu : 0u;
    return s_ownPress == 1 && i == 0xC ? 0x80u : 0u;
}
}  // namespace

void realtimeCodecPlayLevel1() {  // (realtimeCodecSchedulerBegin, every frame of play with no codec)
    s_playLevel1.clear();
    for (u32 a = peekGuest32(A.actorLists + kLevelSize), n = 0; a && n < 256; a = peekGuest32(a), ++n)
        s_playLevel1.push_back(a);
    s_callActorsTaken = false;
}

// The game's actors send each other messages: 128 wait at most, they are handed over once a frame and only with no
// pause at all. Under a live call the world went on sending with the radio's pause in the mask: nothing was handed
// over, the box filled up and what came after was dropped for good. Snake coming out of the water is told to stop
// dripping by one of them: lost, he dripped for ever. The mask is 0 for the two routines only, in the game's own passes;
// the call's actors keep getting none, as in the original. The messages that were waiting when the call opened are read
// first (the box is handed over only once the one before is read: realtimeCodecSchedulerEnd empties it, so a call that
// ends in the original view does not have them read twice). MGSTT_CODEC_LIVE_MAIL=0: as before.
bool liveMail() {
    static const bool on = !(rt::envGet("MGSTT_CODEC_LIVE_MAIL") && rt::envGet("MGSTT_CODEC_LIVE_MAIL")[0] == '0');
    return on;
}
bool realtimeCodecMailBegin(u32 address) {
    if ((address != kMailRead && address != kMailDaemon) || s_group < 0 || s_group == 2) return false;
    if (!liveMail() || s_passesOverPicture || rd32(A.pauseMask) != kRadioPause) return false;
    if (address == kMailDaemon && rd32(mailToRead())) return false;  // (not read yet)
    wr32(A.pauseMask, 0);
    return true;
}
void realtimeCodecMailEnd() { wr32(A.pauseMask, rd32(A.pauseMask) | kRadioPause); }

void realtimeCodecSchedulerGroup(int group) {
    s_group = group;
    static const u32 levels = envU32("MGSTT_CODEC_LIVE_LEVELS", 0xFFF);
    static const bool gclPlay =
        !(rt::envGet("MGSTT_CODEC_LIVE_GCL_PLAY") && rt::envGet("MGSTT_CODEC_LIVE_GCL_PLAY")[0] == '0');
    static const bool padsToCodec = envFlag("MGSTT_CODEC_LIVE_PADS");
    static const bool splits =
        !(rt::envGet("MGSTT_CODEC_LIVE_SPLIT") && rt::envGet("MGSTT_CODEC_LIVE_SPLIT")[0] == '0');
    // (over a scene's last picture: the passes are the original's, only the controllers are kept from the call)
    if (group == 0) s_passesOverPicture = s_overPicture.load();
    const bool picture = s_passesOverPicture, split = splits && !picture;
    const bool swapGcl = s_gclPlaySeen && gclPlay;
    const auto toPlay = [&] {  // the call's interpreter kept, the game's in
        if (picture) return;
        for (u32 i = 0; i < kGclStateBytes; i += 4) wr32be(s_gcl.data() + i, rd32(A.gclState + i));
        for (u32 i = 0; i < kGclStackBytes; i += 4)
            wr32be(s_gcl.data() + kGclStateBytes + i, rd32(A.actorLists - kGclStackBytes + i));
        if (!swapGcl) return;
        for (u32 i = 0; i < kGclStateBytes; i += 4) wr32(A.gclState + i, rd32be(s_gclPlay.data() + i));
        for (u32 i = 0; i < kGclStackBytes; i += 4)
            wr32(A.actorLists - kGclStackBytes + i, rd32be(s_gclPlay.data() + kGclStateBytes + i));
    };
    const auto toCall = [&] {  // the game's interpreter kept for its next pass, the call's back
        if (picture) return;
        if (swapGcl) {
            for (u32 i = 0; i < kGclStateBytes; i += 4) wr32be(s_gclPlay.data() + i, rd32(A.gclState + i));
            for (u32 i = 0; i < kGclStackBytes; i += 4)
                wr32be(s_gclPlay.data() + kGclStateBytes + i, rd32(A.actorLists - kGclStackBytes + i));
        }
        for (u32 i = 0; i < kGclStateBytes; i += 4) wr32(A.gclState + i, rd32be(s_gcl.data() + i));
        for (u32 i = 0; i < kGclStackBytes; i += 4)
            wr32(A.actorLists - kGclStackBytes + i, rd32be(s_gcl.data() + kGclStateBytes + i));
    };
    releaseHeld();  // (the last pass's held actors get their functions back)
    if (s_padsHidden) {  // (after the codec's pass: the controllers back for the game)
        for (u32 n = 0; n < kPadEntries; ++n)
            for (u32 i = 0; i < kPadButtons; i += 4)
                wr32(A.pads + n * kPadEntry + i, rd32be(s_pads.data() + n * kPadButtons + i));
        s_padsHidden = false;
    }
    if (group == 0) {
        waitingLine();
        s_cleared = 0;
        for (u32 i = 0; i < kLevels; ++i) s_levelWords[i] = rd32(A.actorLists + i * kLevelSize + 0x40);
        if (!s_callActorsTaken) {  // (the call's actors: level 1's that were not there in play)
            s_callActorsTaken = true;
            s_callActors.clear();
            for (u32 a : level1Actors())
                if (std::find(s_playLevel1.begin(), s_playLevel1.end(), a) == s_playLevel1.end())
                    s_callActors.push_back(a);
            logf("codec", "live: level 1 has %zu actors of the call and %zu of the game (split %s)",
                 s_callActors.size(), level1Actors().size() - s_callActors.size(), split ? "on" : "off");
        }
    }
    // the level each level's actors run in: 0, 1 (the game's actors of level 1, or all of it unsplit), 2 (the call's
    // actors of level 1), 3 (levels 2-10), 4 (11)
    for (u32 i = 0; i < kLevels; ++i) {
        const bool here = i == 0    ? group == 0
                          : i == 1  ? (group == 1 || (split && group == 2))
                          : i <= 10 ? group == 3
                                    : group == 4;
        const u32 word = s_levelWords[i];
        bool run = here && !(word & kRadioPause);
        if (here && (word & kRadioPause) && group == 3 && !picture && (levels & (1u << i))) {
            run = true;
            s_cleared |= 1u << i;
        }
        wr32(A.actorLists + i * kLevelSize + 0x40, run ? word & ~kRadioPause : word | kRadioPause);
    }
    if (group == 1) {
        if (split) {  // the game's actors of level 1: with the controllers and the game's interpreter
            for (u32 a : level1Actors())
                if (isCallActor(a)) holdActor(a);
            toPlay();
        } else if (!padsToCodec) {
            for (u32 n = 0; n < kPadEntries; ++n)
                for (u32 i = 0; i < kPadButtons; i += 4) {
                    const u32 at = A.pads + n * kPadEntry + i;
                    wr32be(s_pads.data() + n * kPadButtons + i, rd32(at));
                    wr32(at, callPadWord(i));
                }
            s_padsHidden = true;
        }
        if (!split && s_alertPaused.load())  // (an alert: the codec's own actor waits)
            for (u32 a : level1Actors())
                if (rd32(a + 4) == A.codecActorTick) holdActor(a);
    }
    if (group == 2 && split) {  // the call's actors: without the controllers, with the call's interpreter
        toCall();
        for (u32 a : level1Actors())
            if (!isCallActor(a) || (s_alertPaused.load() && rd32(a + 4) == A.codecActorTick)) holdActor(a);
        if (!padsToCodec) {
            for (u32 n = 0; n < kPadEntries; ++n)
                for (u32 i = 0; i < kPadButtons; i += 4) {
                    const u32 at = A.pads + n * kPadEntry + i;
                    wr32be(s_pads.data() + n * kPadButtons + i, rd32(at));
                    wr32(at, callPadWord(i));
                }
            s_padsHidden = true;
        }
    }
    if (group == 3) toPlay();  // the game's levels with the game's interpreter
    if (group == 4) {
        toCall();  // (the released levels are done: the call's script gets its interpreter back)
        if (s_dgForced) {  // (the renderer's daemon is in level 11: the play values, whatever the codec's level wrote)
            const u32 base = A.dgClose - 0x1278;
            wr32(A.dgStop, 0), wr32(base + 0x1280, 0), wr32(base + 0x384, 1);
        }
        static u32 logged = 0;
        if (logged++ == 0)
            logf("codec", "live: five passes, levels released %03X, the controllers hidden from the codec: %s",
                 s_cleared, padsToCodec ? "no (MGSTT_CODEC_LIVE_PADS=1)" : "yes");
    }
}

// The scheduler's loop for one of the live call's passes, run here (cpu.cpp: the game's own loop when this returns
// false). Some 80 of the game's routines read the pause mask themselves, not only the scheduler: the game master (the
// camera's zones, the pause screen, the item windows), the sound channels, the lights, the mail, a body's drips.
// Released under the call they still saw the radio's bit and kept still: the camera stayed in its zone with Snake gone
// from it, the world's sounds stopped, the messages piled up. Here each actor sees the mask of its side: the game's
// actors the game's own (the radio's bit off), the call's actors and the codec's daemon the radio's, as in the original
// codec (the daemon opens calls only without it, and it reads the controllers for the call's lines: it gets none while
// the call is in the game, so its lines are neither skipped nor hurried; the original view has them all). The levels
// and actors run as the scheduler runs them: a level when (its word & the mask, the radio's bit with it) is 0, an actor
// when (+8 & 0xF0000) is 0 and +4 is not, in the list's order, its next taken before it runs; a reset under way (the
// word its loop reads after each actor) leaves the rest of the frame to the game's scheduler (realtimeCodecSchedulerBegin).
bool realtimeCodecSchedulerPass(Ctx& c, int group) {
    if (!livePasses()) return false;
    const SchedulerCode& code = schedulerCode();
    if (rd32(code.resetWord)) return true;  // (the rest of this frame waits: the next is the game's own loop)
    static const bool padsToCodec = envFlag("MGSTT_CODEC_LIVE_PADS");
    const u32 sp = c.r[1], lr = c.lr, frame = sp - 0x20;  // (the scheduler's own frame, as its stwu makes it)
    wr32(frame, sp);
    wr32(sp + 4, lr);
    c.r[1] = frame;
    std::array<u8, kPadEntries * kPadButtons> pads{};
    bool reset = false;
    for (u32 i = 0; i < kLevels && !reset; ++i) {
        const u32 level = A.actorLists + i * kLevelSize;
        if (rd32(level + 0x40) & (rd32(A.pauseMask) | kRadioPause)) continue;
        for (u32 a = rd32(level), n = 0; a && n < 4096; ++n) {
            const u32 next = rd32(a), fn = rd32(a + 4);
            if (!(rd32(a + 8) & 0x000F0000u) && fn) {
                const bool daemon = a == s_codecDaemon && group != 2;
                // (the mail's daemon hands a frame's messages over only once the last ones are read: the first live frame
                // reads those that waited, realtimeCodecMailBegin)
                const bool mailWaits = fn == kMailDaemon && liveMail() && rd32(mailToRead());
                const bool callSide =
                    group == 2 || daemon || mailWaits || (s_passesOverPicture && s_overPicture.load());
                const bool hidePads = daemon && !padsToCodec && !s_padsHidden;
                if (hidePads)
                    for (u32 p = 0; p < kPadEntries; ++p)
                        for (u32 k = 0; k < kPadButtons; k += 4) {
                            const u32 at = A.pads + p * kPadEntry + k;
                            wr32be(pads.data() + p * kPadButtons + k, rd32(at));
                            wr32(at, callPadWord(k));
                        }
                const u32 m = rd32(A.pauseMask);
                wr32(A.pauseMask, callSide ? m | kRadioPause : m & ~kRadioPause);
                c.r[3] = a;
                c.r[12] = fn;
                c.ctr = fn;
                c.lr = A.scheduler + 0x98;
                dispatch(c, fn);
                // (the radio's bit back while the call is on: the codec's own close takes it off, realtimeCodecClosed)
                const u32 after = rd32(A.pauseMask);
                wr32(A.pauseMask, activeCall.load() ? after | kRadioPause : after);
                if (hidePads)
                    for (u32 p = 0; p < kPadEntries; ++p)
                        for (u32 k = 0; k < kPadButtons; k += 4)
                            wr32(A.pads + p * kPadEntry + k, rd32be(pads.data() + p * kPadButtons + k));
                if (rd32(code.resetWord)) {
                    reset = true;
                    break;
                }
            }
            a = next;
        }
    }
    c.r[1] = sp;
    c.lr = lr;
    if (reset) logf("codec", "live: a reset under way: the game's scheduler for it vi=%u", viRetraceCount());
    return true;
}

void realtimeCodecSchedulerEnd() {
    s_group = -1;
    if (liveMail() && !s_passesOverPicture) wr32(mailToRead(), 0);  // (every actor has read its own)
    releaseHeld();
    if (s_padsHidden) {
        for (u32 n = 0; n < kPadEntries; ++n)
            for (u32 i = 0; i < kPadButtons; i += 4)
                wr32(A.pads + n * kPadEntry + i, rd32be(s_pads.data() + n * kPadButtons + i));
        s_padsHidden = false;
    }
    for (u32 i = 0; i < kLevels; ++i) wr32(A.actorLists + i * kLevelSize + 0x40, s_levelWords[i]);
    s_cleared = 0;
}

void realtimeCodecIncomingPrompt() { s_incomingAt.store(viRetraceCount() | 1u); }

// MGSTT_CODEC_LIVE_DIFF=1 (diagnosis): the renderer's words before the codec (START + A) and once the call is live
struct DiffRange {
    u32 at, bytes;
};
constexpr DiffRange kDiff[] = {{addr::kRenderWords, 0x1000}, {addr::kCameraRecord, 0x1290}, {addr::kStageWords, 0x200}};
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
// the codec's objects anyway). MGSTT_CODEC_LIVE_KEEP_PACKETS=0: freed as the original.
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

// The renderer draws its fifth channel, the 2D one, object by object: the codec's pieces and the game's HUD in one list. An
// object of the codec's has bit 0x8000 in its flags (with the codec's screen up the game draws no others). The routine
// that sets a draw up is called before each object, and once more after it: there the bridge is told whose draws follow
// (kCodecObjectMagic). The sizes of the pictures alone took pieces of the life bar and of the map for the codec's.
using addr::kObjectSetup, addr::kObjectBefore;
constexpr u32 kObjectAfter = kObjectBefore + 0x1C;
bool realtimeCodecObject(u32 address, const Ctx& c) {
    if (address != kObjectSetup) return false;
    static bool on = false;
    bool codecs = false;
    if (c.lr == kObjectBefore) codecs = activeCall.load() && rd32(c.r[29] + 0x3AC) == 4 && (rd32(c.r[27]) & 0x8000);
    else if (c.lr != kObjectAfter) return true;
    if (codecs != on) {
        on = codecs;
        wr8(0xCC008000, 0x61);
        wr32(0xCC008000, on ? 0x7E5C5241 : 0x7E5C5240);
    }
    return true;
}

// (issue 24) The heliport's script goes to black round Mei Ling's calls, the Codec's own screen standing over it: it
// darkens in a second before the second one, and comes up from black after the first. Live there is no such screen: the
// call went on over nothing, its faces as dark as the game. The command is 25D14B; its option c is the colour it goes to,
// its option i the one it begins at. Neither is found by it where it is a live call's: the area stays as it was.
//  - darkening: the radio's command comes next in the same breath. By the script itself, so that every edition is served;
//    in the whole game only this area does it, twice, the call within 60 bytes
//  - from black: a live call is just over
// MGSTT_CODEC_LIVE_DARK=1: as the script has it (tests).
u32 s_liveOverAt = 0;  // when the last call that ended in the game did
bool goesDarkForACall(char option) {
    static const bool kept = envFlag("MGSTT_CODEC_LIVE_DARK");
    if (kept || !realtimeCodecEnabled() || !gameInPlay()) return false;
    // (the interpreter's state, from the option's own first instructions: lis rX, high; addi rY, rX, low)
    static const u32 state = [] {
        for (u32 i = 0; i < 6; ++i) {
            const u32 high = rd32(addr::kScriptOption + 4 * i);
            if ((high & 0xFC1F0000u) != 0x3C000000u) continue;
            for (u32 k = i + 1; k < 10; ++k)
                if (const u32 low = rd32(addr::kScriptOption + 4 * k);
                    (low & 0xFC000000u) == 0x38000000u && ((low >> 16) & 31u) == ((high >> 21) & 31u))
                    return (high << 16) + u32(s32(s16(low & 0xFFFFu)));
        }
        logf("codec", "live: the script's interpreter was not found: a call's darkness stays");
        return 0u;
    }();
    if (!isMem1(state)) return false;
    const u32 stack = rd32(state + 0xC);
    if (!isMem1(stack)) return false;
    const u32 at = rd32(stack - 4);  // (the command's options, some 13 bytes after its name)
    if (!isMem1(at) && !isVm(at)) return false;
    const auto has = [&](u32 from, std::initializer_list<u8> bytes) {
        for (const u8 b : bytes)
            if (rd8(from++) != b) return false;
        return true;
    };
    const auto within = [&](u32 from, u32 count, std::initializer_list<u8> bytes) {
        for (u32 i = 0; i < count; ++i)
            if (has(from + i, bytes)) return true;
        return false;
    };
    if (!within(at - 24, 28, {0x4B, 0xD1, 0x25})) return false;
    return option == 'i' ? s_liveOverAt && s32(viRetraceCount() - s_liveOverAt) < 60
                         : within(at, 72, {0xCB, 0xCB, 0x4A});
}

// The script of a way out of the area puts the radio to rest with Snake in it (option r of its command; a call that the
// story made is spared). With the player's own call live that found the Codec halfway through its close, stopped it there
// and left the radio's pause on: its screen for good, or a black one. Under a live call the command does not find the
// option: the Codec comes to the same rest by itself.
bool realtimeCodecHidesOption(u32 address, Ctx& c) {
    if (address == addr::kScriptOption && (c.r[3] == 'c' || c.r[3] == 'i') && goesDarkForACall(char(c.r[3]))) {
        logf("codec", "live: the area's script %s black for a call: not a live one's vi=%u",
             c.r[3] == 'c' ? "goes to" : "comes from", viRetraceCount());
        c.r[3] = 0;
        return true;
    }
    if (address != addr::kScriptOption || c.r[3] != 'r' || c.lr != A.codecDialogueParse + 0xF10) return false;
    if (!activeCall.load() || livePhase.load() != 3 || !holdsAreas()) return false;
    logf("codec", "live: the area's script puts the radio to rest: the call has its own end first vi=%u",
         viRetraceCount());
    c.r[3] = 0;
    return true;
}

bool realtimeCodecTracksFunction(u32 address) {
    return address == kObjectSetup || address == addr::kScriptOption || (kFreePackets && address == kFreePackets) ||
           address == A.scheduler || address == A.codecEntry || address == A.codecActorTick ||
           address == A.codecPartyVoiceReset || address == A.codecDialogueParse || address == A.pauseClear ||
           address == kCodecClose || address == kMailRead || address == kMailDaemon;
}

void realtimeCodecFunctionEntry(u32 address, const Ctx& context) {
    if (address == A.pauseClear) {
        if (context.lr == A.releaseCaller && context.r[3] == kRadioPause && activeCall.load()) {
            logf("codec", "native call released vi=%u (live phase %d)", viRetraceCount(), livePhase.load());
            realtimeCodecClosed();
        }
        return;
    }
    if (address == kCodecClose) {
        hudAsTheGameHasIt();
        return;
    }
    if (address == A.codecActorTick) {
        s_codecDaemon = context.r[3];  // (its daemon's actor, realtimeCodecSchedulerPass)
        codecCallTick(s_codecDaemon);
    }
    if (!realtimeCodecTracing() || address == A.scheduler) return;
    auto& s = trace();
    std::lock_guard lock(s.mutex);
    if (s.actorLines >= 160) return;

    const u32 owner = context.r[3];
    if (address == A.codecActorTick) {
        // The audit verifies these loads. Log the words verbatim while tracing audio ownership.
        if ((owner & 3u) || owner < 0x80000000u || owner > addr::kMem1End - 0x224u) return;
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

void realtimeCodecOpened(u32 caller, u32 background, bool black, u32 lit) {
    codecSpeakerForget();
    const bool inspect = realtimeCodecTracing() || realtimeCodecEnabled();
    const auto stack = inspect ? guestBacktrace() : std::string{};
    if (realtimeCodecEnabled() && caller == A.snapshotCaller && !black && stack.find(A.stack) != std::string::npos) {
        // Keep manually opened Codec calls in the native view;
        // the mission's calls - one answered at its CALL prompt, or one the game opens
        // itself - go live; the codec the player opens is the original (F8 / the pad's toggle: live inside one of its
        // calls). MGSTT_CODEC_LIVE_ANY=1: every call live.
        const u32 now = viRetraceCount(), incoming = s_incomingAt.load(), startA = s_startAAt.load();
        // (the codec's own note of whose call it is, made by the script that rang it: codec_answer.cpp. Without the
        // daemon, by what was seen last: the CALL prompt, the buttons)
        const u32 daemon = s_codecDaemon, type = daemon ? rd8(daemon + 0x80) : 0;
        const int kind = type == 1                                ? 3
                         : type == 2 || type == 3                 ? 1
                         : type                                   ? 2
                         : incoming && s32(now - incoming) < 1200 ? 1
                         : startA && s32(now - startA) < 90       ? 3
                                                                  : 2;
        s_kind.store(kind);
        s_overPicture.store(!gameInPlay());
        s_openedAt = now;
        s_togglesAtOpen = s_toggles.load();
        static const bool any = envFlag("MGSTT_CODEC_LIVE_ANY");
        // the mission's calls always in the game with the live Codec on; the player's own
        // codec the original (F8 / L3+R3: live), unless its first voice shows it was a call answered (realtimeCodecDiscRead)
        // (tests) MGSTT_CODEC_LIVE_FROM=<n>: the first n calls in the original view, to be skipped on the way to another
        static const u32 from = envU32("MGSTT_CODEC_LIVE_FROM", 0);
        static u32 calls = 0;
        showOnHud.store((any || kind != 3) && calls++ >= from);
        s_hold.store(false);
        s_alertPaused.store(false);
        s_openedInChase = false;
        s_ringSince.store(0);
        s_playersCall.store(kind == 3 || type == 1 || type == 2);
        logf("codec", "call type %u: %s", type, s_playersCall.load() ? "the player's to answer" : "an order");
        if (const int phase = s_overPicture.load() ? 0 : gameAlertPhase(); showOnHud.load() && openingDanger(phase)) {
            s_hold.store(true);  // (the original codec, the game paused: no enemy moves under the call)
            s_openedInChase = true;
            logf("codec", "live: the call opens in %s: the original codec, the game paused vi=%u", phaseName(phase),
                 now);
        } else if (showOnHud.load() && areaText().rfind("loading stage", 0) == 0) {
            s_hold.store(true);  // (a call as an area change begins: the original codec)
            logf("codec", "live: the call opens while a stage loads: the original codec vi=%u", now);
        } else if (static const u32 enough = envU32("MGSTT_CODEC_LIVE_LIT", 0); showOnHud.load() && lit < enough) {
            s_hold.store(true);
            logf("codec", "live: the call opens over a black picture: the original codec vi=%u", now);
        } else if (static const u32 settle = envU32("MGSTT_CODEC_LIVE_SETTLE", 0);
                   showOnHud.load() && kind != 1 && settle && (!s_playSince || now - s_playSince < settle)) {
            // (the area still coming up from black; a call answered at its prompt has the area up already, and
            // one that rang as it came up was live or not by a frame)
            s_hold.store(true);
            logf("codec", "live: the call opens %d retraces into the area: the original codec vi=%u",
                 s_playSince ? int(now - s_playSince) : -1, now);
        }
        s_otherPauseAt = 0;
        s_callStage = currentStage();
        s_scripted = type == 4 && !s_overPicture.load() && s_callStage == "area02a";
        if (s_scripted) logf("codec", "live: the script waits for this call: the controllers rest until it is over");
        s_between = 0;
        activeCall.store(true);
        s_faceSeen = false;
        s_linesOverAt = 0;
        // A call bound for the game opens in it: (it showed the game's frozen picture and the codec's opening
        // until its first voice, then the running game - "through the codec and back") the actors run from the
        // call's first frame. The danger that kept them waiting for the first voice - the game's actors running script
        // commands with the call's interpreter (FATAL at 7F24C740, R5) - is gone: they run with the game's
        // (realtimeCodecSchedulerGroup). MGSTT_CODEC_LIVE_EARLY=0: from the first voice, as before.
        static const bool early =
            !(rt::envGet("MGSTT_CODEC_LIVE_EARLY") && rt::envGet("MGSTT_CODEC_LIVE_EARLY")[0] == '0');
        if (early && showOnHud.load() && kind != 3 && !s_hold.load()) {
            livePhase.store(3);
            s_liveAt = s_liveAtFirst = now;
            logf("codec", "live: the call opens in the game, the actors run from its first frame vi=%u", now);
            if (realtimeCodecTracing()) logLevelActors();
        } else {
            livePhase.store(1);
        }
        logf("codec", "call kind: %s (prompt %d, start+a %d retraces ago) -> %s",
             kind == 1   ? "incoming, answered"
             : kind == 2 ? "opened by the game"
                         : "the player's codec",
             incoming ? int(now - incoming) : -1, startA ? int(now - startA) : -1,
             showOnHud.load() && !s_hold.load() ? "live" : "the original codec");
        logf("codec", "native call captured vi=%u view=%s pause=%08X levels=%s lit=%u/1000 in play for %d", now,
             showOnHud.load() ? "hud" : "classic", peekGuest32(A.pauseMask), levelWords().c_str(), lit,
             s_playSince ? int(now - s_playSince) : -1);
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
    if (const auto state = realtimeCodecState(); codec::ownersOf(state).lines && state != codec::State::kNative) {
        s_liveOverAt = viRetraceCount() | 1u;
        if (state == codec::State::kScripted) s_between = s_liveOverAt;
    }
    if (s_leftByHand.exchange(false)) s_lightFrom = viRetraceCount() | 1u;
    activeCall.store(false);
    s_overPicture.store(false);
    s_closedAt.store(viRetraceCount() | 1u);
    s_dgForced = false;  // (the codec's close swapped its own value back)
    s_statusCleared = 0;
    s_hudEntry = -1;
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

void realtimeCodecStateLoaded() {
    if (activeCall.load()) logf("codec", "live: the call went with the moment before the state loaded");
    realtimeCodecClosed();
    s_areaAsked = s_noButtons = s_noController = 0;  // (the moment loaded has its own)
    s_hold = false;
    s_alertPaused = false;
    s_openedInChase = false;
    s_ringSince = 0;
    s_padsHidden = s_scripted = false;
    s_between = s_liveOverAt = 0;
    s_leavingAt = s_darkFrom = s_lightFrom = 0, s_leftByHand = false;
    s_gclPlaySeen = false;
    s_dgPlaySeen = false;
    s_cleared = s_codecDaemon = s_playSince = 0;
    codecCallForget();
    // (the load came in the middle of a live call's pass: it never went on to its end)
    s_group = -1;
    s_held.clear();
    s_playLevel1.clear();
    s_callActorsTaken = false;
    s_waitSince = 0;
    s_ownPress = 0;
    codecFlagsApply();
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
            // A call answered with
            // the button looked like the player's own codec (its CALL prompt is not seen on every disc: "prompt -1" in
            // every call of the USA game, START + A just before), and stayed in the original window. The player's
            // codec opens on the tuner and speaks only after a frequency is chosen and called; an answered call
            // speaks about 1.8 s after it opens. A first voice within MGSTT_CODEC_LIVE_ANSWERED retraces (150 = 2.5 s,
            // 0 off) of the opening, with the view not switched by hand: an answered call, in the game too. The buttons
            // held at that moment wait to be let go (as at F8), so they do not skip its first line.
            static const u32 answered = envU32("MGSTT_CODEC_LIVE_ANSWERED", 150);
            const u32 since = viRetraceCount() - s_openedAt;
            if (answered && s_kind.load() == 3 && !showOnHud.load() && s_toggles.load() == s_togglesAtOpen &&
                since <= answered) {
                s_kind.store(1);
                showOnHud.store(true);
                s_toggles.fetch_add(1);
                s_togglesAtOpen = s_toggles.load();
                logf("codec", "live: the first voice %u retraces after the opening: a call answered, in the game",
                     since);
            }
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
