// What the game does round the Codec's own screen and must not do round a live call: a script's black, the world's draw
// packets let go (realtime_codec.cpp).
#include <initializer_list>

#include "../../config/addresses.h"
#include "hle_game_internal.h"
#include "realtime_codec.h"
#include "runtime.h"

namespace rt {
// (511 world draws a frame at the heliport in play,
// 9500 under the live call, piling up over its first 20 s) the codec's opening (7F24AEF0 in PAL) frees every object's
// draw packets (7F123D04): its own screen does not need the world. Live, the world is drawn and they were built again
// every frame without the ones before going. With the live Codec on, the opening keeps them (the original view draws only
// the codec's objects anyway). MGSTT_CODEC_LIVE_KEEP_PACKETS=0: freed as the original.
const u32 kFreePackets = gameSym("FreePackets"), kCodecOpening = gameSym("CodecOpening"),
          kCodecOpeningEnd = gameSym("CodecOpeningEnd");
bool realtimeCodecSkipsFunction(u32 address, const Ctx& context) {
    if (!kFreePackets || address != kFreePackets || !realtimeCodecEnabled()) return false;
    static const bool keep =
        !(rt::envGet("MGSTT_CODEC_LIVE_KEEP_PACKETS") && rt::envGet("MGSTT_CODEC_LIVE_KEEP_PACKETS")[0] == '0');
    if (!keep || context.lr < kCodecOpening || context.lr >= kCodecOpeningEnd) return false;
    logf("codec", "the codec's opening keeps the world's draw packets (lr %08X) vi=%u", context.lr, viRetraceCount());
    return true;
}

// (issue 24) The heliport's script goes to black round Mei Ling's calls, the Codec's own screen standing over it: it
// darkens in a second before the second one, and comes up from black after the first. Live there is no such screen: the
// call went on over nothing, its faces as dark as the game. The command is 25D14B; its option c is the colour it goes to,
// its option i the one it begins at. Neither is found by it where it is a live call's: the area stays as it was.
//  - darkening: the radio's command comes next in the same breath. By the script itself, so that every edition is served;
//    in the whole game only this area does it, twice, the call within 60 bytes
//  - from black: a live call is just over
// MGSTT_CODEC_LIVE_DARK=1: as the script has it (tests).
bool codecDarkens(char option, u32 liveOverAt) {
    static const bool kept = envFlag("MGSTT_CODEC_LIVE_DARK");
    if (kept || !realtimeCodecEnabled() || !gameInPlay()) return false;
    // (the interpreter's state, from the option's own first instructions: lis rX, high; addi rY, rX, low)
    static const u32 state = [] {
        for (u32 i = 0; i < 6; ++i) {
            const u32 high = rd32(addr::kScriptOption + 4 * i);
            if ((high & 0xFC1F0000u) != 0x3C000000u) continue;
            for (u32 k = i + 1; k < 10; ++k)
                if (const u32 low = rd32(addr::kScriptOption + 4 * k);
                    (low & 0xFC000000u) == 0x38000000u && ((low >> 16) & 31u) == ((high >> 21) & 31u))
                    return (high << 16) + u32(s32(s16(low & 0xFFFFu)));
        }
        logf("codec", "live: the script's interpreter was not found: a call's darkness stays");
        return 0u;
    }();
    if (!isMem1(state)) return false;
    const u32 stack = rd32(state + 0xC);
    if (!isMem1(stack)) return false;
    const u32 at = rd32(stack - 4);  // (the command's options, some 13 bytes after its name)
    if (!isMem1(at) && !isVm(at)) return false;
    const auto has = [&](u32 from, std::initializer_list<u8> bytes) {
        for (const u8 b : bytes)
            if (rd8(from++) != b) return false;
        return true;
    };
    const auto within = [&](u32 from, u32 count, std::initializer_list<u8> bytes) {
        for (u32 i = 0; i < count; ++i)
            if (has(from + i, bytes)) return true;
        return false;
    };
    if (!within(at - 24, 28, {0x4B, 0xD1, 0x25})) return false;
    return option == 'i' ? liveOverAt && s32(viRetraceCount() - liveOverAt) < 60 : within(at, 72, {0xCB, 0xCB, 0x4A});
}

}  // namespace rt
