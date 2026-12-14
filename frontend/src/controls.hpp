// What the keys, the mouse's buttons and a gamepad's do: the DS's buttons, moving Link, what he does (the new controls:
// ph_direct.hpp), and the port's own (the pause, save states, the screens, the microphone). The defaults are what they always did; what the player changes (the menu's
// Controls page, controls_page.hpp) is kept in controls.ini, in the data folder. No SDL calls here: main.cpp says what
// is held, and the tests too.
// Main types: Action, Binding, Controls (every action's slots, both ways of playing), HeldActions, Toggles, AxisAsk.
// SDL3's header for its key, button and axis codes only (tests/test_controls.cpp); implementation: controls.cpp.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace ph {

// Everything a binding can do. An ActionSet holds them as bits (action_bit); kIds in controls.cpp names them for controls.ini.
enum class Action : int8_t {
    // The DS's buttons, in ntr::Key's order (its bit: 1 << the action).
    A, B, Select, Start, Right, Left, Up, Down, R, L, X, Y,
    LinkUp, LinkDown, LinkLeft, LinkRight,  // the analog stick, all the way that way (ph_stick.hpp)
    Shout, Blow, Lid, Swap, Stack,
    Pause, Settings, SaveState, LoadState, Continue, FastForward,
    Fullscreen, Smooth, Fps, Shot,
    // The new controls', in ph::direct::Move's order; the item's button, the lock-on's. The items, turned to (in either way).
    Slash, Thrust, Spin, Target, Roll, Act, Item, Lock, NextItem, PrevItem,
    Count, None = -1
};
constexpr int kActionCount = int(Action::Count), kDsButtons = 12;
using ActionSet = uint64_t;
constexpr ActionSet action_bit(Action a) { return a == Action::None ? 0 : ActionSet(1) << int(a); }
constexpr ActionSet kDsButtonSet = (ActionSet(1) << kDsButtons) - 1;
constexpr ActionSet kLinkSet = action_bit(Action::LinkUp) | action_bit(Action::LinkDown) | action_bit(Action::LinkLeft) |
                               action_bit(Action::LinkRight);
constexpr int kFirstMove = int(Action::Slash), kMoveActions = int(Action::Item) - kFirstMove,  // (Item is not one)
              kDirectActions = int(Action::Lock) + 1 - kFirstMove;             // (the new way's alone)
constexpr ActionSet kMoveSet = ((ActionSet(1) << kMoveActions) - 1) << kFirstMove;

// A key, a mouse button (not the left one: it is the stylus), a gamepad's button, or half of one of its axes.
struct Binding {
    enum Kind : uint8_t { None, Key, Mouse, Button, Axis };
    Kind kind = None;
    int16_t code = 0;  // SDL_Scancode, SDL_BUTTON_*, SDL_GamepadButton; an axis: SDL_GamepadAxis * 2, + 1 its positive half
    static Binding key(int scancode) { return {Key, int16_t(scancode)}; }
    static Binding mouse(int button) { return {Mouse, int16_t(button)}; }
    static Binding pad(int button) { return {Button, int16_t(button)}; }
    static Binding axis(int axis, bool positive) { return {Axis, int16_t(axis * 2 + (positive ? 1 : 0))}; }
    explicit operator bool() const { return kind != None; }
    bool operator==(const Binding&) const = default;
    bool on_pad() const { return kind == Button || kind == Axis; }
    bool left_stick() const { return kind == Axis && code / 2 <= SDL_GAMEPAD_AXIS_LEFTY; }
    bool trigger() const { return kind == Axis && code / 2 >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER; }
};

// Each action's two keys (or mouse buttons), then its two of the gamepad's (from kPadSlot). A binding is one action's
// at most; an action's second is never alone.
constexpr int kSlotCount = 4, kPadSlot = 2;
using Slots = std::array<Binding, size_t(kSlotCount)>;

// The player's controls: every action's bindings for both ways of playing, and the settings beside them (controls.ini).
struct Controls {
    std::array<Slots, size_t(kActionCount)> at;     // of the way of playing chosen
    std::array<Slots, size_t(kActionCount)> other;  // and of the other one
    bool direct = false;      // the new way (a stick and buttons: ph_direct.hpp); else the game's own, with a stylus
    bool mic_toggle = false;  // shouting and blowing: pressed on and off, not held
    bool ff_toggle = false;   // fast-forward too
    int dead_zone = 1;        // the sticks': 0 small, 1 as it always was, 2 large, 3 largest (one that drifts)
    int aim_speed = 2;        // the new way's mark and pointer: 0 slowest .. 4 fastest (direct_touch.hpp)
    int draw_slow = 2;        // while the pointer draws the Sand of Hours (Bellum), the game this many times slower, less one: 0 not at all .. 3 x4
                              // (a symbol the game times, as the Sand of Hours' hourglass, drawn as fast as with a stylus)
    Controls();               // the defaults
    bool operator==(const Controls&) const = default;
    const Slots& operator[](Action a) const { return at[size_t(a)]; }
    Slots& operator[](Action a) { return at[size_t(a)]; }
};

// The way of playing: each keeps its own keys.
void set_direct(Controls& c, bool on);
// The defaults of one way or the other, everything else as it is in `c` (its other way's keys too).
Controls restored(const Controls& c);

// The action `b` does (None: nothing).
Action action_of(const Controls& c, const Binding& b);
// Whether a player may choose `b` for something: not Esc (the pause, always), Alt or the system key (the window's and
// the system's), nor the mouse's left button.
bool bindable(const Binding& b);

// Why a change was not made (No: it was), and, for assign(), whose the binding was.
enum class Refused : uint8_t {
    No,
    Reserved,   // `b` cannot be chosen, or what is there (the pause's Esc) cannot be changed
    LastPause,  // it would leave a gamepad without a sure way into the menu (surely)
};
struct Assigned {
    Refused refused = Refused::No;
    Action from = Action::None;  // whose it was
};
// Whether a gamepad surely has `b`: not its Guide button (the system takes it), nor the left stick (Link may have it).
bool surely(const Binding& b);
// `b` in slot 0-3 of `a`; whoever had it loses it. (Already in `a`'s other one: they change places.)
Assigned assign(Controls& c, Action a, int slot, const Binding& b);
// Slot 0-3 of `a` emptied (its second moves up). Refused for the pause's Esc, or the menu's last sure gamepad button.
Refused clear(Controls& c, Action a, int slot);

// The layout with WASD moving Link (J K U I the face buttons, Q E the shoulders), and off again: what is still on its
// keys back to the defaults. What either takes a key from gets another.
enum class Wasd : uint8_t { Off, On, Part };  // (Part: turned on, then some of it changed)
Wasd wasd(const Controls& c);
void set_wasd(Controls& c, bool on);

// The gamepad's face buttons: by place (the defaults: the right one is the DS's A, the bottom one its B; the game has them
// as the D-pad's mirror, so what is at the right of the screen is the right one), or by the letters on an Xbox gamepad's,
// which are the other way round.
enum class Letters : uint8_t { Place, Letter, Mixed };  // (Mixed: some of them changed)
Letters letters(const Controls& c);
// Whoever had them loses them. False, and nothing changed, when that would leave a gamepad without a way into the menu.
bool set_letters(Controls& c, bool by_letter);

// controls.ini: "a.keys=x, j", "swap.pad=left_trigger" (what differs from the defaults, so deleting it restores them).
// Reading skips whatever it does not know; `others` are those lines (a newer version's), to be written again.
// read_line: one line into `c` (true: it was understood); read_controls: a whole file, from the defaults; write_controls:
// the file for `c`, `others` kept after its header; action_id: an action's name there ("" for None).
bool read_line(Controls& c, const std::string& line);
Controls read_controls(std::istream& in, std::vector<std::string>* others = nullptr);
void write_controls(std::ostream& out, const Controls& c, const std::vector<std::string>& others = {});
const char* action_id(Action a);

// A gamepad as it is now.
struct PadNow {
    std::array<bool, size_t(SDL_GAMEPAD_BUTTON_COUNT)> button{};
    std::array<int16_t, size_t(SDL_GAMEPAD_AXIS_COUNT)> axis{};
};

// The actions held. (It remembers the gamepad's axes: they let go lower than they press.)
class HeldActions {
public:
    // `keys`: SDL_GetKeyboardState's; `mouse`: the mouse's buttons; `pad` may be null. `analog`: the left stick moves
    // Link, and is nothing else's.
    ActionSet update(const Controls& c, const bool* keys, uint32_t mouse, const PadNow* pad, bool analog);
    // Of those, the ones an axis holds (an axis has no presses of its own to hear of): a stick, a trigger.
    ActionSet by_stick() const { return by_stick_; }
    ActionSet by_trigger() const { return by_trigger_; }

private:
    std::array<bool, size_t(SDL_GAMEPAD_AXIS_COUNT) * 2> half_{};  // each axis's halves pushed
    ActionSet by_stick_ = 0, by_trigger_ = 0;
};

// Shouting, blowing and fast-forward: held, or on and off by presses (Controls::mic_toggle, ff_toggle).
class Toggles {
public:
    // `live`: the actions held that are the game's; `begun`: of them, the ones pressed just now. `pad`: there is a
    // gamepad; `analog`: its left stick moves Link. Which of the three are on; one that nothing could turn off again is
    // off.
    ActionSet update(const Controls& c, ActionSet live, ActionSet begun, bool pad, bool analog);
    void clear() { on_ = 0; }

private:
    ActionSet on_ = 0;
};

// An axis asked for (the Controls page): one pushed since it was at rest, the one pushed most.
class AxisAsk {
public:
    // Once a frame while the page waits for one (`asking`): the half axis chosen, or an empty Binding.
    Binding update(const PadNow* pad, bool asking);

private:
    std::array<bool, size_t(SDL_GAMEPAD_AXIS_COUNT)> rest_{};
};

// The actions of the keys and buttons that close the menu: held still, they are not the game's until let go.
ActionSet closing(const Controls& c);

// Where the keys that move Link point: -1..1, y down, as long as a stick pushed all the way (a diagonal too).
void link_direction(ActionSet held, float& x, float& y);
// The sticks' dead zones for Controls::dead_zone: moving Link, and as a D-pad.
float link_dead_zone(int dead_zone);
float dpad_dead_zone(int dead_zone);

}  // namespace ph
