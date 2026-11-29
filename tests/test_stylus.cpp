// The stylus and its frame (frontend/src/stylus.hpp): a touch stays on the touch screen until it is let go, and where
// the mouse is kept.
#include <cstdio>
#include <cstdlib>

#include "stylus.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

using ph::MouseFrame;
using ph::PointRect;
using ph::Rect;
using ph::Stylus;

namespace {

bool press(Stylus& s, const Rect* r, float x, float y, float* ox = nullptr, float* oy = nullptr) {
    const bool t = s.update(true, r, x, y);
    if (ox) *ox = x;
    if (oy) *oy = y;
    return t;
}
void let_go(Stylus& s, const Rect* r) {
    float x = 0, y = 0;
    CHECK(!s.update(false, r, x, y));
}

// Past an edge the touch goes on, at that edge: the DS's first and last pixels.
void test_held_at_the_edges() {
    const Rect r{100.3f, 50.7f, 1024.0f, 768.0f};
    const struct { float x, y; int dx, dy; } far_away[] = {
        {-500, 400, 0, -1}, {5000, 400, 255, -1}, {600, -500, -1, 0}, {600, 5000, -1, 191},
        {-9, -9, 0, 0}, {9999, 9999, 255, 191}, {100, 50, 0, 0}, {1124.3f, 818.7f, 255, 191}};
    for (const auto& f : far_away) {
        Stylus s;
        CHECK(press(s, &r, 600, 400));
        float x = 0, y = 0;
        CHECK(press(s, &r, f.x, f.y, &x, &y));
        CHECK(r.contains(x, y));
        int tx = -1, ty = -1;
        ph::to_ds(r, 0, x, y, tx, ty);
        if (f.dx >= 0) CHECK(tx == f.dx);
        if (f.dy >= 0) CHECK(ty == f.dy);
        // ... and follows the mouse back in, and ends when let go.
        CHECK(press(s, &r, 612, 410, &x, &y));
        CHECK(x == 612 && y == 410);
        let_go(s, &r);
        CHECK(!s.dragging());
    }
}

// A press that began off the screen is no touch until it comes onto it (as before); then it stays on it.
void test_press_outside() {
    const Rect r{100, 50, 256, 192};
    Stylus s;
    CHECK(!press(s, &r, 20, 20));
    CHECK(!press(s, &r, 356, 60));  // (the right edge is not inside)
    CHECK(press(s, &r, 120, 60));
    CHECK(press(s, &r, 20, 20));
    let_go(s, &r);
    CHECK(!press(s, &r, 20, 20));
}

// The press that closed the menu or swapped the screens is no touch, wherever it goes, until it is let go.
void test_ignored_press() {
    const Rect r{0, 0, 256, 192};
    Stylus s;
    s.ignore_press();
    CHECK(!press(s, &r, 10, 10));
    CHECK(!press(s, &r, 100, 100));
    let_go(s, &r);
    CHECK(press(s, &r, 100, 100));
    // Mid-drag (Tab swapped the screens while drawing): ends there.
    s.ignore_press();
    CHECK(!press(s, &r, 100, 100));
    CHECK(!s.dragging());
    let_go(s, &r);
    // Nothing pressed (the menu closed with a key): the next press touches.
    s.ignore_press();
    let_go(s, &r);
    CHECK(press(s, &r, 50, 50));
}

// The touch screen goes away while drawn on (a cutscene on the other screen alone): the touch ends, and does not come
// back with it unless the mouse is on it.
void test_screen_goes_away() {
    const Rect r{100, 100, 256, 192};
    Stylus s;
    CHECK(press(s, &r, 150, 150));
    CHECK(press(s, &r, 10, 150));
    CHECK(!press(s, nullptr, 10, 150));
    CHECK(!press(s, &r, 10, 150));
    CHECK(press(s, &r, 150, 150));
    // It moves (the layout changed): the touch moves onto where it is now.
    const Rect moved{500, 100, 256, 192};
    float x = 0, y = 0;
    CHECK(press(s, &moved, 150, 150, &x, &y));
    CHECK(x == 500 && y == 150);
}

// The area the mouse is kept in: whole points, each one on the screen, as many as there are.
void test_mouse_area() {
    for (const float density : {1.0f, 1.25f, 1.5f, 2.0f})
        for (const Rect& r : {Rect{0, 0, 256, 192}, Rect{47.6f, 48.6f, 1309.3f, 982.0f}, Rect{100.01f, 0.5f, 333.333f, 250.0f},
                              Rect{600, 48, 720, 540}}) {
            const PointRect a = ph::mouse_area(r, density);
            CHECK(a.w > 0 && a.h > 0);
            for (const int x : {a.x, a.x + a.w - 1})
                for (const int y : {a.y, a.y + a.h - 1}) CHECK(r.contains(float(x) * density, float(y) * density));
            const float mid_x = float(a.x + a.w / 2) * density, mid_y = float(a.y + a.h / 2) * density;
            CHECK(!r.contains(float(a.x - 1) * density, mid_y) && !r.contains(float(a.x + a.w) * density, mid_y));
            CHECK(!r.contains(mid_x, float(a.y - 1) * density) && !r.contains(mid_x, float(a.y + a.h) * density));
            // Its corners reach the DS's corner pixels (the screens are drawn at 1x or more).
            if (r.w / density >= 512) {
                int x0 = -1, y0 = -1, x1 = -1, y1 = -1;
                ph::to_ds(r, 0, float(a.x) * density, float(a.y) * density, x0, y0);
                ph::to_ds(r, 0, float(a.x + a.w - 1) * density, float(a.y + a.h - 1) * density, x1, y1);
                CHECK(x0 == 0 && y0 == 0 && x1 == 255 && y1 == 191);
            }
        }
    CHECK(ph::mouse_area({10.2f, 10.2f, 0.5f, 0.5f}, 1) == PointRect{});
    CHECK(ph::mouse_area({0, 0, 256, 192}, 0) == PointRect{});
}

// When it is kept: by the setting, only during play, only on a touch screen that can be touched.
void test_mouse_frame() {
    const ph::AutoView touch_big{ph::AutoView::BigSmall, 1}, touch_small{ph::AutoView::BigSmall, 0},
        top_only{ph::AutoView::Single, 0}, stacked{ph::AutoView::Stacked, 1};
    const auto views = [](ph::AutoView av) { return ph::views_for(1920, 1080, ph::Layout::Auto, av, false, 43, 1, true); };
    const ph::Views big = views(touch_big);
    CHECK(ph::touch_screen(big) == &big.bottom);
    for (const bool dragging : {false, true}) {
        CHECK(ph::mouse_frame(MouseFrame::Free, big, 1, true, dragging) == PointRect{});
        CHECK((ph::mouse_frame(MouseFrame::Drag, big, 1, true, dragging).w > 0) == dragging);
        CHECK(ph::mouse_frame(MouseFrame::Always, big, 1, true, dragging) == ph::mouse_area(big.bottom, 1));
        for (const MouseFrame m : {MouseFrame::Free, MouseFrame::Drag, MouseFrame::Always}) {
            CHECK(ph::mouse_frame(m, big, 1, false, dragging) == PointRect{});               // the menu is open
            CHECK(ph::mouse_frame(m, views(touch_small), 1, true, dragging) == PointRect{});  // (a click there swaps)
            CHECK(ph::mouse_frame(m, views(top_only), 1, true, dragging) == PointRect{});
        }
    }
    const ph::Views both = views(stacked);
    CHECK(ph::mouse_frame(MouseFrame::Always, both, 1, true, false) == ph::mouse_area(both.bottom, 1));
}

// A pen, or fingers sent as a mouse: kept only while drawing; everything else as chosen.
void test_mouse_mode() {
    using ph::mouse_mode;
    CHECK(mouse_mode(MouseFrame::Always, false) == MouseFrame::Always);
    CHECK(mouse_mode(MouseFrame::Always, true) == MouseFrame::Drag);
    for (const bool absolute : {false, true}) {
        CHECK(mouse_mode(MouseFrame::Drag, absolute) == MouseFrame::Drag);
        CHECK(mouse_mode(MouseFrame::Free, absolute) == MouseFrame::Free);
    }
}

}  // namespace

int main() {
    test_held_at_the_edges();
    test_press_outside();
    test_ignored_press();
    test_screen_goes_away();
    test_mouse_area();
    test_mouse_frame();
    test_mouse_mode();
    std::printf("test_stylus: OK\n");
    return 0;
}
