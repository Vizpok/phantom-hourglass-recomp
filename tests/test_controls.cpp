// What the keys and a gamepad do (frontend/src/controls.cpp): by default what they did when it was written in main.cpp,
// controls.ini there and back (and written whole or not at all, file_write.hpp), what takes a key from what, and that
// there is always a way into the menu; what is turned on and off by them; the player's touches and the stick's, by turns
// (touch_turns.hpp).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "controls.hpp"
#include "file_write.hpp"
#include "touch_turns.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

using ph::Action;
using ph::action_bit;
using ph::Binding;
using ph::Controls;
using ph::kPadSlot;
using ph::Refused;

// ---- as main.cpp had it --------------------------------------------------------------------------------------------
enum : uint32_t {  // ntr::Key
    KeyA = 1u << 0, KeyB = 1u << 1, KeySelect = 1u << 2, KeyStart = 1u << 3, KeyRight = 1u << 4, KeyLeft = 1u << 5,
    KeyUp = 1u << 6, KeyDown = 1u << 7, KeyR = 1u << 8, KeyL = 1u << 9, KeyX = 1u << 10, KeyY = 1u << 11,
};
uint32_t old_keyboard(const bool* k) {
    uint32_t b = 0;
    if (k[SDL_SCANCODE_X]) b |= KeyA;
    if (k[SDL_SCANCODE_Z]) b |= KeyB;
    if (k[SDL_SCANCODE_S]) b |= KeyX;
    if (k[SDL_SCANCODE_A]) b |= KeyY;
    if (k[SDL_SCANCODE_Q]) b |= KeyL;
    if (k[SDL_SCANCODE_W]) b |= KeyR;
    if (k[SDL_SCANCODE_RETURN]) b |= KeyStart;
    if (k[SDL_SCANCODE_RSHIFT] || k[SDL_SCANCODE_BACKSPACE]) b |= KeySelect;
    if (k[SDL_SCANCODE_UP]) b |= KeyUp;
    if (k[SDL_SCANCODE_DOWN]) b |= KeyDown;
    if (k[SDL_SCANCODE_LEFT]) b |= KeyLeft;
    if (k[SDL_SCANCODE_RIGHT]) b |= KeyRight;
    return b;
}
uint32_t old_pad_button(int button) {
    switch (button) {
        case SDL_GAMEPAD_BUTTON_EAST: return KeyA;
        case SDL_GAMEPAD_BUTTON_SOUTH: return KeyB;
        case SDL_GAMEPAD_BUTTON_NORTH: return KeyX;
        case SDL_GAMEPAD_BUTTON_WEST: return KeyY;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return KeyL;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return KeyR;
        case SDL_GAMEPAD_BUTTON_START: return KeyStart;
        case SDL_GAMEPAD_BUTTON_BACK: return KeySelect;
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return KeyUp;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return KeyDown;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return KeyLeft;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return KeyRight;
        default: return 0;
    }
}
uint32_t old_gamepad(const ph::PadNow& pad, bool stick) {
    uint32_t b = 0;
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; i++)
        if (pad.button[size_t(i)]) b |= old_pad_button(i);
    if (stick) return b;
    const float x = pad.axis[SDL_GAMEPAD_AXIS_LEFTX] / 32767.0f;
    const float y = pad.axis[SDL_GAMEPAD_AXIS_LEFTY] / 32767.0f;
    if (std::hypot(x, y) > 0.35f) {
        const float d = 0.38268343f * std::hypot(x, y);
        if (x < -d) b |= KeyLeft;
        if (x > d) b |= KeyRight;
        if (y < -d) b |= KeyUp;
        if (y > d) b |= KeyDown;
    }
    return b;
}
// The keys' other work, and the mouse's right button's, the trigger's and the stick clicks'.
Action old_key(int k) {
    switch (k) {
        case SDL_SCANCODE_F11: return Action::Fullscreen;
        case SDL_SCANCODE_F1: return Action::Settings;
        case SDL_SCANCODE_ESCAPE: return Action::Pause;
        case SDL_SCANCODE_TAB: return Action::Swap;
        case SDL_SCANCODE_F2: return Action::Stack;
        case SDL_SCANCODE_F3: return Action::Smooth;
        case SDL_SCANCODE_F4: return Action::Fps;
        case SDL_SCANCODE_F12: return Action::Shot;
        case SDL_SCANCODE_F5: return Action::SaveState;
        case SDL_SCANCODE_F8: return Action::LoadState;
        case SDL_SCANCODE_F9: return Action::Continue;
        case SDL_SCANCODE_GRAVE: return Action::FastForward;
        case SDL_SCANCODE_M: return Action::Shout;
        case SDL_SCANCODE_N: return Action::Blow;
        case SDL_SCANCODE_C: return Action::Lid;
        default: return Action::None;
    }
}

void test_defaults() {
    const Controls c;
    std::vector<uint8_t> keys(size_t(SDL_SCANCODE_COUNT), 0);
    const bool* k = reinterpret_cast<const bool*>(keys.data());
    // Every key alone, and every two of them.
    for (int a = 0; a < SDL_SCANCODE_COUNT; a++) {
        keys[size_t(a)] = 1;
        ph::HeldActions h;
        const ph::ActionSet held = h.update(c, k, 0, nullptr, false);
        CHECK(uint32_t(held & ph::kDsButtonSet) == old_keyboard(k));
        CHECK((held & ~ph::kDsButtonSet) == action_bit(old_key(a)));
        const uint32_t bits = old_keyboard(k);
        CHECK(ph::action_of(c, Binding::key(a)) == old_key(a) || action_bit(ph::action_of(c, Binding::key(a))) == bits);
        for (int b = 0; b < 256; b++) {
            const uint8_t was = keys[size_t(b)];
            keys[size_t(b)] = 1;
            CHECK(uint32_t(h.update(c, k, 0, nullptr, true) & ph::kDsButtonSet) == old_keyboard(k));
            keys[size_t(b)] = was;
        }
        keys[size_t(a)] = 0;
    }
    // A gamepad's buttons, with and without the stick being Link's; nobody moves Link by default.
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
        for (const bool stick : {false, true}) {
            ph::PadNow pad;
            pad.button[size_t(b)] = true;
            ph::HeldActions h;
            const ph::ActionSet held = h.update(c, k, 0, &pad, stick);
            CHECK(uint32_t(held & ph::kDsButtonSet) == old_gamepad(pad, stick));
            const Action other = b == SDL_GAMEPAD_BUTTON_LEFT_STICK || b == SDL_GAMEPAD_BUTTON_GUIDE ? Action::Pause
                                 : b == SDL_GAMEPAD_BUTTON_RIGHT_STICK                              ? Action::Shout : Action::None;
            CHECK((held & ~ph::kDsButtonSet) == action_bit(other));
        }
    // Its left stick, all over.
    for (int x = -32768; x <= 32767; x += 641)
        for (int y = -32768; y <= 32767; y += 643)
            for (const bool stick : {false, true}) {
                ph::PadNow pad;
                pad.axis[SDL_GAMEPAD_AXIS_LEFTX] = int16_t(x), pad.axis[SDL_GAMEPAD_AXIS_LEFTY] = int16_t(y);
                pad.axis[SDL_GAMEPAD_AXIS_RIGHTX] = int16_t(y), pad.axis[SDL_GAMEPAD_AXIS_RIGHTY] = int16_t(x);
                ph::HeldActions h;
                const ph::ActionSet held = h.update(c, k, 0, &pad, stick);
                CHECK(uint32_t(held & ph::kDsButtonSet) == old_gamepad(pad, stick) && (held & ~ph::kDsButtonSet) == 0);
            }
    // The left trigger swaps the screens: pressed past 16000, let go under 8000. The right one does nothing.
    {
        ph::HeldActions h;
        ph::PadNow pad;
        bool down = false;
        for (const int v : {0, 9000, 16000, 16001, 12000, 8001, 8000, 9000, 15000, 32767, 0}) {
            pad.axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = int16_t(v), pad.axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 32767;
            down = v > (down ? 8000 : 16000);
            CHECK(h.update(c, k, 0, &pad, false) == (down ? action_bit(Action::Swap) : 0));
            CHECK(h.by_trigger() == (down ? action_bit(Action::Swap) : 0) && h.by_stick() == 0);
        }
    }
    // The mouse's right button too; the others nothing.
    for (int b = 1; b <= 5; b++) {
        ph::HeldActions h;
        CHECK(h.update(c, k, SDL_BUTTON_MASK(b), nullptr, false) == (b == SDL_BUTTON_RIGHT ? action_bit(Action::Swap) : 0));
    }
    CHECK(!c.mic_toggle && !c.ff_toggle && ph::wasd(c) == ph::Wasd::Off);
    CHECK(ph::link_dead_zone(c.dead_zone) == 0.22f && ph::dpad_dead_zone(c.dead_zone) == 0.35f);
}

// What must always be so: a binding is one action's, no action's second key without its first, Esc the pause's first
// key and nothing else's, a gamepad's way into the menu.
void check_sound(const Controls& c) {
    std::vector<Binding> seen;
    for (int a = 0; a < ph::kActionCount; a++) {
        const ph::Slots& s = c.at[size_t(a)];
        for (int i = 0; i < ph::kSlotCount; i++) {
            const Binding& b = s[size_t(i)];
            if (!b) continue;
            CHECK(b.on_pad() == (i >= kPadSlot));
            CHECK(std::find(seen.begin(), seen.end(), b) == seen.end());
            seen.push_back(b);
            CHECK(ph::bindable(b) || (b == Binding::key(SDL_SCANCODE_ESCAPE) && Action(a) == Action::Pause && i == 0));
        }
        CHECK((s[0] || !s[1]) && (s[2] || !s[3]));
    }
    CHECK(c[Action::Pause][0] == Binding::key(SDL_SCANCODE_ESCAPE));
    CHECK(ph::surely(c[Action::Pause][kPadSlot]) || ph::surely(c[Action::Pause][kPadSlot + 1]));
}

Controls there_and_back(const Controls& c) {
    std::ostringstream out;
    ph::write_controls(out, c);
    std::istringstream in(out.str());
    return ph::read_controls(in);
}

void test_round_trip() {
    const Controls defaults;
    check_sound(defaults);
    CHECK(there_and_back(defaults) == defaults);
    {   // (nothing to write of the defaults but the note)
        std::ostringstream out;
        ph::write_controls(out, defaults);
        CHECK(out.str().find('=') == std::string::npos && out.str()[0] == '#');
    }
    // Every binding there is, and then whatever a player may do, again and again.
    uint32_t seed = 12345;
    const auto next = [&seed](int n) {
        seed = seed * 1103515245u + 12345u;
        return int((seed >> 16) % uint32_t(n));
    };
    for (int sc = 0; sc < SDL_SCANCODE_COUNT; sc++) {
        Controls c;
        ph::assign(c, Action::Shot, 1, Binding::key(sc));
        check_sound(c);
        CHECK(there_and_back(c) == c);
    }
    Controls c;
    for (int i = 0; i < 20000; i++) {
        const Action a = Action(next(ph::kActionCount));
        const int slot = next(6) - 1;
        switch (next(8)) {
            case 0: ph::clear(c, a, slot); break;
            case 1: ph::assign(c, a, slot, Binding::pad(next(SDL_GAMEPAD_BUTTON_COUNT + 2) - 1)); break;
            case 2: ph::assign(c, a, slot, Binding{Binding::Axis, int16_t(next(14) - 1)}); break;
            case 3: ph::assign(c, a, slot, Binding::mouse(next(7))); break;
            case 4:
                if (next(40) == 0) ph::set_wasd(c, next(2) == 1);
                if (next(40) == 0) c.mic_toggle = !c.mic_toggle;
                if (next(40) == 0) c.ff_toggle = !c.ff_toggle;
                if (next(40) == 0) c.dead_zone = next(3);
                break;
            default: ph::assign(c, a, slot, Binding::key(next(120))); break;
        }
        check_sound(c);
        if (i % 10 == 0) CHECK(there_and_back(c) == c);
    }
}

void test_conflicts() {
    Controls c;
    // A key from another action: that one is left without, and says whose it was.
    ph::Assigned r = ph::assign(c, Action::A, 0, Binding::key(SDL_SCANCODE_Q));
    CHECK(r.refused == Refused::No && r.from == Action::L);
    CHECK(c[Action::A][0] == Binding::key(SDL_SCANCODE_Q) && !c[Action::L][0]);
    CHECK(ph::action_of(c, Binding::key(SDL_SCANCODE_X)) == Action::None);
    // From one with two: its second is its first then.
    r = ph::assign(c, Action::B, 1, Binding::key(SDL_SCANCODE_RSHIFT));
    CHECK(r.from == Action::Select && c[Action::Select][0] == Binding::key(SDL_SCANCODE_BACKSPACE) && !c[Action::Select][1]);
    CHECK(c[Action::B][0] == Binding::key(SDL_SCANCODE_Z) && c[Action::B][1] == Binding::key(SDL_SCANCODE_RSHIFT));
    // Its own other one: they change places.
    r = ph::assign(c, Action::B, 0, Binding::key(SDL_SCANCODE_RSHIFT));
    CHECK(r.refused == Refused::No && r.from == Action::None);
    CHECK(c[Action::B][0] == Binding::key(SDL_SCANCODE_RSHIFT) && c[Action::B][1] == Binding::key(SDL_SCANCODE_Z));
    // The second place of one with none: its first. A free key is nobody's.
    r = ph::assign(c, Action::LinkUp, 1, Binding::key(SDL_SCANCODE_T));
    CHECK(r.from == Action::None && c[Action::LinkUp][0] == Binding::key(SDL_SCANCODE_T) && !c[Action::LinkUp][1]);
    // A key is no gamepad's button, nor the other way round.
    const Controls before = c;
    CHECK(ph::assign(c, Action::A, 2, Binding::key(SDL_SCANCODE_T)).refused == Refused::Reserved);
    CHECK(ph::assign(c, Action::A, 0, Binding::pad(SDL_GAMEPAD_BUTTON_EAST)).refused == Refused::Reserved);
    // The mouse's left button is the stylus; Alt and the system keys are the window's.
    for (const Binding& b : {Binding::mouse(SDL_BUTTON_LEFT), Binding::key(SDL_SCANCODE_LALT), Binding::key(SDL_SCANCODE_RALT),
                             Binding::key(SDL_SCANCODE_LGUI), Binding::key(SDL_SCANCODE_UNKNOWN), Binding{}})
        CHECK(ph::assign(c, Action::A, 0, b).refused == Refused::Reserved);
    CHECK(c == before);
    // The pad's, from one action to another, and half a stick.
    r = ph::assign(c, Action::Shout, 2, Binding::axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true));
    CHECK(r.from == Action::Swap && !c[Action::Swap][kPadSlot]);
    r = ph::assign(c, Action::LinkLeft, 2, Binding::axis(SDL_GAMEPAD_AXIS_RIGHTX, false));
    CHECK(r.from == Action::None);
    ph::HeldActions h;
    ph::PadNow pad;
    pad.axis[SDL_GAMEPAD_AXIS_RIGHTX] = -30000;
    CHECK(h.update(c, nullptr, 0, &pad, true) == action_bit(Action::LinkLeft));  // (with the left one Link's too)
    CHECK(h.by_stick() == action_bit(Action::LinkLeft));
    check_sound(c);
}

void test_escape() {
    Controls c;
    const Binding esc = Binding::key(SDL_SCANCODE_ESCAPE);
    CHECK(!ph::bindable(esc));
    CHECK(ph::assign(c, Action::A, 0, esc).refused == Refused::Reserved);
    CHECK(ph::assign(c, Action::Pause, 0, Binding::key(SDL_SCANCODE_P)).refused == Refused::Reserved);
    CHECK(ph::clear(c, Action::Pause, 0) == Refused::Reserved);
    CHECK(c == Controls());
    // Beside it, another may be, and go.
    CHECK(ph::assign(c, Action::Pause, 1, Binding::key(SDL_SCANCODE_P)).refused == Refused::No);
    CHECK(c[Action::Pause][0] == esc && c[Action::Pause][1] == Binding::key(SDL_SCANCODE_P));
    CHECK(there_and_back(c) == c);
    CHECK(ph::clear(c, Action::Pause, 1) == Refused::No && c == Controls());
    // A gamepad's: one it surely has, not its Guide button (the system's) nor the left stick (Link's, when it is).
    const Binding l3 = Binding::pad(SDL_GAMEPAD_BUTTON_LEFT_STICK), guide = Binding::pad(SDL_GAMEPAD_BUTTON_GUIDE);
    const Binding left = Binding::axis(SDL_GAMEPAD_AXIS_LEFTX, false), back = Binding::pad(SDL_GAMEPAD_BUTTON_BACK);
    CHECK(ph::surely(l3) && !ph::surely(guide) && !ph::surely(left) && !ph::surely(esc) && !ph::surely({}));
    CHECK(ph::surely(Binding::axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true)));
    ph::Assigned r = ph::assign(c, Action::Shout, 2, l3);
    CHECK(r.refused == Refused::LastPause && r.from == Action::Pause && c == Controls());
    CHECK(ph::clear(c, Action::Pause, kPadSlot) == Refused::LastPause && c == Controls());
    CHECK(ph::assign(c, Action::Pause, kPadSlot, left).refused == Refused::LastPause && c == Controls());
    CHECK(ph::assign(c, Action::Pause, kPadSlot, guide).refused == Refused::No && c[Action::Pause][kPadSlot] == guide);  // (their places)
    CHECK(c[Action::Pause][kPadSlot + 1] == l3);
    CHECK(ph::clear(c, Action::Pause, kPadSlot + 1) == Refused::LastPause && c[Action::Pause][kPadSlot + 1] == l3);
    CHECK(ph::assign(c, Action::B, 2, guide).refused == Refused::No && c[Action::Pause][kPadSlot] == l3 && !c[Action::Pause][kPadSlot + 1]);
    CHECK(ph::assign(c, Action::Pause, kPadSlot, back).from == Action::Select);  // (changed for another as sure)
    CHECK(c[Action::Pause][kPadSlot] == back && ph::clear(c, Action::Pause, kPadSlot) == Refused::LastPause);
    CHECK(ph::assign(c, Action::Pause, kPadSlot + 1, l3).refused == Refused::No);  // (beside it, it may go)
    CHECK(ph::assign(c, Action::Select, kPadSlot, back).refused == Refused::No && c[Action::Pause][kPadSlot] == l3);
    check_sound(c);
    for (const char* file : {"pause.pad=guide\n", "pause.pad=left_x-\n", "pause.pad=guide, left_y+\n", "pause.pad=\na.pad=left_stick\n"}) {
        std::istringstream unsure(file);
        const Controls d = ph::read_controls(unsure);
        check_sound(d);
        CHECK(d[Action::Pause][kPadSlot] == l3 && there_and_back(d) == d);
    }
    // Nor by the file.
    std::istringstream in("pause.keys=p, escape\npause.pad=\na.keys=escape\nb.pad=left_stick, guide\n");
    c = ph::read_controls(in);
    check_sound(c);
    CHECK(c[Action::Pause][1] == Binding::key(SDL_SCANCODE_P));
    CHECK(c[Action::A] == Controls()[Action::A]);  // (Esc cannot be it: as it was)
}

void test_broken_text() {
    const char* rubbish[] = {"", "#", "=", "a", "a=", "a.keys", ".keys=x", "a.=x", "a.keys=nothing", "a.keys=,,,", "a.pad=x", "a.keys=east",
                             "zzz.keys=x", "mic=maybe", "dead_zone=7", "a.keys=key999", "a.keys=key-4", "a.keys=f13", "a.keys=f0",
                             "a.keys=num_12", "a.pad=button99", "\xFF\xFE\x00", "a.keys=key0", "swap.pad=left_trigger-", "a keys = x",
                             "a.keys=left_alt", "settings", "[controls]", "a.keys==", "a.keys=x=y"};
    for (const char* line : rubbish) {
        Controls c;
        CHECK(!ph::read_line(c, line));
        CHECK(c == Controls());
    }
    // What can be read of a line is; spaces, capitals, line ends and a mark at the file's start do not matter.
    std::istringstream in("\xEF\xBB\xBF A.KEYS = J , nothing,  Mouse_4, k\r\n\r\nb.keys=\r\nnonsense\r\nSWAP.pad= right_trigger \r\nmic = Toggle\r\n"
                          "fast_forward=toggle\ndead_zone=large\nx.keys=u,u\n");
    const Controls c = ph::read_controls(in);
    check_sound(c);
    CHECK(c[Action::A][0] == Binding::key(SDL_SCANCODE_J) && c[Action::A][1] == Binding::mouse(SDL_BUTTON_X1));
    CHECK(!c[Action::B][0]);
    CHECK(c[Action::Swap][kPadSlot] == Binding::axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true));
    CHECK(c.mic_toggle && c.ff_toggle && c.dead_zone == 2);
    CHECK(c[Action::X][0] == Binding::key(SDL_SCANCODE_U) && !c[Action::X][1]);
    CHECK(there_and_back(c) == c);
    // The same key for two: the last one's.
    std::istringstream twice("a.keys=j\nb.keys=j\n");
    const Controls d = ph::read_controls(twice);
    check_sound(d);
    CHECK(d[Action::B][0] == Binding::key(SDL_SCANCODE_J) && !d[Action::A][0]);
    // Two that changed places.
    std::istringstream swapped("a.keys=z\nb.keys=x\n");
    const Controls e = ph::read_controls(swapped);
    CHECK(e[Action::A][0] == Binding::key(SDL_SCANCODE_Z) && e[Action::B][0] == Binding::key(SDL_SCANCODE_X));
    // A long line, and a file that is none.
    std::istringstream noise(std::string(100000, 'x') + "\n" + std::string(5000, ',') + "\na.keys=" + std::string(3000, 'q') + "\n");
    CHECK(ph::read_controls(noise) == Controls());
}

// The gamepad's face buttons by their letters, and by their places again.
void test_letters() {
    using ph::Letters;
    Controls c;
    CHECK(ph::letters(c) == Letters::Place);
    CHECK(ph::set_letters(c, true) && ph::letters(c) == Letters::Letter);
    const auto is = [&](Action a, int button) { return c[a][ph::kPadSlot] == Binding::pad(button); };
    CHECK(is(Action::A, SDL_GAMEPAD_BUTTON_SOUTH) && is(Action::B, SDL_GAMEPAD_BUTTON_EAST));
    CHECK(is(Action::X, SDL_GAMEPAD_BUTTON_WEST) && is(Action::Y, SDL_GAMEPAD_BUTTON_NORTH));
    {   // (kept in the file, and read back)
        std::stringstream f;
        ph::write_controls(f, c);
        CHECK(ph::read_controls(f) == c);
    }
    CHECK(c[Action::A][0] == Binding::key(SDL_SCANCODE_X));  // (the keys as they were)
    CHECK(ph::set_letters(c, false) && c == Controls());
    // Some of it changed; either choice puts all four right, and takes them from whoever had them.
    CHECK(ph::assign(c, Action::Shout, ph::kPadSlot + 1, Binding::pad(SDL_GAMEPAD_BUTTON_NORTH)).refused == ph::Refused::No);
    CHECK(ph::letters(c) == Letters::Mixed && !c[Action::X][ph::kPadSlot]);
    Controls d = c;
    CHECK(ph::set_letters(c, true) && ph::letters(c) == Letters::Letter && c[Action::Shout] == Controls()[Action::Shout]);
    CHECK(ph::set_letters(d, false) && d == Controls());
    // Another second button of theirs stays.
    CHECK(ph::assign(d, Action::A, ph::kPadSlot + 1, Binding::pad(SDL_GAMEPAD_BUTTON_MISC1)).refused == ph::Refused::No);
    CHECK(ph::set_letters(d, true) && d[Action::A][ph::kPadSlot + 1] == Binding::pad(SDL_GAMEPAD_BUTTON_MISC1));
    // Not when one of the four is the only way into the menu.
    Controls e;
    CHECK(ph::assign(e, Action::Pause, ph::kPadSlot, Binding::pad(SDL_GAMEPAD_BUTTON_NORTH)).refused == ph::Refused::No);
    const Controls before = e;
    CHECK(!ph::set_letters(e, true) && e == before && !ph::set_letters(e, false) && e == before);
}

void test_wasd() {
    Controls c;
    ph::set_wasd(c, true);
    CHECK(ph::wasd(c) == ph::Wasd::On);
    check_sound(c);
    const struct { Action a; int k; } want[] = {
        {Action::LinkUp, SDL_SCANCODE_W}, {Action::LinkLeft, SDL_SCANCODE_A}, {Action::LinkDown, SDL_SCANCODE_S},
        {Action::LinkRight, SDL_SCANCODE_D}, {Action::A, SDL_SCANCODE_J}, {Action::B, SDL_SCANCODE_K}, {Action::X, SDL_SCANCODE_U},
        {Action::Y, SDL_SCANCODE_I}, {Action::L, SDL_SCANCODE_Q}, {Action::R, SDL_SCANCODE_E}, {Action::Start, SDL_SCANCODE_RETURN},
        {Action::Select, SDL_SCANCODE_RSHIFT}, {Action::Up, SDL_SCANCODE_UP}, {Action::Down, SDL_SCANCODE_DOWN}};
    for (const auto& w : want) CHECK(c[w.a][0] == Binding::key(w.k));
    CHECK(c[Action::Select][1] == Binding::key(SDL_SCANCODE_BACKSPACE));
    for (int a = 0; a < ph::kActionCount; a++) {  // nothing else lost its key, nor the gamepad anything
        CHECK(bool(c.at[size_t(a)][0]) == (bool(Controls().at[size_t(a)][0]) || (ph::kLinkSet & action_bit(Action(a))) != 0));
        for (const size_t i : {size_t(2), size_t(3)}) CHECK(c.at[size_t(a)][i] == Controls().at[size_t(a)][i]);
    }
    CHECK(there_and_back(c) == c);
    ph::set_wasd(c, false);
    CHECK(c == Controls());
    // What was on one of its keys gets its own back, or another: none is left without.
    ph::assign(c, Action::Shout, 0, Binding::key(SDL_SCANCODE_J));
    ph::assign(c, Action::Lid, 0, Binding::key(SDL_SCANCODE_D));
    ph::assign(c, Action::Blow, 0, Binding::key(SDL_SCANCODE_C));
    ph::set_wasd(c, true);
    CHECK(ph::wasd(c) == ph::Wasd::On);
    check_sound(c);
    CHECK(c[Action::Shout][0] == Binding::key(SDL_SCANCODE_M));
    CHECK(c[Action::Blow][0] == Binding::key(SDL_SCANCODE_C));
    CHECK(c[Action::Lid][0] && c[Action::Lid][0] != Binding::key(SDL_SCANCODE_D));  // (its C is the blowing's)
    // Off with a key of the old ones taken meanwhile: the old ones, and what took it another.
    Controls d;
    ph::set_wasd(d, true);
    ph::assign(d, Action::Fps, 0, Binding::key(SDL_SCANCODE_X));
    ph::set_wasd(d, false);
    CHECK(ph::wasd(d) == ph::Wasd::Off && d[Action::A][0] == Binding::key(SDL_SCANCODE_X) && d[Action::Fps][0] == Binding::key(SDL_SCANCODE_F4));
    for (const Action a : {Action::LinkUp, Action::LinkDown, Action::LinkLeft, Action::LinkRight}) CHECK(!d[a][0]);
    check_sound(d);
}

// Turned on, then some of it changed: the rest can be turned off, and what was changed stays the player's.
void test_wasd_part() {
    Controls c;
    ph::set_wasd(c, true);
    ph::assign(c, Action::A, 0, Binding::key(SDL_SCANCODE_SPACE));
    ph::clear(c, Action::LinkLeft, 0);
    CHECK(ph::wasd(c) == ph::Wasd::Part);
    Controls on = c;
    ph::set_wasd(on, true);
    CHECK(ph::wasd(on) == ph::Wasd::On);
    check_sound(on);
    ph::set_wasd(c, false);
    CHECK(ph::wasd(c) == ph::Wasd::Off);
    CHECK(c[Action::A][0] == Binding::key(SDL_SCANCODE_SPACE));
    for (const Action a : {Action::LinkUp, Action::LinkDown, Action::LinkLeft, Action::LinkRight}) CHECK(!c[a][0]);
    for (const Action a : {Action::B, Action::X, Action::Y, Action::L, Action::R, Action::Start, Action::Select}) CHECK(c[a] == Controls()[a]);
    check_sound(c);
    // Keys of it on something else are not it.
    Controls d;
    ph::assign(d, Action::Fps, 0, Binding::key(SDL_SCANCODE_J));
    CHECK(ph::wasd(d) == ph::Wasd::Off);
    // The player's own moving keys stay when the layout's others go.
    Controls e;
    ph::set_wasd(e, true);
    ph::assign(e, Action::LinkUp, 0, Binding::key(SDL_SCANCODE_T));
    ph::set_wasd(e, false);
    CHECK(e[Action::LinkUp][0] == Binding::key(SDL_SCANCODE_T) && !e[Action::LinkDown][0] && ph::wasd(e) == ph::Wasd::Off);
    check_sound(e);
}

// What a newer version wrote is written again; rubbish without end is not.
void test_other_lines() {
    const char* file = "\xEF\xBB\xBF# Phantom Hourglass recomp controls: an older note\r\n# mine\r\na.keys=j\r\nrumble.pad=north\r\nmic=often\r\n\r\n"
                       "a.keys=newer_key\r\nb.keys=k, newer_key\r\n";
    std::istringstream in(file);
    std::vector<std::string> others;
    const Controls c = ph::read_controls(in, &others);
    CHECK((others == std::vector<std::string>{"# mine", "rumble.pad=north", "mic=often", "a.keys=newer_key"}));
    CHECK(c[Action::A][0] == Binding::key(SDL_SCANCODE_J) && c[Action::B][0] == Binding::key(SDL_SCANCODE_K));
    std::ostringstream out;
    ph::write_controls(out, c, others);
    for (const std::string& line : others) CHECK(out.str().find(line + "\n") != std::string::npos);
    CHECK(out.str().find("a.keys=newer_key") < out.str().find("a.keys=j"));  // (what is known counts: last)
    std::istringstream again(out.str());
    std::vector<std::string> same;
    CHECK(ph::read_controls(again, &same) == c && same == others);  // (once each, however often)
    std::istringstream noise(std::string(100000, 'x') + "\n" + std::string("a\x01\x02\n") + [] {
        std::string many;
        for (int i = 0; i < 5000; i++) many += "line " + std::to_string(i) + "\n";
        return many;
    }());
    std::vector<std::string> kept;
    ph::read_controls(noise, &kept);
    CHECK(kept.size() == 64 && kept[0] == "line 0");
}

// A file is written whole, or stays as it was, with nothing left beside it.
void test_file_write() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "ph_test_controls" / u8"d\u00E1tos";
    fs::remove_all(dir.parent_path());
    const auto read = [](const fs::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    const std::string big(300000, 'q');
    CHECK(ph::write_file_atomic(dir / "a.ini", {'x', 'y'}) && read(dir / "a.ini") == "xy");  // (the folder is made)
    CHECK(ph::write_file_atomic(dir / "a.ini", {big.begin(), big.end()}) && read(dir / "a.ini") == big);
    CHECK(ph::write_file_atomic(dir / "a.ini", {}) && read(dir / "a.ini").empty());
    // What cannot be put in its place.
    fs::create_directories(dir / "b.ini");
    std::ofstream(dir / "b.ini" / "in") << "kept";
    CHECK(!ph::write_file_atomic(dir / "b.ini", {'x'}));
    CHECK(read(dir / "b.ini" / "in") == "kept");
    // What cannot be written beside it.
    fs::create_directories(dir / "c.ini.tmp");
    std::ofstream(dir / "c.ini") << "kept";
    CHECK(!ph::write_file_atomic(dir / "c.ini", {'x'}) && read(dir / "c.ini") == "kept");
#ifdef _WIN32
    fs::permissions(dir / "c.ini", fs::perms::owner_read, fs::perm_options::replace);
    fs::remove_all(dir / "c.ini.tmp");
    CHECK(!ph::write_file_atomic(dir / "c.ini", {'x'}) && read(dir / "c.ini") == "kept");
    fs::permissions(dir / "c.ini", fs::perms::owner_all, fs::perm_options::replace);
#else
    if (fs::exists("/dev/full")) {  // (a disk that fills as the file is closed)
        fs::create_symlink("/dev/full", dir / "d.ini.tmp");
        CHECK(!ph::write_file_atomic(dir / "d.ini", {'x'}) && !fs::exists(dir / "d.ini"));
    }
#endif
    for (const auto& e : fs::directory_iterator(dir)) CHECK(e.path().extension() != ".tmp" || fs::is_directory(e.path()));
    fs::remove_all(dir.parent_path());
}

// Turned on and off by presses; off too when nothing could any more.
void test_toggles() {
    const ph::ActionSet shout = action_bit(Action::Shout), fast = action_bit(Action::FastForward), blow = action_bit(Action::Blow);
    Controls c;
    ph::Toggles t;
    // Held, as always.
    CHECK(t.update(c, shout | fast, shout | fast, true, false) == (shout | fast) && t.update(c, 0, 0, true, false) == 0);
    c.mic_toggle = c.ff_toggle = true;
    CHECK(t.update(c, shout, shout, true, false) == shout);
    CHECK(t.update(c, shout, 0, true, false) == shout && t.update(c, 0, 0, true, false) == shout);
    CHECK(t.update(c, fast, fast, true, false) == (shout | fast) && t.update(c, shout, shout, true, false) == fast);
    CHECK(t.update(c, blow, blow, true, false) == (fast | blow) && t.update(c, 0, 0, true, false) == (fast | blow));
    t.clear();  // (a state was loaded)
    CHECK(t.update(c, 0, 0, true, false) == 0);
    // Held again: what was on is off, and stays.
    t.update(c, shout, shout, true, false);
    c.mic_toggle = false;
    CHECK(t.update(c, 0, 0, true, false) == 0);
    c.mic_toggle = true;
    CHECK(t.update(c, 0, 0, true, false) == 0);
    // Its last key taken away.
    t.update(c, fast, fast, true, false);
    ph::clear(c, Action::FastForward, 0);
    CHECK(t.update(c, 0, 0, true, false) == 0);
    ph::assign(c, Action::FastForward, 0, Binding::key(SDL_SCANCODE_G));
    CHECK(t.update(c, 0, 0, true, false) == 0);  // (not on again by itself)
    // Only the gamepad's, and it goes.
    ph::clear(c, Action::Shout, 0);
    CHECK(c[Action::Shout][kPadSlot] && t.update(c, shout, shout, true, false) == shout);
    CHECK(t.update(c, 0, 0, false, false) == 0 && t.update(c, 0, 0, true, false) == 0);
    // Only the left stick's, and it is Link's.
    ph::assign(c, Action::Shout, 2, Binding::axis(SDL_GAMEPAD_AXIS_LEFTY, true));
    CHECK(t.update(c, shout, shout, true, false) == shout && t.update(c, 0, 0, true, true) == 0);
}

// A stick at the edge of its dead zone, or of a direction, with the hand's shaking: one press.
void test_stick_steady() {
    Controls c;
    ph::assign(c, Action::FastForward, 2, Binding::axis(SDL_GAMEPAD_AXIS_RIGHTX, true));
    ph::HeldActions h;
    ph::PadNow pad;
    int pressed = 0, released = 0;
    bool was = false;
    const auto at = [&](int x, int y) {
        pad.axis[SDL_GAMEPAD_AXIS_RIGHTX] = int16_t(x), pad.axis[SDL_GAMEPAD_AXIS_RIGHTY] = int16_t(y);
        const bool on = (h.update(c, nullptr, 0, &pad, false) & action_bit(Action::FastForward)) != 0;
        pressed += on && !was, released += !on && was, was = on;
    };
    for (const int v : {0, 8000, 11300, 11520, 11430, 11560, 11400, 11600, 11450, 11700, 15000, 30000}) at(v, 0);
    CHECK(pressed == 1 && released == 0);
    for (const int v : {15000, 11500, 11400, 10000, 9400, 9300}) at(v, 0);
    CHECK(was);  // (0.8 of 0.35: 9174)
    at(9100, 0);
    CHECK(!was && released == 1);
    at(11000, 0);
    CHECK(!was);
    for (const int y : {0, 23000, 25000, 24000, 25500, 24200}) at(10000, y);  // (round the edge of "right")
    CHECK(pressed == 2 && was);
    at(6000, 30000);
    CHECK(!was);
    h.update(c, nullptr, 0, &pad, false);
    CHECK(h.update(c, nullptr, 0, nullptr, false) == 0);
    at(0, 0);
    // Each half of an axis for itself.
    pad.axis[SDL_GAMEPAD_AXIS_LEFTX] = 20000;
    CHECK(h.update(c, nullptr, 0, &pad, false) == action_bit(Action::Right));
    pad.axis[SDL_GAMEPAD_AXIS_LEFTX] = -10000;
    CHECK(h.update(c, nullptr, 0, &pad, false) == 0);
    pad.axis[SDL_GAMEPAD_AXIS_LEFTX] = -12000;
    CHECK(h.update(c, nullptr, 0, &pad, false) == action_bit(Action::Left));
}

void test_axis_ask() {
    ph::AxisAsk ask;
    ph::PadNow pad;
    // Pushed already when it is asked for: not that, until it has been let go.
    pad.axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 30000;
    CHECK(!ask.update(&pad, false) && !ask.update(&pad, true) && !ask.update(&pad, true));
    pad.axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 0;
    CHECK(!ask.update(&pad, true));
    pad.axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 30000;
    CHECK(ask.update(&pad, true) == Binding::axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true));
    CHECK(!ask.update(&pad, true));
    // Pushed aslant: the way it is pushed most, whichever axis comes first.
    for (const bool down : {false, true}) {
        ask = {}, pad = {};
        CHECK(!ask.update(&pad, true));
        pad.axis[SDL_GAMEPAD_AXIS_LEFTX] = down ? 21000 : -29000, pad.axis[SDL_GAMEPAD_AXIS_LEFTY] = down ? 29000 : 21000;
        CHECK(ask.update(&pad, true) == (down ? Binding::axis(SDL_GAMEPAD_AXIS_LEFTY, true) : Binding::axis(SDL_GAMEPAD_AXIS_LEFTX, false)));
    }
    ask = {}, pad = {};
    ask.update(&pad, true);
    pad.axis[SDL_GAMEPAD_AXIS_LEFTX] = -32768;  // (as far as it goes)
    CHECK(ask.update(&pad, true) == Binding::axis(SDL_GAMEPAD_AXIS_LEFTX, false));
    CHECK(!ask.update(nullptr, true));
}

void test_closing() {
    // By default the DS's buttons but the D-pad, as it always was.
    CHECK((ph::closing(Controls()) & ~action_bit(Action::Pause) & ~action_bit(Action::Settings)) ==
          (ph::kDsButtonSet & ~(action_bit(Action::Up) | action_bit(Action::Down) | action_bit(Action::Left) | action_bit(Action::Right))));
    for (const Binding& b : {Binding::key(SDL_SCANCODE_RETURN), Binding::key(SDL_SCANCODE_SPACE), Binding::key(SDL_SCANCODE_F1),
                             Binding::key(SDL_SCANCODE_L)}) {
        Controls c;
        ph::assign(c, Action::FastForward, 0, b);
        CHECK(ph::closing(c) & action_bit(Action::FastForward));
    }
    for (const Binding& b : {Binding::pad(SDL_GAMEPAD_BUTTON_GUIDE), Binding::pad(SDL_GAMEPAD_BUTTON_EAST), Binding::pad(SDL_GAMEPAD_BUTTON_NORTH)}) {
        Controls c;
        CHECK(ph::assign(c, Action::FastForward, 2, b).refused == Refused::No);
        CHECK(ph::closing(c) & action_bit(Action::FastForward));
    }
}

// ---- the touches, by turns ------------------------------------------------------------------------------------------
using ph::Touch;
constexpr int kGap = ph::TouchTurns::kGap, kTap = ph::TouchTurns::kTap;

// What the game is given, frame by frame: '.' nothing, 's' the stick's touch, 'p' the player's.
struct Play {
    ph::TouchTurns turns;
    std::string out;
    std::vector<Touch> at;
    void frame(bool player, bool stick, int x = 25, int y = 182) {
        const bool may = turns.stick_free(player);  // (as main.cpp: without its turn the stick is at rest)
        const Touch t = turns.frame({player, x, y}, {stick && may, 134, 175});
        out += !t.down ? '.' : t.x == 134 && t.y == 175 ? 's' : 'p';
        at.push_back(t);
    }
    Play& run(int n, bool player, bool stick) {
        for (int i = 0; i < n; i++) frame(player, stick);
        return *this;
    }
};

void test_touch_turns() {
    // One alone: at once, for as long as it is, as before.
    CHECK(Play{}.run(2, false, false).run(1, true, false).run(2, false, false).run(4, true, false).run(1, false, false).out == "..p..pppp.");
    CHECK(Play{}.run(1, false, true).run(1, false, false).run(3, false, true).out == "s.sss");
    // A click while the keys are held: the stick's lifted first, then the click, then the stick again; of one frame too.
    for (int hold = 1; hold <= 12; hold++) {
        const std::string out = Play{}.run(5, false, true).run(hold, true, true).run(12, false, true).out;
        const int taps = std::max(kTap, hold - kGap);
        CHECK(out.substr(0, 5) == "sssss" && out.substr(5, size_t(kGap)) == std::string(size_t(kGap), '.'));
        CHECK(out.substr(size_t(5 + kGap), size_t(taps)) == std::string(size_t(taps), 'p'));
        CHECK(out.substr(size_t(5 + kGap + taps), size_t(kGap)) == std::string(size_t(kGap), '.'));
        CHECK(out.substr(size_t(5 + 2 * kGap + taps)).find_first_not_of('s') == std::string::npos && out.back() == 's');
    }
    // The keys let go just before the click: it waits for what is left of it; long before: not at all.
    for (int before = 0; before <= 5; before++) {
        const std::string out = Play{}.run(3, false, true).run(before, false, false).run(1, true, false).run(8, false, false).out;
        const int wait = std::max(0, kGap - before), taps = wait ? kTap : 1;
        CHECK(out == "sss" + std::string(size_t(before + wait), '.') + std::string(size_t(taps), 'p') + std::string(size_t(9 - wait - taps), '.'));
    }
    // Let go during the click, and pressed during it: nothing of the keys' until it is over.
    CHECK(Play{}.run(2, false, true).run(2, true, true).run(6, true, false).run(3, false, false).out == "ss...ppppp...");
    CHECK(Play{}.run(6, true, false).run(6, true, true).run(6, false, true).out == "pppppppppppp...sss");
    // Pressed right after a click: the click's end is seen.
    for (int after = 0; after <= 5; after++) {
        const std::string out = Play{}.run(2, true, false).run(after, false, false).run(6, false, true).out;
        const int wait = std::max(0, kGap - after);
        CHECK(out == "pp" + std::string(size_t(after + wait), '.') + std::string(size_t(6 - wait), 's'));
    }
    // Two clicks one after the other, with the keys held.
    {
        const std::string out = Play{}.run(2, false, true).run(5, true, true).run(6, false, true).run(5, true, true).run(8, false, true).out;
        int clicks = 0;
        for (size_t i = 1; i < out.size(); i++) clicks += out[i] == 'p' && out[i - 1] != 'p';
        CHECK(clicks == 2 && out.find("sp") == std::string::npos && out.find("ps") == std::string::npos);
    }
    // Whatever is done: never from the one to the other without the gap; every click seen, long enough.
    uint32_t seed = 7;
    const auto next = [&seed](int n) {
        seed = seed * 1103515245u + 12345u;
        return int((seed >> 16) % uint32_t(n));
    };
    for (int t = 0; t < 400; t++) {
        Play p;
        bool stick = false;
        int presses = 0;
        for (int i = 0; i < 12; i++) {
            if (next(2)) stick = !stick;
            p.run(next(9) + (2 * kGap + kTap), false, stick);
            p.run(1 + next(9), true, stick), presses++;
        }
        p.run(20, false, false);
        int seen = 0;
        for (size_t i = 1; i < p.out.size(); i++) {
            const char a = p.out[i - 1], b = p.out[i];
            seen += b == 'p' && a != 'p';
            CHECK(!(a == 's' && b == 'p') && !(a == 'p' && b == 's'));
            if (b == 's' && a == '.') {
                const size_t last = p.out.find_last_of("sp", i - 1);
                CHECK(last == std::string::npos || p.out[last] == 's' || i - last > size_t(kGap));
            }
            if (b == 'p' && a == '.') {
                const size_t last = p.out.find_last_of("sp", i - 1);
                CHECK(last == std::string::npos || p.out[last] == 'p' || i - last > size_t(kGap));
            }
        }
        CHECK(seen == presses);
    }
    // A stroke begins where it was pressed, though it waited, and goes on where the pointer is.
    Play p;
    p.run(4, false, true);
    for (int i = 0; i < 10; i++) p.frame(true, true, 10 + 10 * i, 20 + i);
    p.run(1, false, true);
    CHECK(p.out == "ssss...ppppppp.");
    CHECK((p.at[7] == Touch{true, 10, 20}) && (p.at[8] == Touch{true, 50, 24}) && (p.at[13] == Touch{true, 100, 29}));
    // And one over before its time, where it was last.
    p = {};
    p.run(2, false, true);
    p.frame(true, true, 40, 50), p.frame(true, true, 44, 52);
    p.run(8, false, true);
    CHECK(p.out == "ss...ppp...s");
    CHECK((p.at[5] == Touch{true, 40, 50}) && (p.at[6] == Touch{true, 44, 52}) && (p.at[7] == Touch{true, 44, 52}));
    // Nobody playing (the menu opened meanwhile, a script): nothing left to touch.
    p = {};
    p.run(2, false, true).run(1, true, true);
    for (int i = 0; i < 6; i++) p.turns.drop(), p.frame(false, false);
    CHECK(p.out == "ss.......");
    for (int i = 0; i < 100; i++) p.turns.drop(), p.frame(false, false);
    CHECK(p.out.find_first_of("sp", 2) == std::string::npos);
}

void test_link_direction() {
    const struct { ph::ActionSet held; float x, y; } ways[] = {
        {0, 0, 0}, {action_bit(Action::LinkUp), 0, -1}, {action_bit(Action::LinkDown), 0, 1}, {action_bit(Action::LinkLeft), -1, 0},
        {action_bit(Action::LinkRight), 1, 0}, {action_bit(Action::LinkLeft) | action_bit(Action::LinkRight), 0, 0},
        {action_bit(Action::LinkUp) | action_bit(Action::LinkRight), 0.70710678f, -0.70710678f}, {ph::kLinkSet, 0, 0},
        {ph::kLinkSet & ~action_bit(Action::LinkUp), 0, 1}};
    for (const auto& w : ways) {
        float x = 9, y = 9;
        ph::link_direction(w.held, x, y);
        CHECK(x == w.x && y == w.y);
        const float push = std::hypot(x, y);
        CHECK(push == 0 || std::abs(push - 1.0f) < 1e-5f);
    }
}

void test_dead_zone() {
    for (int zone = 0; zone < 3; zone++) {
        Controls c;
        c.dead_zone = zone;
        for (int v = 0; v <= 32767; v += 64) {
            ph::HeldActions h;
            ph::PadNow pad;
            pad.axis[SDL_GAMEPAD_AXIS_LEFTY] = int16_t(-v);
            CHECK(h.update(c, nullptr, 0, &pad, false) == (v / 32767.0f > ph::dpad_dead_zone(zone) ? action_bit(Action::Up) : 0));
        }
        if (zone) CHECK(ph::dpad_dead_zone(zone) > ph::dpad_dead_zone(zone - 1) && ph::link_dead_zone(zone) > ph::link_dead_zone(zone - 1));
    }
}

}  // namespace

int main() {
    test_defaults();
    test_round_trip();
    test_conflicts();
    test_escape();
    test_broken_text();
    test_letters();
    test_wasd();
    test_wasd_part();
    test_other_lines();
    test_file_write();
    test_toggles();
    test_stick_steady();
    test_axis_ask();
    test_closing();
    test_touch_turns();
    test_link_direction();
    test_dead_zone();
    std::printf("test_controls: OK\n");
    return 0;
}
