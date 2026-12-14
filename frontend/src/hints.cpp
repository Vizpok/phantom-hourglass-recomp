// The hints' drawing (hints.hpp): the pause plaque and the fairy's balloon, built from the game's own pictures (rom_sprites.hpp)
// when they were read, else from plain fills. Letters are the ROM font's (GlPresenter::rom_text), keys are the Controls
// page's caps (controls_page.hpp: cap_width, draw_cap). `n` throughout: one of the game's pixels, in screen pixels.
#include "hints.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "controls_page.hpp"
#include "gl_present.hpp"

namespace ph {
namespace {

constexpr float kMiddle = 8.0f;  // the middle of the letters' capitals, font pixels
constexpr float kGap = 3.0f;                   // round a key

// `argb` with its alpha times `alpha` (0..1).
uint32_t faded(uint32_t argb, float alpha) {
    return uint32_t(std::lround(float(argb >> 24) * std::clamp(alpha, 0.0f, 1.0f))) << 24 | (argb & 0xFFFFFFu);
}

// How wide one part is, in screen pixels: its words, or its key with kGap at each side.
float part_width(const GlPresenter& gl, const HintPart& p, float n) {
    return p.cap ? cap_width(gl, n, p.text) + 2 * kGap * n : gl.rom_text_width(n, p.text);
}

}  // namespace

float hint_width(const GlPresenter& gl, const HintLine& line, float n) {
    float w = 0;
    for (const HintPart& p : line) w += part_width(gl, p, n);
    return w;
}

// Stretched to the line: the button's left end, its blank column (x 20) repeated, its right end; then the fill, then the line.
void draw_plaque(GlPresenter& gl, const SpriteRect& button, float cx, float cy, float n, const HintLine& line, float filled) {
    constexpr int kEnd = 16, kClear = 20, kWide = 160, kHigh = 48;  // (its ends; a column without a word: 16 to 23)
    const float inner = std::ceil(hint_width(gl, line, n) / n) + 8, w = (inner + 2 * kEnd) * n, h = kHigh * n;
    const float x = std::round(cx - w / 2), y = std::round(cy - h / 2);
    if (button.w == kWide && button.h == kHigh) {
        gl.sprite({button.x, button.y, kEnd, kHigh}, {x, y, kEnd * n, h}, false, 0);
        gl.sprite({button.x + kClear, button.y, 1, kHigh}, {x + kEnd * n, y, inner * n, h}, false, 0);
        gl.sprite({button.x + kWide - kEnd, button.y, kEnd, kHigh}, {x + w - kEnd * n, y, kEnd * n, h}, false, 0);
    } else {  // (without the game's)
        gl.fill({x, y + 4 * n, w, 36 * n}, 0xFF6A4A18);
        gl.fill({x + n, y + 5 * n, w - 2 * n, 34 * n}, 0xFFB4A44A);
    }
    if (filled > 0) gl.fill({x + 14 * n, y + 10 * n, std::round((w - 28 * n) * std::min(1.0f, filled)), 25 * n}, 0x90FFF2A0);
    // Its letters are the buttons': bright, outlined.
    float at = std::round(x + (kEnd + 4) * n);
    const float middle = y + 22.5f * n, top = std::round(middle - kMiddle * n);
    for (const HintPart& p : line) {
        if (p.cap) {
            draw_cap(gl, at + kGap * n, middle, n, p.text, p.key, false);
        } else {
            for (const float dx : {-1.0f, 0.0f, 1.0f})
                for (const float dy : {-1.0f, 0.0f, 1.0f})
                    if (dx != 0 || dy != 0) gl.rom_text(at + dx * n, top + dy * n, n, p.text, 0xFF432A10);
            gl.rom_text(at, top, n, p.text, 0xFFCCDE10);
        }
        at += part_width(gl, p, n);
    }
}

// Drawn row by row (27 DS pixels high), the line typed out to `letters`, and the fairy bobbing at its left (`seconds`).
void draw_balloon(GlPresenter& gl, const SpriteRect& fairy, float cx, float bottom, float n, const HintLine& line, int letters, float there, bool lit,
                  float seconds) {
    if (there <= 0) return;
    // The dialogue's balloon: its corners as the game draws them, a grey edge, a light one, and white one sees through.
    static constexpr int kCorner[] = {9, 7, 5, 4, 3, 2, 2, 1, 1, 0};
    constexpr int kHigh = 27, kSide = 13;
    const int wide = int(std::ceil(hint_width(gl, line, n) / n)) + 2 * kSide;
    const float x = std::round(cx - float(wide) * n / 2), y = std::round(bottom - float(kHigh) * n + (1.0f - there) * 8.0f * n);
    const auto in = [](int row) {
        const int k = std::min(row, kHigh - 1 - row);
        return k < 0 ? 1000 : k < int(std::size(kCorner)) ? kCorner[k] : 0;
    };
    const auto edge = [&](int row) { return row <= 0 || row >= kHigh - 1 ? wide : std::max({in(row) + 1, in(row - 1), in(row + 1)}); };
    const auto light = [&](int row) { return row <= 1 || row >= kHigh - 2 ? wide : std::max({edge(row) + 1, edge(row - 1), edge(row + 1)}); };
    for (int row = 0; row < kHigh; row++) {
        const int a = in(row), b = std::min(edge(row), wide / 2), c = std::min(light(row), wide / 2);
        const auto run = [&](int from, int to, uint32_t argb) {
            if (to > from) gl.fill({x + float(from) * n, y + float(row) * n, float(to - from) * n, n}, faded(argb, there));
        };
        run(a, b, 0xE4B0B0B0), run(wide - b, wide - a, 0xE4B0B0B0);
        run(b, c, 0xDCDCE0DC), run(wide - c, wide - b, 0xDCDCE0DC);
        run(c, wide - c, 0xDCF8FAF6);
    }
    float at = x + float(kSide) * n;
    const float middle = y + 13.0f * n, top = std::round(middle - kMiddle * n);
    for (const HintPart& p : line) {
        if (letters <= 0) break;
        if (p.cap) {
            if (there > 0.6f) draw_cap(gl, at + kGap * n, middle, n, p.text, p.key, lit);
            letters -= 3;  // (a key takes a moment too)
        } else {
            const std::string shown = p.text.substr(0, size_t(std::min<int>(letters, int(p.text.size()))));
            gl.rom_text(std::round(at), top, n, shown, faded(0xFF181818, there));
            letters -= int(p.text.size());
        }
        at += part_width(gl, p, n);
    }
    if (fairy.w > 0) {  // (hers are the words)
        const float fw = float(fairy.w) * n, fh = float(fairy.h) * n;
        const float fx = x - 2.0f * n, fy = y + 1.0f * n + std::round(std::sin(seconds * 3.4f) * 2.0f) * n;
        gl.soft_shadow({fx - fw * 0.15f, fy - fh * 0.15f, fw * 0.3f, fh * 0.3f}, fw * 0.7f, faded(0x608CD8FF, there));
        gl.sprite(fairy, {std::round(fx - fw / 2), std::round(fy - fh / 2), fw, fh}, false, 0, there);
    }
}

}  // namespace ph
