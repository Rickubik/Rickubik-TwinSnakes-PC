// The DSP's mailboxes, ARAM and the audio interface.
#include "hw_internal.h"

namespace rt {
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
DspState s_dspState = DspState::Reset;
u32 s_bootParams[16] = {};
int s_bootParamIdx = -1;
AiDma s_aiDma;
namespace {
constexpr u16 CSR_RES = 1 << 0, CSR_PIINT = 1 << 1, CSR_HALT = 1 << 2, CSR_AIDINT = 1 << 3, CSR_AIDMSK = 1 << 4,
              CSR_ARINT = 1 << 5, CSR_ARMSK = 1 << 6, CSR_DSPINT = 1 << 7, CSR_DSPMSK = 1 << 8, CSR_DMABUSY = 1 << 9;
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

}  // namespace

u64 s_aramDoneTb = 0;  // when the ARAM DMA in progress completes

void onAram() {
    s_aramDoneTb = 0;
    dspCsr() &= ~CSR_DMABUSY;
    dspCsr() |= CSR_ARINT;
    dspUpdateIrq();
}
namespace {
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

}  // namespace

u64 s_aiDue = 0;  // when the AI DMA block playing now ends
namespace {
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

}  // namespace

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
namespace {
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

}  // namespace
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

}  // namespace rt
