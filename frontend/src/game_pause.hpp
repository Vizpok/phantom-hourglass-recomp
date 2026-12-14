// The game's own pause (its Start button's) goes with the port's menu: opening the menu opens it too, before the game is
// held, and closing the menu closes it again. Only where the game can be paused, and only if it was not already; a
// state saved meanwhile has it open, and loading that closes it. (No SDL: tests/test_layout.cpp.)
#pragma once

namespace ph {

// A small state machine (Idle, Opening, Held, Closing) that presses the game's Start for it, kPress frames at a time,
// while the port's menu opens and closes. All timings are in frames.
class GamePause {
public:
    // What to do with the game this frame.
    struct Step {
        bool start = false;  // Start is pressed this frame
        bool run = false;    // the game runs this frame though the menu is open
        bool block = false;  // the player's input is not the game's this frame
    };

    // Once a frame: whether the menu is open, whether the game shows its pause, and whether it can be asked for it (in
    // play, not in a cutscene, where Start would do something else).
    Step frame(bool menu, bool shown, bool may) {
        for (;;) {
            switch (state_) {
                case Idle:
                    if (loaded_ > 0) {
                        loaded_--;
                        if (shown && !menu) {
                            loaded_ = 0;
                            go(Closing);
                            continue;
                        }
                    }
                    if (!menu) return {};
                    ours_ = false;
                    go(shown || !may ? Held : Opening);
                    continue;
                case Opening:
                    if (shown) {
                        ours_ = true;
                        if (++settled_ > kSettle && frames_ >= kPress + kRelease) {
                            go(Held);
                            continue;
                        }
                    } else if (frames_ >= kPatience) {  // (a talk, a shop: it does not pause there)
                        go(Held);
                        continue;
                    }
                    return {frames_++ < kPress, true, true};
                case Held:
                    if (menu) return {};
                    if (ours_ && shown) {
                        go(Closing);
                        continue;
                    }
                    go(Idle);
                    return {};
                case Closing:
                    if (!shown && frames_ >= kPress) {
                        if (++settled_ > kSettle && frames_ >= kPress + kRelease) {
                            go(Idle);
                            continue;
                        }
                    } else if (frames_ >= kPatience) {
                        go(Idle);
                        continue;
                    }
                    return {frames_++ < kPress, true, true};
            }
        }
    }

    // A save state was loaded: whatever was under way is not the game's any more.
    void loaded() {
        go(Idle);
        ours_ = false;
        loaded_ = kLoaded;
    }

    // The menu opened it (or is about to): the picture from before is the one worth keeping of this moment.
    bool ours() const { return state_ == Opening || (state_ == Held && ours_); }

private:
    enum State { Idle, Opening, Held, Closing };
    static constexpr int kPress = 3;      // frames Start is held (the game reads it every second one, at 20 Hz every third)
    static constexpr int kRelease = 4;    // and is seen released by the game, before it is held or pressed again
    static constexpr int kSettle = 2;     // frames it is let run once it shows (or no longer does)
    static constexpr int kPatience = 40;  // frames it is waited for (it takes ten)
    static constexpr int kLoaded = 20;    // frames after a load in which its pause is closed
    void go(State s) { state_ = s, frames_ = 0, settled_ = 0; }
    State state_ = Idle;
    bool ours_ = false;
    int frames_ = 0, settled_ = 0, loaded_ = 0;
};

}  // namespace ph
