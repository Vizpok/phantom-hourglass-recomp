// What the new controls (ph_direct.hpp) still do with a stylus, held for the player:
//
// ItemAim: an item's button. The game wants its own button held (L) and the stylus put somewhere: where the bomb, the hook
// go, the boomerang's way drawn out. Held, the button puts the stylus (the mark) beside Link, and the stick moves it as a
// hand would, so fast as the player likes; let go, it is lifted, and the game uses the item. Let go without moving it,
// the item goes straight ahead. (A bow only wants to know which way: there the stick turns it.) A bomb stays in his hands
// when the button is let go, and he walks about with it, till it is thrown or put down (ph_direct.hpp: Act, Roll), or the
// button is pressed again: put away. The button held, the stick moves its mark instead, and let go it is thrown there: by a
// tap, as the game wants (a stylus that stays down is where he is to walk). The grappling hook, once it has caught
// something, keeps the button held, and the rope stretched, while he walks: till it lets go by itself, or Roll.
//
// Pointer: for what is the stylus's alone (a menu, a chart, a lever, an answer), a gamepad's right stick moves a pointer
// over the touch screen, and Act touches there while it is to be seen.
//
// No SDL and no game here: main.cpp says what is held and where Link is, and the tests too.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "touch_turns.hpp"

namespace ph {

// How fast (Controls::aim_speed): the mark, DS pixels a second with the stick all the way; what is only turned, degrees a
// second; the pointer.
constexpr int kAimSpeeds = 5, kAimNormal = 2;
struct AimSpeed {
    float mark, turn, pointer;
};
// The speeds of setting `level` (0..kAimSpeeds-1, clamped; kAimNormal the default).
inline AimSpeed aim_speed(int level) {
    constexpr AimSpeed kSpeeds[kAimSpeeds] = {{30, 60, 90}, {46, 95, 150}, {70, 150, 250}, {105, 230, 340}, {160, 360, 460}};
    return kSpeeds[std::clamp(level, 0, kAimSpeeds - 1)];
}

// The items' numbers are the game's (ItemFlag).
struct ItemReach {
    float from, to;  // the stylus from Link, DS pixels: where it is put down, and where it goes if it is not moved
};
// Where the stylus goes for `item` (2 boomerang .. 8 hammer; others: a default).
inline ItemReach item_reach(int item) {
    switch (item) {
        case 2: return {16, 92};   // boomerang: the way it goes
        case 3: return {20, 20};   // shovel: the tile before him
        case 4: return {26, 26};   // bomb
        case 5: return {34, 72};   // bow
        case 6: return {40, 92};   // grappling hook
        case 7: return {20, 64};   // bombchu
        case 8: return {30, 44};   // hammer
        default: return {20, 48};
    }
}
inline bool item_drunk(int item) { return item == 9 || item == 10; }  // (a potion needs no stylus)
inline bool item_drawn(int item) { return item == 7; }                // (a bombchu: its way is drawn on the map, by the Pointer)
inline bool item_turned(int item) { return item == 5; }               // (a bow: only which way)
// item_kept: a bomb, in his hands till it is thrown or put down. (Its note fell at the end of the next line.)
inline bool item_kept(int item) { return item == 4; }
inline bool item_again(int item) { return item == 8; }               // (the hammer: the button again and again, a blow each)                 // (a bomb: in his hands, till it is thrown or put down)

// The item button's stylus (this file's header): a state machine (Rest, Arm, Down, Kept, Tap, After, Map, Caught) that
// holds the game's item button and puts the stylus where the item is to go. Times are in frames, places in DS pixels.
class ItemAim {
public:
    static constexpr int kArm = 4;       // frames he has the item out before the stylus comes down
    static constexpr int kArmMost = 40;  // and for him to take it out (he may not have it at all)
    static constexpr int kSlide = 12;    // the stylus's way out, when it goes by itself
    static constexpr int kLeast = 10;    // frames it is down at least
    static constexpr int kRamp = 14;     // and till the stick moves it as fast as it will: a tap moves it a little
    static constexpr int kAfter = 60;    // the game's button, after the stylus is lifted: till he has put the item away
    static constexpr int kAfterLeast = 6;
    static constexpr int kAway = 3;      // frames without the item out that end it
    static constexpr int kHold = 14;     // what stays in his hands: the button held so long is to aim it, not just pressed
    static constexpr int kTap = 4;       // its tap: the stylus down
    static constexpr int kThrow = 30;    // and for him to throw it, then
    static constexpr int kWide = 12;     // a bow: the stylus's way to the screen's edge
    static constexpr float kAllTheWay = 0.88f;
    static constexpr int kMapDown = 90;  // a bombchu: frames till its map is down
    static constexpr int kAgain = 6;     // the hammer: after a blow, frames till the next one pressed for meanwhile
    static constexpr int kWaitMost = 30; // the hammer, on its way to what he is locked on to: the stylus down so long at most
                                         // (held 40 frames, the game charges it: slower, and the next blow waits)
    // What main.cpp knows this frame. (item: the game's ItemFlag; mx, my: the mouse; tx, ty: what he is locked on to;
    // px, py: the Pointer; all DS pixels on the touch screen.)
    struct In {
        bool held = false;         // the item's button
        bool ready = false;        // Link takes orders
        bool out = false;          // he has the item out
        int item = -1;
        int x = 128, y = 96;       // Link on the touch screen
        uint16_t angle = 0;        // the way he faces (the game's)
        float dx = 0, dy = 0;      // the stick, -1..1 (either: the one pushed farther)
        float dead = 0.22f;        // its dead zone
        int speed = kAimNormal;    // Controls::aim_speed
        bool mouse = false;        // the mouse was moved lately, over the touch screen: aim at it
        int mx = 0, my = 0;
        bool lock = false;         // Link is locked on to something, there on the touch screen: not moved, the item goes to it
        int tx = 0, ty = 0;
        bool act = false;          // Act, pressed now; the pointer is to be seen, and where (what is in his hands goes there)
        bool point = false;
        float px = 0, py = 0;
        bool caught = false;       // the grappling hook has caught something
        bool cancel = false;       // Roll, pressed now: what has caught lets go
        bool wait = false;         // the hammer is on its way to what he is locked on to (Eox): the stylus stays down
        bool again = false;        // locked on to one of the hammer's (Eox): it stays out after a blow, for the next
    };
    // What to give the game, and to draw. (mx, my: the mark, DS pixels; touch: the stylus, TouchTurns's stick side.)
    struct Out {
        bool button = false;       // the game's item button
        bool took = false;         // Act was its
        bool mark = false;         // where it would go is to be seen, there; nothing touches there yet
        float mx = 0, my = 0;
        bool aiming = false;       // the stick aims: it does not walk
        bool kept = false;         // it is in his hands, and stays there
        bool caught = false;       // the hook holds on, and with it the game's button
        bool cancelled = false;    // Roll was its: the hook let go
        Touch touch;
    };

    // Once a frame of the game's: the next step of the item's use.
    Out frame(const In& in) {
        bool took = false, cancelled = false;
        switch (step_) {
            case Step::Rest:
                if (!in.held || was_held_ || !in.ready || in.item < 2) break;
                step_ = Step::Arm, t_ = out_ = pushed_ = slide_ = away_ = hold_ = wide_ = 0, moved_ = turned_ = again_ = queued_ = false;
                [[fallthrough]];
            case Step::Arm:
                face(in.angle);
                if (item_again(in.item) && in.held && !was_held_ && t_ > 0) queued_ = true;
                t_++;
                out_ = in.out ? out_ + 1 : 0;
                if (item_drawn(in.item)) {
                    step_ = Step::Map, t_ = away_ = 0, again_ = false;
                } else if (item_drunk(in.item)) {
                    if (!in.held && t_ > kArm) step_ = Step::After, t_ = 0;
                } else if (out_ >= kArm) {
                    step_ = item_kept(in.item) ? Step::Kept : Step::Down, t_ = 0;
                } else if (t_ > kArmMost) {
                    step_ = Step::Rest;
                }
                break;
            case Step::Down:
                t_++;
                // (used already, or not to be: the stylus still down would have him walk to it)
                away_ = in.out ? 0 : away_ + 1;
                if (away_ > kAway) {
                    step_ = Step::After, t_ = kAfter;
                    break;
                }
                if (item_again(in.item) && in.held && !was_held_) queued_ = true;  // (pressed again: the next blow)
                if ((!in.held || queued_) && (moved_ || in.mouse ? t_ > kLeast : slide_ > kSlide) && !(in.wait && t_ < kWaitMost)) {
                    step_ = Step::After, t_ = 0;
                    break;
                }
                move(in);
                break;
            case Step::Kept:
                away_ = in.out ? 0 : away_ + 1;
                if (away_ > kAway) {
                    step_ = Step::After, t_ = kAfter;
                    break;
                }
                if (in.act && (moved_ || in.point)) {
                    if (!moved_) x_ = in.px, y_ = in.py;
                    took = true;
                    tap();
                    break;
                }
                if (in.held && !was_held_) again_ = true, hold_ = 0;
                if (in.held) {
                    if (++hold_ == kHold) pushed_ = 0, turned_ = false, face(in.angle), beside(in, item_reach(in.item).from);
                    if (hold_ >= kHold) mark(in);
                } else if (was_held_) {
                    if (moved_) tap();
                    else if (again_ && hold_ < kHold) step_ = Step::After, t_ = kAfter;  // (the game's button, let go: put away)
                    hold_ = 0;
                }
                break;
            case Step::Map:  // (the game's button held: its map comes down, the way is drawn there, and it goes)
                t_++;
                if (in.out) again_ = true;
                away_ = in.out ? 0 : away_ + 1;
                if ((again_ && away_ > kAway) || (!again_ && t_ > kArmMost) || (in.held && !was_held_ && t_ > kArm)) step_ = Step::Rest;
                break;
            case Step::Tap:
                t_++;
                if (!in.out) step_ = Step::After, t_ = kAfter;
                else if (t_ >= kTap + kThrow) step_ = Step::Kept, away_ = hold_ = 0, again_ = moved_ = false;  // (it stayed: not there)
                break;
            case Step::Caught:  // (the button stays held: it holds on till it lets go by itself, Roll, or it is thrown again)
                if (in.cancel) {
                    step_ = Step::After, t_ = kAfter, cancelled = true;
                    break;
                }
                away_ = in.caught ? 0 : away_ + 1;
                if (away_ > kAway) step_ = Step::After, t_ = kAfter;
                else if (in.held && !was_held_) step_ = Step::Arm, t_ = out_ = pushed_ = slide_ = away_ = hold_ = wide_ = 0, moved_ = turned_ = again_ = false;
                break;
            case Step::After:
                if (in.caught && t_ < kAfter) {  // (the hook: it has caught something)
                    step_ = Step::Caught, away_ = 0;
                    break;
                }
                if (in.held && !was_held_ && (item_again(in.item) || in.again)) queued_ = true;  // (the hammer: another blow)
                if (queued_ && in.out && t_ >= kAgain && t_ < kAfter) {
                    step_ = Step::Arm, t_ = out_ = pushed_ = slide_ = away_ = hold_ = wide_ = 0, moved_ = turned_ = again_ = queued_ = false;
                    break;
                }
                if (in.again && in.out && t_ < kAfter) {  // (Eox's hammer, locked on: kept out for the next blow)
                    t_ = std::min(t_ + 1, std::max(kAfterLeast, kAgain));
                    break;
                }
                if (++t_ >= kAfter || (t_ >= kAfterLeast && !in.out)) step_ = Step::Rest, queued_ = false;
                break;
        }
        was_held_ = in.held;
        Out out;
        out.button = step_ != Step::Rest && !(step_ == Step::After && t_ >= kAfter);
        out.kept = step_ == Step::Kept || step_ == Step::Tap;
        out.mark = step_ == Step::Kept && hold_ >= kHold;
        out.mx = x_, out.my = y_;
        out.took = took;
        out.caught = step_ == Step::Caught;
        out.cancelled = cancelled;
        out.aiming = step_ != Step::Rest && !out.caught && (!out.kept || out.mark);  // (a bombchu's map: the sticks are the pointer's)
        if (step_ == Step::Tap && t_ < kTap) out.touch = there();
        if (step_ == Step::Down && t_ > 0) out.touch = there();
        return out;
    }
    // busy: an item is being used; drop: forget it at once (main.cpp: when the new controls are off).
    bool busy() const { return step_ != Step::Rest; }
    bool drawing() const { return step_ == Step::Map && again_ && t_ >= kMapDown; }  // (a bombchu's way: the Pointer's)
    void drop() { step_ = Step::Rest; }

private:
    // Rest: nothing; Arm: the button held, waiting for the item out; Down: the stylus down, moved; Kept: a bomb in his
    // hands; Tap: its throw; After: the button still held while he puts the item away; Map: a bombchu's map; Caught: the
    // hook holds on.
    enum class Step : uint8_t { Rest, Arm, Down, Kept, Tap, After, Map, Caught };
    static constexpr int kLeft = 3, kRight = 252, kTop = 3, kBottom = 188;
    void face(uint16_t angle) { way_ = float(angle) * (6.28318531f / 65536.0f); }
    // The mark on its way out from Link, unmoved by the stick: toward what he is locked on to, else the way he faces.
    // `k`: how far out it is, 0..1.
    void out(const In& in, const ItemReach& reach, float k) {
        const float px = float(in.tx - in.x), py = float(in.ty - in.y), far = std::hypot(px, py);
        if (in.lock && in.again) return void((x_ = float(in.tx), y_ = float(in.ty)));  // (Eox's hammer: right on it, where it is)
        if (!in.lock || far < 4.0f || (item_turned(in.item) && turned_)) return beside(in, reach.from + (reach.to - reach.from) * k);
        way_ = std::atan2(px, py);
        const float to = item_turned(in.item) ? reach.to : std::max(far, reach.from);
        beside(in, reach.from + (to - reach.from) * k);
    }
    // How far the screen's edge is from Link, that way.
    float edge(const In& in) const {
        const float sx = std::sin(way_), sy = std::cos(way_);
        float far = 400;
        if (sx > 0.01f) far = std::min(far, float(kRight - in.x) / sx);
        if (sx < -0.01f) far = std::min(far, float(kLeft - in.x) / sx);
        if (sy > 0.01f) far = std::min(far, float(kBottom - in.y) / sy);
        if (sy < -0.01f) far = std::min(far, float(kTop - in.y) / sy);
        return std::max(0.0f, far);
    }
    void beside(const In& in, float far) { x_ = float(in.x) + std::sin(way_) * far, y_ = float(in.y) + std::cos(way_) * far; }

    Touch there() const { return {true, std::clamp(int(std::lround(x_)), kLeft, kRight), std::clamp(int(std::lround(y_)), kTop, kBottom)}; }
    void tap() { step_ = Step::Tap, t_ = 0, moved_ = again_ = false; }
    // How much of its speed the stick moves it with, in a frame: the stick a little, slow; and it takes a moment to go as fast
    // as it will.
    float by(const In& in) {
        const float push = std::min(1.0f, std::hypot(in.dx, in.dy));
        const float t = push > in.dead ? (push - in.dead) / std::max(0.05f, 0.95f - in.dead) : 0.0f;
        pushed_ = t > 0 ? std::min(pushed_ + 1, kRamp) : 0;
        return (0.15f + 0.85f * std::min(1.0f, t * t)) * (0.35f + 0.65f * float(pushed_) / float(kRamp)) / 60.0f;
    }
    // The mark moved the stick's way, `by` of its speed (by()), kept on the screen.
    void slide(const In& in, float by) {
        const float push = std::hypot(in.dx, in.dy), speed = aim_speed(in.speed).mark;
        moved_ = true;
        x_ = std::clamp(x_ + in.dx / push * speed * by, float(kLeft), float(kRight));
        y_ = std::clamp(y_ + in.dy / push * speed * by, float(kTop), float(kBottom));
    }
    // What is in his hands: its mark.
    void mark(const In& in) {
        const float k = by(in);
        if (pushed_) slide(in, k);
        else if (in.mouse && !turned_) x_ = float(in.mx), y_ = float(in.my), moved_ = true;
        turned_ |= pushed_ > 0;  // (the stick's, then)
    }

    // The stylus while it is down (Step::Down): at the mouse, turned (a bow), moved by the stick, or out by itself.
    void move(const In& in) {
        const float by = this->by(in);
        const AimSpeed speed = aim_speed(in.speed);
        const ItemReach reach = item_reach(in.item);
        if (in.mouse && !moved_ && pushed_ == 0) {
            x_ = float(in.mx), y_ = float(in.my);
            return;
        }
        if (item_turned(in.item)) {
            if (pushed_) {  // (the short way round)
                constexpr float kTurn = 6.28318531f;
                const float most = speed.turn * by * (kTurn / 360.0f);
                turned_ = true;
                way_ += std::clamp(std::remainder(std::atan2(in.dx, in.dy) - way_, kTurn), -most, most);
            }
            slide_++;
            out(in, reach, std::min(1.0f, float(slide_) / float(kSlide)));
            // The stick all the way, and kept there: the stylus goes to the screen's edge, and the game's view that way with it.
            wide_ = std::clamp(wide_ + (pushed_ >= kRamp && std::hypot(in.dx, in.dy) > kAllTheWay ? 1 : -1), 0, kWide);
            if (wide_ > 0) beside(in, reach.to + std::max(0.0f, edge(in) - reach.to) * float(wide_) / float(kWide));
            return;
        }
        if (pushed_ && (in.held || moved_)) {
            if (!moved_ && !in.mouse) beside(in, reach.from);
            slide(in, by);
        } else if (!moved_) {
            if (!in.held || queued_) slide_++;  // (by itself, then: straight ahead; the hammer pressed again, as if let go)
            out(in, reach, std::min(1.0f, float(slide_) / float(kSlide)));
        }
    }

    Step step_ = Step::Rest;
    int t_ = 0, out_ = 0, pushed_ = 0, slide_ = 0, away_ = 0, hold_ = 0, wide_ = 0;
    bool again_ = false;  // (the button was pressed again)
    bool queued_ = false; // the hammer: pressed again meanwhile, another blow after this one
    bool was_held_ = false, moved_ = false, turned_ = false;  // (moved, turned: with the stick, since the button went down)
    float way_ = 0, x_ = 128, y_ = 96;       // the way he faces, or is turned to; the mark
};

// The gamepad's pointer over the touch screen (this file's header): moved by the right stick (or the left, where the game
// asks for the stylus), it touches while Act is held. Times are in frames, places in DS pixels.
class Pointer {
public:
    static constexpr int kShown = 300, kShownWaiting = 1200;  // frames at rest: while Link takes orders, while he does not
    static constexpr int kFree = 30;     // frames a screen or a choice has been there till the left stick may be its
    static constexpr int kInsist = 30;   // frames the right one is pushed for it to come where nothing asks for it
    // So far from a pen that draws, at most: it is not to run ahead of it. The pen goes after it, the faster the farther it
    // is, so how fast it draws goes with how fast the pointer is (Controls::aim_speed): 6 to 33 pixels, 18 at the middle.
    static float leash(int speed) { return aim_speed(speed).pointer / 14.0f; }
    struct In {
        float rx = 0, ry = 0;   // the right stick
        float lx = 0, ly = 0;   // the left one: the pointer's on what asks for it, let go of since (what walked Link out of
                                // a place, or into a talk, is not its)
        bool walking = false;   // the left one walks
        bool asked = false;     // the game waits for the stylus: a screen of its own, its pause, a talk's choices
        bool faded = false;     // the screen fades, or is faded
        bool leash = false;     // a route is being drawn, as fast as it goes and where it can: its pen is at (hx, hy)
        float hx = 0, hy = 0;
        bool pen = false;       // and a route's pen is there, at (hx, hy), drawing or not (the sea chart): Act draws from it
        bool still = false;     // it only presses: what it touches is not drawn along (at sea: that would turn the view)
        bool press = false, held = false;  // Act, pressed now, held
        bool control = false;   // Link takes orders
        int extra = 0;          // the widescreen's pixels at each side
        int speed = kAimNormal; // Controls::aim_speed
        float scale = 1;        // the game this many times slower than it should be: the pointer as much faster, in its frames
        float dead = 0.22f;     // the sticks' dead zone
    };
    // shown: it is to be drawn; touching: it touches where it is.
    struct Out {
        bool shown = false;
        float x = 0, y = 0;     // DS pixels; -extra .. 255 + extra
        bool touching = false;
        bool took = false;      // the press was the pointer's
    };

    // Once a frame of the game's: where the pointer is, and whether it is seen and touches. It hides after kShown frames
    // at rest (kShownWaiting while Link does not take orders), and when the left stick walks him.
    Out frame(const In& in) {
        float rx = in.rx, ry = in.ry;
        const float left_push = std::hypot(in.lx, in.ly);
        const bool use = in.asked && !in.faded;
        quiet_ = use ? std::min(quiet_ + 1, kFree) : 0;
        if (quiet_ < kFree) left_free_ = false;
        else if (left_push < 0.3f) left_free_ = true;
        if (left_free_ && left_push > std::max(0.5f, std::hypot(rx, ry))) rx = in.lx, ry = in.ly;
        if (!use && !in.control) {  // (an animation, a talk, from a place to another: it goes, and does not come by itself)
            const bool pushed = std::hypot(rx, ry) > std::max(0.5f, in.dead);
            insist_ = in.faded ? 0 : insist_ >= kInsist ? kInsist : pushed ? insist_ + 1 : 0;
            if (insist_ < kInsist) {
                rx = ry = 0;
                if (!touching_) shown_ = false;
            }
        } else {
            insist_ = 0;
        }
        if (touching_ && in.still) rx = ry = 0;
        const float push = std::min(1.0f, std::hypot(rx, ry));
        const float left = float(-in.extra), right = 255.0f + float(in.extra);
        if (push > in.dead) {
            const float t = (push - in.dead) / (1.0f - in.dead), v = aim_speed(in.speed).pointer * (0.08f + 0.92f * t * t) / 60.0f * in.scale;
            x_ += rx / push * v, y_ += ry / push * v;
            shown_ = true, rest_ = 0;
        } else if (!touching_) {
            rest_++;
        }
        if (touching_ && in.leash) {
            const float dx = x_ - in.hx, dy = y_ - in.hy, far = std::hypot(dx, dy), most = leash(in.speed);
            if (far > most) x_ = in.hx + dx * most / far, y_ = in.hy + dy * most / far;
        }
        x_ = std::clamp(x_, left, right), y_ = std::clamp(y_, 0.0f, 191.0f);
        if (shown_ && !touching_ && ((in.walking && in.control && push <= in.dead) || rest_ > (in.control ? kShown : kShownWaiting)))
            shown_ = false;
        Out out;
        if (!shown_ && in.pen && use && in.press) x_ = in.hx, y_ = in.hy, shown_ = true;  // (not to be seen: from the pen, then)
        if (shown_ && in.press && !in.faded) touching_ = out.took = true, rest_ = 0;
        else if (use && in.press) shown_ = out.took = true, rest_ = 0;  // (it comes with Act, to where it was)
        if (touching_ && !in.held && !in.press) touching_ = false;
        out.shown = shown_ && !in.faded, out.x = x_, out.y = y_, out.touching = touching_;
        return out;
    }
    // hide: away, and not touching; show: there (DS pixels), and seen.
    void hide() { shown_ = touching_ = false; }
    void place(float x, float y) { x_ = x, y_ = y; }  // (where it comes next)
    void show(float x, float y) { x_ = x, y_ = y, shown_ = true, rest_ = 0; }

private:
    float x_ = 128, y_ = 96;
    bool shown_ = false, touching_ = false;
    int rest_ = 0, quiet_ = 0, insist_ = 0;
    bool left_free_ = false;
};

}  // namespace ph
