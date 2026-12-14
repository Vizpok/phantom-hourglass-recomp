// The Controls page (controls_page.hpp): its text helpers (the ROM font, with arrows 0x81-0x84 drawn by hand), key caps,
// the names of keys, gamepad buttons and actions in either language, the page's input (keys, gamepad, mouse) and its
// layout and drawing. Layout is in the design's pixels (1600 x 900, Frame::u). Draws with GlPresenter (gl_present.hpp);
// reads and changes MenuState (menu.hpp) and its Controls (controls.hpp).
#include "controls_page.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <utility>
#include <vector>

#include "gl_present.hpp"
#include "menu.hpp"

namespace ph {

namespace {

// The menu's colours ("Mar de noche", menu.cpp), and the keys'.
constexpr uint32_t kPanel = 0xE00A1224, kRow = 0xFF1C2C4E, kRowOff = 0xFF121C34, kAccent = 0xFFD6B468, kWhite = 0xFFF4EFE0,
                   kText = 0xFFD8DCE8, kBright = 0xFFFFF0BE, kHint = 0xFF8C9CBC, kOff = 0xFF56647E, kDanger = 0xFF9E3A3A,
                   kGoldLine = 0xFFD6B468, kGoldDeep = 0xFF96783C, kDark = 0xFF141008, kChosen = 0x3AC08A30,
                   kKeyFace = 0xFF1A2A4C, kPadFace = 0xFF22204A, kPadRim = 0xFF7C86C8, kScreen = 0xFF0A1224;

constexpr float kBox = 16.0f, kMiddle = 8.0f;  // the letters' box, and its capitals' middle, font pixels
constexpr float kArrow = 9.0f;                 // an arrow's advance

// What set_key_label() and set_pad_style() set (main.cpp: the keyboard's layout, the gamepad connected), guarded.
std::mutex g_labels_mutex;
std::array<std::string, size_t(SDL_SCANCODE_COUNT)> g_labels;
std::atomic<PadStyle> g_pad_style{PadStyle::Xbox};

// ---- letters and arrows ---------------------------------------------------------------------------------------------
bool is_arrow(char c) { return c >= '\x81' && c <= '\x84'; }

// How wide `s` is at `scale`: the ROM font's letters, and kArrow for each arrow.
float width(const GlPresenter& gl, float scale, const std::string& s) {
    float w = 0;
    for (size_t i = 0; i < s.size();) {
        if (is_arrow(s[i])) {
            w += kArrow * scale, i++;
            continue;
        }
        const size_t from = i;
        while (i < s.size() && !is_arrow(s[i])) i++;
        w += gl.rom_text_width(scale, s.substr(from, i - from));
    }
    return w;
}

// An arrow as the letters are: seven pixels of theirs each way.
void arrow(GlPresenter& gl, float x, float y, float scale, char which, uint32_t argb) {
    static constexpr int kRuns[7][2] = {{3, 4}, {2, 5}, {1, 6}, {0, 7}, {2, 5}, {2, 5}, {2, 5}};   // up: a row's pixels
    static constexpr int kSide[7][2] = {{3, 4}, {2, 4}, {1, 7}, {0, 7}, {1, 7}, {2, 4}, {3, 4}};  // to the left
    const bool up = which == '\x81', down = which == '\x82', right = which == '\x84';
    for (int r = 0; r < 7; r++) {
        const int* run = up || down ? kRuns[down ? 6 - r : r] : kSide[r];
        const int a = right ? 7 - run[1] : run[0], b = right ? 7 - run[0] : run[1];
        gl.fill({x + (1.0f + float(a)) * scale, y + (5.0f + float(r)) * scale, float(b - a) * scale, scale}, argb);
    }
}

// `s` with its top left at (x, y), on whole pixels; returns how wide it was.
float put(GlPresenter& gl, float x, float y, float scale, const std::string& s, uint32_t argb) {
    x = std::round(x), y = std::round(y);
    const float from_x = x;
    for (size_t i = 0; i < s.size();) {
        if (is_arrow(s[i])) {
            arrow(gl, x, y, scale, s[i], argb);
            x += kArrow * scale, i++;
            continue;
        }
        const size_t from = i;
        while (i < s.size() && !is_arrow(s[i])) i++;
        x += gl.rom_text(x, y, scale, s.substr(from, i - from), argb);
    }
    return x - from_x;
}
// With its shadow, its capitals' middle at `cy`.
void write(GlPresenter& gl, float x, float cy, float scale, const std::string& s, uint32_t argb) {
    const float y = cy - kMiddle * scale;
    put(gl, x + scale * 0.5f, y + scale * 0.75f, scale, s, 0xB0000000);
    put(gl, x, y, scale, s, argb);
}
// `scale`, or smaller so that `s` fits in `room` pixels; centred: written with its middle at cx.
float fitted(const GlPresenter& gl, float scale, const std::string& s, float room) {
    return std::min(scale, scale * room / std::max(1.0f, width(gl, scale, s)));
}
void centred(GlPresenter& gl, float cx, float cy, float scale, const std::string& s, uint32_t argb) {
    write(gl, cx - width(gl, scale, s) / 2, cy, scale, s, argb);
}
// (a size larger where that fits: whole scales, so the letters' pixels stay all the same size)
float larger(const GlPresenter& gl, float scale, const std::string& s, float room) {
    return width(gl, scale + 1, s) <= room ? scale + 1 : fitted(gl, scale, s, room);
}

// ---- boxes, keys ----------------------------------------------------------------------------------------------------
// A box with its corners cut, by `n` pixels in `steps` steps.
void cut(GlPresenter& gl, const Rect& r, float n, int steps, uint32_t argb) {
    const float m = n * float(steps);
    if (r.w <= 2 * m || r.h <= 2 * m) return gl.fill(r, argb);
    gl.fill({r.x + m, r.y, r.w - 2 * m, r.h}, argb);
    for (int i = 0; i < steps; i++) {
        const float x = float(i) * n, y = float(steps - i) * n;
        gl.fill({r.x + x, r.y + y, n, r.h - 2 * y}, argb);
        gl.fill({r.x + r.w - x - n, r.y + y, n, r.h - 2 * y}, argb);
    }
}

// A frame `t` thick just inside `r`.
void outline(GlPresenter& gl, const Rect& r, float t, uint32_t argb) {
    gl.fill({r.x, r.y, r.w, t}, argb);
    gl.fill({r.x, r.y + r.h - t, r.w, t}, argb);
    gl.fill({r.x, r.y + t, t, r.h - 2 * t}, argb);
    gl.fill({r.x + r.w - t, r.y + t, t, r.h - 2 * t}, argb);
}

// A cap's width for `name`: its letters and some room, at least square (kBox).
float key_width(const GlPresenter& gl, float scale, const std::string& name) {
    return std::round(std::max(kBox * scale, width(gl, scale, name) + 9.0f * scale));
}


// How a cap is drawn: as it is; lit (pushed, or done); greyed letters.
enum class Look { Plain, Lit, Locked };
// What a cap is drawn as: a key; a gamepad's button, rounder and of another colour; an Xbox gamepad's face buttons round
// and of their own colours (its letters are on the DS's and on keys too).
struct Cap {
    bool pad = false;
    uint32_t face = 0;  // its colour (0: what it is drawn as without one)
};
Cap cap_of(const Binding& b);
// A key with its name; pushed, it is lit.
void key_cap(GlPresenter& gl, Rect r, float scale, const std::string& name, const Cap& cap, Look look) {
    const bool pad = cap.pad;
    if (cap.face && look != Look::Lit) {  // (round, with a light rim and a shade under it)
        r = {std::round(r.x), std::round(r.y), std::round(r.w), std::round(r.h)};
        const float n = std::max(1.0f, std::round(scale * 0.75f)), rim = std::max(1.0f, std::round(scale * 0.5f));
        const auto mixed = [&](int to, int part) {
            uint32_t out = 0xFF000000u;
            for (const int sh : {16, 8, 0}) {
                const int v = int(cap.face >> sh & 0xFF);
                out |= uint32_t(v + (to - v) * part / 100) << sh;
            }
            return out;
        };
        cut(gl, r, n, 5, mixed(255, 45));
        cut(gl, {r.x + rim, r.y + rim, r.w - 2 * rim, r.h - 2 * rim}, n, 4, mixed(0, 28));
        cut(gl, {r.x + rim, r.y + rim, r.w - 2 * rim, r.h - 2 * rim - n}, n, 4, cap.face);
        put(gl, r.x + (r.w - width(gl, scale, name)) / 2, r.y + r.h / 2 - kMiddle * scale, scale, name, kWhite);
        return;
    }
    r = {std::round(r.x), std::round(r.y), std::round(r.w), std::round(r.h)};
    const float n = std::max(1.0f, std::round(scale)), rim = std::max(1.0f, std::round(scale * 0.5f));
    const bool lit = look == Look::Lit;
    cut(gl, r, n, pad ? 2 : 1, lit ? kBright : pad ? kPadRim : kGoldDeep);
    const Rect in{r.x + rim, r.y + rim, r.w - 2 * rim, r.h - 2 * rim};
    cut(gl, in, n, pad ? 2 : 1, lit ? kAccent : pad ? kPadFace : kKeyFace);
    if (!pad && !lit) gl.fill({in.x + n, in.y + in.h - n, in.w - 2 * n, n}, 0x70000000);  // (the key's front)
    const float s = fitted(gl, scale, name, r.w - 5.0f * scale);
    put(gl, r.x + (r.w - width(gl, s, name)) / 2, r.y + r.h / 2 - kMiddle * s, s, name,
        lit ? kDark : look == Look::Locked ? kHint : kWhite);
}

// A choice of some: the chosen one golden.
void choice_box(GlPresenter& gl, const Rect& r, float scale, const std::string& name, bool chosen, uint32_t face = kRow) {
    const float n = std::max(1.0f, std::round(scale)), rim = std::max(1.0f, std::round(scale * 0.5f));
    cut(gl, r, n, 1, chosen ? kBright : kGoldDeep);
    cut(gl, {r.x + rim, r.y + rim, r.w - 2 * rim, r.h - 2 * rim}, n, 1, chosen ? kAccent : face);
    const float s = fitted(gl, scale, name, r.w - 6.0f * scale);
    put(gl, r.x + (r.w - width(gl, s, name)) / 2, r.y + r.h / 2 - kMiddle * s, s, name, chosen ? kDark : kWhite);
}

// The chosen line, as the pause page's.
void chosen_bar(GlPresenter& gl, const Rect& r, float t, bool danger = false) {
    gl.fill(r, danger ? 0x4C9E3A3A : kChosen);
    gl.fill({r.x, r.y, r.w, t}, danger ? kDanger : kGoldDeep);
    gl.fill({r.x, r.y + r.h - t, r.w, t}, danger ? kDanger : kGoldDeep);
}

// The fairy, its middle at (cx, cy) and as high as `h` pixels.
void fairy(GlPresenter& gl, const MenuArt& art, float cx, float cy, float scale, float u) {
    const SpriteRect& f = art.fairy[size_t(int(art.seconds * 7.0f) & 1)];
    if (f.w <= 0) return gl.diamond(cx, cy, 7.0f * u, kGoldLine, kGoldDeep);
    const float w = float(f.w) * scale, h = float(f.h) * scale;
    cy += std::sin(art.seconds * 3.2f) * 3.0f * u;
    gl.soft_shadow({cx - w * 0.15f, cy - h * 0.15f, w * 0.3f, h * 0.3f}, w * 0.7f, 0x508CD8FF);  // (its light)
    gl.sprite(f, {std::round(cx - w / 2), std::round(cy - h / 2), w, h}, false, 0);
}

}  // namespace

// The public caps (controls_page.hpp): a cap kBox high, its middle at cy.
float cap_width(const GlPresenter& gl, float scale, const std::string& name) { return key_width(gl, scale, name); }
void draw_cap(GlPresenter& gl, float x, float cy, float scale, const std::string& name, const Binding& b, bool lit) {
    key_cap(gl, {x, cy - kBox * scale / 2, key_width(gl, scale, name), kBox * scale}, scale, name, cap_of(b), lit ? Look::Lit : Look::Plain);
}

float plain_cap(GlPresenter& gl, float x, float cy, float scale, const std::string& name, bool pad) {
    const float w = key_width(gl, scale, name);
    key_cap(gl, {x, cy - kBox * scale / 2, w, kBox * scale}, scale, name, Cap{pad, 0}, Look::Plain);
    return w;
}

namespace {
// The DS's picture for a name, the font's character for it (0x90-0x96: A, B, X, Y, L, R, the cross); 0: none.
// (PlayStation's names are of other buttons: "X" there is the cross.)
int ds_picture(const std::string& name, bool pad) {
    if (!pad || g_pad_style.load() == PadStyle::PlayStation) return name == "\x83" || name == "\x84" ? 0x96 : 0;
    static const std::pair<const char*, int> kNames[] = {{"A", 0x90}, {"B", 0x91}, {"X", 0x92}, {"Y", 0x93}, {"L", 0x94}, {"LB", 0x94},
                                                         {"R", 0x95}, {"RB", 0x95}, {"\x83", 0x96}, {"\x84", 0x96}};
    for (const auto& [n, c] : kNames)
        if (name == n) return c;
    return 0;
}
constexpr uint32_t kDsFace = 0xFFF2F2F0, kDsInk = 0xFF3A4048, kDsLit = 0xFFFFC828;
}  // namespace

float ds_cap_width(const GlPresenter& gl, float scale, const std::string& name, bool pad) {
    const float n = std::max(1.0f, std::round(scale * kBox / 11.0f));  // (the pictures: 11 of the font's pixels)
    if (ds_picture(name, pad)) return 13.0f * n;  // (and its ink round it)
    return std::round(std::max(kBox * scale, width(gl, scale, name) + 9.0f * scale));
}

float ds_cap(GlPresenter& gl, float x, float cy, float scale, const std::string& name, bool pad) {
    x = std::round(x), cy = std::round(cy);
    if (const int c = ds_picture(name, pad)) {
        const float n = std::max(1.0f, std::round(scale * kBox / 11.0f)), y = cy - std::round(8.5f * n);  // (rows 3-13 of 16)
        x += n;  // (its ink's line, to the left)
        const std::string s(1, char(c));
        gl.rom_text(x, y + 2 * n, n, s, 0x90000000);  // (its shade, and round it a line of ink, as the DS's own are)
        for (const auto& [dx, dy] : {std::pair{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}})
            gl.rom_text(x + dx * n, y + dy * n, n, s, kDsInk);
        // under the letter, which is a hole in the picture, its ink: a box inside its round
        if (c <= 0x93) gl.fill({x + 2 * n, y + 4 * n, 7 * n, 9 * n}, kDsInk);
        else if (c <= 0x95) gl.fill({x + 4 * n, y + 6 * n, 5 * n, 6 * n}, kDsInk);
        gl.rom_text(x, y, n, s, kDsFace);
        if (c == 0x96) {  // the cross: its middle, and the arm that is meant lit
            gl.fill({x + 5 * n, y + 8 * n, n, n}, kDsInk);
            gl.fill({x + (name == "\x83" ? 0.0f : 7.0f) * n, y + 7 * n, 4 * n, 3 * n}, kDsLit);
        }
        return 13.0f * n;
    }
    const float w = ds_cap_width(gl, scale, name, pad), h = std::round(kBox * scale), top = cy - std::round(h / 2);
    const float n = std::max(1.0f, std::round(scale)), rim = std::max(1.0f, std::round(scale * 0.5f));
    cut(gl, {x, top + n, w, h}, n, 3, 0xA0000000);
    cut(gl, {x, top, w, h}, n, 3, kDsInk);
    cut(gl, {x + rim, top + rim, w - 2 * rim, h - 2 * rim}, n, 3, kDsFace);
    const float s = fitted(gl, scale, name, w - 5.0f * scale);
    put(gl, x + (w - width(gl, s, name)) / 2, cy - kMiddle * s, s, name, kDsInk);
    return w;
}

namespace {
// ---- names ----------------------------------------------------------------------------------------------------------
const std::string kUpDown[] = {"\x81", "\x82", "\x83", "\x84"};

// A key's name: what set_key_label() gave it, else its letter, digit or name (in the menu's language).
std::string key_name(int sc) {
    {
        std::lock_guard<std::mutex> lock(g_labels_mutex);
        if (sc >= 0 && sc < SDL_SCANCODE_COUNT && !g_labels[size_t(sc)].empty()) return g_labels[size_t(sc)];
    }
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return std::string(1, char('A' + sc - SDL_SCANCODE_A));
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_0) return std::string(1, "1234567890"[sc - SDL_SCANCODE_1]);
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return "F" + std::to_string(sc - SDL_SCANCODE_F1 + 1);
    if (sc >= SDL_SCANCODE_F13 && sc <= SDL_SCANCODE_F24) return "F" + std::to_string(sc - SDL_SCANCODE_F13 + 13);
    if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_0) return std::string("Num ") + "1234567890"[sc - SDL_SCANCODE_KP_1];
    switch (sc) {
        case SDL_SCANCODE_RETURN: return "Enter";
        case SDL_SCANCODE_ESCAPE: return "Esc";
        case SDL_SCANCODE_BACKSPACE: return tr("Backspace", "Retroceso");
        case SDL_SCANCODE_TAB: return "Tab";
        case SDL_SCANCODE_SPACE: return tr("Space", "Espacio");
        case SDL_SCANCODE_MINUS: return "-";
        case SDL_SCANCODE_EQUALS: return "=";
        case SDL_SCANCODE_LEFTBRACKET: return "[";
        case SDL_SCANCODE_RIGHTBRACKET: return "]";
        case SDL_SCANCODE_BACKSLASH:
        case SDL_SCANCODE_NONUSHASH: return "\\";
        case SDL_SCANCODE_SEMICOLON: return ";";
        case SDL_SCANCODE_APOSTROPHE: return "'";
        case SDL_SCANCODE_GRAVE: return "`";
        case SDL_SCANCODE_COMMA: return ",";
        case SDL_SCANCODE_PERIOD: return ".";
        case SDL_SCANCODE_SLASH: return "/";
        case SDL_SCANCODE_NONUSBACKSLASH: return "<";
        case SDL_SCANCODE_CAPSLOCK: return tr("Caps Lock", "Bloq Mayús");
        case SDL_SCANCODE_PRINTSCREEN: return tr("PrtSc", "Impr Pant");
        case SDL_SCANCODE_SCROLLLOCK: return tr("Scroll Lock", "Bloq Despl");
        case SDL_SCANCODE_PAUSE: return tr("Pause", "Pausa");
        case SDL_SCANCODE_INSERT: return "Insert";
        case SDL_SCANCODE_HOME: return tr("Home", "Inicio");
        case SDL_SCANCODE_PAGEUP: return tr("Page Up", "Re Pág");
        case SDL_SCANCODE_DELETE: return tr("Delete", "Supr");
        case SDL_SCANCODE_END: return tr("End", "Fin");
        case SDL_SCANCODE_PAGEDOWN: return tr("Page Down", "Av Pág");
        case SDL_SCANCODE_UP: return kUpDown[0];
        case SDL_SCANCODE_DOWN: return kUpDown[1];
        case SDL_SCANCODE_LEFT: return kUpDown[2];
        case SDL_SCANCODE_RIGHT: return kUpDown[3];
        case SDL_SCANCODE_NUMLOCKCLEAR: return tr("Num Lock", "Bloq Num");
        case SDL_SCANCODE_KP_DIVIDE: return "Num /";
        case SDL_SCANCODE_KP_MULTIPLY: return "Num *";
        case SDL_SCANCODE_KP_MINUS: return "Num -";
        case SDL_SCANCODE_KP_PLUS: return "Num +";
        case SDL_SCANCODE_KP_ENTER: return "Num Enter";
        case SDL_SCANCODE_KP_PERIOD: return "Num .";
        case SDL_SCANCODE_APPLICATION: return tr("Menu key", "Tecla menú");
        case SDL_SCANCODE_LCTRL: return tr("Left Ctrl", "Ctrl izq.");
        case SDL_SCANCODE_RCTRL: return tr("Right Ctrl", "Ctrl der.");
        case SDL_SCANCODE_LSHIFT: return tr("Left Shift", "Shift izq.");
        case SDL_SCANCODE_RSHIFT: return tr("Right Shift", "Shift der.");
        default: return tr("Key ", "Tecla ") + std::to_string(sc);
    }
}

// A gamepad button's name as written on the gamepad of the style set (SDL_GamepadButton `b`).
std::string pad_button_name(int b) {
    const PadStyle style = g_pad_style.load();
    const auto by = [style](const char* xbox, const char* ps, const char* nintendo) -> std::string {
        return style == PadStyle::Xbox ? xbox : style == PadStyle::PlayStation ? ps : nintendo;
    };
    const std::string cross = tr("D-pad ", "Cruceta ");
    switch (b) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return by("A", "X", "B");
        case SDL_GAMEPAD_BUTTON_EAST: return style == PadStyle::PlayStation ? tr("Circle", "Círculo") : by("B", "", "A");
        case SDL_GAMEPAD_BUTTON_WEST: return style == PadStyle::PlayStation ? tr("Square", "Cuadro") : by("X", "", "Y");
        case SDL_GAMEPAD_BUTTON_NORTH: return style == PadStyle::PlayStation ? tr("Triangle", "Triángulo") : by("Y", "", "X");
        case SDL_GAMEPAD_BUTTON_BACK: return by("View", "Share", "-");
        case SDL_GAMEPAD_BUTTON_GUIDE: return by("Xbox", "PS", "Home");
        case SDL_GAMEPAD_BUTTON_START: return by("Start", "Options", "+");  // (the game has a Menu of its own on its screen)
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "L3";
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "R3";
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return by("LB", "L1", "L");
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return by("RB", "R1", "R");
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return cross + kUpDown[0];
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return cross + kUpDown[1];
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return cross + kUpDown[2];
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return cross + kUpDown[3];
        default: return tr("Button ", "Botón ") + std::to_string(b);
    }
}

// A binding's cap: a gamepad's or a key's; the face buttons in their own colours with the Xbox style.
Cap cap_of(const Binding& b) {
    Cap cap{b.on_pad(), 0};
    if (b.kind != Binding::Button || g_pad_style.load() != PadStyle::Xbox) return cap;
    switch (b.code) {
        case SDL_GAMEPAD_BUTTON_SOUTH: cap.face = 0xFF2F8A3C; break;
        case SDL_GAMEPAD_BUTTON_EAST: cap.face = 0xFFB4343A; break;
        case SDL_GAMEPAD_BUTTON_WEST: cap.face = 0xFF2C68B4; break;
        case SDL_GAMEPAD_BUTTON_NORTH: cap.face = 0xFFB08A18; break;
        default: break;
    }
    return cap;
}

// A half axis's name (Binding::code: axis * 2, + 1 positive): a trigger, or a stick and an arrow.
std::string axis_name(int code) {
    const PadStyle style = g_pad_style.load();
    const int axis = code / 2;
    if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) return style == PadStyle::Xbox ? "LT" : style == PadStyle::PlayStation ? "L2" : "ZL";
    if (axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) return style == PadStyle::Xbox ? "RT" : style == PadStyle::PlayStation ? "R2" : "ZR";
    const bool y = (axis & 1) != 0, positive = (code & 1) != 0;
    return (axis < 2 ? tr("L stick ", "Stick izq. ") : tr("R stick ", "Stick der. ")) + kUpDown[(y ? 0 : 2) + (positive ? 1 : 0)];
}

// An action's name in its group of the advanced page.
std::string line_name(Action a) {
    switch (a) {
        case Action::A: return "A";
        case Action::B: return "B";
        case Action::X: return "X";
        case Action::Y: return "Y";
        case Action::L: return "L";
        case Action::R: return "R";
        case Action::Start: return "Start";
        case Action::Select: return "Select";
        case Action::Up: return tr("D-pad ", "Cruceta ") + kUpDown[0];
        case Action::Down: return tr("D-pad ", "Cruceta ") + kUpDown[1];
        case Action::Left: return tr("D-pad ", "Cruceta ") + kUpDown[2];
        case Action::Right: return tr("D-pad ", "Cruceta ") + kUpDown[3];
        case Action::LinkUp: return "Link " + kUpDown[0];
        case Action::LinkDown: return "Link " + kUpDown[1];
        case Action::LinkLeft: return "Link " + kUpDown[2];
        case Action::LinkRight: return "Link " + kUpDown[3];
        case Action::Shout: return tr("Shout", "Gritar");
        case Action::Blow: return tr("Blow", "Soplar");
        case Action::Lid: return tr("Close the lid", "Cerrar tapa");
        case Action::Swap: return tr("Swap screens", "Cambiar pantallas");
        case Action::Stack: return tr("Stack screens", "Apilar pantallas");
        case Action::Pause: return tr("Pause", "Pausa");
        case Action::Settings: return tr("Settings", "Ajustes");
        case Action::SaveState: return tr("Save state", "Guardar estado");
        case Action::LoadState: return tr("Load state", "Cargar estado");
        case Action::Continue: return tr("Continue", "Continuar");
        case Action::FastForward: return tr("Fast-forward", "Avance rápido");
        case Action::Fullscreen: return tr("Fullscreen", "Pantalla completa");
        case Action::Smooth: return tr("Smooth picture", "Imagen suave");
        case Action::Fps: return tr("FPS counter", "Ver FPS");
        case Action::Shot: return tr("Screenshot", "Captura");
        case Action::Slash: return tr("Slash", "Tajo");
        case Action::Thrust: return tr("Thrust / jump", "Estocada / salto");
        case Action::Spin: return tr("Spin attack", "Ataque circular");
        case Action::Target: return tr("Jump attack", "Ataque con salto");
        case Action::Roll: return tr("Roll", "Rodar");
        case Action::Act: return tr("Action", "Acción");
        case Action::Item: return tr("Use the item", "Usar objeto");
        case Action::Lock: return tr("Lock on", "Fijar objetivo");
        case Action::NextItem: return tr("Next item", "Objeto siguiente");
        case Action::PrevItem: return tr("Previous item", "Objeto anterior");
        default: return {};
    }
}

// What the game does with one of its buttons (the face buttons are the D-pad's mirror, for either hand).
std::string in_game(Action a) {
    switch (a) {
        case Action::A: case Action::Right: return tr("Items", "Objetos");
        case Action::Y: case Action::Left: return tr("Menu", "Menú");
        case Action::B: case Action::Down: return tr("Map down", "Bajar el mapa");
        case Action::X: case Action::Up: return tr("Map up", "Subir el mapa");
        case Action::L: case Action::R: return tr("Hold: use the item", "Mantener: usar objeto");
        case Action::Start: return tr("Pause; held: menu", "Pausa; sostener: menú");
        case Action::Select: return tr("Inventory", "Inventario");
        case Action::Thrust: return tr("Jump: enemy near", "Salto: enemigo cerca");
        case Action::Act: return tr("Talk, lift... or roll", "Hablar, alzar... o rodar");
        case Action::Item: return tr("Hold to aim", "Mantener: apuntar");
        case Action::Lock: return tr("Hold: an enemy", "Mantener: un enemigo");
        case Action::NextItem: return tr("The wheel too", "También la rueda");
        default: return {};
    }
}

// And on the simple page, shorter (its group is over it).
std::string short_name(Action a) {
    switch (a) {
        case Action::Swap: return tr("Swap", "Cambiar");
        case Action::Stack: return tr("Stack", "Apilar");
        case Action::Fullscreen: return tr("Fullscreen", "Completa");
        case Action::Smooth: return tr("Smooth", "Suave");
        case Action::Fps: return "FPS";
        case Action::SaveState: return tr("Save", "Guardar");
        case Action::LoadState: return tr("Load", "Cargar");
        case Action::FastForward: return tr("Fast", "Rápido");
        case Action::Spin: return tr("Spin", "Giro");
        case Action::Thrust: return tr("Thrust", "Estocada");
        case Action::Item: return tr("Item", "Objeto");
        case Action::Lock: return tr("Lock on", "Fijar");
        case Action::NextItem: return tr("Next item", "Siguiente");
        case Action::PrevItem: return tr("Previous", "Anterior");
        case Action::Lid: return tr("Lid", "Tapa");
        default: return line_name(a);
    }
}

// The advanced page's group heads (Line::what of a Head).
std::string group_name(int g) {
    switch (g) {
        case 0: return tr("The DS's buttons", "Botones de la DS");
        case 1: return tr("Moving Link", "Mover a Link");
        case 2: return tr("Microphone and screens", "Micrófono y pantallas");
        case 3: return tr("Game", "Partida");
        case 4: return tr("Window", "Ventana");
        case 6: return tr("What Link does", "Lo que hace Link");
        default: return tr("Assists", "Ayudas");
    }
}

using Line = ControlsPage::Line;
constexpr Line head_line(int g) { return {Line::Head, int8_t(g)}; }
constexpr Line act_line(Action a) { return {Line::Act, int8_t(a)}; }
constexpr Line help_line(int h) { return {Line::Help, int8_t(h)}; }
// The advanced page's lines with the game's own way of playing.
constexpr Line kLines[] = {
    head_line(0), act_line(Action::A), act_line(Action::B), act_line(Action::X), act_line(Action::Y), act_line(Action::L),
    act_line(Action::R), act_line(Action::Start), act_line(Action::Select), act_line(Action::Up), act_line(Action::Down),
    act_line(Action::Left), act_line(Action::Right),
    head_line(1), act_line(Action::LinkUp), act_line(Action::LinkDown), act_line(Action::LinkLeft), act_line(Action::LinkRight),
    act_line(Action::NextItem), act_line(Action::PrevItem),
    head_line(2), act_line(Action::Shout), act_line(Action::Blow), act_line(Action::Lid), act_line(Action::Swap),
    act_line(Action::Stack),
    head_line(3), act_line(Action::Pause), act_line(Action::Settings), act_line(Action::SaveState),
    act_line(Action::LoadState), act_line(Action::Continue), act_line(Action::FastForward),
    head_line(4), act_line(Action::Fullscreen), act_line(Action::Smooth), act_line(Action::Fps), act_line(Action::Shot),
    head_line(5), help_line(ControlsPage::kMovement), help_line(ControlsPage::kWasd), help_line(ControlsPage::kLetters), help_line(ControlsPage::kStick), help_line(ControlsPage::kDeadZone),
    help_line(ControlsPage::kMic), help_line(ControlsPage::kFastForward), help_line(ControlsPage::kMouse),
    help_line(ControlsPage::kTutorial), help_line(ControlsPage::kRestore)};
// (the new way's: what Link does first; its own keys are WASD already)
constexpr Line kDirectLines[] = {
    head_line(1), act_line(Action::LinkUp), act_line(Action::LinkDown), act_line(Action::LinkLeft), act_line(Action::LinkRight),
    head_line(6), act_line(Action::Slash), act_line(Action::Thrust), act_line(Action::Spin), act_line(Action::Roll),
    act_line(Action::Act), act_line(Action::Item), act_line(Action::Lock), act_line(Action::NextItem),
    act_line(Action::PrevItem),
    head_line(0), act_line(Action::A), act_line(Action::B), act_line(Action::X), act_line(Action::Y), act_line(Action::L),
    act_line(Action::R), act_line(Action::Start), act_line(Action::Select), act_line(Action::Up), act_line(Action::Down),
    act_line(Action::Left), act_line(Action::Right),
    head_line(2), act_line(Action::Shout), act_line(Action::Blow), act_line(Action::Lid), act_line(Action::Swap),
    act_line(Action::Stack),
    head_line(3), act_line(Action::Pause), act_line(Action::Settings), act_line(Action::SaveState),
    act_line(Action::LoadState), act_line(Action::Continue), act_line(Action::FastForward),
    head_line(4), act_line(Action::Fullscreen), act_line(Action::Smooth), act_line(Action::Fps), act_line(Action::Shot),
    head_line(5), help_line(ControlsPage::kMovement), help_line(ControlsPage::kAimSpeed), help_line(ControlsPage::kDrawSlow),
    help_line(ControlsPage::kDeadZone), help_line(ControlsPage::kMic),
    help_line(ControlsPage::kFastForward), help_line(ControlsPage::kMouse), help_line(ControlsPage::kTutorial), help_line(ControlsPage::kRestore)};
// Whether the left stick moves Link.
bool analog(const MenuState& s) { return s.stick || s.controls.direct; }

// Within a pixel and a half of none (a label's line that may stay straight).
bool near_edge(float v) { return std::abs(v) < 1.5f; }

}  // namespace

int ControlsPage::lines(bool direct) { return direct ? int(std::size(kDirectLines)) : int(std::size(kLines)); }
ControlsPage::Line ControlsPage::line(int i, bool direct) {
    i = std::clamp(i, 0, lines(direct) - 1);
    return direct ? kDirectLines[i] : kLines[i];
}

void set_pad_style(PadStyle style) { g_pad_style = style; }
void set_key_label(int scancode, const std::string& label) {
    if (scancode < 0 || scancode >= SDL_SCANCODE_COUNT) return;
    std::lock_guard<std::mutex> lock(g_labels_mutex);
    g_labels[size_t(scancode)] = label;
}

// (Upper case; only printable Latin-1 the font has.)
std::string key_label(uint32_t k, const RomFont& font) {
    if ((k >= 'a' && k <= 'z') || (k >= 0xE0 && k <= 0xFE && k != 0xF7)) k -= 0x20;
    if (k <= 0x20 || (k >= 0x7F && k <= 0xA0) || k > 0xFF) return {};
    if (font.ok() && !font.glyph[k].ok) return {};
    return std::string(1, char(k));
}

std::string action_name(Action a) {
    if (a == Action::A || a == Action::B || a == Action::X || a == Action::Y) return tr("Button ", "Botón ") + line_name(a);
    if (a == Action::L || a == Action::R) return tr("Shoulder ", "Gatillo ") + line_name(a);
    return line_name(a);
}

std::string binding_name(const Binding& b) {
    switch (b.kind) {
        case Binding::Key: return key_name(b.code);
        case Binding::Mouse:
            return b.code == SDL_BUTTON_RIGHT    ? tr("Right click", "Clic der.")
                   : b.code == SDL_BUTTON_MIDDLE ? tr("Middle click", "Clic medio")
                                                 : tr("Mouse ", "Ratón ") + std::to_string(b.code);
        case Binding::Button: return pad_button_name(b.code);
        case Binding::Axis: return axis_name(b.code);
        default: return {};
    }
}

// (A name with an arrow in it is one only a picture says.)
std::string key_of(const Controls& c, Action a) {
    const std::string name = binding_name(c[a][0]);
    return std::any_of(name.begin(), name.end(), is_arrow) ? std::string() : name;
}

// ---- what is chosen, and asked for -----------------------------------------------------------------------------------
void ControlsPage::open() {
    tab = kSimple, on_tabs = true;
    row = 1, col = 0, button = Action::A, under = kButtons, follow_ = true;
    close();
}

void ControlsPage::used(bool pad) {
    last_device_ = int(pad);
}

// A note in the foot for kNoteMs (`a`: the action it names, if any).
void ControlsPage::say(Note n, Action a) {
    note_ = n, note_action_ = a;
    note_until_ = now_ + kNoteMs;
}

bool ControlsPage::tick(uint64_t now) {
    now_ = now;
    bool changed = false;
    if (capturing() && now >= asked_until_) asked_ = Action::None, changed = true;
    if (note_until_ && now >= note_until_) note_until_ = 0, changed = true;
    return changed;
}

void ControlsPage::ask(Action a, int slot) {
    restore_armed_ = false, note_until_ = 0;
    if (a == Action::Pause && slot == 0) return say(Note::Reserved);
    asked_ = a, asked_slot_ = slot;
    asked_until_ = now_ + kAskMs;
}

// What was pressed while asking: Esc cancels; a key for a gamepad's slot (or the other way) is not it; else it is
// assigned (controls.hpp's rules), and a refusal or whose it was is said in the foot. Changed: s.controls is new.
ControlsPage::Result ControlsPage::capture(const Binding& b, MenuState& s) {
    if (!capturing()) return Result::None;
    const Action a = asked_;
    if (b == Binding::key(SDL_SCANCODE_ESCAPE)) {
        asked_ = Action::None;
        return Result::None;
    }
    // (the pause's first key is Esc: another is its second)
    const int slot = asked_slot_ < 0 ? (b.on_pad() ? kPadSlot : a == Action::Pause ? 1 : 0) : asked_slot_;
    if (b.on_pad() != (slot >= kPadSlot)) {  // (a gamepad's button for a key: not that)
        if (b.on_pad()) asked_ = Action::None;
        return Result::None;
    }
    if (!bindable(b)) return Result::None;  // (still waiting)
    asked_ = Action::None;
    if (b.left_stick() && analog(s)) return say(Note::StickMoves), Result::None;
    const Assigned done = assign(s.controls, a, slot, b);
    if (done.refused != Refused::No) return say(done.refused == Refused::LastPause ? Note::PauseNeeds : Note::Reserved), Result::None;
    if (done.from != Action::None && done.from != a) say(Note::TakenFrom, done.from);
    if (tab == kAdvanced)
        for (int i = 0; i < kSlotCount; i++)
            if (s.controls[a][size_t(i)] == b) col = i;
    return Result::Changed;
}

// A slot cleared (controls.hpp's clear()), or why not, in the foot.
ControlsPage::Result ControlsPage::erase(Action a, int slot, MenuState& s) {
    restore_armed_ = false;
    const Refused r = clear(s.controls, a, slot);
    if (r == Refused::No) return Result::Changed;
    say(r == Refused::LastPause ? Note::PauseNeeds : Note::Reserved);
    return Result::None;
}

// Restore all: the first time it is armed (asks again), the second it restores the defaults of the way chosen.
ControlsPage::Result ControlsPage::restore(MenuState& s) {
    if (!restore_armed_) {
        restore_armed_ = true;
        return Result::None;
    }
    restore_armed_ = false;
    s.controls = restored(s.controls);  // (of this way of playing)
    say(Note::Restored);
    return Result::Changed;
}

// A help line's label, its choices' names, and which is chosen now (-1: none of them, e.g. WASD changed in part).
ControlsPage::Choices ControlsPage::help(int what, const MenuState& s) const {
    const std::string off = tr("Off", "No"), on = tr("On", "Sí"), hold = tr("Hold", "Mantener"), toggle = tr("Toggle", "Alternar");
    switch (what) {
        case kMovement: return {tr("Movement", "Movimiento"), {"Original", tr("New", "Nuevo")}, 2, s.controls.direct ? 1 : 0};
        case kWasd: return {tr("Move with WASD", "Mover con WASD"), {off, on}, 2, wasd(s.controls) == Wasd::On ? 1 : wasd(s.controls) == Wasd::Off ? 0 : -1};
        case kLetters: {
            const Letters l = letters(s.controls);
            return {tr("Gamepad's A B X Y", "A B X Y del mando"), {tr("By place", "Por lugar"), tr("By letter", "Por letra")}, 2,
                    l == Letters::Place ? 0 : l == Letters::Letter ? 1 : -1};
        }
        case kStick: return {tr("Left stick", "Stick izq."), {tr("D-pad", "Cruceta"), tr("Analog", "Analógico")}, 2, s.stick ? 1 : 0};
        case kDeadZone:
            return {tr("Stick dead zone", "Zona muerta"), {tr("Small", "Chica"), "Normal", tr("Large", "Grande"), tr("Largest", "Muy grande")}, 4,
                    std::clamp(s.controls.dead_zone, 0, 3)};
        case kAimSpeed:
            return {tr("Aiming speed", "Velocidad al apuntar"),
                    {tr("Slowest", "Muy lenta"), tr("Slow", "Lenta"), "Normal", tr("Fast", "Rápida"), tr("Fastest", "Muy rápida")}, 5,
                    std::clamp(s.controls.aim_speed, 0, 4)};
        case kDrawSlow:  // (the game slowed while the pointer draws: as fast a stroke for it as a stylus's)
            return {tr("Hourglass time", "Tiempo del reloj"), {off, "x2", "x3", "x4"}, 4, std::clamp(s.controls.draw_slow, 0, 3)};
        case kMic: return {tr("Shout and blow", "Gritar y soplar"), {hold, toggle}, 2, s.controls.mic_toggle ? 1 : 0};
        case kFastForward: return {tr("Fast-forward", "Avance rápido"), {hold, toggle}, 2, s.controls.ff_toggle ? 1 : 0};
        case kMouse:
            return {tr("Mouse", "Ratón"), {tr("Free", "Libre"), tr("On drag", "Al tocar"), tr("Framed", "Con marco")}, 3,
                    std::clamp(s.mouse, 0, 2)};
        case kTutorial: return {"Tutorial", {tr("Show it again", "Ver otra vez")}, 1, -1};
        default: return {"", {restore_armed_ ? tr("Sure? Once more", "¿Seguro? Otra vez") : tr("Restore all", "Restaurar todo")}, 1, -1};
    }
}

// A help's choice made: into s.controls or MenuState (the stick, the mouse, the tutorial). Changed if anything did.
ControlsPage::Result ControlsPage::choose_help(int what, int choice, MenuState& s) {
    if (what != kRestore) restore_armed_ = false;
    switch (what) {
        case kMovement: return choose_way(choice == 1, s);
        case kWasd:
            if (wasd(s.controls) == (choice == 1 ? Wasd::On : Wasd::Off)) return Result::None;
            set_wasd(s.controls, choice == 1);
            break;
        case kLetters:
            if (letters(s.controls) == (choice == 1 ? Letters::Letter : Letters::Place)) return Result::None;
            if (!set_letters(s.controls, choice == 1)) {
                say(Note::PauseNeeds);
                return Result::None;
            }
            break;
        case kStick: s.stick = choice == 1; break;
        case kDeadZone: s.controls.dead_zone = choice; break;
        case kAimSpeed: s.controls.aim_speed = choice; break;
        case kDrawSlow: s.controls.draw_slow = choice; break;
        case kMic: s.controls.mic_toggle = choice == 1; break;
        case kFastForward: s.controls.ff_toggle = choice == 1; break;
        case kMouse: s.mouse = choice; break;
        case kTutorial: s.tutorial_again = true, say(Note::Tutorial); break;
        default: return restore(s);
    }
    return Result::Changed;
}

void ControlsPage::heard(const MenuState& s) {
    direct_ = s.controls.direct;
    if (int(button) >= kDsButtons && move_line_of(button, direct_) < 0) button = Action::A;
    row = std::clamp(row, 1, lines(direct_) - 1);
    if (line(row, direct_).kind == Line::Head) row++;  // (a head is never the last)
}

// The way of playing switched (each keeps its own keys); the advanced page stays on the same line in the other list.
ControlsPage::Result ControlsPage::choose_way(bool direct, MenuState& s) {
    if (s.controls.direct == direct) return Result::None;
    const Line was = line(row, direct_);
    set_direct(s.controls, direct);
    direct_ = direct;
    for (int i = 0; i < lines(direct_); i++)  // (the same line of the other's list)
        if (line(i, direct_).kind == was.kind && line(i, direct_).what == was.what) row = i;
    row = std::clamp(row, 1, lines(direct_) - 1);
    if (line(row, direct_).kind == Line::Head) row++;
    follow_ = true;
    return Result::Changed;
}

// The advanced page's chosen line moved `by` lines, over the heads; above the first, to the tabs.
void ControlsPage::move_row(int by) {
    const int step = by < 0 ? -1 : 1;
    for (int left = std::abs(by); left > 0; left--) {
        int to = row + step;
        while (to > 0 && to < lines(direct_) && line(to, direct_).kind == Line::Head) to += step;
        if (to < 1) {
            on_tabs = left == std::abs(by);  // (over the first line: the tabs)
            return;
        }
        if (to >= lines(direct_)) return;
        row = to;
    }
}

void ControlsPage::show(Action a) {
    if (tab == kSimple && !capturing() && int(a) >= 0 && (int(a) < kDsButtons || move_line_of(a, direct_) >= 0))
        button = a, on_tabs = false, under = kButtons;
}

// (West is Delete, a slot cleared; North nothing; the rest as the menu has them: menu_key_for, menu.hpp.)
SDL_Scancode ControlsPage::pad_key(int b, bool by_letter) const {
    if (b == SDL_GAMEPAD_BUTTON_WEST) return SDL_SCANCODE_DELETE;
    if (b == SDL_GAMEPAD_BUTTON_NORTH) return SDL_SCANCODE_UNKNOWN;
    if (tab == kSimple && (b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || b == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER))
        return SDL_SCANCODE_UNKNOWN;
    return menu_key_for(b, by_letter);
}

// A key of the menu's (or a gamepad's, by pad_key): Esc goes back, Tab changes the tab, the arrows move, Enter or Space
// changes, Delete or Backspace clears; while asking, the key is the answer. Back: leave the page.
ControlsPage::Result ControlsPage::key(SDL_Scancode k, MenuState& s) {
    heard(s);
    if (capturing()) return capture(Binding::key(k), s);
    if (k == SDL_SCANCODE_ESCAPE) return Result::Back;
    if (k != SDL_SCANCODE_RETURN && k != SDL_SCANCODE_SPACE) restore_armed_ = false;
    const bool enter = k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_SPACE, erases = k == SDL_SCANCODE_DELETE || k == SDL_SCANCODE_BACKSPACE;
    const int dx = k == SDL_SCANCODE_RIGHT ? 1 : k == SDL_SCANCODE_LEFT ? -1 : 0;
    const int dy = k == SDL_SCANCODE_DOWN ? 1 : k == SDL_SCANCODE_UP ? -1 : 0;
    if (k == SDL_SCANCODE_TAB) {
        tab = (tab + 1) % kTabs;
        return Result::None;
    }
    if (!Menu::uses(k)) return show(action_of(s.controls, Binding::key(k))), Result::None;
    if (on_tabs) {
        tab = (tab + dx + kTabs) % kTabs;
        if (enter || dy > 0) on_tabs = false, follow_ = true;
        return Result::None;
    }
    if (tab == kAdvanced) {
        const Line l = line(row, direct_);
        if (dy || k == SDL_SCANCODE_PAGEDOWN || k == SDL_SCANCODE_PAGEUP) {
            follow_ = true;
            move_row(dy ? dy : k == SDL_SCANCODE_PAGEDOWN ? 8 : -8);
            if (!dy) on_tabs = false;
            return Result::None;
        }
        if (l.kind == Line::Act) {
            if (dx || enter || erases) follow_ = true;
            col = std::clamp(col + dx, 0, kSlotCount - 1);
            if (enter) ask(Action(l.what), col);
            if (erases) return erase(Action(l.what), col, s);
            return Result::None;
        }
        const Choices c = help(l.what, s);
        if (enter && (l.what == kRestore || l.what == kTutorial)) return choose_help(l.what, 0, s);
        if ((enter || dx) && c.count > 1 && c.chosen < 0) return choose_help(l.what, dx < 0 ? 0 : 1, s);  // (neither: on, or off)
        if (enter) return choose_help(l.what, (c.chosen + 1) % c.count, s);
        if (dx && c.count > 1) return choose_help(l.what, (c.chosen + dx + c.count) % c.count, s);
        return Result::None;
    }
    // The simple page: the nearest button that way; another key, the button it is. Over the buttons its two lists; under
    // them the way of playing, and Restore.
    if (under != kButtons) {
        if (dy) under = dy < 0 ? (under == kRestoreBox ? kWays : kButtons) : kRestoreBox;
        else if (under == kWays && (dx || enter)) return choose_way(dx ? dx > 0 : !s.controls.direct, s);
        else if (under == kRestoreBox && enter) return restore(s);
        return Result::None;
    }
    if (const int at = move_line_of(button, direct_); at >= 0 && (dx || dy)) {
        constexpr int kSide = kMoveLines / 2;
        const int side = at / kSide, line_at = at % kSide;
        if (dx) button = move_line((dx > 0 ? kSide : 0) + line_at, direct_);
        else if (dy < 0 && line_at == 0) on_tabs = true;
        else if (dy > 0 && line_at == kSide - 1) button = side ? Action::R : Action::L;
        else button = move_line(at + dy, direct_);
        return Result::None;
    }
    if (dx || dy) {
        const int model = s.frame == Surround::Ds || s.frame == Surround::Mixed ? std::clamp(s.ds_model, 0, console::kModelCount - 1) : 1;
        const console::Button* at = console::kButtons[model];
        const console::Button& from = at[int(button)];
        float best = 1e9f;
        int to = -1;
        for (int i = 0; i < kDsButtons; i++) {
            const float along = dx ? (at[i].x - from.x) * float(dx) : (at[i].y - from.y) * float(dy);
            const float across = std::abs(dx ? at[i].y - from.y : at[i].x - from.x);
            if (i == int(button) || along < 4.0f || across > along * 4.0f) continue;
            if (const float d = along + across * 1.6f; d < best) best = d, to = i;
        }
        if (to >= 0) button = Action(to);
        else if (dy < 0) button = move_line(from.x > console::kModels[model].w / 2 ? kMoveLines - 1 : kMoveLines / 2 - 1, direct_);
        else if (dy > 0) under = kWays;
        return Result::None;
    }
    if (enter) ask(button, -1);
    if (erases) return erase(button, last_device_ ? kPadSlot : 0, s);
    show(action_of(s.controls, Binding::key(k)));  // (S, L)
    return Result::None;
}

// ---- where things are ------------------------------------------------------------------------------------------------
// The page's parts for a window w x h (pixels): the panel, the head with its tabs and device caps, the body, the foot.
ControlsPage::Frame ControlsPage::frame(float w, float h) {
    Frame f;
    f.u = std::max(0.1f, std::min(w / 1600.0f, h / 900.0f));
    const float u = f.u;
    // (whole scales, so the letters' pixels are all the same size; in between only where that would not fit)
    const auto whole = [](float k) { return k >= 1.5f ? std::round(k) : k; };
    f.text = u >= 0.75f ? std::max(2.0f, std::round(1.7f * u)) : 2.5f * u;
    f.tab_text = std::max(f.text, whole(2.6f * u)), f.title = std::max(f.text, whole(3.4f * u));
    const float m = 20.0f * u, pad = 28.0f * u;
    f.panel = {m, m, w - 2 * m, h - 2 * m};
    const float cw = std::min(f.panel.w - 2 * pad, 1520.0f * u), x = (w - cw) / 2;
    const float head = std::max(58.0f * u, kBox * f.title), foot = kBox * f.text + 8.0f * u;
    f.head = {x, f.panel.y + 12.0f * u, cw, head};
    f.foot = {x, f.panel.y + f.panel.h - 12.0f * u - foot, cw, foot};
    const float top = f.head.y + f.head.h + 22.0f * u;
    f.body = {x, top, cw, std::max(1.0f, f.foot.y - 12.0f * u - top)};
    const float tw = 240.0f * u, dw = 150.0f * u, gap = 8.0f * u;
    for (int i = 0; i < kTabs; i++)
        f.tabs[size_t(i)] = {w / 2 + (float(i) - 0.5f * float(kTabs)) * tw, f.head.y + 3.0f * u, tw, f.head.h - 6.0f * u};
    const float dh = std::min(f.head.h, kBox * f.text + 6.0f * u), dy = f.head.y + (f.head.h - dh) / 2;
    for (int i = 0; i < 2; i++)
        f.devices[size_t(i)] = {x + cw - float(2 - i) * dw - float(1 - i) * gap, dy, dw, dh};
    const float rw = 250.0f * u;
    f.restore = {x + cw - rw, f.foot.y + (f.foot.h - dh) / 2, rw, dh};
    return f;
}

// The simple page's console: the model and colour the frame setting draws (else model 1), scaled into the body with
// room for labels at both sides; its buttons (console_buttons.hpp), and each label's place and its line to its button.
ControlsPage::Ds ControlsPage::ds(const Frame& f, const MenuState& s) {
    Ds d;
    const bool drawn = s.frame == Surround::Ds || s.frame == Surround::Mixed;
    d.model = drawn ? std::clamp(s.ds_model, 0, console::kModelCount - 1) : 1;
    d.color = drawn ? s.frame_color : 0;
    const console::Model& m = console::kModels[d.model];
    const Rect& b = f.body;
    const float u = f.u;
    const float beside = 108.0f * f.text + 60.0f * u;  // (the room a side takes, for the simple page's longest line)
    d.k = std::max(0.1f, std::min(b.h / m.h, (b.w - 2 * beside) / m.w));
    const float k = d.k;
    d.body = {std::floor(b.x + (b.w - m.w * k) / 2), std::floor(b.y + (b.h - m.h * k) / 2), m.w * k, m.h * k};
    d.top = {d.body.x + m.x * k, d.body.y + m.top * k, 256 * k, 192 * k};
    d.bottom = {d.body.x + m.x * k, d.body.y + m.bottom * k, 256 * k, 192 * k};
    const float gap = 34.0f * u, left_x = d.body.x - gap, right_x = d.body.x + d.body.w + gap;
    const float cap = kBox * f.text, pitch = std::clamp(28.0f * k, 18.5f * f.text, 21.0f * f.text);
    const console::Button* at = console::kButtons[d.model];
    for (int i = 0; i < kDsButtons; i++)
        d.buttons[size_t(i)] = {d.body.x + (at[i].x - at[i].hw) * k, d.body.y + (at[i].y - at[i].hh) * k, 2 * at[i].hw * k, 2 * at[i].hh * k};
    for (const bool right : {false, true}) {
        // Each side's labels from top to bottom: the buttons a line from that side reaches, in their order; then those
        // behind another, right after the last one under them near by (or before the one in the way).
        std::vector<int> order, behind;
        const auto outward = [right](const console::Button& b1) { return right ? b1.x : -b1.x; };
        for (int i = 0; i < kDsButtons; i++) {
            if ((at[i].x > m.w / 2) != right) continue;
            bool hidden = false;
            for (int j = 0; j < kDsButtons; j++)
                hidden |= j != i && (at[j].x > m.w / 2) == right && outward(at[j]) > outward(at[i]) && std::abs(at[j].y - at[i].y) < at[j].hh + 1.0f;
            (hidden ? behind : order).push_back(i);
        }
        std::sort(order.begin(), order.end(), [at](int p, int q) { return at[p].y < at[q].y; });
        std::array<float, size_t(kDsButtons)> want{};
        for (const int i : order) want[size_t(i)] = d.body.y + at[i].y * k;
        for (const int i : behind) {
            bool over = false;
            int last = -1, way = -1;
            for (size_t p = 0; p < order.size(); p++) {
                const console::Button& o = at[order[p]];
                if (std::abs(o.x - at[i].x) > 60.0f || std::abs(o.y - at[i].y) > 48.0f) continue;
                if (o.y < at[i].y - 1.0f) over = true;
                if (o.y > at[i].y + 1.0f) last = int(p);
                if (std::abs(o.y - at[i].y) <= 20.0f) way = int(p);
            }
            if (over || way < 0) {
                const size_t after = size_t((last >= 0 ? last : way) + 1);
                want[size_t(i)] = (after ? want[size_t(order[after - 1])] : d.body.y + at[i].y * k) + pitch;
                order.insert(order.begin() + std::ptrdiff_t(after), i);
            } else {
                want[size_t(i)] = want[size_t(order[size_t(way)])] - pitch;
                order.insert(order.begin() + way, i);
            }
        }
        // Their places: as near those as a label's height apart allows (runs of them pushed apart together).
        const size_t n = order.size();
        std::vector<float> y(n);
        std::vector<std::pair<float, int>> runs;  // (a run's mean without the spacing, its length)
        for (size_t p = 0; p < n; p++) {
            runs.push_back({want[size_t(order[p])] - float(p) * pitch, 1});
            while (runs.size() > 1 && runs[runs.size() - 2].first > runs.back().first) {
                const auto [mean, len] = runs.back();
                runs.pop_back();
                auto& r = runs.back();
                r.first = (r.first * float(r.second) + mean * float(len)) / float(r.second + len), r.second += len;
            }
        }
        size_t p = 0;
        for (const auto& [mean, len] : runs)
            for (int i = 0; i < len; i++, p++) y[p] = mean + float(p) * pitch;
        for (size_t i = n; i-- > 0;) y[i] = std::min(y[i], i + 1 < n ? y[i + 1] - pitch : b.y + b.h - cap / 2);
        for (size_t i = 0; i < n; i++) y[i] = std::max(y[i], i ? y[i - 1] + pitch : b.y + cap / 2);
        // The labels, and their lines: straight where the label is beside its button.
        const float edge = right ? right_x - 4.0f * u : left_x + 4.0f * u, side = right ? d.body.x + d.body.w : d.body.x;
        int elbows = 0;
        for (size_t i = 0; i < n; i++) {
            const int id = order[i];
            const console::Button& bt = at[id];
            const Rect& r = d.buttons[size_t(id)];
            d.labels[size_t(id)] = right ? Rect{right_x, y[i] - cap / 2, b.x + b.w - right_x, cap} : Rect{b.x, y[i] - cap / 2, left_x - b.x, cap};
            const float cx = d.body.x + bt.x * k, cy = d.body.y + bt.y * k;
            Leader& l = d.leaders[size_t(id)];
            const auto add = [&l](float px, float py) { l.at[size_t(l.count++)] = {px, py}; };
            if (std::find(behind.begin(), behind.end(), id) != behind.end()) {
                add(edge, y[i]), add(cx, y[i]);
                add(cx, y[i] > cy ? r.y + r.h : r.y);
                continue;
            }
            // (Start and Select: past what is written beside them)
            const float word = right && bt.hw < 9.0f ? 44.0f * k : 0.0f;
            const float to = right ? r.x + r.w + word : r.x;
            const float from_y = std::clamp(cy, y[i] - cap / 2 + f.text, y[i] + cap / 2 - f.text);
            if (near_edge(from_y - cy)) {
                add(edge, cy), add(to, cy);
            } else {
                const float bus = edge + (side - edge) * std::min(0.8f, 0.35f + 0.22f * float(elbows++));
                add(edge, from_y), add(bus, from_y), add(bus, cy), add(to, cy);
            }
        }
        const float over = n ? y[0] - cap / 2 - 10.0f * u - d.body.y : 0.0f;
        (right ? d.right : d.left) = right ? Rect{right_x, d.body.y, b.x + b.w - right_x, over} : Rect{b.x, d.body.y, left_x - b.x, over};
    }
    d.left.h = d.right.h = std::min(d.left.h, d.right.h);
    return d;
}

std::array<Rect, 2> ControlsPage::ways(const Frame& f, const Rect& r) {
    const float k = r.h / 192, gap = 6 * k, w = std::min((r.w - 24 * k - gap) / 2, 78.0f * f.text), h = std::min(kBox * f.text + 6.0f * f.u, r.h * 0.22f);
    const float x = r.x + (r.w - 2 * w - gap) / 2, y = r.y + r.h * 0.82f - h / 2;
    return {Rect{x, y, w, h}, Rect{x + w + gap, y, w, h}};
}

namespace {
// The simple page's two lists beside the lid, six lines a side: with the game's own way, and with the new one.
constexpr Action kMoveList[2][12] = {
    {Action::Swap, Action::Stack, Action::Fullscreen, Action::Shout, Action::Blow, Action::Lid,
     Action::Pause, Action::Settings, Action::SaveState, Action::LoadState, Action::Continue, Action::FastForward},
    {Action::Slash, Action::Thrust, Action::Spin, Action::Roll, Action::Act, Action::Lock,
     Action::Item, Action::NextItem, Action::PrevItem, Action::Swap, Action::Shout, Action::Blow}};
}  // namespace
Action ControlsPage::move_line(int i, bool direct) {
    static_assert(std::size(kMoveList[0]) == size_t(kMoveLines));
    return i >= 0 && i < kMoveLines ? kMoveList[direct ? 1 : 0][i] : Action::None;
}
int ControlsPage::move_line_of(Action a, bool direct) {
    for (int i = 0; i < kMoveLines; i++)
        if (kMoveList[direct ? 1 : 0][i] == a) return i;
    return -1;
}
// The lists' panels (in d.left and d.right) and their lines, below a line for the list's head.
ControlsPage::MoveLists ControlsPage::move_lists(const Frame& f, const Ds& d) {
    MoveLists m;
    for (const int side : {0, 1}) {
        Rect r = side ? d.right : d.left;
        m.pitch = std::min(23.0f * f.text, (r.h - 8.0f * f.u) / 7.0f), m.scale = std::min(f.text, m.pitch / 16.5f);
        r.h = 7 * m.pitch + 8.0f * f.u;
        m.panels[size_t(side)] = r;
        for (int i = 0; i < kMoveLines / 2; i++)
            m.lines[size_t(side * kMoveLines / 2 + i)] = {r.x, r.y + 3.0f * f.u + float(i + 1) * m.pitch, r.w, m.pitch};
    }
    return m;
}

// The advanced page's list: how many lines fit and how high, where it is scrolled to (the chosen line in the middle while
// follow_), the names' column, the four slots' cells and the scroll bar.
ControlsPage::List ControlsPage::list(const Frame& f) const {
    List l;
    const Rect& b = f.body;
    l.head = 19.0f * f.text, l.row = 20.0f * f.text;
    l.visible = std::clamp(int((b.h - l.head) / l.row), 1, lines(direct_));
    l.row = std::max(1.0f, std::min(l.row * 1.25f, (b.h - l.head) / float(l.visible)));  // (they fill it)
    const int most = lines(direct_) - l.visible;
    l.scroll = follow_ ? std::clamp(row - l.visible / 2, 0, most) : std::clamp(scroll_, 0, most);
    const float bar = 20.0f * f.u, gap = 6.0f * f.u, between = 22.0f * f.u;
    l.name_x = b.x + 27.0f * f.text, l.name_w = b.w * 0.28f - 27.0f * f.text;
    const float x = b.x + b.w * 0.28f, cell = (b.w - b.w * 0.28f - bar - 2 * gap - between) / 4;
    for (int i = 0; i < kSlotCount; i++)
        l.cells[size_t(i)] = {x + float(i) * (cell + gap) + (i >= kPadSlot ? between - gap : 0.0f), 0, cell, 0};
    l.track = {b.x + b.w - 8.0f * f.u, b.y + l.head, 8.0f * f.u, l.row * float(l.visible)};
    return l;
}

// Line `i`'s place on the screen; empty when it is scrolled out of sight.
Rect ControlsPage::line_at(const Frame& f, const List& l, int i) const {
    const Rect& b = f.body;
    if (i < l.scroll || i >= l.scroll + l.visible) return {};
    return {b.x, b.y + l.head + float(i - l.scroll) * l.row, b.w - 20.0f * f.u, l.row};
}

// A help's choices, over the cells.
std::array<Rect, size_t(ControlsPage::kMostChoices)> ControlsPage::help_chips(const Frame& f, const List& l, const Rect& r, int count) {
    std::array<Rect, size_t(kMostChoices)> out{};
    const int across = std::max(3, count);
    const float x = l.cells[0].x, all = l.cells[3].x + l.cells[3].w - x, gap = 6.0f * f.u;
    const float w = (all - float(across - 1) * gap) / float(across);
    for (int i = 0; i < count; i++) out[size_t(i)] = {x + float(i) * (w + gap), r.y + 2.0f * f.text, w, r.h - 4.0f * f.text};
    return out;
}

// The slot (0-3) whose cell is under x, a little either side counted; -1: none.
int ControlsPage::slot_under(const Frame& f, const List& l, float x) const {
    for (int i = 0; i < kSlotCount; i++)
        if (x >= l.cells[size_t(i)].x - 3.0f * f.u && x < l.cells[size_t(i)].x + l.cells[size_t(i)].w + 3.0f * f.u) return i;
    return -1;
}

bool ControlsPage::hover(float x, float y, float w, float h, const MenuState& s) {
    heard(s);
    if (capturing()) return false;
    const Frame f = frame(w, h);
    const int was_row = row, was_col = col;
    const bool was_tabs = on_tabs;
    const Under was_under = under;
    const Action was_button = button;
    if (tab == kAdvanced) {
        const List l = list(f);
        for (int i = 0; i < lines(direct_); i++)
            if (line(i, direct_).kind != Line::Head && line_at(f, l, i).contains(x, y)) {
                if (const int c = slot_under(f, l, x); c >= 0 && line(i, direct_).kind == Line::Act) col = c;
                else if (i == row && !on_tabs) break;
                if (i != row) restore_armed_ = false;
                scroll_ = l.scroll, follow_ = false;
                row = i, on_tabs = false;
            }
    } else {
        const Ds d = ds(f, s);
        const float least = 10.0f * d.k;
        for (int i = 0; i < kDsButtons; i++) {
            Rect r = d.buttons[size_t(i)];
            if (const float more = least - r.h / 2; more > 0) r.y -= more, r.h += 2 * more;
            if (const float more = least - r.w / 2; more > 0) r.x -= more, r.w += 2 * more;
            if (r.contains(x, y) || d.labels[size_t(i)].contains(x, y)) button = Action(i), on_tabs = false, under = kButtons;
        }
        const MoveLists m = move_lists(f, d);
        for (int i = 0; i < kMoveLines; i++)
            if (m.lines[size_t(i)].contains(x, y)) button = move_line(i, direct_), on_tabs = false, under = kButtons;
        for (const Rect& r : ways(f, d.bottom))
            if (r.contains(x, y)) under = kWays, on_tabs = false;
        if (f.restore.contains(x, y)) under = kRestoreBox, on_tabs = false;
        else restore_armed_ = restore_armed_ && under == kRestoreBox;
    }
    return row != was_row || col != was_col || on_tabs != was_tabs || button != was_button || under != was_under;
}

// A click at window pixel (x, y): a tab; on the advanced page a slot asks for a key (right: clears it), a help's chip is
// chosen, the bar scrolls; on the simple page the chosen button asks (right: clears its first key), the ways, Restore.
// While asking, a right click is the answer.
ControlsPage::Result ControlsPage::click(float x, float y, float w, float h, MenuState& s, bool right) {
    const bool was_asking = capturing();
    const Action was = asked_;
    const int was_slot = asked_slot_;
    if (was_asking && right) return capture(Binding::mouse(SDL_BUTTON_RIGHT), s);
    asked_ = Action::None;
    const bool armed = restore_armed_;
    hover(x, y, w, h, s);
    restore_armed_ = armed;
    const Frame f = frame(w, h);
    if (!right)
        for (int i = 0; i < kTabs; i++)
            if (f.tabs[size_t(i)].contains(x, y)) {
                tab = i, on_tabs = true, restore_armed_ = false;
                return Result::None;
            }
    if (tab == kAdvanced) {
        const List l = list(f);
        if (!right && l.track.contains(x, y) && l.track.h > 0) {
            follow_ = false;
            scroll_ = std::clamp(int((y - l.track.y) / l.track.h * float(lines(direct_))) - l.visible / 2, 0, lines(direct_) - l.visible);
            return Result::None;
        }
        for (int i = 0; i < lines(direct_); i++) {
            const Rect r = line_at(f, l, i);
            if (!r.contains(x, y) || line(i, direct_).kind == Line::Head) continue;
            if (line(i, direct_).kind == Line::Act) {
                const Action a = Action(line(i, direct_).what);
                const int slot = slot_under(f, l, x);
                if (slot < 0) break;
                if (right) return erase(a, slot, s);
                if (!was_asking || was != a || was_slot != slot) ask(a, slot);
                return Result::None;
            }
            if (right) break;
            const Choices c = help(line(i, direct_).what, s);
            const auto chips = help_chips(f, l, r, c.count);
            for (int k = 0; k < c.count; k++)
                if (chips[size_t(k)].contains(x, y)) return choose_help(line(i, direct_).what, k, s);
            break;
        }
    } else {
        const Ds d = ds(f, s);
        const auto both = ways(f, d.bottom);
        for (int i = 0; i < 2; i++)
            if (!right && both[size_t(i)].contains(x, y)) return restore_armed_ = false, choose_way(i == 1, s);
        if (!right && f.restore.contains(x, y)) return restore(s);
        bool here = false;
        if (const int at = move_line_of(button, direct_); int(button) >= kDsButtons) {
            here = at >= 0 && move_lists(f, d).lines[size_t(at)].contains(x, y);
        } else {
            Rect r = d.buttons[size_t(button)];
            const float more = std::max(0.0f, 10.0f * d.k - std::min(r.w, r.h) / 2);
            r = {r.x - more, r.y - more, r.w + 2 * more, r.h + 2 * more};
            here = r.contains(x, y) || d.labels[size_t(button)].contains(x, y);
        }
        if (!on_tabs && under == kButtons && here) {
            if (right) return erase(button, 0, s);
            if (!was_asking || was != button) ask(button, -1);
            return Result::None;
        }
    }
    restore_armed_ = false;
    return Result::None;
}

// The advanced page scrolled three lines a notch; the list stops following the chosen line.
void ControlsPage::wheel(float delta_y, float w, float h) {
    if (tab != kAdvanced || capturing() || delta_y == 0) return;
    const List l = list(frame(w, h));
    scroll_ = std::clamp(l.scroll + (delta_y > 0 ? -3 : 3), 0, lines(direct_) - l.visible);
    follow_ = false;
}

// ---- drawing ---------------------------------------------------------------------------------------------------------
// The whole page over the window: the sea, the panel, the title and tabs, the tab's body, and the foot's note or hints.
void ControlsPage::draw(GlPresenter& gl, const MenuState& s, float w, float h, const MenuArt& art) const {
    direct_ = s.controls.direct;
    const Frame f = frame(w, h);
    const float u = f.u, t = std::max(1.0f, 1.5f * u);
    gl.night_sea(art.seconds);
    gl.soft_shadow(f.panel, 18.0f * u, 0xA0000000);
    gl.fill(f.panel, kPanel);
    gl.compass(w / 2, h / 2, std::min(f.panel.w, f.panel.h) * 0.42f, 0x10000000u | (kGoldLine & 0xFFFFFFu), kGoldDeep);
    gl.gold_frame(f.panel, 0, 9.0f * u, u);

    const float cy = f.head.y + f.head.h / 2, line_y = f.head.y + f.head.h + 8.0f * u;
    const std::string title = tr("Controls", "Controles");
    write(gl, f.head.x, cy, fitted(gl, f.title, title, f.tabs[0].x - f.head.x - 8.0f * u), title, kGoldLine);
    gl.fill({f.head.x, line_y - t / 2, f.head.w, t}, kGoldDeep);
    const std::string names[kTabs] = {tr("Simple", "Sencillo"), tr("Advanced", "Avanzado")};
    for (int i = 0; i < kTabs; i++) {
        const Rect& r = f.tabs[size_t(i)];
        const bool here = i == tab;
        if (here && on_tabs) chosen_bar(gl, r, t);
        centred(gl, r.x + r.w / 2, cy, fitted(gl, f.tab_text, names[i], r.w - 12.0f * u), names[i], here ? (on_tabs ? kBright : kGoldLine) : kText);
        if (here) gl.diamond(r.x + r.w / 2, line_y, 7.0f * u, kGoldLine, kGoldDeep);
    }
    if (tab == kSimple) draw_simple(gl, f, s, art);
    else draw_advanced(gl, f, s, art);
    if (on_tabs) {
        const Rect& r = f.tabs[size_t(tab)];
        fairy(gl, art, r.x + 6.0f * u, cy, f.text, u);
    }

    // The foot: what happened, or what can be done.
    std::string foot;
    uint32_t color = kHint;
    if (note_until_ > art.now) {
        color = kGoldLine;
        switch (note_) {
            case Note::TakenFrom: foot = tr("Taken from: ", "Se quitó de: ") + action_name(note_action_); break;
            case Note::PauseNeeds: foot = tr("The pause needs a button", "La pausa necesita un botón"); break;
            case Note::Reserved: foot = tr("Esc is always the pause", "Esc siempre es la pausa"); break;
            case Note::StickMoves: foot = tr("The left stick moves Link", "El stick izq. mueve a Link"); break;
            case Note::Tutorial: foot = tr("It comes as you play", "Sale mientras juegas"); break;
            case Note::Restored: foot = tr("As at first", "Como al principio"); break;
        }
    } else {
        const bool pad = last_device_ == 1;
        const std::string enter = pad ? pad_button_name(SDL_GAMEPAD_BUTTON_EAST) : "Enter", sep = "    ";
        const std::string back = (pad ? pad_button_name(SDL_GAMEPAD_BUTTON_SOUTH) : std::string("Esc")) + tr(": back", ": atrás");
        const std::string wipe = (pad ? pad_button_name(SDL_GAMEPAD_BUTTON_WEST) : tr("Del", "Supr")) + tr(": clear", ": borrar");
        const bool act = (tab == kSimple && under == kButtons) || (tab == kAdvanced && line(row, direct_).kind == Line::Act);
        const bool choices = (tab == kSimple && under == kWays) || (tab == kAdvanced && line(row, direct_).kind == Line::Help && line(row, direct_).what != kRestore);
        const std::string ways = kUpDown[2] + " " + kUpDown[3];
        if (capturing()) foot = tr("Esc: cancel", "Esc: cancelar");
        else if (on_tabs) foot = ways + tr(": tab", ": pestaña") + sep + enter + tr(": go in", ": entrar") + sep + back;
        else {
            foot = choices ? ways + tr(": choose", ": elegir") + sep : enter + tr(": change", ": cambiar") + sep;
            if (act) foot += wipe + sep;
            if (!pad) foot += tr("Tab: next tab", "Tab: pestaña") + sep;
            foot += back;
        }
    }
    const float room = tab == kSimple ? 2 * (f.restore.x - w / 2) - 16.0f * u : f.foot.w;
    centred(gl, w / 2, f.foot.y + f.foot.h / 2, fitted(gl, f.text, foot, room), foot, color);
}

// The console with its buttons pushed as they are held, a halo on the chosen one, and the lines to the labels.
void ControlsPage::draw_ds(GlPresenter& gl, const Frame& f, const Ds& d, ActionSet held, Action chosen, const MenuArt& art) const {
    const float u = f.u, t = std::max(1.0f, std::round(1.5f * u));
    const console::Model& m = console::kModels[d.model];
    const float hinge = (m.top + 192 + m.bottom) / 2, k = d.k;
    for (const auto& [y, h] : {std::pair{0.0f, hinge - 10}, std::pair{hinge + 12, m.h - hinge - 12}})  // (as over the sea)
        gl.soft_shadow({d.body.x + 14 * k, d.body.y + (y + 18) * k, d.body.w - 28 * k, (h - 18) * k}, 22.0f * k, 0x90000000);
    gl.console(d.body, d.model, d.color, uint32_t(held & kDsButtonSet));
    for (const Rect& r : {d.top, d.bottom}) {
        gl.fill(r, kScreen);
        gl.compass(r.x + r.w / 2, r.y + r.h / 2, r.h * 0.42f, 0x14000000u | (kGoldLine & 0xFFFFFFu), kGoldDeep);
        outline(gl, {r.x + 4 * k, r.y + 4 * k, r.w - 8 * k, r.h - 8 * k}, std::max(1.0f, std::round(k * 0.8f)), 0x80000000u | (kGoldDeep & 0xFFFFFFu));
    }
    if (int(chosen) >= 0 && int(chosen) < kDsButtons) {
        const Rect& b = d.buttons[size_t(chosen)];
        const float breath = 0.5f + 0.5f * std::sin(art.seconds * (capturing() ? 7.0f : 3.0f)), out = (3.0f + 1.5f * breath) * k;
        const float reach = std::max(16.0f * k, std::max(b.w, b.h) * 0.9f);
        gl.soft_shadow({b.x + b.w * 0.35f, b.y + b.h * 0.35f, b.w * 0.3f, b.h * 0.3f}, reach, (uint32_t(34.0f + 34.0f * breath) << 24) | 0xFFE9A0u);
        // (and its corners, golden on their shadow: the halo hardly shows on a golden console)
        const Rect r{std::round(b.x - out), std::round(b.y - out), std::round(b.w + 2 * out), std::round(b.h + 2 * out)};
        const float n = std::round(std::min(5.0f * k, std::min(r.w, r.h) * 0.35f)), w = std::max(2.0f, std::round(1.4f * k));
        for (const bool shade : {true, false})
            for (const float x : {r.x, r.x + r.w})
                for (const float y : {r.y, r.y + r.h}) {
                    const float sx = x == r.x ? 0.0f : -1.0f, sy = y == r.y ? 0.0f : -1.0f, off = shade ? std::max(1.0f, w * 0.5f) : 0.0f;
                    const uint32_t c = shade ? 0xA0000000 : kBright;
                    gl.fill({x + sx * n + off, y + sy * w + off, n, w}, c);
                    gl.fill({x + sx * w + off, y + (sy < 0 ? -n : w) + off, w, n - w}, c);
                }
    }
    for (int i = 0; i < kDsButtons; i++) {
        const Leader& l = d.leaders[size_t(i)];
        const bool here = i == int(chosen) || (held & action_bit(Action(i))) != 0;
        const uint32_t color = here ? kBright : kGoldLine;
        for (int p = 1; p < l.count; p++) {
            const auto &a = l.at[size_t(p - 1)], &b = l.at[size_t(p)];
            const float x0 = std::min(a[0], b[0]), x1 = std::max(a[0], b[0]), y0 = std::min(a[1], b[1]), y1 = std::max(a[1], b[1]);
            const Rect r{std::round(x0 - t / 2), std::round(y0 - t / 2), std::round(x1 - x0) + t, std::round(y1 - y0) + t};
            gl.fill({r.x + t, r.y + t, r.w, r.h}, 0x8C000000);  // (its shadow, for the light consoles)
            gl.fill(r, color);
        }
        if (l.count) gl.diamond(l.at[size_t(l.count - 1)][0], l.at[size_t(l.count - 1)][1], 4.0f * u, color, kGoldDeep);
    }
}

namespace {
// An action's keys as they count now: the left stick is nothing else's while it moves Link.
Slots counting(const MenuState& s, Action a) {
    Slots keys = s.controls[a];
    for (Binding& b : keys)
        if (analog(s) && b.left_stick()) b = {};
    return keys;
}

// An action's keys in `room`, from its left (or, `right`, from its right): as many as fit, in the order of `slots`.
void key_row(GlPresenter& gl, const Rect& room, float scale, const Slots& keys, std::initializer_list<int> slots, bool from_right, bool lit,
             const std::string& none = "-") {
    const float gap = 4.0f * scale;
    std::vector<std::pair<int, float>> shown;
    float all = 0;
    for (const int i : slots) {
        if (!keys[size_t(i)]) continue;
        const float w = key_width(gl, scale, binding_name(keys[size_t(i)]));
        if (!shown.empty() && all + gap + w > room.w) continue;
        all += (shown.empty() ? 0 : gap) + w;
        shown.push_back({i, w});
    }
    if (shown.empty()) {
        const float w = width(gl, scale, none);
        write(gl, from_right ? room.x + room.w - w - 2 * scale : room.x + 2 * scale, room.y + room.h / 2, scale, none, kOff);
        return;
    }
    std::sort(shown.begin(), shown.end());
    if (from_right) std::reverse(shown.begin(), shown.end());
    float x = from_right ? room.x + room.w : room.x;
    for (auto& [i, w] : shown) {
        w = std::min(w, room.w);
        const Binding& b = keys[size_t(i)];
        key_cap(gl, {from_right ? x - w : x, room.y, w, room.h}, scale, binding_name(b), cap_of(b),
                lit ? Look::Lit : Look::Plain);
        x += (from_right ? -1.0f : 1.0f) * (w + gap);
    }
}
}  // namespace

// The advanced page: the column heads, then each visible line (a group's head, an action's four slots, a help's chips).
void ControlsPage::draw_advanced(GlPresenter& gl, const Frame& f, const MenuState& s, const MenuArt& art) const {
    const float u = f.u, t = std::max(1.0f, u);
    const List l = list(f);
    const Rect& b = f.body;
    const float heads = b.y + l.head / 2;
    write(gl, l.name_x, heads, f.text, tr("Action", "Acción"), kGoldLine);
    const std::string columns[] = {tr("Keyboard and mouse", "Teclado y ratón"), tr("Gamepad", "Mando")};
    for (int i = 0; i < 2; i++) {
        const Rect &c0 = l.cells[size_t(i * 2)], &c1 = l.cells[size_t(i * 2 + 1)];
        const float room = c1.x + c1.w - c0.x;
        centred(gl, c0.x + room / 2, heads, fitted(gl, f.text, columns[i], room), columns[i], kGoldLine);
        gl.fill({c0.x, b.y + l.head - 2 * t, room, t}, kGoldDeep);
    }
    gl.fill({b.x, b.y + l.head - 2 * t, l.name_x + l.name_w - b.x, t}, kGoldDeep);
    for (int i = l.scroll; i < l.scroll + l.visible; i++) {
        const Line ln = line(i, direct_);
        const Rect r = line_at(f, l, i);
        const float cy = r.y + r.h / 2;
        const bool here = i == row && !on_tabs;
        if (ln.kind == Line::Head) {
            const std::string name = group_name(ln.what);
            const float x = b.x + 8.0f * u, w = width(gl, f.text, name);
            gl.diamond(x + 3.0f * f.text, cy + 2.0f * f.text, 4.0f * f.text, kGoldLine, kGoldDeep);
            write(gl, x + 12.0f * f.text, cy + 2.0f * f.text, f.text, name, kGoldLine);
            gl.fill({x + 18.0f * f.text + w, cy + 2.0f * f.text, r.x + r.w - (x + 18.0f * f.text + w), t}, 0x80000000u | (kGoldDeep & 0xFFFFFFu));
            continue;
        }
        if (here) chosen_bar(gl, r, t, ln.kind == Line::Help && ln.what == kRestore && restore_armed_);
        if (ln.kind == Line::Act) {
            const Action a = Action(ln.what);
            const bool held = (art.held & action_bit(a)) != 0;
            const std::string name = line_name(a);
            write(gl, l.name_x, cy, fitted(gl, f.text, name, l.name_w), name, held || here ? kBright : kText);
            if (const std::string use = in_game(a); !use.empty()) {  // (what it does, where it fits beside its name)
                const float from = l.name_x + std::max(width(gl, f.text, name), 26.0f * f.text) + 8.0f * f.text;
                if (from + width(gl, f.text, use) <= l.name_x + l.name_w) write(gl, from, cy, f.text, use, kHint);
            }
            for (int k = 0; k < kSlotCount; k++) {
                const Rect c{l.cells[size_t(k)].x, r.y + 1.0f * f.text, l.cells[size_t(k)].w, r.h - 2.0f * f.text};
                const bool asked = asked_ == a && asked_slot_ == k;
                gl.fill(c, asked ? kAccent : 0x8C0C1528);
                if (!asked) outline(gl, c, t, 0x30000000u | (kGoldDeep & 0xFFFFFFu));
                if (here && k == col && !asked) outline(gl, c, std::max(1.0f, std::round(1.4f * u)), kGoldLine);
                if (asked) {
                    const uint64_t left = asked_until_ > art.now ? (asked_until_ - art.now + 999) / 1000 : 0;
                    const std::string ask = tr("Press... ", "Pulsa... ") + std::to_string(left);
                    const float scale = fitted(gl, f.text, ask, c.w - 6.0f * u);
                    put(gl, c.x + (c.w - width(gl, scale, ask)) / 2, cy - kMiddle * scale, scale, ask, kDark);
                    continue;
                }
                const Binding& bind = s.controls[a][size_t(k)];
                if (!bind) {
                    centred(gl, c.x + c.w / 2, cy, f.text, "-", kOff);
                    continue;
                }
                const std::string key = binding_name(bind);
                const float w = std::min(c.w - 4.0f * u, key_width(gl, f.text, key));
                key_cap(gl, {c.x + (c.w - w) / 2, cy - kBox * f.text / 2, w, kBox * f.text}, f.text, key, cap_of(bind),
                        held ? Look::Lit : bind == Binding::key(SDL_SCANCODE_ESCAPE) || (analog(s) && bind.left_stick()) ? Look::Locked : Look::Plain);
            }
            continue;
        }
        const Choices c = help(ln.what, s);
        write(gl, l.name_x, cy, fitted(gl, f.text, c.label, l.name_w), c.label, here ? kBright : kText);
        const auto chips = help_chips(f, l, r, c.count);
        for (int k = 0; k < c.count; k++)
            choice_box(gl, chips[size_t(k)], f.text, c.names[size_t(k)], k == c.chosen, ln.what == kRestore && restore_armed_ ? kDanger : kRow);
    }
    if (lines(direct_) > l.visible) {
        gl.fill(l.track, kRowOff);
        const float part = l.track.h / float(lines(direct_));
        gl.fill({l.track.x, l.track.y + part * float(l.scroll), l.track.w, part * float(l.visible)}, kGoldDeep);
    }
    if (!on_tabs)
        if (const Rect r = line_at(f, l, row); r.h > 0) fairy(gl, art, r.x + 9.0f * f.text, r.y + r.h / 2, f.text, u);
}

// The simple page: the console with its labels, the device caps, the lists beside the lid, the ways and Restore.
void ControlsPage::draw_simple(GlPresenter& gl, const Frame& f, const MenuState& s, const MenuArt& art) const {
    const float u = f.u, t = std::max(1.0f, u);
    const Ds d = ds(f, s);
    const bool any = (!on_tabs && under == kButtons) || capturing();
    const uint64_t left = capturing() && asked_until_ > art.now ? asked_until_ - art.now : 0;
    draw_ds(gl, f, d, art.held, any ? button : Action::None, art);
    {   // Which caps are keys, which a gamepad's.
        const std::string names[2] = {tr("Keyboard", "Teclado"), tr("Gamepad", "Mando")};
        float x = f.devices[1].x + f.devices[1].w;
        for (const int i : {1, 0}) {
            const float w = key_width(gl, f.text, names[i]);
            x -= w;
            key_cap(gl, {x, f.devices[1].y + (f.devices[1].h - kBox * f.text) / 2, w, kBox * f.text}, f.text, names[i], Cap{i == 1}, Look::Plain);
            x -= 8.0f * u;
        }
    }
    for (int i = 0; i < kDsButtons; i++) {
        const Rect& r = d.labels[size_t(i)];
        const bool right = r.x > d.body.x, here = any && i == int(button);
        if (here) chosen_bar(gl, {r.x - 3.0f * f.text, r.y - f.text, r.w + 6.0f * f.text, r.h + 2 * f.text}, t);
        if (here && capturing()) {
            const std::string ask = tr("Press... ", "Pulsa... ") + std::to_string((left + 999) / 1000);
            const float w = key_width(gl, f.text, ask);
            choice_box(gl, {right ? r.x : r.x + r.w - w, r.y, w, r.h}, f.text, ask, true);
            continue;
        }
        key_row(gl, r, f.text, counting(s, Action(i)), {0, 2, 1}, !right, (art.held & action_bit(Action(i))) != 0);
    }
    {   // the lists beside the lid: what Link does, and more; the screens and the microphone, and the game
        const MoveLists m = move_lists(f, d);
        for (const int side : {0, 1}) {
            const Rect& r = m.panels[size_t(side)];
            gl.fill(r, 0x900A1224);
            outline(gl, r, t, kGoldDeep);
            const std::string name = s.controls.direct ? (side ? tr("More", "Más") : tr("What Link does", "Lo que hace Link"))
                                                       : (side ? tr("Game", "Juego") : tr("Screens and microphone", "Pantallas y micrófono"));
            centred(gl, r.x + r.w / 2, r.y + 3.0f * u + m.pitch / 2, fitted(gl, m.scale, name, r.w - 12.0f * u), name, kGoldLine);
            gl.fill({r.x + 12.0f * u, std::round(r.y + m.pitch), r.w - 24.0f * u, t}, kGoldDeep);
        }
        for (int i = 0; i < kMoveLines; i++) {
            const Rect& r = m.lines[size_t(i)];
            const Action a = move_line(i, s.controls.direct);
            const bool here = any && a == button, lit = (art.held & action_bit(a)) != 0;
            const float in = 12.0f * u, cap = std::min(r.h - 2.0f * m.scale, kBox * m.scale);
            if (here) chosen_bar(gl, {r.x + t, r.y, r.w - 2 * t, r.h}, t);
            const std::string label = short_name(a);
            const float letters = fitted(gl, m.scale, label, (r.w - 2 * in) * 0.52f), tw = width(gl, letters, label);
            write(gl, r.x + in, r.y + r.h / 2, letters, label, lit || here ? kBright : kText);
            const Rect room{r.x + in + tw + 6.0f * m.scale, r.y + (r.h - cap) / 2, r.w - 2 * in - tw - 6.0f * m.scale, cap};
            if (here && capturing()) {
                const std::string ask = tr("Press... ", "Pulsa... ") + std::to_string((left + 999) / 1000);
                const float w = std::min(room.w, key_width(gl, m.scale, ask));
                choice_box(gl, {room.x + room.w - w, room.y, w, room.h}, m.scale, ask, true);
                continue;
            }
            key_row(gl, room, m.scale, counting(s, a), {0, 2, 1}, true, lit);
        }
    }
    // The top screen: the button and its keys, or what is waited for.
    const Rect& r = d.top;
    const float cx = r.x + r.w / 2, in = 14 * d.k, wide = r.w - 2 * in;
    const std::string name = any ? action_name(button) : tr("Choose a button", "Elige un botón");
    centred(gl, cx, r.y + r.h * 0.18f, larger(gl, f.text, name, wide), name, kGoldLine);
    gl.fill({r.x + r.w * 0.2f, r.y + r.h * 0.31f, r.w * 0.6f, t}, kGoldDeep);
    gl.diamond(cx, r.y + r.h * 0.31f, 5.0f * u, kGoldLine, kGoldDeep);
    if (const std::string use = any && !capturing() ? in_game(button) : std::string(); !use.empty())  // (what the game does with it)
        centred(gl, cx, r.y + r.h * 0.43f, fitted(gl, f.text, use, wide), use, kText);
    if (capturing()) {
        const std::string one = tr("Press a key", "Pulsa una tecla"), two = tr("or a button", "o un botón");
        centred(gl, cx, r.y + r.h * 0.50f, fitted(gl, f.text, one, wide), one, kBright);
        centred(gl, cx, r.y + r.h * 0.66f, fitted(gl, f.text, two, wide), two, kBright);
        const Rect bar{r.x + r.w * 0.2f, r.y + r.h * 0.82f, r.w * 0.6f, std::max(3.0f, 5 * d.k)};
        gl.fill(bar, kRow);
        gl.fill({bar.x, bar.y, bar.w * std::clamp(float(left) / float(kAskMs), 0.0f, 1.0f), bar.h}, kAccent);
    } else if (any) {
        for (const bool pad : {false, true}) {
            const std::string whose = pad ? tr("Gamepad", "Mando") : tr("Keyboard", "Teclado");
            const float cy = r.y + r.h * (pad ? 0.83f : 0.63f), tw = width(gl, f.text, whose) + 5.0f * f.text;
            write(gl, r.x + in, cy, f.text, whose, kHint);
            const Rect room{r.x + in + tw, cy - kBox * f.text / 2, wide - tw, kBox * f.text};
            if (pad) key_row(gl, room, f.text, counting(s, button), {2, 3}, true, false);
            else key_row(gl, room, f.text, counting(s, button), {0, 1}, true, false);
        }
    }
    {   // The bottom one: the way of playing.
        const Rect& b = d.bottom;
        // (what moves him, and what is the stylus)
        std::string four;
        for (const Action a : {Action::LinkUp, Action::LinkLeft, Action::LinkDown, Action::LinkRight}) {
            const std::string key = binding_name(s.controls[a][0]);
            four += key.size() == 1 && !is_arrow(key[0]) ? key : "";
        }
        if (four.size() != 4) four.clear();
        const std::string link = (analog(s) ? (four.empty() ? tr("L stick", "Stick izq.") : four + tr(" or L stick", " o stick izq.")) : four.empty() ? tr("Mouse", "Ratón") : four) + " = Link";
        const std::string pen = s.controls.direct ? tr("Mouse or R stick = stylus", "Ratón o stick der. = lápiz") : tr("Mouse = stylus", "Ratón = lápiz");
        centred(gl, b.x + b.w / 2, b.y + b.h * 0.14f, fitted(gl, f.text, link, b.w - 2 * in), link, kText);
        centred(gl, b.x + b.w / 2, b.y + b.h * 0.29f, fitted(gl, f.text, pen, b.w - 2 * in), pen, kText);
        gl.fill({b.x + b.w * 0.22f, b.y + b.h * 0.42f, b.w * 0.56f, t}, kGoldDeep);
        gl.diamond(b.x + b.w / 2, b.y + b.h * 0.42f, 5.0f * u, kGoldLine, kGoldDeep);
        const std::string way = tr("Movement", "Movimiento");
        centred(gl, b.x + b.w / 2, b.y + b.h * 0.57f, fitted(gl, f.text, way, b.w - 2 * in), way, kGoldLine);
        const auto both = ways(f, b);
        for (int i = 0; i < 2; i++)
            choice_box(gl, both[size_t(i)], f.text, i ? tr("New", "Nuevo") : "Original", s.controls.direct == (i == 1));
        if (under == kWays && !on_tabs) {
            const Rect& c = both[s.controls.direct ? 1 : 0];
            outline(gl, {c.x - 2 * t, c.y - 2 * t, c.w + 4 * t, c.h + 4 * t}, t, kGoldLine);
            fairy(gl, art, both[0].x - 14.0f * f.text, both[0].y + both[0].h / 2, f.text, u);
        }
    }
    {
        const Rect& c = f.restore;
        choice_box(gl, c, f.text, restore_armed_ ? tr("Sure? Again", "¿Seguro?") : tr("Restore", "Restaurar"), false, restore_armed_ ? kDanger : kRow);
        if (under == kRestoreBox && !on_tabs) {
            outline(gl, {c.x - 2 * t, c.y - 2 * t, c.w + 4 * t, c.h + 4 * t}, t, kGoldLine);
            fairy(gl, art, c.x - 22.0f * u, c.y + c.h / 2, f.text, u);
        }
    }
    if (any && int(button) >= kDsButtons) {
        const Rect l = move_lists(f, d).lines[size_t(std::max(0, move_line_of(button, s.controls.direct)))];
        fairy(gl, art, l.x - 4.0f * f.text, l.y + l.h / 2 - 3.0f * u, f.text, u);
    } else if (any) {  // (the fairy, on the line to its keys)
        const Rect& l = d.labels[size_t(button)];
        fairy(gl, art, l.x > d.body.x ? l.x - 14.0f * f.text : l.x + l.w + 14.0f * f.text, l.y + l.h / 2 - 3.0f * u, f.text, u);
    }
}

}  // namespace ph
