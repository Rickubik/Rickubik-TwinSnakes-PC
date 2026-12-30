// The mission briefing (stage area99a) is shown as a security camera's tape: the room is drawn, copied as a grey picture and
// put up again, and over it come the marks of the tape - 112 lines of the picture out of its place, a pale band and a black
// line that go down it, 112 black lines, one row in two - and the two black bars. Told from the briefing's words, the time
// and the camera's name, which are pieces of their own and stay. (gx_menus.cpp, the setting briefing_clean)
#pragma once

#include <cstdint>

namespace rt::gfx {

struct TapeDraw {  // a flat one
    bool lines = false, quads = false;
    uint32_t count = 0;  // of vertices
    uint32_t wide = 0, tall = 0, format = 0;  // its texture
    bool coloured = false, black = false;  // colours of its own, and the first of them
    float x0 = 0, x1 = 0, y0 = 0, y1 = 0;  // on the screen, -1 to 1
};

class TapeLook {
public:
    void frame() { picture_ = false; }  // another picture begins
    // whether this one is a mark of the tape. Nothing is before the tape's own picture is up
    bool mark(const TapeDraw& d) {
        const bool across = d.x0 <= -.95f && d.x1 >= .95f, down = d.y0 <= -.95f && d.y1 >= .95f;
        if (d.quads && d.count == 4 && d.wide == 512 && d.tall == 448 && d.format == 1 && across && down)
            return picture_ = true, false;
        if (!picture_ || !across) return false;
        if (d.lines) return true;
        if (!d.quads || !d.coloured) return false;
        if (d.count == 4) return d.wide == 8 && d.tall == 8 && d.y1 - d.y0 < 1;  // the band
        return d.count == 8 && d.black && down;  // the bars
    }

private:
    bool picture_ = false;
};

}  // namespace rt::gfx
