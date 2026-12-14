// The menu's and the notices' language: English, or (Latin American) Spanish when the game's language is Spanish.
// set_ui_spanish() / ui_spanish() hold the choice; tr() picks the text. Header only, standard library only (menu.hpp,
// achievements.cpp; tests/test_achievements.cpp).
#pragma once

#include <atomic>
#include <string>

namespace ph {

// Whether tr() answers in Spanish: set by main.cpp from the game's language, at start and when the setting changes.
inline std::atomic<bool> g_ui_spanish{false};
inline void set_ui_spanish(bool on) { g_ui_spanish = on; }
inline bool ui_spanish() { return g_ui_spanish; }

// `en`, or `es` (UTF-8 in the source) as Latin-1, the menu font's encoding (one byte a letter, so widths count right).
inline std::string tr(const char* en, const char* es) {
    if (!g_ui_spanish) return en;
    std::string out;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(es); *p; p++) {
        if (*p < 0x80) out += char(*p);
        else if ((*p == 0xC2 || *p == 0xC3) && (p[1] & 0xC0) == 0x80) out += char(((*p & 0x1F) << 6) | (p[1] & 0x3F)), p++;
        else out += '?';  // (beyond Latin-1: the menu font has no such letter)
    }
    return out;
}

}  // namespace ph
