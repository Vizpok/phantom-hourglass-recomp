// Unit tests for frame interpolation's GX stream matching and blending (runtime/src/gx_match.cpp), on synthetic
// command streams.
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "gx_match.hpp"

using ntr::gx::Entry;

static int failures = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                   \
        }                                                                 \
    } while (0)

namespace {

struct Object {
    uint32_t attr;      // polygon attributes: tells objects apart
    int32_t x;          // translation
    uint32_t tex = 0;   // texture parameters (0: none), as animated textures swap the address in them
};

// A scene as the game sends it: the camera (a 4x3 load in position mode with identity rotation), then each object
// drawn after restoring the camera matrix, moved by a translate.
std::vector<Entry> scene(int32_t camera_x, const std::vector<Object>& objects) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    add(0x10, 2);
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(camera_x), 0, 0};
    for (uint32_t p : camera) add(0x17, p);
    add(0x13, 0);  // store the camera
    for (const Object& o : objects) {
        add(0x14, 0);  // restore the camera
        add(0x1C, uint32_t(o.x)), add(0x1C, 0), add(0x1C, 0);
        add(0x29, o.attr);
        if (o.tex) add(0x2A, o.tex);
        add(0x40, 0);
        add(0x23, 0x00100010), add(0x23, 0x10);
        add(0x41, 0);
    }
    add(0x50, 0);
    return s;
}

// A scene drawn the way Phantom Hourglass draws shadows and skinned models: each object loads the camera matrix again
// and moves from there (scaled too, with `scaled`); its vertices come in `vertex` commands (the game encodes the
// vertices of what it builds each frame, like shadows, one way or another).
std::vector<Entry> reload_scene(int32_t camera_x, const std::vector<Object>& objects, uint8_t vertex = 0x23,
                                bool scaled = false) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(camera_x), 0, 0};
    add(0x10, 2);
    for (uint32_t p : camera) add(0x17, p);
    for (const Object& o : objects) {
        for (uint32_t p : camera) add(0x17, p);  // the camera again
        add(0x1C, uint32_t(o.x)), add(0x1C, 0), add(0x1C, 0);
        if (scaled) add(0x1B, 0x2000), add(0x1B, 0x2000), add(0x1B, 0x2000);
        add(0x29, o.attr);
        add(0x40, 0);
        for (int v = 0; v < 3; v++) {
            add(vertex, 0x00100010);
            if (ntr::gx::param_count(vertex) == 2) add(vertex, 0x10);
        }
        add(0x41, 0);
    }
    add(0x50, 0);
    return s;
}

// Water: a texture scrolled by the texture matrix's translation (s and t, 1/4096 of 1/16 texel: 0x10000 a texel).
std::vector<Entry> water(int32_t s, int32_t t, uint32_t tex, int32_t scale = 0x1000) {
    std::vector<Entry> e;
    const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
    add(0x10, 2);
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, 0, 0, 0};
    for (uint32_t p : camera) add(0x17, p);
    add(0x29, 1);
    add(0x2A, tex);
    add(0x2B, 0);
    add(0x10, 3);
    const uint32_t m[16] = {uint32_t(scale), 0, 0, 0, 0, 0x1000, 0, 0, 0, 0, 0x1000, 0, uint32_t(s), uint32_t(t), 0,
                            0x1000};
    for (uint32_t p : m) add(0x16, p);
    add(0x10, 2);
    add(0x40, 0);
    for (int v = 0; v < 3; v++) add(0x22, 0), add(0x23, 0x00100010), add(0x23, 0x10);
    add(0x41, 0);
    add(0x50, 0);
    return e;
}

// Texture parameters: coordinates moved by the texture matrix (mode 1), 16-colour, width and height 8 << w, 8 << h
// texels, repeated (mirrored with `mirror_t`).
uint32_t teximage(int w, int h, bool repeat = true, bool mirror_t = false) {
    return 1u << 30 | 3u << 26 | uint32_t(h) << 23 | uint32_t(w) << 20 | (mirror_t ? 1u << 19 : 0) |
           (repeat ? 3u << 16 : 0);
}

// Billboards the game composes with the camera itself: each loaded in view space (identity turn, its world x plus the
// camera's translation), not on top of the camera.
std::vector<Entry> billboard_scene(int32_t camera_x, const std::vector<Object>& objects) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    const auto load = [&](int32_t x) {
        const uint32_t m[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(x), 0, 0};
        for (uint32_t p : m) add(0x17, p);
    };
    add(0x10, 2);
    load(camera_x);
    for (const Object& o : objects) {
        load(o.x + camera_x);
        add(0x29, o.attr);
        add(0x40, 0);
        for (int v = 0; v < 3; v++) add(0x23, 0x00100010), add(0x23, 0x10);
        add(0x41, 0);
    }
    add(0x50, 0);
    return s;
}

// Particles as the game draws them: the matrix set to identity, then a multiply by a matrix the game composed with the
// camera (scale, and view-space translation: world x plus the camera's), in position-only mode; each particle's
// polygon attributes come before its identity, and the run ends with a push, identity and pop.
struct Particle {
    int32_t x, scale;
};
std::vector<Entry> particle_scene(int32_t camera_x, const std::vector<Particle>& particles) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    add(0x10, 2);
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(camera_x), 0, 0};
    for (uint32_t p : camera) add(0x17, p);
    add(0x10, 1);
    for (const Particle& q : particles) {
        add(0x29, 1);
        add(0x15, 0);
        const uint32_t m[12] = {uint32_t(q.scale), 0, 0, 0, uint32_t(q.scale), 0, 0, 0, uint32_t(q.scale),
                                uint32_t(q.x + camera_x), 0, 0};
        for (uint32_t p : m) add(0x19, p);
        add(0x20, 0x7FFF);
        add(0x40, 0);
        for (int v = 0; v < 3; v++) add(0x23, 0x00100010), add(0x23, 0x10);
        add(0x41, 0);
    }
    add(0x11, 0), add(0x15, 0), add(0x12, 1);
    add(0x50, 0);
    return s;
}

// Blob shadows as the game draws them: the camera reloaded and the material colour set once for the whole run, then
// each shadow pushed, moved and scaled, drawn, and popped by the next.
std::vector<Entry> shadow_scene(int32_t camera_x, const std::vector<Object>& shadows) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(camera_x), 0, 0};
    add(0x10, 2);
    for (uint32_t p : camera) add(0x17, p);
    add(0x40, 0), add(0x23, 0), add(0x23, 0), add(0x41, 0), add(0x00, 0);  // (something else drawn first)
    for (uint32_t p : camera) add(0x17, p);
    add(0x30, 0xFFFF);
    for (size_t k = 0; k < shadows.size(); k++) {
        if (k) add(0x12, 1);
        add(0x2A, 0x192F7F80), add(0x2B, 0xFFF), add(0x29, shadows[k].attr);
        add(0x11, 0);
        add(0x1C, uint32_t(shadows[k].x)), add(0x1C, 0x140), add(0x1C, 0x10000);
        add(0x1B, 0xE46), add(0x1B, 0), add(0x1B, 0x856);
        add(0x40, 0);
        for (int v = 0; v < 4; v++) add(0x22, 0), add(0x23, 0x00100010), add(0x23, 0x10);
        add(0x41, 0);
    }
    add(0x12, 1);
    add(0x50, 0);
    return s;
}

// Skinned models as the game draws them: the root reloads the camera, moves to the model's place, turns and scales,
// stores that in slot 0 and sets up the first part (an offset, a scale, its material); then each part's texture
// matrix and vertices, followed by the next part's set-up (restore slot 0, an offset, a scale, the material).
// `vertices` tells models apart; `s` is the texture scroll of each instance.
struct Actor {
    int32_t x, s;
    int vertices = 3;
    int32_t scale2 = 0x1000;  // the second part's scale
    bool texture43 = false;   // the second part's texture matrix as a 4x3 load (another layout: another kind of part)
};
std::vector<Entry> actor_scene(const std::vector<Actor>& actors) {
    std::vector<Entry> e;
    const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0xBB5, 0xAE8, 0, 0xFFFFF518, 0xBB5, 0x18758, 0xED30, 0xFFFCE716};
    const auto material = [&] {
        add(0x30, 0x7FFF), add(0x31, 0), add(0x29, 0x1F0080), add(0x2A, 1u << 30 | 3u << 26 | 3u << 23 | 3u << 20 | 3u << 16),
            add(0x2B, 0);
    };
    const auto part = [&](int32_t s, int vertices, bool texture43 = false) {
        add(0x10, 3);
        if (texture43) {
            const uint32_t m[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(s), 0, 0};
            for (uint32_t p : m) add(0x17, p);
        } else {
            const uint32_t m[16] = {0x1000, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0, 0x1000, 0, uint32_t(s), 0, 0, 0x1000};
            for (uint32_t p : m) add(0x16, p);
        }
        add(0x10, 2);
        add(0x40, 0);
        for (int v = 0; v < vertices; v++) add(0x22, 0), add(0x23, 0x00100010), add(0x23, 0x10);
        add(0x41, 0), add(0x00, 0);
    };
    add(0x10, 2);
    for (uint32_t p : camera) add(0x17, p);
    add(0x40, 0), add(0x23, 0), add(0x23, 0), add(0x41, 0), add(0x00, 0);  // (the ground)
    for (const Actor& o : actors) {
        for (uint32_t p : camera) add(0x17, p);  // the camera again
        add(0x1C, uint32_t(o.x)), add(0x1C, 0), add(0x1C, 0x10000);
        const uint32_t turn[9] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000};
        for (uint32_t p : turn) add(0x1A, p);
        add(0x1B, 0x1000), add(0x1B, 0x1000), add(0x1B, 0x1000);
        add(0x13, 0);
        add(0x1C, 0), add(0x1C, 0x13), add(0x1C, 0);
        add(0x1B, 0x1000), add(0x1B, 0x1000), add(0x1B, 0x1000);
        material();
        part(o.s, o.vertices);
        add(0x1B, 0x1000), add(0x1B, 0x1000), add(0x1B, 0x1000);
        add(0x14, 0);
        add(0x1C, 0), add(0x1C, 0x16), add(0x1C, 0);
        add(0x1B, uint32_t(o.scale2)), add(0x1B, uint32_t(o.scale2)), add(0x1B, uint32_t(o.scale2));
        material();
        part(o.s + 0x20000, o.vertices + 1, o.texture43);
    }
    add(0x50, 0);
    return e;
}

// The scene with a polygon attribute set before the camera load (it then belongs to the camera's run of commands).
std::vector<Entry> with_prefix(std::vector<Entry> s, uint32_t attr) {
    s.insert(s.begin() + 1, Entry{0x29, attr});
    return s;
}

// Whether two streams are the same, command for command and parameter for parameter.
bool same_entries(const std::vector<Entry>& x, const std::vector<Entry>& y) {
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); i++)
        if (x[i].op != y[i].op || x[i].param != y[i].param) return false;
    return true;
}

// The parameter of the n-th command with opcode `op` (its first parameter + k).
uint32_t param(const std::vector<Entry>& s, uint8_t op, int n, int k = 0) {
    for (size_t i = 0; i < s.size(); i += ntr::gx::entry_count(s[i].op))
        if (s[i].op == op && n-- == 0) return s[i + k].param;
    return 0xDEADBEEF;
}

void test_param_counts() {
    CHECK(ntr::gx::param_count(0x16) == 16);
    CHECK(ntr::gx::param_count(0x17) == 12);
    CHECK(ntr::gx::param_count(0x1C) == 3);
    CHECK(ntr::gx::entry_count(0x15) == 1);  // no parameters, but one FIFO entry
    CHECK(ntr::gx::entry_count(0x34) == 32);
}

void test_same_opcodes_blend() {
    const auto a = scene(0, {{1, 0x1000}});
    const auto b = scene(0x2000, {{1, 0x3000}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended == 2);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);  // camera halfway
    CHECK(param(out, 0x1C, 0) == 0x2000);     // object halfway
    CHECK(param(out, 0x17, 0, 0) == 0x1000);  // unchanged parameters stay
}

void test_blend_fraction() {
    const auto a = scene(0, {{1, 0}});
    const auto b = scene(0x3000, {{1, -0x3000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 2, 3);  // two thirds of the way from a to b
    CHECK(param(out, 0x17, 0, 9) == 0x2000);
    CHECK(int32_t(param(out, 0x1C, 0)) == -0x2000);
}

void test_camera_cut() {
    const auto a = scene(0, {{1, 0x1000}});
    const auto b = scene(0x100000, {{1, 0x3000}});  // the camera moved 256 units: a cut
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(r.cut);
    CHECK(r.blended == 0);
    CHECK(param(out, 0x1C, 0) == 0x3000);  // nothing blended
}

void test_teleport() {
    const auto a = scene(0, {{1, 0x1000}, {2, 0x1000}});
    const auto b = scene(0x2000, {{1, 0x41000}, {2, 0x3000}});  // object 1 jumped 64 units
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x1C, 0) == 0x41000);  // snaps
    CHECK(param(out, 0x1C, 1) == 0x2000);   // the others still blend
    CHECK(param(out, 0x17, 0, 9) == 0x1000);
}

void test_chunk_alignment() {
    // An object appears between two others: the opcode sequences differ, the common objects still line up.
    const auto a = scene(0, {{1, 0x1000}, {2, 0x1000}});
    const auto b = scene(0, {{1, 0x3000}, {3, 0x5000}, {2, 0x7000}});
    CHECK(!ntr::gx::same_opcodes(a, b));
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended == 2);
    CHECK(param(out, 0x1C, 0) == 0x2000);  // object 1
    CHECK(param(out, 0x1C, 1) == 0x5000);  // the new object as it is
    CHECK(param(out, 0x1C, 2) == 0x4000);  // object 2
}

void test_chunk_alignment_sprites() {
    // Sprites as the game draws them: each wrapped in matrix mode switches, so nothing but a mode switch separates one
    // from the next. A sprite appears before the second one, whose polygon ID and alpha change as it fades: the
    // second still lines up.
    const auto sprites = [](const std::vector<std::pair<uint32_t, int32_t>>& objects) {
        std::vector<Entry> s;
        const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
        for (const auto& [attr, x] : objects) {
            add(0x10, 2);
            const uint32_t m[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(x), 0, 0};
            for (uint32_t p : m) add(0x17, p);
            add(0x29, attr);
            add(0x40, 0);
            add(0x23, 0x00100010), add(0x23, 0x10);
            add(0x41, 0);
            add(0x10, 0);
            add(0x15, 0);
        }
        add(0x50, 0);
        return s;
    };
    const auto a = sprites({{0x011F0001, 0x1000}, {0x021F0002, 0x1000}});
    const auto b = sprites({{0x011F0001, 0x3000}, {0x021F0003, 0x5000}, {0x030F0002, 0x7000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x17, 0, 9) == 0x2000);  // sprite 1
    CHECK(param(out, 0x17, 1, 9) == 0x5000);  // the new sprite as it is
    CHECK(param(out, 0x17, 2, 9) == 0x4000);  // sprite 2, fading
}

// A scene with one object turned by `yaw` degrees about y and scaled by `scale`, drawn through a 4x3 multiply. With
// `camera_yaw`, the camera load is turned instead.
std::vector<Entry> turning_scene(double yaw, double scale = 1, double camera_yaw = 0) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096))); };
    const auto rot_y = [&](uint8_t op, double deg, double k) {
        const double r = deg * 3.14159265358979323846 / 180, c = std::cos(r) * k, n = std::sin(r) * k;
        const double m[12] = {c, 0, -n, 0, k, 0, n, 0, c, 0, 0, 0};
        for (double v : m) add(op, fx(v));
    };
    add(0x10, 2);
    rot_y(0x17, camera_yaw, 1);
    add(0x13, 0);
    add(0x14, 0);
    rot_y(0x19, yaw, scale);
    add(0x29, 1);
    add(0x40, 0);
    add(0x23, 0x00100010), add(0x23, 0x10);
    add(0x41, 0);
    add(0x50, 0);
    return s;
}

// The 3x3 part of the n-th command with opcode `op`, as doubles.
std::array<double, 9> linear(const std::vector<Entry>& s, uint8_t op, int n = 0) {
    std::array<double, 9> m{};
    for (int k = 0; k < 9; k++) m[k] = int32_t(param(s, op, n, k)) / 4096.0;
    return m;
}

double row_length(const std::array<double, 9>& m, int r) {
    return std::sqrt(m[r * 3] * m[r * 3] + m[r * 3 + 1] * m[r * 3 + 1] + m[r * 3 + 2] * m[r * 3 + 2]);
}

double yaw_of(const std::array<double, 9>& m) { return std::atan2(-m[2], m[0]) * 180 / 3.14159265358979323846; }

bool near(double a, double b, double eps = 0.01) { return std::abs(a - b) < eps; }

void test_rotation_slerp() {
    // A 90-degree turn at the midpoint is a 45-degree turn of the same size (element-wise it would shrink to 0.71).
    const auto a = turning_scene(0), b = turning_scene(90);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended > 0);
    const auto m = linear(out, 0x19);
    CHECK(near(yaw_of(m), 45, 0.1));
    for (int row = 0; row < 3; row++) CHECK(near(row_length(m, row), 1));
}

void test_rotation_with_scale() {
    // A scaled object turning 60 degrees, a third of the way: 20 degrees, still twice the size.
    const auto a = turning_scene(0, 2), b = turning_scene(60, 2);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 3);
    const auto m = linear(out, 0x19);
    CHECK(near(yaw_of(m), 20, 0.1));
    CHECK(near(row_length(m, 0), 2));
    CHECK(near(row_length(m, 1), 2));
}

void test_rotation_snap() {
    // 150 degrees in one step is a snap, not a turn: the new matrix stays.
    const auto a = turning_scene(0), b = turning_scene(150);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(linear(out, 0x19) == linear(b, 0x19));
}

void test_degenerate_falls_back() {
    // An object growing from nothing cannot be decomposed: it is blended element-wise.
    const auto a = turning_scene(0, 0), b = turning_scene(0, 0.25);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(near(linear(out, 0x19)[0], 0.125, 0.001));
}

void test_camera_stays_element_wise() {
    // The camera is blended element-wise: cos 20 = 0.94 halfway towards 1 is 0.97, not cos 10 = 0.985.
    const auto a = turning_scene(0, 1, 0), b = turning_scene(0, 1, 20);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(near(linear(out, 0x17)[0], (1 + std::cos(20 * 3.14159265358979323846 / 180)) / 2, 0.001));
}

void test_twins_by_position() {
    // Three objects of the same model: the first leaves the view and one enters after the last. The two that stay keep
    // their place (by order they would each slide towards the next one), the new one shows as it is.
    const auto a = scene(0, {{1, 0x1000}, {1, 0x3000}, {1, 0x5000}});
    const auto b = scene(0, {{1, 0x3000}, {1, 0x5000}, {1, 0x7000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x3000);
    CHECK(param(out, 0x1C, 1) == 0x5000);
    CHECK(param(out, 0x1C, 2) == 0x7000);
}

void test_twins_aligned() {
    // The same with fewer objects in `b` (the streams no longer line up command for command), and another model after
    // them that moves.
    const auto a = scene(0, {{1, 0x1000}, {1, 0x3000}, {1, 0x5000}, {2, 0x1000}});
    const auto b = scene(0, {{1, 0x3000}, {1, 0x5000}, {2, 0x2000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x3000);
    CHECK(param(out, 0x1C, 1) == 0x5000);
    CHECK(param(out, 0x1C, 2) == 0x1800);
}

void test_twins_swapped() {
    // Two objects of the same model drawn in the other order: each blends with itself.
    const auto a = scene(0, {{1, 0x1000}, {1, 0x8000}});
    const auto b = scene(0, {{1, 0x8100}, {1, 0x1100}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x8080);
    CHECK(param(out, 0x1C, 1) == 0x1080);
}

void test_twins_ambiguous() {
    // An object halfway between two of the same model in the scene before: no telling which it was, so it stays as it
    // is (moving at the game's rate) rather than sliding from the wrong one.
    const auto a = scene(0, {{1, 0x1000}, {1, 0x3000}});
    const auto b = scene(0, {{1, 0x2000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x2000);
}

void test_animated_texture() {
    // Grass with an animated texture: the frame (the texture address) changes, the tuft is the same one.
    const auto a = scene(0, {{1, 0x1000, 0x35200438}, {1, 0x3000, 0x35200418}});
    const auto b = scene(0, {{1, 0x1100, 0x35200418}, {1, 0x3100, 0x35200418}, {2, 0x5000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x1080);
    CHECK(param(out, 0x1C, 1) == 0x3080);
    CHECK(param(out, 0x1C, 2) == 0x5000);
}

void test_camera_with_new_first_object() {
    // A new object drawn first, right after the camera: the camera and the others still blend.
    const auto a = scene(0, {{1, 0x1000}, {2, 0x1000}});
    const auto b = scene(0x2000, {{3, 0x5000}, {1, 0x3000}, {2, 0x3000}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);
    CHECK(param(out, 0x1C, 0) == 0x5000);
    CHECK(param(out, 0x1C, 1) == 0x2000);
    CHECK(param(out, 0x1C, 2) == 0x2000);
}

void test_camera_unaligned_run() {
    // Whatever runs with the camera load changes: the camera still blends.
    const auto a = with_prefix(scene(0, {{1, 0x1000}}), 1);
    const auto b = with_prefix(scene(0x2000, {{1, 0x3000}, {2, 0x5000}}), 2);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);
    CHECK(param(out, 0x1C, 0) == 0x2000);
}

void test_camera_reload_follows_camera() {
    // An object that reloads the camera and pairs with nothing (new in `b`): it stays where it is in `b`, but seen
    // through the blended camera like everything else.
    const auto a = reload_scene(0, {{1, 0x1000}});
    const auto b = reload_scene(0x2000, {{2, 0x3000}}, 0x23, /*scaled=*/true);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);  // the camera
    CHECK(param(out, 0x17, 1, 9) == 0x1000);  // its reload
    CHECK(param(out, 0x1C, 0) == 0x3000);
}

void test_twins_after_camera_reload() {
    // Objects that each reload the camera are told apart by where they move from there, not by the camera.
    const auto a = reload_scene(0, {{1, 0x1000}, {1, 0x3000}, {1, 0x5000}});
    const auto b = reload_scene(0, {{1, 0x3000}, {1, 0x5000}, {1, 0x7000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x3000);
    CHECK(param(out, 0x1C, 1) == 0x5000);
    CHECK(param(out, 0x1C, 2) == 0x7000);
}

void test_vertex_encoding_changes() {
    // Shadows whose vertices come in other commands this frame (their chunk keys change): they pair by matrix layout
    // and place; a new object of the same layout, with no clear partner, stays as it is.
    const auto a = reload_scene(0, {{1, 0x1000}, {1, 0x3000}}, 0x23);
    const auto b = reload_scene(0, {{1, 0x1100}, {1, 0x3100}, {2, 0x5000}}, 0x24);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x1080);
    CHECK(param(out, 0x1C, 1) == 0x3080);
    CHECK(param(out, 0x1C, 2) == 0x5000);
}

void test_texture_scroll() {
    // A texture scrolling 6 texels a step: halfway is 3 texels on.
    const auto a = water(0x100000, 0, teximage(4, 4)), b = water(0x160000, 0, teximage(4, 4));
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x130000);
}

void test_texture_wrap() {
    // The same across the wrap of a 128-texel texture (126 texels, then 4): it keeps going forward (the translation
    // passes 128 texels, which shows the same), not 61 texels back.
    const auto a = water(0x7E0000, 0, teximage(4, 4)), b = water(0x40000, 0, teximage(4, 4));
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x810000);
    out = b;
    ntr::gx::blend(a, b, out, 1, 3);
    CHECK(param(out, 0x16, 0, 12) == 0x800000);
}

void test_texture_wrap_mirrored() {
    // Down a 64-texel texture repeated mirrored (it repeats every 128 texels): from 127 texels to 1 is 2 on.
    const auto a = water(0, 0x7F0000, teximage(4, 3, true, true)), b = water(0, 0x10000, teximage(4, 3, true, true));
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 13) == 0x800000);
}

void test_texture_no_repeat() {
    // A texture that does not repeat has no wrap: a small step blends as it is; what would be a wrap of a repeating
    // texture (127.5 texels to 0.5) is a jump, left as in the new scene.
    const uint32_t clamped = teximage(4, 4, false);
    auto a = water(0x100000, 0, clamped), b = water(0x108000, 0, clamped);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x104000);
    a = water(0x7F8000, 0, clamped), b = water(0x8000, 0, clamped);
    out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x8000);
    // The same on a repeating texture is the wrap: a texel on.
    a = water(0x7F8000, 0, teximage(4, 4)), b = water(0x8000, 0, teximage(4, 4));
    out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x800000);
}

void test_view_space_billboards() {
    // Billboards the game composed with the camera, 1 unit apart and standing still, while the camera moves 0.75
    // units: told apart where they are in the world (view space would pair each with the other).
    const auto a = billboard_scene(0, {{1, 0x1000}, {1, 0x2000}});
    const auto b = billboard_scene(0xC00, {{1, 0x1000}, {1, 0x2000}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x17, 1, 9) == 0x1600);
    CHECK(param(out, 0x17, 2, 9) == 0x2600);
}

void test_view_space_particles() {
    // Particles 1.5 units apart standing still while the camera moves 1.7 units: each with itself.
    const std::vector<Particle> p = {{0x1000, 0x200}, {0x2800, 0x200}, {0x4000, 0x200}};
    const auto a = particle_scene(0, p), b = particle_scene(0x1B33, p);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    for (int k = 0; k < 3; k++) CHECK(std::abs(int32_t(param(out, 0x19, k, 9)) - (p[k].x + 0x1B33 / 2)) <= 1);
}

// The rays of one effect (an item found), as the game draws them: each set to identity, moved by nothing, then placed
// by a matrix -- all in one place, turned each its way; or the camera multiplied onto identity and then placed. One
// dies at the front of the run: each of the others blends with itself, not with the one that was next to it.
std::vector<Entry> ray_scene(int32_t camera_x, const std::vector<double>& angles, bool on_camera, uint32_t lift = 0) {
    std::vector<Entry> s = {{0x10, 2}};
    const auto fix = [](double v) { return uint32_t(int32_t(std::lround(v * 4096))); };
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(camera_x), 0, 0};
    for (const uint32_t p : camera) s.push_back({0x17, p});
    s.push_back({0x10, 1});
    for (const double angle : angles) {
        s.push_back({0x29, 1});
        s.push_back({0x15, 0});
        for (int k = 0; k < 3; k++) s.push_back({0x1C, k == 1 ? lift : 0});
        if (on_camera)
            for (const uint32_t p : camera) s.push_back({0x19, p});
        const double c = std::cos(angle) * 0.5, n = std::sin(angle) * 0.5;
        const uint32_t m[12] = {fix(c), fix(n), 0, fix(-n), fix(c), 0, 0, 0, 0x1000,
                                on_camera ? 0x2000u : uint32_t(0x2000 + camera_x), 0x1000, uint32_t(-0x6000)};
        for (const uint32_t p : m) s.push_back({0x19, p});
        s.push_back({0x20, 0x7FFF});
        s.push_back({0x40, 0});
        for (int v = 0; v < 3; v++) s.push_back({0x23, 0x00100010}), s.push_back({0x23, 0x10});
        s.push_back({0x41, 0});
    }
    s.push_back({0x11, 0}), s.push_back({0x15, 0}), s.push_back({0x12, 1});
    s.push_back({0x50, 0});
    return s;
}

void test_rays_of_one_effect() {
    const std::vector<double> all = {0.2, 1.1, 2.3, 3.0, 4.4, 5.6};
    const std::vector<double> later(all.begin() + 1, all.end());
    for (const bool on_camera : {false, true})
        for (const int32_t moved : {0, 0x500}) {
            const auto a = ray_scene(0, all, on_camera), b = ray_scene(moved, later, on_camera);
            auto out = b;
            const auto r = ntr::gx::blend(a, b, out, 1, 2);
            CHECK(!r.cut && r.snapped == 0);
            for (size_t k = 0; k < later.size(); k++) {
                const int at = int(on_camera ? 2 * k + 1 : k);
                for (int p = 0; p < 9; p++)  // (turned as it was: not on its way to another)
                    CHECK(std::abs(int32_t(param(out, 0x19, at, p)) - int32_t(param(b, 0x19, at, p))) <= 2);
                const int32_t x = on_camera ? 0x2000 : 0x2000 + moved / 2;
                CHECK(std::abs(int32_t(param(out, 0x19, at, 9)) - x) <= 2);
                if (on_camera)  // the camera's copy is the blended camera, as every load of it
                    for (int p = 0; p < 12; p++) CHECK(param(out, 0x19, 2 * int(k), p) == param(out, 0x17, 0, p));
            }
        }
    // The glows of flames: moved in the view first, then set on the camera. One goes out of view at the front of the run
    // and one comes into it at the end: the others are themselves, and the new one is where it is, not moved twice.
    {
        const auto places = [](std::vector<Entry> s, const std::vector<uint32_t>& x) {
            size_t n = 0;
            for (Entry& e : s)
                if (e.op == 0x19 && e.param == 0x2000) e.param = x[n++];
            CHECK(n == x.size());
            return s;
        };
        const auto a = places(ray_scene(0, {0, 0, 0}, true, 409), {0x8000, 0x10000, 0x18000});
        const auto b = places(ray_scene(0x600, {0, 0, 0}, true, 409), {0x10000, 0x18000, 0x60000});
        auto out = b;
        const auto r = ntr::gx::blend(a, b, out, 1, 2);
        CHECK(!r.cut && r.snapped == 0);
        const uint32_t want[3] = {0x10000, 0x18000, 0x60000};
        for (int k = 0; k < 3; k++) {
            CHECK(param(out, 0x1C, k, 0) == 0 && param(out, 0x1C, k, 1) == 409 && param(out, 0x1C, k, 2) == 0);
            CHECK(param(out, 0x19, 2 * k, 9) == 0x300);      // the camera, blended
            CHECK(param(out, 0x19, 2 * k + 1, 9) == want[k]);  // and the glow's own place in the world
        }
    }
    // The glows of torches: a step towards the viewer, and then their place in view. One comes into it at the front of the
    // run: the others stay on their torches, as they were all in one place by that step alone.
    {
        const auto torches = [](std::vector<Entry> s, const std::vector<uint32_t>& x) {
            size_t n = 0, steps = 0;
            for (size_t i = 0; i < s.size(); i++) {
                if (s[i].op == 0x1C && i + 2 < s.size() && s[i + 2].op == 0x1C && s[i - 1].op == 0x15) s[i + 2].param = 0x4CD, steps++;
                if (s[i].op == 0x19 && s[i].param == 0x2000) s[i].param = x[n++];
            }
            CHECK(n == x.size() && steps == x.size());
            return s;
        };
        const auto a = torches(ray_scene(0, {0, 0}, false), {0x8000, 0x10000});
        const auto b = torches(ray_scene(0, {0, 0, 0}, false), {0x400, 0x8400, 0x10400});
        auto out = b;
        const auto r = ntr::gx::blend(a, b, out, 1, 2);
        CHECK(!r.cut && r.snapped == 0);
        const uint32_t want[3] = {0x400, 0x8200, 0x10200};
        for (int k = 0; k < 3; k++) CHECK(param(out, 0x1C, k, 2) == 0x4CD && param(out, 0x19, k, 9) == want[k]);
    }
    // A newborn one set on the camera (its chunk pairs with nothing) is seen by the blended camera too.
    {
        const auto a = ray_scene(0, {0.2}, true);
        auto b = ray_scene(0x600, {0.2, 2.0}, true);
        int seen = 0;
        for (size_t i = 0; i < b.size(); i++)
            if (b[i].op == 0x19 && b[i].param == 0x2000 && ++seen == 2) b[i].param = 0x40000;  // (far from the other)
        CHECK(seen == 2);
        auto out = b;
        ntr::gx::blend(a, b, out, 1, 2);
        CHECK(param(out, 0x17, 0, 9) == 0x300);
        for (const int at : {0, 2}) CHECK(param(out, 0x19, at, 9) == 0x300);
        CHECK(param(out, 0x19, 3, 9) == 0x40000);
    }
    // Being in another place still outweighs any turn: two that each turned half round stay themselves.
    const auto two = [](double turn) {
        std::vector<Entry> s = ray_scene(0, {turn}, true), t = ray_scene(0, {turn + 3.14159}, true);
        for (Entry& e : t)
            if (e.op == 0x19 && e.param == 0x2000) e.param = 0x2800;  // (half a unit beside)
        s.resize(s.size() - 4);
        s.insert(s.end(), t.begin() + 14, t.end());
        return s;
    };
    const auto a = two(0), b = two(3.14159);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x19, 1, 9) == 0x2000 && param(out, 0x19, 3, 9) == 0x2800);
}

// A particle born in the new scene, far from any other, in view space: it is where the game put it in the world, seen
// by the blended camera as everything else is (not by the new scene's, a camera step off).
void test_newborn_particle_follows_camera() {
    const auto a = particle_scene(0, {{0x1000, 0x200}});
    const auto b = particle_scene(0xC00, {{0x1000, 0x200}, {0x9000, 0x340}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x19, 0, 9) == 0x1600);  // (the old one, blended)
    CHECK(param(out, 0x19, 1, 9) == 0x9600);  // the newborn: 0x9000 in the world, and half the camera's way
    CHECK(param(out, 0x19, 1, 10) == 0 && param(out, 0x19, 1, 11) == 0);
    CHECK(param(out, 0x19, 1, 0) == 0x340 && param(out, 0x19, 1, 4) == 0x340);  // its size as it is
    // One that moved by itself while the camera did too: blended once, not then followed as well.
    const auto m0 = particle_scene(0, {{0x1000, 0x200}, {0x6000, 0x200}}), m1 = particle_scene(0xC00, {{0x1400, 0x200}, {0x6000, 0x200}});
    out = m1;
    ntr::gx::blend(m0, m1, out, 1, 2);
    CHECK(param(out, 0x19, 0, 9) == 0x1200 + 0x600);
    CHECK(param(out, 0x19, 1, 9) == 0x6000 + 0x600);
    // One kept in front of the camera (the same in view space in both scenes) stays there.
    const auto h0 = particle_scene(0, {{0x2000, 0x200}}), h1 = particle_scene(0x300, {{0x2000 - 0x300, 0x200}});
    out = h1;
    ntr::gx::blend(h0, h1, out, 1, 2);
    CHECK(param(out, 0x19, 0, 9) == 0x2000);
    // With the camera still it stays exactly as it is; so does one under a projection without depth (a picture drawn
    // flat over the scene).
    const auto c = particle_scene(0, {{0x1000, 0x200}, {0x9000, 0x340}});
    out = c;
    ntr::gx::blend(a, c, out, 1, 2);
    CHECK(param(out, 0x19, 1, 9) == 0x9000);
    const auto flat = [](std::vector<Entry> s) {
        std::vector<Entry> p = {{0x10, 0}};
        for (int i = 0; i < 16; i++) p.push_back({0x16, i % 5 == 0 ? 0x1000u : 0u});
        p.insert(p.end(), s.begin(), s.end());
        return p;
    };
    const auto fa = flat(a), fb = flat(b);
    out = fb;
    ntr::gx::blend(fa, fb, out, 1, 2);
    CHECK(param(out, 0x19, 1, 9) == 0x9C00);
}

// The same under a turning camera: a newborn billboard goes round with the world (its picture still faces the view),
// and a new model the game composed with the camera turns with it.
void test_newborn_objects_turn_with_camera() {
    const auto scene_of = [](double angle, bool newborn) {
        std::vector<Entry> s = {{0x10, 2}};
        const double c = std::cos(angle), n = std::sin(angle);
        const auto fix = [](double v) { return uint32_t(int32_t(std::lround(v * 4096))); };
        const auto load = [&](const double (&m)[12]) {
            for (const double v : m) s.push_back({0x17, fix(v)});
        };
        const auto draw = [&](uint32_t attr) {
            s.push_back({0x29, attr});
            s.push_back({0x40, 0});
            for (int v = 0; v < 3; v++) s.push_back({0x23, 0x00100010}), s.push_back({0x23, 0x10});
            s.push_back({0x41, 0});
        };
        load({c, 0, -n, 0, 1, 0, n, 0, c, 1, 2, -10});  // the camera
        s.push_back({0x29, 7});
        s.push_back({0x40, 1});
        for (int v = 0; v < 3; v++) s.push_back({0x23, 0x00100010}), s.push_back({0x23, 0x10});
        s.push_back({0x41, 0});
        if (newborn) {
            const double w[3] = {3, 1, 4};  // the world's place
            const double v[3] = {w[0] * c + w[2] * n + 1, w[1] + 2, -w[0] * n + w[2] * c - 10};
            load({1, 0, 0, 0, 1, 0, 0, 0, 1, v[0], v[1], v[2]});  // a billboard
            draw(11);
            load({c, 0, -n, 0, 1, 0, n, 0, c, v[0], v[1], v[2]});  // a model facing as the world does
            draw(12);
        }
        s.push_back({0x50, 0});
        return s;
    };
    const double t0 = 0.30, t1 = 0.42;
    const auto a = scene_of(t0, false), b = scene_of(t1, true);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    double cam[12];
    for (int p = 0; p < 12; p++) cam[p] = int32_t(param(out, 0x17, 0, p)) / 4096.0;
    for (int which = 1; which <= 2; which++) {
        const double w[3] = {3, 1, 4};
        for (int k = 0; k < 3; k++) {
            const double want = w[0] * cam[k] + w[1] * cam[3 + k] + w[2] * cam[6 + k] + cam[9 + k];
            CHECK(std::abs(int32_t(param(out, 0x17, which, 9 + k)) / 4096.0 - want) < 0.002);
        }
    }
    for (int p = 0; p < 9; p++) {
        CHECK(param(out, 0x17, 1, p) == (p % 4 == 0 ? 0x1000u : 0u));                                      // the billboard
        CHECK(std::abs(int32_t(param(out, 0x17, 2, p)) - int32_t(param(out, 0x17, 0, p))) <= 3);  // the model: the camera's turn
    }
}

void test_particle_tail() {
    // A particle is born at the front of the run and the last one dies: the one now last keeps its place and size
    // (the end of each particle's chunk sets up the next one, so the last chunk ends otherwise), the newborn shows as
    // it is (not sliding from the one that died).
    const auto a = particle_scene(0, {{0x1000, 0x300}, {0x1400, 0x280}, {0x1800, 0x200}, {0x1C00, 0x100}});
    const auto b = particle_scene(0, {{0x800, 0x380}, {0x1000, 0x300}, {0x1400, 0x280}, {0x1800, 0x200}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x19, 0, 9) == 0x800);
    CHECK(param(out, 0x19, 0, 0) == 0x380);
    CHECK(param(out, 0x19, 3, 9) == 0x1800);
    CHECK(param(out, 0x19, 3, 0) == 0x200);
}

void test_shadow_run() {
    // The first blob shadow of the run changes (the one before it went out of view): the new first one, standing
    // still, stays put (only the first carries the run's material, which must not set it apart).
    const auto a = shadow_scene(0, {{1, 0x1000}, {1, 0x3000}, {1, 0x5000}});
    const auto b = shadow_scene(0x100, {{1, 0x3000}, {1, 0x5000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x3000);
    CHECK(param(out, 0x1C, 1) == 0x5000);
}

void test_slot_reuse() {
    // A new object drawn in the place in the stream of one that left (the streams have the same opcodes): it shows as
    // it is, not sliding from the one that left.
    const auto a = scene(0, {{1, 0x1000}, {1, 0x3000}, {1, 0x5000}});
    const auto b = scene(0, {{1, 0x7000}, {1, 0x3000}, {1, 0x5000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x7000);
    CHECK(param(out, 0x1C, 1) == 0x3000);
    // Likewise objects with no clear partner in streams with the same opcodes.
    const auto c = scene(0, {{1, 0x1000}, {1, 0x3000}}), d = scene(0, {{1, 0x2000}, {1, 0x5000}});
    out = d;
    ntr::gx::blend(c, d, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0x2000);
    CHECK(param(out, 0x1C, 1) == 0x5000);
}

void test_reordered_count() {
    // The count of objects paired by place against their order: the two that kept their place but moved up in the
    // stream, not the one with no partner.
    const auto a = scene(0, {{1, 0x1000}, {1, 0x3000}, {1, 0x5000}});
    const auto b = scene(0, {{1, 0x3000}, {1, 0x5000}, {1, 0x7000}});
    auto out = b;
    CHECK(ntr::gx::blend(a, b, out, 1, 2).reordered == 2);
    const auto c = scene(0, {{1, 0x1000}, {1, 0x3000}}), d = scene(0, {{1, 0x2000}});
    out = d;
    CHECK(ntr::gx::blend(c, d, out, 1, 2).reordered == 0);
}

void test_texture_clamped_scroll() {
    // An effect sliding a texture that does not repeat (32 texels) by 2.2 texels a step: a scroll, blended.
    const auto a = water(0, 0x100000, teximage(2, 2, false)), b = water(0, 0x123380, teximage(2, 2, false));
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(r.snapped == 0);
    CHECK(param(out, 0x16, 0, 13) == 0x1119C0);
}

void test_texture_jumps_snap() {
    // A texture that jumps rather than scrolls is left as it is in the new scene: a flipbook cell on a texture that
    // does not repeat, half a repeating texture, a texture scale reset.
    const auto check_snaps = [](const std::vector<Entry>& a, const std::vector<Entry>& b) {
        auto out = b;
        const auto r = ntr::gx::blend(a, b, out, 1, 2);
        CHECK(r.snapped == 1);
        CHECK(same_entries(out, b));
    };
    check_snaps(water(0, 0, teximage(3, 3, false)), water(0x200000, 0, teximage(3, 3, false)));
    check_snaps(water(0, 0, teximage(3, 3)), water(0x200000, 0, teximage(3, 3)));
    check_snaps(water(0, 0, teximage(3, 3), 0x4000), water(0, 0, teximage(3, 3), 0x1000));
}

void test_far_lone_twins() {
    // One object of a model leaves and another of the same model enters 9 units away (far more than anything moves in
    // a step): two different objects, not one that moved; the new one shows as it is.
    const auto a = scene(0, {{1, 0x1000}, {2, 0x1000}});
    const auto b = scene(0, {{1, 0xA000}, {2, 0x1400}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1C, 0) == 0xA000);
    CHECK(param(out, 0x1C, 1) == 0x1200);
}

void test_camera_chunk_unpaired() {
    // The camera's own chunk pairs with nothing (the matrix mode it is loaded in changed): the camera still blends.
    auto a = scene(0, {{1, 0x1000}});
    a[0].param = 1;  // position-only mode, where `b` uses position and vector
    const auto b = scene(0x2000, {{1, 0x3000}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.camera_unaligned);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);
}

void test_actor_parts_follow_their_model() {
    // Three instances of a skinned model, each with its own texture scroll; the first leaves the view. Each part
    // pairs with the same part of the same instance (the parts restore the slot their root stored, and so stand where
    // the root does), not with the instance before it in the stream.
    const auto a = actor_scene({{0x1000, 0x100000}, {0x5000, 0x140000}, {0x9000, 0x180000}});
    const auto b = actor_scene({{0x5000, 0x140000}, {0x9000, 0x180000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x140000);  // instance 2, first part
    CHECK(param(out, 0x16, 1, 12) == 0x160000);  // its second part
    CHECK(param(out, 0x16, 2, 12) == 0x180000);  // instance 3
    CHECK(param(out, 0x16, 3, 12) == 0x1A0000);
}

void test_actor_parts_of_other_models() {
    // One model leaves at 1 unit and another enters at 10 units (other parts: other keys, the same matrix layout):
    // none of the new model's parts blends with the old model's.
    const auto a = actor_scene({{0x1000, 0x100000, 3}});
    const auto b = actor_scene({{0xA000, 0x140000, 5}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x140000);
    CHECK(param(out, 0x16, 1, 12) == 0x160000);
    CHECK(param(out, 0x1C, 0) == 0xA000);
}

void test_tail_of_another_object() {
    // A part's chunk ends with the set-up of the next part (its offset and scale). When the next part is another kind
    // of part in the new scene (it pairs with nothing), that set-up is not blended towards the old next part's.
    const auto a = actor_scene({{0x1000, 0x100000}});
    const auto b = actor_scene({{0x1000, 0x100000, 3, 0x1800, true}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x1B, 3, 0) == 0x1800);
    // With the same next part, it is.
    const auto c = actor_scene({{0x1000, 0x100000, 3, 0x1800}});
    out = c;
    ntr::gx::blend(a, c, out, 1, 2);
    CHECK(param(out, 0x1B, 3, 0) == 0x1400);
}

void test_pairs_cache() {
    // The blends of one pair of scenes can share the pairing: the same results as working it out each time.
    const auto a = scene(0, {{1, 0x1000}, {1, 0x3000}, {2, 0x1000}});
    const auto b = scene(0x800, {{1, 0x3100}, {3, 0x2000}, {2, 0x1800}, {1, 0x1100}});
    ntr::gx::Pairs pairs;
    for (int num = 1; num < 3; num++) {
        auto plain = b, cached = b;
        const auto r1 = ntr::gx::blend(a, b, plain, num, 3);
        const auto r2 = ntr::gx::blend(a, b, cached, num, 3, &pairs);
        CHECK(same_entries(plain, cached));
        CHECK(r1.blended == r2.blended && r1.reordered == r2.reordered);
    }
}

// Kept from one pair of scenes to the next, as the runtime keeps it (the next pair's `a` is this pair's `b`, moved: the
// same vector), the pairing works out only the new scene: the same results as working out each pair afresh. A Pairs
// that missed a scene works it all out again.
void test_pairs_carried() {
    std::vector<std::vector<Entry>> scenes = {scene(0, {{1, 0x1000}, {1, 0x3000}, {2, 0x1000}}),
                                              scene(0x800, {{1, 0x3100}, {3, 0x2000}, {2, 0x1800}, {1, 0x1100}}),
                                              scene(0x1000, {{3, 0x2100}, {1, 0x1200}, {2, 0x2000}}),
                                              scene(0x1400, {{1, 0x1300}, {3, 0x2200}})};
    ntr::gx::Pairs pairs;
    std::vector<Entry> prev = std::move(scenes[0]);
    for (size_t k = 1; k < scenes.size(); k++) {
        std::vector<Entry> next = std::move(scenes[k]);
        const auto before = pairs.sb;
        for (int num = 1; num < 3; num++) {
            auto plain = next, cached = next;
            const auto r1 = ntr::gx::blend(prev, next, plain, num, 3);
            const auto r2 = ntr::gx::blend(prev, next, cached, num, 3, &pairs);
            CHECK(same_entries(plain, cached));
            CHECK(r1.blended == r2.blended && r1.reordered == r2.reordered && r1.unmatched == r2.unmatched);
        }
        CHECK(k == 1 || pairs.sa == before);  // (prev's own, from the pair before)
        prev = std::move(next);
    }
    // Another pair (whose `a` was not the last `b`): worked out again, the same as afresh.
    const auto a = scene(0, {{2, 0x1000}}), b = scene(0x400, {{2, 0x1400}});
    auto plain = b, cached = b;
    ntr::gx::blend(a, b, plain, 1, 2);
    ntr::gx::blend(a, b, cached, 1, 2, &pairs);
    CHECK(same_entries(plain, cached));
}

// Phantom Hourglass's sea with its camera turning (two scenes dumped from the game): the ship, close to the camera and
// far from the world's origin, stays where the exact blend puts it, to a small part of a DS pixel. (Blending each
// element with its own rounding moved it by up to 0.75 pixels.)
void test_turning_camera_far_from_origin() {
    const uint32_t ca[12] = {0xfffffafb, 0x000000f4, 0x00000f2a, 0, 0x00000ff8, 0xfffffeff, 0xfffff0cf, 0xffffffaf, 0xfffffafd,
                             0x0005667b, 0xffffe0d8, 0xfffe57bc};
    const uint32_t cb[12] = {0xfffffa73, 0x00000109, 0x00000ef8, 0, 0x00000ff6, 0xfffffee5, 0xfffff0fe, 0xffffff9e, 0xfffffa77,
                             0x00057395, 0xffffe1a5, 0xfffe896f};
    const auto matrix = [](const uint32_t* c, bool four) {
        std::vector<Entry> e = {{0x10, 2}};
        for (int p = 0; p < 12; p++) {
            e.push_back({uint8_t(four ? 0x16 : 0x17), c[p]});
            if (four && p % 3 == 2) e.push_back({0x16, p == 11 ? 0x1000u : 0u});
        }
        return e;
    };
    const double ship[3][3] = {{51.115, -0.156, 74.024}, {50.809, 0.080, 73.968}, {48.0, 0.5, 70.0}};  // (the last: 5 units ahead)
    const auto shown = [](const double* m, const double* w, double* at) {  // as the game projects it, in DS pixels
        double v[3];
        for (int k = 0; k < 3; k++) v[k] = w[0] * m[k] + w[1] * m[3 + k] + w[2] * m[6 + k] + m[9 + k];
        at[0] = 128 + 128 * (0x1284 / 4096.0) * v[0] / -v[2];
        at[1] = 96 - 96 * (0x18af / 4096.0) * v[1] / -v[2];
    };
    for (const bool four : {false, true})
        for (const auto& [num, den] : {std::pair{1, 2}, std::pair{1, 3}, std::pair{2, 3}, std::pair{1, 4}, std::pair{3, 4}}) {
            const std::vector<Entry> a = matrix(ca, four), b = matrix(cb, four);
            std::vector<Entry> out = b;
            const auto r = ntr::gx::blend(a, b, out, num, den);
            CHECK(r.blended > 0 && r.snapped == 0 && !r.cut);
            double got[12], exact[12];
            for (int p = 0; p < 12; p++) {
                const size_t i = 1 + size_t(four ? p / 3 * 4 + p % 3 : p);
                got[p] = int32_t(out[i].param) / 4096.0;
                exact[p] = (int32_t(ca[p]) + (double(int32_t(cb[p])) - int32_t(ca[p])) * num / den) / 4096.0;
                if (p < 9) CHECK(std::abs(got[p] - exact[p]) <= 0.51 / 4096);  // (the turn itself element by element)
            }
            if (four)
                for (const size_t w : {size_t(4), size_t(8), size_t(12), size_t(16)}) CHECK(out[w].param == b[w].param);
            for (const auto& s : ship) {
                double x[2], y[2];
                shown(got, s, x);
                shown(exact, s, y);
                CHECK(std::abs(x[0] - y[0]) < 0.08 && std::abs(x[1] - y[1]) < 0.08);
            }
        }
}

void test_identical_scenes() {
    const auto a = scene(0x1000, {{1, 0x1000}});
    auto out = a;
    const auto r = ntr::gx::blend(a, a, out, 1, 2);
    CHECK(r.blended == 0);  // nothing to interpolate
    CHECK(!r.cut);
}

}  // namespace

int main() {
    test_param_counts();
    test_same_opcodes_blend();
    test_blend_fraction();
    test_camera_cut();
    test_teleport();
    test_chunk_alignment();
    test_chunk_alignment_sprites();
    test_rotation_slerp();
    test_rotation_with_scale();
    test_rotation_snap();
    test_degenerate_falls_back();
    test_camera_stays_element_wise();
    test_turning_camera_far_from_origin();
    test_identical_scenes();
    test_twins_by_position();
    test_twins_aligned();
    test_twins_swapped();
    test_twins_ambiguous();
    test_animated_texture();
    test_camera_with_new_first_object();
    test_camera_unaligned_run();
    test_camera_reload_follows_camera();
    test_twins_after_camera_reload();
    test_vertex_encoding_changes();
    test_texture_scroll();
    test_texture_wrap();
    test_texture_wrap_mirrored();
    test_texture_no_repeat();
    test_view_space_billboards();
    test_view_space_particles();
    test_rays_of_one_effect();
    test_newborn_particle_follows_camera();
    test_newborn_objects_turn_with_camera();
    test_particle_tail();
    test_shadow_run();
    test_slot_reuse();
    test_reordered_count();
    test_texture_jumps_snap();
    test_texture_clamped_scroll();
    test_far_lone_twins();
    test_camera_chunk_unpaired();
    test_actor_parts_follow_their_model();
    test_actor_parts_of_other_models();
    test_tail_of_another_object();
    test_pairs_cache();
    test_pairs_carried();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("all tests passed");
    return 0;
}
