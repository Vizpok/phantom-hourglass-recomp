// The bindings (controls.hpp): the defaults of both ways of playing, changing them under the rules (Esc stays the pause's,
// a gamepad always keeps a way into the menu), the WASD and face-button presets, controls.ini's text, and what is held
// from the keyboard, the mouse and a gamepad's state. SDL's headers for its codes only, no SDL calls
// (tests/test_controls.cpp).
#include "controls.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <istream>
#include <iterator>
#include <ostream>
#include <sstream>

namespace ph {
namespace {

// Each action's name in controls.ini, in Action's order.
constexpr std::array<const char*, size_t(kActionCount)> kIds = {
    "a", "b", "select", "start", "right", "left", "up", "down", "r", "l", "x", "y",
    "link_up", "link_down", "link_left", "link_right",
    "shout", "blow", "lid", "swap", "stack",
    "pause", "settings", "save_state", "load_state", "continue", "fast_forward",
    "fullscreen", "smooth", "fps", "shot",
    "slash", "thrust", "spin", "target", "roll", "act", "item", "lock", "next_item", "prev_item"};

// A code's name in controls.ini. kKeys: the keys that are not a letter, a digit, F1-F12 or the keypad's digits (those are
// spelled out in binding_id); kMouse, kButtons, kAxes: all there are.
struct Named {
    int code;
    const char* id;
};
constexpr Named kKeys[] = {
    {SDL_SCANCODE_RETURN, "enter"}, {SDL_SCANCODE_ESCAPE, "escape"}, {SDL_SCANCODE_BACKSPACE, "backspace"},
    {SDL_SCANCODE_TAB, "tab"}, {SDL_SCANCODE_SPACE, "space"}, {SDL_SCANCODE_MINUS, "minus"},
    {SDL_SCANCODE_EQUALS, "equals"}, {SDL_SCANCODE_LEFTBRACKET, "left_bracket"},
    {SDL_SCANCODE_RIGHTBRACKET, "right_bracket"}, {SDL_SCANCODE_BACKSLASH, "backslash"},
    {SDL_SCANCODE_SEMICOLON, "semicolon"}, {SDL_SCANCODE_APOSTROPHE, "apostrophe"}, {SDL_SCANCODE_GRAVE, "grave"},
    {SDL_SCANCODE_COMMA, "comma"}, {SDL_SCANCODE_PERIOD, "period"}, {SDL_SCANCODE_SLASH, "slash"},
    {SDL_SCANCODE_CAPSLOCK, "caps_lock"}, {SDL_SCANCODE_PRINTSCREEN, "print_screen"},
    {SDL_SCANCODE_SCROLLLOCK, "scroll_lock"}, {SDL_SCANCODE_PAUSE, "pause"}, {SDL_SCANCODE_INSERT, "insert"},
    {SDL_SCANCODE_HOME, "home"}, {SDL_SCANCODE_PAGEUP, "page_up"}, {SDL_SCANCODE_DELETE, "delete"},
    {SDL_SCANCODE_END, "end"}, {SDL_SCANCODE_PAGEDOWN, "page_down"}, {SDL_SCANCODE_RIGHT, "right"},
    {SDL_SCANCODE_LEFT, "left"}, {SDL_SCANCODE_DOWN, "down"}, {SDL_SCANCODE_UP, "up"},
    {SDL_SCANCODE_NUMLOCKCLEAR, "num_lock"}, {SDL_SCANCODE_KP_DIVIDE, "num_divide"},
    {SDL_SCANCODE_KP_MULTIPLY, "num_multiply"}, {SDL_SCANCODE_KP_MINUS, "num_minus"},
    {SDL_SCANCODE_KP_PLUS, "num_plus"}, {SDL_SCANCODE_KP_ENTER, "num_enter"}, {SDL_SCANCODE_KP_PERIOD, "num_period"},
    {SDL_SCANCODE_NONUSBACKSLASH, "iso"}, {SDL_SCANCODE_APPLICATION, "menu"}, {SDL_SCANCODE_LCTRL, "left_ctrl"},
    {SDL_SCANCODE_LSHIFT, "left_shift"}, {SDL_SCANCODE_LALT, "left_alt"}, {SDL_SCANCODE_LGUI, "left_system"},
    {SDL_SCANCODE_RCTRL, "right_ctrl"}, {SDL_SCANCODE_RSHIFT, "right_shift"}, {SDL_SCANCODE_RALT, "right_alt"},
    {SDL_SCANCODE_RGUI, "right_system"}};
constexpr Named kMouse[] = {{SDL_BUTTON_MIDDLE, "mouse_middle"}, {SDL_BUTTON_RIGHT, "mouse_right"},
                            {SDL_BUTTON_X1, "mouse_4"}, {SDL_BUTTON_X2, "mouse_5"}};
constexpr Named kButtons[] = {
    {SDL_GAMEPAD_BUTTON_SOUTH, "south"}, {SDL_GAMEPAD_BUTTON_EAST, "east"}, {SDL_GAMEPAD_BUTTON_WEST, "west"},
    {SDL_GAMEPAD_BUTTON_NORTH, "north"}, {SDL_GAMEPAD_BUTTON_BACK, "back"}, {SDL_GAMEPAD_BUTTON_GUIDE, "guide"},
    {SDL_GAMEPAD_BUTTON_START, "start"}, {SDL_GAMEPAD_BUTTON_LEFT_STICK, "left_stick"},
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, "right_stick"}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "left_shoulder"},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "right_shoulder"}, {SDL_GAMEPAD_BUTTON_DPAD_UP, "dpad_up"},
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "dpad_down"}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "dpad_left"},
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "dpad_right"}};
// (an axis: * 2, + 1 its positive half; the triggers have only that one)
constexpr Named kAxes[] = {{0, "left_x-"}, {1, "left_x+"}, {2, "left_y-"}, {3, "left_y+"}, {4, "right_x-"}, {5, "right_x+"},
                           {6, "right_y-"}, {7, "right_y+"}, {9, "left_trigger"}, {11, "right_trigger"}};
// The settings' values in controls.ini, in the order of their numbers in Controls.
constexpr const char* kDeadZones[] = {"small", "normal", "large", "largest"};
constexpr const char* kHold[] = {"hold", "toggle"};
constexpr const char* kAimSpeedIds[] = {"slowest", "slow", "normal", "fast", "fastest"};
constexpr const char* kDrawSlowIds[] = {"off", "x2", "x3", "x4"};

// A code's name in `names` (null: none), and a name's code (-1: none).
template <size_t N>
const char* id_of(const Named (&names)[N], int code) {
    for (const Named& n : names)
        if (n.code == code) return n.id;
    return nullptr;
}
template <size_t N>
int code_of(const Named (&names)[N], const std::string& id) {
    for (const Named& n : names)
        if (id == n.id) return n.code;
    return -1;
}

// How `b` is written in controls.ini ("j", "f5", "num_3", "east", "left_trigger"; unnamed ones as "key<n>", "button<n>").
std::string binding_id(const Binding& b) {
    switch (b.kind) {
        case Binding::Key:
            if (b.code >= SDL_SCANCODE_A && b.code <= SDL_SCANCODE_Z) return std::string(1, char('a' + b.code - SDL_SCANCODE_A));
            if (b.code >= SDL_SCANCODE_1 && b.code <= SDL_SCANCODE_0) return std::string(1, "1234567890"[b.code - SDL_SCANCODE_1]);
            if (b.code >= SDL_SCANCODE_F1 && b.code <= SDL_SCANCODE_F12) return "f" + std::to_string(b.code - SDL_SCANCODE_F1 + 1);
            if (b.code >= SDL_SCANCODE_KP_1 && b.code <= SDL_SCANCODE_KP_0)
                return std::string("num_") + "1234567890"[b.code - SDL_SCANCODE_KP_1];
            if (const char* id = id_of(kKeys, b.code)) return id;
            return "key" + std::to_string(b.code);
        case Binding::Mouse: return id_of(kMouse, b.code) ? id_of(kMouse, b.code) : "";
        case Binding::Button:
            if (const char* id = id_of(kButtons, b.code)) return id;
            return "button" + std::to_string(b.code);
        case Binding::Axis: return id_of(kAxes, b.code) ? id_of(kAxes, b.code) : "";
        default: return {};
    }
}

// The number after `prefix`, 0 to `last`; -1: `s` is not that.
int number_after(const std::string& s, const char* prefix, int last) {
    const size_t n = std::strlen(prefix);
    if (s.size() <= n || s.size() > n + 3 || s.compare(0, n, prefix) != 0) return -1;
    for (size_t i = n; i < s.size(); i++)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return -1;
    const int v = std::atoi(s.c_str() + n);
    return v <= last ? v : -1;
}

// binding_id's opposite: a gamepad's name when `pad`, else a key's or a mouse button's. Unknown: an empty Binding.
Binding parse_binding(const std::string& s, bool pad) {
    if (pad) {
        if (const int n = code_of(kButtons, s); n >= 0) return Binding::pad(n);
        if (const int n = code_of(kAxes, s); n >= 0) return {Binding::Axis, int16_t(n)};
        if (const int n = number_after(s, "button", SDL_GAMEPAD_BUTTON_COUNT - 1); n >= 0) return Binding::pad(n);
        return {};
    }
    if (s.size() == 1) {
        if (s[0] >= 'a' && s[0] <= 'z') return Binding::key(SDL_SCANCODE_A + (s[0] - 'a'));
        if (s[0] == '0') return Binding::key(SDL_SCANCODE_0);
        if (s[0] >= '1' && s[0] <= '9') return Binding::key(SDL_SCANCODE_1 + (s[0] - '1'));
        return {};
    }
    if (const int n = code_of(kKeys, s); n >= 0) return Binding::key(n);
    if (const int n = code_of(kMouse, s); n >= 0) return Binding::mouse(n);
    if (const int n = number_after(s, "f", 12); n >= 1) return Binding::key(SDL_SCANCODE_F1 + n - 1);
    if (const int n = number_after(s, "num_", 9); n >= 0) return Binding::key(n ? SDL_SCANCODE_KP_1 + n - 1 : SDL_SCANCODE_KP_0);
    if (const int n = number_after(s, "key", SDL_SCANCODE_COUNT - 1); n >= SDL_SCANCODE_A) return Binding::key(n);
    return {};
}

// No hole before an action's second key, or the gamepad's.
void close_up(Slots& s) {
    for (const size_t i : {size_t(0), size_t(kPadSlot)})
        if (!s[i] && s[i + 1]) std::swap(s[i], s[i + 1]);
}

// Takes `b` from whoever has it.
Action take(Controls& c, const Binding& b) {
    const Action from = action_of(c, b);
    if (from == Action::None) return from;
    for (Binding& slot : c[from])
        if (slot == b) slot = {};
    close_up(c[from]);
    return from;
}

// An action has a gamepad binding every gamepad surely has (surely()); the menu can surely be opened from a gamepad.
bool sure_slots(const Slots& p) { return surely(p[kPadSlot]) || surely(p[kPadSlot + 1]); }
// (Start, held, opens the menu too: start_hold.hpp)
bool sure_pause(const Controls& c) { return sure_slots(c[Action::Pause]) || sure_slots(c[Action::Start]); }

// The pause keeps Esc, first of its keys, and a button a gamepad surely has, if Start has none.
void keep_pause(Controls& c) {
    Slots& p = c[Action::Pause];
    const Binding esc = Binding::key(SDL_SCANCODE_ESCAPE);
    take(c, esc);
    if (p[0]) p[1] = p[0];
    p[0] = esc;
    if (sure_pause(c)) return;
    const Controls defaults;
    const Binding sure = Binding::pad(SDL_GAMEPAD_BUTTON_LEFT_STICK), second = p[kPadSlot] ? p[kPadSlot] : defaults[Action::Pause][kPadSlot];
    for (const Binding& b : {sure, second}) take(c, b);
    p[kPadSlot] = sure, p[kPadSlot + 1] = second;
}
void keep_pauses(Controls& c) {  // (both ways')
    for (int i = 0; i < 2; i++) keep_pause(c), std::swap(c.at, c.other);
}

// `s` without spaces at either end, in lower case.
std::string trimmed(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    std::string out = s.substr(a, b - a);
    for (char& ch : out) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

}  // namespace

// The defaults: `at` the game's own way's, `other` the new way's (built from the first, then swapped in).
Controls::Controls() {
    using B = Binding;
    const auto set = [this](Action a, B k0, B k1 = {}, B p0 = {}, B p1 = {}) { at[size_t(a)] = {k0, k1, p0, p1}; };
    const auto key = [](SDL_Scancode k) { return B::key(k); };
    const auto pad = [](SDL_GamepadButton b) { return B::pad(b); };
    // The gamepad by position (the DS's A is the right face button, as on a Nintendo pad); its left stick is a D-pad too.
    set(Action::A, key(SDL_SCANCODE_X), {}, pad(SDL_GAMEPAD_BUTTON_EAST));
    set(Action::B, key(SDL_SCANCODE_Z), {}, pad(SDL_GAMEPAD_BUTTON_SOUTH));
    set(Action::X, key(SDL_SCANCODE_S), {}, pad(SDL_GAMEPAD_BUTTON_NORTH));
    set(Action::Y, key(SDL_SCANCODE_A), {}, pad(SDL_GAMEPAD_BUTTON_WEST));
    set(Action::L, key(SDL_SCANCODE_Q), {}, pad(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER));
    set(Action::R, key(SDL_SCANCODE_W), {}, pad(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER));
    set(Action::Start, key(SDL_SCANCODE_RETURN), {}, pad(SDL_GAMEPAD_BUTTON_START));
    set(Action::Select, key(SDL_SCANCODE_RSHIFT), key(SDL_SCANCODE_BACKSPACE), pad(SDL_GAMEPAD_BUTTON_BACK));
    set(Action::Up, key(SDL_SCANCODE_UP), {}, pad(SDL_GAMEPAD_BUTTON_DPAD_UP), B::axis(SDL_GAMEPAD_AXIS_LEFTY, false));
    set(Action::Down, key(SDL_SCANCODE_DOWN), {}, pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN), B::axis(SDL_GAMEPAD_AXIS_LEFTY, true));
    set(Action::Left, key(SDL_SCANCODE_LEFT), {}, pad(SDL_GAMEPAD_BUTTON_DPAD_LEFT), B::axis(SDL_GAMEPAD_AXIS_LEFTX, false));
    set(Action::Right, key(SDL_SCANCODE_RIGHT), {}, pad(SDL_GAMEPAD_BUTTON_DPAD_RIGHT), B::axis(SDL_GAMEPAD_AXIS_LEFTX, true));
    // The microphone: noise for shouting, the blow sample. The lid, closed.
    set(Action::Shout, key(SDL_SCANCODE_M), {}, pad(SDL_GAMEPAD_BUTTON_RIGHT_STICK));
    set(Action::Blow, key(SDL_SCANCODE_N), {}, pad(SDL_GAMEPAD_BUTTON_LEFT_STICK));
    set(Action::Lid, key(SDL_SCANCODE_C));
    // (the right button: the mouse is kept on the touch screen)
    set(Action::Swap, key(SDL_SCANCODE_TAB), B::mouse(SDL_BUTTON_RIGHT), B::axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true));
    set(Action::Stack, key(SDL_SCANCODE_F2));
    set(Action::Pause, key(SDL_SCANCODE_ESCAPE), {}, pad(SDL_GAMEPAD_BUTTON_GUIDE));  // (and Start, held)
    set(Action::Settings, key(SDL_SCANCODE_F1));
    set(Action::SaveState, key(SDL_SCANCODE_F5));
    set(Action::LoadState, key(SDL_SCANCODE_F8));
    set(Action::Continue, key(SDL_SCANCODE_F9));
    set(Action::FastForward, key(SDL_SCANCODE_GRAVE));
    set(Action::Fullscreen, key(SDL_SCANCODE_F11));
    set(Action::Smooth, key(SDL_SCANCODE_F3));
    set(Action::Fps, key(SDL_SCANCODE_F4));
    set(Action::Shot, key(SDL_SCANCODE_F12));

    // The new way: the left hand moves, the right one does. What is not here is as above.
    const auto original = at;
    const auto axis = [](SDL_GamepadAxis a, bool positive) { return B::axis(a, positive); };
    set(Action::LinkUp, key(SDL_SCANCODE_W));
    set(Action::LinkLeft, key(SDL_SCANCODE_A));
    set(Action::LinkDown, key(SDL_SCANCODE_S));
    set(Action::LinkRight, key(SDL_SCANCODE_D));
    set(Action::Slash, key(SDL_SCANCODE_J), {}, pad(SDL_GAMEPAD_BUTTON_WEST));
    set(Action::Thrust, key(SDL_SCANCODE_K), {}, pad(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER));  // (and at an enemy near, a jump)
    set(Action::Spin, key(SDL_SCANCODE_L), {}, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true));
    set(Action::Roll, key(SDL_SCANCODE_SPACE), {}, pad(SDL_GAMEPAD_BUTTON_EAST));
    set(Action::Act, key(SDL_SCANCODE_E), {}, pad(SDL_GAMEPAD_BUTTON_SOUTH));
    set(Action::Item, key(SDL_SCANCODE_Q), {}, pad(SDL_GAMEPAD_BUTTON_NORTH));
    set(Action::Lock, key(SDL_SCANCODE_LSHIFT), {}, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true));
    set(Action::NextItem, key(SDL_SCANCODE_R), {}, pad(SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
    set(Action::PrevItem, key(SDL_SCANCODE_F), {}, pad(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    set(Action::Swap, key(SDL_SCANCODE_TAB), B::mouse(SDL_BUTTON_RIGHT), pad(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER));
    // (the DS's: its D-pad says all its face buttons do, and its shoulders are the item's. The gamepad's goes to the items;
    // up and down are its menu and its map, and View, which would be its inventory -- in the menu too --, its items' bar.)
    set(Action::A, key(SDL_SCANCODE_X));
    set(Action::B, key(SDL_SCANCODE_Z));
    set(Action::X, key(SDL_SCANCODE_U));
    set(Action::Y, key(SDL_SCANCODE_Y));
    set(Action::L, key(SDL_SCANCODE_O));
    set(Action::R, key(SDL_SCANCODE_P));
    set(Action::Up, key(SDL_SCANCODE_UP));
    set(Action::Down, key(SDL_SCANCODE_DOWN), {}, pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN));
    set(Action::Left, key(SDL_SCANCODE_LEFT), {}, pad(SDL_GAMEPAD_BUTTON_DPAD_UP));
    set(Action::Right, key(SDL_SCANCODE_RIGHT), {}, pad(SDL_GAMEPAD_BUTTON_BACK));
    set(Action::Select, key(SDL_SCANCODE_RSHIFT), key(SDL_SCANCODE_BACKSPACE));
    other = at;
    at = original;
}

void set_direct(Controls& c, bool on) {
    if (c.direct == on) return;
    std::swap(c.at, c.other);
    c.direct = on;
}

Controls restored(const Controls& c) {
    Controls out;
    set_direct(out, c.direct);
    out.other = c.other;
    return out;
}

Action action_of(const Controls& c, const Binding& b) {
    if (!b) return Action::None;
    for (int a = 0; a < kActionCount; a++)
        for (const Binding& slot : c.at[size_t(a)])
            if (slot == b) return Action(a);
    return Action::None;
}

bool bindable(const Binding& b) {
    switch (b.kind) {
        case Binding::Key:
            return b.code >= SDL_SCANCODE_A && b.code < SDL_SCANCODE_COUNT && b.code != SDL_SCANCODE_ESCAPE &&
                   b.code != SDL_SCANCODE_LALT && b.code != SDL_SCANCODE_RALT && b.code != SDL_SCANCODE_LGUI &&
                   b.code != SDL_SCANCODE_RGUI;
        case Binding::Mouse: return id_of(kMouse, b.code) != nullptr;
        case Binding::Button: return b.code >= 0 && b.code < SDL_GAMEPAD_BUTTON_COUNT;
        case Binding::Axis: return id_of(kAxes, b.code) != nullptr;
        default: return false;
    }
}

bool surely(const Binding& b) {
    return b.on_pad() && b != Binding::pad(SDL_GAMEPAD_BUTTON_GUIDE) && !b.left_stick();
}

Assigned assign(Controls& c, Action a, int slot, const Binding& b) {
    if (a == Action::None || slot < 0 || slot >= kSlotCount || !bindable(b) || b.on_pad() != (slot >= kPadSlot))
        return {Refused::Reserved};
    if (a == Action::Pause && slot == 0) return {Refused::Reserved};  // (Esc)
    const Action from = action_of(c, b);
    Slots& s = c[a];
    if (from == a) {
        for (Binding& other : s)
            if (other == b) {
                std::swap(other, s[size_t(slot)]);
                break;
            }
        close_up(s);
        return {};
    }
    Controls after = c;
    take(after, b);
    after[a][size_t(slot)] = b;
    close_up(after[a]);
    if (!sure_pause(after)) return {Refused::LastPause, from};
    c = after;
    return {Refused::No, from};
}

Refused clear(Controls& c, Action a, int slot) {
    if (a == Action::None || slot < 0 || slot >= kSlotCount) return Refused::Reserved;
    Slots& s = c[a];
    if (a == Action::Pause && slot == 0) return Refused::Reserved;
    const Binding was = s[size_t(slot)];
    s[size_t(slot)] = {};
    if (!sure_pause(c)) return s[size_t(slot)] = was, Refused::LastPause;
    close_up(s);
    return Refused::No;
}

// ---- the WASD layout ----------------------------------------------------------------------------------------------
namespace {
// An action and the key (SDL_Scancode) a layout gives it.
struct Preset {
    Action action;
    int key;
};
constexpr Preset kWasd[] = {
    {Action::LinkUp, SDL_SCANCODE_W}, {Action::LinkLeft, SDL_SCANCODE_A}, {Action::LinkDown, SDL_SCANCODE_S},
    {Action::LinkRight, SDL_SCANCODE_D}, {Action::A, SDL_SCANCODE_J}, {Action::B, SDL_SCANCODE_K},
    {Action::X, SDL_SCANCODE_U}, {Action::Y, SDL_SCANCODE_I}, {Action::L, SDL_SCANCODE_Q}, {Action::R, SDL_SCANCODE_E},
    {Action::Start, SDL_SCANCODE_RETURN}, {Action::Select, SDL_SCANCODE_RSHIFT}};
// What is left without a key is given its own if it is free, else one of these.
constexpr int kSpare[] = {SDL_SCANCODE_H, SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_L, SDL_SCANCODE_T, SDL_SCANCODE_G,
                          SDL_SCANCODE_V, SDL_SCANCODE_B, SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F10};

// Each action of `keys` on its key (0: on none); those of `kept` stay as they are.
void set_layout(Controls& c, const Preset (&keys)[std::size(kWasd)], const std::array<bool, std::size(kWasd)>& kept) {
    const Controls defaults;
    std::array<bool, size_t(kActionCount)> had{}, chosen{};
    for (int a = 0; a < kActionCount; a++) had[size_t(a)] = bool(c.at[size_t(a)][0]);
    for (size_t i = 0; i < std::size(keys); i++)
        if (!kept[i]) chosen[size_t(keys[i].action)] = true, c[keys[i].action][0] = c[keys[i].action][1] = {};
    for (size_t i = 0; i < std::size(keys); i++)
        if (keys[i].key && !kept[i]) take(c, Binding::key(keys[i].key)), c[keys[i].action][0] = Binding::key(keys[i].key);
    for (size_t i = 0; i < std::size(keys); i++)  // (Select keeps its second, Backspace)
        if (const Binding second = defaults[keys[i].action][1]; second && !kept[i] && action_of(c, second) == Action::None)
            c[keys[i].action][1] = second;
    for (int i = 0; i < kActionCount; i++) {
        Slots& s = c.at[size_t(i)];
        if (s[0] || !had[size_t(i)] || chosen[size_t(i)]) continue;
        for (const size_t k : {size_t(0), size_t(1)})
            if (const Binding b = defaults.at[size_t(i)][k]; b && !s[0] && action_of(c, b) == Action::None) s[0] = b;
        for (const int k : kSpare)
            if (!s[0] && action_of(c, Binding::key(k)) == Action::None) s[0] = Binding::key(k);
    }
}
// The preset's action has the preset's key first.
bool on_its_key(const Controls& c, const Preset& p) { return c[p.action][0] == Binding::key(p.key); }
}  // namespace

Wasd wasd(const Controls& c) {
    bool all = true, some = false;
    for (const Preset& p : kWasd) {
        all = all && on_its_key(c, p);
        some = some || ((kLinkSet & action_bit(p.action)) != 0 && on_its_key(c, p));
    }
    return all ? Wasd::On : some ? Wasd::Part : Wasd::Off;
}

void set_wasd(Controls& c, bool on) {
    std::array<bool, std::size(kWasd)> kept{};
    if (on) return set_layout(c, kWasd, kept);
    Preset back[std::size(kWasd)];
    const Controls defaults;
    for (size_t i = 0; i < std::size(kWasd); i++) {
        back[i] = {kWasd[i].action, defaults[kWasd[i].action][0].code};
        kept[i] = !on_its_key(c, kWasd[i]);  // (changed since: the player's own)
    }
    set_layout(c, back, kept);
}

// ---- the gamepad's face buttons -----------------------------------------------------------------------------------
namespace {
// A DS face button and its gamepad button (SDL_GamepadButton) by place, and by letter.
struct Face {
    Action action;
    int place, letter;
};
constexpr Face kFaces[] = {{Action::A, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH},
                           {Action::B, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST},
                           {Action::X, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST},
                           {Action::Y, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH}};
}  // namespace

Letters letters(const Controls& c) {
    bool place = true, letter = true;
    for (const Face& f : kFaces) {
        place = place && c[f.action][kPadSlot] == Binding::pad(f.place);
        letter = letter && c[f.action][kPadSlot] == Binding::pad(f.letter);
    }
    return place ? Letters::Place : letter ? Letters::Letter : Letters::Mixed;
}

bool set_letters(Controls& c, bool by_letter) {
    Controls after = c;
    for (Slots& s : after.at) {  // (the four, whichever they are for)
        for (const Face& f : kFaces)
            for (Binding& b : s)
                if (b == Binding::pad(f.place)) b = {};
    }
    for (const Face& f : kFaces) {
        Slots& s = after[f.action];
        if (s[kPadSlot] && !s[kPadSlot + 1]) s[kPadSlot + 1] = s[kPadSlot];  // (another of its own: its second)
        s[kPadSlot] = Binding::pad(by_letter ? f.letter : f.place);
    }
    for (Slots& s : after.at) close_up(s);
    if (!sure_pause(after)) return false;
    c = after;
    return true;
}

// ---- controls.ini -------------------------------------------------------------------------------------------------
const char* action_id(Action a) { return a == Action::None || a == Action::Count ? "" : kIds[size_t(a)]; }

namespace {
// "slash.keys" or "slash.pad", and the names of its keys.
bool take_keys(Controls& c, const std::string& k, const std::string& v) {
    const size_t dot = k.rfind('.');
    if (dot == std::string::npos) return false;
    const std::string id = k.substr(0, dot), side = k.substr(dot + 1);
    const auto found = std::find_if(kIds.begin(), kIds.end(), [&id](const char* name) { return id == name; });
    if (found == kIds.end() || (side != "keys" && side != "pad")) return false;
    const bool pad = side == "pad";
    const Action a = Action(found - kIds.begin());
    const size_t most = a == Action::Pause && !pad ? 1 : 2;  // (beside its Esc)
    std::array<Binding, 2> got{};
    size_t count = 0;
    bool known = v.empty();  // (nothing: nothing does it)
    std::stringstream parts(v);
    for (std::string part; std::getline(parts, part, ',');) {
        const Binding b = parse_binding(trimmed(part), pad);
        if (a == Action::Pause && b == Binding::key(SDL_SCANCODE_ESCAPE)) known = true;
        if (!bindable(b) || b == got[0] || b == got[1]) continue;
        known = true;
        if (count < most) got[count++] = b;
    }
    if (!known) return false;  // (none of it could be read: as it was)
    const size_t first = pad ? size_t(kPadSlot) : 0;
    c[a][first] = c[a][first + 1] = {};
    for (const Binding& b : got) take(c, b);
    c[a][first] = got[0], c[a][first + 1] = got[1];
    return true;
}

// A line; the pause may be without its own after it (keep_pause).
bool take_line(Controls& c, const std::string& raw) {
    const std::string line = trimmed(raw);
    const size_t eq = line.find('=');
    if (line.empty() || line[0] == '#' || eq == std::string::npos) return false;
    const std::string k = trimmed(line.substr(0, eq)), v = trimmed(line.substr(eq + 1));
    const auto choice = [&v](const auto& names) {
        for (size_t i = 0; i < std::size(names); i++)
            if (v == names[i]) return int(i);
        return -1;
    };
    if (k == "movement") {
        if (v != "new" && v != "original") return false;
        set_direct(c, v == "new");
        return true;
    }
    if (k.compare(0, 4, "new.") == 0) {  // (the new way's keys, whichever is chosen)
        const bool was = c.direct;
        set_direct(c, true);
        const bool known = take_keys(c, k.substr(4), v);
        set_direct(c, was);
        return known;
    }
    if (k == "mic" || k == "fast_forward") {
        const int n = choice(kHold);
        if (n >= 0) (k == "mic" ? c.mic_toggle : c.ff_toggle) = n == 1;
        return n >= 0;
    }
    if (k == "aim_speed") {
        const int n = choice(kAimSpeedIds);
        if (n >= 0) c.aim_speed = n;
        return n >= 0;
    }
    if (k == "draw_slow") {
        const int n = choice(kDrawSlowIds);
        if (n >= 0) c.draw_slow = n;
        return n >= 0;
    }
    if (k == "dead_zone") {
        const int n = choice(kDeadZones);
        if (n >= 0) c.dead_zone = n;
        return n >= 0;
    }
    const bool was = c.direct;  // (the others are the game's own way's)
    set_direct(c, false);
    const bool known = take_keys(c, k, v);
    set_direct(c, was);
    return known;
}
}  // namespace
bool read_line(Controls& c, const std::string& line) {
    const bool known = take_line(c, line);
    keep_pauses(c);
    return known;
}

namespace {
constexpr const char* kHead = "# Phantom Hourglass recomp controls: what differs from the defaults (deleted, they are back).";
constexpr size_t kOthers = 64, kOtherLine = 200;  // (the lines kept, and how long: a file may be anything)
// An unknown line to write back: not blank, not too long, not the header, no control characters but a tab.
bool worth_keeping(const std::string& line) {
    return !trimmed(line).empty() && line.size() <= kOtherLine && line.compare(0, 36, kHead, 36) != 0 &&
           std::none_of(line.begin(), line.end(), [](unsigned char ch) { return ch < 0x20 && ch != 0x09; });
}
}  // namespace

// From the defaults, line by line (a UTF-8 BOM and CR line ends are taken off).
Controls read_controls(std::istream& in, std::vector<std::string>* others) {
    Controls c;
    for (std::string line; std::getline(in, line);) {
        if (line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (!take_line(c, line) && others && others->size() < kOthers && worth_keeping(line)) others->push_back(line);
    }
    keep_pauses(c);  // (at the end: what another line took of it, a later one may have made up for)
    return c;
}

// The header, the unknown lines, then only what differs from the defaults: each way's keys ("new." for the new way's),
// and the settings.
void write_controls(std::ostream& out, const Controls& c, const std::vector<std::string>& others) {
    const Controls defaults;
    out << kHead << "\n";
    for (const std::string& line : others) out << line << "\n";  // (first: what is known counts)
    if (c.direct) out << "movement=new\n";
    for (const bool fresh : {false, true})
        for (int a = 0; a < kActionCount; a++)
            for (const bool pad : {false, true}) {
                const size_t i = pad ? size_t(kPadSlot) : 0;
                const Slots &s = (c.direct == fresh ? c.at : c.other)[size_t(a)], &d = (fresh ? defaults.other : defaults.at)[size_t(a)];
                if (s[i] == d[i] && s[i + 1] == d[i + 1]) continue;
                out << (fresh ? "new." : "") << kIds[size_t(a)] << (pad ? ".pad=" : ".keys=") << binding_id(s[i]);
                if (s[i + 1]) out << ", " << binding_id(s[i + 1]);
                out << "\n";
            }
    if (c.mic_toggle) out << "mic=" << kHold[1] << "\n";
    if (c.ff_toggle) out << "fast_forward=" << kHold[1] << "\n";
    if (c.aim_speed != defaults.aim_speed) out << "aim_speed=" << kAimSpeedIds[std::clamp(c.aim_speed, 0, 4)] << "\n";
    if (c.draw_slow != defaults.draw_slow) out << "draw_slow=" << kDrawSlowIds[std::clamp(c.draw_slow, 0, 3)] << "\n";
    if (c.dead_zone != defaults.dead_zone) out << "dead_zone=" << kDeadZones[std::clamp(c.dead_zone, 0, 3)] << "\n";
}

// ---- what is held --------------------------------------------------------------------------------------------------
float link_dead_zone(int dead_zone) {
    constexpr float kZones[] = {0.12f, 0.22f, 0.36f, 0.5f};
    return kZones[std::clamp(dead_zone, 0, 3)];
}
float dpad_dead_zone(int dead_zone) {
    constexpr float kZones[] = {0.22f, 0.35f, 0.52f, 0.62f};
    return kZones[std::clamp(dead_zone, 0, 3)];
}

ActionSet HeldActions::update(const Controls& c, const bool* keys, uint32_t mouse, const PadNow* pad, bool analog) {
    // A trigger presses past 16000 and lets go under 8000. A stick: the nearest of eight directions, past the dead zone;
    // it lets go at four fifths of either (at the edge of one, the hand's shaking would press it over and over).
    const float dead = dpad_dead_zone(c.dead_zone);
    for (size_t axis = 0; axis < half_.size() / 2; axis++)
        for (const bool positive : {false, true}) {
            bool& on = half_[axis * 2 + (positive ? 1 : 0)];
            if (!pad) {
                on = false;
            } else if (axis >= size_t(SDL_GAMEPAD_AXIS_LEFT_TRIGGER)) {
                on = positive && pad->axis[axis] > (on ? 8000 : 16000);
            } else {
                const float x = float(pad->axis[axis & ~size_t(1)]) / 32767.0f, y = float(pad->axis[axis | 1]) / 32767.0f;
                const float push = std::hypot(x, y), v = (axis & 1 ? y : x) * (positive ? 1.0f : -1.0f), part = on ? 0.8f : 1.0f;
                on = push > dead * part && v > 0.38268343f * push * part;  // (sin(22.5 degrees))
            }
        }
    ActionSet held = 0;
    by_stick_ = by_trigger_ = 0;
    for (int a = 0; a < kActionCount; a++)
        for (const Binding& b : c.at[size_t(a)]) {
            bool down = false;
            switch (b.kind) {
                case Binding::Key: down = keys && keys[b.code]; break;
                case Binding::Mouse: down = (mouse & SDL_BUTTON_MASK(b.code)) != 0; break;
                case Binding::Button: down = pad && pad->button[size_t(b.code)]; break;
                case Binding::Axis: down = !(analog && b.left_stick()) && half_[size_t(b.code)]; break;
                default: break;
            }
            if (!down) continue;
            held |= action_bit(Action(a));
            if (b.kind == Binding::Axis) (b.trigger() ? by_trigger_ : by_stick_) |= action_bit(Action(a));
        }
    return held;
}

// (Reachable: one of its bindings can be pressed now: a key or a mouse button, or a gamepad's that is there and is not
// the left stick that moves Link.)
ActionSet Toggles::update(const Controls& c, ActionSet live, ActionSet begun, bool pad, bool analog) {
    ActionSet out = 0;
    for (const Action a : {Action::Shout, Action::Blow, Action::FastForward}) {
        const ActionSet bit = action_bit(a);
        bool reachable = false;
        for (const Binding& b : c[a]) reachable |= b && (!b.on_pad() || (pad && !(analog && b.left_stick())));
        const bool toggles = a == Action::FastForward ? c.ff_toggle : c.mic_toggle;
        if (!toggles || !reachable) on_ &= ~bit;
        else if (begun & bit) on_ ^= bit;
        out |= toggles ? on_ & bit : live & bit;
    }
    return out;
}

// An axis must have been under 8000 while asking, then past 20000; the one pushed farthest wins, and all must rest again.
Binding AxisAsk::update(const PadNow* pad, bool asking) {
    int best = -1, most = 20000;
    for (size_t i = 0; i < rest_.size(); i++) {
        const int v = pad && asking ? pad->axis[i] : 0, push = v < 0 ? -v : v;
        if (!pad || !asking) rest_[i] = false;
        else if (push < 8000) rest_[i] = true;
        else if (rest_[i] && push > most) best = int(i), most = push;
    }
    if (best < 0) return {};
    rest_.fill(false);
    return Binding::axis(best, pad->axis[size_t(best)] > 0);
}

ActionSet closing(const Controls& c) {
    // (the DS's buttons but the D-pad: what walks on as the menu closes goes on walking)
    ActionSet out = kDsButtonSet & ~(action_bit(Action::Up) | action_bit(Action::Down) | action_bit(Action::Left) | action_bit(Action::Right));
    for (const int k : {SDL_SCANCODE_RETURN, SDL_SCANCODE_SPACE, SDL_SCANCODE_F1, SDL_SCANCODE_L}) out |= action_bit(action_of(c, Binding::key(k)));
    for (const int b : {SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_START,
                        SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_GUIDE})
        out |= action_bit(action_of(c, Binding::pad(b)));
    return out;
}

void link_direction(ActionSet held, float& x, float& y) {
    const auto on = [held](Action a) { return (held & action_bit(a)) != 0 ? 1.0f : 0.0f; };
    x = on(Action::LinkRight) - on(Action::LinkLeft);
    y = on(Action::LinkDown) - on(Action::LinkUp);
    if (x != 0 && y != 0) x *= 0.70710678f, y *= 0.70710678f;
}

}  // namespace ph
