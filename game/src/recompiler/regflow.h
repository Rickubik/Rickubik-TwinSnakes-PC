// Which cached registers a generated function has to hand over at each of its sync points.
//
// The emitter keeps the guest's registers in locals and marks the places where the Ctx must be
// right ("@F@": locals to the Ctx) or may have changed ("@R@": the Ctx to locals). Handing over
// every register at every mark is correct but mostly wasted. Two facts are enough to do less, and
// neither assumes anything about the functions called:
//
//   changed   a register not assigned since the last mark still equals its place in the Ctx, so
//             writing it again stores the value already there;
//   needed    a register that is assigned before it is next read (by the code or by a later
//             write-back) does not have to be read back.
//
// The Ctx therefore holds the same values at every mark as with the full set.
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <string>
#include <vector>

namespace regflow {

// The GPRs (rN), the FPRs (fN) and the paired singles' second lanes (pN)
struct Regs {
    std::array<uint32_t, 3> bits{};

    bool empty() const { return !(bits[0] | bits[1] | bits[2]); }
    bool operator==(const Regs& o) const { return bits == o.bits; }
    void add(int bank, uint32_t n) { bits[size_t(bank)] |= 1u << n; }
    bool has(int bank, uint32_t n) const { return bits[size_t(bank)] >> n & 1; }
    bool merge(const Regs& o) {  // true: grew
        bool grew = false;
        for (size_t i = 0; i < bits.size(); i++) {
            grew |= (o.bits[i] & ~bits[i]) != 0;
            bits[i] |= o.bits[i];
        }
        return grew;
    }
    int count() const { return std::popcount(bits[0]) + std::popcount(bits[1]) + std::popcount(bits[2]); }
    Regs without(const Regs& o) const {
        Regs r = *this;
        for (size_t i = 0; i < bits.size(); i++) r.bits[i] &= ~o.bits[i];
        return r;
    }
};

struct Plan {
    Regs entry;               // read from the Ctx when the function starts
    std::vector<Regs> marks;  // one per mark, in the text's order: what to write back or read back
};

// The bank of a local's prefix letter, or -1
int bank(char letter);

// body: a function's statements with its registers as locals; start: the label it begins at (empty:
// its first statement). False: it holds a construct this does
// not follow (a loop statement, a label it cannot find); the caller keeps the full sets.
bool plan(const std::string& body, const std::string& start, Plan& out);

}  // namespace regflow
