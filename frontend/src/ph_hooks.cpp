// Phantom Hourglass's hooks (frontend/config/<code>/hooks.txt): the NitroSDK routines the runtime replaces.
#include "ph_hooks.hpp"
#include "ph_text.hpp"

extern "C" int ph_find_exit(NtrCpu* c);  // ph_temple.cpp

#include <atomic>
#include <cstdint>
#include <cstring>

#include "ntr/nitro.h"
#include "ntr/recomp.h"

namespace {
// AZEE (USA) and AZEP (Europe). The decomp (zeldaret/ph) leaves these unnamed; each was matched by its instructions.
struct Addresses {
    uint32_t os_irq_table;                  // OS_IRQTable (DTCM): the literal OS_IrqHandler loads
    uint32_t os_irq_handler_thread_switch;  // OS_IrqHandler_ThreadSwitch (ITCM): the LR OS_IrqHandler sets
};
constexpr Addresses kUsa = {0x027E0014, 0x01FFA4E4};
constexpr Addresses kEur = {0x027E0014, 0x01FFA4E4};
const Addresses* A = &kUsa;
}  // namespace

// Main 0x02005BFC: G3i_PerspectiveW_ (r0, r1 = sin and cos of half the field of view, r2 = the aspect ratio, 4.12).
// The game always passes the DS's 4:3 (0x1555), and gets it: widescreen tells the geometry engine
// (third_party/CMakeLists.txt patch) that this scene is wide, and that shows more at the sides. (With a wide projection
// the game took touches for places a third nearer the middle: it works out where actors are with the same matrices.)
// A scene of orthographic geometry only (ffcc_wide_block) stays 4:3.
extern "C" int ffcc_wide_scene;
extern "C" int ffcc_wide_block;
namespace {
std::atomic<uint32_t> g_aspect{0x1555};
// An aspect ratio widescreen put in a camera (this run's setting, or a save state's). The game's is always 4:3.
bool wide_aspect(uint32_t a) { return a > 0x1555 && a < 0x4000; }
}  // namespace
extern "C" void ph_perspective_aspect(NtrCpu* c) {
    const uint32_t aspect = g_aspect.load(std::memory_order_relaxed);
    if (wide_aspect(c->r[2])) c->r[2] = 0x1555;  // (a camera's own, between ph_camera_planes and ph_camera_test)
    if (c->r[2] == 0x1555 && aspect != 0x1555 && ffcc_wide_block == 0) ffcc_wide_scene = 8;
}

// Overlay 0 0x02087070 (Europe 0x020870D0): the camera builds the four side planes of its view (at this + 0x10C) from
// its field of view (this + 4) and aspect ratio (this + 8, the DS's 4:3), and tests every actor's bounding sphere
// against them (0x02088014, Europe 0x02088074): NPCs, grass, signs outside the 4:3 view are not drawn. Widescreen gives
// the camera the wide aspect while it builds its planes, so they take in the whole wide picture; the first test after
// that gives it back its 4:3 (whatever else the game works out with it is the DS's, and so are its save states).
extern "C" void ph_camera_planes(NtrCpu* c) {
    const uint32_t aspect = g_aspect.load(std::memory_order_relaxed);
    const uint32_t field = c->r[0] + 8u;
    const uint32_t cur = ntr_rd32(c, field);
    if ((cur == 0x1555u || wide_aspect(cur)) && cur != aspect) ntr_wr32(c, field, aspect);
}
extern "C" void ph_camera_test(NtrCpu* c) {
    const uint32_t field = c->r[0] + 8u;
    if (wide_aspect(ntr_rd32(c, field))) ntr_wr32(c, field, 0x1555u);
}

// ITCM 0x01FFA48C: OS_IrqHandler.
extern "C" void ph_os_irq_handler(NtrCpu* c) { ntr::nitro::irq_handler(c, A->os_irq_table, A->os_irq_handler_thread_switch); }

namespace ph {

bool select_release(const std::string& game_code) {
    if (game_code == "AZEE") {
        A = &kUsa;
        set_text_release(false);
        return true;
    }
    if (game_code == "AZEP") {
        A = &kEur;
        set_text_release(true);
        return true;
    }
    return false;
}

void* find_hook(const char* name) {
    static const struct {
        const char* name;
        void* fn;
    } kHooks[] = {
        {"ph_os_irq_handler", reinterpret_cast<void*>(&ph_os_irq_handler)},
        {"ph_perspective_aspect", reinterpret_cast<void*>(&ph_perspective_aspect)},
        {"ph_camera_planes", reinterpret_cast<void*>(&ph_camera_planes)},
        {"ph_camera_test", reinterpret_cast<void*>(&ph_camera_test)},
        {"ntr_nitro_save_context", reinterpret_cast<void*>(&ntr_nitro_save_context)},
        {"ntr_nitro_load_context", reinterpret_cast<void*>(&ntr_nitro_load_context)},
        {"ntr_nitro_init_context", reinterpret_cast<void*>(&ntr_nitro_init_context)},
        {"ph_text_obj_init", reinterpret_cast<void*>(&ph_text_obj_init)},
        {"ph_text_obj_deinit", reinterpret_cast<void*>(&ph_text_obj_deinit)},
        {"ph_text_clear", reinterpret_cast<void*>(&ph_text_clear)},
        {"ph_text_clear_area", reinterpret_cast<void*>(&ph_text_clear_area)},
        {"ph_text_draw_char", reinterpret_cast<void*>(&ph_text_draw_char)},
        {"ph_find_exit", reinterpret_cast<void*>(&ph_find_exit)},
        {"ph_text_obj_draw", reinterpret_cast<void*>(&ph_text_obj_draw)},
        {"ph_text_oam_flush", reinterpret_cast<void*>(&ph_text_oam_flush)},
    };
    for (const auto& h : kHooks)
        if (std::strcmp(h.name, name) == 0) return h.fn;
    return nullptr;
}

void set_wide_extra(int extra) {
    g_aspect = extra > 0 ? uint32_t(((256 + 2 * extra) * 4096 + 96) / 192) : 0x1555u;
}

}  // namespace ph
