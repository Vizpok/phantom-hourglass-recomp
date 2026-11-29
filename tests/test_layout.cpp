// Where the screens go (frontend/src/layout.hpp): the console drawn round both of them; and the runtime's way to tell a
// scene with 3D on both screens (runtime/src/dual_3d.hpp); and the game's own pause with the menu
// (frontend/src/game_pause.hpp); and the HD text's letters (frontend/src/hd_layout.hpp);
// and the hourglass's sand (frontend/src/sand_glass.hpp); and when the program saves by itself (frontend/src/autosave.hpp).
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "autosave.hpp"
#include "dual_3d.hpp"
#include "game_pause.hpp"
#include "hd_layout.hpp"
#include "sand_glass.hpp"
#include "layout.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

using ph::AutoView;
using ph::Layout;
using ph::Rect;
using ph::Views;

namespace {

bool near(float a, float b, float e = 0.01f) { return std::fabs(a - b) <= e; }
bool inside(const Rect& in, const Rect& out) {
    return in.x >= out.x && in.y >= out.y && in.x + in.w <= out.x + out.w && in.y + in.h <= out.y + out.h;
}
AutoView stacked() {
    AutoView v;
    v.mode = AutoView::Stacked;
    return v;
}

// A game whose Start opens and closes its pause, `delay` frames after it is pressed, as it does.
struct Game {
    bool paused = false, pauses = true;
    int delay = 10, left = 0, presses = 0;
    bool was = false;
    void run(bool start) {
        if (start && !was) {
            presses++;
            if (pauses && !left) left = delay;
        }
        was = start;
        if (left && --left == 0) paused = !paused;
    }
};
// `menu` for one display frame: the game runs unless the menu holds it. Returns whether it ran.
bool frame(ph::GamePause& p, Game& g, bool menu, bool may = true) {
    const ph::GamePause::Step s = p.frame(menu, g.paused, may);
    CHECK(!s.start || s.run);  // (a press nobody runs is never read)
    CHECK(s.run == s.block);   // (what it runs by itself is not the player's)
    if (menu && !s.run) return false;
    g.run(s.start);
    return true;
}

void test_game_pause() {
    for (const int delay : {1, 5, 10, 25}) {
        ph::GamePause p;
        Game g;
        g.delay = delay;
        for (int i = 0; i < 30; i++) CHECK(frame(p, g, false) && g.presses == 0 && !p.ours());
        // The menu opens: one press, and the game is held with its pause open and settled.
        int ran = 0;
        for (int i = 0; i < 100; i++) ran += frame(p, g, true);
        CHECK(g.paused && g.presses == 1 && p.ours() && ran >= delay && ran <= delay + 8);
        // It closes: one press more, and the game goes on without it.
        for (int i = 0; i < 100; i++) CHECK(frame(p, g, false));
        CHECK(!g.paused && g.presses == 2 && !p.ours());
        // Open and shut at once, before the game's shows: it is left closed all the same.
        for (const int n : {1, 2, 4, 9}) {
            for (int i = 0; i < n; i++) frame(p, g, true);
            for (int i = 0; i < 120; i++) frame(p, g, false);
            CHECK(!g.paused && !p.ours() && g.presses % 2 == 0);
        }
        // And open again while it is being closed.
        for (int i = 0; i < 60; i++) frame(p, g, true);
        for (int i = 0; i < 2; i++) frame(p, g, false);
        for (int i = 0; i < 160; i++) frame(p, g, true);
        CHECK(g.paused && p.ours());
        for (int i = 0; i < 60; i++) frame(p, g, false);
        CHECK(!g.paused);
    }
    {  // The player had paused the game: the menu leaves it as it was.
        ph::GamePause p;
        Game g;
        g.paused = true;
        for (int i = 0; i < 60; i++) CHECK(!frame(p, g, true) && !p.ours());
        for (int i = 0; i < 60; i++) CHECK(frame(p, g, false));
        CHECK(g.paused && g.presses == 0);
        // Nor after one the menu did open.
        g.paused = false;
        for (int i = 0; i < 60; i++) frame(p, g, true);
        for (int i = 0; i < 60; i++) frame(p, g, false);
        CHECK(!g.paused && g.presses == 2);
        g.paused = true;
        for (int i = 0; i < 60; i++) CHECK(!frame(p, g, true) && !p.ours());
        for (int i = 0; i < 60; i++) frame(p, g, false);
        CHECK(g.paused && g.presses == 2);
    }
    {  // Not in play (a cutscene): held at once, no press.
        ph::GamePause p;
        Game g;
        for (int i = 0; i < 60; i++) CHECK(!frame(p, g, true, false) && !p.ours());
        for (int i = 0; i < 60; i++) frame(p, g, false, false);
        CHECK(g.presses == 0 && !g.paused);
    }
    {  // Where Start does nothing (a talk, a shop): one press, and it is held without it before a second is out.
        ph::GamePause p;
        Game g;
        g.pauses = false;
        int ran = 0;
        for (int i = 0; i < 200; i++) ran += frame(p, g, true);
        CHECK(ran < 60 && g.presses == 1 && !p.ours());
        for (int i = 0; i < 200; i++) frame(p, g, false);
        CHECK(g.presses == 1);
    }
    {  // The player opened it by the game's own button with the menu closed: nothing of ours.
        ph::GamePause p;
        Game g;
        for (int i = 0; i < 20; i++) frame(p, g, false);
        g.paused = true;
        for (int i = 0; i < 200; i++) frame(p, g, false);
        CHECK(g.paused && g.presses == 0);
    }
    {  // Closed under the menu by something else: no press, or it would open.
        ph::GamePause p;
        Game g;
        for (int i = 0; i < 60; i++) frame(p, g, true);
        CHECK(g.paused);
        g.paused = false;
        for (int i = 0; i < 60; i++) frame(p, g, false);
        CHECK(!g.paused && g.presses == 1);
    }
    for (const bool menu : {false, true}) {  // A state saved with it open: loading that, it is closed (after the menu).
        ph::GamePause p;
        Game g;
        g.paused = true;
        p.loaded();
        for (int i = 0; i < (menu ? 60 : 0); i++) frame(p, g, true);
        CHECK(g.paused || !menu);
        for (int i = 0; i < 100; i++) frame(p, g, false);
        CHECK(!g.paused && g.presses == 1);
        // And once only: what the player opens later stays.
        g.paused = true;
        for (int i = 0; i < 100; i++) frame(p, g, false);
        CHECK(g.paused && g.presses == 1);
    }
    for (const int after : {1, 2, 5, 12}) {  // Loaded in the middle of opening it: the state's own moment, with no pause: no press is left over.
        ph::GamePause p;
        Game g;
        for (int i = 0; i < after; i++) frame(p, g, true);
        p.loaded();
        g = Game{};
        for (int i = 0; i < 100; i++) frame(p, g, false);
        CHECK(!g.paused && g.presses == 0);
    }
}

// A line of text as the game places it: its letters at the widths of its font.
std::vector<ph::HdGlyph> line_of(const char* text, float x, float y, float box = 0) {
    std::vector<ph::HdGlyph> out;
    for (const char* c = text; *c; c++) {
        const float w = *c == 'i' || *c == 'l' ? 3.0f : *c == 'm' ? 10.0f : 7.0f;
        if (*c != ' ') {
            ph::HdGlyph g;
            g.codepoint = uint16_t(*c), g.ds_x = x, g.ds_y = y, g.slot_w = w - 1, g.char_w = w, g.box_x0 = box;
            out.push_back(g);
        }
        x += *c == ' ' ? 5.0f : w;
    }
    return out;
}
ph::HdInk ink_of(const ph::HdGlyph& g) {  // (another font: its letters narrower, but for the wide ones)
    const float w = g.codepoint == 'i' || g.codepoint == 'l' ? 2.5f : g.codepoint == 'm' ? 10.5f : 6.0f;
    return {w - 0.8f, 0.4f, w};
}

void test_hd_layout() {
    const char* texts[] = {"Deberiamos ir al templo", "mmmmmmmm", "illilli", "a", "ola m i"};
    for (const char* text : texts) {
        const std::vector<ph::HdGlyph> all = line_of(text, 20, 30);
        std::vector<float> left, part;
        ph::hd_layout(all, left, ink_of);
        CHECK(left.size() == all.size());
        for (size_t i = 0; i < all.size(); i++) {
            const bool first = i == 0 || !ph::hd_same_word(all[i - 1], all[i]);
            if (first) CHECK(left[i] == all[i].ds_x);  // (a word begins where the game's does)
            // Near the game's letter, whatever the word; after the one before it, never on it.
            CHECK(std::fabs(left[i] - all[i].ds_x) < 3.0f);
            if (!first) CHECK(left[i] > left[i - 1] + ink_of(all[i - 1]).width);
            // Typed out letter by letter: those already there do not move.
            ph::hd_layout(std::vector<ph::HdGlyph>(all.begin(), all.begin() + ptrdiff_t(i) + 1), part, ink_of);
            for (size_t k = 0; k <= i; k++) CHECK(part[k] == left[k]);
        }
    }
    // Even: in a word of like letters, the same from each to the next (but for the first, pulled into its place).
    std::vector<float> left;
    ph::hd_layout(line_of("aaaaaaaaaaaa", 0, 0), left, ink_of);
    for (size_t i = 6; i + 1 < left.size(); i++) CHECK(near(left[i + 1] - left[i], left[i] - left[i - 1], 0.1f));
    // A space, another line, another box and a letter before it begin a word.
    const auto words = line_of("ab cd", 0, 0);
    CHECK(ph::hd_same_word(words[0], words[1]) && !ph::hd_same_word(words[1], words[2]) && ph::hd_same_word(words[2], words[3]));
    ph::HdGlyph a = words[0], b = words[1];
    b.ds_y += 16;
    CHECK(!ph::hd_same_word(a, b));
    b = words[1];
    b.box_x0 += 40;
    CHECK(!ph::hd_same_word(a, b) && !ph::hd_same_word(words[1], words[0]));
    ph::hd_layout({}, left, ink_of);
    CHECK(left.empty());
}

// An hourglass as the game's is: metal with green shadows, an outline, two bulbs of two greens, sand in the lower one.
constexpr uint32_t kInk = 0xFF412000, kMetal = 0xFFBDB494, kGlass = 0xFF4A6A20, kShine = 0xFF627B41, kSandDark = 0xFF006A9C,
                   kSandMid = 0xFF088BAC, kSandLight = 0xFF10ACC5;
struct Glass {
    static constexpr int W = 41, H = 60, kNeck = 30;
    ph::SpriteAtlas atlas;
    ph::SpriteRect low{3, 2, W, H}, full{50, 2, W, H};
    static int half(int y) {  // how wide the glass is there, each side of the middle (-1: none)
        if (y < 8 || y > 52) return -1;
        if (y >= 29 && y <= 31) return 2;
        return std::min({14, 2 + std::abs(y - kNeck), (y < kNeck ? y - 8 : 52 - y) * 2 + 6});
    }
    Glass() {
        atlas.width = 100, atlas.height = 64, atlas.rgba.assign(6400, 0);
        for (const bool most : {false, true})
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) {
                    const ph::SpriteRect& to = most ? full : low;
                    uint32_t& p = atlas.rgba[size_t(to.y + y) * 100 + size_t(to.x + x)];
                    const int off = std::abs(x - W / 2), h = half(y);
                    if (y < 6 || y > 54) p = off < 16 ? (y == 5 || y == 55 ? kShine : kMetal) : 0;  // (its shadow is green)
                    else if (h < 0) p = off < 16 ? kInk : 0;
                    else if (off > h) p = off == h + 1 ? kInk : y >= 20 && y < 24 && off >= 18 ? kShine : 0;  // (the metal's curls)
                    else if (y >= (most ? 33 : 46)) p = y == (most ? 33 : 46) ? kSandDark : x < W / 2 + 4 ? kSandLight : kSandMid;
                    else p = x < W / 2 + 4 ? kShine : kGlass;
                }
    }
    static bool is_sand(uint32_t p) { return p == kSandDark || p == kSandMid || p == kSandLight; }
};

void test_sand_glass() {
    Glass g;
    ph::SandGlass s;
    CHECK(!s.ok());
    CHECK(s.build(g.atlas, g.low, g.full) && s.ok() && s.width() == Glass::W && s.height() == Glass::H);
    const int all_above = s.grains_above(1), all_below = s.grains_below(0);
    CHECK(all_above > 200 && all_below > 200 && s.grains_above(0) == 0 && s.grains_below(1) == 0);
    for (int k = 0; k <= 40; k++) {
        const float level = float(k) / 40;
        CHECK(std::abs(s.grains_above(level) - int(std::lround(level * float(all_above)))) <= 1);
        CHECK(std::abs(s.grains_below(level) - int(std::lround((1 - level) * float(all_below)))) <= 1);
        if (k) CHECK(s.grains_above(level) >= s.grains_above(float(k - 1) / 40));
        std::vector<uint32_t> still;
        for (int step = 0; step < 12; step++) {
            const std::vector<uint32_t> p = s.picture(level, step);
            CHECK(p.size() == size_t(Glass::W * Glass::H));
            int above = 0, below = 0;
            for (int y = 0; y < Glass::H; y++)
                for (int x = 0; x < Glass::W; x++) {
                    const uint32_t now = p[size_t(y * Glass::W + x)];
                    const uint32_t was = g.atlas.rgba[size_t(g.low.y + y) * 100 + size_t(g.low.x + x)];
                    const bool in = Glass::half(y) >= 0 && std::abs(x - Glass::W / 2) <= Glass::half(y);
                    if (!in) CHECK(now == was);  // the metal, its green shadow, the outline and round it: as they are
                    else CHECK(Glass::is_sand(now) || now == kGlass || now == kShine);
                    if (in && Glass::is_sand(now)) (y < Glass::kNeck ? above : below)++;
                }
            // All the sand in its bulb, and no more but for what falls (a line of it, a grain that jumps).
            const int falls = level > 0 ? Glass::H / 2 + 2 : 0;
            CHECK(above >= s.grains_above(level) && above <= s.grains_above(level) + falls);
            CHECK(below >= s.grains_below(level) && below <= s.grains_below(level) + falls);
            if (level == 0) CHECK(above == 0 && below == s.grains_below(0));
            if (step == 0) still = p;
        }
        bool moves = false;
        for (int step = 1; step < 12; step++) moves |= s.picture(level, step) != still;
        CHECK(moves == (level > 0));  // it falls while there is any
    }
    // The line of sand runs down: a step later, what was at a place is one below.
    const std::vector<uint32_t> first = s.picture(0.5f, 0), second = s.picture(0.5f, 1);
    bool runs = false;
    for (int y = Glass::kNeck; y < 40; y++) {
        const uint32_t now = second[size_t((y + 1) * Glass::W + Glass::W / 2)];
        CHECK(first[size_t(y * Glass::W + Glass::W / 2)] == now && Glass::is_sand(now));
        runs |= now != second[size_t(y * Glass::W + Glass::W / 2)];
    }
    CHECK(runs);
    CHECK(s.grains_above(0.0001f) >= 1 && s.grains_below(0.9999f) >= 1);  // (a little is not none)
    CHECK(s.grains_above(7) == all_above && s.grains_above(-7) == 0);
    // The sand above is at the bottom of its bulb, and the lower of two levels is inside the higher.
    const std::vector<uint32_t> half = s.picture(0.5f, 0);
    CHECK(Glass::is_sand(half[size_t(27 * Glass::W + Glass::W / 2 + 2)]) && !Glass::is_sand(half[size_t(10 * Glass::W + Glass::W / 2 + 2)]));
    CHECK(Glass::is_sand(half[size_t(51 * Glass::W + Glass::W / 2 + 2)]) && !Glass::is_sand(half[size_t(34 * Glass::W + Glass::W / 2 + 1)]));
    // What is not an hourglass is left alone.
    ph::SandGlass none;
    CHECK(!none.build(g.atlas, g.low, g.low) || none.ok());
    CHECK(!none.build(g.atlas, g.low, {0, 0, 10, 10}) && !none.ok());
    CHECK(!none.build(g.atlas, {}, {}) && !none.ok());
    Glass flat;
    for (uint32_t& p : flat.atlas.rgba) p = p ? kMetal : 0;
    CHECK(!none.build(flat.atlas, flat.low, flat.full) && !none.ok());
    CHECK(ph::sand_clock(0) == "0:00" && ph::sand_clock(1) == "0:01" && ph::sand_clock(60) == "0:01" && ph::sand_clock(61) == "0:02");
    CHECK(ph::sand_clock(36000) == "10:00" && ph::sand_clock(90000) == "25:00");
}

void test_autosave() {
    constexpr double dt = 1.0 / 60, every = 300;
    // `seconds` of play; how many autosaves, and when the last (seconds from here).
    const auto play = [](ph::AutoSave& a, double seconds, bool input, bool playing, bool good, double wanted, double* last = nullptr) {
        int n = 0;
        for (int i = 0; i < int(seconds * 60); i++)
            if (a.frame(dt, input, playing, good, wanted)) {
                n++;
                if (last) *last = i * dt;
            }
        return n;
    };
    ph::AutoSave a;
    double at = 0;
    CHECK(play(a, 299, true, true, true, every) == 0);
    CHECK(play(a, 2, true, true, true, every, &at) == 1 && near(float(at), 1.0f, 0.1f));
    CHECK(play(a, 3600, true, true, true, every) == 12);
    // Off; and turned on again, from nothing.
    a = {};
    CHECK(play(a, 290, true, true, true, every) == 0 && play(a, 900, true, true, true, 0) == 0);
    CHECK(play(a, 290, true, true, true, every) == 0 && play(a, 20, true, true, true, every) == 1);
    // A menu, a pause, the title: not counted.
    a = {};
    CHECK(play(a, 200, true, true, true, every) == 0 && play(a, 900, true, false, true, every) == 0);
    CHECK(play(a, 98, true, true, true, every) == 0 && play(a, 4, true, true, true, every) == 1);
    // Due in a cutscene: as it ends, once.
    a = {};
    CHECK(play(a, 400, true, true, false, every) == 0 && play(a, 0.05, true, true, true, every, &at) == 1 && at == 0);
    CHECK(play(a, 200, true, true, true, every) == 0);
    // Left alone: a minute of it counts (one may be reading), no more; nothing is saved till someone plays again.
    a = {};
    CHECK(play(a, 200, true, true, true, every) == 0 && play(a, 7200, false, true, true, every) == 0);
    CHECK(play(a, 0.1, true, true, true, every) == 0);
    CHECK(play(a, 38, true, true, true, every) == 0 && play(a, 4, true, true, true, every) == 1);
    a = {};
    CHECK(play(a, 295, true, true, true, every) == 0 && play(a, 30, false, true, true, every) == 1);  // (a short rest)
    a = {};
    CHECK(play(a, 310, true, true, false, every) == 0 && play(a, 100, false, true, false, every) == 0);
    CHECK(play(a, 100, false, true, true, every) == 0 && play(a, 1, true, true, true, every) == 1);  // (due while alone)
    // Loading a state, or a save of the player's: from there again.
    a = {};
    play(a, 290, true, true, true, every);
    a.restart();
    CHECK(play(a, 290, true, true, true, every) == 0 && play(a, 20, true, true, true, every) == 1);
    // One that could not be taken: half a minute later.
    a.failed(every);
    CHECK(play(a, 28, true, true, true, every) == 0 && play(a, 4, true, true, true, every) == 1);
    a.failed(10);  // (a short interval: as ever)
    CHECK(play(a, 9, true, true, true, 10) == 0 && play(a, 2, true, true, true, 10) == 1);
}

// Both screens, in the console: whole in the window, 4:3 and alike, the touch screen straight under the top one.
void test_console_places() {
    const float sizes[][2] = {{1920, 1080}, {1280, 720}, {1280, 800}, {3840, 2160}, {2560, 1080}, {1024, 768}, {800, 1200}};
    for (int model = 0; model < ph::console::kModelCount; model++)
    for (const auto& s : sizes)
        for (const int extra : {0, 43, 96})
            for (const int layer : {0, 1})
                for (const bool framed : {false, true})
                    for (const Layout layout : {Layout::Both, Layout::Auto}) {
                        const Views v = ph::views_for(s[0], s[1], layout, stacked(), false, extra, layer, framed, model);
                        CHECK(v.console == model && v.top_shown && v.bottom_shown && v.small_layer == -1);
                        const ph::console::Model& c = ph::console::kModels[model];
                        const float k = v.body.w / c.w;
                        CHECK(near(v.body.h / k, c.h, 0.1f) && near(v.top.w / 256, k) && near((v.bottom.y - v.top.y) / k, c.bottom - c.top, 0.1f));
                        CHECK(inside(v.body, {0, 0, s[0], s[1]}) && v.body.x >= 7 && v.body.y >= 7);
                        CHECK(near(v.body.x * 2 + v.body.w, s[0], 2.0f) && near(v.body.y * 2 + v.body.h, s[1], 2.0f));
                        CHECK(inside(v.top, v.body) && inside(v.bottom, v.body));
                        CHECK(near(v.top.w / v.top.h, 4.0f / 3.0f) && v.top.w == v.bottom.w && v.top.h == v.bottom.h);
                        CHECK(v.top.x == v.bottom.x && v.bottom.y > v.top.y + v.top.h);
                        CHECK(near(v.top.x - v.body.x, v.body.x + v.body.w - v.top.x - v.top.w, 0.1f));  // (in the middle)
                        // (whatever widescreen does: the same)
                        const Views w = ph::views_for(s[0], s[1], layout, stacked(), false, 0, 1, framed, model);
                        CHECK(w.top.x == v.top.x && w.bottom.y == v.bottom.y && w.body.w == v.body.w);
                        // A touch at the touch screen's corners is the DS's first and last pixels.
                        int x = -1, y = -1;
                        ph::to_ds(v.bottom, 0, v.bottom.x + 0.5f, v.bottom.y + 0.5f, x, y);
                        CHECK(x == 0 && y == 0);
                        ph::to_ds(v.bottom, 0, v.bottom.x + v.bottom.w - 0.5f, v.bottom.y + v.bottom.h - 0.5f, x, y);
                        CHECK(x == 255 && y == 191);
                    }
    // As big as fits: it touches the margin one way.
    const Views v = ph::views_for(1920, 1080, Layout::Both, {}, false, 0, 1, true, 1);
    CHECK(near(v.body.h, 1080 - 2 * 16.2f, 1.0f));
    const Views tall = ph::views_for(800, 1200, Layout::Both, {}, false, 0, 1, true, 1);
    CHECK(near(tall.body.w, 800 - 2 * 18.0f, 1.0f));
    // A model that is not there: the last one, not memory past the table.
    const Views last = ph::views_for(1920, 1080, Layout::Both, {}, false, 0, 1, true, 99);
    const Views xl = ph::views_for(1920, 1080, Layout::Both, {}, false, 0, 1, true, ph::console::kModelCount - 1);
    CHECK(last.console == ph::console::kModelCount - 1 && last.body.w == xl.body.w && last.top.y == xl.top.y);
    // Each model's screens are inside it, with room round them, and the hinge between them.
    for (const ph::console::Model& c : ph::console::kModels) {
        CHECK(near(c.x * 2 + 256, c.w) && c.top >= 16 && c.bottom >= c.top + 192 + 40 && c.bottom + 192 + 16 <= c.h);
    }
}

// The DS frame: both screens always, also in play; but not for a screen the player chose alone.
void test_always() {
    AutoView big, single;
    big.mode = AutoView::BigSmall;
    single.mode = AutoView::Single;
    for (const AutoView& av : {big, single, stacked()}) {
        CHECK(ph::views_for(1920, 1080, Layout::Auto, av, false, 43, 1, true, 2, true).console == 2);
        CHECK(ph::views_for(1920, 1080, Layout::Auto, av, false, 43, 1, true, -1, true).console < 0);
        CHECK(ph::views_for(1920, 1080, Layout::Bottom, av, false, 43, 1, true, 2, true).console < 0);
        CHECK(ph::views_for(1920, 1080, Layout::Auto, av, true, 43, 1, true, 2, true).console < 0);
    }
    const Views small = ph::views_for(400, 300, Layout::Auto, big, false, 0, 1, true, 2, true);
    CHECK(small.console < 0 && small.small_layer == 0);  // (no room: as without it)
}

// Not round one screen, nor a big and a small one, nor a stretched picture, nor in a small window, nor when off.
void test_no_console() {
    AutoView single, big;
    single.mode = AutoView::Single;
    big.mode = AutoView::BigSmall;
    for (const Layout l : {Layout::Top, Layout::Bottom})
        CHECK(ph::views_for(1920, 1080, l, stacked(), false, 0, 1, true, 1).console < 0);
    CHECK(ph::views_for(1920, 1080, Layout::Auto, single, false, 0, 1, true, 1).console < 0);
    CHECK(ph::views_for(1920, 1080, Layout::Auto, big, false, 0, 1, true, 1).console < 0);
    CHECK(ph::views_for(1920, 1080, Layout::Both, {}, true, 0, 1, true, 1).console < 0);
    CHECK(ph::views_for(1920, 1080, Layout::Both, {}, false, 0, 1, true, -1).console < 0);
    CHECK(ph::views_for(1920, 1080, Layout::Both, {}).console < 0);
    const Views small = ph::views_for(512, 480, Layout::Both, {}, false, 0, 1, false, 1);
    CHECK(small.console < 0 && small.top_shown && small.bottom_shown && near(small.top.h, 240));
    CHECK(ph::views_for(640, 560, Layout::Both, {}, false, 0, 1, false, 1).console == 1);
    CHECK(ph::views_for(0, 0, Layout::Both, {}, false, 0, 1, true, 1).console < 0);
}

// A scene with 3D on both screens: the engine changes screens every frame.
void test_dual_3d() {
    {
        ntr::Dual3D d;
        bool top = false;
        int on_at = -1;
        for (int i = 0; i < 60; i++) {
            top = !top;
            const bool on = d.step(top);
            if (on && on_at < 0) on_at = i;
            CHECK(on == (on_at >= 0));  // (and it stays)
        }
        CHECK(on_at >= 2 && on_at <= 4);
        // Slow frames in it do not end it ...
        for (int i = 0; i < 25; i++) CHECK(d.step(top));
        top = !top;
        CHECK(d.step(top));
        // ... half a second without a turn does, and one turn does not begin it again.
        int off_at = -1;
        for (int i = 1; i <= 60; i++)
            if (!d.step(top) && off_at < 0) off_at = i;
        CHECK(off_at >= 28 && off_at <= 34);
        top = !top;
        CHECK(!d.step(top));
        top = !top;
        CHECK(!d.step(top));
        for (int i = 0; i < 10; i++) CHECK(!d.step(top));
        // A new one is told again.
        for (int i = 0; i < 4; i++) d.step(top = !top);
        CHECK(d.step(top = !top));
    }
    {   // Single swaps (the map brought down, put away), even a quick pair: never.
        ntr::Dual3D d;
        bool top = false;
        for (int i = 0; i < 600; i++) {
            if (i % 90 == 10) top = !top;
            if (i % 90 == 12) top = !top;
            CHECK(!d.step(top));
        }
    }
    {   // Now and then (every sixth frame, a lagging game): no.
        ntr::Dual3D d;
        for (int i = 0; i < 300; i++) CHECK(!d.step((i / 6) & 1));
    }
    {   // The first frame, either way up, is no turn; three are told.
        ntr::Dual3D d;
        CHECK(!d.step(true) && !d.step(true));
        ntr::Dual3D e;
        CHECK(!e.step(true) && !e.step(false) && !e.step(true));
        CHECK(e.step(false));
    }
}

}  // namespace

int main() {
    test_game_pause();
    test_hd_layout();
    test_sand_glass();
    test_autosave();
    test_console_places();
    test_no_console();
    test_always();
    test_dual_3d();
    std::puts("layout: ok");
    return 0;
}
