// What the menu's letters (menu_letters.cpp), the keys that open it (menu_events.cpp) and the menu's window (menu_draw.cpp) share.
#pragma once
#include "detect_mark.h"
#include "menu_internal.h"
#include "../achievements_vr.h"
#include "../weapon_wheel.h"
#include "art_pack.h"
#include "../vr/vr.h"
#include <aurora/dissolve.h>

namespace rt::gfx {
struct MgsGlyph {
    ImFont* font;
    int rect;
    ImWchar cp;
    unsigned char base, base2, mark;
    bool flip;
    float k;  // atlas pixels per glyph cell pixel
    float y0;  // the rect's top in cell rows (marks above: negative)
    int w, h;  // the rect
    float ss;
};
extern std::vector<MgsGlyph> s_mgsGlyphs;
void mgsGlyphsAdd(ImFont* font, float px, float ss);
void mgsGlyphsFill();
void titleKonamiPollPads();
extern float s_appliedAspect;
void applyDisplayAspect();

}  // namespace rt::gfx
