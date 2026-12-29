// The words over a VR mission in play - the limit and the time, how many targets are down, what a weapon of the others' has
// left (vr/vr_core.cpp says which, and where on the disc's screen) - in the letters of the port's own windows, as fine as
// the window. The digits each take the same room: a time that runs stands still.
#include "../runtime.h"
#include "../vr/vr.h"
#include "vr_canvas.h"

#include <string>
#include <vector>

namespace rt::gfx {
using namespace vrui;

// menu_letters.cpp, each frame, under the port's own windows
void vrHudDraw() {
    if (!vr::inPlay()) return;
    const std::vector<vr::HudLine> lines = vr::hudLines();
    if (lines.empty()) return;
    constexpr float kSize = 38, kWide = 1920.f / 640, kHigh = 1080.f / 448;  // (the disc's words are placed in 640x448)
    const Canvas c = canvas();
    const float cell = c.width("0", kSize);
    for (const auto& l : lines) {
        float x = float(l.x) * kWide;
        const float y = float(l.y) * kHigh + kSize / 2;
        const Rgb colour{int(l.color >> 16 & 255), int(l.color >> 8 & 255), int(l.color & 255)};
        for (size_t i = 0; i < l.text.size();) {
            size_t n = 1;
            while (i + n < l.text.size() && (u8(l.text[i + n]) & 0xC0) == 0x80) n++;
            const std::string one = l.text.substr(i, n);
            const bool digit = one[0] >= '0' && one[0] <= '9';
            const float w = one == " " ? cell * .62f
                            : digit    ? cell
                                       : c.width(one, kSize),
                        at = digit ? x + (cell - c.width(one, kSize)) / 2 : x;
            for (const auto& [dx, dy] : {std::pair{-1.5f, 0.f}, {1.5f, 0.f}, {0.f, -1.5f}, {0.f, 1.5f}})
                c.dl->AddText(c.font, kSize * c.k, {c.o.x + (at + dx) * c.k, c.o.y + (y + dy) * c.k - kSize * c.k / 2},
                              IM_COL32(0, 0, 0, 120), one.c_str());
            c.text(one, at, y, kSize, colour, 1, -1);
            x += w;
            i += n;
        }
    }
}

}  // namespace rt::gfx
