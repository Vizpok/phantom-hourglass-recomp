// The treasure hunt's crane, with the two sticks: the game's is a lever, dragged along for where the crane goes, and up or down for
// how fast (slowly, as it goes, fast: three gears), down to the treasure and up with it. The left stick moves it along, and there
// it stays; the right one is its gear, as long as it is pushed. A stylus holds the lever meanwhile. What hits the crane makes it let go: it is taken up again.
//
// (No SDL and no game here: tests/test_controls.cpp.)
#pragma once

#include <algorithm>
#include <cmath>

#include "touch_turns.hpp"

namespace ph {

// The crane's lever held by a stylus the sticks steer (this file's header). main.cpp reads In's lever and gear from the
// game (the actor at 0x027E0F90, +0x32C along, +0x330 above/below) and plays the Touch it gives.
class CraneSticks {
public:
    static constexpr int kMiddle = 128, kLever = 179, kEnd = 49;  // the lever's place, DS pixels, and how far it goes to each side
    static constexpr int kSlow = -24, kFast = 8;                  // the stylus from it, for a gear
    static constexpr float kAlong = 1.5f;                         // pixels a frame, with the stick all the way
    static constexpr float kPushed = 0.45f, kLet = 0.3f;          // the right stick: a gear, and no more
    static constexpr int kGrabs = 5;                              // frames the stylus stands still on the lever, to take it
    static constexpr int kLost = 16, kWaits = 3;                  // it does not come along: let go, and taken again
    static constexpr int kRests = 8;                              // the sticks at rest: the stylus goes
    struct In {
        bool active = false;    // the hunt, and it can be moved
        int lever = 0, gear = 0;  // the game's: along (-kEnd..kEnd), and above or below (< 0 slow, > 0 fast)
        float along = 0, speed = 0;  // the sticks, -1..1 (speed: down is fast)
        // (dead: the left stick's dead zone)
        float dead = 0.22f;
    };

    // Once a frame: where the stylus is on the touch screen (DS pixels), or up. It lets go when the game's lever does not
    // follow (kLost frames), and when the sticks rest (kRests frames).
    Touch frame(const In& in) {
        if (!in.active) {
            *this = {};
            return {};
        }
        const float push = std::abs(in.along) > in.dead ? in.along : 0.0f;
        const float at = std::abs(in.speed);
        gear_ = at > kPushed ? (in.speed < 0 ? -1 : 1) : at < kLet ? 0 : gear_;
        const bool on = push != 0 || gear_ != 0;
        rest_ = on ? 0 : rest_ + 1;
        if (wait_ > 0) wait_--;
        if (!down_) {
            if (!on || wait_ > 0) return {};
            down_ = true, held_ = lost_ = 0, x_ = float(in.lever);
        } else if (rest_ > kRests) {
            down_ = false, wait_ = kWaits;
            return {};
        }
        held_++;
        int y = 0;
        if (held_ > kGrabs) {
            x_ = std::clamp(x_ + push * kAlong, float(-kEnd), float(kEnd));
            y = gear_ < 0 ? kSlow : gear_ > 0 ? kFast : 0;
            const int gear = in.gear < 0 ? -1 : in.gear > 0 ? 1 : 0;
            lost_ = std::abs(x_ - float(in.lever)) > 5.0f || gear != gear_ ? lost_ + 1 : 0;
            if (lost_ > kLost) {
                down_ = false, wait_ = kWaits;
                return {};
            }
        }
        return {true, kMiddle + int(std::lround(x_)), kLever + y};
    }

private:
    bool down_ = false;
    int held_ = 0, lost_ = 0, wait_ = 0, rest_ = 0, gear_ = 0;
    float x_ = 0;
};

// The ship's wheel, where the game gives it to Link (the fog): the stylus turns it, stroke after stroke along its top. The
// left stick does: the way it is pushed, so fast as it is.
class HelmSticks {
public:
    static constexpr int kMiddle = 128, kTop = 165, kHalf = 45;  // the stroke, DS pixels: along the wheel's top
    static constexpr int kLift = 2;                              // frames the stylus is up between strokes
    // Once a frame: whether the wheel is Link's, the left stick's x (-1..1) and its dead zone. The stylus (DS pixels), or up.
    Touch frame(bool active, float x, float dead) {
        if (!active || std::abs(x) <= dead) {
            at_ = -1, up_ = 0;
            return {};
        }
        const float t = (std::abs(x) - dead) / (1.0f - dead), way = x < 0 ? -1.0f : 1.0f;
        if (up_ > 0) {
            up_--;
            return {};
        }
        if (at_ < 0) at_ = 0;
        at_ += 3.0f + 9.0f * t;  // (pixels a frame)
        if (at_ > 2 * kHalf) {
            at_ = -1, up_ = kLift;
            return {};
        }
        return {true, kMiddle - int(std::lround(way * (kHalf - at_))), kTop};
    }

private:
    float at_ = -1;  // how far along the stroke (-1: none)
    int up_ = 0;
};

}  // namespace ph
