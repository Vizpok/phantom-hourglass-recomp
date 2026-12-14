// What the port says over the game, in the game's own ways: a line on the bronze plaque of its pause (its button's, without
// its word), and one in its dialogue's balloon, with the fairy beside it. A line is words and keys.
// Drawn with GlPresenter (gl_present.hpp) from the ROM's pictures (rom_sprites.hpp); keys look as on the Controls page.
// Implementation: hints.cpp.
#pragma once

#include <string>
#include <vector>

#include "controls.hpp"
#include "rom_sprites.hpp"

namespace ph {

class GlPresenter;

// A piece of a hint's line: words, or a key's cap (cap true).
struct HintPart {
    std::string text;  // words (Latin-1, as tr() gives), or what is written on a key
    bool cap = false;
    Binding key;       // whose cap it is (for its looks)
};
using HintLine = std::vector<HintPart>;

// `n`: a pixel of theirs. How wide a line is.
float hint_width(const GlPresenter& gl, const HintLine& line, float n);

// The pause's button as it is in the game's menu (160 x 48): its ends, and a column of it without a word.
// In the middle of (cx, cy); `filled` (0..1) of it lit, from its left: a button being held.
void draw_plaque(GlPresenter& gl, const SpriteRect& button, float cx, float cy, float n, const HintLine& line, float filled);

// The balloon, its bottom's middle at (cx, bottom). `letters` of it are there; `there` 0..1: it comes and goes; its keys lit:
// done. `fairy`: the fairy's picture.
void draw_balloon(GlPresenter& gl, const SpriteRect& fairy, float cx, float bottom, float n, const HintLine& line, int letters, float there, bool lit,
                  float seconds);

}  // namespace ph
