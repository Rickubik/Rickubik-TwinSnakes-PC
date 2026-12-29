// The matrix sums the game does most, done four numbers at a time (guest_math.h), and its cache upkeep, which here is nothing.
//
// The dock has the game itself at two fifths of its thread's time, and a fifth of that in these few functions, each number of a
// matrix taken from the guest's memory on its own. The results are the translated code's to the last bit; what has a number that
// is not a plain one, or lies where one piece of the host's memory does not hold all of it, or writes over what it still has to
// read, goes to the translated code. MGSTT_NATIVE_MATH=0: all of it does. MGSTT_MATH_CHECK=1: both, compared (the lab).
#include "../../config/addresses.h"
#include "guest_math.h"
#include "runtime.h"

namespace rt {
namespace {

bool native() {
    static const bool on = !(envGet("MGSTT_NATIVE_MATH") && envGet("MGSTT_NATIVE_MATH")[0] == '0') && !g_watch;
    return on;
}
// (paired loads and stores in floats: the quantizer the SDK keeps so)
bool floats(const Ctx& c) { return !(c.gqr[0] & 0x00040004u); }

// where the host has these bytes, when they are together and need no page fetched
u8* span(u32 a, u32 bytes, bool write) {
    if (isMem1(a) && isMem1(a + bytes - 1)) return g_base + a;
    if (!isVm(a) || crossesPage(a, bytes)) return nullptr;
    u8* const page = (write ? g_vmWrite : g_vmRead)[(a - kVmStart) >> 12];
    return page ? page + (a & 0xFFF) : nullptr;
}
bool apart(u32 a, u32 n, u32 b, u32 m) { return a + n <= b || b + m <= a; }

GuestFn original(const char* name) {
    const GuestFn fn = lookupOrig(gameSym(name));
    if (!fn) fatal("native math: %s is not hooked at its symbols.txt address", name);
    return fn;
}

// (the lab) the translated code after all, and what it wrote against what was worked out here
bool checking() {
    static const bool on = envFlag("MGSTT_MATH_CHECK");
    return on;
}
void check(const char* name, const u8* at, const u8* ours, u32 bytes) {
    static u64 runs = 0, wrong = 0;
    if (memcmp(at, ours, bytes)) {
        if (wrong++ < 20)
            logf("math", "%s: NOT the translated code's result (%u bytes at offset %u)", name, bytes, u32(at - g_base));
    }
    if (++runs % 1000000 == 0)
        logf("math", "%llu results compared, %llu wrong", (unsigned long long)runs, (unsigned long long)wrong);
}
template <u32 N>
void give(Ctx& c, GuestFn orig, const char* name, u8* to, const u8 (&got)[N]) {
    if (checking()) [[unlikely]] {
        orig(c);
        check(name, to, got, N);
        return;
    }
    memcpy(to, got, N);
}

}  // namespace

// (r3 a matrix of 4 rows, r4 a row, r5 the result)
void hle_RowTimes44(Ctx& c) {
    static const GuestFn orig = original("RowTimes44");
    const u8 *m, *v;
    u8* out;
    u8 got[16];
    if (native() && floats(c) && (m = span(c.r[3], 64, false)) && (v = span(c.r[4], 16, false)) &&
        (out = span(c.r[5], 16, true)) && gmath::rowTimes44(m, v, got))
        return give(c, orig, "RowTimes44", out, got);
    orig(c);
}

// (r3 x r4 into r5, both 4 by 4; it writes while it still reads)
void hle_Mtx44Concat(Ctx& c) {
    static const GuestFn orig = original("Mtx44Concat");
    const u8 *a, *b;
    u8* out;
    u8 got[64];
    if (native() && floats(c) && apart(c.r[5], 64, c.r[3], 64) && apart(c.r[5], 64, c.r[4], 64) &&
        (a = span(c.r[3], 64, false)) && (b = span(c.r[4], 64, false)) && (out = span(c.r[5], 64, true)) &&
        gmath::concat44(a, b, got))
        return give(c, orig, "Mtx44Concat", out, got);
    orig(c);
}

// (r3 x r4 into r5, both 3 rows of 4)
void hle_MtxConcat(Ctx& c) {
    static const GuestFn orig = original("MtxConcat");
    const u8 *a, *b;
    u8* out;
    u8 got[48];
    if (native() && floats(c) && (a = span(c.r[3], 48, false)) && (b = span(c.r[4], 48, false)) &&
        (out = span(c.r[5], 48, true)) && gmath::concat34(a, b, got))
        return give(c, orig, "MtxConcat", out, got);
    orig(c);
}

// (r3 a matrix of 3 rows of 4, r4 a point, r5 the point moved)
void hle_MtxMultVec(Ctx& c) {
    static const GuestFn orig = original("MtxMultVec");
    const u8 *m, *v;
    u8* out;
    u8 got[12];
    if (native() && floats(c) && apart(c.r[5], 12, c.r[3], 48) && (m = span(c.r[3], 48, false)) &&
        (v = span(c.r[4], 12, false)) && (out = span(c.r[5], 12, true)) && gmath::move34(m, v, got))
        return give(c, orig, "MtxMultVec", out, got);
    orig(c);
}

// (r3 + r4 into r5)
void hle_VecAdd(Ctx& c) {
    static const GuestFn orig = original("VecAdd");
    const u8 *a, *b;
    u8* out;
    u8 got[12];
    const auto ready = [&](u32 from) { return from == c.r[5] || apart(from, 12, c.r[5], 12); };
    if (native() && floats(c) && ready(c.r[3]) && ready(c.r[4]) && (a = span(c.r[3], 12, false)) &&
        (b = span(c.r[4], 12, false)) && (out = span(c.r[5], 12, true)) && gmath::add3(a, b, got))
        return give(c, orig, "VecAdd", out, got);
    orig(c);
}

// (r3 into r4, 3 rows of 4)
void hle_MtxCopy(Ctx& c) {
    static const GuestFn orig = original("MtxCopy");
    const u8* from;
    u8* to;
    if (native() && floats(c) && apart(c.r[3], 48, c.r[4], 48) && (from = span(c.r[3], 48, false)) &&
        (to = span(c.r[4], 48, true))) {
        memcpy(to, from, 48);
        return;
    }
    orig(c);
}

// (r3 into r4, 4 by 4, rows for columns)
void hle_Mtx44Transpose(Ctx& c) {
    static const GuestFn orig = original("Mtx44Transpose");
    const u8* from;
    u8* to;
    u8 got[64];
    if (native() && floats(c) && apart(c.r[3], 64, c.r[4], 64) && (from = span(c.r[3], 64, false)) &&
        (to = span(c.r[4], 64, true))) {
        gmath::transpose44(from, got);
        return give(c, orig, "Mtx44Transpose", to, got);
    }
    orig(c);
}

// The box round a set of the game's sprites or cloth: r3 the set. +0xB4 which of its two buffers, +0xB8 those of the points, +0x128
// those of what goes with them, +0xB0 and +0xB2 how many (rows, columns), +0xAE its kind (4 and 5: the points are middles, their
// sizes at +0x18, +8 and +0xA), +0x80 the least corner, +0x90 the greatest.
void hle_BoxOfPoints(Ctx& c) {
    static const GuestFn orig = original("BoxOfPoints");
    const u32 set = c.r[3];
    const auto mine = [&]() -> bool {
        if (!native() || !isMem1(set) || !isMem1(set + 0x1FF)) return false;
        const u32 which = rd32(set + 0xB4);
        if (which > 7) return false;
        const u32 points = rd32(set + 0xB8 + 4 * which), more = rd32(set + 0x128 + 4 * which);
        const s32 count = s32(s16(rd16(set + 0xB2))) * s32(s16(rd16(set + 0xB0)));
        const u32 n = count > 0 ? u32(count) : 0u, bytes = 16 * std::max(n, 1u);
        const u8* const from = n < 0x10000 ? span(points, bytes, false) : nullptr;
        if (!from || !apart(points, bytes, set, 0x200)) return false;
        const s16 kind = s16(rd16(set + 0xAE));
        const bool widen = kind == 4 || kind == 5;
        float margin = 0.f;
        if (widen) {
            if (!isMem1(more) || !isMem1(more + 0x1B)) return false;
            const u32 size = rd32(more + 0x18);
            if (!isMem1(size) || !isMem1(size + 0xB)) return false;
            margin = float(std::max(s16(rd16(size + 8)), s16(rd16(size + 10))));
        }
        u8 least[12], greatest[12];
        if (!gmath::boxOf(from, n, widen, margin, least, greatest)) return false;
        if (checking()) [[unlikely]] {
            orig(c);
            check("BoxOfPoints", g_base + set + 0x80, least, 12),
                check("BoxOfPoints", g_base + set + 0x90, greatest, 12);
            return true;
        }
        memcpy(g_base + set + 0x80, least, 12), memcpy(g_base + set + 0x90, greatest, 12);
        return true;
    };
    if (!mine()) orig(c);
}

// The data cache's lines let go, one by one: there is none here, and the loop ran for every buffer the game was about to fill
void hle_DCInvalidateRange(Ctx&) {}

}  // namespace rt
