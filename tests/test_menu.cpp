// The PC's menu (frontend/src/menu.cpp): the pause page's lines, how its pages open and close, the mouse's row, the
// Controls page (controls_page.cpp: by keys, mouse and gamepad), and that what it draws stays in the window.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <set>
#include <string>
#include <vector>

#include "frame_colors.hpp"
#include "gl_present.hpp"
#include "menu.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

// What the menu draws, noted instead of drawn.
namespace {
struct Drawn {
    ph::Rect at;
    std::string text;
    uint32_t argb = 0;  // (a filled box's)
};
std::vector<Drawn> g_drawn;
float g_win_w = 0, g_win_h = 0;
struct {
    ph::Rect body;
    int model = -1, color = -1;
    uint32_t pressed = 0;
} g_console;
void note(const ph::Rect& r, const std::string& t = {}, uint32_t argb = 0) { g_drawn.push_back({r, t, argb}); }
}  // namespace

namespace ph {
void GlPresenter::fill(const Rect& r, uint32_t argb) { note(r, {}, argb); }
float GlPresenter::text(float x, float y, float size, const std::string& s, uint32_t) {
    note({x, y, size * float(s.size()), size}, s);
    return size * float(s.size());
}
void GlPresenter::soft_shadow(const Rect&, float, uint32_t) {}
void GlPresenter::diamond(float, float, float, uint32_t, uint32_t) {}
void GlPresenter::compass(float, float, float, uint32_t, uint32_t) {}
void GlPresenter::gold_frame(const Rect&, float, float, float, uint32_t, uint32_t) {}
void GlPresenter::night_sea(float) {}
void GlPresenter::console(const Rect& r, int model, int color, uint32_t pressed) {
    g_console.body = r, g_console.model = model, g_console.color = color, g_console.pressed = pressed;
    note(r);
}
void GlPresenter::sprite(const SpriteRect&, const Rect& r, bool, uint32_t, float, float) { note(r, "sprite"); }
float GlPresenter::rom_text_width(float scale, const std::string& s) const { return 7.0f * scale * float(s.size()); }
float GlPresenter::rom_text(float x, float y, float scale, const std::string& s, uint32_t) {
    note({x, y, rom_text_width(scale, s), 16.0f * scale}, s);
    return rom_text_width(scale, s);
}
}  // namespace ph

namespace {

using ph::Menu;
using ph::MenuResult;
using ph::MenuState;

ph::MenuArt art() {
    ph::MenuArt a;
    a.fairy = {ph::SpriteRect{0, 0, 24, 20}, ph::SpriteRect{30, 0, 24, 20}};
    a.seconds = 1.5f;
    return a;
}

void draw(const Menu& m, const MenuState& s, float w, float h, float ui = 1) {
    g_drawn.clear();
    g_win_w = w, g_win_h = h;
    ph::GlPresenter gl;
    m.draw(gl, s, w, h, ui, 60, art(), [](int, const ph::Rect&) {});
}

const struct { float w, h; } kSizes[] = {{1920, 1080}, {1433, 768}, {1280, 720}, {1280, 800}, {1024, 600}, {1024, 768}, {800, 600},
                                         {640, 480}, {2560, 1440}, {2560, 1080}, {3840, 2160}, {700, 1200}};

void draw_at(const Menu& m, const MenuState& s, float w, float h, uint64_t now = 1000, ph::ActionSet held = 0) {
    g_drawn.clear();
    ph::GlPresenter gl;
    ph::MenuArt a = art();
    a.now = now, a.held = held;
    m.draw(gl, s, w, h, 1, 60, a, [](int, const ph::Rect&) {});
}

bool drawn(const std::string& text) {
    return std::any_of(g_drawn.begin(), g_drawn.end(), [&](const Drawn& d) { return d.text == text; });
}

// Where `text` was drawn last.
ph::Rect where(const std::string& text) {
    for (auto it = g_drawn.rbegin(); it != g_drawn.rend(); ++it)
        if (it->text == text) return it->at;
    std::fprintf(stderr, "not drawn: %s\n", text.c_str());
    std::exit(1);
}

Menu paused() {
    Menu m;
    m.open_at(ph::kPagePause);
    return m;
}

void test_pages() {
    MenuState s;
    // Esc: the pause page, and back to the game.
    Menu m = paused();
    CHECK(m.open && m.page == ph::kPagePause && m.pause_item == 0);
    CHECK(m.key(SDL_SCANCODE_ESCAPE, s) == MenuResult::None);
    CHECK(!m.open);
    // Its first line too.
    m = paused();
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None);
    CHECK(!m.open);
    // The side pages, and Esc from each back to the pause page, not to the game.
    const int pages[] = {ph::kPageStates, ph::kPageSettings, ph::kPageControls, ph::kPageTrophies};
    for (int i = 0; i < 4; i++) {
        m = paused();
        for (int k = 0; k <= i; k++) m.key(SDL_SCANCODE_DOWN, s);
        m.key(SDL_SCANCODE_RETURN, s);
        CHECK(m.open && m.page == pages[i]);
        m.key(SDL_SCANCODE_TAB, s);  // (the side pages go round among themselves, the controls' tabs too)
        CHECK(m.page != ph::kPagePause && (m.page != pages[i]) == (m.page != ph::kPageControls));
        m.key(SDL_SCANCODE_ESCAPE, s);
        CHECK(m.open && m.page == ph::kPagePause);
        CHECK(m.pause_item == i + 1);
        m.key(SDL_SCANCODE_ESCAPE, s);
        CHECK(!m.open);
    }
    // F1: the settings directly, closed by Esc or F1.
    for (const SDL_Scancode k : {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_F1}) {
        m = Menu{};
        m.open_at(ph::kPageSettings);
        CHECK(m.page == ph::kPageSettings);
        m.key(k, s);
        CHECK(!m.open);
    }
    // F1 on the pause page: the settings; F1 again: the game.
    m = paused();
    m.key(SDL_SCANCODE_F1, s);
    CHECK(m.open && m.page == ph::kPageSettings);
    m.key(SDL_SCANCODE_F1, s);
    CHECK(!m.open);
    // Trophies: Reset asked for once, then left by a click beside the panel: to be asked for twice again.
    m = paused();
    m.page = ph::kPageTrophies;
    m.ach_reset_confirm = true;
    m.click(2, 2, 1920, 1080, 1, s);
    CHECK(m.page == ph::kPagePause && !m.ach_reset_confirm);
    m.key(SDL_SCANCODE_ESCAPE, s);
    // Opened again later by F1: not the pause page's any more.
    m.open_at(ph::kPageSettings);
    m.key(SDL_SCANCODE_ESCAPE, s);
    CHECK(!m.open);
}

void test_quit_twice() {
    MenuState s;
    Menu m = paused();
    m.key(SDL_SCANCODE_UP, s);  // (round to the last line)
    CHECK(m.pause_item == Menu::kPauseItems - 1);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None);
    CHECK(m.quit_armed && m.open);
    m.key(SDL_SCANCODE_UP, s);  // moved off it: not any more
    m.key(SDL_SCANCODE_DOWN, s);
    CHECK(!m.quit_armed);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Quit);
    // Armed, then closed and opened again: to be chosen twice again.
    m = paused();
    m.key(SDL_SCANCODE_UP, s);
    m.key(SDL_SCANCODE_RETURN, s);
    m.key(SDL_SCANCODE_ESCAPE, s);
    m.open_at(ph::kPagePause);
    CHECK(!m.quit_armed && m.pause_item == 0);
}

void test_mouse() {
    MenuState s;
    const struct { float w, h; } sizes[] = {{1920, 1080}, {1433, 768}, {1024, 768}, {800, 600}, {3840, 2160}, {700, 1200}};
    for (const auto& z : sizes) {
        Menu m = paused();
        draw(m, s, z.w, z.h);
        const char* lines[] = {"Resume", "Save states", "Settings", "Controls", "Trophies", "Quit the game"};
        std::vector<ph::Rect> at;
        for (const char* l : lines) at.push_back(where(l));
        for (int i = 5; i >= 0; i--) {  // the mouse over each line chooses it
            const ph::Rect& r = at[size_t(i)];
            CHECK(m.hover(r.x + r.w / 2, r.y + r.h / 2, z.w, z.h));
            CHECK(m.pause_item == i);
        }
        CHECK(!m.hover(2, 2, z.w, z.h));  // off the lines: the choice stays
        CHECK(m.pause_item == 0);
        // A click beside the panel does nothing; on a line, what it says.
        CHECK(m.click(2, 2, z.w, z.h, 1, s) == MenuResult::None);
        CHECK(m.open && m.page == ph::kPagePause);
        const auto click = [&](int i) {
            return m.click(at[size_t(i)].x + 3, at[size_t(i)].y + at[size_t(i)].h / 2, z.w, z.h, 1, s);
        };
        CHECK(click(5) == MenuResult::None && m.quit_armed);
        CHECK(m.click(2, 2, z.w, z.h, 1, s) == MenuResult::None);  // (beside it, armed: no quit)
        CHECK(click(2) == MenuResult::None && m.page == ph::kPageSettings && !m.quit_armed);
        // Beside the side panel: back to the pause page.
        CHECK(m.click(2, 2, z.w, z.h, 1, s) == MenuResult::None);
        CHECK(m.open == true && m.page == ph::kPagePause);
        CHECK(click(5) == MenuResult::None);
        CHECK(click(5) == MenuResult::Quit);
        m = paused();
        CHECK(click(0) == MenuResult::None && !m.open);
        CHECK(!m.hover(at[2].x + 3, at[2].y + 3, z.w, z.h));  // (closed: nothing to choose)
    }
}

// The pause page sits on the touch screen, whole in the window, over the buttons of the game's own pause.
void test_pause_place() {
    for (const auto& z : kSizes) {
        const ph::Rect screens[] = {{}, {0, 0, z.w, z.h}, {0, z.h * 0.1f, z.w, z.h * 0.8f}, {z.w * 0.62f, z.h * 0.5f, z.w * 0.38f, z.h * 0.5f},
                                    {0, z.h * 0.6f, z.w * 0.3f, z.h * 0.4f}};
        for (const ph::Rect& on : screens) {
            Menu m = paused();
            m.screen = m.touch = on;
            MenuState s;
            draw(m, s, z.w, z.h);
            const Menu::PauseGeometry g = m.pause_geometry(z.w, z.h);
            const float edge = 12 * g.u + 1;
            CHECK(g.panel.x >= 0 && g.panel.x + g.panel.w <= z.w && g.panel.y >= 0 && g.panel.y + g.panel.h <= z.h);
            for (const Drawn& d : g_drawn)  // (nothing of it outside the window)
                if (!d.text.empty()) CHECK(d.at.x >= 0 && d.at.x + d.at.w <= z.w + 0.5f && d.at.y >= 0 && d.at.y + d.at.h <= z.h + 0.5f);
            const ph::Rect about = on.w > 0 ? on : ph::Rect{0, 0, z.w, z.h};
            CHECK(std::fabs(g.panel.x + g.panel.w / 2 - (about.x + about.w / 2)) < 1 || g.panel.x < edge || g.panel.x + g.panel.w > z.w - edge);
            CHECK(std::fabs(g.panel.y + g.panel.h / 2 - (about.y + about.h / 2)) < 1 || g.panel.y < edge || g.panel.y + g.panel.h > z.h - edge);
            // The lines in the middle of it, as wide as ever.
            CHECK(std::fabs(g.list.x + g.list.w / 2 - (g.panel.x + g.panel.w / 2)) < 1 && std::fabs(g.list.w - 440 * g.u) < 1 && g.panel.w >= g.list.w - 1);
            for (const ph::Rect& line : g.items) CHECK(line.x > g.list.x && line.x + line.w < g.list.x + g.list.w);
            // The game's buttons (158 x 99 of the DS's pixels), where the window leaves room for that.
            const float ds = on.h / 192;
            if (on.h > 0 && 168 * ds < z.w - 2 * edge) CHECK(g.panel.w >= 160 * ds);
            CHECK(g.panel.h >= 101 * ds || z.w < z.h);
            if (on.w <= 0) CHECK(std::fabs(g.panel.w - g.list.w) < 1);
            // In the middle of something else (both screens, the big one that is not the touch screen): as wide as its lines; and
            // the game's own pause, if it shows, darkened where it is.
            m.touch = {on.x, on.y + on.h / 2, on.w, on.h / 2};
            if (on.w > 0) CHECK(std::fabs(m.pause_geometry(z.w, z.h).panel.w - g.list.w) < 1);
            for (const bool veiled : {false, true}) {
                m.veiled = veiled;
                draw(m, s, z.w, z.h);
                bool dark = false;
                for (const Drawn& d : g_drawn) dark |= d.text.empty() && d.at == m.touch;
                if (on.w > 0) CHECK(dark == veiled);
            }
        }
    }
}

// The save states page: the slots and, under them, the autosaves, all in the window, each under the mouse and the keys.
void test_autosaves() {
    for (const auto& z : kSizes) {
        MenuState s;
        for (int i = 0; i < ph::kStateSlots; i++) s.slot_time[size_t(i)] = "11-28 00:" + std::to_string(10 + i);
        for (int i = 0; i < ph::kAutoSlots; i++) s.auto_time[size_t(i)] = "11-29 00:" + std::to_string(40 + i);
        Menu m;
        m.open_at(ph::kPageStates);
        std::vector<ph::Rect> pictures(ph::kStateCards);
        g_drawn.clear();
        ph::GlPresenter gl;
        m.draw(gl, s, z.w, z.h, 1, 60, art(), [&](int card, const ph::Rect& r) { pictures[size_t(card)] = r; });
        for (int i = 0; i < ph::kStateCards; i++) {
            const ph::Rect& r = pictures[size_t(i)];
            CHECK(r.w > 8 && r.h > 8 && r.x >= 0 && r.y >= 0 && r.x + r.w <= z.w && r.y + r.h <= z.h);
            CHECK(r.w / r.h < 1.6f);  // (their shape)
            for (int k = 0; k < i; k++) {
                const ph::Rect& o = pictures[size_t(k)];
                CHECK(r.x >= o.x + o.w || o.x >= r.x + r.w || r.y >= o.y + o.h || o.y >= r.y + r.h);
            }
        }
        const ph::Rect title = where("Autosaves, every 5 min");
        CHECK(title.y >= pictures[8].y + pictures[8].h && title.y + title.h <= pictures[12].y);
        // The buttons and the hints under the pictures, in the window.
        if (z.h >= 600) {
            const ph::Rect load = where("Load 1"), hint = where("Arrows: slot. S: save. L or Enter: load.");
            CHECK(load.y >= pictures[15].y + pictures[15].h && load.y + load.h <= hint.y && hint.y + hint.h <= z.h);
        }
        for (int i = 0; i < ph::kStateCards; i++) {  // a click chooses each
            const ph::Rect& r = pictures[size_t(i)];
            const MenuResult did = m.click(r.x + r.w / 2, r.y + r.h / 2, z.w, z.h, 1, s);
            CHECK(did == (i < ph::kStateSlots ? MenuResult::Changed : MenuResult::None));
            CHECK(m.auto_slot == (i < ph::kStateSlots ? 0 : i - ph::kStateSlots + 1));
            CHECK(s.slot == std::min(i + 1, ph::kStateSlots));  // (an autosave leaves the slot as it was)
            draw(m, s, z.w, z.h);
            if (i < ph::kStateSlots) where("Load " + std::to_string(i + 1)), where("Save to " + std::to_string(i + 1));
            else where("Load auto " + std::to_string(i - ph::kStateSlots + 1)), where("By itself");
        }
    }
    MenuState s;
    s.auto_time[0] = "11-29 00:49";
    Menu m;
    m.open_at(ph::kPageStates);
    // By the keys: all sixteen in turn, and down the columns.
    std::set<int> seen;
    for (int i = 0; i < ph::kStateCards; i++) {
        m.key(SDL_SCANCODE_RIGHT, s);
        seen.insert(m.auto_slot ? 100 + m.auto_slot : s.slot);
    }
    CHECK(seen.size() == size_t(ph::kStateCards) && m.auto_slot == 0 && s.slot == 1);
    m.key(SDL_SCANCODE_UP, s);
    CHECK(m.auto_slot == 1 && s.slot == 1);  // (from the first row up to the last)
    // One that is there: loaded by two Enters or L; never saved over.
    CHECK(m.key(SDL_SCANCODE_S, s) == MenuResult::None && !m.save_armed && m.key(SDL_SCANCODE_S, s) == MenuResult::None);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.load_armed && m.key(SDL_SCANCODE_RETURN, s) == MenuResult::LoadState);
    CHECK(m.key(SDL_SCANCODE_L, s) == MenuResult::LoadState);
    draw(m, s, 1920, 1080);
    const ph::Rect save = where("By itself"), load = where("Load auto 1");
    CHECK(m.click(save.x + 3, save.y + 3, 1920, 1080, 1, s) == MenuResult::None);
    CHECK(m.click(load.x + 3, load.y + 3, 1920, 1080, 1, s) == MenuResult::LoadState && m.auto_slot == 1);
    m.key(SDL_SCANCODE_RIGHT, s);  // (one that is not)
    CHECK(m.auto_slot == 2 && m.key(SDL_SCANCODE_L, s) == MenuResult::None && m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && !m.load_armed);
    m.open_at(ph::kPageStates);
    CHECK(m.auto_slot == 0);  // (opened again: the slot)
    // How often: in the settings, and off.
    m.open_at(ph::kPageSettings);
    draw(m, s, 1920, 1080);
    const ph::Rect row = where("Autosave"), ten = where("10 min");
    CHECK(ten.y >= row.y - 60);
    CHECK(m.click(ten.x + 3, ten.y + 3, 1920, 1080, 1, s) == MenuResult::Changed && s.autosave == 10);
    for (const int minutes : {15, 30, 0, 5, 10}) CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.autosave == minutes);
    s.autosave = 0;
    m.open_at(ph::kPageStates);
    draw(m, s, 1920, 1080);
    where("Autosaves (off)");
    ph::set_ui_spanish(true);
    s.autosave = 15;
    draw(m, s, 1920, 1080);
    where("Autoguardados, cada 15 min");
    ph::set_ui_spanish(false);
}

// The DS's clock: Real, or an hour that the keys (and a gamepad's arrows and stick) move one at a time.
void test_clock_row() {
    MenuState s;
    Menu m;
    m.open_at(ph::kPageSettings);
    s.clock = 12;
    draw(m, s, 1920, 1080);
    where("12:00");
    const ph::Rect later = where(">");
    CHECK(m.click(later.x + 3, later.y + 3, 1920, 1080, 1, s) == MenuResult::Changed && s.clock == 13);
    for (const int hour : {14, 15}) CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.clock == hour);
    for (const int hour : {14, 13, 12}) CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && s.clock == hour);
    s.clock = 23;
    CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.clock == 0);
    CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && s.clock == 23);
    // A or Enter: Real, and back to the hour it shows (the computer's now); from Real the arrows start at that hour.
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Changed && s.clock == -1);
    const std::time_t t = std::time(nullptr);
    const int now = std::localtime(&t)->tm_hour;
    CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.clock == (now + 1) % 24);
    s.clock = -1;
    CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && s.clock == (now + 23) % 24);
    s.clock = -1;
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Changed && s.clock == now);
}

void test_mouse_row() {
    MenuState s;
    CHECK(s.mouse == 2);  // kept on the touch screen unless chosen otherwise
    Menu m;
    m.open_at(ph::kPageSettings);
    m.selected = 4;
    const MenuState before = s;
    CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.mouse == 0);
    CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.mouse == 1);
    CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && s.mouse == 0);
    CHECK(s.layout == before.layout && s.frame == before.frame && s.gpu == before.gpu && s.scale == before.scale);
    CHECK(s.ds_model == before.ds_model && s.frame_color == before.frame_color);
}

// What is drawn round the screens: a golden DS Lite when they are together unless chosen otherwise; the model only with
// a console, the colour only with a frame.
void test_frame_rows() {
    using ph::Surround;
    MenuState s;
    CHECK(s.frame == Surround::Mixed && s.ds_model == 1 && s.frame_color == 0);
    Menu m;
    m.open_at(ph::kPageSettings);
    const auto right = [&](int row) { m.selected = row; return m.key(SDL_SCANCODE_RIGHT, s); };
    const auto left = [&](int row) { m.selected = row; return m.key(SDL_SCANCODE_LEFT, s); };
    for (const int want : {2, 3, 0, 1}) CHECK(right(2) == MenuResult::Changed && s.ds_model == want);
    for (int want = 1; want < ph::kFrameColorCount; want++) CHECK(right(3) == MenuResult::Changed && s.frame_color == want);
    CHECK(right(3) == MenuResult::Changed && s.frame_color == 0);
    CHECK(left(3) == MenuResult::Changed && s.frame_color == ph::kFrameColorCount - 1);
    CHECK(s.frame == Surround::Mixed && s.mouse == 2);
    CHECK(right(1) == MenuResult::Changed && s.frame == Surround::None);
    CHECK(right(2) == MenuResult::None && left(2) == MenuResult::None && s.ds_model == 1);
    CHECK(right(3) == MenuResult::None && s.frame_color == ph::kFrameColorCount - 1);
    CHECK(right(1) == MenuResult::Changed && s.frame == Surround::Simple);
    CHECK(right(2) == MenuResult::None && s.ds_model == 1);
    CHECK(right(3) == MenuResult::Changed && s.frame_color == 0);
    CHECK(right(1) == MenuResult::Changed && s.frame == Surround::Ds);
    CHECK(right(2) == MenuResult::Changed && s.ds_model == 2);
    CHECK(right(1) == MenuResult::Changed && s.frame == Surround::Mixed);
}

// The colours' ids are theirs alone, and an unknown one is the first.
void test_frame_colors() {
    for (int i = 0; i < ph::kFrameColorCount; i++) CHECK(ph::frame_color(ph::kFrameColors[i].id) == i);
    CHECK(ph::frame_color("") == 0 && ph::frame_color("purple") == 0);
}

// A settings row of colours shows them, the chosen one framed, and takes a click on one.
void test_swatches() {
    MenuState s;
    s.frame_color = 4;
    Menu m;
    m.open_at(ph::kPageSettings);
    draw(m, s, 1920, 1080, 1);
    std::vector<ph::Rect> at;
    for (const ph::FrameColor& f : ph::kFrameColors) {
        bool found = false;
        for (const Drawn& d : g_drawn)
            if (d.text.empty() && d.argb == f.swatch && d.at.w > 4 && d.at.h > 4 && !found) at.push_back(d.at), found = true;
        CHECK(found);
    }
    CHECK(at.size() == size_t(ph::kFrameColorCount));
    for (size_t i = 1; i < at.size(); i++) CHECK(at[i].x > at[i - 1].x + at[i - 1].w - 8 && std::abs(at[i].y - at[0].y) < 4);
    CHECK(at[4].w < at[3].w);  // (the chosen one's frame is thicker)
    for (int i = 0; i < ph::kFrameColorCount; i++) {
        CHECK(m.click(at[size_t(i)].x + 3, at[size_t(i)].y + 3, 1920, 1080, 1, s) == MenuResult::Changed && s.frame_color == i);
    }
    // (without a frame, dimmed and not to be had)
    s.frame = ph::Surround::None;
    draw(m, s, 1920, 1080, 1);
    for (const Drawn& d : g_drawn) CHECK(!(d.text.empty() && d.argb == ph::kFrameColors[4].swatch));
    CHECK(m.click(at[2].x + 3, at[2].y + 3, 1920, 1080, 1, s) == MenuResult::None && s.frame_color == ph::kFrameColorCount - 1);
}

// Everything drawn is in the window, every settings row above the hint's line, at the sizes a player may have.
void test_fits() {
    MenuState s;
    s.resume_time = "11-28 00:49";
    const struct { float w, h, ui; } sizes[] = {{1920, 1080, 1}, {1433, 768, 1}, {1280, 720, 1}, {1280, 800, 1},
                                                {1024, 600, 1}, {640, 480, 1}, {2560, 1440, 1.25f}, {3840, 2160, 2}};
    for (const auto& z : sizes)
        for (const int page : {ph::kPagePause, ph::kPageSettings, ph::kPageStates, ph::kPageTrophies}) {
            Menu m;
            m.open_at(page);
            m.pause_item = Menu::kPauseItems - 1;
            m.quit_armed = true;
            draw(m, s, z.w, z.h, z.ui);
            float hint = z.h;
            for (const Drawn& d : g_drawn)
                if (d.text.rfind("Esc: back", 0) == 0) hint = d.at.y;
            for (const Drawn& d : g_drawn) {
                const bool whole = d.at.w >= z.w - 0.5f || d.at.h >= z.h - 0.5f;  // (the shade, the panel and its lines)
                if (whole) continue;
                const bool in_x = d.at.x >= -0.5f && d.at.x + d.at.w <= z.w + 0.5f;
                const bool in_y = d.at.y >= -0.5f && d.at.y + d.at.h <= z.h + 0.5f;
                const bool least = page == ph::kPageTrophies && z.h < 700;  // (its list has a least height)
                if (!in_x || (!in_y && !least))
                    std::fprintf(stderr, "%g x %g, page %d: '%s' at %g, %g, %g x %g\n", z.w, z.h, page, d.text.c_str(), d.at.x,
                                 d.at.y, d.at.w, d.at.h);
                CHECK(in_x && (in_y || least));
                if (page == ph::kPageSettings && d.at.y < hint) CHECK(d.at.y + d.at.h <= hint + 0.5f);
            }
        }
}

// Quit chosen twice: the game is being quit (its resume state written), and nothing more can be chosen.
void test_quitting() {
    MenuState s;
    Menu m = paused();
    m.key(SDL_SCANCODE_UP, s);
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Quit);
    m.start_quitting();  // (main.cpp, menu_done)
    draw(m, s, 1920, 1080);
    const ph::Rect line = where("Saving...");
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None);
    CHECK(m.key(SDL_SCANCODE_ESCAPE, s) == MenuResult::None);
    CHECK(m.click(line.x + 3, line.y + 3, 1920, 1080, 1, s) == MenuResult::None);
    CHECK(!m.hover(line.x + 3, line.y - 80, 1920, 1080));
    CHECK(m.open && m.page == ph::kPagePause && m.pause_item == Menu::kPauseItems - 1);
}

// The settings' buttons, Quit and Continue, by key and by click: asked for twice, anything else in between and it is
// from the start again. Quit from there too shows the pause page saying so.
void test_settings_buttons() {
    MenuState s;
    s.resume_time = "11-28 00:49";
    s.layout = ph::Layout::Auto;
    const struct { int ups; const char* label; const char* armed; MenuResult result; } buttons[] = {
        {1, "Quit the game", "Quit? Once more", MenuResult::Quit},
        {2, "Continue from 11-28 00:49", "Continue from there? Once more", MenuResult::Continue}};
    for (const auto& b : buttons) {
        Menu m;
        m.open_at(ph::kPageSettings);
        for (int i = 0; i < b.ups; i++) m.key(SDL_SCANCODE_UP, s);
        for (const SDL_Scancode k : {SDL_SCANCODE_RETURN, SDL_SCANCODE_SPACE}) {
            CHECK(m.key(k, s) == MenuResult::None);
            draw(m, s, 1920, 1080);
            where(b.armed);
            m.key(SDL_SCANCODE_UP, s);
            m.key(SDL_SCANCODE_DOWN, s);
            CHECK(m.armed_row == -1);
            CHECK(m.key(k, s) == MenuResult::None);
            CHECK(m.key(k, s) == b.result);
        }
        // By clicks; a click on something else in between.
        m.open_at(ph::kPageSettings);
        draw(m, s, 1920, 1080);
        const ph::Rect at = where(b.label), other = where("Simple");
        const auto click = [&](const ph::Rect& r) { return m.click(r.x + 3, r.y + 3, 1920, 1080, 1, s); };
        CHECK(click(at) == MenuResult::None);
        CHECK(click(other) == MenuResult::Changed);
        CHECK(click(at) == MenuResult::None);
        CHECK(click(at) == b.result);
        // Armed, then left: from the start again.
        m = paused();
        m.key(SDL_SCANCODE_F1, s);
        CHECK(m.selected == 0);
        for (int i = 0; i < b.ups; i++) m.key(SDL_SCANCODE_UP, s);
        m.key(SDL_SCANCODE_RETURN, s);
        CHECK(m.armed_row >= 0);
        m.click(2, 2, 1920, 1080, 1, s);
        CHECK(m.page == ph::kPagePause && m.armed_row == -1);
        // The page entered again, by the pause page's line: its first row, not the button.
        m.key(SDL_SCANCODE_DOWN, s);
        m.key(SDL_SCANCODE_DOWN, s);
        m.key(SDL_SCANCODE_RETURN, s);
        CHECK(m.page == ph::kPageSettings && m.selected == 0);
        m.key(SDL_SCANCODE_UP, s);
        m.key(SDL_SCANCODE_ESCAPE, s);
        m.key(SDL_SCANCODE_F1, s);
        CHECK(m.page == ph::kPageSettings && m.selected == 0);
    }
    // Nothing to continue from: nothing asked.
    s.resume_time.clear();
    Menu m;
    m.open_at(ph::kPageSettings);
    m.key(SDL_SCANCODE_UP, s);
    m.key(SDL_SCANCODE_UP, s);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.armed_row == -1);
    // The row of the last time is not remembered into the next.
    m.open_at(ph::kPageSettings);
    CHECK(m.selected == 0);
    // Quit from the settings: the pause page says so.
    m.start_quitting();
    draw(m, s, 1920, 1080);
    where("Saving...");
}

// A state is loaded with Enter (a gamepad's A) only when asked for twice: it is also what chose the page.
void test_load_twice() {
    MenuState s;
    s.slot_time[0] = "11-28 00:49";
    Menu m = paused();
    m.key(SDL_SCANCODE_DOWN, s);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.page == ph::kPageStates);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.load_armed);
    draw(m, s, 1920, 1080);
    where("Load? Once more");
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::LoadState);
    // Anything else in between: asked for anew.
    for (const SDL_Scancode k : {SDL_SCANCODE_RIGHT, SDL_SCANCODE_S, SDL_SCANCODE_TAB, SDL_SCANCODE_ESCAPE}) {
        m = paused();
        s.slot = 1;
        m.key(SDL_SCANCODE_DOWN, s);
        m.key(SDL_SCANCODE_RETURN, s);
        m.key(SDL_SCANCODE_RETURN, s);
        CHECK(m.load_armed);
        m.key(k, s);
        CHECK(!m.load_armed);
    }
    // An empty slot: nothing to load. L: at once, as the button.
    m = paused();
    m.page = ph::kPageStates;
    s.slot = 2;
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && !m.load_armed);
    s.slot = 1;
    CHECK(m.key(SDL_SCANCODE_L, s) == MenuResult::LoadState);
}

// A state is saved with S at once where there is none; over another only when asked for twice (S may be a key that
// walks, held as the page is opened).
void test_save_twice() {
    MenuState s;
    s.slot_time[0] = "11-28 00:49";
    const auto page = [&s] {
        Menu m = paused();
        s.slot = 1;
        m.key(SDL_SCANCODE_DOWN, s);
        m.key(SDL_SCANCODE_RETURN, s);
        CHECK(m.page == ph::kPageStates);
        return m;
    };
    Menu m = page();
    CHECK(m.key(SDL_SCANCODE_S, s) == MenuResult::None && m.save_armed);
    draw(m, s, 1920, 1080);
    where("Over it? Once more");
    CHECK(m.key(SDL_SCANCODE_S, s) == MenuResult::SaveState && !m.save_armed);
    CHECK(m.key(SDL_SCANCODE_S, s) == MenuResult::None);  // (and again for the next)
    for (const SDL_Scancode k : {SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN, SDL_SCANCODE_TAB, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_W}) {
        m = page();
        m.key(SDL_SCANCODE_S, s);
        CHECK(m.save_armed);
        m.key(k, s);
        CHECK(!m.save_armed);
    }
    m = page();
    m.key(SDL_SCANCODE_S, s);
    m.click(2, 2, 1920, 1080, 1, s);
    CHECK(!m.save_armed);
    m = page();
    m.key(SDL_SCANCODE_RIGHT, s);
    CHECK(s.slot == 2 && m.key(SDL_SCANCODE_S, s) == MenuResult::SaveState);
    // The button, by the mouse: at once.
    m = page();
    draw(m, s, 1920, 1080);
    const ph::Rect save = where("Save to 1");
    CHECK(m.click(save.x + 3, save.y + 3, 1920, 1080, 1, s) == MenuResult::SaveState);
    s.slot = 1;
}

// The fairy stays inside the frame and off the letters, at any size, on the longest lines of both languages; so does
// the tip under them.
void test_fairy_in_frame() {
    MenuState s;
    s.layout = ph::Layout::Auto;
    for (const bool spanish : {false, true}) {
        ph::set_ui_spanish(spanish);
        for (float h = 300; h <= 2200; h += 20)
            for (const float w : {h, h * 4 / 3, h * 16 / 9})
                for (const bool armed : {false, true}) {
                    Menu m = paused();
                    m.pause_item = Menu::kPauseItems - 1;
                    m.quit_armed = armed;
                    g_drawn.clear();
                    ph::MenuArt a = art();
                    a.fairy = {ph::SpriteRect{0, 0, 32, 32}, ph::SpriteRect{40, 0, 32, 32}};
                    ph::GlPresenter gl;
                    m.draw(gl, s, w, h, 1, 60, a, [](int, const ph::Rect&) {});
                    const ph::Rect f = where("sprite");
                    const ph::Rect t = where(ph::tr(armed ? "Quit? Once more" : "Quit the game",
                                                    armed ? "\xC2\xBFSalir? Otra vez" : "Salir del juego"));
                    const ph::Rect list = m.pause_geometry(w, h).list;
                    const float u = std::min(w, h) / 900.0f, left = list.x;
                    const ph::Rect tip = where(ph::tr("Right click: swap screens", "Clic derecho: cambiar pantallas"));
                    CHECK(tip.x >= left + 10.0f * u && tip.x + tip.w <= left + list.w - 10.0f * u);
                    CHECK(f.x >= left + 8.0f * u - 1);
                    CHECK(f.x + f.w * 0.85f <= t.x + 1.5f);
                }
    }
    ph::set_ui_spanish(false);
}

// The pause page's pictures: its pointer beside the chosen line, its letters at whole scales.
void test_pause_draw() {
    MenuState s;
    Menu m = paused();
    draw(m, s, 1920, 1080);
    CHECK(where("Resume").h == 16 * 3 && where("Paused").h == 16 * 4);
    const ph::Rect first = where("sprite");
    CHECK(first.x + first.w < where("Resume").x && first.y < where("Resume").y + where("Resume").h && first.y + first.h > where("Resume").y);
    m.pause_item = 4;
    draw(m, s, 1920, 1080);
    const ph::Rect third = where("sprite");
    CHECK(third.x + third.w < where("Trophies").x && third.y < where("Trophies").y + where("Trophies").h && third.y + third.h > where("Trophies").y);
    // (with a gamepad, what it has for that)
    s.layout = ph::Layout::Auto;
    draw(m, s, 1920, 1080);
    where("Right click: swap screens");
    m.controls.used(true);
    draw(m, s, 1920, 1080);
    CHECK(!drawn("Right click: swap screens"));
    where(ph::binding_name(s.controls[ph::Action::Swap][2]) + ": swap screens");
    m.controls.used(false);
    s.layout = ph::Layout::Top;
    draw(m, s, 1920, 1080);
    where("Esc: resume");
    s.layout = ph::Layout::Auto;  // (there is a swap to tell of)
    ph::set_ui_spanish(true);
    m.pause_item = 5;
    m.quit_armed = true;
    draw(m, s, 1920, 1080);
    const ph::Rect tip = where("Clic derecho: cambiar pantallas");
    const ph::Rect list = m.pause_geometry(1920, 1080).list;
    CHECK(tip.x >= list.x + 12 && tip.x + tip.w <= list.x + list.w - 12);
    where("Pausa");
    where("Continuar");
    where("\xBFSalir? Otra vez");  // (Latin-1)
    ph::set_ui_spanish(false);
}

void test_gamepad() {
    CHECK(ph::menu_key_for(SDL_GAMEPAD_BUTTON_EAST) == SDL_SCANCODE_RETURN);
    CHECK(ph::menu_key_for(SDL_GAMEPAD_BUTTON_START) == SDL_SCANCODE_RETURN);
    CHECK(ph::menu_key_for(SDL_GAMEPAD_BUTTON_SOUTH) == SDL_SCANCODE_ESCAPE);
    CHECK(ph::menu_key_for(SDL_GAMEPAD_BUTTON_LEFT_STICK) == SDL_SCANCODE_ESCAPE);
    CHECK(ph::menu_key_for(SDL_GAMEPAD_BUTTON_DPAD_DOWN) == SDL_SCANCODE_DOWN);
    CHECK(ph::menu_key_for(SDL_GAMEPAD_BUTTON_RIGHT_STICK) == SDL_SCANCODE_UNKNOWN);
}

// ---- the Controls page ----------------------------------------------------------------------------------------------
using ph::Action;
using ph::Binding;
using ph::Controls;
using ph::ControlsPage;

Menu controls_page(int tab = ControlsPage::kSimple) {
    Menu m;
    m.open_at(ph::kPagePause);
    MenuState s;
    for (int i = 0; i < 3; i++) m.key(SDL_SCANCODE_DOWN, s);
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.page == ph::kPageControls && m.controls.tab == ControlsPage::kSimple && m.controls.on_tabs);
    m.controls.tab = tab;
    m.tick(1000);
    return m;
}

// The advanced page's line of `a`.
int line_of(Action a) {
    for (int i = 0; i < ControlsPage::lines(); i++)
        if (ControlsPage::line(i).kind == ControlsPage::Line::Act && ControlsPage::line(i).what == int(a)) return i;
    std::exit(1);
}
int help_line(int help) {
    for (int i = 0; i < ControlsPage::lines(); i++)
        if (ControlsPage::line(i).kind == ControlsPage::Line::Help && ControlsPage::line(i).what == help) return i;
    std::exit(1);
}

void test_controls_open() {
    MenuState s;
    // From the pause page, its tabs by the arrows or Tab, into one and out of it; Esc: the pause page; again: the game.
    Menu m = controls_page();
    for (const int tab : {1, 0}) {
        m.key(SDL_SCANCODE_RIGHT, s);
        CHECK(m.controls.tab == tab && m.controls.on_tabs);
    }
    m.key(SDL_SCANCODE_LEFT, s);
    CHECK(m.controls.tab == ControlsPage::kAdvanced);
    m.key(SDL_SCANCODE_TAB, s);
    CHECK(m.controls.tab == ControlsPage::kSimple);
    for (int tab = 0; tab < ControlsPage::kTabs; tab++) {
        m = controls_page(tab);
        m.key(SDL_SCANCODE_DOWN, s);
        CHECK(!m.controls.on_tabs && m.controls.tab == tab);
        for (int i = 0; i < 60 && !m.controls.on_tabs; i++) m.key(SDL_SCANCODE_UP, s);
        CHECK(m.controls.on_tabs && m.controls.tab == tab);
        m.key(SDL_SCANCODE_RETURN, s);
        CHECK(!m.controls.on_tabs && !m.capturing());
        m.key(SDL_SCANCODE_ESCAPE, s);
        CHECK(m.open && m.page == ph::kPagePause && m.pause_item == 3);
        m.key(SDL_SCANCODE_ESCAPE, s);
        CHECK(!m.open);
    }
    // F1 closes it all, as the other pages.
    m = controls_page(ControlsPage::kSimple);
    m.key(SDL_SCANCODE_F1, s);
    CHECK(!m.open);
    CHECK(s.controls == Controls());
}

// Everything is in the window, in both languages, whatever is assigned, on every model of the console; no key's box over
// another's, and the labels' lines in their places.
void test_controls_fits() {
    MenuState many;
    ph::set_wasd(many.controls, true);
    ph::assign(many.controls, Action::A, 0, Binding::key(SDL_SCANCODE_KP_ENTER));
    ph::assign(many.controls, Action::A, 1, Binding::key(SDL_SCANCODE_SCROLLLOCK));
    ph::assign(many.controls, Action::Swap, 1, Binding::mouse(SDL_BUTTON_MIDDLE));
    ph::assign(many.controls, Action::R, 3, Binding::axis(SDL_GAMEPAD_AXIS_RIGHTY, true));
    ph::assign(many.controls, Action::Pause, 1, Binding::key(SDL_SCANCODE_CAPSLOCK));
    for (const bool spanish : {false, true})
        for (const auto& z : kSizes)
            for (int tab = 0; tab < ControlsPage::kTabs; tab++)
                for (int model = 0; model < ph::console::kModelCount; model++)
                    for (const int how : {0, 1, 2, 3, 4, 5}) {  // (from 3: the new way of playing)
                        ph::set_ui_spanish(spanish);
                        MenuState s = how % 3 ? many : MenuState();
                        const bool direct = how >= 3;
                        ph::set_direct(s.controls, direct);
                        if (how > 3) ph::assign(s.controls, Action::Spin, 1, Binding::key(SDL_SCANCODE_SCROLLLOCK));
                        s.ds_model = model;
                        Menu m = controls_page(tab);
                        m.controls.on_tabs = how % 3 == 0;
                        m.controls.row = how % 3 == 2 ? ControlsPage::lines(direct) - 1 : line_of(Action::Swap);
                        if (how % 3 == 1) m.controls.under = how == 1 ? ControlsPage::kWays : ControlsPage::kRestoreBox;
                        if (how % 3 == 2 && tab == ControlsPage::kSimple) m.controls.ask(Action::L, -1);
                        draw_at(m, s, z.w, z.h);
                        CHECK(!g_drawn.empty());
                        CHECK((tab == ControlsPage::kAdvanced) || (g_console.model == model && g_console.body.w > 0));
                        for (const Drawn& d : g_drawn) {
                            const bool in = d.at.x >= -0.5f && d.at.x + d.at.w <= z.w + 0.5f && d.at.y >= -0.5f && d.at.y + d.at.h <= z.h + 0.5f;
                            if (!in)
                                std::fprintf(stderr, "%g x %g, tab %d, model %d, %d: '%s' at %g, %g, %g x %g\n", z.w, z.h, tab, model, how,
                                             d.text.c_str(), d.at.x, d.at.y, d.at.w, d.at.h);
                            CHECK(in && d.at.w >= 0 && d.at.h >= 0);
                        }
                        // (letters over letters: a text's shadow is the same text, half a pixel beside it)
                        for (size_t i = 0; i < g_drawn.size(); i++)
                            for (size_t j = i + 1; j < g_drawn.size(); j++) {
                                const Drawn &a = g_drawn[i], &b = g_drawn[j];
                                if (a.text.empty() || b.text.empty() || a.text == b.text || a.text == "sprite" || b.text == "sprite") continue;
                                const float cut = std::min(a.at.h, b.at.h) * 0.30f;  // (the box has room over and under the letters)
                                const bool over = a.at.x < b.at.x + b.at.w - 1 && b.at.x < a.at.x + a.at.w - 1 &&
                                                  a.at.y + cut < b.at.y + b.at.h && b.at.y + cut < a.at.y + a.at.h;
                                if (over)
                                    std::fprintf(stderr, "%g x %g, tab %d, model %d, %d: '%s' (%g, %g, %g x %g) over '%s' (%g, %g, %g x %g)\n", z.w,
                                                 z.h, tab, model, how, a.text.c_str(), a.at.x, a.at.y, a.at.w, a.at.h, b.text.c_str(), b.at.x,
                                                 b.at.y, b.at.w, b.at.h);
                                CHECK(!over);
                            }
                    }
    ph::set_ui_spanish(false);
}

// The console on the page is the player's, or the golden Lite when theirs is not drawn; its buttons go down as held.
void test_controls_console() {
    MenuState s;
    s.ds_model = 2, s.frame_color = 5;
    Menu m = controls_page(ControlsPage::kSimple);
    draw_at(m, s, 1920, 1080, 1000, ph::action_bit(Action::A) | ph::action_bit(Action::L) | ph::action_bit(Action::Shout));
    CHECK(g_console.model == 2 && g_console.color == 5);
    CHECK(g_console.pressed == (ph::action_bit(Action::A) | ph::action_bit(Action::L)));
    s.frame = ph::Surround::Simple;
    draw_at(m, s, 1920, 1080);
    CHECK(g_console.model == 1 && g_console.color == 0 && g_console.pressed == 0);
}

void test_controls_simple() {
    MenuState s;
    Menu m = controls_page();
    draw_at(m, s, 1920, 1080);
    // Both devices' caps, the DS's and the port's own; nothing of the new way of playing.
    for (const char* t : {"X", "Z", "Q", "Enter", "Right Shift", "Backspace", "Tab", "Right click", "Esc", "F1", "F5", "M", "LB", "Start", "View", "L3", "R3", "LT",
                          "Keyboard", "Gamepad", "Movement", "Original", "New", "Restore", "Game", "Screens and microphone"}) CHECK(drawn(t));
    CHECK(!drawn("Slash") && !drawn("Dynamic"));
    // Down from the tabs: a button of the DS's; on, under them all, the way of playing, and Restore, asked for twice.
    m.key(SDL_SCANCODE_DOWN, s);
    CHECK(!m.controls.on_tabs && m.controls.under == ControlsPage::kButtons && m.controls.button == Action::A);
    s.controls.mic_toggle = true;
    ph::assign(s.controls, Action::A, 0, Binding::key(SDL_SCANCODE_J));
    for (int i = 0; i < 8 && m.controls.under == ControlsPage::kButtons; i++) m.key(SDL_SCANCODE_DOWN, s);
    CHECK(m.controls.under == ControlsPage::kWays);
    CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::None && !s.controls.direct);  // (it is that)
    CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.controls.direct);
    draw_at(m, s, 1920, 1080);
    for (const char* t : {"Slash", "Thrust", "Spin", "Roll", "Action", "Lock on", "Item", "Next item", "Previous", "RB", "RT", "LT", "LB", "What Link does"}) CHECK(drawn(t));
    CHECK(s.controls[Action::A][0] == Binding::key(SDL_SCANCODE_X));  // (its own keys)
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Changed && !s.controls.direct);
    CHECK(s.controls[Action::A][0] == Binding::key(SDL_SCANCODE_J));
    m.key(SDL_SCANCODE_DOWN, s);
    CHECK(m.controls.under == ControlsPage::kRestoreBox);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && s.controls != Controls());
    draw_at(m, s, 1920, 1080);
    CHECK(drawn("Sure? Again"));
    m.key(SDL_SCANCODE_UP, s), m.key(SDL_SCANCODE_DOWN, s);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Changed && s.controls == Controls());
    m.key(SDL_SCANCODE_UP, s), m.key(SDL_SCANCODE_UP, s);
    CHECK(m.controls.under == ControlsPage::kButtons);
    // The port's own: chosen and changed as the buttons are. The pause keeps Esc: another key is its second.
    m.controls.button = Action::Pause;
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.key(SDL_SCANCODE_KP_9, s) == MenuResult::Changed && s.controls[Action::Pause][0] == Binding::key(SDL_SCANCODE_ESCAPE) &&
          s.controls[Action::Pause][1] == Binding::key(SDL_SCANCODE_KP_9));
    m.controls.button = Action::Swap;
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.capture(Binding::pad(SDL_GAMEPAD_BUTTON_MISC1), s) == MenuResult::Changed && s.controls[Action::Swap][2] == Binding::pad(SDL_GAMEPAD_BUTTON_MISC1));
    s.controls = Controls();
    // By the mouse.
    for (const auto& z : kSizes) {
        m = controls_page();
        ph::assign(s.controls, Action::A, 0, Binding::key(SDL_SCANCODE_J));
        draw_at(m, s, z.w, z.h);
        const auto click = [&](const std::string& t) {
            const ph::Rect r = where(t);
            return m.click(r.x + r.w / 2, r.y + r.h / 2, z.w, z.h, 1, s);
        };
        CHECK(click("New") == MenuResult::Changed && s.controls.direct && click("New") == MenuResult::None);
        draw_at(m, s, z.w, z.h);
        CHECK(click("Original") == MenuResult::Changed && !s.controls.direct);
        draw_at(m, s, z.w, z.h);
        CHECK(click("Restore") == MenuResult::None);
        CHECK(click("Restore") == MenuResult::Changed && s.controls == Controls());
        for (const int tab : {1, 0}) {
            draw_at(m, s, z.w, z.h);
            click(tab == 1 ? "Advanced" : "Simple");
            CHECK(m.controls.tab == tab);
        }
    }
}

void test_controls_capture() {
    MenuState s;
    Menu m = controls_page(ControlsPage::kAdvanced);
    // Asked for by Enter; Esc: nothing; a key: it is. Neither does what it does.
    m.key(SDL_SCANCODE_DOWN, s);
    CHECK(m.controls.row == line_of(Action::A) && m.controls.col == 0);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.capturing());
    draw_at(m, s, 1920, 1080);
    CHECK(drawn("Press... 5"));
    draw_at(m, s, 1920, 1080, 1000 + 4200);
    CHECK(drawn("Press... 1"));
    CHECK(m.key(SDL_SCANCODE_ESCAPE, s) == MenuResult::None);
    CHECK(!m.capturing() && m.open && m.page == ph::kPageControls && s.controls == Controls());
    for (const SDL_Scancode k : {SDL_SCANCODE_F1, SDL_SCANCODE_TAB, SDL_SCANCODE_DELETE, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_UP, SDL_SCANCODE_RETURN,
                                 SDL_SCANCODE_J}) {
        s.controls = Controls();
        m.key(SDL_SCANCODE_RETURN, s);
        CHECK(m.key(k, s) == MenuResult::Changed);
        CHECK(!m.capturing() && m.open && m.page == ph::kPageControls && m.controls.row == line_of(Action::A));
        CHECK(s.controls[Action::A][0] == Binding::key(k));
    }
    // From another: it says whose it was, for a while.
    s.controls = Controls();
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.capture(Binding::key(SDL_SCANCODE_Z), s) == MenuResult::Changed);
    CHECK(!s.controls[Action::B][0]);
    draw_at(m, s, 1920, 1080, 1100);
    CHECK(drawn("Taken from: Button B"));
    CHECK(!m.tick(2000) && m.tick(6000));
    draw_at(m, s, 1920, 1080, 6000);
    CHECK(!drawn("Taken from: Button B"));
    // Not waited for longer than it says.
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.capturing() && !m.tick(6000 + ControlsPage::kAskMs - 1) && m.capturing());
    CHECK(m.tick(6000 + ControlsPage::kAskMs) && !m.capturing());
    // Keys for the gamepad's places, and buttons for the keys': no. Alt, the mouse's left button: still waiting.
    const Controls before = s.controls;
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.capture(Binding::key(SDL_SCANCODE_LALT), s) == MenuResult::None && m.capturing());
    CHECK(m.capture(Binding::mouse(SDL_BUTTON_LEFT), s) == MenuResult::None && m.capturing());
    CHECK(m.capture(Binding::pad(SDL_GAMEPAD_BUTTON_WEST), s) == MenuResult::None && !m.capturing());
    m.controls.col = 2;
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.controls.capturing_pad());
    CHECK(m.capture(Binding::key(SDL_SCANCODE_K), s) == MenuResult::None && m.capturing());
    CHECK(s.controls == before);
    CHECK(m.capture(Binding::axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true), s) == MenuResult::Changed);
    CHECK(s.controls[Action::A][2] == Binding::axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true));
    // The mouse's right button, for a key's place.
    m.controls.col = 1;
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.capture(Binding::mouse(SDL_BUTTON_RIGHT), s) == MenuResult::Changed && s.controls[Action::A][1] == Binding::mouse(SDL_BUTTON_RIGHT));
    // Into an empty second place: the first (the cell goes with it).
    m.controls.row = line_of(Action::LinkUp), m.controls.col = 1;
    m.key(SDL_SCANCODE_RETURN, s);
    m.key(SDL_SCANCODE_T, s);
    CHECK(s.controls[Action::LinkUp][0] == Binding::key(SDL_SCANCODE_T) && m.controls.col == 0);
    // The left stick while it is Link's.
    s.stick = true;
    m.controls.col = 2;
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.capture(Binding::axis(SDL_GAMEPAD_AXIS_LEFTY, false), s) == MenuResult::None && !s.controls[Action::LinkUp][2]);
    draw_at(m, s, 1920, 1080, 12000);
    CHECK(drawn("The left stick moves Link"));
    // Cleared: Delete, Backspace. The pause's Esc is not, nor its gamepad's last one.
    m.controls.row = line_of(Action::Fps), m.controls.col = 0;
    CHECK(m.key(SDL_SCANCODE_DELETE, s) == MenuResult::Changed && !s.controls[Action::Fps][0]);
    m.controls.row = line_of(Action::Shot);
    CHECK(m.key(SDL_SCANCODE_BACKSPACE, s) == MenuResult::Changed && !s.controls[Action::Shot][0]);
    m.controls.row = line_of(Action::Pause);
    CHECK(m.key(SDL_SCANCODE_DELETE, s) == MenuResult::None && s.controls[Action::Pause][0] == Binding::key(SDL_SCANCODE_ESCAPE));
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && !m.capturing());
    draw_at(m, s, 1920, 1080, 12000);
    CHECK(drawn("Esc is always the pause"));
    // (with a gamepad: Start, held, is a way in: the pause's own may go; not both)
    m.controls.col = 2;
    CHECK(m.key(SDL_SCANCODE_DELETE, s) == MenuResult::Changed && !s.controls[Action::Pause][2]);
    m.controls.row = line_of(Action::Start);
    CHECK(m.key(SDL_SCANCODE_DELETE, s) == MenuResult::None && s.controls[Action::Start][2]);
    draw_at(m, s, 1920, 1080, 12000);
    CHECK(drawn("The pause needs a button"));
    m.controls.row = line_of(Action::Pause);
    // Left in the middle of it: nothing waits.
    m.controls.row = line_of(Action::X);
    m.key(SDL_SCANCODE_RETURN, s);
    m.open_at(ph::kPagePause);
    CHECK(!m.capturing() && !m.controls.capturing());
}

// Down the whole list and up again, every line once, and the chosen one always in view.
void test_controls_list() {
    MenuState s;
    for (const auto& z : kSizes) {
        Menu m = controls_page(ControlsPage::kAdvanced);
        m.key(SDL_SCANCODE_DOWN, s);
        int last = 0, lines = 0;
        for (int i = 0; i < 100; i++) {
            CHECK(m.controls.row > last && ControlsPage::line(m.controls.row).kind != ControlsPage::Line::Head);
            last = m.controls.row, lines++;
            draw_at(m, s, z.w, z.h);
            if (ControlsPage::line(last).kind == ControlsPage::Line::Act) CHECK(drawn("sprite"));
            m.key(SDL_SCANCODE_DOWN, s);
            if (m.controls.row == last) break;
        }
        CHECK(lines == ph::kActionCount - ph::kDirectActions + 10 && last == ControlsPage::lines() - 1);
        for (int i = 0; i < lines; i++) m.key(SDL_SCANCODE_UP, s);
        CHECK(m.controls.on_tabs && m.controls.row == 1);
        m.key(SDL_SCANCODE_DOWN, s);
        for (int i = 0; i < 20; i++) m.key(SDL_SCANCODE_PAGEDOWN, s);
        CHECK(m.controls.row == ControlsPage::lines() - 1 && !m.controls.on_tabs);
        for (int i = 0; i < 20; i++) m.key(SDL_SCANCODE_PAGEUP, s);
        CHECK(m.controls.row == 1 && !m.controls.on_tabs);
    }
}

// The new way of playing in the list: its own lines; changed there, the same line stays chosen.
void test_controls_direct() {
    MenuState s;
    Menu m = controls_page(ControlsPage::kAdvanced);
    m.controls.on_tabs = false;
    m.controls.row = help_line(ControlsPage::kMovement);
    draw_at(m, s, 1920, 1080);
    CHECK(drawn("Movement") && drawn("Move with WASD"));
    CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.controls.direct);
    const auto line = [&](int i) { return ControlsPage::line(i, true); };
    CHECK(line(m.controls.row).kind == ControlsPage::Line::Help && line(m.controls.row).what == ControlsPage::kMovement);
    draw_at(m, s, 1920, 1080);
    CHECK(drawn("Movement") && !drawn("Move with WASD"));
    int moves = 0;
    for (int i = 0; i < ControlsPage::lines(true); i++) moves += line(i).kind == ControlsPage::Line::Act && line(i).what >= ph::kFirstMove;
    CHECK(moves == ph::kDirectActions - 1 + 2);  // (the jump is the thrust's; the items, turned to)
    for (int i = 0; i < ControlsPage::lines(); i++)
        CHECK(ControlsPage::line(i).kind != ControlsPage::Line::Act || ControlsPage::line(i).what < ph::kFirstMove ||
              ControlsPage::line(i).what >= int(Action::NextItem));
    // How fast he aims, of five.
    m.controls.row--;
    while (line(m.controls.row).what != ControlsPage::kAimSpeed || line(m.controls.row).kind != ControlsPage::Line::Help) m.controls.row++;
    draw_at(m, s, 1920, 1080);
    for (const char* t : {"Aiming speed", "Slowest", "Slow", "Fast", "Fastest"}) CHECK(drawn(t));
    CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && s.controls.aim_speed == 1);
    CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && s.controls.aim_speed == 4);
    {
        const ph::Rect r = where("Slow");
        CHECK(m.click(r.x + r.w / 2, r.y + r.h / 2, 1920, 1080, 1, s) == MenuResult::Changed && s.controls.aim_speed == 1);
    }
    // A key for a move; the left stick is Link's.
    m.controls.row = 6, m.controls.col = 0;
    CHECK(line(6).what == int(Action::Slash));
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.key(SDL_SCANCODE_V, s) == MenuResult::Changed && s.controls[Action::Slash][0] == Binding::key(SDL_SCANCODE_V));
    m.controls.col = 2;
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.capture(Binding::axis(SDL_GAMEPAD_AXIS_LEFTX, true), s) == MenuResult::None);
    // Back to the game's own from a line it has not: somewhere it has.
    ph::set_direct(s.controls, false);
    m.controls.row = ControlsPage::lines(true) - 1;
    draw_at(m, s, 1920, 1080);
    m.key(SDL_SCANCODE_UP, s);
    CHECK(m.controls.row >= 1 && m.controls.row < ControlsPage::lines());
    CHECK(!s.controls[Action::Slash][0] && s.controls.other[size_t(Action::Slash)][0] == Binding::key(SDL_SCANCODE_V));
}

// The dynamic page with the new way of playing: what Link does beside the lid, chosen and changed as the DS's buttons are.
void test_controls_dynamic_direct() {
    MenuState s;
    Menu m = controls_page(ControlsPage::kSimple);
    m.controls.on_tabs = false;
    draw_at(m, s, 1920, 1080);
    CHECK(!drawn("Slash") && drawn("Movement") && drawn("New") && drawn("Stack"));
    // Chosen there by the mouse; by the keys, under the buttons.
    {
        const ph::Rect r = where("New");
        CHECK(m.click(r.x + r.w / 2, r.y + r.h / 2, 1920, 1080, 1, s) == MenuResult::Changed && s.controls.direct);
    }
    draw_at(m, s, 1920, 1080);
    for (const char* t : {"What Link does", "Slash", "Thrust", "Spin", "Roll", "Action", "Lock on", "Item", "Next item", "Previous", "Swap", "Shout", "Blow"}) CHECK(drawn(t));
    m.controls.button = Action::Select, m.controls.under = ControlsPage::kButtons;
    for (int i = 0; i < 6 && m.controls.under == ControlsPage::kButtons; i++) m.key(SDL_SCANCODE_DOWN, s);
    CHECK(m.controls.under == ControlsPage::kWays);
    CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && !s.controls.direct);
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Changed && s.controls.direct);
    m.key(SDL_SCANCODE_UP, s);
    CHECK(m.controls.under == ControlsPage::kButtons);
    // Up from the buttons, into the lists; over them, the tabs. All of them are reached, and back.
    for (const Action from : {Action::L, Action::R}) {
        m.controls.button = from, m.controls.on_tabs = false;
        std::vector<Action> seen;
        for (int i = 0; i < 30 && !m.controls.on_tabs; i++) {
            m.key(SDL_SCANCODE_UP, s);
            if (int(m.controls.button) >= ph::kDsButtons) seen.push_back(m.controls.button);
        }
        CHECK(m.controls.on_tabs && seen.size() >= 6);
        CHECK(std::find(seen.begin(), seen.end(), from == Action::L ? Action::Slash : Action::Item) != seen.end());
    }
    m.controls.on_tabs = false, m.controls.button = Action::Slash;
    m.key(SDL_SCANCODE_RIGHT, s);
    CHECK(m.controls.button == Action::Item);
    m.key(SDL_SCANCODE_LEFT, s);
    CHECK(m.controls.button == Action::Slash);
    for (int i = 0; i < 5; i++) m.key(SDL_SCANCODE_DOWN, s);
    CHECK(m.controls.button == Action::Lock);
    m.key(SDL_SCANCODE_DOWN, s);
    CHECK(m.controls.button == Action::L);
    // Changed: by Enter and a key; by a button; by the mouse, twice on it. Erased.
    m.controls.button = Action::Thrust;
    CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.capturing());
    draw_at(m, s, 1920, 1080);
    CHECK(drawn("Press... 5"));
    CHECK(m.key(SDL_SCANCODE_V, s) == MenuResult::Changed && s.controls[Action::Thrust][0] == Binding::key(SDL_SCANCODE_V));
    m.key(SDL_SCANCODE_RETURN, s);
    CHECK(m.capture(Binding::pad(SDL_GAMEPAD_BUTTON_WEST), s) == MenuResult::Changed && s.controls[Action::Thrust][2] == Binding::pad(SDL_GAMEPAD_BUTTON_WEST));
    CHECK(!s.controls[Action::Slash][2]);  // (it was its)
    for (const auto& z : kSizes) {
        draw_at(m, s, z.w, z.h);
        const ph::Rect r = where("Spin");
        m.hover(r.x + r.w / 2, r.y + r.h / 2, z.w, z.h, &s);
        CHECK(m.controls.button == Action::Spin && !m.controls.on_tabs);
        CHECK(m.click(r.x + r.w / 2, r.y + r.h / 2, z.w, z.h, 1, s) == MenuResult::None && m.capturing());
        CHECK(m.key(SDL_SCANCODE_ESCAPE, s) == MenuResult::None && !m.capturing());
        m.controls.button = Action::A;
    }
    m.controls.button = Action::Roll;
    CHECK(m.key(SDL_SCANCODE_DELETE, s) == MenuResult::Changed && !s.controls[Action::Roll][0]);
    // A key that does one of them: that one is chosen.
    m.controls.button = Action::A;
    m.key(SDL_SCANCODE_J, s);
    CHECK(m.controls.button == Action::Slash);
    // Back to the game's own: the lists go, and what was chosen of them.
    ph::set_direct(s.controls, false);
    m.key(SDL_SCANCODE_TAB, s), m.controls.tab = ControlsPage::kSimple;
    m.hover(1, 1, 1920, 1080, &s);
    CHECK(int(m.controls.button) < ph::kDsButtons);
    draw_at(m, s, 1920, 1080);
    CHECK(!drawn("Slash"));
}

void test_controls_mouse() {
    for (const auto& z : kSizes) {
        MenuState s;
        Menu m = controls_page(ControlsPage::kAdvanced);
        draw_at(m, s, z.w, z.h);
        // Every cell of a line, under the mouse; clicked, it is asked for; clicked again, not any more.
        const ph::Rect name = where("Start");
        const float y = name.y + name.h / 2;
        std::array<float, 4> at{};
        m.controls.col = 3;
        for (float x = 0, was = 3; x < z.w; x += 1.0f) {
            m.hover(x, y, z.w, z.h, &s);
            if (float(m.controls.col) != was) was = float(m.controls.col), at[size_t(m.controls.col)] = x;
            CHECK(m.controls.row == line_of(Action::Start) || m.controls.on_tabs);
        }
        for (int i = 0; i < 4; i++) {
            CHECK(at[size_t(i)] > 0 && (i == 0 || at[size_t(i)] > at[size_t(i - 1)]));
            const float x = at[size_t(i)] + 12.0f;
            CHECK(m.click(x, y, z.w, z.h, 1, s) == MenuResult::None && m.capturing() && m.controls.capturing_pad() == (i >= 2));
            CHECK(!m.hover(x, y + 100, z.w, z.h, &s));  // (what is asked for stays chosen)
            CHECK(m.click(x, y, z.w, z.h, 1, s) == MenuResult::None && !m.capturing());
        }
        // On another: that one is. The right button while it is asked for is a button.
        m.click(at[0] + 12, y, z.w, z.h, 1, s);
        m.click(at[1] + 12, y, z.w, z.h, 1, s);
        CHECK(m.capturing() && m.controls.col == 1);
        CHECK(m.capture(Binding::mouse(SDL_BUTTON_X1), s) == MenuResult::Changed);
        CHECK(s.controls[Action::Start][1] == Binding::mouse(SDL_BUTTON_X1));
        // And when nothing is, it clears.
        CHECK(m.right_click(at[1] + 12, y, z.w, z.h, s) == MenuResult::Changed && !s.controls[Action::Start][1]);
        CHECK(s.controls == Controls());
        // The wheel goes to the end and back; a help's choices by clicks.
        for (int i = 0; i < 60; i++) m.wheel(-1, s, z.w, z.h);
        draw_at(m, s, z.w, z.h);
        const auto click = [&](const std::string& t) {
            draw_at(m, s, z.w, z.h);
            const ph::Rect r = where(t);
            return m.click(r.x + r.w / 2, r.y + r.h / 2, z.w, z.h, 1, s);
        };
        CHECK(click("On") == MenuResult::Changed && ph::wasd(s.controls) == ph::Wasd::On);
        CHECK(click("On") == MenuResult::None);
        CHECK(click("Off") == MenuResult::Changed && s.controls == Controls());
        CHECK(click("By letter") == MenuResult::Changed && ph::letters(s.controls) == ph::Letters::Letter);
        CHECK(click("By letter") == MenuResult::None);
        CHECK(click("By place") == MenuResult::Changed && s.controls == Controls());
        CHECK(click("Analog") == MenuResult::Changed && s.stick);
        CHECK(click("Large") == MenuResult::Changed && s.controls.dead_zone == 2);
        CHECK(click("On drag") == MenuResult::Changed && s.mouse == 1);
        CHECK(click("Toggle") == MenuResult::Changed && s.controls.ff_toggle && !s.controls.mic_toggle);  // (the last drawn)
        CHECK(click("Restore all") == MenuResult::None && s.controls != Controls());
        CHECK(click("Sure? Once more") == MenuResult::Changed && s.controls == Controls() && s.mouse == 1);
        for (int i = 0; i < 60; i++) m.wheel(1, s, z.w, z.h);
        draw_at(m, s, z.w, z.h);
        CHECK(drawn("The DS's buttons") && !m.hover(2, 2, z.w, z.h, &s));
        // The helps by keys.
        m.controls.row = help_line(ControlsPage::kMic);
        CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && s.controls.mic_toggle);
        CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::Changed && !s.controls.mic_toggle);
        // A click beside everything does nothing, nor closes the page.
        CHECK(m.click(2, 2, z.w, z.h, 1, s) == MenuResult::None && m.open && m.page == ph::kPageControls);
    }
}

void test_controls_dynamic() {
    for (const auto& z : kSizes)
        for (int model = 0; model < ph::console::kModelCount; model++) {
            MenuState s;
            s.ds_model = model;
            Menu m = controls_page(ControlsPage::kSimple);
            draw_at(m, s, z.w, z.h);
            const ph::Rect body = g_console.body;
            const float k = body.w / ph::console::kModels[model].w;
            // Each button of it under the mouse, clicked, and given a key.
            for (int i = 0; i < ph::kDsButtons; i++) {
                const ph::console::Button& b = ph::console::kButtons[model][i];
                const float x = body.x + b.x * k, y = body.y + b.y * k;
                CHECK(b.x - b.hw >= 0 && b.y - b.hh >= 0 && b.x + b.hw <= ph::console::kModels[model].w && b.y + b.hh <= ph::console::kModels[model].h);
                m.hover(x, y, z.w, z.h, &s);
                CHECK(m.controls.button == Action(i) && !m.controls.on_tabs);
                CHECK(m.click(x, y, z.w, z.h, 1, s) == MenuResult::None && m.capturing());
                draw_at(m, s, z.w, z.h);
                CHECK(drawn("Press a key"));
                const Binding key = Binding::key(SDL_SCANCODE_KP_1 + i);
                CHECK(m.capture(key, s) == MenuResult::Changed && s.controls[Action(i)][0] == key && !m.capturing());
            }
            // With a gamepad: its button, beside the key.
            CHECK(m.key(SDL_SCANCODE_RETURN, s) == MenuResult::None && m.capturing());
            CHECK(m.capture(Binding::pad(SDL_GAMEPAD_BUTTON_MISC1), s) == MenuResult::Changed);
            CHECK(s.controls[m.controls.button][0] && s.controls[m.controls.button][2] == Binding::pad(SDL_GAMEPAD_BUTTON_MISC1));
            // Esc: no more waiting, then back.
            m.key(SDL_SCANCODE_RETURN, s);
            m.key(SDL_SCANCODE_ESCAPE, s);
            CHECK(!m.capturing() && m.page == ph::kPageControls);
            // The arrows reach every one of them.
            std::vector<bool> seen(size_t(ph::kDsButtons), false);
            for (int from = 0; from < ph::kDsButtons; from++)
                for (const SDL_Scancode way : {SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT}) {
                    m.controls.button = Action(from), m.controls.on_tabs = false, m.controls.under = ControlsPage::kButtons;
                    m.key(way, s);
                    if (m.controls.button != Action(from) && int(m.controls.button) < ph::kDsButtons) seen[size_t(m.controls.button)] = true;
                }
            for (const bool b : seen) CHECK(b);
            m.controls.under = ControlsPage::kButtons;
            // A key that is one of them shows which; one that is the menu's does not.
            m.controls.on_tabs = true;
            m.key(SDL_SCANCODE_KP_2, s);
            CHECK(m.controls.button == Action::B && !m.controls.on_tabs);
            m.controls.show(Action::Fps);
            CHECK(m.controls.button == Action::B);
            // Delete: its key; with a gamepad in hand, the gamepad's.
            m.controls.button = Action::Y;
            m.controls.used(false);
            CHECK(m.key(SDL_SCANCODE_DELETE, s) == MenuResult::Changed && !s.controls[Action::Y][0] && s.controls[Action::Y][2]);
            m.controls.used(true);
            CHECK(m.key(SDL_SCANCODE_DELETE, s) == MenuResult::Changed && !s.controls[Action::Y][2]);
        }
}

// A gamepad goes through the page: its face buttons choose, go back and clear; on the dynamic page its shoulders are
// shown, not the next tab.
void test_controls_gamepad() {
    MenuState s;
    Menu m = controls_page(ControlsPage::kAdvanced);
    CHECK(m.pad_key(SDL_GAMEPAD_BUTTON_EAST) == SDL_SCANCODE_RETURN && m.pad_key(SDL_GAMEPAD_BUTTON_SOUTH) == SDL_SCANCODE_ESCAPE);
    CHECK(m.pad_key(SDL_GAMEPAD_BUTTON_WEST) == SDL_SCANCODE_DELETE && m.pad_key(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) == SDL_SCANCODE_TAB);
    // By their letters, the one that says A chooses and the one that says B goes back, on every page.
    m.by_letter = true;
    for (const int page : {ph::kPageControls, ph::kPagePause, ph::kPageStates}) {
        m.page = page;
        CHECK(m.pad_key(SDL_GAMEPAD_BUTTON_SOUTH) == SDL_SCANCODE_RETURN && m.pad_key(SDL_GAMEPAD_BUTTON_EAST) == SDL_SCANCODE_ESCAPE);
        CHECK(m.pad_key(SDL_GAMEPAD_BUTTON_DPAD_UP) == SDL_SCANCODE_UP);
    }
    m.by_letter = false, m.page = ph::kPageControls;
    m.controls.tab = ControlsPage::kSimple;
    CHECK(m.pad_key(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) == SDL_SCANCODE_UNKNOWN && m.pad_key(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) == SDL_SCANCODE_UNKNOWN);
    m.controls.show(Action::R);
    CHECK(m.controls.button == Action::R && !m.controls.on_tabs);
    m.page = ph::kPageStates;
    CHECK(m.pad_key(SDL_GAMEPAD_BUTTON_WEST) == SDL_SCANCODE_S);
    // The names on its buttons.
    const struct { ph::PadStyle style; const char *east, *start, *trigger; } styles[] = {
        {ph::PadStyle::PlayStation, "Circle", "Options", "L2"}, {ph::PadStyle::Nintendo, "A", "+", "ZL"}, {ph::PadStyle::Xbox, "B", "Start", "LT"}};
    for (const auto& y : styles) {
        ph::set_pad_style(y.style);
        CHECK(ph::binding_name(Binding::pad(SDL_GAMEPAD_BUTTON_EAST)) == y.east);
        CHECK(ph::binding_name(Binding::pad(SDL_GAMEPAD_BUTTON_START)) == y.start);
        CHECK(ph::binding_name(Binding::axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true)) == y.trigger);
    }
    // Every action and every binding there can be has a name, in both languages.
    for (const bool spanish : {true, false}) {
        ph::set_ui_spanish(spanish);
        for (int a = 0; a < ph::kActionCount; a++) CHECK(!ph::action_name(Action(a)).empty());
        for (int k = 4; k < SDL_SCANCODE_COUNT; k++) CHECK(!ph::binding_name(Binding::key(k)).empty());
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) CHECK(!ph::binding_name(Binding::pad(b)).empty());
        for (int x = 0; x < 2 * SDL_GAMEPAD_AXIS_COUNT; x++) CHECK(!ph::binding_name(Binding{Binding::Axis, int16_t(x)}).empty());
    }
    // A key goes by what is written on it.
    ph::set_key_label(SDL_SCANCODE_SEMICOLON, "\xD1");
    CHECK(ph::binding_name(Binding::key(SDL_SCANCODE_SEMICOLON)) == "\xD1");
    ph::set_key_label(SDL_SCANCODE_SEMICOLON, "");
    CHECK(ph::binding_name(Binding::key(SDL_SCANCODE_SEMICOLON)) == ";");
}

// Whatever the pause or the settings are set to closes the menu too: a mouse's button, a gamepad's, an axis, a key; but
// what the menu has its own use for stays that.
void test_controls_closes() {
    Menu m = paused();
    for (const Binding& by : {Binding::mouse(SDL_BUTTON_X1), Binding::mouse(SDL_BUTTON_RIGHT), Binding::pad(SDL_GAMEPAD_BUTTON_BACK),
                              Binding::axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true), Binding::key(SDL_SCANCODE_P)}) {
        CHECK(m.key_for(by, Action::Pause) == SDL_SCANCODE_ESCAPE);
        CHECK(m.key_for(by, Action::Settings) == SDL_SCANCODE_F1);
        CHECK(m.key_for(by, Action::A) == (by.kind == Binding::Key ? SDL_SCANCODE_P : SDL_SCANCODE_UNKNOWN));
    }
    CHECK(m.key_for(Binding::pad(SDL_GAMEPAD_BUTTON_EAST), Action::Pause) == SDL_SCANCODE_RETURN);
    CHECK(m.key_for(Binding::key(SDL_SCANCODE_DOWN), Action::Settings) == SDL_SCANCODE_DOWN);
    CHECK(m.key_for(Binding::pad(SDL_GAMEPAD_BUTTON_LEFT_STICK), Action::Pause) == SDL_SCANCODE_ESCAPE);
    CHECK(m.key_for(Binding::mouse(SDL_BUTTON_RIGHT), Action::Swap) == SDL_SCANCODE_UNKNOWN);  // (it clears, on the Controls page)
    MenuState s;
    m.key(m.key_for(Binding::mouse(SDL_BUTTON_X1), Action::Pause), s);
    CHECK(!m.open);
    m.open_at(ph::kPageSettings);
    m.key(m.key_for(Binding::mouse(SDL_BUTTON_X2), Action::Settings), s);
    CHECK(!m.open);
}

// What is written on a key: its letter, if the game's letters have it; else the one of a US keyboard.
void test_key_labels() {
    ph::RomFont font;
    CHECK(ph::key_label('q', font) == "Q" && ph::key_label(0xB4, font) == "\xB4");  // (without the font: 8x8 letters, which have them)
    font.coverage.assign(4, 0);
    for (int c = 0x21; c < 256; c++) font.glyph[size_t(c)].ok = c < 0x7F || c == 0xD1 || c == 0xBF;
    CHECK(font.ok());
    CHECK(ph::key_label('q', font) == "Q" && ph::key_label('1', font) == "1" && ph::key_label('|', font) == "|");
    CHECK(ph::key_label(0xF1, font) == "\xD1" && ph::key_label(0xBF, font) == "\xBF");
    for (const uint32_t none : {0xB4u, 0xA8u, 0xACu, 0x20u, 0x0Du, 0x40000039u, 0x20ACu, 0u}) CHECK(ph::key_label(none, font).empty());
    ph::set_key_label(SDL_SCANCODE_LEFTBRACKET, ph::key_label(0xB4, font));
    CHECK(ph::binding_name(Binding::key(SDL_SCANCODE_LEFTBRACKET)) == "[");
}

// WASD turned on, then a part of it changed: neither choice is the one, and both can be had.
void test_controls_wasd_part() {
    for (const bool off : {true, false}) {
        MenuState s;
        Menu m = controls_page(ControlsPage::kAdvanced);
        m.controls.on_tabs = false, m.controls.row = help_line(ControlsPage::kWasd);
        CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && ph::wasd(s.controls) == ph::Wasd::On);
        ph::assign(s.controls, Action::A, 0, Binding::key(SDL_SCANCODE_SPACE));
        CHECK(ph::wasd(s.controls) == ph::Wasd::Part);
        if (off) {
            CHECK(m.key(SDL_SCANCODE_LEFT, s) == MenuResult::Changed && ph::wasd(s.controls) == ph::Wasd::Off);
            CHECK(s.controls[Action::A][0] == Binding::key(SDL_SCANCODE_SPACE) && s.controls[Action::R] == Controls()[Action::R]);
        } else {
            CHECK(m.key(SDL_SCANCODE_RIGHT, s) == MenuResult::Changed && ph::wasd(s.controls) == ph::Wasd::On);
        }
        // And by the mouse.
        ph::set_wasd(s.controls, true);
        ph::assign(s.controls, Action::B, 0, Binding::key(SDL_SCANCODE_SPACE));
        draw_at(m, s, 1280, 720);
        const ph::Rect r = where(off ? "Off" : "On");
        CHECK(m.click(r.x + r.w / 2, r.y + r.h / 2, 1280, 720, 1, s) == MenuResult::Changed);
        CHECK(ph::wasd(s.controls) == (off ? ph::Wasd::Off : ph::Wasd::On));
    }
}

}  // namespace

int main() {
    test_pages();
    test_quit_twice();
    test_mouse();
    test_pause_place();
    test_autosaves();
    test_clock_row();
    test_mouse_row();
    test_frame_rows();
    test_frame_colors();
    test_swatches();
    test_fits();
    test_quitting();
    test_settings_buttons();
    test_load_twice();
    test_save_twice();
    test_fairy_in_frame();
    test_pause_draw();
    test_gamepad();
    test_controls_open();
    test_controls_fits();
    test_controls_console();
    test_controls_simple();
    test_controls_capture();
    test_controls_list();
    test_controls_direct();
    test_controls_dynamic_direct();
    test_controls_mouse();
    test_controls_dynamic();
    test_controls_gamepad();
    test_controls_closes();
    test_key_labels();
    test_controls_wasd_part();
    std::printf("test_menu: OK\n");
    return 0;
}
