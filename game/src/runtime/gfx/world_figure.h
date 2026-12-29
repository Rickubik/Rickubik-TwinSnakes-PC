// A body's outline over the game's picture, only where something of the world stands before it: drawn in the world's own pass
// (world_paint.cpp), from the limbs it is given, against the depth of what is there.
#pragma once

#include "../ctx.h"

#include <span>

namespace rt::gfx {
struct PaintColour;

struct Limb {
    float a[3], b[3], ra, rb;  // its two ends in the world, how thick at each
    bool carried = false;  // what he holds: never drawn, but it stands before him as his own body does
};
constexpr size_t kMostLimbs = 24;
// (of the game's thread) shown until the next one, gone a few pictures after they stop coming
void paintFigure(std::span<const Limb> limbs, const PaintColour& c);

namespace gx_impl {
struct FigureView {  // the world's, as its own draws had it
    const float *view, *proj, *viewport, *scale;
    bool reversedZ;
};
bool figureFresh();
void figurePush(const FigureView& v);
}  // namespace gx_impl
}  // namespace rt::gfx
