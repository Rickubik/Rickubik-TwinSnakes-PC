// A voiced Codec call: its text kept in step with the voice when a frame comes late.
//
// While the voice plays, the codec's actor asks once a frame whether one of the voice's captions is on (the USA
// module's 7F1920E8, from its steps 5 and 25), and each change from no to yes takes the script's next line. Between two
// captions there may be no more than 14 of the clock's 300 a second, or none: a frame longer than that - 12 ms at the
// scene library's x4, 47 ms at x1 - sees yes before it and yes after it. The text is then a line behind the voice and,
// the voice over, the last line waits for a button: for ever, in the DEMO THEATER (THE SNOWFIELD at x4, 24/12).
// So what came on is counted in the reader's own list, and the changes the actor missed are given to it, one by one.
#include <algorithm>
#include <atomic>
#include <cstdlib>

#include "runtime.h"
#include "realtime_codec.h"

namespace rt {

// Whose caption it is: the live call's card shows him (gfx/gx_stream.cpp). The mouths alone do not say: Deepthroat's
// face is static, it moves all the time, and the card stayed with him while Snake answered.
static std::atomic<int> s_speaker{-1};
int codecSpeaker() { return s_speaker.load(); }
void codecSpeakerForget() { s_speaker = -1; }

// hooks.txt, after each of the two questions: on = the game's answer, readerVar = where the module keeps the captions'
// reader, actor = the codec's
u32 codecLineDue(u32 on, u32 readerVar, u32 actor) {
    static u32 reader = 0, at = 0;  // as of the last look: the reader, the caption it stood at
    static bool wasOn = false;      // and whether that one was on already
    static int due = 0;             // came on, and the actor has not been told
    // the reader: +3C the caption that is on or comes next (0: none left), +40 the list's end, +50 the list;
    // a caption: its start, its end, who speaks, its size
    const u32 r = rd32(readerVar);
    if (!isMem1(r) || !isMem1(r + 0x50)) {
        reader = 0;
        due = 0;
        return on;
    }
    const u32 first = r + 0x50, end = rd32(r + 0x40), next = rd32(r + 0x3C), now = next ? next : end;
    if (on && isMem1(next) && isMem1(next + 12)) {
        constexpr u32 kSnake = 0xB7F564;  // (his name's code, on every disc; 0: the caption says no one)
        const u32 who = rd32(next + 8) & 0xFFFFFFu;
        s_speaker = who ? int(who == kSnake) : -1;
    }
    const auto steps = [&](u32 from) {  // from a caption to the one it stands at now; -1: not on the way
        u32 c = from;
        for (int n = 0; c >= first && c <= end && n < 512; n++) {
            if (c == now) return n;
            if (c == end || !isMem1(c + 12)) break;
            const u32 size = rd32(c + 12);
            if (size < 16 || size > end - c) break;
            c += size;
        }
        return -1;
    };
    const bool told = rd32(actor + 0x184) != 0;  // (the actor's note of the last answer)
    // (lab) MGSTT_CODEC_LATE: every third gap goes by unseen, as in a frame that long. 1: the game's own answers;
    // 2: with the count
    if (static const int late = rt::envGet("MGSTT_CODEC_LATE") ? atoi(rt::envGet("MGSTT_CODEC_LATE")) : 0; late) {
        if (!on && told && steps(first) % 3 == 2) return 1;
        if (late == 1) return on;
    }
    int came = reader == r ? steps(at) : -1;
    if (came >= 0) {
        came += int(on != 0) - int(wasOn);
    } else {  // another voice's list
        due = 0;
        came = std::max(steps(first), 0) + int(on != 0);
    }
    reader = r;
    at = now;
    wasOn = on != 0;
    due += std::max(came, 0);
    if (!due) return on;
    if (told) {  // (yes was the last answer: the change comes first)
        logf("codec", "a frame longer than the gap between two captions: %d line%s behind the voice, caught up", due,
             due == 1 ? "" : "s");
        return 0;
    }
    due--;
    return 1;
}

}  // namespace rt
