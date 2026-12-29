// Europe's 60 FPS cutscene routes (see cut60_route.h). Linked into the PAL module only.
//
// A route starts when the game picks a demo that routes.h lists and a mod's 60-frame demo.dat is
// mounted (file_mods.cpp): the stream player is sent to the replacement stream instead. The route
// is trusted only once every byte of the replacement's first packet has gone by the disc reader and
// its hash matches; until then, and whenever the retrace rate is not about 60 Hz, the player runs as
// on the disc. While a route plays, the player's clock is paced by the retrace clock
// (cutscene_phase.h) instead of jumping in the sound's 30 Hz steps.
#include "cut60_route.h"

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <vector>

#include "cutscene_phase.h"
#include "routes.h"

namespace rt {
namespace {

constexpr u32 kNoTarget = 0xFFFFFFFFu;
// stream player fields
constexpr u32 kPlayerSize = 0x2610u, kPlayerClock = 0x25D8u, kPlayerHead = 0x25E8u, kPlayerNode = 0x25ECu,
              kPlayerRunning = 0x38u;

u32 streamPlayer() {
    static const u32 address = gameSym("DemoStreamPlayer");
    return address;
}

bool inMem1(u32 a, u32 n) { return !(a & 3u) && a >= 0x80000000u && u64(a) + n <= 0x80000000ull + kMem1Mapped; }

u64 fnv1a64(const std::vector<u8>& bytes) {
    u64 h = 0xCBF29CE484222325ull;
    for (u8 b : bytes) h = (h ^ b) * 0x100000001B3ull;
    return h;
}

// Which route is on and whether its first packet arrived intact
struct RouteGate {
    u64 base = 0;  // the mounted demo.dat's offset on the disc
    u32 node = 0;
    unsigned disc = 0;
    bool mounted = false, failed = false;
    size_t seen = 0;
    const Route* route = nullptr;
    std::vector<u8> bytes, coverage;

    void reset() {
        node = 0;
        route = nullptr;
        failed = false;
        seen = 0;
        bytes.clear();
        coverage.clear();
    }
    void mount(unsigned d, u64 b, bool valid) {
        disc = d;
        base = b;
        mounted = d < 2 && valid;
        reset();
    }
    u32 select(unsigned d, u32 subject, u32 source, bool owner) {
        if (subject == node && node) reset();
        if (!mounted || d != disc || !owner || !subject) return source;
        for (auto& r : routes)
            if (r.disc == d && r.original == source) {
                reset();
                route = &r;
                node = subject;
                bytes.resize(r.size);
                coverage.resize(r.size);
                return r.selected;
            }
        return source;
    }
    // a disc read: the part of it inside the route's first packet is kept, and checked once all of it is in
    void transfer(unsigned d, u64 pos, const u8* data, size_t n) {
        if (!mounted || d != disc || !route || !node || failed || !data || !n || pos > UINT64_MAX - n) return;
        const u64 start = base + route->offset, end = start + route->size;
        const u64 lo = std::max(pos, start), hi = std::min(pos + n, end);
        const size_t before = seen;
        for (u64 a = lo; a < hi; ++a) {
            const size_t i = size_t(a - start);
            const u8 b = data[a - pos];
            if (coverage[i]) {
                if (bytes[i] != b) {
                    failed = true;
                    return;
                }
                continue;
            }
            coverage[i] = 1;
            bytes[i] = b;
            ++seen;
        }
        if (before < route->size && seen == route->size && fnv1a64(bytes) != route->hash) failed = true;
    }
    bool verified() const { return mounted && node && route && !failed && seen == route->size; }
};

struct Playback {
    u32 owner = 0, node = 0, disc = 0, clockKind = 0;
    bool bound = false;
    MgsCutscenePhase phase{};
};

std::mutex s_mutex;
RouteGate s_gate;
Playback s_play;
u32 s_visual = kNoTarget;  // the paced clock, or kNoTarget

void resetPlayback() {
    s_play = Playback{};
    s_visual = kNoTarget;
}

bool sixtyHz(double hz) { return hz >= 59.0 && hz <= 61.0; }

bool active() {
    return s_gate.verified() && s_play.bound && s_play.owner && s_play.node == s_gate.node &&
           unsigned(discNumber()) == s_gate.disc && peekGuest32(streamPlayer()) == s_play.owner &&
           peekGuest32(s_play.owner + kPlayerNode) == s_play.node &&
           (s_play.clockKind == kCut60ClockDivided || s_play.clockKind == kCut60ClockQueried) && sixtyHz(viRate()) &&
           s_visual != kNoTarget && s_gate.route && s_visual <= s_gate.route->lastFrame;
}

}  // namespace

void cut60Event(u32 kind, u32 subject, u32 value) {
    std::lock_guard lock(s_mutex);
    const u32 disc = u32(discNumber());
    if (s_play.node && s_play.disc != disc) {
        s_gate.reset();
        resetPlayback();
    }
    switch (kind) {
    case kCut60Select:
        if ((value >> 24) == 6 && inMem1(subject, 64)) {
            resetPlayback();
            s_play.disc = disc;
            s_play.node = subject;
        }
        break;
    case kCut60Attach:
        if (s_play.node && value == s_play.node && inMem1(subject, kPlayerSize) &&
            peekGuest32(subject + kPlayerNode) == value) {
            s_play.owner = subject;
            s_play.bound = true;
        }
        break;
    case kCut60ClockDivided:
    case kCut60ClockQueried:
    case kCut60ClockScaled:
        if (s_play.bound && subject == s_play.owner) {
            s_play.clockKind = kind;
            s_visual = kNoTarget;
            if (kind != kCut60ClockScaled && sixtyHz(viRate()) && inMem1(s_play.owner, kPlayerSize) &&
                peekGuest32(s_play.owner + kPlayerNode) == s_play.node &&
                peekGuest32(s_play.owner + kPlayerClock) == value && s32(value) >= 0) {
                u32 target = kNoTarget;
                if (!mgs_cutscene_phase_update(&s_play.phase, viRetraceCount(), value, &target)) target = kNoTarget;
                s_visual = target;
            }
        }
        break;
    case kCut60End:
    case kCut60Stop:
        if ((kind == kCut60End && subject == s_play.owner) ||
            (kind == kCut60Stop && s_play.owner && subject == s_play.owner + 0x30u)) {
            s_gate.reset();
            resetPlayback();
        }
        break;
    default:
        break;
    }
}

void cut60Mount(unsigned disc, u64 base, bool valid) {
    std::lock_guard lock(s_mutex);
    s_gate.mount(disc, base, valid);
    resetPlayback();
    if (valid) logf("cut60", "mount disc=%u base=%llx", disc + 1, (unsigned long long)base);
}

void cut60Transfer(u64 pos, const u8* data, u32 len) {
    std::lock_guard lock(s_mutex);
    const bool before = s_gate.verified();
    s_gate.transfer(unsigned(discNumber()), pos, data, len);
    if (!before && s_gate.verified()) logf("cut60", "route verified: %zu bytes of its first packet", s_gate.seen);
    if (s_gate.failed) s_visual = kNoTarget;
}

u32 cut60SelectStream(u32 node, u32 source) {
    std::lock_guard lock(s_mutex);
    const u32 owner = peekGuest32(streamPlayer());
    const u32 selected = s_gate.select(unsigned(discNumber()), node, source,
                                       inMem1(owner, kPlayerSize) && inMem1(node, 64));
    if (selected != source) logf("cut60", "redirect %08x -> %08x owner=%08x", source, selected, owner);
    return selected;
}

u32 cut60RouteArg(u32 original) {
    std::lock_guard lock(s_mutex);
    return active() ? 1u : original;
}

bool cut60RouteActive() {
    std::lock_guard lock(s_mutex);
    return active();
}

u32 cut60DecodeLead(u32 owner, u32 pts) {
    std::lock_guard lock(s_mutex);
    return active() && owner == s_play.owner ? pts + 1u : pts + 6u;
}

u32 cut60VisualClock(u32 owner, u32 clock) {
    std::lock_guard lock(s_mutex);
    const int64_t off = int64_t(s_visual) - clock;
    if (active() && owner == s_play.owner && peekGuest32(owner + kPlayerClock) == clock && off >= -6 && off <= 6)
        return s_visual;
    return clock;
}

// The frame to show: while a route plays and the player has no frame of its own to show, it keeps the
// decoded head as long as the head is not behind the paced clock and the clock is within the route
u64 cut60HoldFrame(u32 owner, u32 normal, u32 pts) {
    std::lock_guard lock(s_mutex);
    const u64 unchanged = (u64(normal) << 32) | pts;
    if (!active() || owner != s_play.owner || normal || !peekGuest32(owner + kPlayerRunning)) return unchanged;
    const u32 head = peekGuest32(owner + kPlayerHead);
    if (head < 0x80000000u + 8u || !inMem1(head - 8u, 12u)) return unchanged;
    const u32 headPts = peekGuest32(head - 8u);
    if (s_visual > s_gate.route->lastFrame || headPts < s_visual) return unchanged;
    return (u64(1) << 32) | headPts;
}

}  // namespace rt
