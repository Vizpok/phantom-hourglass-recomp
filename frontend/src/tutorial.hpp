// The tutorial: what each button does, told a line at a time while one plays, when it is of use, and only once: the first time
// with the keyboard, the first time with a gamepad. It does not stop the game, and waits while it is not the player's (a talk,
// a menu). A line stays till what it says is done, or long enough to be read. (No SDL: tests/test_controls.cpp.)
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace ph {

// Picks the next tutorial line from what the player has at hand (Seen), and says how to show it (Show). What was told is
// kept as a bit mask a device (keyboard, gamepad), for the caller to store. Times are in seconds.
class Tutorial {
public:
    // The lines, in the order they are offered; a Step's bit (bit()) is its place in the masks.
    enum Step : uint8_t {
        // The new way of playing (ph_direct.hpp).
        Move, Act, Slash, Thrust, Spin, Lock, Item, Bomb, Turn, Sea, Pen,
        // The game's own, with the stylus.
        Touch, Screens, NewWay,
        // Either.
        HoldStart,
        // The new way's, at the treasure hunt's crane (after the others: what was told before keeps its bits).
        Crane,
        Count
    };
    static constexpr uint32_t bit(Step s) { return 1u << int(s); }

    // What the player has and does this frame.
    struct Seen {
        bool playing = false;     // the game is the player's now
        bool pad = false;         // with a gamepad
        bool direct = false;      // the new way of playing
        bool sword = false;       // what he has
        bool item = false, items = false;  // one at hand, several
        bool bomb = false;        // the one at hand is the bombs
        bool at_sea = false;      // on the ship
        bool crane = false;       // at the treasure hunt's crane: its line, and no other
        bool near_thing = false;  // something to act on, an enemy
        bool near_enemy = false;
        uint32_t did = 0;         // the steps' things, done this frame
        uint32_t skip = 0;        // the steps whose keys are nobody's
    };
    // The line to draw this frame, if any.
    struct Show {
        Step step = Count;        // Count: nothing
        bool pad = false;         // for which device
        float seconds = 0;        // it has been there so long (for its letters)
        float there = 0;          // 0..1: it comes, it goes
        bool done = false;        // done: it goes
    };

    static constexpr float kFirst = 1.5f, kGap = 2.2f;   // seconds of play before the first, and between two
    static constexpr float kRead = 11.0f;                // it stays at most so long
    static constexpr float kLeast = 1.0f;                // what it says, done, shows as done from then
    static constexpr float kDone = 1.0f;                 // and then it stays a little still
    static constexpr float kFade = 0.22f;

    // What was told before (a bit a step), with the keyboard and with a gamepad.
    void start(uint32_t keys, uint32_t pad) { told_ = {keys, pad}, wait_ = kFirst, step_ = Count, there_ = 0; }
    uint32_t told(bool pad) const { return told_[pad ? 1 : 0]; }
    void again() { start(0, 0); }

    // Once a frame, `dt` seconds long (clamped to 0.1): the line to show. A line that is no longer of the device, of the
    // way of playing or of the place is dropped untold; one that has gone is added to told().
    Show frame(const Seen& s, float dt) {
        dt = std::clamp(dt, 0.0f, 0.1f);
        if (step_ != Count && (s.pad != pad_ || !of_way(step_, s.direct) || !of_place(step_, s))) {  // (the other device, the other way: its own, then)
            step_ = Count, wait_ = 0.6f;
        }
        if (step_ == Count) {
            there_ = std::max(0.0f, there_ - dt / kFade);
            if (!s.playing) return {};
            wait_ = std::max(0.0f, wait_ - dt);
            if (wait_ > 0) return {};
            const Step next = pick(s);
            if (next == Count) return {};
            step_ = next, pad_ = s.pad, seconds_ = 0, there_ = 0, done_ = -1, did_ = false;
        }
        // (while the game is not the player's it goes, and its time does not pass)
        there_ = std::clamp(there_ + (s.playing && !leaving() ? dt : -dt) / kFade, 0.0f, 1.0f);
        if (s.playing) {
            seconds_ += dt;
            did_ |= (s.did & bit(step_)) != 0;
            if (done_ < 0 && seconds_ >= kLeast && did_) done_ = 0;
            if (done_ >= 0) done_ += dt;
            if (leaving() && there_ <= 0) {
                told_[pad_ ? 1 : 0] |= bit(step_);
                step_ = Count, wait_ = kGap;
                return {};
            }
        }
        return {step_, pad_, seconds_, there_, done_ >= 0};
    }

private:
    static bool of_way(Step s, bool direct) { return s == HoldStart || (s < Touch || s == Crane) == direct; }
    static bool of_place(Step s, const Seen& seen) {  // (on foot, on the ship, at the crane)
        if (seen.crane || s == Crane) return seen.crane && s == Crane;
        return s >= Touch || s == Pen || (s == Sea) == seen.at_sea;
    }
    bool leaving() const { return done_ >= kDone || seconds_ >= kRead; }
    // The first step not told nor skipped, of this way and place, that is of use now (Count: none).
    Step pick(const Seen& s) const {
        for (int i = 0; i < int(Count); i++) {
            const Step step = Step(i);
            if (((told(s.pad) | s.skip) & bit(step)) || !of_way(step, s.direct) || !of_place(step, s)) continue;
            const bool now = step == Act      ? s.near_thing
                             : step == Slash || step == Thrust || step == Spin ? s.sword
                             : step == Lock   ? s.sword && s.near_enemy
                             : step == Item   ? s.item && !s.bomb
                             : step == Bomb   ? s.bomb
                             : step == Turn   ? s.items
                             : step == Pen || step == NewWay ? s.pad
                             : step == Touch || step == Screens ? !s.pad
                                              : true;
            if (now) return step;
        }
        return Count;
    }

    std::array<uint32_t, 2> told_{};
    Step step_ = Count;
    bool pad_ = false, did_ = false;
    float seconds_ = 0, there_ = 0, wait_ = kFirst, done_ = -1;
};

}  // namespace ph
