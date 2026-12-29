// The game module: the weapon wheel. Held up with the D-pad's weapons direction (or a button or key of its own), pointed at
// with the stick; wheel_core.h has the hand's part of it, this is the game's:
//  - in it are the weapons the game's own window would list (rounds in it, or one that may be held empty), in the player's
//    order, with the game's names, pictures (gfx/wheel_draw.cpp) and rounds. One he may not have in his hand where he is -
//    the game's own check - is dim and cannot be taken
//  - it is up only where the game's window could be, and goes when that would: a call, the pause, a scene, the game taking
//    him (doors, falls), a weapon raised. And when he is hit: at once, nothing taken, the hit as it is
//  - a weapon is taken with the game's own function, in its own time: his next frame
//  - behind it the game goes at two fifths of its pace, for four seconds at most; each second with it down gives one back.
//    The retraces come slower, all else - the sound, the disc, the picture's size - stays. Not in a VR mission (they are
//    timed) nor under a live call (its voices are not). Whatever ends the wheel ends it too, in the same retrace
// MGSTT_WHEEL_LOG=1: a line each time it opens, points elsewhere, closes. MGSTT_WHEEL_SLOW=0: never slowly.
#include "weapon_wheel.h"

#include "guest_peek.h"
#include "hle_game_internal.h"
#include "vr/vr.h"
#include "wheel_core.h"

#include <cstdlib>
#include <utility>

namespace rt::wheel {
namespace {
constexpr u32 kLifeNow = 0x11E, kWeaponNow = 0x128;  // the status record: s16
constexpr u32 kMayBeEmpty = 0x4000, kNoCount = 0x8000;  // WeaponFlags
constexpr u32 kOpens = 0x15, kMoves = 0x17, kTakes = 0x14;  // the window's own sounds
constexpr u32 kFreshPress = 0x1000000;  // HudWindowFlags: thrown off his feet, till a window's button is pressed anew
constexpr int kLongest = 4000,
              kAgain = 600;  // ms of it slowly, given back one for one while it is down; the least to begin with

struct Game {
    u32 status = gameSym("ViewMode"), windows = gameSym("HudWindowFlags"), pause = gameSym("PauseMask"),
        ammo = gameSym("WeaponAmmoPtr"), most = gameSym("WeaponAmmoMaxPtr"), set = gameSym("SetWeapon"),
        refuses = gameSym("WeaponMayHold"), names = gameSym("WeaponNames"), flags = gameSym("WeaponFlags"),
        sound = gameSym("MenuSe");
    bool whole = status && windows && pause && ammo && most && set && refuses && names && flags && sound;
};
const Game& game() {
    static const Game g;
    return g;
}

WheelCore s_core;
Look s_look;
int s_take = 0;  // the slot taken, till his next frame
u32 s_sound = 0;  // the same
int s_life = 0;
bool s_held = false, s_seen = false;  // the hold is down; his weapons were looked at since it is
char s_names[22][16];

bool logs() {
    static const bool on = envFlag("MGSTT_WHEEL_LOG");
    return on;
}

// --- its slow motion ---
bool s_slow = false;
int s_left = kLongest;  // ms
u64 s_slowAt = 0;  // when s_left was counted last
void slow(bool on) {
    if (on == s_slow) return;
    s_slow = on;
    const int whole = settings::appliedFps(settings::get().fps);
    viSetRate(on ? whole * 2 / 5 : whole);
}
void slowTick(bool open, u64 now) {
    static const bool allowed = !(rt::envGet("MGSTT_WHEEL_SLOW") && rt::envGet("MGSTT_WHEEL_SLOW")[0] == '0');
    const int gone = int(std::min<u64>(now - s_slowAt, 1000));
    s_slowAt = now;
    if (s_slow) s_left = std::max(0, s_left - gone);
    else if (!open) s_left = std::min(kLongest, s_left + gone);
    slow(open && allowed && s_left > 0 && (s_slow || s_left >= kAgain) && !vr::inPlay() && !realtimeCodecHudActive());
}

// Seen through his own eyes L and R lean, and the game's windows stay shut; not so through the sight of a weapon that is
// all sight in his hand (the PSG1s, the Stinger): the status there has the weapon raised, and no aim
bool leans() {
    if (!firstPersonAim()) return false;
    const u32 lo = rd32(game().status);
    return lo & 0x6000000 || !(lo & 0x800);
}
// The game's window does not open, or closes, in all of these
bool here() {
    const Game& g = game();
    if (!g.whole || !inHand() || !gfx::frameHadWorld() || codecOpen() || gamePaused() || gfx::menuOpen() ||
        hudWindowSide() || leans())
        return false;
    if (vr::inPlay() && (vr::otherPlayer() || !vr::running())) return false;
    const u32 hi = rd32(g.status - 4), lo = rd32(g.status), windows = rd32(g.windows);
    if (hi & 1 || lo & (0x2080 | 0x2000000) || (windows | rd32(g.windows + 4)) & (0x201 | 0x10000)) return false;
    return !(rd32(g.pause) & 2) && statusRecord();
}

const char* nameOf(int slot) {
    char now[16] = {};
    u32 at = 0;
    if (guestPeek(game().names + 4 * u32(slot), &at, 4) && (at = __builtin_bswap32(at)) && guestPeek(at, now, 15)) {
        char* to = s_names[slot];
        int n = 0;
        for (const char* c = now; *c && n < 15; c++)
            if (*c >= ' ' && *c < 127) to[n++] = *c;
        to[n] = 0;
    }
    if (!s_names[slot][0])
        for (const auto& w : cheats::kWeapons)
            if (w.slot == slot) snprintf(s_names[slot], sizeof s_names[slot], "%s", w.label);
    return s_names[slot];
}
}  // namespace

const Look& look() { return s_look; }
bool up() { return s_look.up; }
bool slowed() { return s_slow; }
bool wanted() {
    return settings::get().weaponWheel && game().whole && !leans() && !(vr::inPlay() && vr::otherPlayer());
}

Order order() {
    Order o{};
    size_t n = 0;
    const auto add = [&](int slot) {
        if (n < o.size() && std::find(kUsual.begin(), kUsual.end(), slot) != kUsual.end() &&
            std::find(o.begin(), o.begin() + n, slot) == o.begin() + n)
            o[n++] = slot;
    };
    const std::string& set = settings::get().wheelOrder;
    for (size_t at = 0; at < set.size();) {
        add(atoi(set.c_str() + at));
        const size_t comma = set.find(',', at);
        at = comma == std::string::npos ? set.size() : comma + 1;
    }
    for (int slot : kUsual) add(slot);
    return o;
}
void setOrder(const Order& o) {
    std::string& set = settings::get().wheelOrder;
    set.clear();
    if (o == kUsual) return;
    for (int slot : o) set += (set.empty() ? "" : ",") + std::to_string(slot);
}

bool hand(const Hand& h) {
    const u64 now = SDL_GetTicks();
    if (!settings::get().weaponWheel || !game().whole) {
        if (s_look.size > 0 || s_slow) forget();
        return false;
    }
    if (h.held && !s_held) s_seen = false;
    s_held = h.held;
    const u32 rec = statusRecord();
    const int life = rec ? rd16s(rec + kLifeNow) : 0;
    WheelCore::In in;
    in.ms = now;
    in.held = h.held;
    in.may = !h.gone && life > 0 && s_seen && here();
    // (hit, or knocked off his feet)
    in.hurt = s_look.up && (life < s_life || rd32(game().status) & 0x600);
    in.x = h.x, in.y = h.y, in.pointer = h.pointer, in.step = h.step, in.take = h.take;
    in.count = s_look.count, in.now = s_look.now;
    in.may_take = 0;
    for (int i = 0; i < s_look.count; i++) in.may_take |= u32(s_look.cards[i].may) << i;
    s_life = life;
    const auto out = s_core.update(in);
    s_look.up = out.up, s_look.size = out.size;
    if (out.up || out.closed == WheelCore::kChosen) s_look.lit = out.lit;
    else if (out.closed) s_look.lit = -1;
    if (out.opened) s_sound = kOpens;
    if (out.moved) s_sound = kMoves;
    if (out.chosen >= 0) s_take = s_look.cards[out.chosen].slot, s_sound = kTakes;
    slowTick(out.up, now);
    if (logs()) {
        static const char* const kWhy[] = {"", "taken", "kept", "ended", "hit"};
        if (out.opened)
            logf("wheel", "open: %d weapons, %d in his hand%s, vi=%u", s_look.count,
                 s_look.now >= 0 ? s_look.cards[s_look.now].slot : 0, s_slow ? ", slowly" : "", viRetraceCount());
        if (out.moved)
            logf("wheel", "points at %d (%s)%s", s_look.cards[out.lit].slot, s_look.cards[out.lit].name,
                 s_look.cards[out.lit].may ? "" : ", not here");
        if (out.closed)
            logf("wheel", "closed: %s%s%s, vi=%u", kWhy[out.closed], out.chosen >= 0 ? " " : "",
                 out.chosen >= 0 ? s_look.cards[out.chosen].name : "", viRetraceCount());
    }
    return out.sticks;
}

void frame(Ctx& c, u32) {
    const Game& g = game();
    if (!g.whole || !settings::get().weaponWheel) return;
    if (const u32 id = std::exchange(s_sound, 0)) cardGuestCall(c, g.sound, {0x20, 0x3F, id});
    if (const u32 windows = rd32(g.windows); s_look.up && windows & kFreshPress)
        wr32(g.windows, windows & ~kFreshPress);  // (as the window does)
    const u32 rec = statusRecord(), ammo = rd32(g.ammo), most = rd32(g.most);
    if (const int slot = std::exchange(s_take, 0); slot && rec && rd16s(rec + kWeaponNow) != slot) {
        if (!cardGuestCall(c, g.refuses, {u32(slot)})) {
            cardGuestCall(c, g.set, {u32(slot)});
            if (logs()) logf("wheel", "in his hand: %d", rd16s(rec + kWeaponNow));
        }
    }
    if (!s_held && s_look.size <= 0) return;
    if (!s_look.up && s_look.size > 0) return;  // (going: as it was)
    if (!rec || !isMem1(ammo) || !isMem1(most)) return;
    const int inHandNow = rd16s(rec + kWeaponNow);
    int n = 0;
    s_look.now = -1;
    for (int slot : order()) {
        u32 flags = 0;
        guestPeek(g.flags + 4 * u32(slot), &flags, 4);
        flags = __builtin_bswap32(flags);
        const int has = rd16s(ammo + 2 * u32(slot));
        if (has < 0 || (!has && !(flags & kMayBeEmpty))) continue;
        Card& card = s_look.cards[n];
        if (card.slot != slot || !s_seen) card.slot = slot, snprintf(card.name, sizeof card.name, "%s", nameOf(slot));
        card.ammo = has, card.most = rd16s(most + 2 * u32(slot)), card.counted = !(flags & kNoCount);
        card.may = slot == inHandNow || !cardGuestCall(c, g.refuses, {u32(slot)});
        if (slot == inHandNow) s_look.now = n;
        n++;
    }
    s_look.count = n;
    s_seen = true;
}

void forget() {
    s_core.forget();
    s_look = {};
    s_take = 0, s_sound = 0, s_held = s_seen = false;
    slow(false);
}
}  // namespace rt::wheel
