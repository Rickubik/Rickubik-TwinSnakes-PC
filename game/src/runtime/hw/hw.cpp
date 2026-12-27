// GameCube hardware registers (0xCC000000) as the game's SDK code drives them.
//
// The whole SDK runs recompiled; devices are modelled at the register level, written from
// the public descriptions of the hardware (YAGCD and the SDK's own register usage).
#include "cut60_route.h"
#include "game_id.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <bit>
#include <iterator>
#include <atomic>
#include <ctime>
#include <mutex>
#include <set>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#include <unordered_map>

#include "../code_patch.h"
#include "../os.h"
#include "../mods.h"
#include "../achievements.h"
#include "../camera.h"
#include "../realtime_codec.h"
#include "../runtime.h"
#include "../file_mods.h"
#include "../settings.h"
#include "../file_mods.h"
#include "../card_image.h"
#include "../save_sync.h"
#include "../scene_sound.h"
#include "../vr/vr.h"
#include <SDL3/SDL_filesystem.h>
#include "gx_fifo.h"
#include "ax_dsp.h"
#include "musyx_dsp.h"

namespace rt {

extern void (*g_eventHandlers[EV_COUNT])();
extern volatile u32 g_irqLine;

u64 g_viLateMaxTb = 0, g_viLateSumTb = 0;  // how late retraces fire (MGSTT_GX_LOG reports, resets)

namespace {

void siPollAll();
void cardFlushAll();
void cardSyncTick();
void cardDevTick();

bool s_logIo = false;
std::set<u32> s_seen;            // outside the register block (EFB etc.)
std::vector<bool> s_seenIo(0x20000);  // 0xCC00xxxx registers: (offset, read/write) seen yet
void noteAccess(const char* dev, u32 a, bool write, u32 v) {
    if (s_logIo) {
        logf("io", "%s %s %08X = %08X", dev, write ? "W" : "R", a, v);
        return;
    }
    if ((a >> 16) == 0xCC00) {  // the hot path: one bit per register and direction
        const u32 k = ((a & 0xFFFE) << 1) | (write ? 1u : 0u);
        if (s_seenIo[k]) return;
        s_seenIo[k] = true;
    } else if (!s_seen.insert((a & ~1u) | (write ? 1u : 0u)).second) {
        return;
    }
    logf("io", "first %s of %s reg %08X (%08X)", write ? "write" : "read", dev, a, v);
}

// =======================================================================================
// PI: interrupt controller, CPU FIFO pointers
// =======================================================================================
u32 pi_intsr = 0, pi_intmr = 0;

void piUpdate() {
    if (pi_intsr & pi_intmr) {
        g_irqLine |= 1;
        g_irqPending = 1;
    } else {
        g_irqLine &= ~1u;
    }
}

u32 piRead(u32 off) {
    switch (off) {
    case 0x00: return pi_intsr | 0x00010000;  // bit 16: reset switch released
    case 0x04: return pi_intmr;
    case 0x0C:
    case 0x10:
    case 0x14: return gxPiRead(off);
    case 0x2C: return 0x246500B1;  // Flipper revision
    default: return 0;
    }
}
void piWrite(u32 off, u32 v) {
    switch (off) {
    case 0x00:
        pi_intsr &= ~(v & (PI_ERROR | PI_RSW));
        piUpdate();
        break;
    case 0x04:
        pi_intmr = v;
        piUpdate();
        break;
    case 0x0C:
    case 0x10:
    case 0x14:
    case 0x18: gxPiWrite(off, v); break;
    case 0x24: logf("pi", "reset code write %08X (the game asked for a reset)", v); break;
    default: break;
    }
}

// =======================================================================================
// VI: video interface (timing only; the picture comes from EFB copies)
// =======================================================================================
u16 vi[0x40] = {};
u64 s_viFrameStartTb = 0;
u64 s_viDueTb = 0;  // when the timer was asked to raise the current retrace
u32 s_viFrames = 0;
// Retrace period: 59.94 Hz (NTSC) unless the player picked a higher frame rate (settings fps):
// the game paces its frames on the retrace, and its frame delta is then corrected
// (hle_GameFrameDelta), so gameplay keeps its speed.
u64 kViPeriod = kTbClock * 1001 / 60000;
double s_viHz = 60000.0 / 1001.0;

}  // namespace

// Skipping a cinematic (hle_game.cpp) runs the game many times faster: the audio clock keeps
// pace (onAi) silently, and disc reads are as much faster so streams keep up.
static double s_audioSpeed = 1.0;
static bool s_audioMute = false;
static double s_dvdBoost = 1.0;
void setAudioSpeed(double speed, bool mute) {
    s_audioSpeed = speed < 1.0 ? 1.0 : speed;
    s_audioMute = mute;
}
void setDvdBoost(double boost) { s_dvdBoost = boost < 1.0 ? 1.0 : boost; }

void viSetRate(int fps) {
    s_viHz = fps == 60 ? 60000.0 / 1001.0 : double(fps);
    kViPeriod = u64(double(kTbClock) / s_viHz + 0.5);
    logf("vi", "retrace rate %.2f Hz", s_viHz);
}
double viRate() { return s_viHz; }
u32 viRetraceCount() { return s_viFrames; }

// MGSTT_AI_LOG=1: audio events (B boundary + block latched, A AI interrupt acknowledged,
// M MusyX mixed a block into an AI buffer, D DSP interrupt acknowledged); a block that plays
// without a new mix since it last played prints the recent ones.
namespace {
struct AiEvent {
    u64 tb;
    char kind;
    u32 v;
};
AiEvent s_aiEvents[24];
u32 s_aiEventCount = 0;
std::unordered_map<u32, u32> s_aiMixes, s_aiMixesPlayed;
}  // namespace
bool aiTraceOn() {
    static const bool on = envFlag("MGSTT_AI_LOG");
    return on;
}
void aiTraceEvent(char kind, u32 v) {
    if (!aiTraceOn()) return;
    if (kind == 'M' || kind == 'B') v &= 0x03FFFFE0;
    s_aiEvents[s_aiEventCount++ % std::size(s_aiEvents)] = {tbNow(), kind, v};
    if (kind == 'M') s_aiMixes[v]++;
    if (kind != 'B') return;
    const u32 mixes = s_aiMixes[v];
    const auto it = s_aiMixesPlayed.find(v);
    // (a skipped cinematic runs the audio clock fast and silent: blocks repeat there by design)
    if (it != s_aiMixesPlayed.end() && it->second == mixes && s_audioSpeed == 1.0 && !s_audioMute) {
        std::string trail;
        const u64 now = tbNow();
        for (u32 i = 0; i < std::size(s_aiEvents) && i < s_aiEventCount; i++) {
            const AiEvent& e = s_aiEvents[(s_aiEventCount - 1 - i) % std::size(s_aiEvents)];
            char b[48];
            if (e.v)
                snprintf(b, sizeof b, " %c:%04X@%.1f", e.kind, e.v & 0xFFFF, double(now - e.tb) * 1000.0 / kTbClock);
            else snprintf(b, sizeof b, " %c@%.1f", e.kind, double(now - e.tb) * 1000.0 / kTbClock);
            trail += b;
        }
        logf("ai", "block %08X plays without a new mix; recent (ms ago):%s", v, trail.c_str());
    }
    s_aiMixesPlayed[v] = mixes;
}

namespace {

std::atomic<bool> s_discChosen{false};  // disc 2 chosen in the menu while the game waits (diDiscChosen)
void startDiscChange();                 // (the DI, below)

void viUpdateIrq() {
    bool any = false;
    for (int n = 0; n < 4; n++) {
        const u16 hi = vi[(0x30 + 4 * n) / 2];
        if ((hi & 0x8000) && (hi & 0x1000)) any = true;
    }
    piSetIrq(PI_VI, any);
}

void onVi() {
    const u64 now = tbNow(), due = s_viDueTb;
    if (due && now > due) {
        g_viLateSumTb += now - due;
        if (now - due > g_viLateMaxTb) g_viLateMaxTb = now - due;
    }
    s_viFrameStartTb = now;
    s_viFrames++;
    for (int n = 0; n < 2; n++) {
        u16& hi = vi[(0x30 + 4 * n) / 2];
        if (hi & 0x1000) hi |= 0x8000;
    }
    viUpdateIrq();
    rt::cameraRetrace();  // (the player's camera or the game's, before the stick is read for it: hle_controls.cpp)
    siPollAll();
    cardDevTick();
    cardFlushAll();
    cardSyncTick();
    mods::codesFrame();  // Gecko / Action Replay codes and patches, like Dolphin once per field
    codepatch::retrace();  // game code changed by them: compared, a slice every retrace
    vr::recordsTick();  // (VR Missions) the records to the profile
    gameStateTick();     // [state] lines (hle_game.cpp)
    if (s_discChosen.exchange(false)) startDiscChange();  // (disc 2 chosen in the menu meanwhile)
    ra::frame();         // RetroAchievements: server replies, then this frame's checks (Dolphin: once per field too)
    viFrameHook();
    // The timer fires a little late every time (and the guest may be busy for a moment): counting
    // the next period from the actual retrace ran 60 fps at ~59 and 144 at ~139. Schedule early by
    // the average lateness instead, at most 1/8 of a period: retraces keep (nearly) their spacing.
    // (Keeping a strict grid fired them back to back after a late one, which the game's frame
    // pacing never sees on hardware: it hung switching screens.)
    // Only timer jitter counts: a stall (the guest busy, a late safepoint) is not repeated.
    static double lateEma = 0.0;
    const u64 late = due && now > due ? now - due : 0;
    if (late < kViPeriod / 4) lateEma = lateEma * 0.9 + double(late) * 0.1;
    const u64 early = std::min(u64(lateEma), kViPeriod / 8);
    s_viDueTb = s_viFrameStartTb + kViPeriod - early;
    schedule(EV_VI, s_viDueTb);
}

u16 viRead(u32 off) {
    if (off == 0x2C) {  // VCOUNT
        const u64 ph = tbNow() - s_viFrameStartTb;
        return u16(1 + (ph * 263 / kViPeriod) % 263);
    }
    if (off == 0x2E) return 1;
    if (off == 0x6E) return 0;  // VISEL: no component cable
    return vi[(off & 0x7F) / 2];
}
// Frame buffers the VI has been told to scan out (TFBL 0x1C, BFBL 0x24). The renderer
// presents only display copies into one of these: the game also clears EFB bands with
// display copies into a scratch buffer the VI never shows.
std::vector<u32> s_viFbs;
u32 s_viTop[2] = {};  // the two most recent distinct top-field frame buffers (front and back)
u32 s_viFlips = 0;    // times the VI was pointed at another top-field frame buffer

void viNoteFb(u32 hiOff) {
    const u32 v = (u32(vi[hiOff / 2]) << 16) | vi[hiOff / 2 + 1];
    const u32 addr = (v & 0x10000000) ? (v & 0x00FFFFFF) << 5 : v & 0x00FFFFFF;  // POFF: address >> 5
    if (!addr) return;
    // MGSTT_VI_LOG: every top-field frame buffer the game points the VI at, with the active lines
    // (0: VISetBlack), to see which XFB is on screen when
    static const bool viLog = envFlag("MGSTT_VI_LOG");
    if (viLog && hiOff == 0x1C) logf("vi", "TFBL %08X (active lines %u)", addr, viXfbLines());
    if (hiOff == 0x1C && addr != s_viTop[0]) {
        s_viTop[1] = s_viTop[0];
        s_viTop[0] = addr;
        s_viFlips++;
    }
    if (std::find(s_viFbs.begin(), s_viFbs.end(), addr) != s_viFbs.end()) return;
    if (s_viFbs.size() >= 32) s_viFbs.erase(s_viFbs.begin());
    s_viFbs.push_back(addr);
    logf("vi", "frame buffer %08X", addr);
}


// HSR (0x4A): bit 12 enables the horizontal scaler, bits 0-8 the step (256 = 1:1); the frame
// buffer is shown 256 / step times wider (gx_bridge.cpp setXfbScaleX). The Twin Snakes renders
// 512 pixels wide and sets 0x10CD (step 205: x1.25 to the display's 640), as Rebel Strike does.
void viApplyHScale() {
    const u16 hsr = vi[0x4A / 2];
    const u32 step = hsr & 0x1FF;
    gfx::setXfbScaleX((hsr & 0x1000) && step ? 256.f / float(step) : 1.f);
}

void viWrite(u32 off, u16 v) {
    vi[(off & 0x7F) / 2] = v;
    if (off >= 0x30 && off < 0x40) viUpdateIrq();
    // The 32-bit frame buffer registers arrive as two 16-bit writes (high, then low): take
    // the address once the low half is in, so no half-updated mix is recorded.
    if (off == 0x1E) viNoteFb(0x1C);
    else if (off == 0x26) viNoteFb(0x24);
    else if (off == 0x4A) viApplyHScale();
}

// =======================================================================================
// DI: DVD interface
// =======================================================================================
u32 di[0x10] = {};
enum { DISR = 0, DICVR, DICMD0, DICMD1, DICMD2, DIMAR, DILEN, DICR, DIIMM, DICFG };
u32 s_diPendingErr = 0;
const bool s_dvdLog = envFlag("MGSTT_DVD_LOG");

void diUpdateIrq() {
    const u32 sr = di[DISR];
    const bool on = ((sr & 0x04) && (sr & 0x02)) || ((sr & 0x10) && (sr & 0x08)) || ((sr & 0x40) && (sr & 0x20)) ||
                    ((di[DICVR] & 0x04) && (di[DICVR] & 0x02));
    piSetIrq(PI_DI, on);
}

// (separate volumes for effects, music and speech) what each 256 bytes of main memory and of
// ARAM were filled from: the drive's reads mark main memory (filemods::lastReadAudioKind), an ARAM DMA carries the marks
// over, and the AX mixer reads them at the voice's address (aramAudioKind, ax_dsp.h)
u8 s_ramAudioKind[0x02000000 >> 8];
u8 s_aramAudioKind[0x01000000 >> 8];
void markRamAudio(u32 mar, u32 len, int kind) {
    if (!len) return;
    const u32 a = mar & 0x01FFFFFF, e = std::min<u32>(a + len, 0x02000000);
    if (e <= a) return;
    for (u32 p = a >> 8; p <= (e - 1) >> 8; p++) s_ramAudioKind[p] = u8(kind);
}

struct DiOp {
    bool active = false;
    u32 cmd0 = 0, off = 0, len = 0, mar = 0;
} s_diOp;

void onDi() {
    if (!s_diOp.active) return;
    const u32 cmd = s_diOp.cmd0 >> 24;
    if (cmd == 0xA8) {
        u8* dst = physPtr(s_diOp.mar, s_diOp.len);
        if (!dst) fatal("DVD read to bad address %08X len %X", s_diOp.mar, s_diOp.len);
        const u64 off = (s_diOp.cmd0 & 0xC0) == 0x40 ? 0 : u64(s_diOp.off) << 2;
        if (!discRead(off, dst, s_diOp.len))
            fatal("DVD read past the disc: %llX + %X", (unsigned long long)off, s_diOp.len);
        markRamAudio(s_diOp.mar, s_diOp.len, filemods::lastReadAudioKind());  // (the separate volumes)
        cut60Transfer(off, dst, s_diOp.len);
        sceneSoundDiscRead(off, dst, s_diOp.len);  // (the PSX voices of a cutscene)
        realtimeCodecDiscRead(off, s_diOp.len, s_diOp.mar);  // (the live Codec waits for its first voice read)
        watchHost(s_diOp.mar, s_diOp.len, "DVD read");
        di[DIMAR] = s_diOp.mar + s_diOp.len;
    }
    s_diOp.active = false;
    di[DILEN] = 0;
    di[DICR] &= ~1u;
    di[DISR] |= 0x10;  // TCINT
    diUpdateIrq();
}

// Fast loading: full speed for everything but what the game streams while it plays.
// Cutscenes stream demo.dat (about 12 reads a second for as long as one plays), the credits stream
// their movie from movie.dat, music and voices come from the stream folders and vox.dat - all timed
// for the drive's 3 MB/s. Read 60 times faster, the credits' movie thread crashed at its first
// frames (a write to 0x3F0; the reporter's state, every time, and never at the drive's speed), and
// the reporter's game hung after the second Raven fight (not reproduced here). Streaming gains
// nothing from the speed; the waiting is in the loads (stage.dat's and the sound banks' bursts:
// an area loaded from a save in 0.6 s instead of 3.3). Not by the stage names: they change about 4 s
// before the game reads the stage (a load from the title), so a rule on them left loads slow.
// Mods' files map to their names too (the FST read here is the one the mods rewrote).
static bool fastRead(u64 off) {
    const std::string f = discFileAt(off);
    for (const char* stream : {"demo.dat", "movie.dat", "vox.dat", "/stream/"})
        if (f.find(stream) != std::string::npos) return false;
    return true;
}

void diStart() {
    const u32 cmd0 = di[DICMD0];
    const u32 cmd = cmd0 >> 24;
    s_diOp = {true, cmd0, di[DICMD1], di[DILEN], di[DIMAR]};
    u64 latencyTb = kTbClock / 2000;  // 0.5 ms command overhead
    switch (cmd) {
    case 0xA8: {
        if ((cmd0 & 0xC0) == 0x40) s_diOp.len = 0x20;  // read disc ID
        // transfer time: MGSTT_DVD_SPEED=<MB/s>, else the drive's ~3 MB/s or 200 (fast loading)
        static const double forced = [] {
            const char* v = rt::envGet("MGSTT_DVD_SPEED");
            return v ? atof(v) : 0.0;
        }();
        const u64 o = (cmd0 & 0xC0) == 0x40 ? 0 : u64(s_diOp.off) << 2;
        const bool fast = settings::get().fastDisc && fastRead(o);
        static bool told = false;
        if (settings::get().fastDisc && !told) {
            told = true;
            logf(
                "dvd",
                "fast loading: full speed, except cutscenes, movies, music and voices: they stream at the drive's 3 MB/s");
        }
        const double mbps = forced > 0 ? forced : fast ? 200.0 : 3.0;
        latencyTb += u64(double(s_diOp.len) * double(kTbClock) / (mbps * 1024.0 * 1024.0));
        latencyTb = u64(double(latencyTb) / s_dvdBoost);
        if (s_dvdLog)
            logf("dvd", "read %08llX len %X -> %08X at %g MB/s  %s%s", (unsigned long long)o, s_diOp.len, s_diOp.mar,
                 mbps, (cmd0 & 0xC0) == 0x40 ? "(disc ID) " : "", discFileAt(o).c_str());
        break;
    }
    case 0xAB: break;  // seek
    case 0x12: {  // inquiry
        u8* dst = physPtr(di[DIMAR], 0x20);
        if (dst) {
            memset(dst, 0, 0x20);
            dst[2] = 0x00;
            dst[3] = 0x02;  // revision
            dst[4] = 0x20;
            dst[5] = 0x01;
            dst[6] = 0x06;
            dst[7] = 0x08;  // date
            dst[8] = 0x61;
        }
        break;
    }
    case 0xE0: di[DIIMM] = s_diPendingErr; break;  // request error
    case 0xE1:
    case 0xE2:
    case 0xE4: di[DIIMM] = 0; break;  // audio streaming: not used
    case 0xE3: break;  // stop motor
    default: logf("dvd", "unknown command %08X %08X %08X", cmd0, di[DICMD1], di[DICMD2]); break;
    }
    if (s_dvdLog && cmd != 0xA8) logf("dvd", "command %08X %08X %08X", cmd0, di[DICMD1], di[DICMD2]);
    schedule(EV_DI, tbNow() + latencyTb);
}

// --- the disc change -----------------------------------------------------------------------
// The game asks for the other disc through the SDK's DVDChangeDiskAsync (hle_game.cpp passes the
// disc number it asked for to diWantDisc): the library stops the drive's motor and waits for the
// lid to open and close, then reads the disc ID and, when it is the disc asked for, that disc's
// FST. On the console the player swaps discs then. Here the lid opens by itself a moment after the
// request, the other image goes in (main.cpp found it next to disc 1) and the lid closes again: the
// game goes on as if the player had been quick. Asked for the disc already in, the lid still opens
// and closes (the library waits for that either way).
int s_diWant = -1;  // the disc the game asked for (0 = disc 1), -1 none
int s_coverStep =
    0;  // 1: the lid opens next, 2: it closes next (3: the game's sound back, after the disc change's animation)
bool s_discMuted = false;
bool s_missingTold = false;

void diCoverIrq() {
    if (di[DICVR] & 0x02) di[DICVR] |= 0x04;  // CVRINT (only while the library waits for one)
    diUpdateIrq();
}

void startDiscChange() {
    if (s_coverStep || s_diWant < 0) return;
    if (s_diWant != discNumber() && discPath(s_diWant).empty()) {
        if (!s_missingTold) {
            s_missingTold = true;
            logf("disc",
                 "the game asks for disc %d, which was not found: choose it on the disc page "
                 "(F1, DISPLAY, Game discs)",
                 s_diWant + 1);
        }
        gfx::toast("DISC " + std::to_string(s_diWant + 1) + " NOT FOUND: CHOOSE IT IN THE MENU (F1, GAME DISCS)");
        return;
    }
    s_coverStep = 1;
    // the disc change's animation (intro4k.cpp) covers it: the lid opens 3.5 s before its end, so the
    // other disc loads under its last seconds; the game's sound is muted while it plays (back when the lid closes + 3 s)
    u64 wait = kTbClock / 4;  // (0.25 s: the motor has stopped)
    if (s_diWant != discNumber())
        if (const u32 ms = gfx::discChangeVideoStart(); ms > 4000) {
            wait = u64(ms - 3500) * kTbClock / 1000;
            setAudioSpeed(1.0, true);
            s_discMuted = true;
        }
    schedule(EV_DICOVER, tbNow() + wait);
}

void onDiCover() {
    if (s_coverStep == 1) {  // the lid opens; the disc asked for goes in
        di[DICVR] |= 0x01;
        diCoverIrq();
        const int want = s_diWant;
        if (want != discNumber()) {
            if (discInsert(want)) logf("disc", "disc %d in the drive: %s", want + 1, discPath(want).c_str());
            else logf("disc", "error: cannot open disc %d's image %s", want + 1, discPath(want).c_str());
        }
        s_coverStep = 2;
        schedule(EV_DICOVER, tbNow() + kTbClock / 2);
    } else if (s_coverStep == 2) {  // and closes: the library reads the disc ID next
        di[DICVR] &= ~0x01u;
        diCoverIrq();
        s_coverStep = 0;
        s_diWant = -1;
        if (s_discMuted) {  // (the animation's last 3 s: the game's sound back as it ends)
            s_discMuted = false;
            schedule(EV_DICOVER, tbNow() + 3 * kTbClock);
            s_coverStep = 3;
        }
    } else if (s_coverStep == 3) {
        s_coverStep = 0;
        setAudioSpeed(1.0, false);
    }
}

void wantDisc(int number) {
    logf("disc", "the game asks for disc %d (disc %d in the drive)", number + 1, discNumber() + 1);
    if (number < 0 || number > 1) return;
    s_diWant = number;
    s_missingTold = false;
    startDiscChange();
}

u32 diRead(u32 off) { return di[(off & 0x3F) / 4]; }
void diWrite(u32 off, u32 v) {
    const u32 r = (off & 0x3F) / 4;
    switch (r) {
    case DISR: {
        const u32 ack = v & 0x54;
        di[DISR] = (di[DISR] & ~0x2Au) | (v & 0x2A);
        di[DISR] &= ~ack;
        diUpdateIrq();
        break;
    }
    case DICVR: {
        if (s_dvdLog) logf("dvd", "cover register written %X (was %X)", v, di[DICVR]);
        di[DICVR] = (di[DICVR] & ~0x02u) | (v & 0x02);
        if (v & 0x04) di[DICVR] &= ~0x04u;
        diUpdateIrq();
        break;
    }
    case DICR:
        di[DICR] = v;
        if (v & 1) diStart();
        break;
    default: di[r] = v; break;
    }
}

// =======================================================================================
// SI: serial interface (controllers)
// =======================================================================================
u32 si[0x40] = {};  // 0x00..0xFF (32-bit regs incl. the 128-byte I/O buffer at 0x80)
constexpr u32 SIPOLL = 0x30 / 4, SICOMCSR = 0x34 / 4, SISR = 0x38 / 4;
PadState s_pad[4];

void siUpdateIrq() {
    const u32 cs = si[SICOMCSR];
    const bool on = ((cs & 0x80000000u) && (cs & 0x40000000u)) || ((cs & 0x10000000u) && (cs & 0x08000000u));
    piSetIrq(PI_SI, on);
}

// START, B and X held for a second: the console's way to start over. The game counts 60 frames of it and asks the
// console's system, which is not there (it stopped with an error): the port's own reset, the pause menu's way back to
// the title, comes just before
void startOver(int ch, PadState& p) {
    constexpr u32 kKeys = 0x1600, kHeld = 54;
    static u32 since[4] = {};
    if ((p.buttons & kKeys) != kKeys) {
        since[ch] = 0;
        return;
    }
    const u32 now = std::max(viRetraceCount(), 1u);
    if (!since[ch]) since[ch] = now;
    if (now - since[ch] < kHeld) return;
    logf("input", "START, B and X held: the game starts over, at the title screen");
    resetGame(false, true);
    since[ch] = now;  // (no new program: the game does not get to ask)
    p.buttons &= ~0x1000;
}

void siPollResponse(int ch, u32& hi, u32& lo) {
    PadState p = s_pad[ch];
    vr::labPad(ch, p);  // (the VR Missions' test runs)
    startOver(ch, p);
    hi = (u32(p.buttons) << 16) | (u32(p.stickX) << 8) | p.stickY;
    lo = (u32(p.substickX) << 24) | (u32(p.substickY) << 16) | (u32(p.triggerL) << 8) | p.triggerR;
}

void siPollAll() {
    const u32 poll = si[SIPOLL];
    for (int ch = 0; ch < 4; ch++) {
        if (!(poll & (0x80u >> ch))) continue;
        u32 hi, lo;
        if (!s_pad[ch].connected) {
            si[SISR] |= 0x08u << (8 * (3 - ch));  // NOREP
            continue;
        }
        siPollResponse(ch, hi, lo);
        si[ch * 3 + 1] = hi;
        si[ch * 3 + 2] = lo;
        si[SISR] |= 0x20u << (8 * (3 - ch));  // RDST
    }
    if (si[SISR] & 0x20202020u) {
        si[SICOMCSR] |= 0x10000000u;  // RDSTINT
        siUpdateIrq();
    }
}

void siTransfer() {
    const u32 cs = si[SICOMCSR];
    const int ch = (cs >> 1) & 3;
    u32 outLen = (cs >> 16) & 0x7F, inLen = (cs >> 8) & 0x7F;
    if (!outLen) outLen = 128;
    if (!inLen) inLen = 128;
    u8 buf[128];
    for (int i = 0; i < 32; i++) {
        const u32 w = si[0x20 + i];
        buf[i * 4] = u8(w >> 24);
        buf[i * 4 + 1] = u8(w >> 16);
        buf[i * 4 + 2] = u8(w >> 8);
        buf[i * 4 + 3] = u8(w);
    }
    u8 resp[128] = {};
    bool ok = s_pad[ch].connected;
    if (ok) {
        const PadState& p = s_pad[ch];
        switch (buf[0]) {
        case 0x00:
        case 0xFF:  // reset / identify: standard controller
            resp[0] = 0x09;
            resp[1] = 0x00;
            resp[2] = 0x00;
            break;
        case 0x40: {
            u32 hi, lo;
            siPollResponse(ch, hi, lo);
            for (int i = 0; i < 4; i++) {
                resp[i] = u8(hi >> (24 - 8 * i));
                resp[4 + i] = u8(lo >> (24 - 8 * i));
            }
            break;
        }
        case 0x41:
        case 0x42:  // origin / recalibrate
            resp[0] = 0x00;
            resp[1] = 0x80;
            resp[2] = 0x80;
            resp[3] = 0x80;
            resp[4] = 0x80;
            resp[5] = 0x80;
            resp[6] = p.triggerL;
            resp[7] = p.triggerR;
            resp[8] = 0;
            resp[9] = 0;
            break;
        default:
            logf("si", "unknown SI command %02X on port %d", buf[0], ch);
            ok = false;
            break;
        }
    }
    for (u32 i = 0; i < 32; i++)
        si[0x20 + i] =
            (u32(resp[i * 4]) << 24) | (u32(resp[i * 4 + 1]) << 16) | (u32(resp[i * 4 + 2]) << 8) | resp[i * 4 + 3];
    si[SICOMCSR] &= ~1u;
    si[SICOMCSR] |= 0x80000000u;  // TCINT
    // COMERR describes this transfer: the 2003 SDK's CompleteTransfer re-reads it and, when set,
    // returns the channel's SISR error bits or 4 (collision) if there are none - a COMERR left
    // over from an empty port's probe made every port 0 probe fail, and its PAD library reset the
    // controller forever (Red Three; Rebel Strike has the same SDK). The 2001 SDK ignored it.
    si[SICOMCSR] &= ~0x20000000u;
    if (!ok) {
        si[SICOMCSR] |= 0x20000000u;  // COMERR
        si[SISR] |= 0x08u << (8 * (3 - ch));  // NOREP
    }
    // MGSTT_SI_LOG=1: the game's SI transfers (command, lengths, answer) and poll setups
    static const bool siLog = envFlag("MGSTT_SI_LOG");
    static int siLogged = 0;
    if (siLog && siLogged++ < 400)
        logf("si", "transfer port %d: out %u [%02X %02X %02X] in %u -> %s %02X %02X %02X (COMCSR %08X SR %08X)", ch,
             outLen, buf[0], buf[1], buf[2], inLen, ok ? "ok" : "no response", resp[0], resp[1], resp[2], si[SICOMCSR],
             si[SISR]);
    siUpdateIrq();
}

u32 siRead(u32 off) {
    const u32 r = (off & 0xFF) / 4;
    const u32 v = si[r];
    if (r < 12 && (r % 3) == 1) si[SISR] &= ~(0x20u << (8 * (3 - r / 3)));  // reading INBUFH clears RDST
    return v;
}
void siWrite(u32 off, u32 v) {
    const u32 r = (off & 0xFF) / 4;
    switch (r) {
    case SICOMCSR: {
        u32 cs = si[SICOMCSR];
        if (v & 0x80000000u) cs &= ~0x80000000u;  // ack TCINT
        if (v & 0x10000000u) cs &= ~0x10000000u;  // ack RDSTINT
        const u32 keep = 0x80000000u | 0x10000000u | 0x20000000u;
        cs = (cs & keep) | (v & ~keep);
        si[SICOMCSR] = cs;
        if (v & 1) siTransfer();
        siUpdateIrq();
        break;
    }
    case SISR:
        if (v & 0x80000000u) {  // WR: the output buffers take effect; bits 0-1 drive the rumble motor
            for (int n = 0; n < 4; n++) input::rumble(n, si[n * 3] & 3);
        }
        si[SISR] &= ~(v & 0x0F0F0F0Fu);  // clear error bits written as 1
        break;
    case SIPOLL: {
        static const bool siLog = envFlag("MGSTT_SI_LOG");
        static int logged = 0;
        if (siLog && v != si[SIPOLL] && logged++ < 100) logf("si", "SIPOLL %08X (was %08X)", v, si[SIPOLL]);
        si[SIPOLL] = v;
        break;
    }
    default: si[r] = v; break;
    }
}

// =======================================================================================
// EXI: memory card in slot A, IPL ROM / RTC / SRAM
// =======================================================================================
struct ExiChan {
    u32 csr = 0, mar = 0, len = 0, cr = 0, data = 0;
} exi[3];
u8 s_sram[64];
struct IplDev {
    bool haveCmd = false;
    u32 cmd = 0;
    u32 pos = 0;
} s_ipl;

void exiUpdateIrq() {
    bool on = false;
    for (auto& c : exi)
        if (((c.csr & 0x002) && (c.csr & 0x001)) || ((c.csr & 0x008) && (c.csr & 0x004)) ||
            ((c.csr & 0x800) && (c.csr & 0x400)))
            on = true;
    piSetIrq(PI_EXI, on);
}

// OSSramEx (SRAM 0x14..0x3F): flashID[2][12] at 0x14, flashIDCheckSum[2] at 0x3A. CARD
// mounts an unlocked card only if each checksum is the inverted byte sum of its flash ID.
void sramSetFlashId(int slot, const u8* id) {
    u8 sum = 0;
    for (int i = 0; i < 12; i++) {
        s_sram[0x14 + 12 * slot + i] = id[i];
        sum = u8(sum + id[i]);
    }
    s_sram[0x3A + slot] = u8(~sum);
}

void sramInit() {
    memset(s_sram, 0, sizeof s_sram);
    const u8 zero[12] = {};
    sramSetFlashId(0, zero);
    sramSetFlashId(1, zero);
    s_sram[0x13] = 0x2C;  // flags: stereo
#ifdef MGSTT_REGION_PAL
    s_sram[0x12] = u8(settings::languageIpl());  // the language the game starts in (settings language)
#else
    s_sram[0x12] = 0;     // English
#endif
    u16 sum = 0, inv = 0;
    for (int i = 0; i < 4; i++) {
        const u16 w = u16(s_sram[0x0C + 2 * i] << 8 | s_sram[0x0D + 2 * i]);
        sum = u16(sum + w);
        inv = u16(inv + u16(~w));
    }
    s_sram[0] = u8(sum >> 8);
    s_sram[1] = u8(sum);
    s_sram[2] = u8(inv >> 8);
    s_sram[3] = u8(inv);
}

u8 iplReadByte() {
    const u32 a = (s_ipl.cmd & 0x7FFFFFFF) >> 6;
    u8 v = 0;
    if ((s_ipl.cmd & 0x7FFFFF00) == 0x20000000) {  // RTC
        // since 2000-01-01, in the PC's local time: the GameCube's clock is set to local time, and the saves' date
        // and hour come from it (UTC made them 3 h ahead in Brazil; MGSTT_RTC_UTC=1: as before)
        time_t now = time(nullptr);
        static const bool utc = rt::envGet("MGSTT_RTC_UTC") && atoi(rt::envGet("MGSTT_RTC_UTC")) == 1;
        if (!utc) {
            tm lt = rt::os::localTime(now);
            now = rt::os::utcSeconds(lt);
        }
        const u32 secs = u32(now - 946684800);
        v = u8(secs >> (24 - 8 * (s_ipl.pos & 3)));
    } else if ((s_ipl.cmd & 0x7FFFFF00) == 0x20000100) {  // SRAM
        v = s_sram[s_ipl.pos & 63];
    } else {
        (void)a;  // IPL ROM: not available (fonts come from the game)
    }
    s_ipl.pos++;
    return v;
}
void iplWriteByte(u8 b) {
    if ((s_ipl.cmd & 0x7FFFFF00) == 0x20000100) s_sram[s_ipl.pos & 63] = b;
    s_ipl.pos++;
}

// --- memory card (EXI channel 0/1, device 0) ---------------------------------------------
// A Memory Card 59 (4 Mbit, 8 KiB sectors) behind the flash command set the SDK's CARD
// library speaks. The image is a raw dump of the card (the same layout as Dolphin's .raw).
// It reports itself unlocked, so the SDK skips the DSP-assisted unlock handshake.
struct MemCard {
    bool present = false;
    std::vector<u8> data;
    std::string path;
    u32 id = 0x00000004;  // size 4 Mbit; latency index 0 (4 bytes); sector size index 0 (8 KiB)
    u8 status = 0x41;  // ready | unlocked
    bool irqEnabled = false;
    // the transfer since the last chip select
    u32 pos = 0;
    u8 cmd = 0;
    u8 args[5] = {};
    u32 addr = 0;
    u32 dirtyLo = ~0u, dirtyHi = 0;
    FILE* file = nullptr;  // the image, open for the whole session
    bool detached = false;  // a save was imported into the file: the game's writes stay in memory
    u64 generation = 0;  // bumped by every write (cardLangView)
    const u8* readFrom = nullptr;  // where a read array command reads (the image, or its language view)
} s_card[2];
std::vector<u8> s_cardPersonal;
int s_devFiles = 0;
u64 s_devLastSeenTb = 0;
constexpr u32 kCardLatency = 4;  // dummy bytes between a read command and its data

u32 cardAddr(const u8* a) { return (u32(a[1] & 0x7F) << 17) | (u32(a[2]) << 9) | (u32(a[3] & 3) << 7) | (a[4] & 0x7F); }

void cardMarkDirty(MemCard& m, u32 lo, u32 hi) {
    m.generation++;
    m.dirtyLo = std::min(m.dirtyLo, lo);
    m.dirtyHi = std::max(m.dirtyHi, hi);
}

// Changes reach the image file once a frame (cardFlushAll from the retrace) through a handle
// kept open: opening the file for every 128-byte page program cost several milliseconds each
// on Windows (file-open scanning), so saving stalled the game for seconds.
void cardFlush(MemCard& m) {
    if (m.dirtyLo >= m.dirtyHi || m.path.empty() || m.detached || (&m == &s_card[0] && s_devFiles != 0)) return;
    if (!m.file) m.file = fopen(m.path.c_str(), "r+b");
    if (m.file && fseek(m.file, long(m.dirtyLo), SEEK_SET) == 0 &&
        fwrite(m.data.data() + m.dirtyLo, 1, m.dirtyHi - m.dirtyLo, m.file) == m.dirtyHi - m.dirtyLo &&
        fflush(m.file) == 0) {
        m.dirtyLo = ~0u;
        m.dirtyHi = 0;
    } else {
        static bool warned = false;
        if (!warned) logf("card", "cannot write %s", m.path.c_str());
        warned = true;
    }
}
void cardFlushAll() {
    for (auto& m : s_card)
        if (m.present) cardFlush(m);
}

// --- the card on several computers (save_sync.h) ---
// Received or joined before the game opens it, sent three seconds after the game's last write to it, on its own thread
// (the folder may be a slow share), and once more when the game closes. Only the player's own card: not one given by
// MGSTT_CARD_A, not the DEV view, not a card a save was imported into.
constexpr u32 kSyncIdle = 180;  // retraces
std::mutex s_syncMutex;
std::string s_syncStatus;
std::thread s_syncThread;
std::atomic<bool> s_syncBusy{false};
u64 s_syncSent = 0, s_syncSeen = 0;  // the card's generation last sent / last looked at
u32 s_syncStill = 0;  // retraces it has not been written to

bool cardSyncOn() {
    const auto& s = settings::get();
    const char* other = rt::envGet("MGSTT_CARD_A");
    return s.saveSync && !s.saveSyncFolder.empty() && !(other && *other);
}
void cardSyncSay(savesync::Result r, const std::string& detail) {
    logf("card", "save sync: %s%s%s", savesync::name(r), detail.empty() ? "" : ": ", detail.c_str());
    const char* text = r == savesync::Result::Failed     ? "THE FOLDER CANNOT BE USED"
                       : r == savesync::Result::Waiting  ? "WAITING FOR THE OTHER COMPUTER'S CARD"
                       : r == savesync::Result::Conflict ? "THE TWO CARDS DO NOT FIT IN ONE"
                                                         : "UP TO DATE";
    std::lock_guard lock(s_syncMutex);
    s_syncStatus = text;
}
void cardSyncStart(const std::string& path) {
    if (!cardSyncOn()) return;
    std::string detail;
    const auto r = savesync::start(path, settings::get().saveSyncFolder, detail);
    cardSyncSay(r, detail);
}
bool cardSyncPending() {
    const MemCard& m = s_card[0];
    return cardSyncOn() && m.present && !m.detached && !s_devFiles && m.generation != s_syncSent &&
           m.dirtyLo >= m.dirtyHi;
}
// (the file itself: the image in memory may hold a stamp the file does not, cardRestampTts)
std::vector<u8> cardSyncImage(const MemCard& m) {
    std::vector<u8> image(m.data.size());
    FILE* f = fopen(m.path.c_str(), "rb");
    if (!f || fread(image.data(), 1, image.size(), f) != image.size()) image.clear();
    if (f) fclose(f);
    return image;
}
void cardSyncSend() {
    const MemCard& m = s_card[0];
    std::string detail;
    const auto r = savesync::send(m.path, cardSyncImage(m), settings::get().saveSyncFolder, detail);
    s_syncSent = m.generation;
    cardSyncSay(r, detail);
}
void cardSyncTick() {
    const MemCard& m = s_card[0];
    if (m.generation != s_syncSeen) s_syncSeen = m.generation, s_syncStill = 0;
    else if (s_syncStill < kSyncIdle) ++s_syncStill;
    if (s_syncStill < kSyncIdle || s_syncBusy.load() || !cardSyncPending()) return;
    if (s_syncThread.joinable()) s_syncThread.join();
    s_syncBusy.store(true);
    s_syncSent = m.generation;
    s_syncThread = std::thread([path = m.path, image = cardSyncImage(m), folder = settings::get().saveSyncFolder] {
        std::string detail;
        const auto r = savesync::send(path, image, folder, detail);
        cardSyncSay(r, detail);
        s_syncBusy.store(false);
    });
}
void cardSyncEnd() {
    if (s_syncThread.joinable()) s_syncThread.join();
    if (cardSyncPending()) cardSyncSend();
}

// A new card is made formatted and empty, as Dolphin makes its new cards: a fresh
// installation's first start found an erased card, which the game calls corrupted ("needs to be formatted").
// The SDK's layout (CARDFormat): the header (serial: a flash ID scrambled by the format time - cardSyncSram
// takes it back -, the size, the encoding), two empty directories and two
// block allocation tables, each with the card's checksum pair (16-bit sums of the words, and of their inverses).
void cardChecksum(const u8* p, u32 bytes, u16& a, u16& b) {
    a = b = 0;
    for (u32 i = 0; i + 1 < bytes; i += 2) {
        u16 raw;
        std::memcpy(&raw, p + i, sizeof raw);
        const u16 w = std::endian::native == std::endian::little ? __builtin_bswap16(raw) : raw;
        a = u16(a + w);
        b = u16(b + u16(~w));
    }
    if (a == 0xFFFF) a = 0;
    if (b == 0xFFFF) b = 0;
}
void cardPut16(u8* p, u16 v) { p[0] = u8(v >> 8), p[1] = u8(v); }
void cardFormatBlank(std::vector<u8>& d, u32 mbit) {
    constexpr u32 kBlock = 0x2000;
    std::fill(d.begin(), d.end(), u8(0xFF));
    u8* h = d.data();
    memset(h, 0, 0x200);
    const u64 t = u64(std::time(nullptr)) * 40500000ull;  // (the format time, in the console's ticks; any will do)
    s64 rnd = s64(t);
    for (int i = 0; i < 12; i++) {  // (a flash ID of zeros, scrambled)
        rnd = s64(u64(rnd) * 1103515245u + 12345u) >> 16;
        h[i] = u8(rnd);
        rnd = (s64(u64(rnd) * 1103515245u + 12345u) >> 16) & 0x7FFF;
    }
    for (int i = 0; i < 8; i++) h[12 + i] = u8(t >> (56 - 8 * i));
    cardPut16(h + 0x20, 0);  // device: formatted in slot A
    cardPut16(h + 0x22, u16(mbit));  // size in megabits
    // the encoding the game's OSGetFontEncode works out: SJIS only on a Japanese console (VISEL bit 1); ours
    // answers VISEL 0 on every disc, so ANSI - an SJIS card made the Japanese disc call it corrupted
    cardPut16(h + 0x24, 0);
    memset(h + 0x26, 0xFF, 0x1FC - 0x26);
    u16 a, b;
    cardChecksum(h, 0x1FC, a, b);
    cardPut16(h + 0x1FC, a);
    cardPut16(h + 0x1FE, b);
    for (int k = 0; k < 2; k++) {  // the directories (blocks 1, 2): no files
        u8* dir = d.data() + (1 + k) * kBlock;
        cardPut16(dir + 0x1FFA, u16(k));  // (update counter)
        cardChecksum(dir, 0x1FFC, a, b);
        cardPut16(dir + 0x1FFC, a);
        cardPut16(dir + 0x1FFE, b);
    }
    const u32 blocks = u32(d.size() / kBlock);
    for (int k = 0; k < 2; k++) {  // the allocation tables (blocks 3, 4): every block after the first five free
        u8* bat = d.data() + (3 + k) * kBlock;
        memset(bat, 0, kBlock);
        cardPut16(bat + 4, u16(k));  // update counter
        cardPut16(bat + 6, u16(blocks - 5));  // free blocks
        cardPut16(bat + 8, 4);  // last allocated
        cardChecksum(bat + 4, 0x1FFC, a, b);
        cardPut16(bat, a);
        cardPut16(bat + 2, b);
    }
}

// A Twin Snakes save carries codec.dat's first word as a
// stamp (USA 0x7F313B20; outside its CRC) and the game refuses one with another stamp. Saves the region's game wrote
// while the PT-BR codec (Europe's stamp) was in use, or another region's stamp: given this region's, in memory, on
// load (they are this region's layout; another region's card is converted first).
// MGSTT_CARD_RESTAMP=0: as they are.
void cardRestampTts(std::vector<u8>& d) {
    if (envFlag("MGSTT_CARD_RESTAMP") == false && rt::envGet("MGSTT_CARD_RESTAMP")) return;
#if defined(MGSTT_REGION_PAL)
    constexpr u32 kStamp = 0x402291D9, kMain = 0x1B68;
    constexpr char kCode = 'P';
#elif defined(MGSTT_REGION_JAPAN)
    constexpr u32 kStamp = 0x4021AA44, kMain = 0x1B68;
    constexpr char kCode = 'J';
#else
    constexpr u32 kStamp = 0x401C5CC3, kMain = 0x1B64;
    constexpr char kCode = 'E';
#endif
    constexpr u32 kKnown[] = {0x402291D9, 0x401C5CC3, 0x4021AA44};
    constexpr u32 B = 0x2000;
    if (d.size() < 5 * B) return;
    int fixed = 0;
    for (int blk = 1; blk <= 2; blk++)
        for (u32 i = 0; i < 127; i++) {
            const u8* e = d.data() + blk * B + i * 0x40;
            if (memcmp(e, "GGS", 3) || e[3] != kCode || memcmp(e + 4, "A4", 2)) continue;
            const u32 first = u32(e[0x36]) << 8 | e[0x37], n = u32(e[0x38]) << 8 | e[0x39];
            if (n < 3 || u64(first + n) * B > d.size()) continue;
            u8* f = d.data() + u64(first) * B;
            const u32 mark = 0x2020 + kMain;
            if (f[mark] != 0xAA || f[mark + 8] != 0x55) continue;
            const u32 st = u32(f[mark + 4]) << 24 | u32(f[mark + 5]) << 16 | u32(f[mark + 6]) << 8 | f[mark + 7];
            if (st == kStamp || std::find(std::begin(kKnown), std::end(kKnown), st) == std::end(kKnown)) continue;
            f[mark + 4] = u8(kStamp >> 24), f[mark + 5] = u8(kStamp >> 16), f[mark + 6] = u8(kStamp >> 8),
                     f[mark + 7] = u8(kStamp);
            fixed++;
        }
    if (fixed)
        logf("card", "%d saves with another stamp (codec.dat of another language or region) given this region's",
             fixed);
}

void cardInit(int slot, const std::string& path) {
    MemCard& m = s_card[slot];
    m = MemCard{};
    m.path = path;
    // An image of another standard size (Dolphin's and Nintendont's cards are usually 251 or 2043
    // blocks) is that card: the card ID reports its size, as CARDMount checks it against the
    // header's (a 2 MiB card read as 4 Mbit was "corrupted data, needs to be formatted").
    FILE* f = fopen(path.c_str(), "rb");
    if (f && fseek(f, 0, SEEK_END) == 0) {
        const long bytes = ftell(f);
        for (u32 mbit = 4; mbit <= 128; mbit *= 2)
            if (bytes == long(mbit) * 1024 * 1024 / 8) m.id = mbit;  // (latency and sector size bits 0)
        if (bytes != long(m.id & 0xFC) * 1024 * 1024 / 8)
            logf("card", "slot %c: %s has %ld bytes, no memory card size: read as a 4 Mbit (59-block) card", 'A' + slot,
                 path.c_str(), bytes);
        fseek(f, 0, SEEK_SET);
    }
    if (!f) m.id = 16;  // a new card: 16 Mbit (251 blocks), Dolphin's own size
    const u32 size = (m.id & 0xFC) * 1024 * 1024 / 8;
    m.data.assign(size, 0xFF);  // erased flash
    if (f) {
        fread(m.data.data(), 1, size, f);
        fclose(f);
        logf("card", "slot %c: %s (%u Mbit, %u blocks)", 'A' + slot, path.c_str(), m.id & 0xFC, size / 0x2000 - 5);
        cardRestampTts(m.data);
    } else if (FILE* f2 = fopen(path.c_str(), "wb")) {
        cardFormatBlank(m.data, m.id & 0xFC);  // formatted and empty (MGSTT_CARD_UNFORMATTED=1: erased)
        if (envFlag("MGSTT_CARD_UNFORMATTED")) std::fill(m.data.begin(), m.data.end(), u8(0xFF));
        fwrite(m.data.data(), 1, size, f2);
        fclose(f2);
        logf("card", "slot %c: new card %s (%u Mbit, %s)", 'A' + slot, path.c_str(), m.id & 0xFC,
             envFlag("MGSTT_CARD_UNFORMATTED") ? "unformatted" : "formatted, empty");
    } else {
        logf("card", "slot %c: cannot create %s; no card", 'A' + slot, path.c_str());
        return;
    }
    m.present = true;
    m.file = fopen(path.c_str(), "r+b");
    static const bool atExit = [] { return std::atexit(cardFlushAll) == 0; }();
    (void)atExit;
}

void cardDevTick() {
    if (s_devFiles && !s_card[0].pos && (gameInPlay() || tbNow() - s_devLastSeenTb > 3 * kTbClock)) cardDevLeaveView();
}

}  // namespace

int cardDevLoadView() {
    if (!settings::get().devSaves || envFlag("MGSTT_DEV_SAVES_OFF")) return 0;
    if (s_devFiles) return s_devFiles;
    auto& m = s_card[0];
    if (!m.present || m.detached || m.pos) return 0;
    cardFlush(m);
    if (m.dirtyLo < m.dirtyHi) return 0;
    const char* base = SDL_GetBasePath();
    const std::string path = std::string(base ? base : "") + "test-saves/" MGSTT_CARD_FILE;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        logf("card", "dev saves: fixture missing");
        return 0;
    }
    std::vector<u8> fixture(16 * 1024 * 1024);
    fixture.resize(fread(fixture.data(), 1, fixture.size(), f));
    const bool validSize = feof(f);
    fclose(f);
    std::string err;
    std::vector<u8> view;
    int inserted = 0;
    if (!validSize ||
        !card::buildDevView(m.data, fixture, std::string(MGSTT_CARD_FILE).substr(0, 6), view, inserted, err)) {
        logf("card", "dev saves: exclusive view refused: %s", err.c_str());
        return 0;
    }
    cardRestampTts(view);
    s_cardPersonal = std::move(m.data);
    m.data = std::move(view);
    m.readFrom = nullptr;
    ++m.generation;
    s_devFiles = inserted;
    cardDevKeepView();
    logf("card", "dev saves: %d DEV-only entries; personal card hidden and preserved", inserted);
    return inserted;
}
void cardDevKeepView() {
    if (s_devFiles) s_devLastSeenTb = tbNow();
}
void cardDevLeaveView() {
    if (!s_devFiles) return;
    auto& m = s_card[0];
    m.data = std::move(s_cardPersonal);
    m.readFrom = nullptr;
    m.dirtyLo = ~0u;
    m.dirtyHi = 0;
    ++m.generation;
    s_devFiles = 0;
    logf("card", "dev saves: personal card restored; view discarded");
}

// the disc change (runtime.h; above, next to the DI). The menu's choice is taken on the guest's
// thread at the next retrace (onVi), where the drive's events run.
void diWantDisc(int number) { wantDisc(number); }
void diDiscChosen() { s_discChosen = true; }

// --- card images for the save importer (runtime.h) ----------------------------------------
std::string cardImagePath(int slot) {
    if (slot != 0) return {};
    const char* env = rt::envGet("MGSTT_CARD_A");
    if (env && *env) return env;
    // a data folder given (--data, the launcher's {data}): its saves folder, whatever the platform
    if (mods::dataDirGiven()) return mods::userDir() + "saves" MGSTT_SLASH MGSTT_CARD_FILE;
    // Windows: the portable user folder's (else saves\ of the working folder, as before)
    if (mods::portable()) return mods::userDir() + "saves" MGSTT_SLASH MGSTT_CARD_FILE;
    return "saves/" MGSTT_CARD_FILE;
}

bool cardCurrentImage(int slot, std::vector<u8>& out) {
    MemCard& m = s_card[slot & 1];
    if (!m.present) return false;
    cardFlush(m);
    out = (slot == 0 && s_devFiles) ? s_cardPersonal : m.data;
    return true;
}

// Called only after a fresh native row identity confirmation on the title LOAD list.
// No DEV overlay, no active EXI command, no detached image, no stale disk overwrite.
bool cardDuplicateConfirmed(const std::vector<u8>& expected, std::string& error) {
    auto& m = s_card[0];
    // Duplicating stays locked to a disposable test card until native load verification.
    if (!envFlag("MGSTT_BACKGROUND") || !envFlag("MGSTT_TEST_CARD_DUPLICATE") || !isTestCard(m.path) || !m.present ||
        m.detached || m.pos || s_devFiles || settings::get().devSaves || !gameInTitle() || m.path.empty()) {
        error = "card not ready for duplicate";
        return false;
    }
    cardFlush(m);
    if (m.dirtyLo < m.dirtyHi) {
        error = "card flush failed";
        return false;
    }
    if (m.file) {
        fclose(m.file);
        m.file = nullptr;
    }
    std::vector<u8> after;
    std::string backup, name;
    const bool ok = card::persistConfirmedDuplicate(m.path, m.data, expected, after, backup, name, error);
    if (ok) {
        m.data.swap(after);
        m.readFrom = nullptr;
        ++m.generation;
        logf("card", "duplicate: transaction committed, new native name %s, original backup %s", name.c_str(),
             backup.c_str());
    }
    m.file = fopen(m.path.c_str(), "r+b");
    return ok;
}
bool cardDeleteConfirmed(const std::vector<u8>& expected, std::string& error) {
    auto& m = s_card[0];
    if (!m.present || m.detached || m.pos || s_devFiles || settings::get().devSaves || !gameInTitle() ||
        m.path.empty()) {
        error = "card is not ready for deletion";
        return false;
    }
    cardFlush(m);
    if (m.dirtyLo < m.dirtyHi) {
        error = "card flush failed";
        return false;
    }
    if (m.file) {
        fclose(m.file);
        m.file = nullptr;
    }
    std::vector<u8> after;
    std::string backup;
    const bool ok = card::persistConfirmedDeletion(m.path, m.data, expected, after, backup, error);
    if (ok) {
        m.data.swap(after);
        m.readFrom = nullptr;
        ++m.generation;
        logf("card", "delete: transaction committed; original backup %s", backup.c_str());
    }
    m.file = fopen(m.path.c_str(), "r+b");
    return ok;
}

// The importer wrote a new image to the file: the running game keeps the card it mounted
// (its save is already in RAM and would be written back over the import), so from now on the
// card lives in memory only. The player restarts to play with the imported save.
void cardDetach(int slot) {
    MemCard& m = s_card[slot & 1];
    m.detached = true;
    if (m.file) {
        fclose(m.file);
        m.file = nullptr;
    }
}

void cardFlushNow() {
    cardFlushAll();
    cardSyncEnd();
}
std::string cardSyncStatus() {
    std::lock_guard lock(s_syncMutex);
    return s_syncStatus;
}

// Commands the game has sent to a memory card (Skip intro logos ends its fast-forward at the
// game's first: the card check after the logos, which may ask the player something).
static u32 s_cardCommands = 0;
u32 cardCommandCount() { return s_cardCommands; }

namespace {

// A formatted card's header serial is the console's flash ID scrambled by a generator seeded
// with the format time (CARDFormat; checked by VerifyID). Recover the flash ID from it so a
// card formatted elsewhere (another console, an emulator) mounts here.
void cardSyncSram(int slot) {
    const MemCard& m = s_card[slot];
    if (!m.present || m.data.size() < 0x200) return;
    const u8* h = m.data.data();
    const u16 deviceId = u16(h[0x20] << 8 | h[0x21]);
    if (deviceId != 0) return;  // not formatted
    u64 t = 0;
    for (int i = 0; i < 8; i++) t = (t << 8) | h[12 + i];
    s64 rnd = s64(t);
    u8 flash[12];
    for (int i = 0; i < 12; i++) {
        rnd = s64(u64(rnd) * 1103515245u + 12345u) >> 16;
        flash[i] = u8(h[i] - u8(rnd));
        rnd = (s64(u64(rnd) * 1103515245u + 12345u) >> 16) & 0x7FFF;
    }
    sramSetFlashId(slot, flash);
}

void cardRaiseIrq(int ch) {
    if (!s_card[ch].irqEnabled) return;
    exi[ch].csr |= 0x002;  // EXIINT: the erase/program finished
    exiUpdateIrq();
}

void cardSelect(int ch) {
    MemCard& m = s_card[ch];
    m.pos = 0;
    m.cmd = 0;
}

// Chip select released: erase and program commands take effect now.
void cardDeselect(int ch) {
    MemCard& m = s_card[ch];
    if (!m.present || m.pos == 0) return;
    s_cardCommands++;
    static const bool log = envFlag("MGSTT_CARD_LOG");
    if (log)
        logf("card", "cmd %02X args %02X %02X %02X %02X addr %06X: %u bytes, status %02X", m.cmd, m.args[1], m.args[2],
             m.args[3], m.args[4], cardAddr(m.args), m.pos, m.status);
    const u32 size = u32(m.data.size());
    switch (m.cmd) {
    case 0xF1: {  // erase sector
        const u32 a = ((u32(m.args[1] & 0x7F) << 17) | (u32(m.args[2]) << 9)) & ~0x1FFFu & (size - 1);
        memset(&m.data[a], 0xFF, 0x2000);
        cardMarkDirty(m, a, a + 0x2000);
        cardRaiseIrq(ch);
        break;
    }
    case 0xF2:  // page program (bytes were stored as they arrived)
        cardRaiseIrq(ch);
        break;
    case 0xF4:  // erase card
        std::fill(m.data.begin(), m.data.end(), u8(0xFF));
        cardMarkDirty(m, 0, size);
        cardRaiseIrq(ch);
        break;
    default: break;
    }
    m.pos = 0;
}

// The card screen's language: the European disc's saves each keep
// the language they were written in (+0xE0 of the save's 0x1B68-byte main block, big-endian: 1 English, 2 French,
// 3 German, 4 Italian, 5 Spanish - PT-BR's), and the load list shows each save's mission log in its own: a card of
// English saves read English in PT-BR. The game reads the card from a copy in which every valid save carries the
// language chosen, re-encoded and with its CRC redone as the game's own codec does (mgso_pal.rel FUN_80423614,
// FUN_80423528, FUN_80423c98). The card file, and what the game writes, are never changed: a save keeps the
// language it was written in. Rebuilt when the card was written or the language changed. MGSTT_NO_CARD_LANG=1: off.
#if defined(MGSTT_REGION_PAL)
namespace cardlang {
constexpr u32 kBlock = 0x2000, kMainAt = 0x2020, kMainLen = 0x1B68, kVarsLen = 0x1C00, kMark = kMainAt + kMainLen,
              kLangAt = 0xE0;
u16 rd16(const u8* p) { return u16((p[0] << 8) | p[1]); }
u32 rd32b(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]; }
void wr32b(u8* p, u32 v) { p[0] = u8(v >> 24), p[1] = u8(v >> 16), p[2] = u8(v >> 8), p[3] = u8(v); }
u32 step(u32 s) {  // the save codec's LFSR
    static const unsigned taps[] = {0, 1, 3, 4, 6, 7, 9, 10, 11, 15, 21, 22, 31, 25};
    u32 bit = 0;
    for (unsigned t : taps) bit ^= (s >> t) & 1u;
    return (s << 1) | bit;
}
u32 decode(const u8* in, u8* out, u32 n, u32 seed) {  // byte = encoded - previous encoded - LFSR
    u8 prev = 0;
    for (u32 i = 0; i < n; i++) {
        seed = step(seed);
        out[i] = u8(in[i] - prev - u8(seed));
        prev = in[i];
    }
    return seed;
}
void encode(const u8* in, u8* out, u32 n, u32 seed) {
    u8 prev = 0;
    for (u32 i = 0; i < n; i++) {
        seed = step(seed);
        prev = u8(in[i] + prev + u8(seed));
        out[i] = prev;
    }
}
u32 crc(const u8* p, u32 n) {  // CRC-32 over sign-extended bytes
    u32 s = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++) {
        s ^= u32(s32(s8(p[i])));
        for (int k = 0; k < 8; k++) s = (s >> 1) ^ ((s & 1u) ? 0xEDB88320u : 0u);
    }
    return ~s;
}
bool dirOk(const u8* d) {
    u16 a = 0, b = 0;
    for (u32 i = 0; i + 1 < 0x1FFC; i += 2) {
        const u16 w = rd16(d + i);
        a = u16(a + w), b = u16(b + u16(~w));
    }
    if (a == 0xFFFF) a = 0;
    if (b == 0xFFFF) b = 0;
    return rd16(d + 0x1FFC) == a && rd16(d + 0x1FFE) == b;
}
// how many saves were changed; seen: valid saves, bad: save files that did not check out
u32 patch(const std::vector<u8>& img, std::vector<u8>& out, u32 want, u32& seen, u32& bad) {
    static u8 m[kMainLen], v[kVarsLen];
    static const u8 build[4] = {0x40, 0x22, 0x91, 0xD9};  // (the European build's mark)
    seen = bad = 0;
    out = img;
    const u32 total = u32(img.size()) / kBlock;
    if (want < 1 || want > 7 || total < 5) return 0;
    const u8 *d0 = img.data() + kBlock, *d1 = img.data() + 2 * kBlock;
    const bool ok0 = dirOk(d0), ok1 = dirOk(d1);
    const u8* dir = ok0 && ok1 ? (s16(u16(rd16(d0 + 0x1FFA) - rd16(d1 + 0x1FFA))) < 0 ? d1 : d0)
                    : ok0      ? d0
                    : ok1      ? d1
                               : nullptr;
    if (!dir) return 0;
    u32 changed = 0;
    for (u32 i = 0; i < 127; i++) {
        const u8* e = dir + i * 0x40;
        const u32 first = rd16(e + 0x36), n = rd16(e + 0x38);
        if (memcmp(e, "GGSPA4", 6) || n != 3 || first < 5 || first + n > total) continue;
        const u8* f = img.data() + size_t(first) * kBlock;
        if (f[kMark] != 0xAA || f[kMark + 8] != 0x55 || memcmp(f + kMark + 4, build, 4)) {
            bad++;
            continue;
        }
        const u32 seed = rd32b(f + kMark + 9);
        const u32 state = decode(f + kMainAt, m, kMainLen, seed);
        decode(f + kMark + 17, v, kVarsLen, state);
        const u32 varsCrc = crc(v, kVarsLen);
        if ((crc(m, kMainLen) ^ varsCrc) != rd32b(f + kMark + 13)) {
            bad++;
            continue;
        }
        seen++;
        const u32 lang = rd16(m + kLangAt);
        if (lang < 1 || lang > 7 || lang == want) continue;
        m[kLangAt] = 0;
        m[kLangAt + 1] = u8(want);
        // (the LFSR does not depend on the data: the variables block keeps its encoding)
        encode(m, out.data() + size_t(first) * kBlock + kMainAt, kMainLen, seed);
        wr32b(out.data() + size_t(first) * kBlock + kMark + 13, crc(m, kMainLen) ^ varsCrc);
        changed++;
    }
    return changed;
}
}  // namespace cardlang
#endif

// the bytes a read array command reads from: the image, or its copy with the saves in the language chosen
const u8* cardLangView(int ch) {
    MemCard& m = s_card[ch];
#if defined(MGSTT_REGION_PAL)
    static const bool off = envFlag("MGSTT_NO_CARD_LANG");
    static std::vector<u8> view[2];
    static u64 gen[2] = {~0ull, ~0ull};
    static u32 lang[2] = {~0u, ~0u};
    static bool use[2] = {false, false};
    if (off) return m.data.data();
    const std::string l = settings::languageNow();
    const u32 want = l == "fr" ? 2 : l == "de" ? 3 : l == "it" ? 4 : (l == "es" || l == "pt-br") ? 5 : 1;
    if (want != lang[ch] || m.generation != gen[ch] || view[ch].size() != m.data.size()) {
        u32 seen = 0, bad = 0;
        const u32 changed = cardlang::patch(m.data, view[ch], want, seen, bad);
        use[ch] = changed != 0;
        if (want != lang[ch] || changed)
            logf(
                "card",
                "slot %c read in language %u: %u saves, %u shown in it instead of their own, %u unreadable left as they are",
                'A' + ch, want, seen, changed, bad);
        lang[ch] = want;
        gen[ch] = m.generation;
    }
    return use[ch] ? view[ch].data() : m.data.data();
#else
    return m.data.data();
#endif
}

u8 cardByte(int ch, u8 in) {
    MemCard& m = s_card[ch];
    const u32 p = m.pos++;
    const u32 size = u32(m.data.size());
    if (p == 0) {
        m.cmd = in;
        if (in == 0x89) m.status &= ~0x18u;  // clear status: program/erase error bits
        static bool seen[256];
        if (!seen[in] && in != 0x00 && in != 0x52 && in != 0x83 && in != 0x89 && in != 0x81 && in != 0xF1 &&
            in != 0xF2 && in != 0xF4) {
            seen[in] = true;
            logf("card", "unhandled command %02X", in);
        }
        return 0xFF;
    }
    switch (m.cmd) {
    case 0x00:  // ID (EXIGetID: 2 command bytes, then the 32-bit id)
        return p >= 2 && p < 6 ? u8(m.id >> (8 * (5 - p))) : 0;
    case 0x83:  // read status
        return p >= 2 ? m.status : 0;
    case 0x81:  // interrupt enable
        if (p == 1) m.irqEnabled = in & 1;
        return 0;
    case 0x52:  // read array: address, latency bytes, data
        if (p <= 4) {
            m.args[p] = in;
            if (p == 4) m.addr = cardAddr(m.args), m.readFrom = cardLangView(ch);
            return 0;
        }
        if (p < 5 + kCardLatency) return 0;
        return (m.readFrom ? m.readFrom : m.data.data())[(m.addr++) & (size - 1)];
    case 0xF2:  // page program: address, then up to 128 bytes within the page
        if (p <= 4) {
            m.args[p] = in;
            if (p == 4) m.addr = cardAddr(m.args);
            return 0;
        } else {
            const u32 a = m.addr & (size - 1);
            m.data[a] = in;
            cardMarkDirty(m, a, a + 1);
            m.addr = (m.addr & ~0x7Fu) | ((m.addr + 1) & 0x7F);
            return 0;
        }
    case 0xF1:  // erase sector: 2 address bytes
    case 0xF4:  // erase card
        if (p < 5) m.args[p] = in;
        return 0;
    default: return 0;
    }
}

int exiDevice(int ch) {
    const u32 cs = (exi[ch].csr >> 7) & 7;
    if (!cs) return -1;
    if (ch == 0 && (cs & 2)) return 1;  // IPL/RTC/SRAM
    if (ch < 2 && (cs & 1) && s_card[ch].present) return 2;  // memory card
    return 0;  // absent
}

void exiTransfer(int ch) {
    ExiChan& c = exi[ch];
    const int dev = exiDevice(ch);
    const bool dma = c.cr & 2;
    const u32 rw = (c.cr >> 2) & 3;  // 0 read, 1 write, 2 read/write
    if (dev == 1) {
        if (dma) {
            u8* p = physPtr(c.mar, c.len);
            if (p) {
                for (u32 i = 0; i < c.len; i++) {
                    if (rw == 0) p[i] = iplReadByte();
                    else iplWriteByte(p[i]);
                }
            }
        } else {
            const u32 n = ((c.cr >> 4) & 3) + 1;
            if (!s_ipl.haveCmd && rw == 1) {
                s_ipl.cmd = c.data;
                s_ipl.haveCmd = true;
                s_ipl.pos = 0;
            } else if (rw == 1) {
                for (u32 i = 0; i < n; i++) iplWriteByte(u8(c.data >> (24 - 8 * i)));
            } else {
                u32 v = 0;
                for (u32 i = 0; i < n; i++) v |= u32(iplReadByte()) << (24 - 8 * i);
                c.data = v;
            }
        }
    } else if (dev == 2) {  // memory card: one byte stream per chip select
        if (dma) {
            if (u8* p = physPtr(c.mar, c.len)) {
                for (u32 i = 0; i < c.len; i++) {
                    if (rw == 0) p[i] = cardByte(ch, 0);
                    else cardByte(ch, p[i]);
                }
            }
        } else {
            const u32 n = ((c.cr >> 4) & 3) + 1;
            u32 v = 0;
            for (u32 i = 0; i < n; i++) {
                const u8 out = cardByte(ch, rw == 0 ? 0 : u8(c.data >> (24 - 8 * i)));
                v |= u32(out) << (24 - 8 * i);
            }
            if (rw != 1) c.data = v;
        }
    } else if (!dma && rw != 1) {
        c.data = dev < 0 ? 0 : 0xFFFFFFFF;
    }
    c.cr &= ~1u;
    c.csr |= 0x008;  // TCINT
    exiUpdateIrq();
}

u32 exiRead(u32 off) {
    const int ch = int(off / 0x14);
    if (ch > 2) return 0;
    ExiChan& c = exi[ch];
    switch (off % 0x14) {
    case 0x00: {
        u32 v = c.csr;
        v &= ~0x1000u;
        if (ch < 2 && s_card[ch].present) v |= 0x1000u;  // EXT: a memory card is inserted
        return v;
    }
    case 0x04: return c.mar;
    case 0x08: return c.len;
    case 0x0C: return c.cr;
    default: return c.data;
    }
}
void exiWrite(u32 off, u32 v) {
    const int ch = int(off / 0x14);
    if (ch > 2) return;
    ExiChan& c = exi[ch];
    switch (off % 0x14) {
    case 0x00: {
        const u32 oldCs = (c.csr >> 7) & 7;
        const u32 ack = v & (0x002 | 0x008 | 0x800);
        c.csr = (c.csr & (0x002 | 0x008 | 0x800)) | (v & ~(0x002u | 0x008u | 0x800u));
        c.csr &= ~ack;
        const u32 newCs = (c.csr >> 7) & 7;
        if (ch == 0 && (newCs & 2) && !(oldCs & 2)) s_ipl.haveCmd = false;  // IPL selected: new command
        if (ch < 2 && (newCs & 1) && !(oldCs & 1)) cardSelect(ch);
        if (ch < 2 && (oldCs & 1) && !(newCs & 1)) cardDeselect(ch);
        exiUpdateIrq();
        break;
    }
    case 0x04: c.mar = v & 0x03FFFFE0; break;
    case 0x08: c.len = v & 0x03FFFFE0; break;
    case 0x0C:
        c.cr = v;
        if (v & 1) exiTransfer(ch);
        break;
    default: c.data = v; break;
    }
}

// =======================================================================================
// AI + DSP + ARAM
// =======================================================================================
u32 ai[4] = {};
u16 dsp[0x20] = {};  // 16-bit registers 0x00..0x3E
std::vector<u8> s_aram(16 * 1024 * 1024);
u32 s_mailToDsp = 0;
bool s_mailToDspFull = false;
std::vector<u32> s_mailsFromDsp;  // queued DSP->CPU mails
u32 s_mailOut = 0;
bool s_mailOutValid = false;
enum class DspState { Reset, Rom, BootParams, Ucode } s_dspState = DspState::Reset;
u32 s_bootParams[16] = {};
int s_bootParamIdx = -1;
struct {
    bool on = false;
    u32 addr = 0, blocks = 0;
} s_aiDma;

constexpr u16 CSR_RES = 1 << 0, CSR_PIINT = 1 << 1, CSR_HALT = 1 << 2, CSR_AIDINT = 1 << 3, CSR_AIDMSK = 1 << 4,
              CSR_ARINT = 1 << 5, CSR_ARMSK = 1 << 6, CSR_DSPINT = 1 << 7, CSR_DSPMSK = 1 << 8, CSR_DMABUSY = 1 << 9,
              CSR_RESETINIT = 1 << 11;
u16& dspCsr() { return dsp[0x0A / 2]; }

void dspUpdateIrq() {
    const u16 c = dspCsr();
    const bool on = ((c & CSR_AIDINT) && (c & CSR_AIDMSK)) || ((c & CSR_ARINT) && (c & CSR_ARMSK)) ||
                    ((c & CSR_DSPINT) && (c & CSR_DSPMSK));
    piSetIrq(PI_DSP, on);
}

void dspPostMail(u32 m, bool irq) {
    if (!s_mailOutValid) {
        s_mailOut = m;
        s_mailOutValid = true;
    } else {
        s_mailsFromDsp.push_back(m);
    }
    if (irq) {
        dspCsr() |= CSR_DSPINT;
        dspUpdateIrq();
    }
}

void dspMailFromCpu(u32 m) {
    if (static const bool dspLog = envFlag("MGSTT_DSP_LOG"); dspLog)
        logf("dsp", "CPU->DSP mail %08X (state %d)", m, int(s_dspState));
    switch (s_dspState) {
    case DspState::Rom:
    case DspState::BootParams:
        // ROM bootloader: pairs of (0x80F3xxxx command, value)
        if (s_bootParamIdx < 0) {
            if ((m >> 16) == 0x80F3) {
                s_bootParamIdx = int(m & 0xF) + 4 * int((m >> 12) & 3);
                s_bootParams[15] = m;
            }
        } else {
            const u32 cmd = s_bootParams[15];
            s_bootParamIdx = -1;
            if (cmd == 0x80F3A001) s_bootParams[0] = m;  // IRAM mmem address
            else if (cmd == 0x80F3C002) s_bootParams[1] = m;  // IRAM DSP address
            else if (cmd == 0x80F3A002) s_bootParams[2] = m;  // IRAM length
            else if (cmd == 0x80F3B002) s_bootParams[3] = m;  // DRAM length
            else if (cmd == 0x80F3D001) {  // start vector: ucode runs
                s_bootParams[4] = m;
                s_dspState = DspState::Ucode;
                logf("dsp", "ucode boot: iram mmem=%08X len=%X dsp=%04X, start %04X", s_bootParams[0], s_bootParams[2],
                     s_bootParams[1], m);
                dspPostMail(0xDCD10000, true);  // task framework: DSP_INIT
            }
        }
        break;
    case DspState::Ucode: {  // the AX ucode (ax_dsp.cpp) or the MusyX one (musyx_dsp.cpp)
        u32 reply = 0;
        if (axDspActive() ? axDspMail(m, reply) : musyxDspMail(m, reply)) dspPostMail(reply, true);
        break;
    }
    default: break;
    }
}

void dspReset() {
    s_dspState = DspState::Reset;
    s_mailsFromDsp.clear();
    s_mailOutValid = false;
    s_mailToDspFull = false;
    s_bootParamIdx = -1;
}

u64 s_aramDoneTb = 0;  // when the ARAM DMA in progress completes

void onAram() {
    s_aramDoneTb = 0;
    dspCsr() &= ~CSR_DMABUSY;
    dspCsr() |= CSR_ARINT;
    dspUpdateIrq();
}

void aramDma() {
    const u32 mm = ((u32(dsp[0x20 / 2]) << 16) | dsp[0x22 / 2]) & 0x03FFFFE0;
    const u32 ar = ((u32(dsp[0x24 / 2]) << 16) | dsp[0x26 / 2]) & 0x03FFFFE0;
    const u32 cntH = dsp[0x28 / 2];
    const u32 cnt = ((cntH & 0x7FFF) << 16 | dsp[0x2A / 2]) & 0x03FFFFE0;
    const bool toMram = cntH & 0x8000;
    u8* m = physPtr(mm, cnt);
    if (!m) fatal("ARAM DMA with bad main memory address %08X len %X", mm, cnt);
    for (u32 i = 0; i < cnt; i++) {
        u8& a = s_aram[(ar + i) & 0x00FFFFFF];
        if (toMram) m[i] = a;
        else a = m[i];
    }
    if (cnt) {  // the separate volumes' marks go with the data
        for (u32 i = 0; i < cnt; i += 256) {
            const u32 r = ((mm & 0x01FFFFFF) + i) >> 8, q = ((ar + i) & 0x00FFFFFF) >> 8;
            if (toMram) s_ramAudioKind[r & 0x1FFFF] = s_aramAudioKind[q];
            else s_aramAudioKind[q] = s_ramAudioKind[r & 0x1FFFF];
        }
    }
    if (toMram) watchHost(mm, cnt, "ARAM DMA");
    if (static const bool aramLog = envFlag("MGSTT_ARAM_LOG"); aramLog)
        logf("aram", "%s mram %08X aram %08X len %X", toMram ? "A->M" : "M->A", mm, ar, cnt);
    // The game's pager busy-waits on this flag for every 4 KiB page it brings in (the intro
    // pages a lot): model a fast ARAM (2 GiB/s, ~3 us a page) and let a status read complete a
    // due transfer at once (dspRead) instead of after the timer thread's wake-up and a safepoint.
    dspCsr() |= CSR_DMABUSY;
    s_aramDoneTb = tbNow() + 50 + u64(cnt) * kTbClock / (2048ull * 1024 * 1024);
    schedule(EV_ARAM, s_aramDoneTb);
}

u64 s_aiDue = 0;  // when the AI DMA block playing now ends

// MusyX's AI interrupt state (hw_dolphin.c; small data), identified in salCallback (AIInitDMA,
// OSGetTick -> salLastTick, then these flags): salLogicIsWaiting (the interrupt came before the
// DSP finished: the mix waits for the DSP's resume) and salLogicActive (its callback is mixing
// the block two ahead and running the synth for the next frame, interrupts enabled). An AI
// interrupt taken while either is set loses that frame's mix. salAIBufferBase (four 0x280-byte
// blocks) precedes them: salLogicIsWaiting +8, salLogicActive +12. The word's address is
// salAIBufferBase in symbols.txt; without it (games on the SDK's AX library, like this one)
// boundaries never wait.
u32 salAIBufferBase() {
    static const u32 a = gameSym("salAIBufferBase") & 0x01FFFFFFu;
    return a;
}
u32 rdPhys32(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]; }
// the DMA plays MusyX's buffers (else nothing waits: boot, other AI users)
bool musyxPlaying() {
    if (!salAIBufferBase()) return false;
    const u8* p = physPtr(salAIBufferBase(), 4);
    const u32 base = p ? rdPhys32(p) & 0x03FFFFE0 : 0;
    return base && s_aiDma.addr >= base && s_aiDma.addr < base + 4 * 0x280;
}
bool musyxFrameBusy() {
    if (!salAIBufferBase()) return false;
    const u8* p = physPtr(salAIBufferBase() + 8, 8);
    return p && (rdPhys32(p) == 1 || rdPhys32(p + 4) == 1);
}

void onAi() {
    if (!s_aiDma.on) return;
    // The game hands the DMA its next buffer from the AI interrupt, and MusyX mixes a block two
    // ahead from the same handler. We take interrupts at the guest thread's safepoints: after a
    // boundary a few ms late (the guest held up on the host) the catch-up boundaries came back
    // to back. Before the handler ran, the block just played was latched again (5 ms repeated);
    // while MusyX's callback still ran, its next interrupt skipped a mix (a stale block two
    // later): clicks either way. Hardware's boundaries are 5 ms apart and the game always keeps
    // up, so a boundary now waits until the handler gave the DMA its next buffer (AIInitDMA:
    // the address registers moved on; the AIDINT acknowledgement comes before that) and MusyX
    // is done with that frame, looking again every 0.5 ms, at most kAiWaitMax: the catch-up
    // runs as fast as the game handles it and the host's audio cushion covers the delay.
    // Not while a cinematic is skipped: silent, and the audio clock must keep the game's pace.
    const u64 now = tbNow();
    constexpr u64 kAiWaitMax = kTbClock / 50;  // 20 ms
    // The same for the SDK's AX library (The Twin Snakes): its AI interrupt builds the next
    // command list and gives the DMA the other output buffer (AXOutNewFrame -> AIInitDMA). Taken
    // late (the guest thread busy with a heavy frame: underwater at the dock), the boundary
    // replayed the block just played - a step at every such 5 ms seam, clicking.
    // (A scene of the DEMO THEATER at x2 or x4 is heard too: its boundaries wait as well, looking again sooner.)
    if (!s_audioMute && (dspCsr() & CSR_AIDMSK) && s_aiDue && now - s_aiDue < kAiWaitMax &&
        (musyxPlaying() || axDspActive())) {
        const u32 next = ((u32(dsp[0x30 / 2]) << 16) | dsp[0x32 / 2]) & 0x03FFFFE0;
        if ((dspCsr() & CSR_AIDINT) || next == s_aiDma.addr || musyxFrameBusy()) {
            schedule(EV_AI, now + u64(double(kTbClock) / (2000.0 * s_audioSpeed)));
            return;
        }
    }
    static const bool aiLog = envFlag("MGSTT_AI_LOG");  // MGSTT_AI_LOG=1: late or repeated blocks
    if (aiLog) {
        const u32 next = ((u32(dsp[0x30 / 2]) << 16) | dsp[0x32 / 2]) & 0x03FFFFE0;
        const bool pending = dspCsr() & CSR_AIDINT;
        const double late = s_aiDue ? double(now - s_aiDue) * 1000.0 / kTbClock : 0.0;
        if ((pending || next == s_aiDma.addr || late > 2.0) && s_audioSpeed == 1.0)
            logf("ai", "boundary %.2f ms late: interrupt %s, next %08X%s", late, pending ? "NOT handled" : "handled",
                 next, next == s_aiDma.addr ? " = the block just played" : "");
    }
    // the block just finished: latch the next one from the registers and interrupt
    s_aiDma.addr = ((u32(dsp[0x30 / 2]) << 16) | dsp[0x32 / 2]) & 0x03FFFFE0;
    s_aiDma.blocks = dsp[0x36 / 2] & 0x7FFF;
    aiTraceEvent('B', s_aiDma.addr);
    dspCsr() |= CSR_AIDINT;
    dspUpdateIrq();
    const u64 samples = u64(s_aiDma.blocks ? s_aiDma.blocks : 1) * 32 / 4;
    const u32 rate = (ai[0] & 0x40) ? 32000 : 48000;
    // the latched block plays now: hand it to the host
    if (!s_audioMute)
        if (const u8* p = physPtr(s_aiDma.addr, u32(samples) * 4)) audio::push(p, u32(samples), rate);
    // Next block from when this one was due, not from now: a late interrupt (the guest was
    // busy) must not slow the audio clock down. Resynchronise only after a long stall.
    // Skipping shortens the blocks: MusyX (synthesis, sequencer, streams) keeps pace.
    u64& due = s_aiDue;
    const u64 period = u64(double(samples) * double(kTbClock) / (double(rate) * s_audioSpeed));
    // (At x2 and x4 four blocks are 10 and 5 ms, a heavy picture's time: the clock began again at each, and the scene,
    // which follows it, ran at x1.8 and x3.5. A stall is 40 ms there.)
    const u64 stall = s_audioSpeed > 1.0 && !s_audioMute ? std::max<u64>(4 * period, kTbClock / 25) : 4 * period;
    due = (due && now - due < stall) ? due + period : now + period;
    schedule(EV_AI, due);
}

u16 dspRead(u32 off) {
    if (off == 0x0A && s_aramDoneTb && tbNow() >= s_aramDoneTb) {  // CSR: a polled ARAM DMA is done
        unschedule(EV_ARAM);
        onAram();
    }
    switch (off) {
    // bit 15 of the high half is the mailbox's "full" flag, not part of the mail
    case 0x00: return u16(((s_mailToDsp >> 16) & 0x7FFF) | (s_mailToDspFull ? 0x8000 : 0));
    case 0x02: return u16(s_mailToDsp);
    case 0x04: return u16(((s_mailOut >> 16) & 0x7FFF) | (s_mailOutValid ? 0x8000 : 0));
    case 0x06: {
        const u16 v = u16(s_mailOut);
        if (s_mailOutValid) {
            s_mailOutValid = false;
            if (!s_mailsFromDsp.empty()) {
                s_mailOut = s_mailsFromDsp.front();
                s_mailsFromDsp.erase(s_mailsFromDsp.begin());
                s_mailOutValid = true;
            }
        }
        return v;
    }
    case 0x16: return u16(dsp[0x16 / 2] | 1);  // ARAM mode: initialized
    case 0x3A: return u16(s_aiDma.on ? s_aiDma.blocks : 0);
    default: return dsp[(off & 0x3F) / 2];
    }
}

void dspWrite(u32 off, u16 v) {
    switch (off) {
    case 0x00: s_mailToDsp = (s_mailToDsp & 0xFFFF) | (u32(v & 0x7FFF) << 16) | (u32(v & 0x8000) << 16); return;
    case 0x02:
        s_mailToDsp = (s_mailToDsp & 0xFFFF0000u) | v;
        s_mailToDspFull = false;  // the DSP takes it at once
        dspMailFromCpu(s_mailToDsp);
        return;
    case 0x0A: {
        u16& c = dspCsr();
        const u16 old = c;
        const u16 ack = v & (CSR_AIDINT | CSR_ARINT | CSR_DSPINT);
        c = u16((c & (CSR_AIDINT | CSR_ARINT | CSR_DSPINT | CSR_DMABUSY)) |
                (v & ~(CSR_AIDINT | CSR_ARINT | CSR_DSPINT | CSR_DMABUSY | CSR_RES)));
        c &= u16(~ack);
        if (ack & CSR_AIDINT) aiTraceEvent('A', 0);
        if (ack & CSR_DSPINT) aiTraceEvent('D', 0);
        if (v & CSR_RES) dspReset();
        // released from halt after a reset: the ROM boots and says hello
        if ((old & CSR_HALT) && !(c & CSR_HALT) && s_dspState == DspState::Reset) {
            s_dspState = DspState::Rom;
            dspPostMail(0x8071FEED, false);
        }
        if (v & CSR_PIINT) {
            if (static const bool dspLog = envFlag("MGSTT_DSP_LOG"); dspLog) logf("dsp", "CPU interrupts DSP");
        }
        dspUpdateIrq();
        return;
    }
    case 0x2A:
        dsp[0x2A / 2] = v;
        aramDma();
        return;
    case 0x36: {
        const bool was = s_aiDma.on;
        dsp[0x36 / 2] = v;
        s_aiDma.on = v & 0x8000;
        if (s_aiDma.on && !was) {
            s_aiDma.addr = ((u32(dsp[0x30 / 2]) << 16) | dsp[0x32 / 2]) & 0x03FFFFE0;
            s_aiDma.blocks = v & 0x7FFF;
            onAi();
        } else if (!s_aiDma.on) {
            unschedule(EV_AI);
        }
        return;
    }
    default: dsp[(off & 0x3F) / 2] = v; return;
    }
}

// Streaming sample counter (AISCNT) runs while PSTAT is set; the SDK measures it at init.
u64 s_aiCountBaseTb = 0;
u32 s_aiCountBase = 0;
u32 aiRate() { return (ai[0] & 0x02) ? 48000 : 32000; }
u32 aiCounter() {
    if (!(ai[0] & 1)) return s_aiCountBase;
    return s_aiCountBase + u32((tbNow() - s_aiCountBaseTb) * aiRate() / kTbClock);
}
void aiScheduleIrq() {
    if (!(ai[0] & 1) || !(ai[0] & 0x10)) return unschedule(EV_EXI2);  // AIINTVLD
    const u32 now = aiCounter(), target = ai[3];
    const u32 delta = target > now ? target - now : 1;
    schedule(EV_EXI2, tbNow() + u64(delta) * kTbClock / aiRate());
}
void onAiCount() {
    ai[0] |= 0x08;  // AIINT
    piSetIrq(PI_AI, ai[0] & 0x04);
}

u32 aiRead(u32 off) {
    if (off == 0x08) return aiCounter();
    return ai[(off & 0xF) / 4];
}
void aiWrite(u32 off, u32 v) {
    const u32 r = (off & 0xF) / 4;
    if (r == 0) {
        const u32 cur = aiCounter();
        const u32 ack = v & 0x08;  // AIINT
        ai[0] = (ai[0] & 0x08) | (v & ~0x08u);
        ai[0] &= ~ack;
        s_aiCountBase = (v & 0x20) ? 0 : cur;  // SCRESET
        s_aiCountBaseTb = tbNow();
        ai[0] &= ~0x20u;
        piSetIrq(PI_AI, (ai[0] & 0x08) && (ai[0] & 0x04));
        aiScheduleIrq();
        return;
    }
    ai[r] = v;
    if (r == 3) aiScheduleIrq();
}

// =======================================================================================
// CP / PE / MI
// =======================================================================================
u16 pe[0x10] = {};
u16 mi[0x80] = {};

u16 cpRead(u32 off) { return gxCpRead(off); }
void cpWrite(u32 off, u16 v) { gxCpWrite(off, v); }

u16 peRead(u32 off) { return pe[(off & 0x1F) / 2]; }
void peWrite(u32 off, u16 v) {
    if (static const bool gxLog = envFlag("MGSTT_GX_LOG"); off == 0x0A && gxLog) logf("gx", "PE_CTRL write %04X", v);
    if (off == 0x0A) {
        u16& c = pe[0x0A / 2];
        const u16 ack = v & 0x0C;
        c = u16((c & 0x0C) | (v & 0x03));
        c &= u16(~ack);
        piSetIrq(PI_PE_TOKEN, (c & 0x04) && (c & 0x01));
        piSetIrq(PI_PE_FINISH, (c & 0x08) && (c & 0x02));
        return;
    }
    pe[(off & 0x1F) / 2] = v;
}

}  // namespace

bool viIsFramebuffer(u32 addr) { return std::find(s_viFbs.begin(), s_viFbs.end(), addr) != s_viFbs.end(); }
u32 viFlipCount() { return s_viFlips; }
u32 viFrontBuffer() { return s_viTop[0]; }

u8* aramBase() { return s_aram.data(); }
int aramAudioKind(u32 addr) { return s_aramAudioKind[(addr & 0x00FFFFFF) >> 8]; }

// Lines in the frame buffer the VI scans out: active lines per field (VTR ACV), times two
// when interlaced (DCR NIN clear).
u32 viXfbLines() {
    const u32 acv = (vi[0x00 / 2] >> 4) & 0x3FF;
    const bool nonInterlaced = vi[0x02 / 2] & 4;
    return nonInterlaced ? acv : acv * 2;
}

bool viLocateCopy(u32 dest, u32 strideBytes, u32& line, u32& lines) {
    lines = viXfbLines();
    if (!strideBytes || !lines) return false;
    for (u32 base : s_viTop) {
        if (!base || dest < base) continue;
        const u32 off = dest - base;
        if (off % strideBytes == 0 && off / strideBytes < lines) {
            line = off / strideBytes;
            return true;
        }
    }
    return false;
}

// --- events raised by the GX FIFO parser -----------------------------------------------
void peToken(u16 token, bool irq) {
    pe[0x0E / 2] = token;
    if (irq) {
        pe[0x0A / 2] |= 0x04;
        piSetIrq(PI_PE_TOKEN, pe[0x0A / 2] & 0x01);
    }
}
void peFinish() {
    pe[0x0A / 2] |= 0x08;
    piSetIrq(PI_PE_FINISH, pe[0x0A / 2] & 0x02);
}

// --- PI helpers (runtime.h) --------------------------------------------------------------
void piSetIrq(u32 bits, bool on) {
    if (on) pi_intsr |= bits;
    else pi_intsr &= ~bits;
    piUpdate();
}
bool piPending() { return (pi_intsr & pi_intmr) != 0; }

PadState& padState(int port) { return s_pad[port & 3]; }

void hwInit() {
    s_logIo = envFlag("MGSTT_IO_LOG");
    gxInit();
    sramInit();
    // Memory card in slot A: MGSTT_CARD_A=<path> (default saves/GGSEA4_A.raw), MGSTT_NO_CARD=1 for none.
    if (!envFlag("MGSTT_NO_CARD")) {
        const std::string path = cardImagePath(0);
        std::error_code ec;
        const auto dir = std::filesystem::path(path).parent_path();
        if (!dir.empty()) std::filesystem::create_directories(dir, ec);
        cardSyncStart(path);
        cardInit(0, path);
        cardSyncSram(0);
    }
    di[DICVR] = 0;  // cover closed
    for (auto& p : s_pad) p = PadState{};
    s_pad[0].connected = true;
    g_eventHandlers[EV_VI] = onVi;
    g_eventHandlers[EV_DI] = onDi;
    g_eventHandlers[EV_DICOVER] = onDiCover;
    g_eventHandlers[EV_AI] = onAi;
    g_eventHandlers[EV_ARAM] = onAram;
    g_eventHandlers[EV_SI] = siPollAll;
    g_eventHandlers[EV_EXI2] = onAiCount;  // (slot reused for the AI sample counter interrupt)
    s_viFrameStartTb = tbNow();
    s_viDueTb = s_viFrameStartTb + kViPeriod;
    schedule(EV_VI, s_viDueTb);
}

void siVBlankPoll() { siPollAll(); }

// --- MMIO router ------------------------------------------------------------------------
static u32 read16dev(u16 (*rd)(u32), u32 off, int size) {
    if (size == 4) return (u32(rd(off)) << 16) | rd(off + 2);
    const u16 v = rd(off & ~1u);
    return size == 2 ? v : ((off & 1) ? v & 0xFF : v >> 8);
}
static void write16dev(void (*wr)(u32, u16), u16 (*rd)(u32), u32 off, u32 v, int size) {
    if (size == 4) {
        wr(off, u16(v >> 16));
        wr(off + 2, u16(v));
    } else if (size == 2) {
        wr(off, u16(v));
    } else {
        u16 cur = rd(off & ~1u);
        cur = (off & 1) ? u16((cur & 0xFF00) | (v & 0xFF)) : u16((cur & 0x00FF) | ((v & 0xFF) << 8));
        wr(off & ~1u, cur);
    }
}
static u32 read32dev(u32 (*rd)(u32), u32 off, int size) {
    const u32 v = rd(off & ~3u);
    if (size == 4) return v;
    if (size == 2) return (off & 2) ? v & 0xFFFF : v >> 16;
    return (v >> (24 - 8 * (off & 3))) & 0xFF;
}
static void write32dev(void (*wr)(u32, u32), u32 (*rd)(u32), u32 off, u32 v, int size) {
    if (size == 4) return wr(off, v);
    u32 cur = rd(off & ~3u);
    if (size == 2) cur = (off & 2) ? (cur & 0xFFFF0000u) | (v & 0xFFFF) : (cur & 0xFFFF) | (v << 16);
    else {
        const u32 sh = 24 - 8 * (off & 3);
        cur = (cur & ~(0xFFu << sh)) | ((v & 0xFF) << sh);
    }
    wr(off & ~3u, cur);
}

static u16 miRead(u32 off) { return mi[(off & 0xFF) / 2]; }
static void miWrite(u32 off, u16 v) { mi[(off & 0xFF) / 2] = v; }

u32 ioRead(u32 a, int size) {
    if (a < 0xCC000000u) {
        noteAccess("EFB", a, false, 0);
        return 0;
    }
    const u32 off = a & 0xFFFF;
    u32 v = 0;
    const char* dev = "?";
    switch (off >> 12) {
    case 0x0:
        v = read16dev(cpRead, off & 0xFFF, size);
        dev = "CP";
        break;
    case 0x1:
        v = read16dev(peRead, off & 0xFFF, size);
        dev = "PE";
        break;
    case 0x2:
        v = read16dev(viRead, off & 0xFFF, size);
        dev = "VI";
        break;
    case 0x3:
        v = read32dev(piRead, off & 0xFFF, size);
        dev = "PI";
        break;
    case 0x4:
        v = read16dev(miRead, off & 0xFFF, size);
        dev = "MI";
        break;
    case 0x5:
        v = read16dev(dspRead, off & 0xFFF, size);
        dev = "DSP";
        break;
    case 0x6:
        if (off < 0x6400) {
            v = read32dev(diRead, off & 0x3FF, size);
            dev = "DI";
        } else if (off < 0x6800) {
            v = read32dev(siRead, off & 0x3FF, size);
            dev = "SI";
        } else if (off < 0x6C00) {
            v = read32dev(exiRead, off & 0x3FF, size);
            dev = "EXI";
        } else {
            v = read32dev(aiRead, off & 0x3FF, size);
            dev = "AI";
        }
        break;
    default: dev = "unmapped"; break;
    }
    noteAccess(dev, a, false, v);
    return v;
}

void ioWrite(u32 a, u32 v, int size) {
    if ((a & 0xFFFFFFF8u) == 0xCC008000u) [[likely]] {
        gxFifoWrite(v, size);
        return;
    }
    if (a < 0xCC000000u) {
        noteAccess("EFB", a, true, v);
        return;
    }
    const u32 off = a & 0xFFFF;
    const char* dev = "?";
    switch (off >> 12) {
    case 0x0:
        write16dev(cpWrite, cpRead, off & 0xFFF, v, size);
        dev = "CP";
        break;
    case 0x1:
        write16dev(peWrite, peRead, off & 0xFFF, v, size);
        dev = "PE";
        break;
    case 0x2:
        write16dev(viWrite, viRead, off & 0xFFF, v, size);
        dev = "VI";
        break;
    case 0x3:
        write32dev(piWrite, piRead, off & 0xFFF, v, size);
        dev = "PI";
        break;
    case 0x4:
        write16dev(miWrite, miRead, off & 0xFFF, v, size);
        dev = "MI";
        break;
    case 0x5:
        write16dev(dspWrite, dspRead, off & 0xFFF, v, size);
        dev = "DSP";
        break;
    case 0x6:
        if (off < 0x6400) {
            write32dev(diWrite, diRead, off & 0x3FF, v, size);
            dev = "DI";
        } else if (off < 0x6800) {
            write32dev(siWrite, siRead, off & 0x3FF, v, size);
            dev = "SI";
        } else if (off < 0x6C00) {
            write32dev(exiWrite, exiRead, off & 0x3FF, v, size);
            dev = "EXI";
        } else {
            write32dev(aiWrite, aiRead, off & 0x3FF, v, size);
            dev = "AI";
        }
        break;
    default: dev = "unmapped"; break;
    }
    noteAccess(dev, a, true, v);
}


}  // namespace rt

// --- save states ----------------------------------------------------------------------------
// Register files, transfers in flight and their timers (moved to now), ARAM. Not saved: the
// controllers (live input), the retrace rate (a setting) and the memory card's contents (its
// file keeps the game's saves; only the transfer state of the EXI channel is restored).
#include "../savestate.h"
namespace rt {
void hwSaveState(state::Writer& w) {
    w.section("HW  ");
    w.pod(pi_intsr);
    w.pod(pi_intmr);
    w.pod(vi);
    w.pod(s_viFrameStartTb);
    w.pod(s_viDueTb);
    w.pod(s_viFrames);
    w.vec(s_viFbs);
    w.pod(s_viTop);
    w.pod(di);
    w.pod(s_diPendingErr);
    w.pod(s_diOp);
    const int discNow = discNumber();
    w.pod(discNow);
    w.pod(s_diWant);
    w.pod(s_coverStep);
    w.pod(si);
    w.pod(exi);
    w.pod(s_sram);
    w.pod(s_ipl);
    for (const MemCard& m : s_card) {
        w.pod(m.status);
        w.pod(m.irqEnabled);
        w.pod(m.pos);
        w.pod(m.cmd);
        w.pod(m.args);
        w.pod(m.addr);
    }
    w.pod(ai);
    w.pod(dsp);
    w.pod(s_mailToDsp);
    w.pod(s_mailToDspFull);
    w.vec(s_mailsFromDsp);
    w.pod(s_mailOut);
    w.pod(s_mailOutValid);
    w.pod(s_dspState);
    w.pod(s_bootParams);
    w.pod(s_bootParamIdx);
    w.pod(s_aiDma);
    w.pod(s_aramDoneTb);
    w.pod(s_aiCountBaseTb);
    w.pod(s_aiCountBase);
    w.pod(s_aiDue);
    w.pod(pe);
    w.pod(mi);
    w.vec(s_aram);
}

void hwTimeShift(s64 d) {
    for (u64* t : {&s_viFrameStartTb, &s_viDueTb, &s_aramDoneTb, &s_aiCountBaseTb, &s_aiDue})
        if (*t) *t = u64(s64(*t) + d);
}

void hwLoadState(state::Reader& r) {
    cardDevLeaveView();
    r.section("HW  ");
    r.pod(pi_intsr);
    r.pod(pi_intmr);
    r.pod(vi);
    viApplyHScale();
    r.pod(s_viFrameStartTb);
    r.pod(s_viDueTb);
    r.pod(s_viFrames);
    r.vec(s_viFbs);
    r.pod(s_viTop);
    r.pod(di);
    r.pod(s_diPendingErr);
    r.pod(s_diOp);
    int discNow = 0;
    r.pod(discNow);
    r.pod(s_diWant);
    r.pod(s_coverStep);
    if (discNow != discNumber() && !discInsert(discNow)) {  // (a state saved on the other disc)
        logf("disc", "error: this state was saved with disc %d in the drive, and its image is not found", discNow + 1);
        gfx::toast("DISC " + std::to_string(discNow + 1) + " NOT FOUND: THE GAME MAY STOP");
    }
    r.pod(si);
    r.pod(exi);
    r.pod(s_sram);
    r.pod(s_ipl);
    for (MemCard& m : s_card) {
        r.pod(m.status);
        r.pod(m.irqEnabled);
        r.pod(m.pos);
        r.pod(m.cmd);
        r.pod(m.args);
        r.pod(m.addr);
    }
    r.pod(ai);
    r.pod(dsp);
    r.pod(s_mailToDsp);
    r.pod(s_mailToDspFull);
    r.vec(s_mailsFromDsp);
    r.pod(s_mailOut);
    r.pod(s_mailOutValid);
    r.pod(s_dspState);
    r.pod(s_bootParams);
    r.pod(s_bootParamIdx);
    r.pod(s_aiDma);
    r.pod(s_aramDoneTb);
    r.pod(s_aiCountBaseTb);
    r.pod(s_aiCountBase);
    r.pod(s_aiDue);
    r.pod(pe);
    r.pod(mi);
    if (r.get<u64>() == s_aram.size()) r.bytes(s_aram.data(), s_aram.size());  // (aramBase stays put)
    else r.ok = false;
    s_viFrameStartTb = r.time(s_viFrameStartTb);
    s_viDueTb = r.time(s_viDueTb);
    s_aramDoneTb = r.time(s_aramDoneTb);
    s_aiCountBaseTb = r.time(s_aiCountBaseTb);
    s_aiDue = r.time(s_aiDue);
    piUpdate();
}
}  // namespace rt
