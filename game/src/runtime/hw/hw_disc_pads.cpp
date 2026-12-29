// The disc drive (DI) and the controllers' line (SI) as the game's own drivers see them.
#include "hw_internal.h"

namespace rt {
DiOp s_diOp;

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
namespace {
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

}  // namespace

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
namespace {
bool s_discMuted = false;
bool s_missingTold = false;

void diCoverIrq() {
    if (di[DICVR] & 0x02) di[DICVR] |= 0x04;  // CVRINT (only while the library waits for one)
    diUpdateIrq();
}

}  // namespace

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
namespace {
constexpr u32 SIPOLL = 0x30 / 4, SICOMCSR = 0x34 / 4, SISR = 0x38 / 4;

}  // namespace
PadState s_pad[4];
namespace {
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

}  // namespace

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
namespace {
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

}  // namespace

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

}  // namespace rt
