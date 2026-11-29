// Where the DS screens go in the window: the shown screen(s) as large as fits at the DS's aspect ratio, centred, with
// black bars (never cropped), or stretched over the whole window. Used to draw them and to map the mouse or a finger
// onto the touch screen.
#pragma once

#include <algorithm>
#include <cmath>

namespace ph {

// The console drawn round the two screens when they are shown together (console_shader.hpp): each model's size and
// where its screens are, in DS pixels. (Their own proportions, with the gap over the hinge and the room under the
// screens a little shorter: bigger screens.)
namespace console {
struct Model {
    float w, h;         // the whole console
    float x;            // both screens' left edge
    float top, bottom;  // their top edges
};
constexpr Model kModels[] = {{620, 556, 182, 38, 304},   // the DS
                             {554, 518, 149, 28, 292},   // DS Lite
                             {532, 518, 138, 28, 292},   // DSi
                             {484, 496, 114, 24, 274}};  // DSi XL
constexpr int kModelCount = int(sizeof kModels / sizeof kModels[0]);
constexpr float kMargin = 16;  // the picture's room round it
}  // namespace console

// What is drawn round the screens (Settings, Frame). Simple: golden lines on the night sea. Ds: both screens always in
// the console. Mixed: the console when both screens are shown together, the lines otherwise.
enum class Surround { None, Simple, Ds, Mixed };

// The touch screen, the top screen, both stacked, or Auto: chosen from what the game shows (AutoView).
enum class Layout { Bottom, Top, Both, Auto };

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    bool operator==(const Rect&) const = default;
};

struct Views {
    bool top_shown = false, bottom_shown = false;
    Rect top, bottom;  // in window pixels
    int small_layer = -1;  // Layout::Auto, a big screen and a small one: the small one's layer (0 top, 1 bottom)
    int console = -1;  // the model of the console both screens are in, which fills `body` (both 4:3, widescreen or not)
    Rect body;
};

// Both screens in the console, as big as fits. (In a small window the screens alone are bigger: not `console` then.)
inline Views console_views(float win_w, float win_h, int model) {
    Views v;
    const console::Model& c = console::kModels[std::clamp(model, 0, console::kModelCount - 1)];
    const float m = std::max(8.0f, win_h * 0.015f);
    const float k = std::min((win_w - 2 * m) / c.w, (win_h - 2 * m) / c.h);
    if (k < 1.0f) return v;
    const float x = std::floor((win_w - c.w * k) / 2), y = std::floor((win_h - c.h * k) / 2);
    v.console = std::clamp(model, 0, console::kModelCount - 1);
    v.top_shown = v.bottom_shown = true;
    v.body = {x, y, c.w * k, c.h * k};
    v.top = {x + c.x * k, y + c.top * k, 256 * k, 192 * k};
    v.bottom = {x + c.x * k, y + c.bottom * k, 256 * k, 192 * k};
    return v;
}

// Layout::Auto: what the game shows, decided on the game thread (main.cpp, Host::auto_view) and read by the main
// thread to map touches the same way.
//   Single: only `main` (the other screen shows nothing).    Stacked: both, one tall picture (cutscenes, menus).
//   BigSmall: `main` big, the other small beside it (in the free strip of a wide window) or in its corner.
//   Split: both alike, side by side (`main` on the right), or one over the other in a tall window: two pictures.
struct AutoView {
    enum Mode { Single, Stacked, BigSmall, Split } mode = BigSmall;
    int main = 1;  // the big (or only) screen's layer: 0 top, 1 bottom
};

// AutoView::Split, `gap` between them.
inline Views split_views(float win_w, float win_h, int main, float gap) {
    constexpr float kW = 256, kH = 192;
    const float side = std::min((win_w - gap) / (2 * kW), win_h / kH), over = std::min(win_w / kW, (win_h - gap) / (2 * kH));
    const float k = std::max(0.0f, std::max(side, over)), w = kW * k, h = kH * k;
    Views v;
    v.top_shown = v.bottom_shown = true;
    if (side >= over) {
        const float x = (win_w - (2 * w + gap)) / 2, y = (win_h - h) / 2;
        const Rect left{x, y, w, h}, right{x + w + gap, y, w, h};
        v.top = main == 0 ? right : left;
        v.bottom = main == 0 ? left : right;
    } else {
        const float x = (win_w - w) / 2, y = (win_h - (2 * h + gap)) / 2;
        v.top = {x, y, w, h}, v.bottom = {x, y + h + gap, w, h};
    }
    return v;
}

// `stretch`: fill the whole window instead (the DS's shape is lost; Both splits the window between the two screens).
// Widescreen: `wide_extra` DS pixels more on each side of the screen in layer `wide_layer` (0 top, 1 bottom).
inline Views compute_views(float win_w, float win_h, Layout layout, bool stretch = false, int wide_extra = 0,
                           int wide_layer = 1) {
    constexpr float kW = 256, kH = 192;
    Views v;
    if (stretch) {
        v.top_shown = layout != Layout::Bottom;
        v.bottom_shown = layout != Layout::Top;
        if (layout == Layout::Both) {
            v.top = {0, 0, win_w, win_h / 2};
            v.bottom = {0, win_h / 2, win_w, win_h / 2};
        } else {
            v.top = v.bottom = {0, 0, win_w, win_h};
        }
        return v;
    }
    const float content_h = layout == Layout::Both ? kH * 2 : kH;
    const float top_w = kW + (wide_layer == 0 ? 2.0f * float(wide_extra) : 0.0f);
    const float bottom_w = kW + (wide_layer == 1 ? 2.0f * float(wide_extra) : 0.0f);
    const float content_w = layout == Layout::Both ? std::max(top_w, bottom_w) : layout == Layout::Top ? top_w : bottom_w;
    const float scale = std::max(0.0f, std::min(win_w / content_w, win_h / content_h));
    const float h = kH * scale, tw = top_w * scale, bw = bottom_w * scale;
    // (A tall window -- the phone held upright -- has the picture at the top, a small margin under the camera, and the
    // on-screen controls under it; DsPad.java follows this.)
    const bool tall = win_h > win_w * 1.25f;
    const float tx = (win_w - tw) / 2, bx = (win_w - bw) / 2;
    const float y = tall ? std::max(0.0f, std::min((win_h - content_h * scale) / 2, win_h * 0.035f))
                         : (win_h - content_h * scale) / 2;
    if (layout == Layout::Both) {
        v.top_shown = v.bottom_shown = true;
        v.top = {tx, y, tw, h};
        v.bottom = {bx, y + h, bw, h};
    } else if (layout == Layout::Top) {
        v.top_shown = true;
        v.top = {tx, y, tw, h};
    } else {
        v.bottom_shown = true;
        v.bottom = {bx, y, bw, h};
    }
    return v;
}

// The views for `layout`; with Layout::Auto, from `av`. BigSmall: the small screen always beside the big one, in a
// black strip of its own, never over it (over its corner it would hide the touch screen's buttons there): the big one
// at the window's full height when the strip left over is wide enough (a 16:9 window holds a 4:3 screen and a strip
// of a third of it), else both made smaller to fit side by side.
// `framed` (the decorated frame): a margin round the screens for the frame to sit in, and a wider gap between them.
// `console`: the model of the console both screens together are shown in (-1: none); `always`: Layout::Auto shows both.
inline Views views_for(float win_w, float win_h, Layout layout, AutoView av, bool stretch = false, int wide_extra = 0,
                       int wide_layer = 1, bool framed = false, int console = -1, bool always = false) {
    if (console >= 0 && !stretch &&
        (layout == Layout::Both || (layout == Layout::Auto && (always || av.mode == AutoView::Stacked))))
        if (const Views v = console_views(win_w, win_h, console); v.console >= 0) return v;
    if (framed && !stretch) {
        const float m = std::max(18.0f, win_h * 0.045f);
        if (layout == Layout::Auto && av.mode == AutoView::Split) {
            Views v = split_views(std::max(1.0f, win_w - 2 * m), std::max(1.0f, win_h - 2 * m), av.main, m);
            for (Rect* r : {&v.top, &v.bottom}) r->x += m, r->y += m;
            return v;
        }
        Views v = views_for(std::max(1.0f, win_w - 2 * m), std::max(1.0f, win_h - 2 * m), layout, av, false, wide_extra,
                            wide_layer, false);
        for (Rect* r : {&v.top, &v.bottom}) r->x += m, r->y += m;
        if (v.small_layer >= 0) {  // (and the gap between them as wide as that margin: each has its own frame)
            Rect& big = v.small_layer == 0 ? v.bottom : v.top;
            Rect& little = v.small_layer == 0 ? v.top : v.bottom;
            const float extra = std::max(0.0f, m - (little.x - (big.x + big.w)));
            big.x -= extra / 2, little.x += extra / 2;
        }
        return v;
    }
    if (layout != Layout::Auto) return compute_views(win_w, win_h, layout, stretch, wide_extra, wide_layer);
    const Layout single = av.main == 0 ? Layout::Top : Layout::Bottom;
    if (av.mode == AutoView::Single) return compute_views(win_w, win_h, single, stretch, wide_extra, wide_layer);
    if (av.mode == AutoView::Stacked) return compute_views(win_w, win_h, Layout::Both, stretch, wide_extra, wide_layer);
    if (av.mode == AutoView::Split) return split_views(win_w, win_h, av.main, std::max(6.0f, win_h * 0.01f));
    constexpr float kW = 256, kH = 192;
    const int small = 1 - av.main;
    const float main_w = kW + (av.main == wide_layer ? 2.0f * float(wide_extra) : 0.0f);
    const float small_w = kW + (small == wide_layer ? 2.0f * float(wide_extra) : 0.0f);
    Views v = compute_views(win_w, win_h, single, false, wide_extra, wide_layer);
    const float gap = std::max(6.0f, win_h * 0.01f);
    constexpr float kMinSmall = 0.3f, kMaxSmall = 0.5f;  // the small screen's width, of the big one's
    // The big screen at full height if that leaves a strip of at least kMinSmall beside it; else smaller, to fit both.
    float scale = std::min(win_h / kH, (win_w - 3 * gap) / (main_w * (1 + kMinSmall)));
    scale = std::max(scale, 0.0f);
    Rect big{0, (win_h - kH * scale) / 2, main_w * scale, kH * scale}, little;
    const float sw = std::min(win_w - big.w - 3 * gap, big.w * kMaxSmall), sh = sw * kH / small_w;
    big.x = (win_w - (big.w + gap + sw)) / 2;
    little = {big.x + big.w + gap, big.y, sw, sh};
    v.top_shown = v.bottom_shown = true;
    (av.main == 0 ? v.top : v.bottom) = big;
    (av.main == 0 ? v.bottom : v.top) = little;
    v.small_layer = small;
    return v;
}

// Where the pause goes, in the middle of it: the big screen, or both when they are alike (one tall picture, the console).
inline Rect pause_place(const Views& v) {
    if (v.small_layer >= 0) return v.small_layer == 0 ? v.bottom : v.top;
    if (v.top_shown && v.bottom_shown) {
        const float x0 = std::min(v.top.x, v.bottom.x), y0 = std::min(v.top.y, v.bottom.y);
        const float x1 = std::max(v.top.x + v.top.w, v.bottom.x + v.bottom.w), y1 = std::max(v.top.y + v.top.h, v.bottom.y + v.bottom.h);
        return {x0, y0, x1 - x0, y1 - y0};
    }
    return v.top_shown ? v.top : v.bottom_shown ? v.bottom : Rect{};
}

// A HUD cluster the renderer moved out to the wide picture's edge: its DS pixels before the move, and how far.
struct HudMove {
    int x0, y0, x1, y1, dx;
};

// A point in a shown screen `r` to the DS's pixel: with `extra` wide pixels on each side, the DS's 256 are the
// middle ones (a point beside them goes to the nearest edge). A point on a moved HUD cluster goes to the pixel the
// cluster covers on the DS, where the game looks for the touch.
inline void to_ds(const Rect& r, int extra, float px, float py, int& x, int& y, const HudMove* moves = nullptr,
                  int count = 0) {
    const float total = 256.0f + 2.0f * float(extra);
    int wx = int((px - r.x) / r.w * total) - extra;
    y = std::clamp(int((py - r.y) / r.h * 192.0f), 0, 191);
    for (int i = 0; i < count; i++) {
        const HudMove& m = moves[i];
        if (y >= m.y0 && y < m.y1 && wx - m.dx >= m.x0 && wx - m.dx < m.x1) {
            wx -= m.dx;
            break;
        }
    }
    x = std::clamp(wx, 0, 255);
}

}  // namespace ph
