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
#include <tuple>
#include <vector>

#include "controls.hpp"
#include "file_write.hpp"
#include "touch_turns.hpp"
#include "direct_rules.hpp"
#include "direct_touch.hpp"
#include "crane.hpp"
#include "fishing.hpp"
#include "cursor_hide.hpp"
#include "start_hold.hpp"
#include "tutorial.hpp"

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
            const Action other = b == SDL_GAMEPAD_BUTTON_LEFT_STICK ? Action::Blow : b == SDL_GAMEPAD_BUTTON_GUIDE ? Action::Pause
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
    bool sure = false;  // (a sure way into the menu with a gamepad: the pause's button, or Start, held)
    for (const Action a : {Action::Pause, Action::Start}) sure |= ph::surely(c[a][kPadSlot]) || ph::surely(c[a][kPadSlot + 1]);
    CHECK(sure);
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
                if (next(40) == 0) c.dead_zone = next(4);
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
    const Binding start = Binding::pad(SDL_GAMEPAD_BUTTON_START);
    CHECK(ph::surely(l3) && !ph::surely(guide) && !ph::surely(left) && !ph::surely(esc) && !ph::surely({}));
    CHECK(ph::surely(Binding::axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true)));
    CHECK(c[Action::Blow][kPadSlot] == l3 && c[Action::Shout][kPadSlot] == Binding::pad(SDL_GAMEPAD_BUTTON_RIGHT_STICK));
    // Start, held, is one: the pause's own may go, and then Start's may not, by whatever.
    CHECK(ph::clear(c, Action::Pause, kPadSlot) == Refused::No && !c[Action::Pause][kPadSlot]);
    check_sound(c);
    CHECK(there_and_back(c) == c);
    const Controls by_start = c;
    CHECK(ph::clear(c, Action::Start, kPadSlot) == Refused::LastPause && c == by_start);
    ph::Assigned r = ph::assign(c, Action::Shout, 2, start);
    CHECK(r.refused == Refused::LastPause && r.from == Action::Start && c == by_start);
    CHECK(ph::assign(c, Action::Start, kPadSlot, guide).refused == Refused::LastPause && c == by_start);
    CHECK(ph::assign(c, Action::Start, kPadSlot, left).refused == Refused::LastPause && c == by_start);
    CHECK(ph::assign(c, Action::Start, kPadSlot, back).refused == Refused::No);  // (another as sure)
    CHECK(ph::assign(c, Action::Start, kPadSlot, start).refused == Refused::No);
    // With one of its own the pause is the one to keep it, when Start has none.
    CHECK(ph::assign(c, Action::Pause, kPadSlot, l3).from == Action::Blow && ph::clear(c, Action::Start, kPadSlot) == Refused::No);
    check_sound(c);
    r = ph::assign(c, Action::Shout, 2, l3);
    CHECK(r.refused == Refused::LastPause && r.from == Action::Pause && c[Action::Pause][kPadSlot] == l3);
    CHECK(ph::clear(c, Action::Pause, kPadSlot) == Refused::LastPause);
    CHECK(ph::assign(c, Action::Pause, kPadSlot, left).refused == Refused::LastPause);
    CHECK(ph::assign(c, Action::Pause, kPadSlot + 1, guide).refused == Refused::No);
    CHECK(ph::clear(c, Action::Pause, kPadSlot) == Refused::LastPause);  // (Guide alone is not enough)
    CHECK(ph::assign(c, Action::Pause, kPadSlot, back).refused == Refused::No);  // (changed for another as sure)
    CHECK(ph::clear(c, Action::Pause, kPadSlot + 1) == Refused::No && ph::clear(c, Action::Pause, kPadSlot) == Refused::LastPause);
    check_sound(c);
    for (const char* file : {"pause.pad=guide\nstart.pad=\n", "start.pad=left_x-\n", "pause.pad=\nstart.pad=guide\n", "start.pad=\npause.pad=\nblow.pad=left_stick\n"}) {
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
    Controls held = e;
    CHECK(ph::set_letters(held, true) && !held[Action::Pause][ph::kPadSlot]);  // (Start, held, is another)
    CHECK(ph::clear(e, Action::Start, ph::kPadSlot) == ph::Refused::No);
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
    // By default the DS's buttons but the D-pad, as it always was (and what L3 does, which goes back in the menu).
    CHECK((ph::closing(Controls()) & ~action_bit(Action::Pause) & ~action_bit(Action::Settings) & ~action_bit(Action::Blow)) ==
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
    // A touch of the player's that stays put (a finger whose letting go was lost): the direct controls' tap (Act, a talk)
    // comes down anyway, after the gap, and it stays lifted till it is let go; then it is the player's again.
    const auto direct = [](ph::TouchTurns& t, bool player, bool stick, int x = 25) {  // (main.cpp: not asked stick_free)
        const Touch got = t.frame({player, x, 182}, {stick, 134, 175});
        return !got.down ? '.' : got.x == 134 ? 's' : 'p';
    };
    {
        ph::TouchTurns t;
        std::string out;
        for (int i = 0; i < ph::TouchTurns::kStale; i++) out += direct(t, true, false);
        for (int i = 0; i < 8; i++) out += direct(t, true, true);
        for (int i = 0; i < 6; i++) out += direct(t, true, false);
        CHECK(out == std::string(ph::TouchTurns::kStale, 'p') + std::string(kGap, '.') + std::string(8 - kGap, 's') + "......");
        for (int i = 0; i < 2; i++) direct(t, false, false);
        CHECK(direct(t, true, false) == 'p');
    }
    {   // (held a while, but not so long; or moved: the player's still)
        ph::TouchTurns t;
        std::string out;
        for (int i = 0; i < ph::TouchTurns::kStale - 1; i++) out += direct(t, true, false);
        for (int i = 0; i < 4; i++) out += direct(t, true, true);
        CHECK(out == std::string(ph::TouchTurns::kStale + 3, 'p'));
        ph::TouchTurns m;
        out.clear();
        for (int i = 0; i < ph::TouchTurns::kStale * 2; i++) out += direct(m, true, false, 25 + (i / 20) * 3);
        for (int i = 0; i < 4; i++) out += direct(m, true, true, 25 + (ph::TouchTurns::kStale * 2 / 20) * 3);
        CHECK(out.find_first_not_of('p') == std::string::npos);
    }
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
    for (int zone = 0; zone < 4; zone++) {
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

// The new way of playing has its own keys; what is said of one says nothing of the other.
void test_direct_keys() {
    Controls c;
    CHECK(!c.direct && !c[Action::Slash][0] && !c[Action::Item][2]);
    ph::set_direct(c, true);
    CHECK(c.direct && c[Action::Slash][0] == Binding::key(SDL_SCANCODE_J) && c[Action::LinkUp][0] == Binding::key(SDL_SCANCODE_W));
    ph::set_direct(c, true);  // (it is that)
    CHECK(c[Action::Slash][0] == Binding::key(SDL_SCANCODE_J));
    // Nothing is two actions', and the pause has its own, in either.
    for (const bool direct : {false, true}) {
        ph::set_direct(c, direct);
        for (int a = 0; a < ph::kActionCount; a++)
            for (const Binding& b : c.at[size_t(a)])
                if (b) CHECK(ph::action_of(c, b) == Action(a));
        CHECK(c[Action::Pause][0] == Binding::key(SDL_SCANCODE_ESCAPE) && c[Action::Pause][ph::kPadSlot]);
    }
    // Everything Link does has a key and a gamepad's button.
    for (int a = ph::kFirstMove; a <= int(Action::PrevItem); a++)  // (the jump is Thrust's, with an enemy near)
        CHECK(Action(a) == Action::Target || (c.at[size_t(a)][0] && c.at[size_t(a)][ph::kPadSlot]));
    CHECK(c[Action::Swap][ph::kPadSlot] == Binding::pad(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER));
    CHECK(c[Action::Lock][ph::kPadSlot] == Binding::axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true));
    for (const Action a : {Action::Start, Action::Left, Action::Right, Action::Down}) CHECK(c[a][0] && c[a][ph::kPadSlot]);
    for (const Action a : {Action::LinkUp, Action::LinkDown, Action::LinkLeft, Action::LinkRight}) CHECK(c[a][0]);
    // Written and read.
    ph::assign(c, Action::Spin, 0, Binding::key(SDL_SCANCODE_V));
    ph::assign(c, Action::Roll, 3, Binding::axis(SDL_GAMEPAD_AXIS_RIGHTY, true));
    ph::clear(c, Action::Slash, 2);
    ph::set_direct(c, false);
    ph::assign(c, Action::A, 0, Binding::key(SDL_SCANCODE_J));
    for (const bool direct : {false, true}) {
        ph::set_direct(c, direct);
        std::stringstream text;
        ph::write_controls(text, c);
        CHECK((text.str().find("movement=new") != std::string::npos) == direct);
        CHECK(text.str().find("new.spin.keys=v") != std::string::npos && text.str().find("new.slash.pad=\n") != std::string::npos);
        CHECK(text.str().find("\na.keys=j") != std::string::npos && text.str().find("new.a.keys") == std::string::npos);
        CHECK(ph::read_controls(text) == c);
    }
    for (int speed = 0; speed < ph::kAimSpeeds; speed++) {
        Controls with = c;
        with.aim_speed = speed;
        std::stringstream text;
        ph::write_controls(text, with);
        CHECK((text.str().find("aim_speed=") != std::string::npos) == (speed != ph::kAimNormal));
        CHECK(ph::read_controls(text) == with);
    }
    CHECK(Controls().aim_speed == ph::kAimNormal);
    for (int slow = 0; slow < 4; slow++) {  // (the game slowed while the pointer draws: off, x2, x3, x4)
        Controls with = c;
        with.draw_slow = slow;
        std::stringstream text;
        ph::write_controls(text, with);
        CHECK((text.str().find("draw_slow=") != std::string::npos) == (slow != Controls().draw_slow));
        CHECK(ph::read_controls(text) == with);
    }
    // The defaults again: of the way chosen.
    ph::set_direct(c, true);
    Controls back = ph::restored(c);
    CHECK(back.direct && back[Action::Spin][0] == Binding::key(SDL_SCANCODE_L));
    ph::set_direct(back, false);
    CHECK(back[Action::A][0] == Binding::key(SDL_SCANCODE_J));
    // A broken file: nothing of it.
    std::stringstream bad("aim_speed=zzz\nmovement=other\nnew.\nnew.new.a.keys=x\nnew.dead_zone=large\nnew.zz.keys=a\nnew.roll.keys=qwerty\n");
    CHECK(ph::read_controls(bad) == Controls());
    // With no sure way into the menu by a gamepad: it gets one, in both.
    std::stringstream none("new.pause.pad=\nnew.start.pad=\npause.pad=\nstart.pad=\n");
    Controls given = ph::read_controls(none), wanted;
    for (int way = 0; way < 2; way++) {
        wanted[Action::Start][ph::kPadSlot] = wanted[Action::Blow][ph::kPadSlot] = {};
        wanted[Action::Pause][ph::kPadSlot] = Binding::pad(SDL_GAMEPAD_BUTTON_LEFT_STICK);
        wanted[Action::Pause][ph::kPadSlot + 1] = Binding::pad(SDL_GAMEPAD_BUTTON_GUIDE);
        std::swap(wanted.at, wanted.other);
    }
    CHECK(given == wanted);
    CHECK(ph::kMoveSet == (ph::action_bit(Action::Slash) | ph::action_bit(Action::Thrust) | ph::action_bit(Action::Spin) |
                           ph::action_bit(Action::Target) | ph::action_bit(Action::Roll) | ph::action_bit(Action::Act)));
    CHECK(ph::kMoveActions == ph::direct::kMoves);
}

void test_direct_rules() {
    using namespace ph::direct;
    // The game's angles: 0 down, a quarter right, half up.
    CHECK(angle_of(0, 1) == 0 && angle_of(1, 0) == 0x4000 && angle_of(0, -1) == 0x8000 && angle_of(-1, 0) == 0xC000);
    CHECK(angle_of(0.5f, 0.5f) == 0x2000 && angle_of(-0.3f, -0.3f) == 0xA000);
    CHECK(apart(0xF000, 0x1000) == 0x2000 && apart(0x1000, 0xF000) == 0x2000 && apart(0, 0x8000) == 0x8000);
    // None in the dead zone, more the farther, all before the edge; a diagonal of keys is a run.
    CHECK(speed_of(0, 0, 0.22f) == 0 && speed_of(0.2f, 0, 0.22f) == 0 && speed_of(0.23f, 0, 0.22f) > 0);
    uint32_t was = 0;
    for (float x = 0.22f; x <= 1.0f; x += 0.02f) {
        const uint32_t v = speed_of(x, 0, 0.22f);
        CHECK(v >= was && v <= 0x1000);
        was = v;
    }
    CHECK(speed_of(0.92f, 0, 0.22f) == 0x1000 && speed_of(0.70710678f, 0.70710678f, 0.36f) == 0x1000 && speed_of(1, 1, 0.12f) == 0x1000);
    // What is pressed waits for the game a little, and is taken once.
    Pending p;
    p.press(move_bit(Move::Slash) | move_bit(Move::Roll));
    CHECK(p.has(Move::Slash) && p.has(Move::Roll) && !p.has(Move::Act));
    for (int i = 0; i < Pending::kKept - 1; i++) p.frame();
    CHECK(p.take(Move::Slash) && !p.take(Move::Slash) && p.has(Move::Roll));
    p.frame();
    CHECK(!p.has(Move::Roll));
    p.press(move_bit(Move::Spin)), p.clear();
    CHECK(!p.has(Move::Spin));
    // Act: what is before him, the nearest; not behind, nor on another floor, nor far.
    CHECK(act_score(1, 0, 0) >= 0 && act_score(0.6f, 0, 0) < act_score(1.2f, 0, 0) && act_score(1, 0, 0) < act_score(1, 0.5f, 0));
    CHECK(act_score(-1, 0, 0) < 0 && act_score(0, 1, 0) < 0 && act_score(1, 0, 2) < 0 && act_score(2.5f, 0, 0) < 0);
    CHECK(act_score(0.46f, 0.77f, 0) >= 0);  // (along a wall, the pot a little to his side)
    CHECK(act_score(1.9f, 0, 0) >= 0 && act_score(1.7f, 1, 0) < 0);  // (over a counter, and only straight)
    // The lock-on: any way round, ahead before; not too far.
    CHECK(lock_score(3, 0, 0) >= 0 && lock_score(-3, 0, 0) > lock_score(3, 0, 0) && lock_score(0, 3, 0) > lock_score(3, 0, 0));
    CHECK(lock_score(2, 0, 0) < lock_score(3, 0, 0) && lock_score(9, 0, 0) < 0 && lock_score(3, 0, 3) < 0 && lock_score(0, 0, 0) >= 0);
    CHECK(kLockLost > kLockFar);
    // Thrust is a jump at one a little away; locked on, farther.
    CHECK(!jumps_at(0.8f, false) && jumps_at(2, false) && !jumps_at(5, false) && jumps_at(5, true) && !jumps_at(7, true) && !jumps_at(1, true));
    // The items, round and round, those he has.
    const uint32_t has = 1u << 2 | 1u << 4 | 1u << 8 | 1u << 0 | 1u << 1 | 1u << 9;  // (the sword, the shield, a potion: not they)
    CHECK(next_item(has, 2, 1) == 4 && next_item(has, 4, 1) == 8 && next_item(has, 8, 1) == 2);
    CHECK(next_item(has, 2, -1) == 8 && next_item(has, 8, -1) == 4 && next_item(has, 4, -1) == 2);
    CHECK(next_item(has, -1, 1) == 2 && next_item(has, -1, -1) == 8 && next_item(has, 9, 1) == 2 && next_item(has, 5, 1) == 8);
    CHECK(next_item(1u << 4, 4, 1) == 4 && next_item(0, -1, 1) == -1 && next_item(3, -1, -1) == -1);
    // Target: one ahead before one nearer behind; not up a ledge.
    CHECK(target_score(5, 0, 0) >= 0 && target_score(6, 0, 0) < 0 && target_score(2, 0, 1.2f) < 0 && target_score(-3, 0, 0) < 0);
    CHECK(target_score(1.5f, 0, 0) < target_score(-1.2f, 0, 0));
}

// The grappling hook: once it has caught something, the game's button stays held (the rope stays stretched) and he walks;
// it lets go by itself, or with Roll (and Roll is not his then).
void test_hook_caught() {
    using ph::ItemAim;
    const auto run = [](ItemAim& a, const ItemAim::In& in, int frames) {
        ItemAim::Out out;
        for (int i = 0; i < frames; i++) out = a.frame(in);
        return out;
    };
    const auto thrown = [&](ItemAim& a, ItemAim::In in) {
        in.held = in.out = true;
        run(a, in, ItemAim::kArm + 1);
        in.held = false;
        run(a, in, ItemAim::kSlide + 2);  // (let go: it goes straight ahead, and he throws it)
    };
    ItemAim::In in;
    in.ready = true, in.item = 6, in.x = 120, in.y = 100, in.angle = 0x4000, in.out = true;
    ItemAim a;
    thrown(a, in);
    in.caught = true;
    ItemAim::Out o = run(a, in, 300);
    CHECK(o.button && o.caught && !o.aiming && !o.touch.down && a.busy());
    in.cancel = true;
    o = a.frame(in);
    CHECK(o.cancelled && !o.button && !o.caught);
    in.cancel = in.caught = in.out = false;
    run(a, in, 5);
    CHECK(!a.busy());
    // By itself: it lets go (Link pulled to it, the rope cut), and the button with it.
    in.out = true;
    thrown(a, in);
    in.caught = true;
    run(a, in, 100);
    in.caught = false;
    CHECK(run(a, in, ItemAim::kAway).button);  // (a moment is nothing)
    o = run(a, in, 2);
    CHECK(!o.button && !o.cancelled);
    // Missed: nothing caught, it is put away as before.
    in.out = true;
    thrown(a, in);
    o = run(a, in, ItemAim::kAfter + 1);
    CHECK(!o.button && !o.caught);
}

// The hammer: the button pressed again and again is a blow each time it can be, not one and then a wait; let alone, it
// is put away as before.
void test_hammer_again() {
    using ph::ItemAim;
    ItemAim::In in;
    in.ready = true, in.item = 8, in.x = 120, in.y = 100, in.angle = 0x4000, in.out = true;
    ItemAim a;
    int blows = 0, frame = 0;
    bool was_down = false;
    ItemAim::Out o;
    const auto step = [&](bool held) {
        in.held = held;
        o = a.frame(in);
        if (o.touch.down && !was_down) blows++;
        was_down = o.touch.down;
        frame++;
    };
    for (int press = 0; press < 12; press++)  // (twelve presses, a few frames each, for 96 frames)
        for (int i = 0; i < 8; i++) step(i < 3);
    CHECK(blows >= 3);
    for (int i = 0; i < ItemAim::kAfter + 40; i++) step(false);
    CHECK(!o.button && !a.busy());
    const int after = blows;
    for (int i = 0; i < 60; i++) step(false);
    CHECK(blows == after);  // (nothing pressed: no more)
    // Once, as before: one blow.
    ItemAim b;
    blows = 0, was_down = false;
    in.held = true;
    for (int i = 0; i < 3; i++) {
        o = b.frame(in);
        if (o.touch.down && !was_down) blows++;
        was_down = o.touch.down;
    }
    in.held = false;
    for (int i = 0; i < 120; i++) {
        o = b.frame(in);
        if (o.touch.down && !was_down) blows++;
        was_down = o.touch.down;
    }
    CHECK(blows == 1);
}

void test_item_aim() {
    using ph::ItemAim;
    const auto run = [](ItemAim& a, ItemAim::In in, int frames) {
        ItemAim::Out out;
        for (int i = 0; i < frames; i++) out = a.frame(in);
        return out;
    };
    const auto down = [&](ItemAim& a, ItemAim::In in) {  // the button, and the item out, and the stylus down
        in.held = in.out = true;
        return run(a, in, ItemAim::kArm + 1);
    };
    ItemAim::In in;
    in.ready = true, in.item = 2, in.x = 120, in.y = 100, in.angle = 0x4000;
    ItemAim a;
    CHECK(!run(a, in, 5).button);
    // Held: the game's button first, then the stylus beside him, and there it stays; he does not walk meanwhile.
    in.held = true;
    ItemAim::Out o = a.frame(in);
    CHECK(o.button && o.aiming && !o.touch.down);
    o = run(a, in, 12);
    CHECK(o.button && !o.touch.down);  // (not before he has it out)
    in.out = true;
    o = run(a, in, ItemAim::kArm + 1);
    CHECK(o.touch.down && o.touch.x == 136 && o.touch.y == 100);
    o = run(a, in, 100);
    CHECK(o.touch.x == 136 && o.touch.y == 100);
    // Let go of there: straight ahead by itself; then it is lifted, the game's button still held, till it is put away.
    in.held = false;
    int last = 136;
    for (int i = 0; i < ItemAim::kSlide; i++) {
        o = a.frame(in);
        CHECK(o.touch.down && o.touch.x >= last && o.touch.x - last < 12 && o.touch.y == 100);
        last = o.touch.x;
    }
    CHECK(last == 120 + 92);
    o = run(a, in, 3);
    CHECK(o.button && !o.touch.down);
    o = run(a, in, 30);
    CHECK(o.button && !o.touch.down);  // (he is throwing it)
    in.out = false;
    CHECK(!a.frame(in).button && !a.busy());

    // Put away while the button is held (a shovel digs at once): the stylus is lifted, or he would walk to it.
    down(a, in);
    in.held = in.out = true;
    CHECK(run(a, in, 20).touch.down);
    in.out = false;
    CHECK(run(a, in, ItemAim::kAway).touch.down);  // (a moment without it is nothing)
    in.out = true;
    CHECK(run(a, in, 10).touch.down);
    in.out = false;
    o = run(a, in, ItemAim::kAway + 1);
    CHECK(!o.touch.down);
    o = run(a, in, 60);
    CHECK(!o.button && !o.touch.down && !a.busy());
    in.held = false, run(a, in, 3);

    // The stick moves the mark as a hand would: from where it is, never farther in a frame than its speed.
    for (int level = 0; level < ph::kAimSpeeds; level++) {
        in.speed = level, in.dx = in.dy = 0, in.x = 20, in.y = 90;
        o = down(a, in);
        in.held = in.out = true, in.dx = 1;
        const float most = ph::aim_speed(level).mark / 60.0f;
        const int from = o.touch.x;
        last = from;
        for (int i = 0; i < 60; i++) {
            o = a.frame(in);
            CHECK(o.touch.down && o.touch.x >= last && float(o.touch.x - last) <= most + 1.0f && o.touch.y == 90);
            last = o.touch.x;
        }
        CHECK(std::abs(float(last - from) - ph::aim_speed(level).mark) < ph::aim_speed(level).mark * 0.12f);  // (a second's)
        // At rest it stays; let go of, it is lifted there, not slid.
        in.dx = 0;
        o = run(a, in, 50);
        CHECK(o.touch.x == last);
        in.held = false;
        CHECK(!a.frame(in).touch.down);
        in.out = false, run(a, in, ItemAim::kAfterLeast + 2);
        CHECK(!a.busy());
    }
    CHECK(ph::aim_speed(0).mark < 35 && ph::aim_speed(-3).mark == ph::aim_speed(0).mark && ph::aim_speed(9).mark == ph::aim_speed(4).mark);
    // The stick a little is slower, and in its dead zone is nothing; a tap of a key moves it a little.
    const auto moved = [&](float dx, int frames) {
        in.speed = ph::kAimNormal, in.dx = in.dy = 0, in.x = 60, in.y = 90;
        down(a, in);
        in.held = in.out = true;
        const int from = a.frame(in).touch.x;
        in.dx = dx;
        const int to = run(a, in, frames).touch.x;
        a.drop(), in.dx = 0, in.held = in.out = false, a.frame(in);
        return to - from;
    };
    CHECK(moved(0.2f, 60) == 0 && moved(0.5f, 60) > 5 && moved(0.5f, 60) < moved(0.75f, 60) && moved(0.75f, 60) < moved(1, 60));
    CHECK(moved(1, 4) >= 1 && moved(1, 4) <= 3);

    // Draws a turn: to a side and then up.
    in.x = 100, in.y = 120;
    down(a, in);
    in.held = in.out = true, in.dx = 1;
    o = run(a, in, 30);
    const int corner = o.touch.x;
    in.dx = 0, in.dy = -1;
    o = run(a, in, 30);
    CHECK(o.touch.x == corner && o.touch.y < 120 - 20 && o.touch.y > 120 - 50);
    // Never off the screen.
    in.dx = -1, in.dy = 1;
    o = run(a, in, 600);
    CHECK(o.touch.x == 3 && o.touch.y == 188);
    in.dx = in.dy = 0, in.held = false;
    CHECK(!a.frame(in).touch.down);
    in.out = false, run(a, in, 10);

    // A bow is turned: the stylus goes out by itself, and round Link no faster than that.
    in.item = 5, in.x = 120, in.y = 100, in.angle = 0x4000, in.speed = ph::kAimNormal;
    down(a, in);
    in.held = in.out = true;
    o = run(a, in, ItemAim::kSlide);
    CHECK(o.touch.x == 120 + 72 && o.touch.y == 100);
    in.dy = -0.85f;  // up: a quarter, the short way
    o = run(a, in, 20);
    CHECK(o.touch.x < 120 + 72 && o.touch.x > 120 + 40 && o.touch.y < 100 && o.touch.y > 100 - 72);
    o = run(a, in, 90);
    CHECK(o.touch.x == 120 && o.touch.y == 28);
    in.dy = 0;
    CHECK(a.frame(in).touch.y == 28);
    in.dy = -1;  // all the way: to the screen's edge, where the view goes along; and back
    o = run(a, in, 60);
    CHECK(o.touch.x == 120 && o.touch.y == 3);
    in.x = -20;  // (Link is out of it by then)
    in.dx = 1, in.dy = 0;
    o = run(a, in, 120);
    CHECK(o.touch.x == 252 && o.touch.y == 100);
    in.x = 120, in.dx = 0;
    CHECK(run(a, in, 20).touch.x == 120 + 72);
    in.held = false;
    CHECK(!a.frame(in).touch.down);
    in.out = false, run(a, in, 10);

    // Locked on: to it, not moved; the stick has it all the same. A bow looks at it, till it is turned.
    in.item = 2, in.x = 100, in.y = 100, in.angle = 0, in.lock = true, in.tx = 160, in.ty = 60;
    down(a, in);
    in.held = in.out = true;
    o = run(a, in, 30);
    CHECK(o.touch.down && o.touch.x > 108 && o.touch.x < 120 && o.touch.y < 96 && o.touch.y > 84);  // (beside him, that way)
    in.held = false;
    o = run(a, in, ItemAim::kSlide);
    CHECK(o.touch.down && std::abs(o.touch.x - 160) <= 1 && std::abs(o.touch.y - 60) <= 1);
    in.out = false, run(a, in, 12);
    down(a, in);
    in.held = in.out = true, in.dy = 1;
    o = run(a, in, 60);
    CHECK(o.touch.y > 120 && o.touch.x < 125);
    in.dy = 0, in.held = false, a.frame(in), in.out = false, run(a, in, 12);
    in.item = 5;
    down(a, in);
    in.held = in.out = true;
    o = run(a, in, 20);
    CHECK(std::abs(std::atan2(float(o.touch.x - 100), float(o.touch.y - 100)) - std::atan2(60.0f, -40.0f)) < 0.03f);
    in.tx = 40, in.ty = 100;  // (and goes on looking at it)
    o = a.frame(in);
    CHECK(o.touch.x < 40 && std::abs(o.touch.y - 100) <= 1);
    in.dy = 1;
    o = run(a, in, 90);
    CHECK(std::abs(o.touch.x - 100) <= 1 && o.touch.y > 160);
    in.dy = 0, in.held = false, a.frame(in), in.out = false, run(a, in, 12);
    in.lock = false, in.x = 120, in.angle = 0x4000;

    // A tap is as long as the game needs.
    in.item = 2, in.out = true, in.held = true, a.frame(in), in.held = false;
    int frames = 0;
    for (int i = 0; i < 120; i++) frames += a.frame(in).touch.down;
    CHECK(frames >= ItemAim::kSlide && frames < ItemAim::kSlide + 6 && !a.busy());
    // Held on: once. No item, or Link busy: nothing.
    in.held = true, run(a, in, 80), in.held = false, run(a, in, ItemAim::kAfter + ItemAim::kSlide + 4);
    CHECK(!a.busy());
    in.item = -1, in.held = true;
    CHECK(!a.frame(in).button);
    // Never out (the game will not): not for ever.
    in.held = false, a.frame(in), in.item = 8, in.out = false, in.held = true;
    CHECK(a.frame(in).button && !run(a, in, ItemAim::kArmMost + 1).button && !a.busy());
    in.held = false, a.frame(in), in.item = 2, in.ready = false, in.held = true;
    CHECK(!a.frame(in).button);
    in.ready = true;  // (pressed before: not now)
    CHECK(!a.frame(in).button);
    // A potion: no stylus.
    in.held = false, a.frame(in), in.item = 9, in.out = true, in.held = true;
    for (int i = 0; i < 40; i++) {
        o = a.frame(in);
        CHECK(o.button && !o.touch.down);
    }
    in.held = false, run(a, in, ItemAim::kAfter + 2);
    CHECK(!a.busy());
    // The mouse says where, till the stick does: from there.
    in.item = 6, in.mouse = true, in.mx = 30, in.my = 60, in.held = true;
    o = run(a, in, ItemAim::kArm + 2);
    CHECK(o.touch.down && o.touch.x == 30 && o.touch.y == 60);
    in.mx = 34;
    CHECK(a.frame(in).touch.x == 34);
    in.dx = 1;
    o = run(a, in, 20);
    CHECK(o.touch.x > 38 && o.touch.x < 60 && o.touch.y == 60);
    in.dx = 0, in.mx = 200, in.held = false;
    o = a.frame(in);
    CHECK(!o.touch.down);
    a.drop();
    CHECK(!a.busy());
    // A bombchu: no stylus, the button held while it is in his hands (its map down, its way drawn there by the pointer);
    // pressed again, put away.
    ItemAim c;
    ItemAim::In b;
    b.ready = true, b.item = 7, b.out = true, b.held = true;
    o = c.frame(b);
    CHECK(o.button && !o.touch.down && !c.drawing());
    b.held = false;
    o = run(c, b, ItemAim::kMapDown + 5);
    CHECK(o.button && !o.touch.down && o.aiming && c.drawing());
    b.out = false;  // (gone, its way)
    o = run(c, b, ItemAim::kAway + 2);
    CHECK(!o.button && !c.busy() && !c.drawing());
    b.out = true, b.held = true, c.frame(b), b.held = false, run(c, b, 20), b.held = true;
    CHECK(!c.frame(b).button && !c.busy());
}

// A bomb: in his hands, the button let go.
void test_bomb() {
    using ph::ItemAim;
    ItemAim a;
    ItemAim::In in;
    in.item = 4, in.ready = true, in.x = 128, in.y = 96, in.angle = 0x4000;  // (he faces right)
    const auto run = [&](int frames) {
        ItemAim::Out o;
        for (int i = 0; i < frames; i++) {
            o = a.frame(in);
            CHECK(o.button && !o.touch.down);
        }
        return o;
    };
    const auto take_out = [&] {
        a = {};
        in.held = in.out = false, in.dx = in.dy = 0, in.act = in.point = in.mouse = false;
        a.frame(in);
        in.held = true, run(2), in.out = true;
        run(ItemAim::kArm + 1);
    };
    // The button let go, it stays, and he walks; for as long as he likes.
    take_out();
    in.held = false, in.dx = 1;  // (pushed all along: he walks)
    ItemAim::Out o = run(1);
    CHECK(o.kept && !o.aiming && !o.mark);
    o = run(600);
    CHECK(o.kept && !o.aiming && !o.mark && !o.took);
    // Held a moment with the stick pushed (he was walking): not thrown either.
    take_out();
    in.dx = 1, run(4), in.held = false;
    o = run(200);
    CHECK(o.kept && !o.aiming);
    // Act, with nothing pointed at, is the game's (straight ahead), and so is the end of it.
    in.act = true;
    CHECK(!run(1).took);
    in.act = false, in.out = false;
    for (int i = 0; i < ItemAim::kAway + 2; i++) o = a.frame(in);
    CHECK(!a.busy() && !o.button);
    // Held, the stick moves the mark, and nothing touches; let go, a short tap there: thrown.
    take_out();
    o = run(ItemAim::kHold);
    CHECK(o.mark && o.aiming && o.mx > 128 && o.my == 96);
    const float from = o.mx;
    in.dx = 0, in.dy = 1;
    o = run(30);
    CHECK(o.mark && o.aiming && o.mx == from && o.my > 100);
    in.held = false, in.dy = 0;
    int down = 0;
    for (int i = 0; i < 20; i++) {
        o = a.frame(in);
        CHECK(o.button && o.kept && !o.mark);
        CHECK(!o.touch.down || (std::abs(float(o.touch.x) - from) < 1 && o.touch.y > 100));
        down += o.touch.down;
    }
    CHECK(down == ItemAim::kTap);
    in.out = false;  // (thrown)
    CHECK(!a.frame(in).button);
    a.frame(in);
    CHECK(!a.busy());
    // Not thrown there (a wall): it is still in his hands, and once more.
    take_out();
    in.dx = 1, run(ItemAim::kHold + 20), in.held = false, in.dx = 0;
    for (int i = 0; i < ItemAim::kTap + ItemAim::kThrow + 2; i++) o = a.frame(in);
    CHECK(o.kept && !o.mark && !o.touch.down && a.busy());
    run(60);
    // Held without moving it: not thrown.
    in.held = true, run(ItemAim::kHold + 10), in.held = false;
    CHECK(run(60).kept);
    // Act throws it at the mark, the button still held; let go, then, nothing more.
    in.held = true, in.dx = -1, run(ItemAim::kHold + 20), in.act = true;
    o = a.frame(in);
    CHECK(o.took && o.touch.down);
    in.act = false, in.dx = 0;
    down = 1;
    for (int i = 0; i < 20; i++) down += a.frame(in).touch.down;
    CHECK(down == ItemAim::kTap);
    for (int i = 0; i < 40; i++) a.frame(in);
    in.held = false;
    CHECK(run(60).kept);
    // And at the pointer.
    in.act = in.point = true, in.px = 40, in.py = 150;
    o = a.frame(in);
    CHECK(o.took && o.touch.down && o.touch.x == 40 && o.touch.y == 150);
    in.act = in.point = false;
    for (int i = 0; i < 60; i++) a.frame(in);
    // The mouse, held: there.
    in.mouse = true, in.mx = 60, in.my = 50, in.held = true;
    o = run(ItemAim::kHold + 1);
    CHECK(o.mark && o.mx == 60 && o.my == 50);
    in.held = false;
    o = a.frame(in);
    CHECK(o.touch.down && o.touch.x == 60 && o.touch.y == 50);
    for (int i = 0; i < 60; i++) a.frame(in);
    in.mouse = false;
    // Pressed again: put away (the game's button let go at once).
    in.held = true, run(5), in.held = false;
    for (int i = 0; i < 2; i++) o = a.frame(in);
    CHECK(!o.button && !a.busy());
    // Hurt: gone by itself, with the button held too; and not again till it is pressed anew.
    take_out();
    in.out = false;
    for (int i = 0; i < ItemAim::kAway + 3; i++) o = a.frame(in);
    CHECK(!o.button && !a.busy());
    for (int i = 0; i < 60; i++) CHECK(!a.frame(in).button);
}

void test_cursor() {
    using ph::CursorHide;
    CursorHide c;
    uint64_t t = 10000;
    CHECK(!c.frame(false, 100, 100, t) && !c.frame(false, 100, 100, t += 5000));  // (at rest, with no gamepad: there)
    CHECK(c.frame(true, 100, 100, t += 16) && c.frame(false, 100, 100, t += 60000));
    CHECK(c.frame(false, 103, 102, t += 16) && c.frame(false, 100, 100, t += 16));  // (shaken)
    CHECK(!c.frame(true, 110, 100, t += 16));  // (moved: there, though a stick is pushed)
    CHECK(!c.frame(true, 110, 100, t += 1000));
    CHECK(!c.frame(true, 111, 100, t += 400) && !c.frame(true, 111, 100, t += 1400));  // (moved still)
    CHECK(c.frame(true, 111, 100, t += 200));
}

// The fishing rod: the right stick pulls (a stroke down), the left one winds (round the middle); what the gauge asks for.
void test_fish() {
    using ph::FishSticks;
    FishSticks f;
    FishSticks::In in;
    CHECK(!f.frame(in).touch.down && f.frame(in).ask == FishSticks::Ask::None);
    in.active = true;
    FishSticks::Out o = f.frame(in);
    CHECK(!o.touch.down && o.ask == FishSticks::Ask::Pull);  // (nothing on the line: it waits for a bite)
    in.ry = 1;
    o = f.frame(in);
    CHECK(o.touch.down && o.touch.x == FishSticks::kMiddleX && o.touch.y == FishSticks::kTop + FishSticks::kStroke);
    for (int i = 0; i < 20; i++) o = f.frame(in);
    CHECK(o.touch.down && o.touch.y == FishSticks::kBottom);  // (down, and held there)
    in.ry = 0;
    CHECK(!f.frame(in).touch.down);
    in.ry = 1;
    CHECK(f.frame(in).touch.y == FishSticks::kTop + FishSticks::kStroke);  // (pushed again: a new stroke)
    in.ry = 0, in.lx = 1;
    o = f.frame(in);
    CHECK(o.touch.down && o.touch.x == FishSticks::kMiddleX + FishSticks::kRound && o.touch.y == FishSticks::kMiddleY);
    in.lx = 0, in.ly = -1;
    o = f.frame(in);
    CHECK(o.touch.x == FishSticks::kMiddleX && o.touch.y == FishSticks::kMiddleY - FishSticks::kRound);
    in.ly = -0.4f;  // (still turned: under kPushed, over kLet)
    CHECK(f.frame(in).touch.down);
    in.ly = 0;
    CHECK(!f.frame(in).touch.down);
    // The gauge high: the reel, once it stays; low again: the pull.
    in.gauge = 20;
    for (int i = 0; i < FishSticks::kSettles - 1; i++) CHECK(f.frame(in).ask == FishSticks::Ask::Pull);
    CHECK(f.frame(in).ask == FishSticks::Ask::Wind);
    in.gauge = 0;
    CHECK(f.frame(in).ask == FishSticks::Ask::Wind);  // (winding, it goes through 0: not at once)
    in.gauge = -40;
    for (int i = 0; i < FishSticks::kSettles; i++) o = f.frame(in);
    CHECK(o.ask == FishSticks::Ask::Pull);
    in.active = false;
    CHECK(!f.frame(in).touch.down && f.frame(in).ask == FishSticks::Ask::None);
}

void test_crane() {
    using ph::CraneSticks;
    CraneSticks c;
    CraneSticks::In in;
    ph::Touch t;
    int frames = 0;
    // The game's lever, as it was measured: taken where it is, along with the stylus; a gear from so far above or below.
    const auto play = [&](int n, bool deaf = false) {
        static bool s_taken = false;
        for (int i = 0; i < n; i++, frames++) {
            t = c.frame(in);
            if (!t.down) s_taken = false, in.gear = 0;
            else if (!s_taken && std::abs(t.x - CraneSticks::kMiddle - in.lever) < 8 && std::abs(t.y - CraneSticks::kLever) < 8) s_taken = !deaf;
            if (deaf) s_taken = false;
            if (s_taken) {
                in.lever = std::clamp(t.x - CraneSticks::kMiddle, -49, 49);
                in.gear = t.y < 164 ? -10 : t.y > 182 ? 10 : 0;
            }
        }
    };
    in.along = 1;
    play(30);
    CHECK(!t.down && in.lever == 0);  // (not the hunt)
    in.active = true;
    play(20);
    CHECK(t.down && in.lever > 15 && in.gear == 0);
    in.along = 0;
    play(30);
    CHECK(!t.down && in.lever > 15);  // (let go, it stays)
    const int there = in.lever;
    in.speed = 1;
    play(20);
    CHECK(in.gear > 0 && in.lever == there);
    in.speed = -1, in.along = -1;
    play(120);
    CHECK(in.gear < 0 && in.lever == -49);
    in.speed = 0, in.along = 0.1f;
    play(40);
    CHECK(!t.down && in.gear == 0 && in.lever == -49);
    // Hit: it does not listen for a while, and then does, the stick as it was.
    in.along = 1;
    play(60, true);
    play(60);
    CHECK(t.down && in.lever > 0);
}

void test_helm() {
    ph::HelmSticks h;
    CHECK(!h.frame(true, 0.1f, 0.22f).down && !h.frame(false, -1, 0.22f).down);
    // Left: strokes from the right of the top to its left, again and again; the stylus up between them.
    int downs = 0, lifts = 0, last = 1000;
    bool was = false;
    for (int i = 0; i < 120; i++) {
        const ph::Touch t = h.frame(true, -1, 0.22f);
        if (t.down) {
            CHECK(t.y == ph::HelmSticks::kTop && t.x >= 83 && t.x <= 173);
            if (was) CHECK(t.x < last);
            last = t.x, downs++;
        } else if (was) {
            lifts++;
        }
        was = t.down;
    }
    CHECK(downs > 60 && lifts >= 8);
    // Right: the other way; and slower with the stick a little pushed.
    ph::HelmSticks r;
    const ph::Touch a = r.frame(true, 1, 0.22f), b = r.frame(true, 1, 0.22f);
    CHECK(a.down && b.down && b.x > a.x);
    ph::HelmSticks s;
    const ph::Touch c = s.frame(true, 0.4f, 0.22f), d = s.frame(true, 0.4f, 0.22f);
    CHECK(d.x - c.x < b.x - a.x);
}

void test_tutorial() {
    using T = ph::Tutorial;
    constexpr float dt = 1.0f / 60.0f;
    T::Seen s;
    s.playing = s.direct = s.sword = s.item = s.items = true;
    const auto until = [&](T& t, T::Seen seen, auto is, float seconds) {  // (frames till `is`; the last shown)
        T::Show show;
        for (int i = 0; i < int(seconds / dt); i++) {
            show = t.frame(seen, dt);
            if (is(show)) return show;
        }
        show.step = T::Count, show.there = -1;
        return show;
    };
    const auto any = [](const T::Show& w) { return w.step != T::Count; };
    const auto none = [](const T::Show& w) { return w.step == T::Count; };
    // Told one at a time, each till it is done, in their order; what is not of use now waits its turn.
    T t;
    t.start(0, 0);
    CHECK(until(t, s, any, T::kFirst - 0.2f).there < 0);  // (a moment first)
    std::vector<T::Step> told;
    for (int i = 0; i < 12; i++) {
        T::Show w = until(t, s, any, 4);
        if (w.there < 0) break;
        told.push_back(w.step);
        CHECK(!w.pad && !w.done);
        w = until(t, s, [](const T::Show& x) { return x.there >= 1; }, 1);  // (it comes)
        CHECK(w.there == 1);
        T::Seen does = s;
        does.did = T::bit(w.step);
        t.frame(does, dt), does.did = 0;  // (once is enough, soon as it may be)
        w = until(t, does, [](const T::Show& x) { return x.done; }, 2);
        CHECK(w.done && w.seconds >= T::kLeast - 0.02f && w.seconds < T::kLeast + 0.1f);  // (not before it can be read)
        CHECK(until(t, s, none, 2).there >= 0);                                           // (and it goes)
        CHECK(t.told(false) & T::bit(w.step));
    }
    CHECK((told == std::vector<T::Step>{T::Move, T::Slash, T::Thrust, T::Spin, T::Item, T::Turn, T::HoldStart}));
    CHECK(until(t, s, any, 30).there < 0);  // (all of them)
    T::Seen near = s;
    near.near_enemy = true;
    CHECK(until(t, near, any, 4).step == T::Lock);
    near.near_enemy = false, near.near_thing = true;
    CHECK(until(t, near, none, T::kRead + 2).there >= 0);  // (not done: gone once it could be read; told all the same)
    CHECK(until(t, near, any, 4).step == T::Act);
    CHECK(until(t, s, none, T::kRead + 2).there >= 0 && until(t, near, any, 30).there < 0);
    // Not again: what was told is kept. A gamepad has its own.
    T kept;
    kept.start(t.told(false), 0);
    CHECK(until(kept, near, any, 30).there < 0);
    T::Seen pad = s;
    pad.pad = true;
    T::Show w = until(kept, pad, any, 5);
    CHECK(w.step == T::Move && w.pad && kept.told(true) == 0);
    // The other device: that line goes at once, and is not told yet; back, it is the same one.
    CHECK(until(kept, s, none, 0.1f).there >= 0 && kept.told(true) == 0);
    CHECK(until(kept, s, any, 5).there < 0);
    CHECK(until(kept, pad, any, 5).step == T::Move);
    // While it is not the player's it goes, and its time does not pass.
    T::Seen talk = pad;
    talk.playing = false;
    w = until(kept, talk, [](const T::Show& x) { return x.there <= 0; }, 1);
    CHECK(w.step == T::Move);
    CHECK(until(kept, talk, none, 60).there < 0 && kept.told(true) == 0);
    CHECK(until(kept, pad, [](const T::Show& x) { return x.there >= 1; }, 1).step == T::Move);
    // What it says, done meanwhile under a menu, is done as soon as it is back.
    pad.did = T::bit(T::Move);
    CHECK(until(kept, pad, [](const T::Show& x) { return x.done; }, 2).done);
    pad.did = 0;
    // The game's own way: its own lines.
    for (const bool with_pad : {false, true}) {
        T own;
        own.start(0, 0);
        T::Seen o = s;
        o.direct = false, o.pad = with_pad;
        std::vector<T::Step> lines;
        for (int i = 0; i < 6; i++) {
            const T::Show x = until(own, o, any, 5);
            if (x.there < 0) break;
            lines.push_back(x.step);
            until(own, o, none, T::kRead + 2);
        }
        CHECK(lines == (with_pad ? std::vector<T::Step>{T::NewWay, T::HoldStart} : std::vector<T::Step>{T::Touch, T::Screens, T::HoldStart}));
    }
    // The other way chosen while one shows: it goes.
    T way;
    way.start(0, 0);
    until(way, s, any, 5);
    T::Seen o = s;
    o.direct = false;
    CHECK(until(way, o, none, 0.1f).there >= 0 && way.told(false) == 0);
    // No sword, no item: nothing of them; a key that is nobody's: not told of.
    T bare;
    bare.start(0, 0);
    T::Seen few;
    few.playing = few.direct = true;
    few.skip = T::bit(T::Move);
    CHECK(until(bare, few, any, 5).step == T::HoldStart);
    // On the ship: how to look round, nothing of what is for the ground (and that not there).
    T sea;
    sea.start(0, 0);
    T::Seen ship = s;
    ship.at_sea = ship.near_enemy = ship.near_thing = ship.bomb = true;
    CHECK(until(sea, ship, any, 5).step == T::Sea);
    CHECK(until(sea, s, none, 0.1f).there >= 0 && until(sea, s, any, 5).step == T::Move);
    CHECK(until(sea, ship, none, 0.1f).there >= 0 && until(sea, ship, any, 5).step == T::Sea);
    CHECK(until(sea, ship, none, T::kRead + 2).there >= 0 && until(sea, ship, any, 5).step == T::HoldStart);
    // At the crane: its line, there only, and nothing else meanwhile; with the game's own way, none.
    T hunt;
    hunt.start(0, 0);
    T::Seen crane = s;
    crane.crane = true;
    CHECK(until(hunt, crane, any, 5).step == T::Crane);
    CHECK(until(hunt, s, none, 0.1f).there >= 0 && until(hunt, s, any, 5).step == T::Move);  // (left: its own lines)
    CHECK(until(hunt, crane, none, 0.1f).there >= 0 && until(hunt, crane, any, 5).step == T::Crane);
    crane.did = T::bit(T::Crane);
    CHECK(until(hunt, crane, [](const T::Show& x) { return x.done; }, 2).done);
    crane.did = 0;
    CHECK(until(hunt, crane, none, 2).there >= 0 && (hunt.told(false) & T::bit(T::Crane)));
    CHECK(until(hunt, crane, any, 10).there < 0);  // (told: nothing more there)
    T own_hunt;
    own_hunt.start(0, 0);
    crane.direct = false;
    CHECK(until(own_hunt, crane, any, 5).there < 0);
    // Again.
    t.again();
    CHECK(t.told(false) == 0 && until(t, s, any, 5).step == T::Move);
}

void test_rub() {
    using ph::direct::Rub;
    const auto runs = [](auto move, int frames) {  // (the frames it rubs, of so many)
        Rub r;
        int fast = 0;
        for (int i = 0; i < frames; i++) {
            const auto [lx, ly, rx, ry, press] = move(i);
            r.frame(lx, ly, rx, ry, press);
            fast += r.fast();
        }
        return fast;
    };
    using At = std::tuple<float, float, float, float, bool>;
    const float tau = 6.2831853f;
    // At rest, with a stick that trembles or drifts a little: not.
    CHECK(runs([](int) { return At{0, 0, 0, 0, false}; }, 300) == 0);
    CHECK(runs([](int i) { return At{i % 2 * 0.02f, 0.1f, 0, i % 3 * 0.015f, false}; }, 300) == 0);
    CHECK(runs([](int) { return At{0, 0.2f, 0.2f, 0, false}; }, 300) <= 10);  // (as they come there)
    // Either stick: to and fro, round, slowly, half the way, or just held; a button over and over.
    for (const bool left : {true, false}) {
        const auto one = [left](float x, float y) { return left ? At{x, y, 0, 0, false} : At{0, 0, x, y, false}; };
        CHECK(runs([&](int i) { return one(std::sin(float(i) * tau / 12), 0); }, 120) > 110);
        CHECK(runs([&](int i) { return one(std::sin(float(i) * tau / 30), 0); }, 120) > 105);
        CHECK(runs([&](int i) { return one(0.8f * std::sin(float(i) * tau / 40), 0.8f * std::cos(float(i) * tau / 40)); }, 120) > 110);
        CHECK(runs([&](int i) { return one(0.45f * std::sin(float(i) * tau / 20), 0); }, 120) > 100);
        CHECK(runs([&](int) { return one(0, 1); }, 120) > 110);
        CHECK(runs([&](int i) { return one(i / 8 % 2 ? 1.0f : -1.0f, 0); }, 120) > 110);  // (keys)
    }
    CHECK(runs([](int i) { return At{0, 0, 0, 0, i % 8 == 0}; }, 120) > 110);
    // And it ends soon after.
    Rub r;
    for (int i = 0; i < 60; i++) r.frame(i % 2 ? 1.0f : -1.0f, 0, 0, 0, false);
    for (int i = 0; i < 60; i++) r.frame(0, 0, 0, 0, false);
    CHECK(!r.fast());
}

void test_start_hold() {
    using ph::StartHold;
    StartHold s;
    uint64_t now = 5000;
    const auto run = [&](bool held, bool mine, uint64_t ms) {  // (a turn every 4 ms: how long Start was the game's, how often the menu)
        std::pair<int, int> out{0, 0};
        for (const uint64_t end = now + ms; now < end; now += 4) {
            const StartHold::Out o = s.update(held, mine, now);
            out.first += o.start, out.second += o.menu;
        }
        return out;
    };
    CHECK(run(false, true, 200) == std::pair(0, 0));
    // Pressed: the game's when it is let go, long enough for it to hear.
    CHECK(run(true, true, 80) == std::pair(0, 0));
    std::pair<int, int> got = run(false, true, 400);
    CHECK(got.second == 0 && got.first * 4 >= int(StartHold::kTap) - 8 && got.first * 4 <= int(StartHold::kTap) + 8);
    // Held: the menu, once, and not the game's; nor when it is let go.
    got = run(true, true, StartHold::kHold + 1500);
    CHECK(got == std::pair(0, 1));
    CHECK(run(false, true, 400) == std::pair(0, 0));
    // Almost: the game's.
    CHECK(run(true, true, StartHold::kHold - 100) == std::pair(0, 0));
    CHECK(run(false, true, 400).first > 0);
    // The menu opens by something else while it is held: nothing of it afterwards.
    run(true, true, 300);
    CHECK(run(true, false, 3000) == std::pair(0, 0) && run(true, true, 3000) == std::pair(0, 0) && run(false, true, 300) == std::pair(0, 0));
    // Pressed under the menu, let go after: not the game's. And then as ever.
    run(true, false, 100);
    CHECK(run(false, true, 300) == std::pair(0, 0));
    run(true, true, 60);
    CHECK(run(false, true, 300).first > 0);
}

void test_pointer_asked() {
    using ph::Pointer;
    const auto run = [](Pointer& p, const Pointer::In& in, int frames) {
        Pointer::Out o;
        for (int i = 0; i < frames; i++) o = p.frame(in);
        return o;
    };
    // Pushed all the way out of a place and into the next, and let go and pushed again: the left stick is nobody's there.
    Pointer p;
    Pointer::In in;
    in.ly = 1, in.walking = in.control = true;
    CHECK(!run(p, in, 60).shown);
    in.control = false;
    for (const bool faded : {false, true, false}) {
        in.faded = faded;
        for (const float push : {1.0f, 0.0f, -1.0f}) {
            in.ly = push;
            CHECK(!run(p, in, 80).shown);
        }
    }
    // Nor does Act bring it (it goes on with the talk).
    in.ly = 0, in.press = in.held = true;
    Pointer::Out o = run(p, in, 1);
    CHECK(!o.shown && !o.took && !o.touching);
    in.press = in.held = false;
    // The game waits for the stylus: the left stick moves it, once let go; not if it was pushed all along.
    in.ly = 1, in.asked = true;
    CHECK(!run(p, in, 200).shown);
    in.ly = 0, run(p, in, 1), in.ly = -1;
    o = run(p, in, 10);
    CHECK(o.shown && o.y < 96 && o.x == 128);
    // (pushed by chance as a menu comes: not yet)
    Pointer q;
    in.asked = false, in.ly = 0, run(q, in, 30), in.asked = true, run(q, in, 5), in.ly = 1;
    CHECK(!run(q, in, 100).shown);
    // Act brings it too, where it was, and then touches.
    in.ly = 0, in.press = in.held = true;
    o = run(q, in, 1);
    CHECK(o.shown && o.took && !o.touching && o.x == 128 && o.y == 96);
    in.press = false;
    CHECK(!run(q, in, 3).touching);
    in.held = false, run(q, in, 3);
    in.press = in.held = true;
    o = run(q, in, 1);
    CHECK(o.took && o.touching);
    in.press = in.held = false;
    // What asked is over: it goes at once, by itself.
    run(q, in, 2);
    in.asked = false;
    CHECK(!run(q, in, 1).shown);
    in.asked = true;
    CHECK(!run(q, in, 60).shown);
    // As it fades nothing of it is seen nor touched.
    in.rx = 1;
    CHECK(run(q, in, 5).shown);
    in.faded = in.press = in.held = true;
    o = run(q, in, 1);
    CHECK(!o.shown && !o.took && !o.touching);
    in.faded = in.press = in.held = false, in.rx = 0;
    CHECK(!run(q, in, 1).shown);
    // The right one, where nothing asks for it: only if it is meant, and then till that is over.
    Pointer r;
    Pointer::In right;
    right.rx = 1;
    CHECK(!run(r, right, Pointer::kInsist - 1).shown);
    right.rx = 0, run(r, right, 1), right.rx = 1;
    CHECK(!run(r, right, Pointer::kInsist - 1).shown);
    CHECK(run(r, right, 2).shown);
    right.rx = 0;
    CHECK(run(r, right, 60).shown);
    right.press = right.held = true;
    o = run(r, right, 1);
    CHECK(o.took && o.touching);
    right.press = right.held = false;
    right.faded = true;
    run(r, right, 10), right.faded = false;
    CHECK(!run(r, right, 1).shown);
    right.rx = 1, right.faded = true;
    CHECK(!run(r, right, 200).shown);
    // While Link takes orders it is there at once; a talk that begins takes it away.
    Pointer l;
    right = {};
    right.rx = 1, right.control = true;
    CHECK(run(l, right, 1).shown);
    right.rx = 0, right.control = false;
    CHECK(!run(l, right, 1).shown);
}

void test_pointer_leash() {
    using ph::Pointer;
    Pointer p;
    Pointer::In in;
    in.asked = true, in.speed = ph::kAimSpeeds - 1;
    p.place(60, 70);
    in.press = in.held = true;
    Pointer::Out o = p.frame(in);
    CHECK(o.shown && !o.touching && o.x == 60 && o.y == 70);  // (it comes where it was placed)
    in.press = in.held = false, p.frame(in);
    in.press = in.held = true, p.frame(in), in.press = false;
    // A route drawn, its pen slower: it stays by it, the way it was pushed; as long as it is drawn.
    in.rx = 1, in.leash = true, in.hx = 60, in.hy = 70;
    for (int i = 0; i < 60; i++) {
        o = p.frame(in);
        CHECK(o.touching && o.x <= in.hx + Pointer::leash(in.speed) + 0.01f && o.x > in.hx && std::abs(o.y - 70) < 0.01f);
        if (i < 20) in.hx += 4;
    }
    CHECK(o.x > 149);
    in.rx = 0, in.ry = -1;  // (along the rocks that hold it)
    for (int i = 0; i < 30; i++) o = p.frame(in);
    CHECK(std::hypot(o.x - in.hx, o.y - in.hy) <= Pointer::leash(in.speed) + 0.01f && o.y < 62);
    in.leash = false;
    for (int i = 0; i < 10; i++) o = p.frame(in);
    CHECK(o.y < 50);
    // Only a press: it stays where it was put down, till it is let go.
    in.still = true, in.ry = 1;
    const float px = o.x, py = o.y;
    for (int i = 0; i < 30; i++) {
        o = p.frame(in);
        CHECK(o.touching && o.x == px && o.y == py);
    }
    in.held = false;
    for (int i = 0; i < 10; i++) o = p.frame(in);
    CHECK(!o.touching && o.y > py + 5);
    in.still = false;
    // Not touching: where it likes.
    in.held = false, in.leash = true, in.ry = 0, in.rx = -1;
    for (int i = 0; i < 40; i++) o = p.frame(in);
    CHECK(!o.touching && o.x < 60);
    // The sea chart: Act draws from its pen at once, the pointer not seen yet; it goes as far ahead as its speed says.
    Pointer chart;
    Pointer::In c;
    c.asked = c.pen = true, c.hx = 40, c.hy = 127;
    chart.place(200, 20);
    c.press = c.held = true;
    o = chart.frame(c);
    CHECK(o.took && o.touching && o.shown && o.x == 40 && o.y == 127);
    c.press = false, c.leash = true, c.rx = 1;
    for (int i = 0; i < 30; i++) o = chart.frame(c);
    CHECK(o.touching && std::abs(o.x - 40 - Pointer::leash(c.speed)) < 0.01f);
    CHECK(Pointer::leash(0) < Pointer::leash(ph::kAimNormal) && Pointer::leash(ph::kAimNormal) > 10);
    // Without its pen, Act only brings it.
    Pointer menu;
    c.pen = c.leash = false, c.rx = 0, c.press = true;
    CHECK(!menu.frame(c).touching);
}

void test_pointer() {
    using ph::Pointer;
    Pointer p;
    Pointer::In in;
    in.control = true;
    CHECK(!p.frame(in).shown);
    in.press = in.held = true;  // (not to be seen: Act is Link's)
    Pointer::Out o = p.frame(in);
    CHECK(!o.took && !o.touching);
    in.press = in.held = false;
    in.rx = 1;
    for (int i = 0; i < 10; i++) o = p.frame(in);
    CHECK(o.shown && o.x > 140 && o.y == 96 && !o.touching);
    in.rx = 0.1f;  // (the dead zone)
    const float x = o.x;
    CHECK(p.frame(in).x == x);
    in.rx = 0;
    in.press = in.held = true;
    o = p.frame(in);
    CHECK(o.took && o.touching);
    in.press = false;
    in.walking = true;  // (touching, it stays)
    o = p.frame(in);
    CHECK(!o.took && o.touching && o.shown);
    in.held = false;
    o = p.frame(in);
    CHECK(!o.touching);
    CHECK(!p.frame(in).shown);  // (he walks)
    // In a menu the stick that walks does not hide it; at rest, after a while.
    in.control = false, in.asked = true, in.rx = 0.5f;
    p.frame(in);
    in.rx = 0;
    CHECK(p.frame(in).shown);
    for (int i = 0; i < Pointer::kShown + 5; i++) o = p.frame(in);
    CHECK(o.shown);
    for (int i = 0; i < Pointer::kShownWaiting; i++) o = p.frame(in);
    CHECK(!o.shown);
    // Never off the screen: the wide one.
    in.extra = 43, in.rx = -1, in.ry = -1;
    for (int i = 0; i < 400; i++) o = p.frame(in);
    CHECK(o.x == -43 && o.y == 0);
    in.rx = in.ry = 1;
    for (int i = 0; i < 400; i++) o = p.frame(in);
    CHECK(o.x == 298 && o.y == 191);
    in.extra = 0, in.rx = in.ry = 0;
    CHECK(p.frame(in).x == 255);
    float was = 0;  // (so fast as the player likes)
    for (int speed = 0; speed < ph::kAimSpeeds; speed++) {
        in.speed = speed, in.rx = -1;
        for (int i = 0; i < 600; i++) p.frame(in);
        in.rx = 1;
        for (int i = 0; i < 20; i++) o = p.frame(in);
        CHECK(o.x > was + 5);
        was = o.x;
        in.rx = 0;
    }
    p.hide();
    CHECK(!p.frame(in).shown);
}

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
    test_direct_keys();
    test_direct_rules();
    test_item_aim();
    test_hook_caught();
    test_hammer_again();
    test_pointer();
    test_bomb();
    test_cursor();
    test_crane();
    test_fish();
    test_helm();
    test_tutorial();
    test_pointer_asked();
    test_pointer_leash();
    test_rub();
    test_start_hold();
    std::printf("test_controls: OK\n");
    return 0;
}
