// The fishing rod, from the ship: what the game wants of a stylus there, done with the sticks. A fish bites, or the gauge
// (the top screen's, at the left) goes down: the stylus is drawn toward Link, down the touch screen, and the rod pulled.
// The gauge high: circles are drawn on it, and the reel winds the line in.
//
// The right stick pulls: pushed down, the stylus goes down the screen, a stroke, and stays there while it is held. The left
// stick winds: turned round, the stylus goes round with it on a circle in the middle. Which of the two the gauge asks for
// is said too (main.cpp draws it, in the corner).
//
// (No SDL and no game here: tests/test_controls.cpp.)
#pragma once

#include <algorithm>
#include <cmath>

#include "touch_turns.hpp"

namespace ph {

// The rod's stylus from the two sticks (this file's header). main.cpp reads the gauge from the game (the ship at
// 0x027E0F90, +0x3C4, while it fishes) and draws what Out::ask says.
class FishSticks {
public:
    static constexpr int kMiddleX = 128, kMiddleY = 96, kRound = 56;  // the reel's circle, DS pixels
    static constexpr int kTop = 40, kBottom = 180, kStroke = 16;       // the pull: from the top down, pixels a frame
    static constexpr float kPushed = 0.5f, kLet = 0.3f;                // a stick: pushed, and let go
    static constexpr int kLow = -25;                                   // the gauge (-50 .. 50): under this, it wants pulling
    static constexpr int kSettles = 10;                                // frames the gauge stays: what it asks for changes
    // What the gauge asks of the player now (None: the rod is not in his hands).
    enum class Ask { None, Pull, Wind };
    struct In {
        bool active = false;  // the rod in his hands
        float lx = 0, ly = 0, rx = 0, ry = 0;  // the sticks, -1..1 (down is +)
        int gauge = 0;  // the game's: 0 while nothing is on the line
    };
    // The stylus (DS pixels, or up), and what to tell the player (settled over kSettles frames).
    struct Out {
        Touch touch;
        Ask ask = Ask::None;
    };

    // Once a frame: the stylus for the rod, and what the gauge asks for. A pull stroke wins over winding.
    Out frame(const In& in) {
        if (!in.active) {
            *this = {};
            return {};
        }
        Out out;
        // What it asks for: the pull while nothing bites, or the gauge is low; else the reel. (Not every frame: winding, the
        // gauge goes through 0.)
        const Ask now = in.gauge == 0 || in.gauge < kLow ? Ask::Pull : Ask::Wind;
        if (now == ask_) settle_ = 0;
        else if (++settle_ >= kSettles || ask_ == Ask::None) ask_ = now, settle_ = 0;
        out.ask = ask_;
        // The pull: one stroke for each push down.
        if (in.ry > kPushed && !pulling_) pulling_ = true, y_ = kTop;
        else if (in.ry < kLet) pulling_ = false;
        if (pulling_) {
            y_ = std::min(kBottom, y_ + kStroke);
            out.touch = {true, kMiddleX, y_};
            return out;
        }
        // The reel: the stylus where the left stick points, round the middle.
        const float push = std::hypot(in.lx, in.ly);
        winding_ = push > (winding_ ? kLet : kPushed);
        if (winding_)
            out.touch = {true, kMiddleX + int(std::lround(in.lx / push * kRound)), kMiddleY + int(std::lround(in.ly / push * kRound))};
        return out;
    }

private:
    bool pulling_ = false, winding_ = false;
    int y_ = kTop;
    Ask ask_ = Ask::None;
    int settle_ = 0;
};

}  // namespace ph
