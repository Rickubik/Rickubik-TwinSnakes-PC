// Interpreter for guest code that has no recompiled function: code the game builds or
// decompresses at runtime (small position-independent modules loaded into the heap). Calls out of interpreted code go to
// recompiled functions when they exist. Semantics match src/recompiler/emit.cpp.
#include <bit>
#include <cmath>
#include <cstdint>

#include "runtime.h"

namespace rt {

// (camera_style.cpp) one guest address where a host function runs before the instruction there is interpreted
u32 g_interpHookPc = 0;
void (*g_interpHookFn)(Ctx&) = nullptr;

namespace {

// Local maintenance: centralize the PPC instruction format and keep branch arithmetic
// in unsigned guest-address space. The existing interpreter implementation is retained.
// Keep the instruction word as the single source of truth.
struct Instruction {
    u32 word;
    constexpr explicit Instruction(u32 w) : word(w) {}
    constexpr u32 primary() const { return word >> 26; }
    constexpr u32 rd() const { return (word >> 21) & 31u; }
    constexpr u32 ra() const { return (word >> 16) & 31u; }
    constexpr u32 rb() const { return (word >> 11) & 31u; }
    constexpr u32 rc() const { return (word >> 6) & 31u; }
    constexpr s32 immediateSigned() const { return static_cast<std::int16_t>(word); }
    constexpr u32 immediateUnsigned() const { return word & 0xffffu; }
    constexpr u32 extended(unsigned bits) const { return (word >> 1) & ((1u << bits) - 1u); }
    constexpr bool link() const { return word & 1u; }
    constexpr u32 branchTarget(u32 pc, bool conditional) const {
        const s32 disp =
            conditional ? static_cast<std::int16_t>(word & 0xfffcu) : ((static_cast<s32>(word << 6) >> 6) & ~3);
        return (pc & (0u - static_cast<u32>(!(word & 2u)))) + static_cast<u32>(disp);
    }
};
static_assert(sizeof(Instruction) == sizeof(u32));
constexpr u32 multiplyLow(u32 a, u32 b) { return a * b; }
static_assert(Instruction{0x3860FFFFu}.primary() == 14);
static_assert(Instruction{0x3860FFFFu}.rd() == 3);
static_assert(Instruction{0x3860FFFFu}.immediateSigned() == -1);
static_assert(Instruction{0x00008000u}.immediateSigned() == -32768);
static_assert(Instruction{0x00007FFFu}.immediateSigned() == 32767);
static_assert(Instruction{0x48000004u}.branchTarget(0x80000000u, false) == 0x80000004u);
static_assert(Instruction{0x4BFFFFFCu}.branchTarget(0x80000000u, false) == 0x7FFFFFFCu);
static_assert(Instruction{0x48000006u}.branchTarget(0x80000000u, false) == 4u);
static_assert(Instruction{0x4000FFFCu}.branchTarget(0x80000000u, true) == 0x7FFFFFFCu);
static_assert(Instruction{0x40008002u}.branchTarget(0u, true) == 0xFFFF8000u);
static_assert(multiplyLow(0x80000000u, 2u) == 0u);
static_assert(multiplyLow(0xFFFFFFFFu, 0xFFFFFFFFu) == 1u);

// PPC masks are circular runs of one to thirty-two bits, numbered from the MSB.
constexpr u32 rotMask(u32 mb, u32 me) {
    const u32 widthMinusOne = (me - mb) & 31u;
    return std::rotr(0xffffffffu << (31u - widthMinusOne), int(mb));
}
static_assert(rotMask(0, 31) == 0xffffffffu);
static_assert(rotMask(31, 0) == 0x80000001u);
static_assert(rotMask(7, 7) == 0x01000000u);

bool condOk(Ctx& c, u32 bo, u32 bi) {
    const u32 skipCtr = (bo >> 2) & 1u;
    c.ctr -= skipCtr ^ 1u;
    const u32 ctrPass = skipCtr | (u32(c.ctr != 0) ^ ((bo >> 1) & 1u));
    const u32 crPass = ((bo >> 4) & 1u) | (1u ^ u32(c.crbit(bi)) ^ ((bo >> 3) & 1u));
    return (ctrPass & crPass) != 0;
}

bool trapCond(u32 to, u32 a, u32 b) {
    const u32 relations =
        (u32(s32(a) < s32(b)) << 4) | (u32(s32(a) > s32(b)) << 3) | (u32(a == b) << 2) | (u32(a < b) << 1) | u32(a > b);
    return (to & relations) != 0;
}

void call(Ctx& c, u32 target);

// One guest function: runs until it returns (blr) or tail-calls out.
void run(Ctx& c, u32 pc) {
    for (u64 steps = 0;; steps++) {
        if ((steps & 0x3FF) == 0) poll(c, pc);
        if (pc == g_interpHookPc) [[unlikely]]
            g_interpHookFn(c);
        const Instruction ins{rd32(pc)};
        const u32 w = ins.word;
        const u32 D = ins.rd(), A = ins.ra(), B = ins.rb(), C = ins.rc();
        auto& r = c.r;
        auto& f = c.f;
        auto& p1 = c.ps1;
        u32 next = pc + 4;
        auto eaD = [&]() { return (A ? r[A] : 0) + u32(ins.immediateSigned()); };
        auto eaX = [&]() { return (A ? r[A] : 0) + r[B]; };
        auto rec = [&](u32 v) {
            if (w & 1) c.rec(v);
        };
        switch (ins.primary()) {
        case 3:
            if (trapCond(D, r[A], u32(ins.immediateSigned()))) trap(c, pc);
            break;
        case 7: r[D] = multiplyLow(r[A], u32(ins.immediateSigned())); break;
        case 8: {
            u64 t = u64(~r[A]) + u32(ins.immediateSigned()) + 1;
            r[D] = u32(t);
            c.ca = u32(t >> 32);
            break;
        }
        case 10: c.cmpu((w >> 23) & 7, r[A], ins.immediateUnsigned()); break;
        case 11: c.cmps((w >> 23) & 7, s32(r[A]), ins.immediateSigned()); break;
        case 12: r[D] = addCarry(c, r[A], u32(ins.immediateSigned())); break;
        case 13:
            r[D] = addCarry(c, r[A], u32(ins.immediateSigned()));
            c.rec(r[D]);
            break;
        case 14: r[D] = (A ? r[A] : 0) + u32(ins.immediateSigned()); break;
        case 15: r[D] = (A ? r[A] : 0) + (ins.immediateUnsigned() << 16); break;
        case 16: {
            const u32 t = ins.branchTarget(pc, true);
            const bool lk = ins.link();
            const bool ok = condOk(c, (w >> 21) & 31, (w >> 16) & 31);
            if (lk) {
                c.lr = pc + 4;
                if (ok && t != pc + 4) call(c, t);
            } else if (ok) {
                next = t;
            }
            break;
        }
        case 17: sc(c, pc); break;
        case 18: {
            const u32 t = ins.branchTarget(pc, false);
            if (ins.link()) {
                c.lr = pc + 4;
                call(c, t);
            } else {
                next = t;
            }
            break;
        }
        case 19:
            switch (ins.extended(10)) {
            case 0: c.cr[(w >> 23) & 7] = c.cr[(w >> 18) & 7]; break;
            case 16: {  // bclr
                const u32 target = c.lr;
                const bool ok = condOk(c, (w >> 21) & 31, (w >> 16) & 31);
                if (w & 1) {
                    c.lr = pc + 4;
                    if (ok) call(c, target);
                } else if (ok) {
                    return;  // function return
                }
                break;
            }
            case 528: {  // bcctr
                const bool ok = condOk(c, ((w >> 21) & 31) | 4, (w >> 16) & 31);
                if (w & 1) {
                    c.lr = pc + 4;
                    if (ok) call(c, c.ctr);
                } else if (ok) {
                    call(c, c.ctr);  // tail call
                    return;
                }
                break;
            }
            case 50: rfi(c, pc);
            case 150: break;
            case 33: c.setcrbit(D, !(c.crbit(A) || c.crbit(B))); break;
            case 129: c.setcrbit(D, c.crbit(A) && !c.crbit(B)); break;
            case 193: c.setcrbit(D, c.crbit(A) ^ c.crbit(B)); break;
            case 225: c.setcrbit(D, !(c.crbit(A) && c.crbit(B))); break;
            case 257: c.setcrbit(D, c.crbit(A) && c.crbit(B)); break;
            case 289: c.setcrbit(D, c.crbit(A) == c.crbit(B)); break;
            case 417: c.setcrbit(D, c.crbit(A) || !c.crbit(B)); break;
            case 449: c.setcrbit(D, c.crbit(A) || c.crbit(B)); break;
            default: illegal(c, pc, w);
            }
            break;
        case 20: {
            const u32 m = rotMask(C, (w >> 1) & 31);
            r[A] = (rotl(r[D], B) & m) | (r[A] & ~m);
            rec(r[A]);
            break;
        }
        case 21: {
            const u32 m = rotMask(C, (w >> 1) & 31);
            r[A] = rotl(r[D], B) & m;
            rec(r[A]);
            break;
        }
        case 23: {
            const u32 m = rotMask(C, (w >> 1) & 31);
            r[A] = rotl(r[D], r[B]) & m;
            rec(r[A]);
            break;
        }
        case 24: r[A] = r[D] | ins.immediateUnsigned(); break;
        case 25: r[A] = r[D] | (ins.immediateUnsigned() << 16); break;
        case 26: r[A] = r[D] ^ ins.immediateUnsigned(); break;
        case 27: r[A] = r[D] ^ (ins.immediateUnsigned() << 16); break;
        case 28:
            r[A] = r[D] & ins.immediateUnsigned();
            c.rec(r[A]);
            break;
        case 29:
            r[A] = r[D] & (ins.immediateUnsigned() << 16);
            c.rec(r[A]);
            break;
        case 31: {
            const u32 x = ins.extended(10);
            switch (ins.extended(9)) {
            case 266:
                r[D] = r[A] + r[B];
                rec(r[D]);
                goto done31;
            case 10:
                r[D] = addCarry(c, r[A], r[B]);
                rec(r[D]);
                goto done31;
            case 138:
                r[D] = addeCarry(c, r[A], r[B]);
                rec(r[D]);
                goto done31;
            case 234:
                r[D] = addeCarry(c, r[A], 0xFFFFFFFFu);
                rec(r[D]);
                goto done31;
            case 202:
                r[D] = addeCarry(c, r[A], 0);
                rec(r[D]);
                goto done31;
            case 40:
                r[D] = r[B] - r[A];
                rec(r[D]);
                goto done31;
            case 8: {
                u64 t = u64(~r[A]) + r[B] + 1;
                r[D] = u32(t);
                c.ca = u32(t >> 32);
                rec(r[D]);
                goto done31;
            }
            case 136:
                r[D] = addeCarry(c, ~r[A], r[B]);
                rec(r[D]);
                goto done31;
            case 232:
                r[D] = addeCarry(c, ~r[A], 0xFFFFFFFFu);
                rec(r[D]);
                goto done31;
            case 200:
                r[D] = addeCarry(c, ~r[A], 0);
                rec(r[D]);
                goto done31;
            case 104:
                r[D] = 0u - r[A];
                rec(r[D]);
                goto done31;
            case 235:
                r[D] = multiplyLow(r[A], r[B]);
                rec(r[D]);
                goto done31;
            case 75:
                r[D] = u32((s64(s32(r[A])) * s32(r[B])) >> 32);
                rec(r[D]);
                goto done31;
            case 11:
                r[D] = u32((u64(r[A]) * r[B]) >> 32);
                rec(r[D]);
                goto done31;
            case 491:
                r[D] = divw(s32(r[A]), s32(r[B]));
                rec(r[D]);
                goto done31;
            case 459:
                r[D] = divwu(r[A], r[B]);
                rec(r[D]);
                goto done31;
            }
            switch (x) {
            case 0: c.cmps((w >> 23) & 7, s32(r[A]), s32(r[B])); break;
            case 32: c.cmpu((w >> 23) & 7, r[A], r[B]); break;
            case 4:
                if (D == 31 || trapCond(D, r[A], r[B])) trap(c, pc);
                break;
            case 19: r[D] = c.getcr(); break;
            case 144: c.mtcrf((w >> 12) & 0xFF, r[D]); break;
            case 512:
                c.cr[(w >> 23) & 7] = u8((c.getxer() >> 28) & 15);
                c.so = c.ov = c.ca = 0;
                break;
            case 20: {
                const u32 ea = eaX();
                c.resvAddr = ea;
                r[D] = rd32(ea);
                break;
            }
            case 150:
                wr32(eaX(), r[D]);
                c.cr[0] = u8(2 | c.so);
                break;
            case 23: r[D] = rd32(eaX()); break;
            case 87: r[D] = rd8(eaX()); break;
            case 279: r[D] = rd16(eaX()); break;
            case 343: r[D] = u32(s32(s16(rd16(eaX())))); break;
            case 534: r[D] = rd32r(eaX()); break;
            case 790: r[D] = rd16r(eaX()); break;
            case 55: {
                const u32 ea = r[A] + r[B];
                r[D] = rd32(ea);
                r[A] = ea;
                break;
            }
            case 119: {
                const u32 ea = r[A] + r[B];
                r[D] = rd8(ea);
                r[A] = ea;
                break;
            }
            case 311: {
                const u32 ea = r[A] + r[B];
                r[D] = rd16(ea);
                r[A] = ea;
                break;
            }
            case 375: {
                const u32 ea = r[A] + r[B];
                r[D] = u32(s32(s16(rd16(ea))));
                r[A] = ea;
                break;
            }
            case 151: wr32(eaX(), r[D]); break;
            case 215: wr8(eaX(), r[D]); break;
            case 407: wr16(eaX(), r[D]); break;
            case 662: wr32r(eaX(), r[D]); break;
            case 918: wr16r(eaX(), r[D]); break;
            case 183: {
                const u32 ea = r[A] + r[B];
                wr32(ea, r[D]);
                r[A] = ea;
                break;
            }
            case 247: {
                const u32 ea = r[A] + r[B];
                wr8(ea, r[D]);
                r[A] = ea;
                break;
            }
            case 439: {
                const u32 ea = r[A] + r[B];
                wr16(ea, r[D]);
                r[A] = ea;
                break;
            }
            case 535: f[D] = p1[D] = s2d(rd32(eaX())); break;
            case 567: {
                const u32 ea = r[A] + r[B];
                f[D] = p1[D] = s2d(rd32(ea));
                r[A] = ea;
                break;
            }
            case 599: f[D] = bdbl(rd64(eaX())); break;
            case 631: {
                const u32 ea = r[A] + r[B];
                f[D] = bdbl(rd64(ea));
                r[A] = ea;
                break;
            }
            case 663: wr32(eaX(), d2s(f[D])); break;
            case 695: {
                const u32 ea = r[A] + r[B];
                wr32(ea, d2s(f[D]));
                r[A] = ea;
                break;
            }
            case 727: wr64(eaX(), dbits(f[D])); break;
            case 759: {
                const u32 ea = r[A] + r[B];
                wr64(ea, dbits(f[D]));
                r[A] = ea;
                break;
            }
            case 983: wr32(eaX(), u32(dbits(f[D]))); break;
            case 597: lswi(c, D, A ? r[A] : 0, B ? B : 32); break;
            case 725: stswi(c, D, A ? r[A] : 0, B ? B : 32); break;
            case 533: lswi(c, D, eaX(), c.xerBytes); break;
            case 661: stswi(c, D, eaX(), c.xerBytes); break;
            case 28:
                r[A] = r[D] & r[B];
                rec(r[A]);
                break;
            case 60:
                r[A] = r[D] & ~r[B];
                rec(r[A]);
                break;
            case 444:
                r[A] = r[D] | r[B];
                rec(r[A]);
                break;
            case 412:
                r[A] = r[D] | ~r[B];
                rec(r[A]);
                break;
            case 316:
                r[A] = r[D] ^ r[B];
                rec(r[A]);
                break;
            case 476:
                r[A] = ~(r[D] & r[B]);
                rec(r[A]);
                break;
            case 124:
                r[A] = ~(r[D] | r[B]);
                rec(r[A]);
                break;
            case 284:
                r[A] = ~(r[D] ^ r[B]);
                rec(r[A]);
                break;
            case 24:
                r[A] = slw(r[D], r[B]);
                rec(r[A]);
                break;
            case 536:
                r[A] = srw(r[D], r[B]);
                rec(r[A]);
                break;
            case 792:
                r[A] = sraw(c, r[D], r[B]);
                rec(r[A]);
                break;
            case 824:
                r[A] = srawi(c, r[D], B);
                rec(r[A]);
                break;
            case 26:
                r[A] = cntlzw(r[D]);
                rec(r[A]);
                break;
            case 954:
                r[A] = u32(s32(s8(r[D])));
                rec(r[A]);
                break;
            case 922:
                r[A] = u32(s32(s16(r[D])));
                rec(r[A]);
                break;
            case 83: r[D] = c.msr; break;
            case 146: mtmsr(c, r[D], pc); break;
            case 210: mtsr(c, A & 15, r[D]); break;
            case 242: mtsr(c, r[B] >> 28, r[D]); break;
            case 595: r[D] = mfsr(c, A & 15); break;
            case 659: r[D] = mfsr(c, r[B] >> 28); break;
            case 339: {
                const u32 s = ((w >> 16) & 31) | (((w >> 11) & 31) << 5);
                r[D] = s == 8                   ? c.lr
                       : s == 9                 ? c.ctr
                       : s == 1                 ? c.getxer()
                       : (s >= 912 && s <= 919) ? c.gqr[s - 912]
                                                : mfspr(c, s);
                break;
            }
            case 467: {
                const u32 s = ((w >> 16) & 31) | (((w >> 11) & 31) << 5);
                if (s == 8) c.lr = r[D];
                else if (s == 9) c.ctr = r[D];
                else if (s == 1) c.setxer(r[D]);
                else if (s >= 912 && s <= 919) c.gqr[s - 912] = r[D];
                else mtspr(c, s, r[D]);
                break;
            }
            case 371: r[D] = mftb(c, ((w >> 16) & 31) | (((w >> 11) & 31) << 5)); break;
            case 54:
            case 86:
            case 278:
            case 246:
            case 566:
            case 598:
            case 854: break;
            case 306: tlbie(c, r[B]); break;
            case 470: dcbi(c, eaX()); break;
            case 982: icbi(c, eaX()); break;
            case 1014: dcbz(c, eaX()); break;
            default: illegal(c, pc, w);
            }
        done31:
            break;
        }
        case 32: r[D] = rd32(eaD()); break;
        case 34: r[D] = rd8(eaD()); break;
        case 40: r[D] = rd16(eaD()); break;
        case 42: r[D] = u32(s32(s16(rd16(eaD())))); break;
        case 33: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            r[D] = rd32(ea);
            r[A] = ea;
            break;
        }
        case 35: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            r[D] = rd8(ea);
            r[A] = ea;
            break;
        }
        case 41: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            r[D] = rd16(ea);
            r[A] = ea;
            break;
        }
        case 43: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            r[D] = u32(s32(s16(rd16(ea))));
            r[A] = ea;
            break;
        }
        case 36: wr32(eaD(), r[D]); break;
        case 38: wr8(eaD(), r[D]); break;
        case 44: wr16(eaD(), r[D]); break;
        case 37: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            wr32(ea, r[D]);
            r[A] = ea;
            break;
        }
        case 39: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            wr8(ea, r[D]);
            r[A] = ea;
            break;
        }
        case 45: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            wr16(ea, r[D]);
            r[A] = ea;
            break;
        }
        case 46: {
            const u32 ea = eaD();
            for (u32 i = D; i < 32; i++) r[i] = rd32(ea + (i - D) * 4);
            break;
        }
        case 47: {
            const u32 ea = eaD();
            for (u32 i = D; i < 32; i++) wr32(ea + (i - D) * 4, r[i]);
            break;
        }
        case 48: f[D] = p1[D] = s2d(rd32(eaD())); break;
        case 49: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            f[D] = p1[D] = s2d(rd32(ea));
            r[A] = ea;
            break;
        }
        case 50: f[D] = bdbl(rd64(eaD())); break;
        case 51: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            f[D] = bdbl(rd64(ea));
            r[A] = ea;
            break;
        }
        case 52: wr32(eaD(), d2s(f[D])); break;
        case 53: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            wr32(ea, d2s(f[D]));
            r[A] = ea;
            break;
        }
        case 54: wr64(eaD(), dbits(f[D])); break;
        case 55: {
            const u32 ea = r[A] + u32(ins.immediateSigned());
            wr64(ea, dbits(f[D]));
            r[A] = ea;
            break;
        }
        case 56:
        case 57:
        case 60:
        case 61: {
            s32 d = s32(w & 0xFFF);
            if (d & 0x800) d -= 0x1000;
            const bool upd = ins.primary() == 57 || ins.primary() == 61;
            const u32 ea = (A || upd ? r[A] : 0) + u32(d);
            if (ins.primary() >= 60) psqStore(c, D, ea, (w >> 15) & 1, c.gqr[(w >> 12) & 7]);
            else psqLoad(c, D, ea, (w >> 15) & 1, c.gqr[(w >> 12) & 7]);
            if (upd) r[A] = ea;
            break;
        }
        case 59: {
            double v;
            switch (ins.extended(5)) {
            case 18: v = f[A] / f[B]; break;
            case 20: v = f[A] - f[B]; break;
            case 21: v = f[A] + f[B]; break;
            case 22: v = std::sqrt(f[B]); break;
            case 24: f[D] = p1[D] = fres(f[B]); goto fp59done;
            case 25: v = f[A] * f[C]; break;
            case 28: v = fma_(f[A], f[C], -f[B]); break;
            case 29: v = fma_(f[A], f[C], f[B]); break;
            case 30: v = -fma_(f[A], f[C], -f[B]); break;
            case 31: v = -fma_(f[A], f[C], f[B]); break;
            default: illegal(c, pc, w);
            }
            f[D] = p1[D] = rsingle(v);
        fp59done:
            if (w & 1) c.setcr1();
            break;
        }
        case 63: {
            switch (ins.extended(5)) {
            case 18: f[D] = f[A] / f[B]; goto fp63done;
            case 20: f[D] = f[A] - f[B]; goto fp63done;
            case 21: f[D] = f[A] + f[B]; goto fp63done;
            case 22: f[D] = std::sqrt(f[B]); goto fp63done;
            case 23: f[D] = fsel(f[A], f[C], f[B]); goto fp63done;
            case 25: f[D] = f[A] * f[C]; goto fp63done;
            case 26: f[D] = frsqrte(f[B]); goto fp63done;
            case 28: f[D] = fma_(f[A], f[C], -f[B]); goto fp63done;
            case 29: f[D] = fma_(f[A], f[C], f[B]); goto fp63done;
            case 30: f[D] = -fma_(f[A], f[C], -f[B]); goto fp63done;
            case 31: f[D] = -fma_(f[A], f[C], f[B]); goto fp63done;
            }
            switch (ins.extended(10)) {
            case 0:
            case 32: c.fcmp((w >> 23) & 7, f[A], f[B]); break;
            case 12: f[D] = p1[D] = rsingle(f[B]); break;
            case 14: f[D] = ctiwBits(fctiw(c, f[B], false)); break;
            case 15: f[D] = ctiwBits(fctiw(c, f[B], true)); break;
            case 38: c.fpscr |= 0x80000000u >> D; break;
            case 70: c.fpscr &= ~(0x80000000u >> D); break;
            case 134: {
                const u32 sh = 28 - 4 * ((w >> 23) & 7);
                c.fpscr = (c.fpscr & ~(0xFu << sh)) | (((w >> 12) & 0xF) << sh);
                break;
            }
            case 711: {
                const u32 fm = (w >> 17) & 0xFF;
                u32 m = 0;
                for (int i = 0; i < 8; i++)
                    if (fm & (0x80u >> i)) m |= 0xF0000000u >> (4 * i);
                c.fpscr = (c.fpscr & ~m) | (u32(dbits(f[B])) & m);
                break;
            }
            case 583: f[D] = bdbl(0xFFF8000000000000ull | c.fpscr); break;
            case 64: c.cr[(w >> 23) & 7] = u8((c.fpscr >> (28 - 4 * ((w >> 18) & 7))) & 15); break;
            case 40: f[D] = fneg_(f[B]); break;
            case 72: f[D] = f[B]; break;
            case 136: f[D] = fnabs_(f[B]); break;
            case 264: f[D] = fabs_(f[B]); break;
            default: illegal(c, pc, w);
            }
        fp63done:
            if ((w & 1) && ins.primary() == 63) c.setcr1();
            break;
        }
        case 4: {
            const double a0 = f[A], a1 = p1[A], b0 = f[B], b1 = p1[B], c0 = f[C], c1 = p1[C];
            auto set = [&](double x, double y) {
                f[D] = x;
                p1[D] = y;
            };
            auto rs = [](double v) { return rsingle(v); };
            switch (ins.extended(10)) {
            case 0:
            case 32: c.fcmp((w >> 23) & 7, a0, b0); goto psdone;
            case 64:
            case 96: c.fcmp((w >> 23) & 7, a1, b1); goto psdone;
            case 40: set(fneg_(b0), fneg_(b1)); goto psdone;
            case 72: set(b0, b1); goto psdone;
            case 136: set(fnabs_(b0), fnabs_(b1)); goto psdone;
            case 264: set(fabs_(b0), fabs_(b1)); goto psdone;
            case 528: set(a0, b0); goto psdone;
            case 560: set(a0, b1); goto psdone;
            case 592: set(a1, b0); goto psdone;
            case 624: set(a1, b1); goto psdone;
            case 1014: dcbzl(c, eaX()); goto psdone;
            }
            switch (ins.extended(5)) {
            case 10: set(rs(a0 + b1), c1); goto psdone;
            case 11: set(c0, rs(a0 + b1)); goto psdone;
            case 12: set(rs(a0 * c0), rs(a1 * c0)); goto psdone;
            case 13: set(rs(a0 * c1), rs(a1 * c1)); goto psdone;
            case 14: set(rs(fma_(a0, c0, b0)), rs(fma_(a1, c0, b1))); goto psdone;
            case 15: set(rs(fma_(a0, c1, b0)), rs(fma_(a1, c1, b1))); goto psdone;
            case 18: set(rs(a0 / b0), rs(a1 / b1)); goto psdone;
            case 20: set(rs(a0 - b0), rs(a1 - b1)); goto psdone;
            case 21: set(rs(a0 + b0), rs(a1 + b1)); goto psdone;
            case 23: set(fsel(a0, c0, b0), fsel(a1, c1, b1)); goto psdone;
            case 24: set(fres(b0), fres(b1)); goto psdone;
            case 25: set(rs(a0 * c0), rs(a1 * c1)); goto psdone;
            case 26: set(rs(frsqrte(b0)), rs(frsqrte(b1))); goto psdone;
            case 28: set(rs(fma_(a0, c0, -b0)), rs(fma_(a1, c1, -b1))); goto psdone;
            case 29: set(rs(fma_(a0, c0, b0)), rs(fma_(a1, c1, b1))); goto psdone;
            case 30: set(rs(-fma_(a0, c0, -b0)), rs(-fma_(a1, c1, -b1))); goto psdone;
            case 31: set(rs(-fma_(a0, c0, b0)), rs(-fma_(a1, c1, b1))); goto psdone;
            }
            {
                const u32 x6 = (w >> 1) & 0x3F;
                if (x6 == 6 || x6 == 7 || x6 == 38 || x6 == 39) {
                    const bool st = x6 & 1, upd = x6 >= 38;
                    const u32 ea = upd ? r[A] + r[B] : eaX();
                    if (st) psqStore(c, D, ea, (w >> 10) & 1, c.gqr[(w >> 7) & 7]);
                    else psqLoad(c, D, ea, (w >> 10) & 1, c.gqr[(w >> 7) & 7]);
                    if (upd) r[A] = ea;
                    goto psdone;
                }
            }
            illegal(c, pc, w);
        psdone:
            if ((w & 1) && ins.extended(5) >= 10) c.setcr1();
            break;
        }
        default: illegal(c, pc, w);
        }
        pc = next;
    }
}

void call(Ctx& c, u32 target) {
    if (GuestFn fn = lookupFn(target)) fn(c);
    else run(c, target);
}

}  // namespace

u64 g_interpCalls = 0;

// a function whose code changed (code_patch.cpp) or a code's own PowerPC code (codes.cpp)
void interpretFunction(Ctx& c, u32 addr) {
    g_interpCalls++;
    run(c, addr);
}

void interpret(Ctx& c, u32 addr) {
    static bool logged = false;
    static const bool interpLog = envFlag("MGSTT_INTERP_LOG");
    if (!logged || interpLog) {
        logf("interp", "interpreting code at %08X (no recompiled function; lr %08X)", addr, c.lr);
        logged = true;
    }
    g_interpCalls++;
    run(c, addr);
}

}  // namespace rt
