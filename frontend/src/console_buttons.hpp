// Where the console's buttons are (console_shader.hpp draws them), for the Controls page: in DS pixels, as layout.hpp's
// console::kModels, each model's in ntr::Key's order. (Written by bench/consola/botones_hpp.py from what is drawn.)
#pragma once

#include "layout.hpp"

namespace ph::console {

// One button's box on a console model, in the same DS-pixel frame as kModels (centre and half extents).
struct Button {
    float x, y;    // its centre
    float hw, hh;  // half its size
};
constexpr int kButtonCount = 12;
// kButtons[model][key]: model as in kModels, key as in ntr::Key (A B Select Start Right Left Up Down R L X Y).
constexpr Button kButtons[kModelCount][kButtonCount] = {
    // the DS: A B Select Start, Right Left Up Down, R L X Y
    {{591, 413, 14.2f, 14.2f}, {557, 447, 14.2f, 14.2f}, {530, 326, 18, 6.4f}, {576, 326, 18, 6.4f},
     {98.9f, 410, 14.1f, 13.8f}, {43.1f, 410, 14.1f, 13.8f}, {71, 382.1f, 13.8f, 14.1f}, {71, 437.9f, 13.8f, 14.1f},
     {571, 267.4f, 31, 5.2f}, {49, 267.4f, 31, 5.2f}, {557, 379, 14.2f, 14.2f}, {523, 413, 14.2f, 14.2f}},
    // DS Lite: A B Select Start, Right Left Up Down, R L X Y
    {{521, 351, 15.4f, 15.4f}, {488.5f, 383.5f, 15.4f, 15.4f}, {449, 490, 6.7f, 6.7f}, {449, 457, 6.7f, 6.7f},
     {88.8f, 365, 12.3f, 13}, {38.2f, 365, 12.3f, 13}, {63.5f, 339.7f, 13, 12.3f}, {63.5f, 390.3f, 13, 12.3f},
     {536.5f, 264, 17.5f, 5.6f}, {17.5f, 264, 17.5f, 5.6f}, {488.5f, 318.5f, 15.4f, 15.4f}, {456, 351, 15.4f, 15.4f}},
    // DSi: A B Select Start, Right Left Up Down, R L X Y
    {{497, 342, 12.6f, 12.6f}, {467, 372, 12.6f, 12.6f}, {433, 477, 6.3f, 6.3f}, {433, 447, 6.3f, 6.3f},
     {88.7f, 357, 11.3f, 11.4f}, {43.3f, 357, 11.3f, 11.4f}, {66, 334.3f, 11.4f, 11.3f}, {66, 379.7f, 11.4f, 11.3f},
     {495, 270.8f, 29, 5}, {37, 270.8f, 29, 5}, {467, 312, 12.6f, 12.6f}, {437, 342, 12.6f, 12.6f}},
    // DSi XL: A B Select Start, Right Left Up Down, R L X Y
    {{453, 327, 10.3f, 10.3f}, {429.5f, 350.5f, 10.3f, 10.3f}, {402, 455, 5.6f, 5.6f}, {402, 430, 5.6f, 5.6f},
     {71.8f, 330, 9.2f, 9.6f}, {34.2f, 330, 9.2f, 9.6f}, {53, 311.2f, 9.6f, 9.2f}, {53, 348.8f, 9.6f, 9.2f},
     {455, 258.8f, 21, 5}, {29, 258.8f, 21, 5}, {429.5f, 303.5f, 10.3f, 10.3f}, {406, 327, 10.3f, 10.3f}}};

}  // namespace ph::console
