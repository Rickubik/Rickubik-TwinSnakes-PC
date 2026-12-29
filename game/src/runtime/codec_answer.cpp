// The calls Snake gets on the Codec: which one waits for an answer - Select, the controller's View, answers it then
// (gfx/menu_events.cpp) - and GAME > GAMEPLAY's choice to have them answered for the player (codec_auto_answer).
//
// The game keeps a call in its codec's daemon (CodecActorTick's actor), alike in every edition:
//   +0x38   the routine it runs, and +0x78 where that one is: 1 while a call rings
//   +0x80   whose call: 1 the codec the player opened, 2 one that is lost if he does not answer, 3 one the game answers
//           for him after a while, 4 and 5 orders, answered at once
//   +0x21C  a script holds the codec back while it is not 0
//   +0x222  bit 0x40: answered. The codec's button (Start + A) sets it, and so does the game for 3 to 5
// That bit is all an answer is: the daemon opens the codec for it in the same frame, live or the game's own screen as
// the player has it (codec_live), and stops the ring. So the choice sets it where the button would have (codec_ring.h).
#include "codec_answer.h"

#include <mutex>

#include "codec_ring.h"
#include "realtime_codec.h"
#include "runtime.h"
#include "settings.h"

namespace rt {
namespace {
constexpr u32 kRuns = 0x38, kAt = 0x78, kWhose = 0x80, kHeldBack = 0x21C, kFlags = 0x222;
constexpr u32 kRings = 1, kAnswered = 0x40;
const u32 kWaiting = gameSym("CodecDialogueParse") + 0x1D8;  // its routine from one conversation to the next

std::mutex s_mutex;  // (the window's thread asks as View is let go)
CodecRing s_ring;
}  // namespace

bool codecCallWaits() {
    const u32 now = viRetraceCount();
    std::lock_guard lock(s_mutex);
    return s_ring.waits(now) || realtimeCodecRings();
}

void codecCallTick(u32 daemon) {
    static const u32 pauseMask = gameSym("PauseMask");
    const u32 flags = rd8(daemon + kFlags);
    CodecRing::In in;
    in.now = viRetraceCount();
    in.whose = rd8(daemon + kWhose);
    in.rings = rd32(daemon + kRuns) == kWaiting && rd32(daemon + kAt) == kRings;
    in.answered = (flags & kAnswered) != 0;
    in.held = !gameInPlay() || gamePaused() || rd32(pauseMask) || rd32(daemon + kHeldBack);
    in.automatic = settings::get().codecAutoAnswer;
    std::lock_guard lock(s_mutex);
    const CodecRing::Out out = s_ring.update(in);
    if (out.answer) wr8(daemon + kFlags, u8(flags | kAnswered));
    if (out.began) logf("codec", "a call rings (type %u) vi=%u", in.whose, in.now);
    if (out.over) logf("codec", "the call no longer rings vi=%u", in.now);
    if (out.answer) logf("codec", "answered for the player (codec_auto_answer) vi=%u", in.now);
}

void codecCallForget() {
    std::lock_guard lock(s_mutex);
    s_ring.forget();
}

}  // namespace rt
