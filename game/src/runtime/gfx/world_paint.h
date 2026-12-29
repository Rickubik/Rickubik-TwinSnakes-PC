// Light painted into the game's world: soft points, rings, lines and flat shapes in its own places and sizes, behind what
// stands before them and under the HUD. What each owner paints stays until it paints again, and goes by itself a few
// pictures after its owner stops.
#pragma once

#include "../ctx.h"

namespace rt::gfx {

enum class PaintOwner { VrShow, VrBeams, VrSmoke, VrBurst, VrAir, Cones, Guards, Items, Throw, Claymore, Count };

struct PaintColour {
    float r, g, b, a = 1;
    float light = 1;  // 1 adds to what is behind it, 0 covers it
};

// (all of the game's thread)
void paintBegin(PaintOwner who);
void paintEnd(PaintOwner who);  // what was painted since is what is shown from now on
// What is painted next (up to paintEnd) is hidden only by what stands nearer than this part of the way from the eye to
// it: 1, as it comes, by all that is before it.
void paintHiddenWithin(float part);
void paintPoint(const float at[3], float radius, const PaintColour& c,
                float hard = 0);  // hard 0 soft all over, 1 a disc
void paintStar(const float at[3], float radius, const PaintColour& c, float turn = 0);  // a point with thin long rays
bool paintView(float eye[3], float ahead[3]);  // where the world was last seen from, and which way; false: not yet
void paintFlare(const float at[3], const float drift[2],
                float strong);  // what a lens makes of a light there: on the picture, over everything
void paintRing(const float at[3], float radius, float width, const PaintColour& c, const float up[3]);  // around `up`
void paintLine(const float a[3], const float b[3], float width, const PaintColour& c, float ends = 1);
void paintLine(const float a[3], const float b[3], float width, const PaintColour& ca, const PaintColour& cb);
void paintFlat(const float a[3], const float b[3], const float c[3], const PaintColour& ca, const PaintColour& cb,
               const PaintColour& cc);

// A living picture where the world has nothing (the void around a room) or, `covers`, over the whole of the game's picture
// (a menu's). Dark ones, drawn by numbers: as fine as the window. From one to the other `mix` 0 to 1. To be asked for
// anew each frame.
enum class Backdrop : int { None, Circuits, Matrix, Blue, Hexagons, Radar, Helix, Count };
void paintBackdrop(Backdrop what, Backdrop to, float mix, float strength, bool covers);

namespace gx_impl {
void paintBeforeDraw();  // gx_commands.cpp, before each draw: the first of the HUD's puts it in
void paintAtCopy();  // and at the end of a picture, if none came
}  // namespace gx_impl
}  // namespace rt::gfx
