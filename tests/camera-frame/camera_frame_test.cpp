// The geometry that keeps Snake in the picture (camera_frame.h)
#include "../../game/src/runtime/camera_frame.h"

#include <cstdio>

using namespace rt;
static int s_bad = 0, s_all = 0;
static void check(const char* what, bool ok) {
    s_all++;
    if (!ok) s_bad++, std::printf("FAIL %s\n", what);
}
static bool near(float a, float b, float by = 0.01f) { return std::fabs(a - b) <= by; }

int main() {
    // beside: nothing to do inside the share, the rest of the way outside it, the same to either side
    check("inside",
          towardHim(450, 1800, .5f) == 0 && towardHim(-450, 1800, .5f) == 0 && towardHim(900, 1800, .5f) == 0);
    check("outside, right", near(towardHim(800, 933, .5f), 333.5f));
    check("outside, left", near(towardHim(-800, 933, .5f), -333.5f));
    check("he is inside after it", near(800 - towardHim(800, 933, .5f), 933 * .5f));
    check("the share in 16:9 and wider", besideShare(1.2f) == .5f && besideShare(.9f) == .5f);
    check("the share in 4:3", near(besideShare(1.6f) * 1.6f, .6f) && besideShare(1.6f) < .5f);
    check("no projection yet", besideShare(0.f) == .5f);
    check("right behind him: not all the way", towardHim(30, 5, .5f) == 0 && near(towardHim(200, 5, .5f), 150));
    for (float off = -3000; off <= 3000; off += 7) {  // (no jumps: a little further beside, a little further to go)
        const float a = towardHim(off, 1200, .5f), b = towardHim(off + 7, 1200, .5f);
        if (b < a || b - a > 7.01f) {
            check("towardHim has no jumps", false);
            break;
        }
    }
    // a wall beside it: the camera turns to him, by what is missing and no more
    check("no turn inside the share", turnToHim(450, 1800, .5f) == 0 && turnToHim(-900, 1800, .5f) == 0);
    for (float off = 700; off <= 2400; off += 100) {
        const float t = turnToHim(off, 1200, .5f), at = std::atan2(off, 1200.f) - t;
        if (t <= 0.f || (std::tan(at) > .501f && t < .784f) || !near(turnToHim(-off, 1200, .5f), -t)) {
            check("turned, he is at the share", false);
            break;
        }
    }
    check("half a right angle at the most",
          near(turnToHim(5000, 5, .375f), .785f) && near(turnToHim(-5000, 5, .375f), -.785f));
    // below: over the shoulder with room (1087 over his place, 1746 behind; the point 650 over it) his chest is 7 degrees low
    check("with room", near(belowMiddle(1087 - 400, 1746, 1087 - 650, 1746), .130f));
    // the hangar's gate behind him: 50 degrees down to him, the camera looking 20.7 down
    const float low = belowMiddle(1180 - 400, 653, 215, 587);
    check("the gate behind him: out of the picture", low > .47f);
    const float rise = lookLower(215, 587, low - .274f);
    check("and in it again", near(belowMiddle(1180 - 400, 653, rise, 587), .274f));
    check("never a look up", rise > 215);
    // straight over his head
    const float over = lookLower(159, 227, belowMiddle(1509 - 400, 227, 159, 227) - .274f);
    check("over his head: down at him", near(std::atan2(over, 227.f), std::atan2(1109.f, 227.f) - .274f));
    check("75 degrees at the most", near(std::atan2(lookLower(100, 10, 3.f), 10.f), 1.31f));
    check("nothing to do, nothing done",
          lookLower(215, 587, 0) == 215 && lookLower(215, 587, -.3f) == 215 && lookLower(-120, 587, -1) == -120);
    for (float d = 0; d < 1.5f; d += .01f)
        if (lookLower(215, 587, d + .01f) < lookLower(215, 587, d)) {
            check("lookLower grows", false);
            break;
        }
    std::printf("%d of %d\n", s_all - s_bad, s_all);
    return s_bad != 0;
}
