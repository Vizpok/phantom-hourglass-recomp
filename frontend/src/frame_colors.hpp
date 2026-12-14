// The frame's colours, a choice in the settings: the console drawn round the screens is of that finish (the shader's
// uFinish, in this order: console_shader.hpp), and the simple frame's lines follow it.
// Data plus frame_color(); no dependencies (tests/test_menu.cpp).
#pragma once

#include <cstdint>
#include <string>

namespace ph {

// One finish: its key, its name in the menu in English and in Spanish, and its colours (0xAARRGGBB).
struct FrameColor {
    const char* id;  // in settings.ini
    const char *en, *es;
    uint32_t swatch;       // the menu's sample
    uint32_t light, deep;  // the simple frame's outer and inner lines
};
constexpr FrameColor kFrameColors[] = {
    {"gold", "Gold", "Dorado", 0xFFCDBB86, 0xFFD6B468, 0xFF96783C},
    {"black", "Black", "Negro", 0xFF2B2C31, 0xFF9AA2B4, 0xFF5A6274},
    {"white", "White", "Blanco", 0xFFEDEEF0, 0xFFE6ECF4, 0xFF98A4B8},
    {"silver", "Silver", "Plata", 0xFFB4B8BE, 0xFFBCC8D8, 0xFF74829A},
    {"red", "Red", "Rojo", 0xFF9E2B33, 0xFFD2605A, 0xFF8C3236},
    {"blue", "Blue", "Azul", 0xFF2148B4, 0xFF6C96EC, 0xFF3A5CAC},
    {"ice", "Ice blue", "Celeste", 0xFF9CD2DC, 0xFF86CEDA, 0xFF4A8C9E},
    {"pink", "Pink", "Rosa", 0xFFEBA9BE, 0xFFEAA2BA, 0xFFA4607C},
    {"green", "Green", "Verde", 0xFF8FC04A, 0xFFA2CC66, 0xFF64883A},
};
constexpr int kFrameColorCount = int(sizeof kFrameColors / sizeof kFrameColors[0]);

// The index in kFrameColors of the finish keyed `id` (settings.ini, the command line); 0 (gold) if there is none.
inline int frame_color(const std::string& id) {
    for (int i = 0; i < kFrameColorCount; i++)
        if (id == kFrameColors[i].id) return i;
    return 0;
}

}  // namespace ph
