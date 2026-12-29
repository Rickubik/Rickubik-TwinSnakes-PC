// The game module: the guards (the enemy soldiers' brains) - found each retrace in play in the actor lists by their
// update function (symbols.txt GuardBrainUpdate), for the enemy settings and for diagnosis.
//
// A guard's brain is a 0x32E0-byte actor (USA: update 7F38944C); its position floats at +0x30. The alert's phase is
// the status record's +0x13E (0 sneaking, 1 alert, 2 evasion, 3 caution: gameAlertPhase).
// Their sight (GuardSight, hooked; r3 = the senses, r4 = a target's slot): the range is the senses' +0x230, taken each
// tick from one per phase at +0x240, the half angle +0x22C (512 = 45 degrees, 4096 a turn), the facing +0x228; the
// slot holds the target's position, its distance +0x14, its direction +0x18 and the answer +0x1A (0 not seen, 1 a wall
// between, 2 from the range to one and a half: he only wonders, 3 seen: the alert two ticks later).
// The setting enemy_sight: 0 the game's own; 1 adaptive: with the camera mod on, whichever camera is in use at the
// moment (R3 goes round them in play: the guards must not change with it), the guards see half as far again, notice out
// of the corner of the eye from near, and take a moment to be sure - short near, longer far off, crouched, crawling or
// still, shorter running - wondering (2) meanwhile; what they half saw stays with them a few seconds; 2 sharp: more of
// it, with or without the camera mod. (MGSTT_GUARD_CORNER=<units>: how near the corner of the eye works, for the lab)
// They also search longer after an alert: the evasion's and the caution's countdowns (the alert manager's, a tick each)
// run at two thirds of their speed, half when sharp.
// (diagnosis) MGSTT_GUARD_LOG=1: the guards found and every change of the alert's phase, with the alert manager's level.
// (diagnosis) MGSTT_GUARD_POKE="<off>=<s16>[,...]" (hex offsets, decimal values): written into every guard's brain each
// retrace in play - to find which of its words the guard's sight reads.
// (diagnosis) MGSTT_GUARD_DUMP="<off>:<count>": once, the s16 words of every guard's brain from there.
#include "hle_game_internal.h"
#include "gfx/detect_mark.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <vector>

namespace rt {
namespace {

constexpr u32 kLevels = 12, kLevelSize = 0x44;

struct Poke {
    u32 off;
    s16 value;
};
// what a guard makes of Snake, kept by his senses' address
struct Notice {
    u32 senses = 0;
    u32 vi = 0;
    float sure = 0.f;  // 1: he has seen him
    int said = -1;
};
Notice s_notice[64];
Notice& noticeOf(u32 senses) {
    Notice* oldest = &s_notice[0];
    for (auto& n : s_notice) {
        if (n.senses == senses) return n;
        if (n.vi < oldest->vi) oldest = &n;
    }
    *oldest = Notice{senses, viRetraceCount()};
    return *oldest;
}
float rdFloat(u32 a) { return std::bit_cast<float>(rd32(a)); }
std::atomic<float> s_snakeSpeed{0.f};  // on the ground, units a second (he runs at ~4600)
std::atomic<float> s_snakeEyes{0.f};  // the point the guards look for, above his feet

// the setting as it applies: adaptive goes with the camera mod (on for the whole session), not with the camera in use
int sightMode() {
    const int mode = settings::get().enemySight;
    return mode == 1 && !input::cameraModOn() ? 0 : mode;
}

// the player's slot and what stands around it, the same in every edition
u32 snakePoint() {
    static const u32 slot = gameSym("PlayerSlot");
    return slot ? slot - 0xD4 : 0;
}

void snakeMotionTick() {
    static float x = 0.f, z = 0.f;
    static u32 vi = 0;
    static const u32 actorPtr = gameSym("SnakeActorPtr");
    const u32 p = snakePoint(), now = viRetraceCount(), actor = actorPtr ? rd32(actorPtr) : 0;
    if (!p || now == vi) return;
    const float nx = rdFloat(p), nz = rdFloat(p + 8);
    if (now - vi < 10) {
        const float v = std::hypot(nx - x, nz - z) * 60.f / float(now - vi);
        if (v < 20000.f) s_snakeSpeed = s_snakeSpeed.load() + (v - s_snakeSpeed.load()) * 0.2f;
    } else {
        s_snakeSpeed = 0.f;
    }
    if (isMem1(actor) && isMem1(actor + 0x50)) s_snakeEyes = rdFloat(p + 4) - rdFloat(actor + 0x3C);
    x = nx, z = nz, vi = now;
}

std::vector<Poke> parsePokes(const char* s) {
    std::vector<Poke> out;
    while (s && *s) {
        char* end = nullptr;
        const u32 off = u32(strtoul(s, &end, 16));
        if (!end || *end != '=') break;
        const long v = strtol(end + 1, &end, 10);
        out.push_back({off, s16(v)});
        s = end && *end == ',' ? end + 1 : nullptr;
    }
    return out;
}

}  // namespace

// every guard brain in the actor lists (at most 64)
std::vector<u32> guardBrains() {
    std::vector<u32> out;
    static const u32 lists = gameSym("ActorLists"), brain = gameSym("GuardBrainUpdate");
    if (!lists || !brain) return out;
    for (u32 l = 0; l < kLevels; ++l) {
        u32 n = 0;
        for (u32 a = rd32(lists + l * kLevelSize); isMem1(a) && n < 512; a = rd32(a), ++n)
            if (rd32(a + 4) == brain && isMem1(a + 0x32E0 - 4) && out.size() < 64) out.push_back(a);
    }
    return out;
}

void hle_GuardSight(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("GuardSight"));
    if (!orig) fatal("hle_GuardSight: GuardSight is not hooked at its symbols.txt address");
    constexpr u32 kRange = 0x230, kRanges = 0x240, kAngle = 0x22C, kFacing = 0x228, kFlags = 0x324, kOwnSlot = 0x16C;
    const u32 w = c.r[3], t = c.r[4];
    if (static const bool all = envFlag("MGSTT_GUARD_LOG"); all && isMem1(w)) {  // (diagnosis: who asks, once each)
        static std::vector<std::pair<u32, u32>> asked;
        if (const std::pair<u32, u32> one{w, c.lr};
            asked.size() < 200 && std::find(asked.begin(), asked.end(), one) == asked.end()) {
            asked.push_back(one);
            logf("guards",
                 "sight asked: senses %08X target +%X (%08X) from %08X; range %d angle %d facing %d ranges %d %d %d %d",
                 w, t - w, rd32(t), c.lr, s32(rd32(w + kRange)), rd16s(w + kAngle), rd16s(w + kFacing),
                 s32(rd32(w + kRanges)), s32(rd32(w + kRanges + 4)), s32(rd32(w + kRanges + 8)),
                 s32(rd32(w + kRanges + 12)));
        }
    }
    const int mode = sightMode();
    // what he makes of Snake, for the mark on the screen (gfx/detect_mark.cpp): from the slot, once it is answered
    const bool ofSnake = s_inPlay && isMem1(w) && isMem1(w + 0x400) && t == w + kOwnSlot && rd32(t) == snakePoint();
    const auto told = [&](float sure) {
        if (!ofSnake || !settings::get().detectMark) return;
        const float turn = float(rd16s(t + 0x18) & 4095) * 0.0015339808f;  // (from him to Snake)
        gfx::detectNote(w, -std::sin(turn), -std::cos(turn), rd16s(t + 0x1A), sure,
                        float(s32(rd32(t + 0x14))) / std::max(500.f, float(s32(rd32(w + kRange)))));
    };
    if (!mode || !s_inPlay || !isMem1(w) || !isMem1(w + 0x400) || t != w + kOwnSlot || rd32(t) != snakePoint()) {
        orig(c);
        told(-1);
        return;
    }
    const int phase = std::clamp(gameAlertPhase(), 0, 3);
    float more = mode == 2 ? 1.8f : 1.5f;
    if (phase == 1) more = std::min(more, 1.2f);  // (the alert's own range is half as long again already)
    const s32 own = s32(rd32(w + kRanges + u32(phase) * 4));
    const bool ranged = own >= 500 && own <= 20000;
    const s32 range = ranged ? s32(float(own) * more) : s32(rd32(w + kRange));
    if (ranged) wr32(w + kRange, u32(range));

    const u32 lr = c.lr, flags = rd32(w + kFlags);
    const s16 was = rd16s(t + 0x1A);
    orig(c);
    int seen = rd16s(t + 0x1A);
    const s32 dist = s32(rd32(t + 0x14));
    static const s32 cornerTest = rt::envGet("MGSTT_GUARD_CORNER") ? atoi(rt::envGet("MGSTT_GUARD_CORNER")) : 0;
    bool corner = false;
    if (!seen && phase != 1 && dist < (cornerTest ? cornerTest : mode == 2 ? 3500 : 2600)) {  // the corner of the eye
        constexpr s32 kWide = 800;  // 70 degrees
        s32 d = (s32(rd16s(w + kFacing)) - s32(rd16s(t + 0x18))) & 4095;
        if (d > 2048) d = 4096 - d;
        const s16 angle = rd16s(w + kAngle);
        if (d > angle && d <= kWide && angle >= 256 && angle < kWide) {
            wr16(w + kAngle, u16(kWide));
            wr16(t + 0x1A, u16(was)), wr32(w + kFlags, flags);
            c.r[3] = w, c.r[4] = t, c.lr = lr;
            orig(c);
            wr16(w + kAngle, u16(angle));
            seen = rd16s(t + 0x1A);
            corner = seen >= 2;
        }
    }
    auto answer = [&](int v) {
        seen = v;
        wr16(t + 0x1A, u16(v)), wr16(t + 0x1E, u16(v));
    };
    if (seen == 2 && float(dist) > float(range) * 1.2f) answer(0);  // (the farther range has its own edge)

    auto& n = noticeOf(w);
    const u32 vi = viRetraceCount();
    const float dt = std::min(float(vi - n.vi) / 60.f, 0.1f);
    n.vi = vi;
    if (phase == 1) {
        n.sure = seen >= 2 ? 1.f : n.sure;
    } else if (seen == 3) {
        constexpr float kNear = 900.f;
        if (float(dist) <= kNear && !corner) {
            n.sure = 1.f;
        } else {
            const float far = std::clamp((float(dist) - kNear) / std::max(float(range) - kNear, 1.f), 0.f, 1.f);
            float secs = 0.15f + 0.85f * far;
            const float speed = s_snakeSpeed.load();
            const float eyes = s_snakeEyes.load();  // (1002 standing, 751 crouched, 201 crawling)
            if (eyes < 500.f) secs *= 1.7f;
            else if (eyes < 900.f) secs *= 1.3f;
            if (speed > 3000.f) secs *= 0.6f;  // running
            else if (speed < 200.f) secs *= 1.2f;  // still
            if (corner) secs *= 2.f;
            if (phase) secs *= 0.5f;  // (evasion, caution: they are looking for him)
            if (mode == 2) secs *= 0.6f;
            n.sure = std::min(1.f, n.sure + dt / secs);
        }
        if (n.sure < 1.f) answer(2);
    } else if (seen < 2) {
        n.sure = std::max(0.f, n.sure - dt / (phase ? 6.f : 3.f));
    }
    told(n.sure);
    static const bool log = envFlag("MGSTT_GUARD_LOG");
    if (log && n.said != seen) {
        logf("guards", "guard %08X: %d -> %d dist %d of %d%s sure %.2f phase %d speed %.0f eyes %.0f vi=%u", w, n.said,
             seen, dist, range, corner ? " (corner)" : "", double(n.sure), phase, double(s_snakeSpeed.load()),
             double(s_snakeEyes.load()), vi);
        n.said = seen;
    }
}

// the evasion and the caution, longer: every third (sharp: second) tick of the countdown given back
void searchTick() {
    static const u32 mgr = gameSym("AlertManager");
    static s32 last = 0;
    static int lastPhase = 0, ticks = 0;
    const int mode = sightMode(), phase = gameAlertPhase();
    if (!mgr || !mode || (phase != 2 && phase != 3)) {
        lastPhase = 0;
        return;
    }
    const u32 at = mgr + (phase == 2 ? 0x3C : 0x28);
    const s32 left = s32(rd32(at));
    if (phase != lastPhase) {
        lastPhase = phase, ticks = 0;
        logf("guards", "%s: %d ticks, counted at %s speed", phase == 2 ? "evasion" : "caution", left,
             mode == 2 ? "half" : "two thirds of their");
    } else if (left == last - 1 && left > 1 && ++ticks >= (mode == 2 ? 2 : 3)) {
        ticks = 0;
        wr32(at, u32(left + 1));
        last = left + 1;
        return;
    }
    last = left;
}

void guardsTick() {
    if (!s_inPlay) return;
    snakeMotionTick();
    searchTick();
    static const bool log = envFlag("MGSTT_GUARD_LOG");
    static const std::vector<Poke> pokes = parsePokes(rt::envGet("MGSTT_GUARD_POKE"));
    if (!log && pokes.empty() && !rt::envGet("MGSTT_GUARD_DUMP")) return;
    const auto guards = guardBrains();
    static size_t lastCount = ~size_t(0);
    if (log && guards.size() != lastCount) {
        lastCount = guards.size();
        std::string list;
        for (u32 g : guards) {
            char b[64];
            snprintf(b, sizeof b, " %08X(%.0f %.0f %.0f)", g, double(std::bit_cast<float>(rd32(g + 0x30))),
                     double(std::bit_cast<float>(rd32(g + 0x34))), double(std::bit_cast<float>(rd32(g + 0x38))));
            list += b;
        }
        logf("guards", "%zu guards in %s:%s", guards.size(), currentStage().c_str(), list.c_str());
    }
    for (u32 g : guards)
        for (const Poke& p : pokes) wr16(g + p.off, u16(p.value));
    if (static const char* d = rt::envGet("MGSTT_GUARD_DUMP"); d && *d) {
        static bool done = false;
        unsigned off = 0, count = 0;
        if (!done && !guards.empty() && sscanf(d, "%x:%u", &off, &count) == 2) {
            done = true;
            for (u32 g : guards) {
                std::string w;
                for (u32 i = 0; i < count && i < 512; ++i) {
                    char b[12];
                    snprintf(b, sizeof b, " %d", int(rd16s(g + off + i * 2)));
                    w += b;
                }
                logf("guards", "guard %08X +%X:%s", g, off, w.c_str());
            }
        }
    }
    if (log) {
        static int lastPhase = -1;
        static const u32 alertMgr = gameSym("AlertManager");
        const int phase = gameAlertPhase();
        if (phase != lastPhase) {
            logf("guards", "alert phase %d -> %d (alert level %d) vi=%u", lastPhase, phase,
                 alertMgr ? int(s32(rd32(alertMgr + 0x20))) : -1, viRetraceCount());
            lastPhase = phase;
        }
    }
}

}  // namespace rt
