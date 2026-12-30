// MODS: the items there are to take, seen from the camera mod's cameras (Modern pickups, Pickup glow, Static pickups). From
// up there and behind him they are small dark things near the floor.
//
// Each frame the game puts an item's models where the item is, +0xBC up of it (they hover; its shadow stays on the floor),
// turned as its angles at +0x250 say (ItemPlaces, called by the item's own ItemUpdate). For that call alone the item is
// higher, or has not turned, and what was there before is put back as it returns: its place, how near he has to be, its time
// and its turning are the game's, on or off. A ceiling keeps it below: nothing goes through one, and what the game hides
// stays hidden.
//
// The glow is the item's own light: the part of it that comes from everywhere (+0x144, 0 to 255), which only its models
// read. It is what the game set and a little more, rising and falling; what the game set goes back before the next frame,
// as the glow is turned off, and before a state is saved.
//
// (tests) MGSTT_PICKUP_LIFT=<n>: how high, in heights of the item; or cycle: 0, 0.5, 1 and 1.5 in turn, 4 s each.
// MGSTT_PICKUPS_LOG=1: each item once, and what is done with it.
#include "pickups.h"

#include "camera.h"
#include "guest_rays.h"
#include "pickup_look.h"
#include "vr/vr.h"

#include <map>

namespace rt {
namespace {
constexpr u32 kAt = 0x230, kHover = 0xBC, kHalf = 0xD0 /* from the foot of its model to its middle */, kTurn = 0x252,
              kLight = 0x144, kRoom = 0x2D0, kSightMarks = 0x10000;

struct Item {
    float at[3] = {}, room = 0,
          shown = 0;  // where the ceiling was looked for, how far it is, how much of the lift it has
    std::array<u32, 3> own{}, ours{};  // its light: the game's, and what is there of ours (own == ours: nothing)
    u32 seen = 0;
};
std::map<u32, Item> s_items;

bool shows() { return (s_inPlay || vr::inPlay()) && cameraPicked() != kCameraGame && !cameraModLent(); }

std::array<u32, 3> light(u32 actor) {
    return {rd32(actor + kLight), rd32(actor + kLight + 4), rd32(actor + kLight + 8)};
}
void light(u32 actor, const std::array<u32, 3>& v) {
    for (u32 i = 0; i < 3; i++) wr32(actor + kLight + 4 * i, v[i]);
}
void giveBack(u32 actor, Item& k) {
    if (k.own != k.ours && light(actor) == k.ours) light(actor, k.own);
    k.own = k.ours = {};
}

float heights() {
    static const char* const asked = envGet("MGSTT_PICKUP_LIFT");
    static const bool cycle = asked && !strcmp(asked, "cycle");
    if (cycle) return .5f * float((tbNow() / kTbClock / 4) % 4);
    return asked ? float(atof(asked)) : kPickupHeights;
}
}  // namespace

void pickupFlagsApply() {
    static const u32 places = gameSym("ItemPlaces");
    for (u32 i = 0; places && i < g_funcCount; i++)
        if (g_funcTable[i].addr == places) g_fnFlags[i] |= kFnPickups;
}

void pickupsSettle() {
    for (auto& [actor, k] : s_items) giveBack(actor, k);
}

bool pickupPlaced(Ctx& c, u32 index) {
    const auto& set = settings::get();
    const u32 actor = c.r[3], vi = viRetraceCount();
    const bool any = (set.modernPickups || set.staticPickups || set.pickupPulse) && shows();
    if (!isMem1(actor) || (!any && s_items.empty())) return false;
    std::erase_if(s_items, [&](auto& i) { return vi - i.second.seen > 600 && (giveBack(i.first, i.second), true); });
    const auto [i, first] = s_items.try_emplace(actor);
    Item& k = i->second;
    giveBack(actor, k);
    if (!any) return s_items.erase(i), false;

    const u32 hover = rd32(actor + kHover);
    const u16 turn = rd16(actor + kTurn);
    const float half = std::clamp(guestFloat(actor + kHalf), 0.f, 400.f);
    if (set.modernPickups) {
        const float at[3] = {guestFloat(actor + kAt), guestFloat(actor + kAt + 4), guestFloat(actor + kAt + 8)};
        const float from[3] = {at[0], at[1] + guestFloat(actor + kHover), at[2]};
        if (first || k.seen + 60 < vi || std::hypot(at[0] - k.at[0], at[1] - k.at[1], at[2] - k.at[2]) > 10 ||
            !((vi + (actor >> 4)) % 120)) {  // (now and then again: a lift's door)
            GuestRays q(c);
            q.map = rd32(actor + kRoom);
            const float to[3] = {from[0], from[1] + 2 * kPickupRoom, from[2]};
            float met[3] = {0, to[1], 0};
            if (q.map && q.between(from, to, kSightMarks)) q.met(met);
            std::copy(at, at + 3, k.at), k.room = met[1] - from[1];
        }
        const float up = pickupLift(half, k.room, heights());
        k.shown = first || k.seen + 60 < vi ? up : k.shown + (up - k.shown) * .15f;
        guestFloat(actor + kHover, guestFloat(actor + kHover) + k.shown);
    }
    if (set.staticPickups) wr16(actor + kTurn, 0);
    if (static const bool log = envFlag("MGSTT_PICKUPS_LOG"); log && first)
        logf("pickup", "%08X at %.0f %.0f %.0f hover %.0f half %.0f: %.0f higher (%.0f free over it), state %u", actor,
             guestFloat(actor + kAt), guestFloat(actor + kAt + 4), guestFloat(actor + kAt + 8),
             std::bit_cast<float>(hover), half, k.shown, k.room, rd32(actor + 0x78));
    g_fnFlags[index] &= u8(~kFnPickups);
    g_funcTable[index].fn(c);
    g_fnFlags[index] |= kFnPickups;
    wr32(actor + kHover, hover), wr16(actor + kTurn, turn);
    if (set.pickupPulse) {
        k.own = light(actor);
        const float more = pickupGlow(double(tbNow()) / double(kTbClock));
        for (size_t n = 0; n < 3; n++)
            k.ours[n] = std::bit_cast<u32>(std::min(std::bit_cast<float>(k.own[n]) + more, 255.f));
        light(actor, k.ours);
    }
    k.seen = vi;
    return true;
}
}  // namespace rt
