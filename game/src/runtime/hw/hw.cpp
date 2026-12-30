// GameCube hardware registers (0xCC000000) as the game's SDK code drives them.
//
// The whole SDK runs recompiled; devices are modelled at the register level, written from
// the public descriptions of the hardware (YAGCD and the SDK's own register usage).
#include "hw_internal.h"

namespace rt {
extern volatile u32 g_irqLine;

u64 g_viLateMaxTb = 0, g_viLateSumTb = 0;  // how late retraces fire (MGSTT_GX_LOG reports, resets)
namespace {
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
double s_audioSpeed = 1.0;
bool s_audioMute = false;
double s_dvdBoost = 1.0;
void setAudioSpeed(double speed, bool mute) {
    s_audioSpeed = speed < 1.0 ? 1.0 : speed;
    s_audioMute = mute;
}
// a run in which nothing is heard, many times faster (a cinematic skipped, a scene's cut): what only makes the sound is left out
bool soundUnheard() { return s_audioMute && s_audioSpeed > 2.0; }
void setDvdBoost(double boost) { s_dvdBoost = boost < 1.0 ? 1.0 : boost; }

void viSetRate(int fps) {
    s_viHz = fps == 60 ? 60000.0 / 1001.0 : double(fps);
    kViPeriod = u64(double(kTbClock) / s_viHz + 0.5);
    logf("vi", "retrace rate %.2f Hz", s_viHz);
}
double viRate() { return s_viHz; }
u32 viRetraceCount() { return s_viFrames; }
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

std::atomic<bool> s_discChosen{false};  // disc 2 chosen in the menu while the game waits (diDiscChosen)
namespace {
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
    gameStateTick();  // [state] lines (hle_game.cpp)
    if (s_discChosen.exchange(false)) startDiscChange();  // (disc 2 chosen in the menu meanwhile)
    ra::frame();  // RetroAchievements: server replies, then this frame's checks (Dolphin: once per field too)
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
u32 s_viFlips = 0;  // times the VI was pointed at another top-field frame buffer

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

}  // namespace

// =======================================================================================
// DI: DVD interface
// =======================================================================================
u32 di[0x10] = {};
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
namespace {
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
    const char* dev;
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
    const char* dev;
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
