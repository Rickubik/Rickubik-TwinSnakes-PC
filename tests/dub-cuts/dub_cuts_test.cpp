// cl /std:c++20 /EHsc /I game/src/runtime tests/dub-cuts/dub_cuts_test.cpp game/src/runtime/dub_cuts.cpp
// The scenes a dub's demo.dat has with too little sound (dub_cuts.h): which of them a file has, and that a read anywhere
// gives the disc's bytes inside them and the dub's outside, whatever it begins or ends in. No sound of the game is in here.
#include "dub_cuts.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>

#include "bytes.h"

namespace rt {
u32 crcOf(const u8* p, size_t n, u32) { return n == 0x10000 ? le32(p) : 0; }  // (a scene's start is its checksum here)
}  // namespace rt

using namespace rt;

namespace {
int s_checks = 0, s_failures = 0;
void check(bool ok, const std::string& what) {
    s_checks++;
    if (!ok) s_failures++, printf("FAIL %s\n", what.c_str());
}

constexpr u64 kWhole = 426387456;  // the European disc 1's demo.dat, the dub's too
constexpr u64 kChief = 0x0D8EFull * 2048, kChiefEnd = kChief + 8265ull * 2048;
constexpr u32 kChiefCheck = 0x4603850C;

// what a demo.dat with these starts of scenes is taken for
Parts found(const std::map<u64, u32>& starts, u64 size = kWhole, bool reads = true) {
    return dubCutScenes(size, [&](u64 at, u8* to, u32 n) {
        memset(to, 0, n);
        if (const auto it = starts.find(at); it != starts.end())
            for (int i = 0; i < 4; i++) to[i] = u8(it->second >> 8 * i);
        return reads;
    });
}

void whichScenes() {
    const Parts chief = found({{kChief, kChiefCheck}});
    check(chief == Parts{{kChief, kChiefEnd}}, "the DARPA chief's scene alone is the disc's");
    check(found({{kChief, kChiefCheck ^ 1}}).empty(), "a scene put right is the dub's");
    check(found({}).empty(), "another demo.dat has none");
    check(found({{kChief, kChiefCheck}}, kChiefEnd).size() == 1, "a file that ends where the scene does");
    check(found({{kChief, kChiefCheck}}, kChiefEnd - 1).empty(), "a file that ends inside the scene");
    check(found({{kChief, kChiefCheck}}, kWhole, false).empty(), "a file that cannot be read");
    const Parts two = found({{0x00DADull * 2048, 0x451DB400}, {kChief, kChiefCheck}});
    check(two.size() == 2 && two[0].second <= two[1].first, "two scenes, in the file's order");
}

// every byte says where it is from: the disc's odd, the dub's even
u8 byteAt(bool disc, u64 at) { return u8(at * 7 % 127 * 2 + (disc ? 1 : 0)); }

void reads() {
    std::mt19937 random(20);
    const Parts parts{{100, 200}, {200, 260}, {500, 501}, {900, 1000}};
    const auto inside = [&](u64 at) {
        for (const auto& [from, to] : parts)
            if (at >= from && at < to) return true;
        return false;
    };
    for (int k = 0; k < 4000; k++) {
        const u64 at = random() % 1100;
        const u32 n = random() % 700;
        std::vector<u8> got(n + 1, 0xEE);
        u64 next = at;
        bool inOrder = true, whole = true;
        const bool ok = eachPiece(parts, at, n, [&](bool in, u64 from, u32 size) {
            inOrder &= from == next && size > 0 && from + size <= at + n;
            next = from + size;
            for (u32 i = 0; i < size && from + i < at + n; i++) {
                whole &= inside(from + i) == in;
                got[size_t(from - at) + i] = byteAt(in, from + i);
            }
            return true;
        });
        bool right = got[n] == 0xEE;
        for (u32 i = 0; i < n; i++) right &= got[i] == byteAt(inside(at + i), at + i);
        check(ok && inOrder && whole && right && next == at + n,
              "a read at " + std::to_string(at) + ", " + std::to_string(n) + " bytes");
    }
    int pieces = 0;
    const auto count = [&](bool in, u64, u32) { return pieces++, !in; };
    check(eachPiece({}, 5, 10, count) && pieces == 1, "with no such scene a read is one piece");
    check(!eachPiece(parts, 0, 300, count), "a piece that fails is said");
}
}  // namespace

int main() {
    whichScenes();
    reads();
    printf("%d checks, %d failures\n", s_checks, s_failures);
    return s_failures != 0;
}
