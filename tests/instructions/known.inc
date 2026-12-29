// What the helpers must give, from the PowerPC Programming Environments manual: worked out by hand, not from the code.
struct Known {
    const char* what;
    rt::u64 (*run)(rt::Ctx&);
    rt::u64 want;
};
#define ANSWER(text, expression, value) {text, [](rt::Ctx& c) -> rt::u64 { (void)c; return rt::u64(expression); }, value}
static const Known kKnown[] = {
    // integers: division never traps, shifts by 32 to 63 give nothing, the carry of an arithmetic shift is lost ones
    ANSWER("divw -7 by 2 cuts to zero", rt::divw(-7, 2), 0xFFFFFFFDu),
    ANSWER("divwu by zero", rt::divwu(5, 0), 0),
    ANSWER("divwu 0xFFFFFFFF by 2", rt::divwu(0xFFFFFFFFu, 2), 0x7FFFFFFFu),
    ANSWER("slw by 32", rt::slw(1, 32), 0),
    ANSWER("slw by 64 is by 0", rt::slw(1, 64), 1),
    ANSWER("srw by 31", rt::srw(0x80000000u, 31), 1),
    ANSWER("sraw of a negative by 40", rt::sraw(c, 0x80000000u, 40), 0xFFFFFFFFu),
    ANSWER("its carry", (rt::sraw(c, 0x80000000u, 40), c.ca), 1),
    ANSWER("srawi -4 by 1, no carry", (rt::srawi(c, 0xFFFFFFFCu, 1), c.ca), 0),
    ANSWER("srawi -3 by 1, carry", (rt::srawi(c, 0xFFFFFFFDu, 1), c.ca), 1),
    ANSWER("srawi of a positive never carries", (rt::srawi(c, 3, 1), c.ca), 0),
    ANSWER("cntlzw 0", rt::cntlzw(0), 32),
    ANSWER("cntlzw 1", rt::cntlzw(1), 31),
    ANSWER("adde carries through", (c.ca = 1, rt::addeCarry(c, 0xFFFFFFFFu, 0)), 0),
    ANSWER("and out again", (c.ca = 1, rt::addeCarry(c, 0xFFFFFFFFu, 0), c.ca), 1),
    ANSWER("addc without", (rt::addCarry(c, 1, 2), c.ca), 0),
    ANSWER("rotlwi by 0", rt::rotl(0x80000001u, 0), 0x80000001u),
    // the condition register: LT GT EQ SO from the left
    ANSWER("cmpw -1, 1", (c.cmps(0, -1, 1), c.getcr()), 0x80000000u),
    ANSWER("cmplw 0xFFFFFFFF, 1", (c.cmpu(7, 0xFFFFFFFFu, 1), c.getcr()), 0x00000004u),
    ANSWER("the summary overflow is copied", (c.so = 1, c.cmps(1, 3, 3), c.getcr()), 0x03000000u),
    ANSWER("fcmpu with a NaN", (c.fcmp(2, std::numeric_limits<double>::quiet_NaN(), 1), c.getcr()), 0x00100000u),
    ANSWER("fcmpu -0, 0 is equal", (c.fcmp(0, -0.0, 0.0), c.getcr()), 0x20000000u),
    // floats: singles keep every bit through a load and a store, conversions saturate, ties go to even
    ANSWER("lfs of a signaling NaN keeps it", rt::dbits(rt::s2d(0x7FA00000u)), 0x7FF4000000000000ull),
    ANSWER("and stfs gives it back", rt::d2s(rt::s2d(0x7FA00000u)), 0x7FA00000u),
    ANSWER("lfs of the smallest denormal", rt::dbits(rt::s2d(1)), 0x36A0000000000000ull),
    ANSWER("and stfs gives it back too", rt::d2s(rt::s2d(1)), 1),
    ANSWER("fctiw 2.5", rt::fctiw(c, 2.5, false), 2),
    ANSWER("fctiw 3.5", rt::fctiw(c, 3.5, false), 4),
    ANSWER("fctiwz -1.9", rt::fctiw(c, -1.9, true), 0xFFFFFFFFu),
    ANSWER("fctiwz 3e9 saturates", rt::fctiw(c, 3e9, true), 0x7FFFFFFFu),
    ANSWER("fctiwz -3e9 saturates", rt::fctiw(c, -3e9, true), 0x80000000u),
    ANSWER("fctiwz 2^31 itself saturates", rt::fctiw(c, 2147483648.0, true), 0x7FFFFFFFu),
    ANSWER("fctiwz -2^31 fits", rt::fctiw(c, -2147483648.0, true), 0x80000000u),
    ANSWER("fctiwz of a NaN", rt::fctiw(c, std::numeric_limits<double>::quiet_NaN(), true), 0x80000000u),
    ANSWER("fctiw toward plus infinity", (c.fpscr = 2, rt::fctiw(c, 1.1, false)), 2),
    ANSWER("fctiw toward minus infinity", (c.fpscr = 3, rt::fctiw(c, -1.1, false)), 0xFFFFFFFEu),
    ANSWER("fsel takes c for -0", rt::fsel(-0.0, 7, 9) == 7, 1),
    ANSWER("fsel takes b for a NaN", rt::fsel(std::numeric_limits<double>::quiet_NaN(), 7, 9) == 9, 1),
    ANSWER("fres 4", rt::fres(4) == .25, 1),
    ANSWER("frsqrte 4", rt::frsqrte(4) == .5, 1),
    ANSWER("fneg changes the sign of a zero", rt::dbits(rt::fneg_(0.0)), 0x8000000000000000ull),
    // quantized singles: GQR types 4 to 7 are u8, u16, s8, s16; the scale is a power of two
    ANSWER("psq_st u8 saturates", (c.f[1] = 300, c.ps1[1] = -5, rt::psqStoreQ(c, 1, kScratch, false, 4), rt::rd16(kScratch)), 0xFF00u),
    ANSWER("psq_st s16 scaled by 2^8", (c.f[1] = 1.5, c.ps1[1] = -1.5, rt::psqStoreQ(c, 1, kScratch, false, 7 | 8 << 8), rt::rd32(kScratch)), 0x0180FE80u),
    ANSWER("psq_st s8 keeps its two lanes apart", (c.f[1] = 3, c.ps1[1] = -200, rt::psqStoreQ(c, 1, kScratch, false, 6), rt::rd16(kScratch)), 0x0380u),
    ANSWER("psq_st u16 rounds towards zero", (c.f[1] = 2.9, c.ps1[1] = 70000, rt::psqStoreQ(c, 1, kScratch, false, 5), rt::rd32(kScratch)), 0x0002FFFFu),
    ANSWER("psq_l s8 scaled by 2^-1", (rt::wr16(kScratch, 0x04FFu), rt::psqLoadQ(c, 1, kScratch, false, 6u << 16 | 1u << 24), c.f[1] == 2 && c.ps1[1] == -.5), 1),
    ANSWER("psq_l of one leaves 1 in the second", (rt::wr32(kScratch, 0x40000000u), rt::psqLoadQ(c, 1, kScratch, true, 0), c.f[1] == 2 && c.ps1[1] == 1), 1),
    // memory: big-endian, strings fill registers from the left
    ANSWER("a word is big-endian", (rt::wr32(kScratch, 0x11223344u), rt::rd8(kScratch)), 0x11),
    ANSWER("lwbrx", (rt::wr32(kScratch, 0x11223344u), rt::rd32r(kScratch)), 0x44332211u),
    ANSWER("lswi of 5 bytes", (rt::wr32(kScratch, 0x11223344u), rt::wr32(kScratch + 4, 0x55667788u), rt::lswi(c, 31, kScratch, 5), c.r[0]), 0x55000000u),
    ANSWER("dcbz clears its own 32 bytes", (rt::wr32(kScratch + 28, 7), rt::wr32(kScratch + 32, 9), rt::dcbz(c, kScratch + 5), rt::rd32(kScratch + 28) + rt::rd32(kScratch + 32)), 9),
};
#undef ANSWER
