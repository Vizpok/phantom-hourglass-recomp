// Both screens in 3D: the DS has one 3D engine, so a game that shows 3D on both screens gives the engine to one screen
// and the other in turn (POWCNT1 bit 15 swapped every frame) and shows the other's last picture, captured to VRAM
// 256 pixels wide. This tells those scenes (Phantom Hourglass's intro, title and shops) from a single swap (the map
// brought down).
// Header only, no dependencies: runtime_internal.hpp keeps one, fed each frame; tests/test_layout.cpp.
#pragma once

#include <cstdint>

namespace ntr {

// Tells, from which screen engine A is on frame after frame, whether the game is taking turns: kTurns swaps, each within
// kTurnFrames of the last, start it; kHoldFrames without one end it.
class Dual3D {
public:
    // Once a frame, with whether engine A is on the top screen; true while the game takes turns.
    bool step(bool engine_a_top) {
        if (frames_ < 1000) frames_++;
        if (!known_) {
            known_ = true;
        } else if (engine_a_top != top_) {
            turns_ = frames_ <= kTurnFrames ? turns_ + 1 : 1;
            frames_ = 0;
        } else if (frames_ > (on_ ? kHoldFrames : kTurnFrames)) {
            turns_ = 0;
        }
        top_ = engine_a_top;
        // (a slow frame in such a scene keeps it: only half a second without a turn ends it)
        on_ = on_ ? frames_ <= kHoldFrames : turns_ >= kTurns;
        return on_;
    }

private:
    static constexpr int kTurns = 3;        // turns in a row that tell
    static constexpr int kTurnFrames = 3;   // a turn this soon after the last one is in a row
    static constexpr int kHoldFrames = 30;
    bool known_ = false, top_ = false, on_ = false;
    int frames_ = 1000;  // since the last turn
    int turns_ = 0;
};

}  // namespace ntr
