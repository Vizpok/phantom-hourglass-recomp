// The touch screen has two to touch it: the player (the mouse, a finger) and the analog stick or the keys that move Link,
// which hold a stylus beside him (ph_stick.hpp). The game must see the one lifted before the other comes down: a stylus
// that jumps from Link to a button, down all the while, is one long touch to it, and the button is not pressed.
#pragma once

#include <algorithm>

namespace ph {

struct Touch {
    bool down = false;
    int x = 0, y = 0;  // DS pixels
    bool operator==(const Touch&) const = default;
};

class TouchTurns {
public:
    // Frames without a touch between one's and the other's (the game may look every second or third).
    static constexpr int kGap = 3;
    // A touch of the player's that waited for that lasts at least so long, though it was let go meanwhile.
    static constexpr int kTap = 3;

    // Whether a touch of the stick's would go through now, with the player touching or not.
    bool stick_free(bool player) const { return !player && owed_ == 0 && (last_ != Who::Player || up_ >= kGap); }

    // A frame: what each would touch; what is touched. The player comes first, and begins where they pressed.
    Touch frame(const Touch& player, const Touch& stick) {
        if (player.down) {
            if (owed_ == 0 && waits()) from_ = player;
            at_ = player;
        }
        if (player.down || owed_ > 0) {
            if (waits()) {
                up_++, owed_ = kTap;
                return {};
            }
            const bool begins = last_ != Who::Player && owed_ > 0;
            last_ = Who::Player, up_ = 0;
            if (owed_ > 0) owed_--;
            return begins ? from_ : at_;
        }
        if (stick.down && stick_free(false)) {
            last_ = Who::Stick, up_ = 0;
            return stick;
        }
        up_ = std::min(up_ + 1, kGap);
        return {};
    }
    // Nobody plays (a menu, a script's run): what was let go before its time is not touched any more.
    void drop() { owed_ = 0; }

private:
    enum class Who { Nobody, Player, Stick };
    bool waits() const { return last_ == Who::Stick && up_ < kGap; }
    Who last_ = Who::Nobody;  // the last to touch
    int up_ = kGap;           // frames since (kGap: or more)
    int owed_ = 0;            // frames the player's touch must last still
    Touch from_, at_;         // where the player pressed, and is (or was last)
};

}  // namespace ph
