// When the 3D scene of a picture is complete and what lies over it begins (the HUD, subtitles, bars): the moment for what
// goes over the world and under those - the shadows, the snow, the light painted into the world, a remade cutscene's own
// picture. The game draws a picture in up to four passes, each copied to the screen by itself, and says nothing of it; flat
// (orthographic) draws come in the middle of the scene too. So it is known from the same pass of the picture before:
//  - as many of the world's draws are in, give or take 2%; or
//  - a part of the world is gone since (the camera turned from it, a shot's kick), and this is the run of flat draws, by its
//    number, that came after the whole scene then. Without this one what waited went in at the very end, over the HUD: parts
//    of the life bar went dark for one picture (the cell block, 29/12/2026).
#pragma once
#include <algorithm>
#include <cstdint>

namespace rt::gfx {

class SceneEnd {
public:
    void world() { world_++, flat_ = false; }  // before a draw of the world (perspective)
    void flat() {  // before a flat one
        if (flat_) return;
        flat_ = true;
        if (runs_ < kRuns) at_[runs_] = world_;
        runs_++;
    }
    // as much of the world is in as the picture before had (fewer draws than `least` are not a scene)
    bool counted(uint32_t least) const { return world_ >= least && whole(world_, before_[pass_ & 3].world); }
    // at a flat draw: the scene is complete
    bool complete(uint32_t least) const {
        const Pass& b = before_[pass_ & 3];
        return flat_ && (counted(least) || (b.run && runs_ == b.run && world_ >= std::max(least, b.world / 3)));
    }
    void copied() {  // the end of a pass
        Pass& b = before_[pass_++ & 3];
        b = {world_, 0};
        for (uint32_t i = 0; i < std::min(runs_, kRuns) && !b.run; i++)
            if (whole(at_[i], world_)) b.run = i + 1;
        world_ = runs_ = 0, flat_ = false;
    }
    void frameEnd() { pass_ = world_ = runs_ = 0, flat_ = false; }

    uint32_t drawn() const { return world_; }
    uint32_t drawnBefore() const { return before_[pass_ & 3].world; }
    uint32_t pass() const { return pass_; }

private:
    static constexpr uint32_t kRuns = 64;
    struct Pass {
        uint32_t world = 0, run = 0;  // its draws of the world; the first run of flat ones after all of them, from 1
    };
    static bool whole(uint32_t now, uint32_t all) { return now + std::max(4u, all / 50) >= all; }
    uint32_t pass_ = 0, world_ = 0, runs_ = 0;
    uint32_t at_[kRuns] = {};  // the world's draws at the start of each run of flat ones
    bool flat_ = false;
    Pass before_[4];
};

}  // namespace rt::gfx
