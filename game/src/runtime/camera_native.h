// When the game's own camera has the picture although one of the camera mod's is chosen (hle_controls.cpp asks every retrace;
// pure: tests/camera-native). What says so is the game's own state, never the way he moves or a time:
//  - a passage: crawling in a duct or a gap under something. The game sets the bit in his status as the crawl view comes and
//    clears it once he is out; it comes of a zone of the map, so lying in the open is none. Also any place too low to stand up
//    in (the camera mod's own measure, which hands its picture over there)
//  - a staircase: the mark the game's maps give the floor of every flight and of some landings, and no ramp, slope or level
//    floor. Over on another floor half a metre away from the marked one, so a step back and forth at its edge is no change of
//    camera; but on a landing without the mark, which another flight goes on from (stair_flights.h), only off that landing
//  - a scene of the game's: the camera in use is of the two levels above all the others (events: a control panel, a guard or a
//    camera that notices him)
//  - Snake is the game's: no control (into and out of an area, a fall) or an action of its own from start to end (a ladder).
//    Hanging from an edge is such an action too, but the player moves him there, for as long as his hands hold out: from the
//    moment he has hold of it the picture is the player's again, until he is up or down
// All of it is there again in a state loaded in the middle, and in several at once the game's camera stays until the last is over.
#pragma once

#include <cmath>
#include <cstdint>

namespace rt {

class CameraNative {
public:
    enum Why : uint32_t { kNone = 0, kPassage = 1, kStairs = 2, kScene = 4, kTaken = 8 };
    struct In {
        bool play = false;  // the game is in play and has a Snake
        uint32_t status = 0;  // his status word (ViewMode)
        int level = 6;  // of the camera in use, -1: none
        uint32_t touches = 0;  // of the floor test: 1 a floor under him, 2 a ceiling over him
        uint32_t floor = 0;  // that floor's attributes
        float room = 0.f;  // from the floor to the ceiling
        float x = 0.f, y = 0.f, z = 0.f;
        float ground = 0.f;  // the floor's height
        bool landing = false;  // offStairs(): another flight goes on from where he is
        bool crawls = false;  // the player's camera stays in passages too (crawl_camera.h)
        bool hangs = false;  // by the hands from an edge
    };
    static constexpr uint32_t kCrawlView = 2, kNoControl = 0x40002000u, kStairMark = 0x8000u;
    static constexpr float kLow = 1100.f, kAway = 500.f, kLanding = 1700.f, kReach = 1300.f;

    // on a floor without the mark, the staircase not over yet: the caller says whether another flight goes on from there
    bool offStairs(const In& i) const { return stairs_ && i.play && !((i.touches & 1) && (i.floor & kStairMark)); }
    float lastX() const { return x_; }
    float lastGround() const { return ground_; }
    float lastZ() const { return z_; }

    static bool low(const In& i) { return (i.touches & 1) && (i.touches & 2) && i.room < kLow; }

    uint32_t update(const In& i) {
        if (!i.play) return forget();
        uint32_t why = 0;
        const bool floor = i.touches & 1;
        if ((i.status & kCrawlView) || (low(i) && !i.crawls)) why |= kPassage;
        if (floor && (i.floor & kStairMark)) {
            stairs_ = true, x_ = i.x, y_ = i.y, z_ = i.z, ground_ = i.ground;
        } else if (stairs_ && std::sqrt((i.x - x_) * (i.x - x_) + (i.y - y_) * (i.y - y_) + (i.z - z_) * (i.z - z_)) >
                                  (i.landing ? kLanding : kAway)) {
            stairs_ = false;
        }
        if (stairs_) why |= kStairs;
        if (i.level == 0 || i.level == 1) why |= kScene;
        const bool taken = i.status & kNoControl;
        hung_ = i.hangs || (hung_ && taken);
        if (taken && !hung_) why |= kTaken;
        return why_ = why;
    }
    uint32_t why() const { return why_; }
    bool hangs() const { return hung_; }
    // out of play, or a state loaded: where he was before says nothing any more
    uint32_t forget() {
        stairs_ = hung_ = false;
        return why_ = 0;
    }

private:
    bool stairs_ = false, hung_ = false;
    float x_ = 0.f, y_ = 0.f, z_ = 0.f, ground_ = 0.f;  // where he last stood on one
    uint32_t why_ = 0;
};

}  // namespace rt
