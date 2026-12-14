// The Legend of Zelda: Phantom Hourglass -- native recomp, the program (PC and Android).
//
// One window showing one DS screen at a time (the touch screen by default), scaled to fit at the DS's aspect ratio
// (black bars, never cropped). The mouse or a finger is the stylus. Microphone: hold M (or click the right stick) for
// generated noise, or N / BLOW for the bundled blow sample. Lid: hold C to close the DS. Esc pauses (the pause menu), F1
// opens the settings (PC; paused too); the Android app has its own menu (PhMenu). Those and the DS's buttons are keys by
// default: the menu's Controls page changes them (controls.hpp; controls.ini). During play the mouse is kept on the touch
// screen, as the DS's frame keeps the stylus (stylus.hpp; the menu frees it).
// Save states: 12 slots in <data>/states (slot-NN.state, .png both screens when taken, .txt when); F5 saves to the slot
// chosen in the menu, F8 loads it. The cartridge save (the game's own saving) is never touched by them.
// Continue: quitting (and on the phone, going to the background) first writes a "resume" state (resume.state, .png,
// .txt in the same folder); --continue, the PC menu's Continue or F9 loads it. When the game saves itself later in a
// session the resume state is older than the save, so it is deleted (and written again at the next quit).
//
// The game runs on a thread of its own, which also draws, with OpenGL (gl_present.cpp; OpenGL ES on the phone): the
// runtime's GPU renderer (2x-8x) needs the context current on the thread that runs the game. The main thread handles
// the window, input, the menu's input and the save file. A phone without OpenGL ES 3.0 falls back to SDL's renderer
// on the main thread (software renderer only).
//
//   PhantomHourglass.exe <rom.nds> [--save-file F] [--data-dir D] [--input-script S] [--exit-after-frames N]
//                        [--fullscreen] [--unpaced] [--module M] [--read-only-save] [--renderer software|gpu|compute]
//                        [--scale 2|4|6|8] [--frame none|simple|ds|mixed] [--ds-model ds|lite|dsi|xl] [--frame-color C] [--continue] [--wide] [--wide21] [--textures pixels|smooth|sharp]
//                        [--fixes 0-3] [--language auto|en|fr|de|it|es] [--clock real|0-23] [--hd-text]
//                        [--gx-probe] [--gx-dump-at-frame N] [--hidden]  (unattended tests)
#include <SDL3/SDL.h>
#ifdef __ANDROID__
#include <SDL3/SDL_main.h>  // (SDL's Android activity calls SDL_main in libmain.so)
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "achievements.hpp"
#include "auto_settle.hpp"
#include "cameras.hpp"
#include "crane.hpp"
#include "fishing.hpp"
#include "cursor_hide.hpp"
#include "autosave.hpp"
#include "controls.hpp"
#include "file_write.hpp"
#include "game_module.hpp"
#include "layout.hpp"
#include "ntr/rom.hpp"
#include "ntr/runtime.hpp"
#include "pad_input.hpp"
#include "direct_touch.hpp"
#include "ph_direct.hpp"
#include "hints.hpp"
#include "start_hold.hpp"
#include "tutorial.hpp"
#include "ph_stick.hpp"
#include "perf_hint.hpp"
#include "sand_glass.hpp"
#include "sound_fade.hpp"
#include "stylus.hpp"
#include "touch_turns.hpp"
#ifdef PH_PC_CLANG
#include "pc_optimizer.hpp"
#endif
// The PC data folder's name (%APPDATA%\PH-Recomp\<name>): test builds get their own (-DPH_DATA_NAME=...).
#ifndef PH_DATA_NAME
#define PH_DATA_NAME "PhantomHourglass"
#endif
#include "ph_hooks.hpp"
#include "ph_temple.hpp"
#include "ph_text.hpp"
#include "png.hpp"
#include "frame_colors.hpp"
#include "game_pause.hpp"
#include "gl_present.hpp"
#include "menu.hpp"
#ifndef __ANDROID__
#ifdef PH_PC_SETUP
#include <thread>

#include "embedded_toolchain.hpp"
#include "game_builder.hpp"
#ifdef _WIN32
namespace ph { std::string win_pick_rom(std::string& error); std::string win_exe_path(); }  // win_pick.cpp
#endif
#endif
#endif

namespace fs = std::filesystem;
using ph::Layout;

namespace ph::pad {
std::atomic<uint32_t> held{0};
std::atomic<bool> blow{false};
std::atomic<bool> blow_sample{false};
std::atomic<bool> lid{false};
std::atomic<int> show{-1};
std::atomic<int> smooth{-1};
std::atomic<bool> fps{false};
std::atomic<int> fps_corner{1};
std::atomic<int> stretch{-1};
std::atomic<int> game_fps10{0};
std::atomic<int> state_save{0};
std::atomic<int> state_load{0};
std::atomic<int> video{-1};
std::atomic<bool> gpu_failed{false};
std::atomic<bool> resume_request{false};
std::atomic<int> stick_x{0}, stick_y{0};
std::atomic<int> stick_mode{-1};
std::atomic<int> textures{-1};
std::atomic<int> fixes{-1};
std::atomic<int> compute{-1};
std::atomic<bool> compute_failed{false};
std::atomic<bool> resume_done{false};
std::atomic<int> wide_mode{-1};
std::atomic<int> hd_text{-1};
std::atomic<int> map_x{0}, map_y{0}, map_w{0}, map_h{0};
std::atomic<bool> map_hidden{false};
std::atomic<int> map_dy{0};
std::atomic<ph::Achievements*> achievements{nullptr};
}  // namespace ph::pad

namespace {

#ifdef PH_BUILD_LABEL
constexpr char kTitle[] = "The Legend of Zelda: Phantom Hourglass - " PH_BUILD_LABEL;
#else
constexpr char kTitle[] = "The Legend of Zelda: Phantom Hourglass";
#endif
constexpr int kW = 256, kH = 192;
constexpr double kFrameSeconds = 560190.0 / 33513982.0;  // one DS frame (59.8261 Hz)
constexpr int kScales[] = {2, 4, 6, 8};
constexpr int kSlots = 12;  // save state slots
constexpr int kWideExtra = 43;  // widescreen (a test): 256 + 2 x 43 = 342 pixels across 192, about 16:9
constexpr int kUltraWideExtra = 96;  // 256 + 2 x 96 = 448 pixels across 192, 21:9
constexpr int kResumeSlot = 99;  // the state written at quit, for Continue (resume.*)
constexpr int kAutoSlot = 200;   // the autosaves: 201 the newest (auto-1.*) ...; 200 one being written (auto-0.*)
constexpr uint64_t kResumeStaleFrames = 1800;  // a cartridge save after this much play makes the resume state old

// ---- save state slots: <dir>/slot-NN.state, .png (both screens, 256 x 384) and .txt (when, "MM-DD HH:MM") ----------
// (auto-N.* what the program saved by itself, the newest first)
fs::path slot_file(const fs::path& dir, int slot, const char* ext) {
    char name[32];
    if (slot == kResumeSlot) std::snprintf(name, sizeof name, "resume.%s", ext);
    else if (slot >= kAutoSlot) std::snprintf(name, sizeof name, "auto-%d.%s", slot - kAutoSlot, ext);
    else std::snprintf(name, sizeof name, "slot-%02d.%s", slot, ext);
    return dir / name;
}

// When a slot's state was written ("" = there is none).
std::string slot_time(const fs::path& dir, int slot) {
    std::error_code ec;
    if (!fs::exists(slot_file(dir, slot, "state"), ec)) return {};
    std::ifstream f(slot_file(dir, slot, "txt"));
    std::string t;
    if (!std::getline(f, t) || t.empty()) t = "saved";
    return t;
}
std::string resume_time(const fs::path& dir) { return slot_time(dir, kResumeSlot); }

// When each slot was saved ("" = empty).
[[maybe_unused]] std::array<std::string, kSlots> slot_times(const fs::path& dir) {  // (the PC menu)
    std::array<std::string, kSlots> t;
    for (int i = 0; i < kSlots; i++) t[size_t(i)] = slot_time(dir, i + 1);
    return t;
}
[[maybe_unused]] std::array<std::string, ph::kAutoSlots> auto_times(const fs::path& dir) {
    std::array<std::string, ph::kAutoSlots> t;
    for (int i = 0; i < ph::kAutoSlots; i++) t[size_t(i)] = slot_time(dir, kAutoSlot + 1 + i);
    return t;
}

// Now, as a slot's .txt has it.
std::string now_text() {
    const std::time_t now = std::time(nullptr);
    char when[32] = "saved";
    if (const std::tm* t = std::localtime(&now)) std::strftime(when, sizeof when, "%m-%d %H:%M", t);
    return when;
}

// An autosave's files: written whole beside the others, which then move one place, the oldest away.
bool write_autosave(const fs::path& dir, const std::vector<uint8_t>& state, const std::vector<uint32_t>& picture, const std::string& when) {
    if (!ph::write_file_atomic(slot_file(dir, kAutoSlot, "state"), state)) return false;
    std::error_code ec;
    fs::remove(slot_file(dir, kAutoSlot, "png"), ec);
    if (!picture.empty()) ph::write_png(slot_file(dir, kAutoSlot, "png").string(), picture.data(), kW, kH * 2);
    std::ofstream(slot_file(dir, kAutoSlot, "txt"), std::ios::trunc) << when << "\n";
    for (int i = kAutoSlot + ph::kAutoSlots - 1; i >= kAutoSlot; i--)
        for (const char* ext : {"state", "png", "txt"}) {
            fs::remove(slot_file(dir, i + 1, ext), ec);
            fs::rename(slot_file(dir, i, ext), slot_file(dir, i + 1, ext), ec);
        }
    return true;
}

std::vector<uint8_t> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

using ph::write_file_atomic;

// ---- firmware language (DS UserData.Settings bits 0..2): -1 auto (system locale, else English) ---------------------
constexpr int kLangAuto = -1;
constexpr int kLangJa = 0, kLangEn = 1, kLangFr = 2, kLangDe = 3, kLangIt = 4, kLangEs = 5;

// Parses "auto", ISO-639 codes ("en", "fr", "es", "ja", "de", "it"), full names or DS codes 0-5; returns -2 if unknown.
int parse_language(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) start++;
    s.erase(0, start);
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (s == "auto") return kLangAuto;
    if (s == "ja" || s == "jp" || s == "japanese" || s == "0") return kLangJa;
    if (s == "en" || s == "english" || s == "1") return kLangEn;
    if (s == "fr" || s == "french" || s == "2") return kLangFr;
    if (s == "de" || s == "german" || s == "3") return kLangDe;
    if (s == "it" || s == "italian" || s == "4") return kLangIt;
    if (s == "es" || s == "spanish" || s == "5") return kLangEs;
    return -2;
}

const char* language_name(int lang) {
    switch (lang) {
        case kLangAuto: return "auto";
        case kLangJa: return "ja";
        case kLangEn: return "en";
        case kLangFr: return "fr";
        case kLangDe: return "de";
        case kLangIt: return "it";
        case kLangEs: return "es";
        default: return "en";
    }
}

uint8_t resolve_language(int lang, bool europe) {
    if (lang >= 0 && lang <= 5) return uint8_t(lang);
    int count = 0;
    if (SDL_Locale** locales = SDL_GetPreferredLocales(&count)) {
        int picked = -1;
        for (int i = 0; i < count && locales[i] && picked < 0; i++) {
            if (!locales[i]->language) continue;
            const int code = parse_language(locales[i]->language);
            // Pick the first preferred locale carried by this release: AZEE (USA) has EN/FR/ES; AZEP (Europe) adds DE/IT.
            if (code == kLangEn || code == kLangFr || code == kLangEs || (europe && (code == kLangDe || code == kLangIt)))
                picked = code;
        }
        SDL_free(locales);
        if (picked >= 0) return uint8_t(picked);
    }
    return uint8_t(kLangEn);
}

// ---- settings.ini: a few key=value lines --------------------------------------------------------------------------
struct Settings {
    Layout layout = Layout::Auto;  // (Auto: the screens follow what the game shows; see Host::settle_auto_view)
    bool fullscreen = false;
    bool smooth = false;  // linear filtering instead of sharp pixels
    bool fps = false;
    bool gpu = true;      // the GPU renderer
    bool compute = true;  // with gpu: melonDS's compute-shader renderer (OpenGL 4.3 / GLES 3.1+)
    int scale = 4;        // its internal resolution
    int slot = 1;         // the save state slot chosen (1-12)
    int fps_corner = 1;   // the FPS counter's corner of the picture (0 top left, 1 top right, 2 bottom left, 3 bottom right)
    bool stretch = false; // the picture stretched over the whole window (else the DS's shape, with bars)
    bool stick = false;   // the analog stick moves Link (a gamepad's left stick, the phone's on-screen stick)
    bool wide = false;    // widescreen, 16:9 (a test; GPU and Compute renderers)
    int wide_mode = 1;    // 1: 16:9, 2: 21:9
    int textures = 0;     // the 3D's textures with the GPU renderer: 0 the DS's pixels, 1 smooth, 2 sharp
    int fixes = 0;        // 3D fixes, bits: 1 fewer seams (GPU renderer's better polygons), 2 stable textures (no warp)
    int language = kLangAuto;  // DS firmware language: -1 auto (system locale), 0-5 explicit DS code
    int clock = -1;       // the DS's clock (Runtime::set_clock): -1 the computer's time; 0-23 today at that hour
    bool hd_text = false; // render OBJ dialogue text with an embedded vector TrueType font
    bool interp = false;  // 3D at 60 fps: the game's 20/30 Hz scenes blended in between (gx_stream.cpp)
    int display = 0;      // the monitor the window opens on: 0 the primary one, -1 the first other one, N the Nth
    bool vsync = true;    // swaps wait for the display's refresh: no tearing (the 3D at 60 makes it plain)
#ifdef __ANDROID__
    int autosave = 0;     // (its menu has no page for them)
#else
    bool chests = true;   // the chests still shut, on a dungeon's map
    bool stylus = true;   // the mouse's cursor is the game's stylus
    int autosave = 5;     // minutes of play between the states the program saves by itself (0: none)
#endif
#ifdef __ANDROID__
    ph::Surround frame = ph::Surround::Simple;  // (the phone's own controls sit round the screens: no console)
#else
    ph::Surround frame = ph::Surround::Mixed;  // what is drawn round the screens
#endif
    int ds_model = 1;     // the console's model (console::kModels): a DS Lite,
    int frame_color = 0;  // in gold, as the one sold with the game (kFrameColors)
    bool decorated() const { return frame != ph::Surround::None && !stretch; }
    int console() const { return frame == ph::Surround::Ds || frame == ph::Surround::Mixed ? ds_model : -1; }
    bool always_both() const { return frame == ph::Surround::Ds; }
    ph::MouseFrame mouse = ph::MouseFrame::Always;  // where the mouse may go during play (stylus.hpp)
    std::array<uint32_t, 2> tutorial{};  // what it has told, with the keyboard and with a gamepad (tutorial.hpp, a bit a step)
};

// The display the window opens on (Settings::display); the primary one when that monitor is gone.
SDL_DisplayID pick_display(int want) {
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    if (want == 0) return primary;
    int count = 0;
    SDL_DisplayID* ids = SDL_GetDisplays(&count);
    SDL_DisplayID out = primary;
    if (ids) {
        if (want < 0) {
            for (int i = 0; i < count; i++)
                if (ids[i] != primary) { out = ids[i]; break; }
        } else if (want <= count) {
            out = ids[want - 1];
        }
        SDL_free(ids);
    }
    return out;
}

constexpr const char* kFrames[] = {"none", "simple", "ds", "mixed"};  // (in Surround's order)
constexpr const char* kDsModels[] = {"ds", "lite", "dsi", "xl"};       // (in console::kModels')
static_assert(sizeof kDsModels / sizeof kDsModels[0] == size_t(ph::console::kModelCount));
template <size_t N>
int one_of(const char* const (&names)[N], const std::string& v, int otherwise) {
    for (size_t i = 0; i < N; i++)
        if (v == names[i]) return int(i);
    return otherwise;
}
ph::Surround parse_frame(const std::string& v) {
    if (v == "plain") return ph::Surround::None;  // (as it was called before; "decorated" is the default)
    return ph::Surround(one_of(kFrames, v, int(Settings{}.frame)));
}

Settings load_settings(const fs::path& p) {
    Settings s;
    std::ifstream f(p);
    std::string line;
    while (std::getline(f, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "layout")
            s.layout = v == "top" ? Layout::Top : v == "both" ? Layout::Both : v == "auto" ? Layout::Auto : Layout::Bottom;
        else if (k == "fullscreen") s.fullscreen = v == "1";
        else if (k == "smooth") s.smooth = v == "1";
        else if (k == "fps") s.fps = v == "1";
        else if (k == "renderer") s.gpu = v == "gpu" || v == "compute", s.compute = v == "compute";
        else if (k == "scale") s.scale = std::atoi(v.c_str());
        else if (k == "slot") s.slot = std::clamp(std::atoi(v.c_str()), 1, kSlots);
        else if (k == "fps_corner") s.fps_corner = std::clamp(std::atoi(v.c_str()), 0, 3);
        else if (k == "stretch") s.stretch = v == "1";
        else if (k == "stick") s.stick = v == "1";
        else if (k == "tutorial_keys") s.tutorial[0] = uint32_t(std::strtoul(v.c_str(), nullptr, 10));
        else if (k == "tutorial_pad") s.tutorial[1] = uint32_t(std::strtoul(v.c_str(), nullptr, 10));
        else if (k == "wide") s.wide = v == "1";
        else if (k == "wide_mode") s.wide_mode = std::clamp(std::atoi(v.c_str()), 1, 2);
        else if (k == "textures") s.textures = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "fixes") s.fixes = std::clamp(std::atoi(v.c_str()), 0, 3);
        else if (k == "language") {
            const int parsed = parse_language(v);
            if (parsed >= kLangAuto) s.language = parsed;
        }
        else if (k == "hd_text") s.hd_text = v == "1";
        else if (k == "clock") s.clock = v == "real" ? -1 : std::clamp(std::atoi(v.c_str()), 0, 23);
        else if (k == "interp") s.interp = v == "1";
        else if (k == "display") s.display = v == "other" ? -1 : std::clamp(std::atoi(v.c_str()), -1, 16);
        else if (k == "vsync") s.vsync = v != "0";
        else if (k == "chests") s.chests = v != "0";
        else if (k == "stylus") s.stylus = v != "0";
        else if (k == "autosave") s.autosave = std::clamp(std::atoi(v.c_str()), 0, 120);
        else if (k == "frame") s.frame = parse_frame(v);
        else if (k == "ds_model") s.ds_model = one_of(kDsModels, v, s.ds_model);
        else if (k == "frame_color") s.frame_color = ph::frame_color(v);
        else if (k == "mouse")
            s.mouse = v == "free" ? ph::MouseFrame::Free : v == "drag" ? ph::MouseFrame::Drag : ph::MouseFrame::Always;
    }
    if (std::find(std::begin(kScales), std::end(kScales), s.scale) == std::end(kScales)) s.scale = 4;
    return s;
}

void save_settings(const fs::path& p, const Settings& s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::trunc);
    f << "# Phantom Hourglass recomp settings\n";
    f << "layout="
      << (s.layout == Layout::Top ? "top" : s.layout == Layout::Both ? "both" : s.layout == Layout::Auto ? "auto" : "bottom")
      << "\n";
    f << "fullscreen=" << (s.fullscreen ? 1 : 0) << "\n";
    f << "smooth=" << (s.smooth ? 1 : 0) << "\n";
    f << "fps=" << (s.fps ? 1 : 0) << "\n";
    f << "renderer=" << (s.gpu ? (s.compute ? "compute" : "gpu") : "software") << "\n";
    f << "scale=" << s.scale << "\n";
    f << "slot=" << s.slot << "\n";
    f << "fps_corner=" << s.fps_corner << "\n";
    f << "stretch=" << (s.stretch ? 1 : 0) << "\n";
    f << "stick=" << (s.stick ? 1 : 0) << "\n";
    f << "wide=" << (s.wide ? 1 : 0) << "\n";
    f << "wide_mode=" << s.wide_mode << "\n";
    f << "textures=" << s.textures << "\n";
    f << "fixes=" << s.fixes << "\n";
    f << "language=" << language_name(s.language) << "\n";
    f << "hd_text=" << (s.hd_text ? 1 : 0) << "\n";
    f << "clock=" << (s.clock < 0 ? std::string("real") : std::to_string(s.clock)) << "\n";
    f << "interp=" << (s.interp ? 1 : 0) << "\n";
    f << "display=" << (s.display < 0 ? std::string("other") : std::to_string(s.display)) << "\n";
    f << "vsync=" << (s.vsync ? 1 : 0) << "\n";
    f << "autosave=" << s.autosave << "\n";
    f << "chests=" << (s.chests ? 1 : 0) << "\n";
    f << "stylus=" << (s.stylus ? 1 : 0) << "\n";
    f << "tutorial_keys=" << s.tutorial[0] << "\n";
    f << "tutorial_pad=" << s.tutorial[1] << "\n";
    f << "frame=" << kFrames[std::clamp(int(s.frame), 0, 3)] << "\n";
    f << "ds_model=" << kDsModels[std::clamp(s.ds_model, 0, ph::console::kModelCount - 1)] << "\n";
    f << "frame_color=" << ph::kFrameColors[std::clamp(s.frame_color, 0, ph::kFrameColorCount - 1)].id << "\n";
    f << "mouse="
      << (s.mouse == ph::MouseFrame::Free ? "free" : s.mouse == ph::MouseFrame::Drag ? "drag" : "screen") << "\n";
}

ntr::VideoSettings video_for(const Settings& s) {
    ntr::VideoSettings v;
    v.renderer = !s.gpu ? ntr::Renderer::Software : s.compute ? ntr::Renderer::Compute : ntr::Renderer::OpenGL;
    v.scale = s.gpu ? s.scale : 1;
#ifdef __ANDROID__
    if (s.compute) v.scale = std::min(v.scale, 4);  // (its tile memory at 6x: some 300 MB of a phone's graphics memory)
#endif
    v.wide_extra = s.gpu && s.wide ? (s.wide_mode == 2 ? kUltraWideExtra : kWideExtra) : 0;
    v.hud_edges = v.wide_extra > 0;  // the HUD at the wide picture's edges (touches on it are mapped back: to_ds)
    v.hud_sides = v.hud_edges;       // (the rupee count with its icon, the menu bar with the Menu button)
    v.texture_smoothing = s.textures == 1 ? ntr::TextureSmoothing::Smooth
                          : s.textures == 2 ? ntr::TextureSmoothing::Sharp : ntr::TextureSmoothing::Off;
    v.better_polygons = (s.fixes & 1) != 0;  // (seams between polygons in upscaled 3D)
    v.stable_textures = (s.fixes & 2) != 0;  // (textures the DS bends with the view, smeared)
    v.interpolate = s.interp;                // (one frame of latency; display_rate stays off: 60 is the target)
    return v;
}

// ---- --input-script: scripted input and screenshots for unattended tests --------------------------------------------
//   <frame> press A+Up [frames]   <frame> touch x,y [frames]   <frame> blow [frames]   <frame> shot file.png
//   <frame> savestate N   <frame> loadstate N   <frame> quit
//   <frame> winsize W H: the window is drawn as if W x H pixels (for a winshot or a menu's)
//   <frame> winshot file.png: the whole window, the frame and the menu too (shot: the two screens alone)
//   <frame> menu pause|settings|states|trophies LINE REDRAWS file.png: the menu opened there, the game paused under it
//     for that many redraws, the last one's window to the file, then closed
//   <frame> menu controls simple|advanced|dynamic[-pad][-ask] LINE REDRAWS file.png: its Controls page: the advanced
//     one's line or the dynamic one's button (ntr::Key's order) chosen (-1: the tab is), -pad a gamepad's, -ask a key
//     being asked for it; the buttons of a `press` then active are shown pushed
//   <frame> bind a.keys=j: a line of controls.ini, for this run
//   With --new-controls: <frame> stick x,y [frames]   <frame> rstick x,y [frames]   <frame> do slash|thrust|spin|target|
//     roll|act|item [frames] (held so long)
struct ScriptStep {
    uint64_t frame = 0, frames = 4;
    uint32_t buttons = 0;
    int tx = -1, ty = -1;
    std::string shot;
    bool quit = false;
    bool blow = false;  // the microphone hears blowing
    bool puff = false;  // blown into, rather than shouted
    bool lid = false;   // the lid is closed for a moment
    int save_slot = 0, load_slot = 0;  // savestate N / loadstate N
    std::string winshot;
    int win_w = 0, win_h = 0;
    int menu_page = -1, menu_line = 0, menu_redraws = 0;
    int controls_tab = 0;
    bool controls_pad = false, controls_ask = false;
    std::string bind;
    bool stick = false;  // the new controls (--new-controls): the stick, at stick_x, stick_y
    float stick_x = 0, stick_y = 0;
    uint32_t moves = 0;  // and a move's button (ph::direct::move_bit; kItemBit: the item's)
    bool right_stick = false;
};
constexpr uint32_t kItemBit = 1u << ph::direct::kMoves, kLockBit = kItemBit << 1, kNextBit = kItemBit << 2, kPrevBit = kItemBit << 3;

// The new controls' moves by the names a script gives them.
uint32_t move_bit(const std::string& name) {
    static constexpr const char* kNames[ph::direct::kMoves] = {"slash", "thrust", "spin", "target", "roll", "act"};
    for (int i = 0; i < ph::direct::kMoves; i++)
        if (name == kNames[i]) return 1u << i;
    return name == "item" ? kItemBit : name == "lock" ? kLockBit : name == "next" ? kNextBit : name == "prev" ? kPrevBit : 0;
}

uint32_t button_bit(std::string name) {
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    static const std::map<std::string, uint32_t> kBits = {
        {"a", ntr::KeyA}, {"b", ntr::KeyB}, {"x", ntr::KeyX}, {"y", ntr::KeyY}, {"l", ntr::KeyL}, {"r", ntr::KeyR},
        {"start", ntr::KeyStart}, {"select", ntr::KeySelect}, {"up", ntr::KeyUp}, {"down", ntr::KeyDown},
        {"left", ntr::KeyLeft}, {"right", ntr::KeyRight}};
    const auto it = kBits.find(name);
    return it == kBits.end() ? 0 : it->second;
}

bool load_script(const fs::path& p, std::vector<ScriptStep>& out, std::string& error) {
    std::ifstream f(p);
    if (!f) return error = "cannot read " + p.string(), false;
    std::string line;
    int n = 0;
    while (std::getline(f, line)) {
        n++;
        if (const auto h = line.find('#'); h != std::string::npos) line.erase(h);
        std::istringstream ss(line);
        ScriptStep s;
        std::string cmd, arg;
        if (!(ss >> s.frame)) continue;
        ss >> cmd;
        if (cmd == "quit") {
            s.quit = true;
        } else if (cmd == "puff") {  // the blow button
            s.puff = true;
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else if (cmd == "lid") {  // (closed and opened)
            s.lid = true;
        } else if (cmd == "blow") {
            s.blow = true;
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else if (cmd == "stick" || cmd == "rstick" || cmd == "do") {
            ss >> arg;
            s.right_stick = cmd == "rstick";
            if (cmd != "do") s.stick = std::sscanf(arg.c_str(), "%f,%f", &s.stick_x, &s.stick_y) == 2;
            else s.moves = move_bit(arg);
            if (!s.stick && !s.moves) return error = p.string() + ":" + std::to_string(n) + ": " + cmd + " what?", false;
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else if (cmd == "savestate" || cmd == "loadstate") {
            int slot = 0;
            if (!(ss >> slot) || slot < 1 || slot > kSlots)
                return error = p.string() + ":" + std::to_string(n) + ": " + cmd + " needs a slot 1-12", false;
            (cmd == "savestate" ? s.save_slot : s.load_slot) = slot;
        } else if (cmd == "shot") {
            std::getline(ss >> std::ws, s.shot);
        } else if (cmd == "winsize") {
            if (!(ss >> s.win_w >> s.win_h)) return error = p.string() + ":" + std::to_string(n) + ": winsize needs W H", false;
        } else if (cmd == "winshot") {
            std::getline(ss >> std::ws, s.winshot);
        } else if (cmd == "menu") {
            static const std::map<std::string, int> kPages = {{"pause", ph::kPagePause}, {"settings", ph::kPageSettings},
                                                              {"states", ph::kPageStates}, {"trophies", ph::kPageTrophies},
                                                              {"controls", ph::kPageControls}};
            static const std::map<std::string, int> kTabs = {{"simple", ph::ControlsPage::kSimple},
                                                             {"advanced", ph::ControlsPage::kAdvanced},
                                                             {"dynamic", ph::ControlsPage::kSimple}};
            const auto page = ss >> arg ? kPages.find(arg) : kPages.end();
            bool known = page != kPages.end();
            if (known && page->second == ph::kPageControls) {
                ss >> arg;
                std::stringstream parts(arg);
                std::string part;
                std::getline(parts, part, '-');
                const auto tab = kTabs.find(part);
                known = tab != kTabs.end();
                if (known) s.controls_tab = tab->second;
                while (std::getline(parts, part, '-')) {
                    if (part == "pad") s.controls_pad = true;
                    else if (part == "ask") s.controls_ask = true;
                    else known = false;
                }
            }
            if (!known || !(ss >> s.menu_line >> s.menu_redraws))
                return error = p.string() + ":" + std::to_string(n) + ": menu needs a page, a line and a count", false;
            s.menu_page = page->second;
            std::getline(ss >> std::ws, s.winshot);
        } else if (cmd == "bind") {
            std::getline(ss >> std::ws, s.bind);
            ph::Controls check;
            if (!ph::read_line(check, s.bind))
                return error = p.string() + ":" + std::to_string(n) + ": bind needs a line of controls.ini", false;
        } else if (cmd == "press" || cmd == "touch") {
            ss >> arg;
            if (cmd == "press") {
                std::stringstream parts(arg);
                std::string b;
                while (std::getline(parts, b, '+')) {
                    const uint32_t bit = button_bit(b);
                    if (!bit) return error = p.string() + ":" + std::to_string(n) + ": unknown button " + b, false;
                    s.buttons |= bit;
                }
            } else if (std::sscanf(arg.c_str(), "%d,%d", &s.tx, &s.ty) != 2) {
                return error = p.string() + ":" + std::to_string(n) + ": touch needs x,y", false;
            }
            uint64_t frames;
            if (ss >> frames) s.frames = frames;
        } else {
            return error = p.string() + ":" + std::to_string(n) + ": unknown step " + cmd, false;
        }
        out.push_back(s);
    }
    return true;
}

// ---- the showcase's sprites (decorated frame): the game's own, read from the player's ROM (rom_sprites.hpp) --------
// Their cells, found by drawing every cell of the menus' archives (bench\rom\hojas): the collection screen's
// Phantom Hourglass at three sand levels and the pure metals, its swords and its shield, the treasure screen's eight
// treasures, the field HUD's item icons, the collection's spirits, gems and keys. (The English menus' archives: the
// pictures are the same in every language.)
constexpr int kShHourglassLow = 0, kShHourglassMid = 1, kShHourglassFull = 2, kShCrimsonine = 3, kShAzurine = 4,
              kShAquanine = 5, kShTreasure0 = 6, kShItem0 = kShTreasure0 + 8, kShFairy0 = kShItem0 + 7,
              // (the fairy, two pictures of its wings: the pause page's pointer)
              kShSword = kShFairy0 + 2, kShPhantomSword = kShSword + 1, kShShield = kShSword + 2, kShSpirit0 = kShSword + 3,
              kShGem0 = kShSpirit0 + 3, kShKey0 = kShGem0 + 3,
              kShHourglass = kShKey0 + 3,  // (drawn over with the sand where the time is: sand_glass.hpp)
              kShRupee = kShHourglass + 1, kShPen = kShRupee + 1, kShPlaque = kShPen + 1, kShChest = kShPlaque + 1,
              kShowcaseSprites = kShChest + 1;
std::vector<ph::SpriteRef> showcase_refs() {
    static const char* kItems = "/English/Menu/UI_main/cltItemU.bin";
    static const char* kTreasures = "/Menu/UI_sub/cltTresrD.bin";
    static const char* kField = "/English/Menu/UI_main/UIMField.bin";
    std::vector<ph::SpriteRef> r = {{kItems, 18}, {kItems, 19}, {kItems, 20}, {kItems, 23}, {kItems, 22}, {kItems, 24}};
    // (in the order the game keeps their counts, ItemManager::mTreasure: pink coral, white pearl loop, dark pearl loop,
    // Zora scale, Goron amber, Ruto crown, Helmaroc plume, regal ring)
    for (const int cell : {8, 6, 7, 9, 4, 3, 10, 5}) r.push_back({kTreasures, cell});
    for (const int cell : {1, 2, 3, 4, 5, 7, 8}) r.push_back({kField, cell});  // shovel, bow, bombs, boomerang, Bombchu, hook, hammer
    for (const int cell : {1, 2}) r.push_back({"/English/Menu/UI_main/pslnkU.bin", cell});
    for (const int cell : {21, 27, 17}) r.push_back({kItems, cell});  // Oshus's sword, the Phantom Sword, the shield
    // The spirits (power, wisdom, courage), their gems, and the sun, ghost and King's keys.
    for (const int cell : {1, 2, 3, 7, 6, 8, 20, 21, 22}) r.push_back({"/English/Menu/UI_sub/cltItemD.bin", cell});
    r.push_back({kItems, 18});
    r.push_back({"/English/Menu/UI_main/UIM.bin", 0});  // the field menu's rupee
    r.push_back({"/Menu/Tex2D/scratch.bin", 2, 32});  // the stylus it shows when it wants one rubbed (scratchPen), smaller
    r.push_back({"/English/Menu/UI_main/pauseM.bin", 0});  // the pause's button (hints.cpp)
    r.push_back({"/English/Menu/UI_sub/mapCommon.bin", 118});  // a chest, on the map
    return r;
}

#ifndef __ANDROID__
// The window's icon: the game's own picture of the Phantom Hourglass (the program's file has ours: app.rc).
void set_window_icon(SDL_Window* window, const ph::SpriteAtlas& atlas) {
    if (atlas.rects.size() < size_t(kShowcaseSprites) || atlas.rects[kShHourglassMid].w <= 0) return;
    const ph::SpriteRect& r = atlas.rects[kShHourglassMid];
    constexpr int kSide = 256;
    SDL_Surface* icon = SDL_CreateSurface(kSide, kSide, SDL_PIXELFORMAT_RGBA32);
    if (!icon) return;
    SDL_ClearSurface(icon, 0, 0, 0, 0);
    const int scale = std::max(1, kSide / std::max(r.w, r.h)), x0 = (kSide - r.w * scale) / 2, y0 = (kSide - r.h * scale) / 2;
    for (int y = 0; y < r.h * scale; y++)
        for (int x = 0; x < r.w * scale; x++) {
            const uint32_t p = atlas.rgba[size_t(r.y + y / scale) * size_t(atlas.width) + size_t(r.x + x / scale)];
            std::memcpy(static_cast<uint8_t*>(icon->pixels) + (y0 + y) * icon->pitch + (x0 + x) * 4, &p, 4);
        }
    if (!SDL_SetWindowIcon(window, icon)) std::fprintf(stderr, "video: no window icon: %s\n", SDL_GetError());
    SDL_DestroySurface(icon);
}
#endif

#ifndef __ANDROID__
// In the menus the button that says A (or the cross) chooses: the bottom one, but on a Nintendo gamepad.
bool south_accepts(SDL_Gamepad* pad) {
    return !pad || SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_SOUTH) != SDL_GAMEPAD_BUTTON_LABEL_B;
}
#endif

// ---- what the main thread and the game thread share ---------------------------------------------------------------
struct Shared {
    ph::SpriteAtlas showcase;  // (built before the game thread starts, read-only after)
    ph::RomFont font;          // (the game's letters, for the pause page; the same)
    // Input, written by the main thread.
    std::atomic<uint32_t> held{0};
    std::atomic<uint32_t> pressed{0};  // went down since the game thread last took them (taps shorter than a frame)
    std::atomic<bool> touching{false};
    std::atomic<int> touch_x{0}, touch_y{0};
    std::atomic<bool> fast_forward{false};
    std::atomic<bool> vsync{true};  // the display's swaps wait for its refresh (off for unpaced benchmarks)
    // Layout::Auto as the game thread last settled it (ph::AutoView), and the player's swap of its big and small
    // screens (the right button, Tab, a gamepad's left trigger, a click on the small one where the mouse can reach it;
    // back to unswapped when the game's situation changes).
    std::atomic<int> auto_mode{ph::AutoView::BigSmall}, auto_main{1};
    std::atomic<bool> auto_swapped{false};
    ph::AutoView auto_view() const {
        ph::AutoView v;
        v.mode = ph::AutoView::Mode(auto_mode.load());
        v.main = auto_main.load();
        if (v.mode == ph::AutoView::BigSmall && auto_swapped.load()) v.main = 1 - v.main;
        return v;
    }
    std::atomic<bool> blow{false};  // the player's "blow into the mic" input is held
    std::atomic<bool> blow_sample{false};
    std::atomic<bool> direct_on{false};      // the new controls (ph_direct.hpp): its moves, as they are pressed, and held
    std::atomic<uint32_t> moves{0}, moves_held{0};
    std::atomic<int> item_steps{0};  // items turned to, on or back
    // The tutorial (tutorial.hpp): whether it is told; what has been, with the keyboard and a gamepad; again; which is played
    // with now; what it looks for besides.
    std::atomic<bool> tutorial_on{false}, tutorial_again{false}, pad_play{false}, swapped{false}, hold_opened{false};
    std::atomic<int> device{0};  // played with last: 0 the mouse or a finger, 1 the keyboard, 2 a gamepad (MenuArt::device)
    std::array<std::atomic<uint32_t>, 2> tutorial_told{};
    std::atomic<float> start_part{0.0f};  // Start, held: of the time it takes to open the menu (start_hold.hpp)
    std::atomic<int> right_x{0}, right_y{0};  // the gamepad's right stick, of 1000: the pointer (direct_touch.hpp)
    std::atomic<int> aim_speed{ph::kAimNormal};
    std::atomic<int> draw_slow{2};  // Controls::draw_slow
    std::atomic<int> mouse_aim{-1};           // where the mouse is on the touch screen, moved lately: x | y << 16
    std::atomic<bool> stick_on{false};       // the analog stick moves Link (ph_stick.hpp)
    std::atomic<int> stick_x{0}, stick_y{0};  // where it is, -1000..1000 (y down)
    std::atomic<int> stick_dead{220};         // its dead zone, of 1000
    std::atomic<bool> state_loaded{false};    // a state was loaded: what was turned on before it is off
    std::atomic<uint64_t> actions{0};         // the actions held, the menu open or not (its Controls page shows them)
    // Widescreen as drawn: the extra pixels each side of the wide screen (0: none), and its layer (0 top, 1 bottom).
    std::atomic<int> wide_extra{0}, wide_layer{1};
    std::mutex hud_mutex;  // the HUD clusters moved to the edges in the frame shown (ph::to_ds)
    std::array<ph::HudMove, 32> hud{};
    int hud_count = 0;
    std::atomic<bool> quit{false};
    std::atomic<bool> paused{false};  // the app is in the background (Android): the game waits
    std::atomic<bool> menu_paused{false};  // the menu is open (PC): the game waits, drawn under it
    std::atomic<bool> resume_done{false};  // the resume state asked for at quit / going to the background is written (or failed)
    std::atomic<bool> background_event{false}, foreground_event{false};

    // The last finished frame from the software renderer, both screens stacked (top, then bottom).
    std::mutex frame_mutex;
    std::vector<uint32_t> frame = std::vector<uint32_t>(size_t(kW) * kH * 2, 0xFF000000u);
    bool frame_new = false;

    // What the game thread draws (PC): the screens shown, the filter, the menu; and the renderer asked for.
    std::mutex view_mutex;
    Settings view;
    ph::Menu menu;  // (PC)
    ph::Controls controls;
    bool europe = false;
    bool video_dirty = false;
    ph::Achievements achievements;
    std::atomic<bool> gpu_failed{false};  // the GPU renderer could not start
    std::atomic<bool> compute_failed{false};  // the compute renderer was asked for and cannot run (the OpenGL one does)
    std::atomic<int> gl_display{0};       // 1: the game thread draws with OpenGL; -1: it cannot (phone fallback)
    std::atomic<bool> shot_request{false};
    fs::path shot_dir;

    // Save states: a slot to save to or load (1-12, 0 none), asked for by the main thread or the phone's menu; a line
    // of text shown over the game for a moment ("Saved to slot 3"); a count of changes to the slots' files.
    std::atomic<int> state_save{0}, state_load{0};
    std::atomic<bool> lid_now{false};  // the lid, closed for a moment (the button on the screen)
    std::atomic<bool> chests{true};  // Settings::chests
    std::atomic<int> autosave_s{0};  // seconds of play between autosaves (0: none)
    fs::path state_dir;
    std::mutex note_mutex;
    std::string note;
    uint64_t note_until = 0;
    std::atomic<int> states_version{0};
    void say(const std::string& text, uint64_t ms = 2500) {
        std::fprintf(stderr, "state: %s\n", text.c_str());
        std::lock_guard<std::mutex> lock(note_mutex);
        note = text;
        note_until = SDL_GetTicks() + ms;
    }
    std::string current_note() {
        std::lock_guard<std::mutex> lock(note_mutex);
        return SDL_GetTicks() < note_until ? note : std::string();
    }

    // The cartridge save memory as the game last wrote it.
    std::mutex save_mutex;
    std::vector<uint8_t> save;
    bool save_dirty = false;

    std::atomic<int> started{0};  // 1: the game is running; -1: it could not start (start_error)
    std::string start_error;
    std::atomic<bool> game_done{false};
    int exit_code = 0;
};

#ifdef __ANDROID__
// SDL's Android application lifecycle events are delivered to event watches, not the SDL_PollEvent queue.
bool SDLCALL watch_android_lifecycle(void* userdata, SDL_Event* event) {
    auto& shared = *static_cast<Shared*>(userdata);
    switch (event->type) {
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        case SDL_EVENT_DID_ENTER_BACKGROUND:
            if (!shared.paused.exchange(true)) shared.resume_done = false;
            shared.background_event = true;
            std::fprintf(stderr, "android: lifecycle background event %u\n", unsigned(event->type));
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            shared.foreground_event = true;
            shared.paused = false;
            std::fprintf(stderr, "android: lifecycle foreground event\n");
            break;
        default:
            break;
    }
    return true;
}
#endif

class Host final : public ntr::Host {
public:
    ~Host() override {
        if (writer_.joinable()) writer_.join();
    }
    Host(Shared& s, SDL_Window* window, SDL_AudioStream* audio, std::vector<ScriptStep> script, uint64_t exit_after,
         bool unpaced)
        : s_(s), window_(window), audio_(audio), script_(std::move(script)), exit_after_(exit_after), unpaced_(unpaced) {}

    void attach(ntr::Runtime* rt) { rt_ = rt; }
    // The DS's clock: the game starts with `start` (RuntimeOptions::clock), and the menu's changes to `chosen` (the
    // settings') go to it from then on; not in scripted tests (kClockLeft: always the same time), but with --clock.
    void set_clock(int start, int chosen) { clock_live_ = start != ntr::Runtime::kClockLeft, clock_chosen_ = chosen; }
    // Continue: load the resume state as soon as the game runs. `resume`: write one when the app quits or goes to the
    // background (not in scripted test runs).
    void set_resume(bool continue_at_start, bool resume) { continue_ = continue_at_start, resume_ = resume; }
    void set_gl(ph::GlPresenter* gl) { gl_ = gl; }

    static constexpr uint32_t kHud = 0x027E103C, kChartPen = 0x2C, kSeaChart = 17, kCraneScreen = 34;  // the HUD's parts; the chart's: its pen
    static constexpr uint32_t kScreenMode = 0x027E077C;  // the game's screen: 1 the field's, 4 its map, 17 the sea chart, 26 a shop's counter
    // The new controls (ph_direct.hpp), for the frame to come: the player's, or a script's.
    struct Direct {
        bool on = false;       // they move Link
        uint32_t buttons = 0;  // DS buttons they hold
        ph::Touch touch;       // and where they hold the stylus
        bool input = false;    // the player does something with them
    };
    Direct direct_frame(uint64_t f, bool live) {
        Direct out;
        const uint32_t pressed_now = s_.moves.exchange(0);
        ph::direct::Input in;
        in.items = live ? s_.item_steps.exchange(0) : 0;
        if (!live) s_.item_steps = 0;
        for (const ScriptStep& st : script_)
            if (f == st.frame) in.items += (st.moves & kNextBit ? 1 : 0) - (st.moves & kPrevBit ? 1 : 0);
        in.on = s_.direct_on.load() && (live || !script_.empty());
        in.dead = float(s_.stick_dead.load()) / 1000.0f;
        if (!in.on) {
            crane_on_ = false;
            aim_.drop(), pointer_.hide();
            pointer_now_ = {};
            lock_now_ = {};
            talk_ = 0;
            ph::direct::frame(in);
            return out;
        }
        uint32_t held = 0;
        float rx = 0, ry = 0;
        if (live) {
            in.x = float(s_.stick_x.load()) / 1000.0f, in.y = float(s_.stick_y.load()) / 1000.0f;
            rx = float(s_.right_x.load()) / 1000.0f, ry = float(s_.right_y.load()) / 1000.0f;
            in.pressed = pressed_now;
            held = s_.moves_held.load();
        }
        for (const ScriptStep& st : script_) {
            if (f < st.frame || f >= st.frame + st.frames) continue;
            if (st.stick) (st.right_stick ? rx : in.x) = st.stick_x, (st.right_stick ? ry : in.y) = st.stick_y;
            if (st.moves && f == st.frame) in.pressed |= st.moves;
            held |= st.moves;
        }
        out.input = in.pressed || held || in.items || std::max(std::hypot(in.x, in.y), std::hypot(rx, ry)) > std::max(0.3f, in.dead);
        constexpr uint32_t kAct = ph::direct::move_bit(ph::direct::Move::Act);
        const bool control = ph::direct::in_control(), walking = ph::direct::speed_of(in.x, in.y, in.dead) != 0;
        // The pointer: while it is to be seen, Act touches there.
        ph::Pointer::In p;
        p.rx = rx, p.ry = ry, p.walking = walking, p.control = control;
        if (!ph::direct::rubbing()) p.lx = in.x, p.ly = in.y;
        // (the field's screen is 1: what is told there, animations, talks, going from a place to another, asks for nothing;
        // but Link standing there, out of his orders, with nothing told, waits for the stylus: a door's sign to be drawn)
        p.faded = last_.faded;
        const bool waits = waiting(control);
        p.asked = !control && (last_.veiled || ph::direct::asked() || (rt_ && rt_->peek32(kScreenMode) != 1) || waits);
        // The sea chart: the pointer begins at the ship, and stays with the route's pen while it draws.
        const uint32_t screen = rt_ ? rt_->peek32(kScreenMode) : 1;
        if (screen == kSeaChart) {
            const auto there = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; };
            const uint32_t hud = rt_->peek32(kHud), parts = there(hud) ? rt_->peek32(hud) : 0, pen = there(parts) ? rt_->peek32(parts + kChartPen) : 0;
            if (there(pen)) {
                p.leash = (rt_->peek32(pen + 0x58) & 0xFFu) == 1, p.pen = true;
                p.hx = float(int32_t(rt_->peek32(pen + 0x30))) / 4096.0f, p.hy = float(int32_t(rt_->peek32(pen + 0x34))) / 4096.0f;
                if (screen != screen_was_ && p.hx >= 0 && p.hx < 256 && p.hy >= 0 && p.hy < 192) pointer_.place(p.hx, p.hy);
            }
        }
        // A bombchu's map (the item's button held, by ItemAim): its way is drawn from Link, in the middle; Act draws it.
        const bool chu_map = aim_.drawing();
        if (chu_map) {
            p.asked = true, p.control = false, p.pen = true, p.hx = 128, p.hy = 96;
            if (!chu_was_) pointer_.show(p.hx, p.hy);
        }
        chu_was_ = chu_map;
        screen_was_ = screen;
        // The treasure hunt's crane: the sticks are its lever's.
        ph::CraneSticks::In lever;
        if (screen == kCraneScreen && rt_) {
            constexpr uint32_t kWho = 0x027E0F90, kAlong = 0x32C, kAbove = 0x330, kGear = 0x334;  // (the ship's, while it is the crane)
            const uint32_t who = rt_->peek32(kWho);
            if (who >= 0x02000000u && who < 0x02400000u) {
                // (its gears: 0 1 2 up with the treasure, 3 4 5 down - as it goes, slower, faster; others, it is not moved)
                const uint32_t gear = rt_->peek32(who + kGear);
                lever.active = gear <= 5 && !last_.faded && !balloon();
                lever.lever = int(int32_t(rt_->peek32(who + kAlong))), lever.gear = int(int32_t(rt_->peek32(who + kAbove)));
                lever.along = in.x, lever.speed = ry, lever.dead = in.dead;  // (the left stick along, the right one its speed)
                if (!s_.pad_play.load() && std::abs(in.y) > std::abs(ry)) lever.speed = in.y;  // (a keyboard has one)
            }
        }
        const ph::Touch crane = crane_.frame(lever);
        crane_on_ = lever.active;
        if (lever.active) rx = ry = in.x = in.y = 0;
        // The fishing rod: the sticks are its (fishing.hpp). (The ship: its vtable, AZEP's; what it does, 6 while it fishes;
        // the rod's gauge.)
        ph::FishSticks::In rod;
        if (screen == 1 && rt_ && !lever.active) {
            constexpr uint32_t kWho = 0x027E0F90, kShip = 0x0218AAAC, kDoes = 0x28, kFishes = 6, kGauge = 0x3C4;
            const uint32_t who = rt_->peek32(kWho);
            rod.active = who >= 0x02000000u && who < 0x02400000u && rt_->peek32(who) == kShip && rt_->peek32(who + kDoes) == kFishes &&
                         !last_.faded && !balloon();
            if (rod.active) rod.gauge = int(int32_t(rt_->peek32(who + kGauge))), rod.lx = in.x, rod.ly = in.y, rod.rx = rx, rod.ry = ry;
        }
        const ph::FishSticks::Out rodded = rod_.frame(rod);
        fish_ask_ = int(rodded.ask);
        if (rod.active) rx = ry = in.x = in.y = 0;
        // The ship's wheel in Link's hands (in the fog): no course button nor jump, only Go and Stop. The left stick turns it.
        bool helm = false;
        if (screen == 1 && rt_ && ph::direct::at_sea() && control) {
            constexpr uint32_t kSeaButtons = 0x10;  // (the HUD's: 0xC0 with the course button and the jump)
            const uint32_t hud = rt_->peek32(kHud);
            helm = hud >= 0x02000000u && hud < 0x02400000u && (rt_->peek32(hud + kSeaButtons) & 0xC0u) == 0 && !last_.faded && !balloon();
        }
        const ph::Touch wheel = helm_.frame(helm, in.x, in.dead);
        if (helm) in.x = in.y = 0;
        // Gongoron, in Link's stead: the game walks him to the stylus put down near him, and rolls him to it far away. The
        // stick puts it there, the way it is pushed: a little, a few steps; all the way, a roll.
        ph::Touch goron;
        if (screen == 1 && rt_ && control && !ph::direct::at_sea()) {
            constexpr uint32_t kWhoPlays = 0x027E0FCC, kGongoron = 0x0217A244;  // (the one played; Gongoron's vtable, AZEP and AZEE's)
            const uint32_t who = rt_->peek32(kWhoPlays), vt = who >= 0x02000000u && who < 0x02400000u ? rt_->peek32(who) : 0;
            const float push = std::min(1.0f, std::hypot(in.x, in.y));
            int gx = 0, gy = 0;
            uint16_t facing = 0;
            if ((vt == kGongoron || vt == kGongoron - 0x60) && push > in.dead && ph::direct::link_at(gx, gy, facing)) {
                const float far = push > 0.7f ? 100.0f : 20.0f + 40.0f * (push - in.dead) / std::max(0.05f, 0.7f - in.dead);
                goron = {true, std::clamp(int(std::lround(float(gx) + in.x / push * far)), 3, 252),
                         std::clamp(int(std::lround(float(gy) + in.y / push * far)), 3, 188)};
                in.x = in.y = 0;
            }
        }
        p.still = screen == 1 && ph::direct::at_sea();  // (there the left stick looks round)
        p.press = (in.pressed & kAct) != 0 && !bomb_was_, p.held = (held & kAct) != 0;  // (a bomb in his hands: ItemAim's)
        p.extra = s_.wide_layer.load() == 1 ? s_.wide_extra.load() : 0;
        p.speed = s_.aim_speed.load(), p.dead = in.dead;
        if (lever.active || wheel.down || rod.active) pointer_.hide(), pointer_now_ = {};
        else p.scale = float(slowed_), pointer_now_ = pointer_.frame(p);
        // While the pointer draws the Sand of Hours' hourglass (Bellum's: the game times its stroke), the game goes slower,
        // and the pointer as much faster in its frames: as fast as ever to the player, a stroke as quick as a stylus's to it.
        slowed_ = pointer_now_.touching && !p.leash && !p.still && hourglass_asked() ? 1 + std::clamp(s_.draw_slow.load(), 0, 3) : 1;
        if (pointer_now_.took) in.pressed &= ~kAct;
        if (pointer_now_.touching) {
            held &= ~kAct;
            std::array<ph::HudMove, 32> hud{};
            int count = 0;
            if (p.extra) {
                std::lock_guard<std::mutex> lock(s_.hud_mutex);
                hud = s_.hud, count = s_.hud_count;
            }
            out.touch.down = true;
            ph::to_ds({0, 0, 256.0f + 2.0f * float(p.extra), 192.0f}, p.extra, pointer_now_.x + float(p.extra) + 0.5f, pointer_now_.y + 0.5f,
                      out.touch.x, out.touch.y, hud.data(), count);
        }
        // The item's button.
        ph::ItemAim::In a;
        a.held = (held & kItemBit) != 0, a.ready = control && !ph::direct::carrying();
        a.item = ph::direct::item_at_hand(), a.out = ph::direct::item_out();
        ph::direct::link_at(a.x, a.y, a.angle);
        const bool right = std::hypot(rx, ry) > std::hypot(in.x, in.y);  // (either stick moves its mark)
        a.dx = right ? rx : in.x, a.dy = right ? ry : in.y, a.dead = in.dead, a.speed = s_.aim_speed.load();
        int lock_top = 0;
        a.lock = ph::direct::locked_at(a.tx, a.ty, lock_top);
        lock_now_ = {a.lock, float(a.tx), float(lock_top)};
        in.lock = (held & kLockBit) != 0;
        if (const int m = s_.mouse_aim.load(); live && m >= 0) a.mouse = true, a.mx = m & 0xFFFF, a.my = m >> 16;
        a.act = (in.pressed & kAct) != 0, a.point = pointer_now_.shown, a.px = pointer_now_.x, a.py = pointer_now_.y;
        constexpr uint32_t kRoll = ph::direct::move_bit(ph::direct::Move::Roll);
        a.caught = ph::direct::hook_caught(), a.cancel = (in.pressed & kRoll) != 0;
        a.wait = a.lock && ph::direct::hammer_going(), a.again = a.lock && ph::direct::hammer_locked();
        const bool aimed_before = aim_.busy();
        const ph::ItemAim::Out aimed = aim_.frame(a);
        in.stop = aimed_before && !aim_.busy();
        if (aimed.button) out.buttons |= ntr::KeyL;
        if (aimed.touch.down) {  // (its mark is to be seen, where the pointer would be)
            out.touch = aimed.touch;
            pointer_.hide();
            pointer_now_ = {};
            pointer_now_.shown = !a.mouse, pointer_now_.touching = true;
            pointer_now_.x = float(aimed.touch.x), pointer_now_.y = float(aimed.touch.y);
        }
        if (aimed.mark) {
            pointer_.hide();
            pointer_now_ = {};
            pointer_now_.shown = true, pointer_now_.x = aimed.mx, pointer_now_.y = aimed.my;
        }
        if (aimed.took) in.pressed &= ~kAct, pointer_.hide();
        if (aimed.cancelled) in.pressed &= ~kRoll;  // (B lets the hook go: no roll)
        if (aimed.aiming) in.x = in.y = 0;
        // A talk: Act goes on with it. The game's buttons do not; a tap anywhere does: low in the middle, where its words are
        // and no button is (at the top a new item's own is, after a chest). At the crane, at the top: its lever is low.
        // (Link is nowhere while a part of the ship is shown, and its words are there.)
        if ((in.pressed & kAct) && !control && (!p.asked || (screen == kCraneScreen && balloon())) && (ph::direct::hooked() || balloon()) && !ph::direct::rubbing()) in.pressed &= ~kAct, talk_ = 8;  // (8: a stale touch of the player's given way, touch_turns.hpp, still 5 after its gap)
        if (talk_ > 0 && !out.touch.down) {
            talk_--;
            out.touch = {true, 128, screen == kCraneScreen ? 22 : 150};
        }
        if (lever.active) {  // (its arrow: back on the ship)
            if (in.pressed & ph::direct::move_bit(ph::direct::Move::Roll)) leave_ = 5;
            in.pressed = 0;
            if (crane.down && leave_ == 0) out.touch = crane;
        }
        if (rod.active) {  // (its arrow, at the bottom on the left: back on the ship)
            if (in.pressed & ph::direct::move_bit(ph::direct::Move::Roll)) leave_ = 5;
            if (rodded.touch.down && leave_ == 0 && !out.touch.down) out.touch = rodded.touch;
        }
        if (leave_ > 0) leave_--, out.touch = lever.active || rod.active ? ph::Touch{true, 13, 180} : ph::Touch{};
        if (wheel.down && !out.touch.down) out.touch = wheel;
        if (goron.down && !out.touch.down) out.touch = goron;
        if (int lx = 0, ly = 0; ph::direct::let_go_tap() && !out.touch.down) {
            uint16_t facing = 0;
            if (ph::direct::link_at(lx, ly, facing)) out.touch = {true, std::clamp(lx, 3, 252), std::clamp(ly + 45, 3, 188)};
        }
        in.rx = rx, in.ry = ry;
        in.look = tutorial_show_.step != ph::Tutorial::Count || s_.tutorial_on.load();
        {   // (what the tutorial tells of)
            using T = ph::Tutorial;
            static constexpr T::Step kMoves[] = {T::Slash, T::Thrust, T::Spin, T::Thrust, T::Act, T::Act};  // (in ph::direct::Move's order)
            if (walking) did_ |= T::bit(T::Move) | T::bit(T::Sea);
            for (int i = 0; i < ph::direct::kMoves; i++)
                if (in.pressed & (1u << i)) did_ |= T::bit(kMoves[i]);
            if (a.lock) did_ |= T::bit(T::Lock);
            if (aimed.touch.down) did_ |= T::bit(T::Item);
            if (bomb_was_ && !aimed.kept) did_ |= T::bit(T::Bomb);
            bomb_was_ = aimed.kept;
            if (in.items) did_ |= T::bit(T::Turn);
            if (pointer_now_.shown && !aimed.touch.down) did_ |= T::bit(T::Pen);
            if (lever.active && crane.down) did_ |= T::bit(T::Crane);
        }
        in.pressed &= kItemBit - 1;
        in.act_held = (held & kAct) != 0;
        ph::direct::frame(in);
        out.on = ph::direct::hooked();
        return out;
    }

    // The tutorial's frame: what it has to know, and what it shows now.
    void tutorial_frame(const ntr::Frame& frame, bool live, bool touching) {
#ifndef __ANDROID__
        using T = ph::Tutorial;
        if (touching) did_ |= T::bit(T::Touch);
        if (s_.swapped.exchange(false)) did_ |= T::bit(T::Screens);
        if (s_.hold_opened.exchange(false)) did_ |= T::bit(T::HoldStart);
        did_since_ |= did_;
        if (!s_.tutorial_on.load()) {
            tutorial_show_ = {};
            return;
        }
        if (!tutorial_started_) tutorial_.start(s_.tutorial_told[0].load(), s_.tutorial_told[1].load()), tutorial_started_ = true;
        if (s_.tutorial_again.exchange(false)) tutorial_.again();
        const ph::Achievements::Progress p = s_.achievements.progress();
        T::Seen t;
        t.pad = s_.pad_play.load();
        t.direct = controls_now_.direct || (!script_.empty() && s_.direct_on.load());
        t.crane = t.direct && crane_on_;  // (the crane's screen has no HUD, and Link is not the player's there)
        t.playing = (live || !script_.empty()) && p.valid && (frame.hud_absent < 3 || t.crane) && !frame.veiled && !s_.menu_paused.load() &&
                    (!t.direct || t.crane || (ph::direct::in_control() && !ph::direct::rubbing())) && fish_ask_.load() == 0;  // (fishing: its own)
        t.sword = (p.item_flags[0] & 1u) != 0;
        t.item = ph::direct::item_at_hand() >= 2, t.bomb = ph::item_kept(ph::direct::item_at_hand());
        int items = 0;
        for (int i = 2; i <= 8; i++) items += (p.item_flags[0] >> i) & 1u;
        t.items = items >= 2;
        t.near_thing = ph::direct::near_thing(), t.near_enemy = ph::direct::near_enemy();
        t.at_sea = t.direct && ph::direct::at_sea();
        t.did = did_since_;
        if (t.playing) did_since_ = 0;
        for (int i = 0; i < int(T::Count); i++)
            if (tutorial_line(T::Step(i), t.pad).empty()) t.skip |= T::bit(T::Step(i));
        tutorial_show_ = tutorial_.frame(t, float(kFrameSeconds));
        for (const int pad : {0, 1}) s_.tutorial_told[size_t(pad)] = tutorial_.told(pad != 0);
#else
        (void)frame, (void)live, (void)touching;
#endif
    }

#ifndef __ANDROID__
    // A step's line, with the keys as they are now; empty when a key of it is nobody's.
    ph::HintLine tutorial_line(ph::Tutorial::Step step, bool pad, bool hold = false) const {
        using T = ph::Tutorial;
        using A = ph::Action;
        ph::HintLine line;
        bool missing = false;
        const auto words = [&](const std::string& t) { line.push_back({t}); };
        const auto named = [&](const std::string& t) { line.push_back({t, true, pad ? ph::Binding::pad(0x7FFF) : ph::Binding{}}); };
        const auto key = [&](A a) {
            const ph::Binding& b = controls_now_[a][pad ? size_t(ph::kPadSlot) : 0];
            if (!b) missing = true;
            else line.push_back({ph::binding_name(b), true, b});
        };
        switch (step) {
            case T::Move:
                if (pad) named(ph::tr("L stick", "Stick izq."));
                else key(A::LinkUp), key(A::LinkLeft), key(A::LinkDown), key(A::LinkRight);
                words(ph::tr(" to walk", " para caminar"));
                break;
            case T::Act: key(A::Act), words(ph::tr(" to talk, lift or open", " para hablar, alzar o abrir")); break;
            case T::Slash: key(A::Slash), words(ph::tr(" for the sword", " para la espada")); break;
            case T::Thrust: key(A::Thrust), words(ph::tr(" to thrust, or jump at an enemy", " para la estocada, o saltar al enemigo")); break;
            case T::Spin: key(A::Spin), words(ph::tr(" for the spin attack", " para el ataque circular")); break;
            case T::Lock: words(ph::tr("Hold ", "Mantén ")), key(A::Lock), words(ph::tr(" to lock on to it", " para fijar al enemigo")); break;
            case T::Item: words(ph::tr("Hold ", "Mantén ")), key(A::Item), words(ph::tr(", aim, and let go", ", apunta y suelta")); break;
            case T::Bomb:
                key(A::Item), words(ph::tr(": bomb, ", ": bomba, ")), key(A::Act), words(ph::tr(" throws, ", " lanza, ")), key(A::Roll);
                words(ph::tr(" lays down", " deja"));
                break;
            case T::Turn: key(A::PrevItem), key(A::NextItem), words(pad ? ph::tr(" to change the item", " para cambiar de objeto") : ph::tr(" or the wheel: another item", " o la rueda: otro objeto")); break;
            case T::Pen: named(ph::tr("R stick", "Stick der.")), words(ph::tr(" is the stylus; ", " es el lápiz; ")), key(A::Act), words(ph::tr(" touches", " toca")); break;
            case T::Sea:
                if (pad) named(ph::tr("L stick", "Stick izq."));
                else key(A::LinkUp), key(A::LinkLeft), key(A::LinkDown), key(A::LinkRight);
                words(ph::tr(" to look round", " para girar la vista"));
                break;
            case T::Touch: words(ph::tr("Touch with the ", "Toca con el ")), named(ph::tr("Mouse", "Ratón")), words(ph::tr(" to walk there", " para caminar ahí")); break;
            case T::Screens: key(A::Swap), words(ph::tr(" swaps the screens", " cambia las pantallas")); break;
            case T::Crane:
                if (pad) named(ph::tr("L stick", "Stick izq.")), words(ph::tr(" moves the crane, ", " mueve la grúa, ")), named(ph::tr("R stick", "Stick der."));
                else key(A::LinkLeft), key(A::LinkRight), words(ph::tr(" move the crane, ", " mueven la grúa, ")), key(A::LinkUp), key(A::LinkDown);
                words(ph::tr(" its speed; ", " su velocidad; ")), key(A::Roll), words(ph::tr(" back to the ship", " vuelve al barco"));
                break;
            case T::NewWay: words(ph::tr("To play with it: Controls, Movement, New", "Para jugar con él: Controles, Movimiento, Nuevo")); break;
            case T::HoldStart:
                if (!pad && !hold) key(A::Pause);  // (Esc, at once)
                else words(ph::tr("Hold ", "Mantén ")), key(A::Start);
                words(ph::tr(" for more options", " para más opciones"));
                break;
            default: break;
        }
        return missing ? ph::HintLine{} : line;
    }

    // The chests, on the map of the dungeon's floor, as the game marks them itself (a statue tells of some).
    void draw_chests(const ntr::Frame& frame, const ph::Views& v) {
        ph::direct::want_chests(s_.chests.load());
        if (!s_.chests.load() || !v.top_shown || frame.dual_3d || frame.other_blank || frame.engine_a_top || frame.faded || frame.veiled) return;
        if (frame.map_scale <= 0 || !rt_ || rt_->peek32(kScreenMode) != 1 || s_.showcase.rects.size() < size_t(kShowcaseSprites)) return;
        const ph::SpriteRect& src = s_.showcase.rects[kShChest];
        const float k = v.top.w / 256.0f;
        for (const ph::direct::ChestMark& m : ph::direct::chests()) {
            const float x = (m.x - frame.map_x) * frame.map_scale - float(src.w) / 2, y = (m.y - frame.map_y) * frame.map_scale - float(src.h) / 2;
            if (x < 0 || y < 0 || x + float(src.w) > 256 || y + float(src.h) > 192) continue;  // (the map is grown, and that is not in it)
            gl_->sprite(src, {std::round(v.top.x + x * k), std::round(v.top.y + y * k), float(src.w) * k, float(src.h) * k}, false, 0);
        }
    }
    bool clock_live_ = false;  // the DS's clock follows the menu (set_clock)
    int clock_chosen_ = -1;    // what was chosen there last
    // Keys or a gamepad: under the item at hand's picture (the touch screen's, top right), the arrows that turn to the one
    // before and after, and at its corner the button that uses it; as the DS's own. (The mouse: nothing. The item out:
    // nothing either, the game's Cancel is there.)
    void draw_item_keys(const ntr::Frame& frame, const ph::Views& v, const ph::Controls& c) {
        const int device = s_.device.load();
        if (!device || !rt_ || !v.bottom_shown || frame.faded || frame.veiled || frame.other_blank || rt_->peek32(kScreenMode) != 1) return;
        if (ph::direct::at_sea() || !ph::direct::in_control() || ph::direct::item_at_hand() < 0 || ph::direct::item_out()) return;
        const bool pad = device == 2;
        const auto name = [&](ph::Action a, const char* arrow) -> std::string {  // (its first key, or button)
            const ph::Slots& slots = (c.direct ? c.at : c.other)[size_t(a)];  // (the new way's: --new-controls keeps them in `other`)
            for (int i = pad ? ph::kPadSlot : 0; i < (pad ? ph::kSlotCount : ph::kPadSlot); i++) {
                const ph::Binding& b = slots[size_t(i)];
                if (!b) continue;
                if (b.kind == ph::Binding::Button && (b.code == SDL_GAMEPAD_BUTTON_DPAD_LEFT || b.code == SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) return arrow;
                return ph::binding_name(b);
            }
            return {};
        };
        const std::string before = name(ph::Action::PrevItem, "\x83"), after = name(ph::Action::NextItem, "\x84"),
                          use = name(ph::Action::Item, "");
        const float k = v.bottom.w / 256.0f, scale = 10.0f * k / 16.0f, gap = 2.0f * k;  // (caps 10 of the DS's pixels high)
        const float wb = before.empty() ? 0 : ph::ds_cap_width(*gl_, scale, before, pad), wa = after.empty() ? 0 : ph::ds_cap_width(*gl_, scale, after, pad);
        float x = std::min(v.bottom.x + 242.0f * k - (wb + wa + gap) / 2, v.bottom.x + 255.0f * k - (wb + wa + gap));
        const float cy = std::round(v.bottom.y + 38.0f * k);  // (the picture: 229-255 across, 2-30 down)
        if (!before.empty()) x += ph::ds_cap(*gl_, std::round(x), cy, scale, before, pad) + gap;
        if (!after.empty()) ph::ds_cap(*gl_, std::round(x), cy, scale, after, pad);
        if (!use.empty()) {
            const float w = ph::ds_cap_width(*gl_, scale, use, pad);
            ph::ds_cap(*gl_, std::round(v.bottom.x + 229.0f * k - w * 0.6f), std::round(v.bottom.y + 28.0f * k), scale, use, pad);
        }
    }
    // Bellum's fight asks for the Sand of Hours' hourglass to be drawn: its icon tapped, the screen in its yellow frame. (Its
    // overlay's: two of its words, there in that fight alone, and its flag. AZEP's; elsewhere it is never asked.)
    bool hourglass_asked() const {
        if (!rt_) return false;
        constexpr uint32_t kTable = 0x0217A3A0, kTableIs = 0x020C173C, kBoss = 0x0217A4A0, kBossIs = 0x0216D0F8, kAsked = 0x0217A500;
        return rt_->peek32(kTable) == kTableIs && rt_->peek32(kBoss) == kBossIs && (rt_->peek32(kAsked) & 0xFFu) == 1;
    }
    // A balloon of the game's is up (a talk; its pause asking): either screen's, the message manager's windows.
    bool balloon() const {
        if (!rt_) return false;
        const auto there = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; };
        for (const uint32_t at : {0x027E0C90u, 0x027E0C98u})
            if (const uint32_t window = rt_->peek32(at); there(window) && int16_t(rt_->peek32(window + 0x15C) & 0xFFFFu) > 0) return true;
        return false;
    }
    // The game waits for the stylus on the field's own screen: Link out of his orders, standing where he was for a third of a
    // second, with nothing told and nothing fading (a door whose sign is to be drawn: what else asks nothing, nothing moves).
    // A roll or a push moves him; what he is told, a balloon, has Act go on with it (talk_). Called once a frame.
    bool waiting(bool control) {
        constexpr uint32_t kPlayerPos = 0x027E0F94;
        constexpr int kStill = 20;
        uint32_t at[3] = {};
        for (uint32_t i = 0; i < 3 && rt_; i++) at[i] = rt_->peek32(kPlayerPos + i * 4);
        const bool same = std::equal(at, at + 3, still_at_);
        std::copy(at, at + 3, still_at_);
        const bool screen = rt_ && rt_->peek32(kScreenMode) == 1;
        still_ = !control && same && screen && !last_.faded && !last_.veiled && !balloon() && ph::direct::hooked() ? std::min(still_ + 1, kStill) : 0;
        return still_ >= kStill;
    }
    // The lid: the game asks to be closed and opened once, to press a wall's emblem against the sea chart. There a button does it.
    void lid_frame(const ntr::Frame& frame, bool& touching, int tx, int ty) {
        // (the wall's screen, 55, lends the chart; on one of its seas, 4, the closing counts. Not the chart looked at otherwise)
        constexpr uint32_t kField = 1, kOnSea = 4, kWall = 55;
        const uint32_t screen = rt_ ? rt_->peek32(kScreenMode) : kField;
        if (screen == kWall) lid_wall_ = true;
        else if (screen <= kField || screen == kSeaChart) lid_wall_ = false;
        if (lid_rests_ > 0) lid_rests_--;
        lid_ready_ = lid_wall_ && screen == kOnSea && !frame.veiled && !lid_frames_ && !lid_rests_;
        const bool on = lid_ready_ && touching && float(tx) >= lid_at_.x && float(tx) < lid_at_.x + lid_at_.w && float(ty) >= lid_at_.y &&
                        float(ty) < lid_at_.y + lid_at_.h;
        if (on && !lid_hold_) lid_press_ = true;  // (a stroke that comes over it from the chart is none)
        if (on && lid_press_) lid_frames_ = kLidFrames + 8, lid_rests_ = kLidFrames + kLidRests;
        if (lid_press_ || lid_frames_) touching = false;
        lid_hold_ = touching;
        if (lid_frames_ > 0) lid_frames_--;
        else if (!on) lid_press_ = false;
        const int gone = kLidFrames - lid_frames_;
        s_.lid_now = lid_frames_ > 0 && gone >= kLidMoves && lid_frames_ > kLidMoves;
        if (!lid_ready_) lid_at_ = {};
    }
    void draw_lid(const ph::Views& v) {
        if (lid_frames_ > 0) {  // the dark comes from both ends, as the two halves meet
            float part = std::min(1.0f, float(std::min(kLidFrames - lid_frames_, lid_frames_)) / float(kLidMoves));
            part = std::max(0.0f, part);
            part = part * part * (3 - 2 * part);
            if (v.top_shown) gl_->fill({v.top.x, v.top.y, v.top.w, std::ceil(v.top.h * part)}, 0xFF000000);
            if (v.bottom_shown) gl_->fill({v.bottom.x, v.bottom.y + v.bottom.h - std::ceil(v.bottom.h * part), v.bottom.w, std::ceil(v.bottom.h * part)}, 0xFF000000);
        }
        if (!v.bottom_shown || !(lid_ready_ || lid_frames_ > kLidFrames)) return;
        const ph::Rect& r = v.bottom;
        const float k = r.h / 192.0f;
        const ph::HintLine line{{ph::tr("Close the console", "Cerrar la consola"), false, {}}};
        float n = std::max(1.0f, std::round(k * 0.95f));
        while (n > 1.0f && ph::hint_width(*gl_, line, n) + 44.0f * n > r.w * 0.75f) n -= 1.0f;
        const float w = ph::hint_width(*gl_, line, n) + 40.0f * n, h = 34.0f * n;
        const float cx = r.x + r.w / 2, cy = r.y + r.h - 21.0f * n;
        ph::draw_plaque(*gl_, s_.showcase.rects.size() >= size_t(kShowcaseSprites) ? s_.showcase.rects[kShPlaque] : ph::SpriteRect{}, cx, cy, n, line,
                        lid_frames_ > kLidFrames ? 1.0f : 0.0f);
        const float e = s_.wide_layer.load() == 1 ? float(s_.wide_extra.load()) : 0.0f, kx = (256.0f + 2.0f * e) / r.w;
        lid_at_ = {(cx - w / 2 - r.x) * kx - e, (cy - h / 2 - r.y) / k, w * kx, h / k};
    }
    // The tutorial's line; and on the game's pause, how the port's menu opens (while Start is held, so much of it lit).
    void draw_hints(const ntr::Frame& frame, const ph::Views& v) {
        const ph::SpriteAtlas& atlas = s_.showcase;
        const bool sprites = atlas.rects.size() >= size_t(kShowcaseSprites);
        const bool pad = s_.pad_play.load();
        if (tutorial_show_.step != ph::Tutorial::Count && tutorial_show_.there > 0) {
            // (at the crane, over the sea: not on its lever)
            const ph::Rect r = v.small_layer >= 0 ? ph::pause_place(v) : crane_on_ && v.top_shown ? v.top : v.bottom_shown ? v.bottom : v.top;
            const float k = r.h / 192.0f;
            const ph::HintLine line = tutorial_line(tutorial_show_.step, tutorial_show_.pad);
            float n = std::max(1.0f, std::round(k * 0.72f));
            while (n > 1.0f && ph::hint_width(*gl_, line, n) > r.w - 60.0f * n) n -= 1.0f;
            const float t = tutorial_show_.seconds;
            const ph::SpriteRect fairy = sprites ? atlas.rects[size_t(kShFairy0 + (int(t * 7.0f) & 1))] : ph::SpriteRect{};
            ph::draw_balloon(*gl_, fairy, r.x + r.w / 2, r.y + 163.0f * k, n, line, int(t * 42.0f), tutorial_show_.there, tutorial_show_.done, t);
        }
        const float part = s_.start_part.load();
        if (!v.bottom_shown || !(frame.veiled || part > 0.18f) || balloon()) return;
        const ph::Rect& r = v.bottom;
        const float k = r.h / 192.0f;
        if (k < 1.0f) return;
        const ph::HintLine line = tutorial_line(ph::Tutorial::HoldStart, pad, true);
        if (line.empty()) return;
        float n = std::max(1.0f, std::round(k * 0.55f));
        while (n > 1.0f && ph::hint_width(*gl_, line, n) > r.w - 44.0f * n) n -= 1.0f;
        ph::draw_plaque(*gl_, sprites ? atlas.rects[kShPlaque] : ph::SpriteRect{}, r.x + r.w / 2, r.y + 169.0f * k, n, line, part);
    }
#endif

    bool on_frame(const ntr::Frame& frame) override {
        const uint64_t f = ++frames_;
        if (rt_) s_.achievements.tick(*rt_, SDL_GetTicks());
        last_ = frame;
        have_last_ = true;
        if (frame.top && frame.bottom) {
            std::lock_guard<std::mutex> lock(s_.frame_mutex);
            std::memcpy(s_.frame.data(), frame.top, sizeof(uint32_t) * kW * kH);
            std::memcpy(s_.frame.data() + kW * kH, frame.bottom, sizeof(uint32_t) * kW * kH);
            s_.frame_new = true;
        }
        if (gl_ && !s_.paused.load()) draw(frame);  // (in the background the window may be gone)
        // The menu brings the game's own pause with it (game_pause.hpp): the game runs a few frames under the menu to open
        // it, and a few after it to close it. (Not in a cutscene, where Start is something else: no HUD there.)
        const bool may_pause = script_.empty() && frame.hud_absent < 15 && !frame.dual_3d && !load_slot_ && !s_.state_load.load();
        const bool was_ours = game_pause_.ours();
        pause_step_ = game_pause_.frame(s_.menu_paused.load(), frame.veiled, may_pause);
        if (game_pause_.ours() && !was_ours) thumb_of_now(before_pause_);
        wait_for_menu(frame);
        if (pause_waited_) pause_step_ = game_pause_.frame(s_.menu_paused.load(), frame.veiled, may_pause);
        if (frame.veiled != veiled_) std::fprintf(stderr, "game: its pause %s\n", frame.veiled ? "opened" : "closed");
        veiled_ = frame.veiled;

        // Input for the next frame: the player's, plus any script steps active then.
        // (A scripted run takes only the script's input, so it does the same thing whatever happens in the window.)
        // (None while the menu is open: the frames it lets by are not the player's, see wait_for_menu.)
        const bool live = script_.empty() && !s_.menu_paused.load() && !pause_step_.block;
        uint32_t held = live ? s_.held.load() : 0;
        uint32_t pressed = s_.pressed.exchange(0);
        if (!live) pressed = 0;
        bool touching = live && s_.touching.load();
        int tx = s_.touch_x.load(), ty = s_.touch_y.load();
        bool blow = live && s_.blow.load();
        bool blow_sample = live && s_.blow_sample.load();
        // (a press, however short, is a breath)
        shout_left_ = blow ? kBreath : std::max(0, shout_left_ - 1);
        blow_left_ = blow_sample ? kBreath : std::max(0, blow_left_ - 1);
        blow = blow || (live && shout_left_ > 0 && !blow_sample);
        blow_sample = blow_sample || (live && blow_left_ > 0 && !s_.blow.load());
        did_ = 0;
        const Direct direct = direct_frame(f, live);
        held |= direct.buttons;
        tutorial_frame(frame, live, touching);
        for (const ScriptStep& st : script_)  // (a script's stylus: the player's, by turns with the controls' as theirs)
            if (st.tx >= 0 && f >= st.frame && f < st.frame + st.frames) touching = true, tx = st.tx, ty = st.ty;
        {   // (a finger on the touch screen comes first, and the stick's stylus is lifted before it: touch_turns.hpp)
            const ph::Touch player{touching, tx, ty};
            ph::Touch stick = direct.touch;
            if (live && s_.stick_on.load() && !direct.on && !stick.down) {
                const bool may = turns_.stick_free(touching);
                stick.down = stick_.touch_for(*rt_, may ? float(s_.stick_x.load()) / 1000.0f : 0.0f,
                                              may ? float(s_.stick_y.load()) / 1000.0f : 0.0f, stick.x, stick.y,
                                              float(s_.stick_dead.load()) / 1000.0f);
            }
            if (!live) turns_.drop();
            const ph::Touch t = turns_.frame(player, stick);
            touching = t.down, tx = t.x, ty = t.y;
        }
        bool quit = false;
        for (const ScriptStep& st : script_) {
            if (st.frame == f) {
                if (st.quit) quit = true;
                if (!st.shot.empty()) shot(st.shot);
                if (st.win_w > 0) script_w_ = st.win_w, script_h_ = st.win_h;
                if (!st.bind.empty()) {
                    std::lock_guard<std::mutex> lock(s_.view_mutex);
                    ph::read_line(s_.controls, st.bind);
                }
                if (st.menu_page >= 0) script_menu(frame, st);
                else if (!st.winshot.empty() && gl_) gl_->capture(st.winshot), draw(frame, false);
                if (st.save_slot) s_.state_save = st.save_slot;
                if (st.load_slot) s_.state_load = st.load_slot;
            }
            if (f >= st.frame && f < st.frame + st.frames) {
                held |= st.buttons;
                if (f == st.frame) pressed |= st.buttons;
                if (st.blow) blow = true;
                if (st.puff) blow_sample = true;
                if (st.lid && f == st.frame) lid_frames_ = kLidFrames;
            }
        }
        lid_frame(frame, touching, tx, ty);
        if (s_.shot_request.exchange(false)) {
            std::error_code ec;
            fs::create_directories(s_.shot_dir, ec);
            shot((s_.shot_dir / ("shot-" + std::to_string(SDL_GetTicks()) + ".png")).string());
        }
        if (continue_ && f == 2) continue_ = false, s_.state_load = kResumeSlot;
        {   // The program's own saves.
            const bool hud = frame.hud_absent < 3 || rt_->video().renderer == ntr::Renderer::Software;  // (it cannot tell)
            const bool playing = s_.achievements.progress().valid && !s_.menu_paused.load() && !frame.veiled && !frame.dual_3d;
            const bool free = !save_slot_ && !load_slot_ && !s_.state_save.load() && !s_.state_load.load();
            const bool input = (held | pressed) != 0 || touching || direct.input;
            if (autosave_.frame(kFrameSeconds, input, playing, hud && free, double(s_.autosave_s.load()))) start_save(kAutoSlot);
        }
        // (one at a time: a load would end a save still waiting for its moment, and nobody would hear of it)
        if (!load_slot_)
            if (const int slot = s_.state_save.exchange(0)) start_save(slot);
        if (!save_slot_)
            if (const int slot = s_.state_load.exchange(0)) start_load(slot);
        ntr::set_mic_blow(blow);
        ntr::set_mic_sample(blow_sample);
        if (const uint32_t picker = ph::temple::frame([this](uint32_t a) { return rt_->peek32(a); }, live ? held | pressed : 0u))
            held &= ~picker, pressed &= ~picker;  // (the temple hall's floor picker takes L and R)
        shown_buttons_ = held | pressed;
        if (pause_step_.start) held |= ntr::KeyStart;  // (not `pressed`: that one waits for the game to read it, however late)
        rt_->set_buttons(held, pressed);
        if (touching)
            rt_->touch(std::clamp(tx, 0, kW - 1), std::clamp(ty, 0, kH - 1));
        else
            rt_->release_touch();

        // Benchmark (--unpaced --exit-after-frames N, e.g. with --continue): the time from frame 120 (the resume
        // state has loaded) to the last frame, in the log.
        if (exit_after_ && f == 120) bench_start_ns_ = SDL_GetTicksNS();
        if (exit_after_ && f >= exit_after_ && bench_start_ns_ && f > 120) {
            const double s = double(SDL_GetTicksNS() - bench_start_ns_) / 1e9;
            SDL_Log("bench: %llu frames in %.3f s = %.1f fps", (unsigned long long)(f - 120), s, double(f - 120) / s);
        }
        if (quit || (exit_after_ && f >= exit_after_)) return false;
        if (s_.paused.load() && resume_ && !s_.resume_done.load()) {
            // Android, going to the background (where the app may be killed): first the resume state, a frame or
            // two more of the game (not drawn, without input), then the wait below.
            if (!save_slot_ && !load_slot_) start_save(kResumeSlot);
            if (save_slot_ == kResumeSlot || load_slot_) {  // (a load under way: that first)
                pace();
                return !s_.quit.load();
            }
        }
        if (s_.paused.load()) {  // (Android: the window's surface goes in the background)
            if (gl_) gl_->release();
            while (s_.paused.load() && !s_.quit.load()) SDL_Delay(50);
            if (gl_ && !gl_->acquire()) {
                std::string error;
                if (gl_->recover(error)) {
                    std::fprintf(stderr, "video: Android GL context recovered; using software renderer for this run\n");
                    rt_->set_video(ntr::VideoSettings{});
                    s_.gpu_failed = true;
                } else {
                    std::fprintf(stderr, "video: could not recover Android GL context: %s\n", error.c_str());
                    s_.quit = true;
                }
            }
        }
        pace();
        return !s_.quit.load();
    }

    void on_audio(const int16_t* samples, size_t frames) override {
        if (!audio_ || unpaced_ || s_.fast_forward.load() || s_.menu_paused.load()) return;
        if (cushion_ >= 0) {  // (after the menu: as much sound waiting as before it, else the first frames stutter)
            const int have = SDL_GetAudioStreamQueued(audio_);
            if (const int want = std::clamp(cushion_ - have, 0, 48000 * 4 / 10) & ~3; want > 0) {
                const std::vector<uint8_t> silence(size_t(want), 0);
                SDL_PutAudioStreamData(audio_, silence.data(), want);
            }
            cushion_ = -1;
            fade_.restart();
        }
        // Keep at most ~100 ms queued: if the output falls behind (a hitch), drop rather than lag.
        if (SDL_GetAudioStreamQueued(audio_) > 48000 * 4 / 10) return;
        std::vector<int16_t> in;
        if (fade_.fading_in()) {
            in.assign(samples, samples + frames * 2);
            fade_.apply(in);
            samples = in.data();
        }
        fade_.played(samples, frames);
        SDL_PutAudioStreamData(audio_, samples, int(frames * 2 * sizeof(int16_t)));
    }

    void on_save(const uint8_t* data, size_t size) override {
        {
            std::lock_guard<std::mutex> lock(s_.save_mutex);
            s_.save.assign(data, data + size);
            s_.save_dirty = true;
        }
        // The game saved itself after a while of play: a resume state from before is older than the save now, and
        // continuing from it would go back before that save. (A save right at the start is not that.)
        if (frames_ > kResumeStaleFrames && !resume_cleared_) {
            resume_cleared_ = true;
            std::error_code ec;
            for (const char* ext : {"state", "png", "txt"}) fs::remove(slot_file(s_.state_dir, kResumeSlot, ext), ec);
            s_.states_version++;
        }
    }

    // (an autosave is made and written on a thread of its own: no hitch)
    void on_state_taken(std::function<std::vector<uint8_t>()> finish) override {
        if (save_slot_ != kAutoSlot) return on_state_saved(finish());
        save_slot_ = 0;
        if (resume_pending_) resume_pending_ = false, s_.state_save = kResumeSlot;  // (asked for during this one)
        if (writer_.joinable()) writer_.join();
        autosaved_at_ = SDL_GetTicks();
        writer_ = std::thread([this, finish = std::move(finish), picture = thumb_, when = now_text()] {
            const bool ok = write_autosave(s_.state_dir, finish(), picture, when);
            if (ok) s_.states_version++;
            std::fprintf(stderr, ok ? "state: autosaved\n" : "state: the autosave could not be written\n");
        });
    }
    void on_state_saved(std::vector<uint8_t> state) override {
        const int slot = save_slot_;
        save_slot_ = 0;
        if (!slot) return;
        if (slot == kResumeSlot) {
            // Quitting goes on, written or not. (The main thread ends the game only after this returns.)
            s_.resume_done = true;
            if (state.empty()) return (void)std::fprintf(stderr, "state: no moment for the resume state\n");
        }
        if (resume_pending_) resume_pending_ = false, s_.state_save = kResumeSlot;  // (asked for during this one)
        if (slot == kAutoSlot) return autosave_.failed(double(s_.autosave_s.load()));  // (no moment for it; taken: below)
        if (slot != kResumeSlot) autosave_.restart();
        if (state.empty()) return s_.say(ph::tr("Could not save now: try again in a moment",
                                                "No se pudo guardar ahora: intenta en un momento"));
        if (!write_file_atomic(slot_file(s_.state_dir, slot, "state"), state))
            return s_.say(ph::tr("Could not write slot ", "No se pudo escribir la ranura ") + std::to_string(slot));
        if (!thumb_.empty()) ph::write_png(slot_file(s_.state_dir, slot, "png").string(), thumb_.data(), kW, kH * 2);
        std::ofstream(slot_file(s_.state_dir, slot, "txt"), std::ios::trunc) << now_text() << "\n";
        s_.states_version++;
        if (slot == kResumeSlot) {
            resume_cleared_ = false;  // (a new one: the next cartridge save makes it old again)
            return (void)std::fprintf(stderr, "state: resume state written (for Continue)\n");
        }
        s_.say(ph::tr("Saved to slot ", "Guardado en la ranura ") + std::to_string(slot));
    }

    void on_state_loaded(bool ok, const std::string& error) override {
        const int slot = load_slot_;
        load_slot_ = 0;
        if (ok && save_slot_) {  // (a load ends a save still waiting for its moment, and on_state_saved does not come)
            if (save_slot_ == kResumeSlot || resume_pending_) s_.state_save = kResumeSlot;
            save_slot_ = 0, resume_pending_ = false;
        }
        if (ok) game_pause_.loaded();
        if (ok) autosave_.restart();
        if (ok) auto_settle_.loaded(), ph::direct::forget_chests();
        if (ok) ph::hd_text_reset();
        if (ok) s_.achievements.on_state_loaded();
        if (ok) s_.state_loaded = true;
        const std::string n = std::to_string(slot);
        if (slot > kAutoSlot)
            return s_.say(ok ? ph::tr("Autosave loaded", "Autoguardado cargado")
                             : ph::tr("Autosave not loaded: ", "Autoguardado no cargado: ") + error);
        if (slot == kResumeSlot)
            return s_.say(ok ? ph::tr("Continued from where you left off", "Continúas donde lo dejaste")
                             : ph::tr("Could not continue: ", "No se pudo continuar: ") + error);
        s_.say(ok ? ph::tr("Loaded slot ", "Ranura cargada: ") + n
                  : ph::tr("Slot ", "Ranura ") + n + ph::tr(" not loaded: ", " no cargada: ") + error);
    }

private:
    // The menu is open: the game waits here, its last picture drawn again and again under the menu, so that the menu,
    // the sea behind the screens and the settings that only change the picture stay live. It is let go by for a frame
    // at a time, without input or sound, when something needs the game to run: a save state being taken or loaded (at
    // the game's next moment), a renderer change (made between frames; a scene or two until the 3D shows it).
    void wait_for_menu(const ntr::Frame& frame) {
        bool waited = false;
        while (s_.menu_paused.load() && !s_.quit.load() && !s_.paused.load()) {
            if (!menu_waiting_) {
                menu_waiting_ = true;
                if (audio_ && cushion_ < 0) {  // (else: opened again before any sound of the game's was heard)
                    cushion_ = std::max(0, SDL_GetAudioStreamQueued(audio_));
                    const std::vector<int16_t> tail = fade_.tail();
                    if (cushion_ > 0)  // (nothing waiting -- fast-forward -- is silence already)
                        SDL_PutAudioStreamData(audio_, tail.data(), int(tail.size() * sizeof(int16_t)));
                }
            }
            if (save_slot_ || load_slot_ || resume_pending_ || s_.state_save.load() || s_.state_load.load()) break;
            if (pause_step_.run) break;
            if (menu_frames_ > 0) {
                menu_frames_--;
                break;
            }
            waited = true;
            pace();
            if (gl_) draw(frame, false, true);
        }
        if (!s_.menu_paused.load()) menu_waiting_ = false, menu_frames_ = 0;
        if (waited) fps_since_ = SDL_GetTicks(), fps_frames_ = 0;  // (the FPS counter: not the wait's)
        pause_waited_ = waited;
    }
    ph::AutoSave autosave_;
    std::thread writer_;          // of an autosave's files
    uint64_t autosaved_at_ = 0;   // when the last was taken (a small hourglass for a moment)
    ph::GamePause game_pause_;
    ph::GamePause::Step pause_step_{};
    bool pause_waited_ = false, veiled_ = false;
    std::vector<uint32_t> before_pause_;  // the picture from before the game's pause opened under the menu
    bool menu_waiting_ = false;  // this pause has begun (its sound cushion is noted)
    int menu_frames_ = 0;        // frames to let by
    int cushion_ = -1;           // bytes of sound that were waiting to be heard when the menu opened (-1: it did not)
    ph::SoundFade fade_;

    // A script's `menu` step (unattended tests).
    void script_menu(const ntr::Frame& frame, const ScriptStep& st) {
        if (!gl_) return;
        {
            std::lock_guard<std::mutex> lock(s_.view_mutex);
            s_.menu.open_at(st.menu_page);
            (st.menu_page == ph::kPagePause ? s_.menu.pause_item : s_.menu.selected) = st.menu_line;
            ph::ControlsPage& c = s_.menu.controls;
            c.tick(SDL_GetTicks());
            c.tab = st.controls_tab;
            c.on_tabs = st.menu_line < 0;
            if (c.tab == ph::ControlsPage::kAdvanced) c.row = std::max(1, st.menu_line), c.col = st.controls_pad ? ph::kPadSlot : 0;
            if (c.tab == ph::ControlsPage::kSimple) c.button = ph::Action(std::clamp(st.menu_line, 0, ph::kActionCount - 1));
            if (st.controls_ask) c.ask(c.tab == ph::ControlsPage::kAdvanced ? ph::Action(c.line(c.row, s_.controls.direct).what) : c.button,
                                       c.tab == ph::ControlsPage::kAdvanced ? c.col : -1);
            uint64_t held = 0;
            for (const ScriptStep& press : script_)
                if (frames_ >= press.frame && frames_ < press.frame + press.frames) held |= press.buttons;
            s_.actions = held;
        }
        s_.menu_paused = true;
        for (int i = 0; i < st.menu_redraws; i++) {
            if (i + 1 == st.menu_redraws && !st.winshot.empty()) gl_->capture(st.winshot);
            pace();
            draw(frame, false, true);
        }
        {
            std::lock_guard<std::mutex> lock(s_.view_mutex);
            s_.menu.open = false;
        }
        s_.menu_paused = false;
    }

    // Both screens as they are, at the DS's resolution whatever the renderer's.
    void thumb_of_now(std::vector<uint32_t>& out) {
        std::vector<uint32_t> pixels;
        int w = kW, h = kH * 2;
        screens(pixels, w, h);
        out.assign(size_t(kW) * kH * 2, 0xFF000000u);
        if (w <= 0 || h <= 0 || pixels.size() < size_t(w) * size_t(h)) return;
        for (int y = 0; y < kH * 2; y++)
            for (int x = 0; x < kW; x++)
                out[size_t(y) * kW + size_t(x)] = pixels[size_t(y * h / (kH * 2)) * size_t(w) + size_t(x * w / kW)];
    }

    // A save state of the frame being shown: its picture now, the state itself when the game gives a moment.
    void start_save(int slot) {
        if (save_slot_) {  // (one at a time; the resume state right after)
            if (slot == kResumeSlot) resume_pending_ = true;
            return;
        }
        const uint64_t began = SDL_GetTicksNS();
        if (game_pause_.ours() && !before_pause_.empty()) thumb_ = before_pause_;
        else thumb_of_now(thumb_);
        save_slot_ = slot;
        std::fprintf(stderr, "state: saving to slot %d (at the game's next moment; its picture took %.1f ms)\n", slot,
                     double(SDL_GetTicksNS() - began) / 1e6);
        rt_->request_save_state();
    }

    void start_load(int slot) {
        if (load_slot_) return;
        if (slot >= kAutoSlot && writer_.joinable()) writer_.join();  // (its files are moving)
        std::vector<uint8_t> data = read_file(slot_file(s_.state_dir, slot, "state"));
        if (data.empty())
            return s_.say(slot > kAutoSlot ? ph::tr("No such autosave any more", "Ese autoguardado ya no está") : slot == kResumeSlot ? std::string("Nothing to continue from")
                                              : "Slot " + std::to_string(slot) + " is empty");
        load_slot_ = slot;
        std::fprintf(stderr, "state: loading slot %d (%zu KB)\n", slot, data.size() / 1024);
        rt_->request_load_state(std::move(data));
    }

    // Both screens of the frame being shown, stacked (at the renderer's resolution).
    void screens(std::vector<uint32_t>& pixels, int& w, int& h) {
        if (gl_ && have_last_ && gl_->read_screens(last_, pixels, w, h)) return;
        std::lock_guard<std::mutex> lock(s_.frame_mutex);
        pixels = s_.frame;
        w = kW, h = kH * 2;
    }

    // Both screens of the frame being shown, stacked, as a PNG (at the renderer's resolution).
    void shot(const std::string& path) {
        std::vector<uint32_t> pixels;
        int w = kW, h = kH * 2;
        screens(pixels, w, h);
        if (!ph::write_png(path, pixels.data(), w, h)) std::fprintf(stderr, "screenshot: cannot write %s\n", path.c_str());
    }

    // Shows the frame (and the FPS counter, a note, the PC's menu) and applies a renderer change asked for in the menu.
    // `again`: the same frame, while the menu holds the game.
    void draw(const ntr::Frame& frame, bool count_game_frame = true, bool again = false) {
        Settings view;
        ph::Menu menu;
        ph::Controls controls;
        bool video_dirty;
        {
            std::lock_guard<std::mutex> lock(s_.view_mutex);
            view = s_.view;
            menu = s_.menu;
            controls = s_.controls;
            video_dirty = s_.video_dirty;
            s_.video_dirty = false;
        }
        controls_now_ = controls;
        if (video_dirty) {
            menu_frames_ = 12;  // (what a menu lets by for it: the change, and the 3D's next scenes)
            const ntr::VideoSettings vs = video_for(view);
            ph::set_wide_extra(vs.wide_extra);
            rt_->set_video(vs);
            video_asked_ = frames_;
        }
        if (!gl_->can_display(frame)) {
            if (!s_.gpu_failed.exchange(true)) {
                std::fprintf(stderr, "video: Android renderer resources were lost; using software renderer for this run\n");
                rt_->set_video(ntr::VideoSettings{});
            }
            return;
        }
        // A GPU renderer that could not start falls back to software: say so in the menu. (The runtime switches
        // between frames, so until a couple of frames after a change it still reports the renderer it had.)
        if (view.gpu && rt_->video().renderer == ntr::Renderer::Software && frames_ > video_asked_ + 2)
            s_.gpu_failed = true;
        if (frames_ > video_asked_ + 2)
            s_.compute_failed = view.gpu && view.compute && rt_->video().renderer == ntr::Renderer::OpenGL;

        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        if (script_w_ > 0) w = script_w_, h = script_h_;
        gl_->begin(w, h);
        if (view.layout == Layout::Auto && !again) settle_auto_view(frame);
        const bool decorated = view.decorated();
        // The wide picture's extra pixels. (0 until the renderer has made the change; with both screens in 3D, each is
        // wide in one frame of two: they stay 4:3, and so do the console's.)
        const int wide_extra = view.wide && !frame.dual_3d ? frame.wide_extra : 0;
        const ph::Views v = ph::views_for(float(w), float(h), view.layout, s_.auto_view(), view.stretch, wide_extra,
                                          frame.wide_layer, decorated, view.console(), view.always_both());
        menu.screen = ph::pause_place(v);
        menu.touch = v.bottom_shown ? v.bottom : ph::Rect{};
        menu.veiled = frame.veiled;
        const int extra = v.console >= 0 ? 0 : wide_extra;
        rt_->set_hud_inside(v.console >= 0);
        if (clock_live_ && view.clock != clock_chosen_) rt_->set_clock(clock_chosen_ = view.clock);
        s_.wide_extra = extra;
        s_.wide_layer = frame.wide_layer;
        std::array<ph::HudMove, 32> frame_hud{};
        int frame_hud_count = 0;
        {
            std::lock_guard<std::mutex> lock(s_.hud_mutex);
            s_.hud_count = extra ? frame.hud_moves : 0;
            frame_hud_count = s_.hud_count;
            for (int i = 0; i < s_.hud_count; i++) {
                const auto& m = frame.hud_move[i];
                s_.hud[size_t(i)] = {m.x0, m.y0, m.x1, m.y1, m.dx};
                frame_hud[size_t(i)] = s_.hud[size_t(i)];
            }
        }
        turn_sand();
        const bool covered = menu.open && menu.page == ph::kPageControls;  // (the whole window: nothing of the game's shows)
        if (decorated && !covered) gl_->night_sea(float(SDL_GetTicks()) / 1000.0f);
        const ph::FrameColor& color = ph::kFrameColors[std::clamp(view.frame_color, 0, ph::kFrameColorCount - 1)];
        if (covered) {}
        else if (v.console >= 0) draw_console(v, view.frame_color);
        else if (decorated) draw_decor(v, float(h), color);
        // (the small screen last, over the big one when it sits in its corner, framed)
        for (const int layer : {v.small_layer == 0 ? 1 : 0, v.small_layer == 0 ? 0 : 1}) {
            if (!(layer == 0 ? v.top_shown : v.bottom_shown) || covered) continue;
            const ph::Rect& r = layer == 0 ? v.top : v.bottom;
            if (layer == v.small_layer && !decorated) {
                const float b = std::max(2.0f, float(h) * 0.003f);
                gl_->fill({r.x - b, r.y - b, r.w + 2 * b, r.h + 2 * b}, 0xFF8AB4FF);
            }
            gl_->screen(frame, layer, r, view.smooth, extra > 0);
            const bool wide = extra > 0 && frame.wide_layer == layer;
            gl_->draw_hd_text(layer, r, wide ? extra : 0, wide ? frame_hud.data() : nullptr, wide ? frame_hud_count : 0);
        }
        draw_chests(frame, v);
        draw_item_keys(frame, v, controls);
        // The minimap: the screen not shown, small, where the phone's pad put it (ph::pad::map_*), like a game's
        // corner map. The same picture as that screen would show, kept to its own shape inside the rectangle.
        // (Hidden while the game shows no HUD for half a second: cutscenes. DsPad hides its frame too.)
        ph::pad::map_hidden.store(frame.hud_absent >= 30);
        if (v.top_shown != v.bottom_shown && ph::pad::map_w.load() > 0 && ph::pad::map_h.load() > 0 && frame.hud_absent < 30) {
            const int layer = v.top_shown ? 1 : 0;
            const int layer_extra = layer == frame.wide_layer ? extra : 0;
            const float aspect = (256.0f + 2.0f * float(layer_extra)) / 192.0f;
            const float bx = float(ph::pad::map_x.load()), by = float(ph::pad::map_y.load());
            const float bw = float(ph::pad::map_w.load()), bh = float(ph::pad::map_h.load());
            ph::Rect r{bx, by, bw, bh};
            if (bw / bh > aspect) r.w = bh * aspect, r.x = bx;  // (anchored to the corner it sits in: left and bottom)
            else r.h = bw / aspect, r.y = by + bh - r.h;
            // A text box under it (dialogue, a choice): the minimap goes up, just above the highest such box.
            {
                const ph::Rect& main_r = v.top_shown ? v.top : v.bottom;
                const int main_layer = v.top_shown ? 0 : 1;
                const int main_extra = main_layer == frame.wide_layer ? extra : 0;
                const float mx = main_r.w / (256.0f + 2.0f * float(main_extra)), my = main_r.h / 192.0f;
                std::vector<ph::TextBox> boxes;
                ph::text_boxes(main_layer, boxes);
                float bottom = r.y + r.h;
                for (const ph::TextBox& b : boxes) {
                    const float x0 = main_r.x + (b.x0 + float(main_extra)) * mx, x1 = main_r.x + (b.x1 + float(main_extra)) * mx;
                    const float y0 = main_r.y + b.y0 * my, y1 = main_r.y + b.y1 * my;
                    if (x0 < r.x + r.w && x1 > r.x && y0 < bottom && y1 > r.y) bottom = std::min(bottom, y0 - 6.0f);
                }
                const float dy = std::min(0.0f, std::max(bottom - r.h, 0.0f) - r.y);
                r.y += dy;
                ph::pad::map_dy.store(int(std::lround(dy)));
            }
            gl_->screen(frame, layer, r, view.smooth, extra > 0);
            gl_->draw_hd_text(layer, r, layer_extra, layer_extra ? frame_hud.data() : nullptr, layer_extra ? frame_hud_count : 0);
        }
        if (lock_now_.on && v.bottom_shown && !menu.open) {  // what Link is locked on to: an arrow over it, as a pixel one
            const ph::Rect& r = v.bottom;
            const float e = frame.wide_layer == 1 ? float(extra) : 0.0f, k = r.h / 192.0f, n = std::max(1.0f, std::round(k));
            const float px = std::round(r.x + (lock_now_.x + e + 0.5f) / (256.0f + 2.0f * e) * r.w);
            const float bob = std::round(std::sin(float(SDL_GetTicks() % 100000) * 0.008f) * 1.5f) * n;
            const float py = std::clamp(std::round(r.y + lock_now_.y * k) - 9.0f * n + bob, r.y, r.y + r.h - 9.0f * n);
            static constexpr int kHalf[] = {5, 5, 4, 3, 2, 1, 0};  // (its rows, from above: pixels at each side of the middle one)
            if (px > r.x + 6.0f * n && px < r.x + r.w - 6.0f * n) {
                for (int i = 0; i < 7; i++) gl_->fill({px - float(kHalf[i] + 1) * n, py + float(i - 1) * n, float(2 * kHalf[i] + 3) * n, 3.0f * n}, 0xFF3A1A08u);
                for (int i = 0; i < 7; i++)
                    gl_->fill({px - float(kHalf[i]) * n, py + float(i) * n, float(2 * kHalf[i] + 1) * n, n}, i < 2 ? 0xFFFFE88Cu : i < 4 ? 0xFFFFC838u : 0xFFE89018u);
            }
        }
        if (v.bottom_shown && !menu.open) {  // the new controls' stylus: the game's own
            const ph::Rect& r = v.bottom;
            const float e = frame.wide_layer == 1 ? float(extra) : 0.0f, k = r.h / 192.0f;
            const auto at_x = [&](float x) { return r.x + (x + e + 0.5f) / (256.0f + 2.0f * e) * r.w; };
            const auto at_y = [&](float y) { return r.y + (y + 0.5f) * k; };
            if (pointer_now_.shown) draw_pen(at_x(pointer_now_.x), at_y(pointer_now_.y), k, pointer_now_.touching);
            int lx = 0, ly = 0;
            uint16_t facing = 0;
            if (ph::direct::rubbing() && ph::direct::link_at(lx, ly, facing)) draw_rub(at_x(float(lx)), at_y(float(ly) - 14.0f), k, s_.pad_play.load());
            if (const int ask = fish_ask_.load(); ask != 0) draw_fish(r, k, ask == int(ph::FishSticks::Ask::Wind));
        }
        // Frames per second: the game's frames shown, counted over a second.
        if (count_game_frame) fps_frames_++;
        if (count_game_frame) if (const uint64_t now = SDL_GetTicks(); now - fps_since_ >= 1000) {
            ph::pad::game_fps10 = int(fps_frames_ * 10000 / (now - fps_since_));
            fps_frames_ = 0;
            fps_since_ = now;
        }
        const float ui = std::max(1.0f, SDL_GetWindowDisplayScale(window_));
        if (ph::pad::fps.load()) {  // (the PC menu, F4 and the phone menu all set it)
            char text[16];
            std::snprintf(text, sizeof text, "%d.%d", ph::pad::game_fps10.load() / 10, ph::pad::game_fps10.load() % 10);
            // In a corner of the picture (not of the window: on the phone its bars hold the controls).
            ph::Rect pic = v.top_shown ? v.top : v.bottom;
            if (v.top_shown && v.bottom_shown) {
                const float x1 = std::max(v.top.x + v.top.w, v.bottom.x + v.bottom.w);
                const float y1 = std::max(v.top.y + v.top.h, v.bottom.y + v.bottom.h);
                pic.x = std::min(v.top.x, v.bottom.x), pic.y = std::min(v.top.y, v.bottom.y);
                pic.w = x1 - pic.x, pic.h = y1 - pic.y;
            }
            const float size = 12 * ui, bw = size * float(std::strlen(text)) + 8 * ui, bh = size + 8 * ui;
            const int corner = ph::pad::fps_corner.load();
            const float bx = (corner & 1) ? pic.x + pic.w - bw - 4 * ui : pic.x + 4 * ui;
            const float by = (corner & 2) ? pic.y + pic.h - bh - 4 * ui : pic.y + 4 * ui;
            gl_->fill({bx, by, bw, bh}, 0xA0000000);
            gl_->text(bx + 4 * ui, by + 4 * ui, size, text, 0xFFFFFFFF);
        }
        if (const std::string pick = ph::temple::picker_text(); !pick.empty()) {  // the lobby's floor picker
            const ph::Rect pic = v.top_shown ? v.top : v.bottom;
            const float size = 14 * ui, tw = size * float(pick.size());
            const float x = pic.x + std::max(4 * ui, (pic.w - tw) / 2), y = pic.y + 28 * ui;
            gl_->fill({x - 8 * ui, y - 8 * ui, tw + 16 * ui, size + 16 * ui}, 0xC0000000);
            gl_->text(x, y, size, pick, 0xFFFFFFFF);
        }
        const auto draw_note = [&] {
            const std::string note = s_.current_note();  // "Saved to slot 3"
            if (note.empty()) return;
            const float size = 12 * ui, tw = size * float(note.size());
            const float x = std::max(4 * ui, (float(w) - tw) / 2);
            gl_->fill({x - 8 * ui, float(h) - size - 28 * ui, tw + 16 * ui, size + 16 * ui}, 0xC0000000);
            gl_->text(x, float(h) - size - 20 * ui, size, note, 0xFFFFFFFF);
        };
        if (!covered) draw_note();
        if (!menu.open) draw_autosaved(w, h, ui);
#ifndef __ANDROID__
        if (!menu.open) draw_lid(v), draw_hints(frame, v);
#endif
        s_.achievements.draw_toast(*gl_, w, h, ui, SDL_GetTicks());
#ifndef __ANDROID__
        if (menu.open) {
            // The slots' pictures, read again when a slot changed.
            if (const int version = s_.states_version.load(); version != thumbs_version_) {
                thumbs_version_ = version;
                times_ = slot_times(s_.state_dir);
                resume_time_ = resume_time(s_.state_dir);
                auto_times_ = auto_times(s_.state_dir);
                for (int i = 0; i < ph::kStateCards; i++) {
                    std::vector<uint32_t> px;
                    int tw = 0, th = 0;
                    const bool slot = i < kSlots;
                    if ((slot ? times_[size_t(i)] : auto_times_[size_t(i - kSlots)]).empty()) continue;
                    if (ph::read_png(slot_file(s_.state_dir, slot ? i + 1 : kAutoSlot + 1 + i - kSlots, "png").string(), px, tw, th) &&
                        tw == kW && th == kH * 2)
                        gl_->set_thumbnail(i, px.data());
                }
            }
            ph::MenuState ms{view.layout, view.gpu, view.scale, view.smooth, view.fps, view.fullscreen, s_.gpu_failed.load(),
                             view.slot, times_};
            ms.fps_corner = view.fps_corner;
            ms.stretch = view.stretch;
            ms.resume_time = resume_time_;
            ms.auto_time = auto_times_;
            ms.autosave = view.autosave;
            ms.stick = view.stick;
            ms.wide = view.wide;
            ms.textures = view.textures;
            ms.fixes = view.fixes;
            ms.compute = view.compute;
            ms.language = view.language;
            ms.europe = s_.europe;
            ms.hd_text = view.hd_text;
            ms.interp = view.interp;
            ms.vsync = view.vsync;
            ms.frame = view.frame;
            ms.ds_model = view.ds_model;
            ms.frame_color = view.frame_color;
            ms.mouse = int(view.mouse);
            ms.controls = controls;
            if (menu.page == ph::kPageTrophies) ms.achievements = s_.achievements.snapshot();
            const int layer = view.layout == Layout::Top ? 0
                              : view.layout == Layout::Auto && s_.auto_view().mode != ph::AutoView::Stacked && s_.auto_view().mode != ph::AutoView::Split
                                  ? s_.auto_view().main : 1;  // the screen the player looks at
            ph::MenuArt art;
            art.now = SDL_GetTicks();
            art.seconds = float(art.now % 3600000) / 1000.0f;
            art.held = s_.actions.load();
            art.device = s_.device.load();
            if (s_.showcase.rects.size() >= size_t(kShowcaseSprites))
                art.fairy = {s_.showcase.rects[kShFairy0], s_.showcase.rects[kShFairy0 + 1]};
            menu.draw(*gl_, ms, float(w), float(h), ui, float(ph::pad::game_fps10.load()) / 10.0f, art,
                      [&](int slot, const ph::Rect& r) { gl_->thumbnail(slot, layer, r); });
            if (covered) draw_note();  // (over that page)
        }
#else
        (void)menu;
#endif
        if (const bool v = s_.vsync.load(); v != vsync_applied_) gl_->set_vsync(v), vsync_applied_ = v;  // (the menu)
        gl_->end();
    }
    bool vsync_applied_ = true;  // (game_thread turns it on with the setting before the first frame)

    // Layout::Auto: what the game shows this frame, and whether the layout changes for it (auto_settle.hpp).
    void settle_auto_view(const ntr::Frame& f) {
        ph::AutoSettle::Seen seen{f.dual_3d, f.other_blank, f.engine_a_top, f.top != nullptr, int(f.hud_absent)};
        seen.two_views = two_pictures_.frame(f.dual_3d, f.engine_a_top, [this] { return two_views(); });
        if (!auto_settle_.frame(seen)) return;
        const ph::AutoView& v = auto_settle_.now();
        std::fprintf(stderr, "layout: auto -> %s (main %s)\n",
                     v.mode == ph::AutoView::Single    ? "single"
                     : v.mode == ph::AutoView::Stacked ? "stacked"
                     : v.mode == ph::AutoView::Split   ? "split"
                                                       : "big+small",
                     v.main == 0 ? "top" : "bottom");
        s_.auto_main = v.main;
        s_.auto_mode = int(v.mode);
        s_.auto_swapped = false;  // (a new situation: its big screen again)
    }
    // Both screens in 3D, the game's two cameras each in its own place. In the field: a shop's counter and the like are screens
    // of their own (kScreenMode), which go together.
    bool two_views() const {
        if (!rt_) return false;
        const uint32_t mode = rt_->peek32(kScreenMode), scene = rt_->peek32(0x027E0F64);
        if ((mode != 1 && mode != 55 && mode != 59) || scene < 0x02000000u || scene >= 0x02400000u) return false;
        ph::Camera cameras[2];
        for (uint32_t i = 0; i < 2; i++) {
            const uint32_t camera = rt_->peek32(scene + 4 + 4 * i);
            if (camera < 0x02000000u || camera >= 0x02400000u) return false;
            for (uint32_t k = 0; k < 12; k++) cameras[i].m[k] = int32_t(rt_->peek32(camera + 0x1C + 4 * k));
        }
        return !ph::one_picture(cameras[0], cameras[1]);
    }
    ph::TwoPictures two_pictures_;
    ph::AutoSettle auto_settle_;

    // The stylus, its tip (the picture's lower left) at (x, y): on the screen while it touches, else over it with its shadow.
    // `k`: a DS pixel.
    void draw_pen(float x, float y, float k, bool touching) {
        const float n = std::max(1.0f, std::round(k)), lift = touching ? 0.0f : (3.0f + std::round(std::sin(float(SDL_GetTicks() % 100000) * 0.005f))) * n;
        x = std::round(x), y = std::round(y);
        const ph::SpriteRect src = s_.showcase.rects.size() >= size_t(kShowcaseSprites) ? s_.showcase.rects[kShPen] : ph::SpriteRect{};
        if (touching) {  // (a ring, as it is put down)
            if (pen_down_ == 0) pen_down_ = SDL_GetTicks();
            const float t = float(SDL_GetTicks() - pen_down_) / 260.0f;
            if (t < 1.0f) gl_->soft_shadow({x - n, y - n, 2 * n, 2 * n}, (4.0f + 12.0f * t) * n, (uint32_t((1.0f - t) * 170.0f) << 24) | 0xFFF0BEu);
        } else {
            pen_down_ = 0;
            gl_->soft_shadow({x - n, y - n, 2 * n, 2 * n}, 4.0f * n, 0x90000000);
            gl_->fill({x - n, y - n, 2 * n, 2 * n}, 0xB0FFF0BE);  // (where it would touch)
        }
        if (src.w <= 0) return gl_->diamond(x, y - lift, (touching ? 4.0f : 6.0f) * n, touching ? 0xFFFFF0BEu : 0xFFD6B468u, 0xFF3A2C10u);
        gl_->sprite(src, {x - 1.5f * n + lift * 0.5f, y - (float(src.h) - 1.5f) * n - lift, float(src.w) * n, float(src.h) * n}, false, 0);
    }
    uint64_t pen_down_ = 0;

    // Something holds Link: the pen rubs over him, and under it what to move (a gamepad's two sticks).
    // The fishing rod's sticks, in the touch screen's corner (bottom, right): the left one goes round (the reel), the right
    // one down (the pull); the one the gauge asks for is lit, the other faint.
    void draw_fish(const ph::Rect& r, float k, bool wind) {
        const float n = std::max(1.0f, std::round(k)), t = float(SDL_GetTicks() % 1000000) * 0.001f;
        const float cy = std::round(r.y + r.h - 22.0f * n);
        const auto disc = [&](float cx, float y, float half, uint32_t argb) {  // (of pixels)
            for (float row = -half; row <= half; row += 1.0f) {
                const float w = std::floor(std::sqrt(std::max(0.0f, half * half + half * 0.8f - row * row)));
                gl_->fill({cx - w * n, y + row * n, (2 * w + 1) * n, n}, argb);
            }
        };
        const auto faint = [](uint32_t argb, bool lit) { return lit ? argb : (argb & 0x00FFFFFFu) | (((argb >> 24) * 2 / 5) << 24); };
        for (const bool left : {true, false}) {
            const bool lit = left == wind;
            const float cx = std::round(r.x + r.w - (left ? 56.0f : 21.0f) * n);
            float dx = 0, dy = 0;
            if (left) dx = std::round(std::cos(t * 7.0f) * 4.0f), dy = std::round(std::sin(t * 7.0f) * 4.0f);  // (round and round)
            else dy = std::round(std::fmod(t * 1.6f, 1.0f) * 5.0f);  // (down, again and again)
            disc(cx, cy, 14, faint(0xC0060C1C, lit)), disc(cx, cy, 13, faint(0xE01C2C4E, lit));
            disc(cx + dx * n, cy + dy * n, 6, faint(0xFF3A2C10, lit)), disc(cx + dx * n, cy + dy * n, 5, faint(lit ? 0xFFFFD45Cu : 0xFFD6B468u, lit));
            // (its letter, at its upper left: L, R; three by five pixels, two to a pixel)
            static constexpr uint8_t kL[5] = {4, 4, 4, 4, 7}, kR[5] = {6, 5, 6, 5, 5};
            const uint8_t* rows = left ? kL : kR;
            const float m = 2.0f * n, lx0 = cx - 17.0f * n, ly0 = cy - 17.0f * n;
            for (int row = 0; row < 5; row++)
                for (int col = 0; col < 3; col++)
                    if (rows[row] & (4 >> col)) {
                        gl_->fill({lx0 + float(col) * m - n, ly0 + float(row) * m - n, m + 2 * n, m + 2 * n}, faint(0xE0101828, lit));
                    }
            for (int row = 0; row < 5; row++)
                for (int col = 0; col < 3; col++)
                    if (rows[row] & (4 >> col)) gl_->fill({lx0 + float(col) * m, ly0 + float(row) * m, m, m}, faint(0xFFFFFFFFu, lit));
        }
    }

    void draw_rub(float x, float y, float k, bool pad) {
        const float n = std::max(1.0f, std::round(k)), t = float(SDL_GetTicks() % 1000000) * 0.001f;
        const float swing = std::sin(t * 17.0f), reach = 24.0f * n;
        for (int i = 0; i < 7; i++) {  // (the strokes it leaves)
            const float u = float(i) / 6.0f, back = std::sin(t * 17.0f - 0.5f - u * 2.2f);
            const float w = (6.0f - 4.0f * u) * n;
            gl_->fill({std::round(x + back * reach - w / 2), std::round(y + (6.0f - 5.0f * u) * n), w, 2.0f * n}, (uint32_t(190.0f * (1.0f - u)) << 24) | 0xFFF0BEu);
        }
        draw_pen(x + swing * reach, y + 6.0f * n, k, true);
        if (!pad) return;
        for (const float side : {-1.0f, 1.0f}) {
            const float cx = std::round(x + side * 16.0f * n), cy = std::round(y + 44.0f * n), dx = std::round(swing * 4.0f) * n;
            const auto disc = [&](float px, float half, uint32_t argb) {  // (of pixels)
                for (float row = -half; row <= half; row += 1.0f) {
                    const float w = std::floor(std::sqrt(std::max(0.0f, half * half + half * 0.8f - row * row)));
                    gl_->fill({px - w * n, cy + row * n, (2 * w + 1) * n, n}, argb);
                }
            };
            disc(cx, 9, 0xC0060C1C), disc(cx, 8, 0xE01C2C4E);
            disc(cx + dx, 5, 0xFF3A2C10), disc(cx + dx, 4, 0xFFD6B468);
        }
    }

    // Both screens in the console (its buttons go down with the player's), lifted off the sea by its shadow.
    void draw_console(const ph::Views& v, int color) {
        const ph::console::Model& c = ph::console::kModels[v.console];
        const float k = v.body.w / c.w, hinge = (c.top + 192 + c.bottom) / 2;
        // (the lid and the base each, as the sea shows between them beside the hinge)
        for (const auto& [y, h] : {std::pair{0.0f, hinge - 10}, std::pair{hinge + 12, c.h - hinge - 12}})
            gl_->soft_shadow({v.body.x + 14 * k, v.body.y + (y + 18) * k, v.body.w - 28 * k, (h - 18) * k}, 22.0f * k, 0x90000000);
        gl_->console(v.body, v.console, color, shown_buttons_);
    }

    // The decorated frame, "Mar de noche", over the night sea (its waves drifting slowly): each shown
    // screen lifted by a soft shadow and framed by two golden lines with a diamond at each corner, and a compass rose in
    // the small screen's strip under it when there is room. Sizes follow the window (designed at 900 pixels high).
    void draw_decor(const ph::Views& v, float win_h, const ph::FrameColor& color) {
        const float u = win_h / 900.0f;
        // Stacked (one tall picture): one frame round both screens, none across the seam between them.
        std::vector<std::pair<ph::Rect, bool>> boxes;  // (box, small)
        if (v.top_shown && v.bottom_shown && v.small_layer < 0 && std::abs(v.bottom.y - (v.top.y + v.top.h)) < 2.0f) {
            const float x0 = std::min(v.top.x, v.bottom.x), y0 = std::min(v.top.y, v.bottom.y);
            const float x1 = std::max(v.top.x + v.top.w, v.bottom.x + v.bottom.w);
            const float y1 = std::max(v.top.y + v.top.h, v.bottom.y + v.bottom.h);
            boxes.push_back({{x0, y0, x1 - x0, y1 - y0}, false});
        } else {
            if (v.top_shown) boxes.push_back({v.top, v.small_layer == 0});
            if (v.bottom_shown) boxes.push_back({v.bottom, v.small_layer == 1});
        }
        for (const auto& [r, small] : boxes) {
            gl_->soft_shadow(r, 24.0f * u, 0xC8000000);
            gl_->gold_frame(r, (small ? 7.0f : 10.0f) * u, (small ? 7.0f : 9.0f) * u, u, color.light, color.deep);
        }
        if (v.small_layer >= 0) {  // under the small screen: the showcase of what the player has, else the rose
            const ph::Rect& s = v.small_layer == 0 ? v.top : v.bottom;
            const ph::Rect& b = v.small_layer == 0 ? v.bottom : v.top;
            const ph::Rect panel{s.x, s.y + s.h + 34.0f * u, s.w, (b.y + b.h) - (s.y + s.h + 34.0f * u)};
            if (!draw_showcase(panel, u, color.deep)) {
                const float room = (b.y + b.h) - (s.y + s.h) - 40.0f * u;
                const float radius = std::min(s.w * 0.26f, room / 2.4f);
                if (radius > 24.0f * u)
                    gl_->compass(s.x + s.w / 2, s.y + s.h + 40.0f * u + room / 2, radius, color.light, color.deep);
            }
        }
    }

    // An autosave was taken: the hourglass for a moment, small, at the bottom of the window.
    void draw_autosaved(int w, int h, float ui) {
        constexpr float kShown = 1800;
        const float t = autosaved_at_ ? float(SDL_GetTicks() - autosaved_at_) / kShown : 1.0f;
        if (t >= 1.0f || s_.showcase.rects.size() < size_t(kShowcaseSprites)) return;
        const ph::SpriteRect& src = s_.showcase.rects[glass_.ok() ? kShHourglass : kShHourglassMid];
        if (src.w <= 0) return;
        const float alpha = std::min({1.0f, t * 7.0f, (1.0f - t) * 4.0f});
        const float k = std::max(1.0f, std::round(ui * 0.75f)), sw = float(src.w) * k * 0.5f, sh = float(src.h) * k * 0.5f;
        const ph::Rect at{std::round((float(w) - sw) / 2), std::round(float(h) - sh - 14.0f * ui), sw, sh};
        gl_->soft_shadow({at.x + sw * 0.2f, at.y + sh * 0.2f, sw * 0.6f, sh * 0.6f}, sh * 0.45f, uint32_t(alpha * 150.0f) << 24);
        gl_->sprite(src, at, false, 0, alpha);
    }

    // The Phantom Hourglass's picture with its sand where the time is, falling while it goes.
    void turn_sand() {
        const ph::SpriteAtlas& atlas = s_.showcase;
        if (!glass_tried_ && atlas.rects.size() >= size_t(kShowcaseSprites)) {
            glass_tried_ = true;
            if (!glass_.build(atlas, atlas.rects[kShHourglassLow], atlas.rects[kShHourglassFull]))
                std::fprintf(stderr, "showcase: the hourglass's sand cannot be told from its glass; as it is\n");
        }
        if (!glass_.ok()) return;
        const ph::Achievements::Progress p = s_.achievements.progress();
        const ph::SandMotion::Look look = sand_.frame(p.sand_left, p.sand_frames, SDL_GetTicks());
        const int step = look.falls ? int(SDL_GetTicks() / 90 % 1000000) : -1, grains = glass_.grains_above(look.above);
        glass_turn_ = 3.14159265f * look.turn;
        if (step == glass_step_ && grains == glass_grains_) return;
        glass_step_ = step, glass_grains_ = grains;
        gl_->update_sprite(atlas.rects[kShHourglass], glass_.picture(look.above, step, look.falls).data());
    }

    // The showcase (decorated frame, under the small screen): the game's own sprites, read from the ROM (showcase
    // refs in main(): the Phantom Hourglass with its sand, the sword and the shield beside it; the three pure metals
    // and the keys, the spirits and their gems; the eight treasures; the field items), each in its colours with a soft
    // golden glow once the player has it, a dark blue silhouette before; a brief brighter glow when one is newly
    // obtained. Laid out at 360 x 450 pixels and scaled to the strip. False (nothing drawn) before the game has been in
    // Adventure or without the sprites.
    bool draw_showcase(const ph::Rect& panel, float u, uint32_t line) {
        const ph::Achievements::Progress p = s_.achievements.progress();
        const ph::SpriteAtlas& atlas = s_.showcase;
        if (!p.valid || atlas.rects.size() < size_t(kShowcaseSprites)) return false;
        const float k = std::min(panel.w / 360.0f, panel.h / 450.0f);
        if (k * 360.0f < 120.0f) return false;  // (too small to read)
        constexpr uint32_t kSilhouette = 0xE61C2C4E, kPanel = 0xC00A1224;
        const float pw = 360.0f * k, ph_ = 450.0f * k;
        const float left = panel.x + (panel.w - pw) / 2, top = panel.y;
        gl_->fill({left, top, pw, ph_}, kPanel);
        const float t = std::max(1.0f, u);
        gl_->fill({left, top, pw, t}, line);
        gl_->fill({left, top + ph_ - t, pw, t}, line);
        gl_->fill({left, top, t, ph_}, line);
        gl_->fill({left + pw - t, top, t, ph_}, line);
        const uint64_t now = SDL_GetTicks();
        // A sprite's pixel: whole, where that is near enough (hardly larger: the layout has no room for it).
        const auto whole = [](float s) {
            const float r = std::max(1.0f, std::round(s));
            return (r <= s ? s - r < 0.25f : r - s < 0.05f) ? r : s;
        };
        const float pixel = whole(k * 1.56f);
        // (cx, cy: in the layout's pixels)
        const auto item = [&](int index, float cx, float cy, bool got) {
            const ph::SpriteRect& src = atlas.rects[size_t(index)];
            if (src.w <= 0) return;
            const float w = float(src.w) * pixel, h = float(src.h) * pixel;
            const ph::Rect dst{std::round(left + cx * k - w / 2), std::round(top + cy * k - h / 2), w, h};
            // (a newly obtained one: a brighter glow fading over a second and a half)
            uint64_t& since = showcase_got_[size_t(index)];
            if (got && since == 0) since = showcase_seen_ ? now : 1;
            if (!got) since = 0;
            if (got) {
                const float fresh = since > 1 ? std::max(0.0f, 1.0f - float(now - since) / 1500.0f) : 0.0f;
                const uint32_t a = uint32_t(std::min(255.0f, 96.0f + 159.0f * fresh));
                gl_->soft_shadow({dst.x + w * 0.25f, dst.y + h * 0.25f, w * 0.5f, h * 0.5f}, std::max(w, h) * 0.45f,
                                 (a << 24) | 0xFFE196u);
            }
            gl_->sprite(src, dst, !got, kSilhouette, 1.0f, index == kShHourglass ? glass_turn_ : 0.0f);
        };
        const auto text = [&](float cx, float cy, const std::string& what, uint32_t argb, float at_most) {
            float scale = pixel;
            scale = std::min(scale, scale * at_most * k / std::max(1.0f, gl_->rom_text_width(scale, what)));
            const float x = std::round(left + cx * k - gl_->rom_text_width(scale, what) / 2), y = std::round(top + cy * k - 8.0f * scale);
            gl_->rom_text(x + scale * 0.5f, y + scale * 0.75f, scale, what, 0xB0000000);
            gl_->rom_text(x, y, scale, what, argb);
        };
        const auto rule = [&](float y) { gl_->fill({left + 20 * k, std::round(top + y * k), pw - 40 * k, t}, line); };
        // The Phantom Hourglass with its sand, and how long that is; the sword (the Phantom Sword once there) and the
        // shield beside it.
        const bool hourglass = (p.item_flags[1] & 1u) != 0, phantom = (p.item_flags[1] & 0x20u) != 0;
        const float sand = float(p.sand_frames) / 90000.0f;
        item(glass_.ok() ? kShHourglass : sand >= 0.66f ? kShHourglassFull : sand >= 0.33f ? kShHourglassMid : kShHourglassLow,
             180, 76, hourglass);
        if (hourglass && p.sand_frames)
            text(180, 157, ph::sand_clock(std::min(p.sand_left, p.sand_frames)) + " / " + ph::sand_clock(p.sand_frames), 0xFFF0E3BC, 200);
        item(phantom ? kShPhantomSword : kShSword, 62, 76, (p.item_flags[0] & 1u) != 0 || phantom);
        item(kShShield, 298, 76, (p.item_flags[0] & 2u) != 0);
        // The rupees, under the sword.
        item(kShRupee, 38, 133, true);
        text(82, 134, std::to_string(p.rupees), 0xFFF0E3BC, 62);
        rule(177);
        // The pure metals (red, blue, green), the spirits (power, wisdom, courage), the keys (sun, ghost, King's), and
        // the spirits' gems with their counts.
        const uint8_t metals[3] = {0x40, 0x20, 0x80};
        static const int kSpiritBits[3] = {21, 22, 20}, kKeyBits[3] = {6, 11, 10}, kGemOf[3] = {1, 2, 0};
        for (int i = 0; i < 3; i++) {
            const float x = 39 + 51 * float(i);
            item(kShCrimsonine + i, x, 206, (p.adv15 & metals[i]) != 0);
            item(kShKey0 + i, x, 259, (p.item_flags[1] >> kKeyBits[i]) & 1u);
            item(kShSpirit0 + i, 180 + x, 206, (p.item_flags[0] >> kSpiritBits[i]) & 1u);
            const int gems = p.gems[kGemOf[i]];
            item(kShGem0 + i, 180 + x - 11, 259, gems > 0);
            text(180 + x + 13, 261, std::to_string(gems), gems ? 0xFFF0E3BC : 0xFF51617F, 24);
        }
        gl_->fill({std::round(left + 180 * k), std::round(top + 188 * k), t, 92 * k}, line);
        rule(291);
        // The eight treasures, in the game's order.
        for (int i = 0; i < 8; i++) item(kShTreasure0 + i, 48 + float(i % 4) * 88, 320 + float(i / 4) * 49, p.treasure[i] > 0);
        rule(398);
        // The field items: shovel, bow, bombs, boomerang, Bombchu bag, grappling hook, hammer (ItemFlags word 0 bits).
        static const int kBits[7] = {3, 5, 4, 2, 7, 6, 8};
        for (int i = 0; i < 7; i++) item(kShItem0 + i, 36 + float(i) * 48, 424, (p.item_flags[0] >> kBits[i]) & 1u);
        showcase_seen_ = true;  // (what the player had on the first frame shown: no "new" glow for it)
        return true;
    }
    ph::SandGlass glass_;
    ph::SandMotion sand_;
    static constexpr int kLidFrames = 110, kLidMoves = 18;  // the lid closed and opened, and each of the two movements
    static constexpr int kLidRests = 180;                   // (the game shows what came of it)
    static constexpr int kBreath = 24;
    int shout_left_ = 0, blow_left_ = 0;
    int lid_frames_ = 0, lid_rests_ = 0;  // so many to go
    bool lid_wall_ = false, lid_ready_ = false, lid_hold_ = false, lid_press_ = false;
    ph::Rect lid_at_{};                   // its button, in the touch screen's pixels, as it was drawn last
    float glass_turn_ = 0;  // radians
    bool glass_tried_ = false;
    int glass_step_ = -1, glass_grains_ = -1;
    std::array<uint64_t, 48> showcase_got_{};  // per sprite: when it was first seen obtained (1: from the start)
    bool showcase_seen_ = false;

    // Runs at the DS's 59.83 frames a second (unless unpaced or fast-forwarding).
    void pace() {
        using clock = std::chrono::steady_clock;
        const auto now = clock::now();
        // This frame's work (emulating and drawing) ran from the end of the last wait until now: tell Android, so it
        // keeps the cores fast enough for the deadline (perf_hint.hpp). Not during fast-forward or a pause.
        perf_hint_.start(int64_t(kFrameSeconds * 1e9));
        if (work_start_.time_since_epoch().count() != 0 && !s_.paused.load() && !s_.fast_forward.load())
            perf_hint_.report(std::chrono::duration_cast<std::chrono::nanoseconds>(now - work_start_).count());
        if (unpaced_ || s_.fast_forward.load()) {
            next_ = now;
            work_start_ = clock::now();
            return;
        }
        if (audio_ && slowed_ != audio_slowed_) {  // (the sound as slow, and as low)
            SDL_SetAudioStreamFrequencyRatio(audio_, 1.0f / float(slowed_));
            audio_slowed_ = slowed_;
        }
        const auto period = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(kFrameSeconds * slowed_));
        if (next_.time_since_epoch().count() == 0 || now - next_ > std::chrono::milliseconds(100)) next_ = now;
        next_ += period;
        if (next_ > now) SDL_DelayPrecise(uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(next_ - now).count()));
        work_start_ = clock::now();
    }

    ph::PerfHint perf_hint_;
    std::chrono::steady_clock::time_point work_start_{};  // when this frame's work began (the end of the last wait)

    Shared& s_;
    SDL_Window* window_;  // (the window the game thread draws to)
    SDL_AudioStream* audio_;
    std::vector<ScriptStep> script_;
    int script_w_ = 0, script_h_ = 0;  // (a script's winsize)
    uint32_t shown_buttons_ = 0;  // what the game was last given, for the console drawn round the screens
    uint64_t exit_after_;
    uint64_t bench_start_ns_ = 0;
    bool unpaced_;
    ntr::Runtime* rt_ = nullptr;
    ntr::Frame last_{};  // (a copy: the runtime's goes when on_frame returns)
    bool have_last_ = false;
    int save_slot_ = 0, load_slot_ = 0;  // a save or load under way
    bool continue_ = false, resume_ = false;  // (set_resume)
    bool resume_cleared_ = false;  // the resume state was deleted as older than a cartridge save
    bool resume_pending_ = false;  // the resume state was asked for while another state was being saved
    std::vector<uint32_t> thumb_;        // the picture of the state being saved
    uint64_t frames_ = 0;
    uint64_t video_asked_ = 0;  // the frame of the last renderer change asked for
    uint64_t fps_since_ = 0, fps_frames_ = 0;  // (the FPS counter)
    std::chrono::steady_clock::time_point next_{};
    ph::GlPresenter* gl_ = nullptr;  // (null: the phone's fallback, the main thread draws)
    ph::Stick stick_;
    ph::TouchTurns turns_;
    ph::ItemAim aim_;
    ph::Pointer pointer_;
    int slowed_ = 1, audio_slowed_ = 1;  // the game this many times slower: the pointer draws (Controls::draw_slow)
    ph::CraneSticks crane_;
    ph::FishSticks rod_;
    std::atomic<int> fish_ask_{0};  // the rod in his hands: what its gauge asks for (FishSticks::Ask), to be drawn
    bool chu_was_ = false;  // a bombchu's map, the frame before
    bool crane_on_ = false;  // its lever is the sticks' now
    ph::HelmSticks helm_;
    int leave_ = 0;  // (its arrow is touched, so many frames still)
    ph::Pointer::Out pointer_now_;
    ph::Tutorial tutorial_;
    ph::Tutorial::Show tutorial_show_;
    bool tutorial_started_ = false, bomb_was_ = false;
    uint32_t screen_was_ = 1;  // (kScreenMode)
    uint32_t did_ = 0, did_since_ = 0;  // what the player did of what it tells, this frame, and since it last looked
    ph::Controls controls_now_;         // (as last drawn with)
    struct LockMark {
        bool on = false;
        float x = 0, y = 0;  // DS pixels: over what Link is locked on to
    } lock_now_;
    int talk_ = 0;  // frames of the tap that goes on with a talk
    int still_ = 0;  // frames Link has stood out of his orders, with nothing told (waiting())
    uint32_t still_at_[3] = {};  // (where he stood)
#ifndef __ANDROID__
    int thumbs_version_ = -1;  // the slot pictures in gl_ (states_version)
    std::array<std::string, kSlots> times_{};
    std::array<std::string, ph::kAutoSlots> auto_times_{};
    std::string resume_time_;  // when the resume state was written ("" none)
#endif
};

// Everything the game thread needs to create and run the game.
struct GameThreadArgs {
    Shared* shared;
    SDL_Window* window;
    Host* host;
    std::vector<uint8_t> rom;
    ntr::GameCode code;
    ntr::RuntimeOptions options;
};

int SDLCALL game_thread(void* p) {
    auto* a = static_cast<GameThreadArgs*>(p);
    // The display's OpenGL context lives on this thread: the runtime's GPU renderer draws with it here.
    ph::GlPresenter gl;
    std::string error;
    const bool have_gl = gl.init(a->window, error);
    if (have_gl) {
        std::fprintf(stderr, "video: OpenGL %s%s\n", gl.version().c_str(), gl.gpu_ok() ? "" : " (no GPU renderer)");
        a->host->set_gl(&gl);
        gl.set_vsync(a->shared->vsync.load());
        gl.set_sprite_atlas(a->shared->showcase);
        gl.set_rom_font(a->shared->font);
        int console = -1;
        {
            std::lock_guard<std::mutex> lock(a->shared->view_mutex);
            console = a->shared->view.console();
        }
        if (console >= 0) gl.prepare_console(console);  // (its shader, before the game runs)
        if (!gl.gpu_ok()) a->options.video = ntr::VideoSettings{}, a->shared->gpu_failed = true;
        a->shared->gl_display = 1;
    } else {
#ifdef __ANDROID__
        // The main thread draws the software renderer's frames with SDL's renderer instead.
        std::fprintf(stderr, "video: %s: the phone's fallback display, software renderer\n", error.c_str());
        a->options.video = ntr::VideoSettings{};
        a->shared->gpu_failed = true;
        a->shared->gl_display = -1;
#else
        a->shared->start_error = "Cannot start OpenGL 3.3: " + error;
        a->shared->started = -1;
        a->shared->game_done = true;
        return 0;
#endif
    }
    {
        std::unique_ptr<ntr::Runtime> rt = ntr::Runtime::create(std::move(a->rom), a->code, *a->host, std::move(a->options));
        a->host->attach(rt.get());
        a->shared->started = 1;
        a->shared->exit_code = rt->run();
        // (rt is destroyed here, on this thread: the GPU renderer's resources need the context)
    }
    if (have_gl) gl.shutdown();
    a->shared->game_done = true;
    return 0;
}

// The gamepad now, for the controls' table (controls.hpp).
ph::PadNow read_pad(SDL_Gamepad* pad) {
    ph::PadNow now;
    if (!pad) return now;
    for (size_t i = 0; i < now.button.size(); i++) now.button[i] = SDL_GetGamepadButton(pad, SDL_GamepadButton(i));
    for (size_t i = 0; i < now.axis.size(); i++) now.axis[i] = SDL_GetGamepadAxis(pad, SDL_GamepadAxis(i));
    return now;
}

// What its buttons are called.
ph::PadStyle pad_style(SDL_Gamepad* pad) {
    switch (SDL_GetGamepadType(pad)) {
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5: return ph::PadStyle::PlayStation;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        case SDL_GAMEPAD_TYPE_GAMECUBE: return ph::PadStyle::Nintendo;
        default: return ph::PadStyle::Xbox;
    }
}

// And the keyboard's letters: what is written on the player's keys (their layout's), if the game's letters have it.
[[maybe_unused]] void name_keys(const ph::RomFont& font) {
    for (int sc = SDL_SCANCODE_A; sc <= SDL_SCANCODE_NONUSBACKSLASH; sc++) {
        if ((sc >= SDL_SCANCODE_RETURN && sc <= SDL_SCANCODE_SPACE) || (sc >= SDL_SCANCODE_CAPSLOCK && sc < SDL_SCANCODE_NONUSBACKSLASH))
            continue;
        ph::set_key_label(sc, ph::key_label(SDL_GetKeyFromScancode(SDL_Scancode(sc), SDL_KMOD_NONE, false), font));
    }
}

bool g_unattended = false;  // (--hidden, --input-script: nobody is there to close a box, and it would hold the run)
void error_box(const std::string& text, SDL_Window* window = nullptr) {
    std::fprintf(stderr, "%s\n", text.c_str());
    if (g_unattended) return;
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kTitle, text.c_str(), window);
}

#ifdef PH_PC_SETUP
// ---- first-run setup (PC): the player's ROM â†’ ph_game.dll in the data folder, built here (game_builder.cpp) ----

// The system's open-file dialog; "" when cancelled.
fs::path pick_rom_file() {
#ifdef _WIN32
    std::string error;
    const std::string picked = ph::win_pick_rom(error);
    if (!error.empty()) error_box(error);
    return picked.empty() ? fs::path() : fs::u8path(picked);
#else
    struct Pick {
        std::atomic<int> done{0};
        std::string path;
    } pick;
    static const SDL_DialogFileFilter filters[] = {{"Nintendo DS ROM", "nds"}, {"All files", "*"}};
    SDL_ShowOpenFileDialog(
        [](void* user, const char* const* files, int) {
            auto* p = static_cast<Pick*>(user);
            if (files && files[0]) p->path = files[0];
            p->done = 1;
        },
        &pick, nullptr, filters, 2, nullptr, false);
    while (!pick.done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {}
        SDL_Delay(15);
    }
    return pick.path.empty() ? fs::path() : fs::u8path(pick.path);
#endif
}

// The ROM kept in the data folder after setup: rom/azee.nds (USA) or rom/azep.nds (Europe); "" when none.
fs::path kept_rom(const fs::path& data_dir) {
    std::error_code ec;
    for (const char* name : {"azee.nds", "azep.nds"})
        if (fs::exists(data_dir / "rom" / name, ec)) return data_dir / "rom" / name;
    return {};
}

// Asks for the ROM (until a supported one or Quit), keeps a copy in the data folder, builds the game with a progress
// window. Returns false when the player quits or the build fails (after saying why).
bool first_run_setup(const fs::path& data_dir, fs::path& rom_path, const fs::path& module) {
    std::error_code ec;
    for (;;) {
        if (!rom_path.empty() && fs::exists(rom_path, ec)) {
            const std::vector<uint8_t> rom = read_file(rom_path);
            const ntr::KnownRom* known = ntr::find_known_rom(ntr::sha1(rom));
            if (known && known->supported && ph::select_release(known->game_code)) {
                std::string lower_code = known->game_code;
                for (char& ch : lower_code)
                    if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
                const fs::path kept = data_dir / "rom" / (lower_code + ".nds");
                if (rom_path != kept) {
                    fs::create_directories(kept.parent_path(), ec);
                    for (const char* name : {"azee.nds", "azep.nds"})  // (one kept ROM: a new region replaces the old)
                        fs::remove(data_dir / "rom" / name, ec);
                    std::ofstream(kept, std::ios::binary).write(reinterpret_cast<const char*>(rom.data()),
                                                                std::streamsize(rom.size()));
                    rom_path = kept;
                }
                break;
            }
            error_box(rom_path.string() + " is not a supported Phantom Hourglass dump (USA or Europe, clean or "
                      "patched).\nSHA-1 " + ntr::to_hex(ntr::sha1(rom)));
        }
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Select ROM..."},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}};
        const SDL_MessageBoxData box = {SDL_MESSAGEBOX_INFORMATION, nullptr, kTitle,
            "Welcome! Select your own Phantom Hourglass dump: USA or Europe, the clean ROM or the D-pad / button "
            "controls patch.\n\nThe game is then built on this PC from it, once (about a minute). Nothing is downloaded.",
            2, buttons, nullptr};
        int choice = 0;
        if (!SDL_ShowMessageBox(&box, &choice) || choice != 1) return false;
        rom_path = pick_rom_file();
        if (rom_path.empty()) continue;
    }

    // ---- build, with a small progress window ----
    SDL_Window* window = SDL_CreateWindow(kTitle, 520, 120, 0);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    std::atomic<int> progress{0};
    std::atomic<bool> finished{false}, clang_phase{false};
    std::string error;
    std::thread worker([&] {
        const auto u8 = [](const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); };
        // The compiler's files travel inside the exe: unpack them next to the work folder, remove them afterwards.
        const fs::path tools = data_dir / "build-tools";
        error = ph::unpack_toolchain(u8(tools));
#ifdef PH_PC_CLANG
        // clang first (pc_optimizer.cpp): recompile to C, then clang -O2 compiles it; TinyCC only when that fails.
        if (error.empty()) {
            const fs::path opt = ph::pc_opt_dir(data_dir);
            std::error_code opt_ec;
            std::atomic<int> step{0};
            std::string clang_error = ph::build_game(u8(rom_path), u8(tools), u8(module), u8(data_dir / "build-work"),
                                                     step, u8(opt / "gen"), false);
            if (clang_error.empty()) {
                fs::rename(tools / "tcc" / "include", opt / "inc", opt_ec);
                if (!opt_ec) fs::rename(tools / "rt", opt / "rt", opt_ec);
                if (opt_ec) clang_error = "cannot keep the compiler's headers: " + opt_ec.message();
            }
            if (clang_error.empty()) {
                clang_phase = true;
                clang_error = ph::pc_clang_build(data_dir, module, progress);
            }
            fs::remove_all(opt, opt_ec);
            if (!clang_error.empty()) {  // (TinyCC: a working, slower game)
                std::fprintf(stderr, "setup: clang failed, TinyCC instead: %s\n", clang_error.c_str());
                clang_phase = false;
                error = ph::build_game(u8(rom_path), u8(tools), u8(module), u8(data_dir / "build-work"), progress);
            }
        }
#else
        if (error.empty())
            error = ph::build_game(u8(rom_path), u8(tools), u8(module), u8(data_dir / "build-work"), progress);
#endif
        std::error_code rm_ec;
        fs::remove_all(tools, rm_ec);
        finished = true;
    });
    const uint64_t start = SDL_GetTicks();
    while (!finished) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {}  // (closing the window waits for the build: TinyCC can't be stopped midway)
        const int p = progress;
        if (window) {
            const uint64_t s = (SDL_GetTicks() - start) / 1000;
            char clock[16];
            std::snprintf(clock, sizeof clock, " (%u:%02u)", unsigned(s / 60), unsigned(s % 60));
            const std::string title = std::string(clang_phase ? "Compiling the game with clang (best speed, once)... "
                                                  : p < 20 ? "Recompiling your ROM... " : "Building the game... ") +
                                      std::to_string(p) + "%" + clock;
            SDL_SetWindowTitle(window, title.c_str());
        }
        if (renderer) {
            SDL_SetRenderDrawColor(renderer, 24, 26, 30, 255);
            SDL_RenderClear(renderer);
            const SDL_FRect back = {20, 50, 480, 20}, bar = {20, 50, 480.0f * float(p) / 100.0f, 20};
            SDL_SetRenderDrawColor(renderer, 60, 64, 72, 255);
            SDL_RenderFillRect(renderer, &back);
            SDL_SetRenderDrawColor(renderer, 47, 158, 110, 255);
            SDL_RenderFillRect(renderer, &bar);
            SDL_RenderPresent(renderer);
        }
        SDL_Delay(30);
    }
    worker.join();
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    if (!error.empty()) {
        error_box("The game could not be built:\n" + error);
        return false;
    }
    std::fprintf(stderr, "setup: game built in %.1f s\n", double(SDL_GetTicks() - start) / 1000.0);
    return true;
}
#endif

}  // namespace

int main(int argc, char** argv) {
    // ---- arguments ----
    fs::path rom_path, save_path, data_dir, script_path, module_path = ph::default_module_path();
    uint64_t exit_after = 0;
    bool fullscreen_arg = false, unpaced = false, read_only_save = false, continue_arg = false, wide_arg = false, wide21_arg = false;
    std::string tutorial_arg;
    bool new_controls_arg = false, fps_probe_arg = false, hd_text_arg = false, setup_arg = false, interp_arg = false;
    int display_arg = 0;
    bool display_set = false, no_vsync_arg = false, plain_frame_arg = false;
    int autosave_arg = -1;
    bool gx_probe_arg = false, hidden_arg = false;  // (unattended tests: GX stream statistics, no window shown)
    uint64_t gx_dump_arg = 0;
    std::string frame_arg, ds_model_arg, frame_color_arg;
    std::string renderer_arg, textures_arg;
    int scale_arg = 0, fixes_arg = -1, language_arg = -2, clock_arg = -3;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        const bool has = i + 1 < argc;
        if (a == "--save-file" && has) save_path = argv[++i];
        else if (a == "--data-dir" && has) data_dir = argv[++i];
        else if (a == "--input-script" && has) script_path = argv[++i], g_unattended = true;
        else if (a == "--exit-after-frames" && has) exit_after = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--module" && has) module_path = argv[++i];
        else if (a == "--renderer" && has) renderer_arg = argv[++i];
        else if (a == "--scale" && has) scale_arg = std::atoi(argv[++i]);
        else if (a == "--fullscreen") fullscreen_arg = true;
        else if (a == "--unpaced") unpaced = true;
        else if (a == "--read-only-save") read_only_save = true;
        else if (a == "--continue") continue_arg = true;
        else if (a == "--wide") wide_arg = true;
        else if (a == "--wide21") wide_arg = wide21_arg = true;
        else if (a == "--fps-probe") fps_probe_arg = true;
        else if (a == "--gx-probe") gx_probe_arg = true;
        else if (a == "--gx-dump-at-frame" && has) gx_dump_arg = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--hidden") hidden_arg = g_unattended = true;
        else if (a == "--textures" && has) textures_arg = argv[++i];
        else if (a == "--fixes" && has) fixes_arg = std::atoi(argv[++i]);
        else if (a == "--clock" && has) {  // real, or an hour (0-23): in tests too
            const std::string c = argv[++i];
            clock_arg = c == "real" ? -1 : std::clamp(std::atoi(c.c_str()), 0, 23);
        }
        else if (a == "--language" && has) {
            language_arg = parse_language(argv[++i]);
            if (language_arg < kLangAuto) {
                std::fprintf(stderr, "unknown language %s (expected auto, en, fr, es, ja, de or it)\n", argv[i]);
                return 2;
            }
        }
        else if (a == "--hd-text") hd_text_arg = true;
        else if (a == "--new-controls") new_controls_arg = true;
        else if (a == "--tutorial" && has) tutorial_arg = argv[++i];  // (keys or pad: in a scripted run, with none told)
        else if (a == "--interp") interp_arg = true;
        else if (a == "--autosave-every" && has) autosave_arg = std::atoi(argv[++i]);  // (seconds: unattended tests)
        else if (a == "--no-vsync") no_vsync_arg = true;
        else if (a == "--plain-frame") plain_frame_arg = true;
        else if (a == "--frame" && has) frame_arg = argv[++i];              // none | simple | ds | mixed
        else if (a == "--ds-model" && has) ds_model_arg = argv[++i];        // ds | lite | dsi | xl
        else if (a == "--frame-color" && has) frame_color_arg = argv[++i];  // gold | black | ... (frame_colors.hpp)
        else if (a == "--display" && has) {  // --display other | 0 (primary) | N (the Nth monitor)
            const std::string v = argv[++i];
            display_arg = v == "other" ? -1 : std::atoi(v.c_str());
            display_set = true;
        }
        else if (a == "--setup") setup_arg = true;  // (PC: build the game again from the kept ROM, or a new one)
        else if (a == "--no-settings") {}  // (accepted: tests never write settings anyway, see below)
        else if (!a.empty() && a[0] != '-' && rom_path.empty()) rom_path = a;
        else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    const bool testing = !script_path.empty() || exit_after != 0;

    // Fingers are handled as fingers (the touch screen), not as a pretend mouse.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
#ifndef __ANDROID__
    // A pen as a mouse alone: SDL sends its taps as a finger's too, and each would click twice.
    SDL_SetHint(SDL_HINT_PEN_TOUCH_EVENTS, "0");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    const fs::path base = SDL_GetBasePath() ? fs::path(SDL_GetBasePath()) : fs::path(".");

    // ---- where settings and saves live: --data-dir, else data\ next to the program (portable.txt), else per user ----
    std::error_code ec;
    if (data_dir.empty()) {
        if (fs::exists(base / "portable.txt", ec)) {
            data_dir = base / "data";
        } else if (char* pref = SDL_GetPrefPath("PH-Recomp", PH_DATA_NAME)) {
            data_dir = pref;
            SDL_free(pref);
        }
    }
#ifdef __ANDROID__
    // A shell APK (built with -PphShell) carries no game: the game is built on the phone from the player's ROM into
    // game/libph_game.so in the app's files (LauncherActivity + GameBuilder), so a change to the program needs only the
    // small APK reinstalled. A module there is used in either APK.
    // (SDL_GetBasePath is not the files dir on Android: use the internal storage path.)
    if (const char* files = SDL_GetAndroidInternalStoragePath();
        files && module_path == ph::default_module_path() && fs::exists(fs::path(files) / "game" / "libph_game.so", ec))
        module_path = fs::path(files) / "game" / "libph_game.so";
#endif
#ifdef PH_PC_SETUP
    // No ph_game next to the program (a release download): the game lives in the data folder, built here from the
    // player's ROM on the first start (or with --setup); the ROM is kept there too.
    if (module_path == ph::default_module_path() && !fs::exists(module_path, ec)) {
        module_path = data_dir / "game" / "ph_game.dll";
        const bool rom_beside = fs::exists(base / "rom" / "azee.nds", ec) || fs::exists(base / "rom" / "azep.nds", ec);
        if (rom_path.empty() && !rom_beside) rom_path = kept_rom(data_dir);
        // The built game belongs to the exe that built it (its runtime, recompiler and hook lists): a new exe (an
        // update) rebuilds it from the kept ROM, without asking. game/ph_game.id holds the builder exe's SHA-1.
        const fs::path id_path = data_dir / "game" / "ph_game.id";
        std::string exe_id;
        if (const std::string exe = ph::win_exe_path(); !exe.empty())
            if (const std::vector<uint8_t> bytes = read_file(fs::u8path(exe)); !bytes.empty())
                exe_id = ntr::to_hex(ntr::sha1(bytes));
        std::string built_id;
        if (std::ifstream f(id_path); f) std::getline(f, built_id);
        const bool stale = !exe_id.empty() && built_id != exe_id;
        if (setup_arg || stale || !fs::exists(module_path, ec)) {
            if (rom_path.empty() && rom_beside)
                rom_path = fs::exists(base / "rom" / "azee.nds", ec) ? base / "rom" / "azee.nds" : base / "rom" / "azep.nds";
            if (!first_run_setup(data_dir, rom_path, module_path)) return 0;
            if (!exe_id.empty()) std::ofstream(id_path) << exe_id << '\n';
        }
    }
#endif
    if (rom_path.empty()) {
        if (fs::exists(base / "rom" / "azep.nds", ec) && !fs::exists(base / "rom" / "azee.nds", ec))
            rom_path = base / "rom" / "azep.nds";
        else
            rom_path = base / "rom" / "azee.nds";
    }
    const fs::path settings_path = data_dir / "settings.ini";
    ph::temple::set_dir(data_dir);

    // ---- the ROM and the recompiled game ----
    std::vector<uint8_t> rom = read_file(rom_path);
    if (rom.empty()) return error_box("Cannot read the game ROM: " + rom_path.string()), 1;
    const ntr::KnownRom* known = ntr::find_known_rom(ntr::sha1(rom));
    if (!known || !known->supported || !ph::select_release(known->game_code))
        return error_box(rom_path.string() + " is not a supported Phantom Hourglass dump (USA or Europe, clean or patched)."), 1;
    if (save_path.empty()) {
        std::string lower_code = known->game_code;
        for (char& ch : lower_code)
            if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
        save_path = data_dir / "saves" / (lower_code + ".sav");
    }
    ntr::GameCode code;
    std::string error;
    if (!ph::load_game_module(module_path, code, error)) return error_box(error), 1;
    if (!code.game_code.empty() && code.game_code != known->game_code)
        return error_box("The recompiled game module (" + module_path.string() + ") was built for " + code.game_code +
                         ", not " + known->game_code + ": rebuild it (2-BUILD.ps1) with the matching ROM."),
               1;
    std::vector<ScriptStep> script;
    if (!script_path.empty() && !load_script(script_path, script, error)) return error_box(error), 1;

    Settings settings = testing ? Settings{} : load_settings(settings_path);
    if (testing) settings.language = kLangEn;  // scripted tests stay deterministic unless --language overrides it
    if (fullscreen_arg) settings.fullscreen = true;
    if (wide_arg) settings.wide = true;
    if (wide21_arg) settings.wide_mode = 2;
    if (textures_arg == "pixels") settings.textures = 0;
    else if (textures_arg == "smooth") settings.textures = 1;
    else if (textures_arg == "sharp") settings.textures = 2;
    if (fixes_arg >= 0 && fixes_arg <= 3) settings.fixes = fixes_arg;
    if (language_arg >= kLangAuto) settings.language = language_arg;
    if (hd_text_arg) settings.hd_text = true;
    if (interp_arg) settings.interp = true;
    if (display_set) settings.display = display_arg;
    if (no_vsync_arg) settings.vsync = false;
    if (plain_frame_arg) settings.frame = ph::Surround::None;
    if (!frame_arg.empty()) settings.frame = parse_frame(frame_arg);
    if (!ds_model_arg.empty()) settings.ds_model = one_of(kDsModels, ds_model_arg, settings.ds_model);
    if (!frame_color_arg.empty()) settings.frame_color = ph::frame_color(frame_color_arg);
    // "opengl" = "gpu" (melonDS's OpenGL renderer), the name ST and phoneperf use.
    if (renderer_arg == "gpu" || renderer_arg == "opengl") settings.gpu = true, settings.compute = false;
    else if (renderer_arg == "compute") settings.gpu = settings.compute = true;
    else if (renderer_arg == "software") settings.gpu = false;
    if (std::find(std::begin(kScales), std::end(kScales), scale_arg) != std::end(kScales)) settings.scale = scale_arg;
#ifdef __ANDROID__
    settings.layout = Layout::Bottom;  // (on the phone the on-screen pad chooses the screens: it starts on the touch screen)
#endif
    ph::pad::fps = settings.fps;
    ph::pad::fps_corner = settings.fps_corner;
    ph::set_hd_text_enabled(settings.hd_text);

    // ---- window: the largest whole multiple of the DS screen that fits the desktop with room to spare ----
    SDL_Rect usable{0, 0, 1280, 720};
#ifdef __ANDROID__
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
#else
    const SDL_DisplayID display = pick_display(settings.display);
#endif
    SDL_GetDisplayUsableBounds(display, &usable);
    // Layout::Auto: the window 1.4 times as wide, so the small screen has its strip beside the big one (over the big
    // one's corner it would cover the touch screen's item button there).
    const double wide_factor = settings.layout == Layout::Auto ? 1.4 : 1.0;
    const int scale = std::max(1, std::min(int(usable.w * 0.9 / (kW * wide_factor)), int(usable.h * 0.85) / kH));
    const int window_w = int(kW * scale * wide_factor);
    ph::set_gl_attributes();
#ifdef __ANDROID__
    const SDL_WindowFlags window_flags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_OPENGL;
#else
    const SDL_WindowFlags window_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_OPENGL |
                                         (hidden_arg ? SDL_WINDOW_HIDDEN : 0);
#endif
    SDL_Window* window = SDL_CreateWindow(kTitle, window_w, kH * scale, window_flags);
    if (!window) return error_box(std::string("Cannot open a window: ") + SDL_GetError()), 1;
    SDL_SetWindowMinimumSize(window, kW, kH);
#ifndef __ANDROID__
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
#endif
    if (settings.fullscreen) SDL_SetWindowFullscreen(window, true);


    // ---- sound: 48 kHz stereo, as the runtime makes it ----
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 48000};
    SDL_AudioStream* audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) SDL_ResumeAudioStreamDevice(audio);
    else std::fprintf(stderr, "audio: %s (playing without sound)\n", SDL_GetError());

    // ---- the game, on its own thread with a large stack (the recompiled code nests deeply) ----
    const bool is_europe = std::strcmp(known->game_code, "AZEP") == 0;
    Shared shared;
    shared.direct_on = new_controls_arg;
    for (const size_t i : {size_t(0), size_t(1)}) shared.tutorial_told[i] = settings.tutorial[i];
    shared.tutorial_on = !testing || !tutorial_arg.empty();
    shared.chests = settings.chests;
    shared.pad_play = tutorial_arg == "pad";
    shared.device = tutorial_arg == "pad" ? 2 : tutorial_arg == "keys" ? 1 : 0;
    shared.view = settings;
    shared.autosave_s = autosave_arg >= 0 ? autosave_arg : testing ? 0 : settings.autosave * 60;
    shared.europe = is_europe;
    shared.vsync = settings.vsync && !unpaced;  // (an unpaced benchmark must not wait for the display)
    shared.shot_dir = data_dir / "screenshots";
    shared.state_dir = data_dir / "states";
    shared.achievements.load(data_dir / "saves" / "achievements.txt", read_only_save || testing);
    ph::pad::achievements.store(&shared.achievements);
    Host host(shared, window, audio, std::move(script), exit_after, unpaced);
    // (a benchmark, --exit-after-frames without a script, may start from the resume state: --continue)
    host.set_resume(continue_arg && script_path.empty(), !testing);
#ifdef __ANDROID__
    const bool lifecycle_watch_registered = SDL_AddEventWatch(watch_android_lifecycle, &shared);
    if (!lifecycle_watch_registered) std::fprintf(stderr, "android: could not register SDL lifecycle event watch: %s\n", SDL_GetError());
#endif
    {   // the showcase's sprites, from this ROM (before it moves to the game thread)
        shared.showcase = ph::build_sprite_atlas(rom, showcase_refs());
        int found = 0;
        for (const ph::SpriteRect& r : shared.showcase.rects) found += r.w > 0;
        std::fprintf(stderr, "showcase: %d of %d sprites from the ROM (atlas %dx%d)\n", found,
                     int(shared.showcase.rects.size()), shared.showcase.width, shared.showcase.height);
#ifndef __ANDROID__
        set_window_icon(window, shared.showcase);
#endif
        shared.font = ph::load_rom_font(rom, "/Font/zeldaDS_15.nftr");
        if (!shared.font.ok()) std::fprintf(stderr, "menu: the game's font could not be read from the ROM\n");
    }
    GameThreadArgs args{&shared, window, &host, std::move(rom), code, {}};
    args.options.save_data = read_file(save_path);
    args.options.console_name = "Link";
    args.options.language = resolve_language(settings.language, is_europe);
    args.options.clock = clock_arg >= -1 ? clock_arg : testing ? ntr::Runtime::kClockLeft : settings.clock;  // (scripted tests: always the same time)
    host.set_clock(args.options.clock, settings.clock);
    ph::set_ui_spanish(args.options.language == kLangEs);  // (the menu speaks the game's language: Spanish or English)
    args.options.fps_probe = fps_probe_arg;
    args.options.gx_probe = gx_probe_arg;
    args.options.gx_dump_at_frame = gx_dump_arg;
    args.options.video = video_for(settings);
    ph::set_wide_extra(args.options.video.wide_extra);
    std::fprintf(stderr, "save: %s (%zu bytes), language: %s\n", save_path.string().c_str(), args.options.save_data.size(),
                 language_name(args.options.language));
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, reinterpret_cast<void*>(&game_thread));
    SDL_SetStringProperty(props, SDL_PROP_THREAD_CREATE_NAME_STRING, "game");
    SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 64 * 1024 * 1024);
    SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, &args);
    SDL_Thread* thread = SDL_CreateThreadWithProperties(props);
    SDL_DestroyProperties(props);
    if (!thread) return error_box(std::string("Cannot start the game: ") + SDL_GetError(), window), 1;

#ifdef __ANDROID__
    // The phone's fallback when the game thread has no OpenGL ES: this thread draws with SDL's renderer.
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    while (shared.gl_display.load() == 0 && !shared.game_done) SDL_Delay(5);
    if (shared.gl_display.load() < 0) {
        renderer = SDL_CreateRenderer(window, nullptr);
        if (!renderer) return error_box(std::string("Cannot draw to the window: ") + SDL_GetError(), window), 1;
        SDL_SetRenderVSync(renderer, 1);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kW, kH * 2);
        if (!texture) return error_box(std::string("Cannot create the screen texture: ") + SDL_GetError(), window), 1;
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);  // (the DS pictures' alpha byte is not opacity)
    }
#endif

    // ---- main loop: events, input, the menu, saving (and on Android, drawing) ----
    SDL_Gamepad* pad = nullptr;
    auto flush_save = [&] {
        std::vector<uint8_t> data;
        {
            std::lock_guard<std::mutex> lock(shared.save_mutex);
            if (!shared.save_dirty) return;
            shared.save_dirty = false;
            data = shared.save;
        }
        if (read_only_save) return;
        if (!write_file_atomic(save_path, data)) std::fprintf(stderr, "save: cannot write %s\n", save_path.string().c_str());
    };
    // Quitting: first the resume state (for Continue), at the game's next moment; quit without it after a while.
    uint64_t quit_deadline = 0;
    auto request_quit = [&] {
        if (testing || shared.started.load() != 1 || quit_deadline || shared.resume_done.load()) {
            shared.quit = true;
            return;
        }
        quit_deadline = SDL_GetTicks() + 7000;  // (the runtime gives up after about five seconds)
        shared.state_save = kResumeSlot;
    };
    ph::Controls controls;  // what the keys and the gamepad's buttons do
#ifndef __ANDROID__
    const fs::path controls_path = data_dir / "controls.ini";
    std::vector<std::string> other_controls;  // (its lines that say nothing to this version: written again)
    if (!testing)
        if (std::ifstream f(controls_path); f) controls = ph::read_controls(f, &other_controls);
    name_keys(shared.font);
    // (On the phone the start screen has a Continue button.)
    if (const std::string k = ph::key_of(controls, ph::Action::Continue);
        !k.empty() && !testing && !continue_arg && !resume_time(shared.state_dir).empty())
        shared.say(k + ph::tr(": continue from where you quit", ": continuar donde lo dejaste"), 8000);
    ph::Menu menu;
#endif
    bool menu_open = false;
    // Sends the settings (and the menu) to the game thread; `video`: the renderer changed too.
    auto publish = [&](bool video) {
        std::lock_guard<std::mutex> lock(shared.view_mutex);
        shared.view = settings;
        shared.autosave_s = autosave_arg >= 0 ? autosave_arg : testing ? 0 : settings.autosave * 60;
        shared.controls = controls;
#ifndef __ANDROID__
        shared.menu = menu;
        shared.menu_paused = menu.open;
        menu_open = menu.open;
#endif
        if (video) shared.video_dirty = true;
    };
    auto set_fullscreen = [&](bool on) {
        settings.fullscreen = on;
        SDL_SetWindowFullscreen(window, on);
    };
#ifndef __ANDROID__
    // The menu: what it shows, and what a key or click in it did.
    auto menu_state = [&] {
        const bool files = menu.page != ph::kPageControls;  // (it shows none of them, and follows the mouse)
        ph::MenuState ms{settings.layout, settings.gpu, settings.scale, settings.smooth, settings.fps,
                         settings.fullscreen, shared.gpu_failed.load(), settings.slot};
        if (files) ms.slot_time = slot_times(shared.state_dir), ms.auto_time = auto_times(shared.state_dir), ms.resume_time = resume_time(shared.state_dir);
        ms.autosave = settings.autosave;
        ms.controls = controls;
        ms.fps_corner = settings.fps_corner;
        ms.stretch = settings.stretch;
        ms.stick = settings.stick;
        ms.wide = settings.wide;
        ms.textures = settings.textures;
        ms.fixes = settings.fixes;
        ms.compute = settings.compute;
        ms.language = settings.language;
        ms.clock = settings.clock;
        ms.europe = is_europe;
        ms.hd_text = settings.hd_text;
        ms.interp = settings.interp;
        ms.vsync = settings.vsync;
        ms.frame = settings.frame;
        ms.ds_model = settings.ds_model;
        ms.frame_color = settings.frame_color;
        ms.mouse = int(settings.mouse);
        if (menu.page == ph::kPageTrophies) ms.achievements = shared.achievements.snapshot();
        return ms;
    };
    auto menu_done = [&](const ph::MenuState& ms, ph::MenuResult r) {
        const bool video = ms.gpu != settings.gpu || ms.compute != settings.compute || ms.scale != settings.scale ||
                           ms.wide != settings.wide || ms.interp != settings.interp ||
                           ms.textures != settings.textures || ms.fixes != settings.fixes;
        const bool lang_changed = ms.language != settings.language;
        if (r == ph::MenuResult::Quit && !quit_deadline) {
            request_quit();
            menu.start_quitting();  // (the resume state first: the menu waits with it)
        }
        settings.layout = ms.layout, settings.gpu = ms.gpu, settings.scale = ms.scale;
        settings.smooth = ms.smooth, settings.fps = ms.fps, settings.slot = ms.slot;
        settings.fps_corner = ms.fps_corner, settings.stretch = ms.stretch;
        settings.stick = ms.stick;
        settings.wide = ms.wide;
        settings.textures = ms.textures;
        settings.fixes = ms.fixes;
        settings.compute = ms.compute;
        settings.language = ms.language;
        settings.clock = ms.clock;
        settings.interp = ms.interp;
        settings.vsync = ms.vsync;
        settings.autosave = ms.autosave;
        settings.frame = ms.frame;
        settings.ds_model = ms.ds_model;
        settings.frame_color = ms.frame_color;
        settings.mouse = ph::MouseFrame(ms.mouse);
        if (ms.tutorial_again) shared.tutorial_again = true;
        shared.vsync = ms.vsync && !unpaced;
        if (ms.controls != controls) {
            controls = ms.controls;
            std::ostringstream out;
            ph::write_controls(out, controls, other_controls);
            const std::string text = out.str();
            if (!testing && !write_file_atomic(controls_path, {text.begin(), text.end()}))
                shared.say(ph::tr("The controls could not be saved", "No se guardaron los controles"));
        }
        if (ms.hd_text != settings.hd_text) {
            settings.hd_text = ms.hd_text;
            ph::set_hd_text_enabled(settings.hd_text);
        }
        if (ms.fullscreen != settings.fullscreen) set_fullscreen(ms.fullscreen);
        ph::pad::fps = settings.fps;
        ph::pad::fps_corner = settings.fps_corner;
        if (lang_changed) {
            if (!testing) save_settings(settings_path, settings);
            ph::set_ui_spanish(resolve_language(settings.language, is_europe) == kLangEs);  // (the menu: at once)
            shared.say(ph::tr("Language applies on next launch (not Continue)",
                              "El idioma del juego cambia al reiniciar (no con Continuar)"), 5000);
        }
        if (r == ph::MenuResult::SaveState) shared.state_save = settings.slot;
        if (r == ph::MenuResult::LoadState) {  // (back to the game to see it)
            shared.state_load = menu.auto_slot ? kAutoSlot + menu.auto_slot : settings.slot;
            menu.open = false;
        }
        if (r == ph::MenuResult::Continue) {
            shared.state_load = kResumeSlot;
            menu.open = false;
        }
        if (r == ph::MenuResult::ResetAchievements) {
            shared.achievements.reset_all();
            shared.say(ph::tr("Achievements reset", "Logros borrados"));
        }
        publish(video);
    };
#endif
    uint64_t last_flush = SDL_GetTicks();
    uint64_t fps_since = SDL_GetTicks(), fps_frames = 0;
    // The finger on the touch screen (phones, touch PCs): the first one down is the stylus.
    SDL_FingerID finger = 0;
    bool finger_down = false;
    float finger_x = 0, finger_y = 0;  // window pixels
    ph::Stylus stylus;
    ph::PointRect mouse_kept;       // where the system keeps the mouse now (w 0: anywhere)
    ph::HeldActions held_actions;
    ph::ActionSet held_over = 0;    // actions whose keys closed the menu: not the game's until let go
    ph::ActionSet held_was = 0;     // the last turn's
    ph::Toggles toggles;
    [[maybe_unused]] ph::StartHold start_hold;
    bool menu_was_open = false;
    [[maybe_unused]] ph::CursorHide cursor_hide;
    [[maybe_unused]] SDL_Cursor* pen_cursor = nullptr;  // the mouse's: the game's stylus, so many times its size
    [[maybe_unused]] int pen_cursor_n = 0;
    [[maybe_unused]] int stick_nav = 0;  // the stick's direction in the menu (0: at rest)
    [[maybe_unused]] ph::ActionSet axis_was = 0;  // the actions the gamepad's axes held
    [[maybe_unused]] ph::AxisAsk axis_ask;
    // A pointer the system cannot stop at an edge: a pen; on X11, where a compositor (a handheld PC's) sends fingers as
    // a mouse that jumps.
    const char* video_driver = SDL_GetCurrentVideoDriver();
    const bool absolute_driver = video_driver && std::strcmp(video_driver, "x11") == 0;
    bool pen = false;
    // Layout::Auto: the big screen and the small one change places.
    [[maybe_unused]] const auto swap_screens = [&] {
        if (settings.layout != Layout::Auto || shared.auto_mode.load() != ph::AutoView::BigSmall) return;
        int win_w = 1, win_h = 1;
        SDL_GetWindowSizeInPixels(window, &win_w, &win_h);
        if (ph::views_for(float(win_w), float(win_h), settings.layout, shared.auto_view(), settings.stretch, 0, 1,
                          settings.decorated(), settings.console(), settings.always_both()).console >= 0)
            return;  // (both alike, in the console)
        shared.auto_swapped = !shared.auto_swapped.load();
        shared.swapped = true;
        std::fprintf(stderr, "layout: the screens swapped (%s big)\n", shared.auto_view().main == 1 ? "touch" : "top");
    };
    // Layout::Auto: whether window pixel (x, y) is on the small screen (a click there swaps it with the big one).
    [[maybe_unused]] const auto on_small_screen = [&](float x, float y) {
        if (settings.layout != Layout::Auto) return false;
        int w = 1, h = 1;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        const ph::Views v = ph::views_for(float(w), float(h), settings.layout, shared.auto_view(), settings.stretch,
                                          settings.wide ? shared.wide_extra.load() : 0, shared.wide_layer.load(),
                                          settings.decorated(), settings.console(), settings.always_both());
        return (v.small_layer == 0 && v.top.contains(x, y)) || (v.small_layer == 1 && v.bottom.contains(x, y));
    };
    // An action pressed, by that key or button.
    const auto press = [&](ph::Action a, const ph::Binding& by) {
        if (a == ph::Action::None) return;
        if (int(a) < ph::kDsButtons) {
#ifndef __ANDROID__
            if (a == ph::Action::Start) return;  // (when it is let go: start_hold.hpp)
#endif
            shared.pressed |= uint32_t(ph::action_bit(a));
            return;
        }
        if (ph::kMoveSet & ph::action_bit(a)) {
            shared.moves |= 1u << (int(a) - ph::kFirstMove);
            return;
        }
        if (a == ph::Action::NextItem || a == ph::Action::PrevItem) {
            shared.item_steps += a == ph::Action::NextItem ? 1 : -1;
            return;
        }
        switch (a) {
            case ph::Action::Swap:  // the screens, or the one shown (but for what is easily pressed unawares)
                if (settings.layout == Layout::Auto) swap_screens();
                else if (by != ph::Binding::mouse(SDL_BUTTON_RIGHT) && by.kind != ph::Binding::Axis)
                    settings.layout = settings.layout == Layout::Bottom ? Layout::Top : Layout::Bottom;
                break;
            case ph::Action::Stack:  // both screens, stacked
                settings.layout = settings.layout == Layout::Both ? Layout::Bottom : Layout::Both;
                break;
            case ph::Action::Smooth: settings.smooth = !settings.smooth; break;  // sharp pixels / smooth
            case ph::Action::Fps:
                settings.fps = !settings.fps;
                ph::pad::fps = settings.fps;
                break;
            case ph::Action::Shot: shared.shot_request = true; break;             // a screenshot of both screens
            case ph::Action::SaveState: shared.state_save = settings.slot; break;  // to the slot chosen in the menu
            case ph::Action::LoadState: shared.state_load = settings.slot; break;
            case ph::Action::Continue: shared.state_load = kResumeSlot; break;     // from where the game was quit
#ifndef __ANDROID__
            case ph::Action::Fullscreen: set_fullscreen(!settings.fullscreen); break;
            case ph::Action::Pause: menu.open_at(ph::kPagePause); break;
            case ph::Action::Settings: menu.open_at(ph::kPageSettings); break;
#endif
            default: break;  // (held, not pressed: below)
        }
        publish(false);
    };
    std::vector<uint32_t> pixels(size_t(kW) * kH * 2);
    while (!shared.game_done) {
#ifdef __ANDROID__
        if (shared.background_event.exchange(false)) {
            if (audio) SDL_PauseAudioStreamDevice(audio);
            flush_save();
        }
        if (shared.foreground_event.exchange(false)) {
            if (audio) SDL_ResumeAudioStreamDevice(audio);
        }
#endif
        SDL_Event e;
        int win_pw = 1, win_ph = 1;
        SDL_GetWindowSizeInPixels(window, &win_pw, &win_ph);
        const float density = std::max(0.1f, SDL_GetWindowPixelDensity(window));
#ifndef __ANDROID__
        const float ui = std::max(1.0f, SDL_GetWindowDisplayScale(window));
        if (menu.tick(SDL_GetTicks())) publish(false);
#endif
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                case SDL_EVENT_QUIT: request_quit(); break;
                case SDL_EVENT_TERMINATING: shared.quit = true; break;  // (no time left for anything)
                case SDL_EVENT_FINGER_DOWN:
                case SDL_EVENT_FINGER_MOTION:
                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_CANCELED: {
                    if (e.type == SDL_EVENT_FINGER_DOWN && !finger_down) finger = e.tfinger.fingerID, finger_down = true;
                    if (!finger_down || e.tfinger.fingerID != finger) break;
                    finger_x = e.tfinger.x * float(win_pw);
                    finger_y = e.tfinger.y * float(win_ph);
                    if (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) finger_down = false;
#ifndef __ANDROID__
                    if (testing || e.type != SDL_EVENT_FINGER_DOWN) break;
                    if (menu.open) {
                        ph::MenuState ms = menu_state();
                        menu_done(ms, menu.click(finger_x, finger_y, float(win_pw), float(win_ph), ui, ms));
                    } else if (on_small_screen(finger_x, finger_y)) {
                        swap_screens();
                        stylus.ignore_press();
                    }
#endif
                    break;
                }
                case SDL_EVENT_GAMEPAD_ADDED:
                    if (!pad && (pad = SDL_OpenGamepad(e.gdevice.which))) ph::set_pad_style(pad_style(pad));
                    break;
                case SDL_EVENT_GAMEPAD_REMOVED:
                    if (pad && SDL_GetGamepadID(pad) == e.gdevice.which) {
                        SDL_CloseGamepad(pad), pad = nullptr;
                        int count = 0;
                        if (SDL_JoystickID* others = SDL_GetGamepads(&count)) {  // (another that was there already)
                            for (int i = 0; i < count && !pad; i++)
                                if (others[i] != e.gdevice.which) pad = SDL_OpenGamepad(others[i]);
                            SDL_free(others);
                        }
                        if (pad) ph::set_pad_style(pad_style(pad));
                    }
                    break;
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
                    if (testing) break;
                    const ph::Binding by = ph::Binding::pad(e.gbutton.button);
                    const ph::Action action = ph::action_of(controls, by);
#ifndef __ANDROID__
                    menu.controls.used(true), shared.device = 2;
                    menu.by_letter = south_accepts(SDL_GetGamepadFromID(e.gbutton.which));
                    if (menu.open) {  // the menu has the gamepad
                        ph::MenuState ms = menu_state();
                        const SDL_Scancode k = menu.key_for(by, action);
                        if (menu.capturing()) menu_done(ms, menu.capture(by, ms));
                        else if (k != SDL_SCANCODE_UNKNOWN) menu_done(ms, menu.key(k, ms));
                        else if (menu.page == ph::kPageControls) menu.controls.show(action), publish(false);
                        break;
                    }
#endif
                    press(action, by);
                    break;
                }
#ifndef __ANDROID__
                case SDL_EVENT_KEYMAP_CHANGED: name_keys(shared.font); break;
                case SDL_EVENT_MOUSE_MOTION:
                    pen = e.motion.which == SDL_PEN_MOUSEID;
                    if (!testing && menu.open) {
                        const ph::MenuState ms = menu.page == ph::kPageControls ? menu_state() : ph::MenuState{};
                        if (menu.hover(e.motion.x * density, e.motion.y * density, float(win_pw), float(win_ph), &ms)) publish(false);
                    }
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                    if (testing) break;  // (a test run's input is its script's alone)
                    const float x = e.button.x * density, y = e.button.y * density;
                    const ph::Binding by = ph::Binding::mouse(e.button.button);
                    if (menu.open) {
                        ph::MenuState ms = menu_state();
                        if (e.button.button == SDL_BUTTON_LEFT) menu_done(ms, menu.click(x, y, float(win_pw), float(win_ph), ui, ms));
                        else if (menu.capturing()) menu_done(ms, menu.capture(by, ms));
                        else if (const SDL_Scancode k = menu.key_for(by, ph::action_of(controls, by)); k != SDL_SCANCODE_UNKNOWN)
                            menu_done(ms, menu.key(k, ms));
                        else if (e.button.button == SDL_BUTTON_RIGHT) menu_done(ms, menu.right_click(x, y, float(win_pw), float(win_ph), ms));
                    } else if (e.button.button != SDL_BUTTON_LEFT) {  // (the left one is the stylus)
                        press(ph::action_of(controls, by), by);
                    } else if (on_small_screen(x, y)) {
                        swap_screens();
                        stylus.ignore_press();
                    }
                    break;
                }
                case SDL_EVENT_MOUSE_WHEEL:
                    if (testing) break;
                    if (menu.open && (menu.page == ph::kPageTrophies || menu.page == ph::kPageControls)) {
                        ph::MenuState ms = menu_state();
                        menu.wheel(e.wheel.y, ms, float(win_pw), float(win_ph));
                        publish(false);
                    }
                    if (!menu.open && e.wheel.y != 0) shared.item_steps += e.wheel.y < 0 ? 1 : -1;  // (down: the next one)
                    break;
#endif
                case SDL_EVENT_KEY_DOWN: {
                    if (e.key.repeat || testing) break;  // (a test run's input is its script's alone)
                    const SDL_Scancode k = e.key.scancode;
                    const ph::Binding by = ph::Binding::key(k);
                    const ph::Action action = ph::action_of(controls, by);
                    const bool alt = (e.key.mod & SDL_KMOD_ALT) != 0;
#ifndef __ANDROID__
                    menu.controls.used(false);
                    shared.device = 1;
                    if (menu.capturing()) {  // a key for an action, and nothing else
                        if (alt || (e.key.mod & SDL_KMOD_GUI)) break;  // (Alt+Tab ...)
                        ph::MenuState ms = menu_state();
                        menu_done(ms, menu.capture(by, ms));
                        break;
                    }
                    const bool alt_enter = k == SDL_SCANCODE_RETURN && alt;
                    if (alt_enter || (action == ph::Action::Fullscreen && !(menu.open && ph::Menu::uses(k)))) {  // (with the menu open too)
                        set_fullscreen(!settings.fullscreen);
                        if (alt_enter) held_over |= ph::action_bit(action);  // (not the game's Start)
                        publish(false);
                        break;
                    }
                    if (menu.open) {  // the menu has the keyboard
                        if (alt) break;  // (Alt+Tab ...)
                        ph::MenuState ms = menu_state();
                        menu_done(ms, menu.key(menu.key_for(by, action), ms));
                        break;
                    }
#endif
                    if (alt && (k == SDL_SCANCODE_TAB || k == SDL_SCANCODE_F4)) break;  // (to another window; the window closed)
                    press(action, by);
                    break;
                }
                default: break;
            }
        }

#ifndef __ANDROID__
        if (pad && !testing) {  // the menu with a gamepad's left stick: a step each time it is pushed (there, not before)
            const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
            const int most = std::max(std::abs(x), std::abs(y));
            int dir = most < 12000 ? 0 : stick_nav;
            if (most > 18000)
                dir = std::abs(y) >= std::abs(x) ? (y < 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN)
                                                 : (x < 0 ? SDL_SCANCODE_LEFT : SDL_SCANCODE_RIGHT);
            if (menu.open && !menu.capturing() && dir != stick_nav && dir) {
                menu.controls.used(true), shared.device = 2;
                ph::MenuState ms = menu_state();
                menu_done(ms, menu.key(SDL_Scancode(dir), ms));
            }
            stick_nav = dir;
        }
#endif
#ifndef __ANDROID__
        if (!testing) {  // what is played with: the last of them used (a stick, the mouse's button too)
            bool pushed = false;
            for (const SDL_GamepadAxis axis : {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY})
                pushed |= pad && std::abs(int(SDL_GetGamepadAxis(pad, axis))) > 18000;
            if (pushed) menu.controls.used(true), shared.device = 2;
            bool pressed = pushed;
            for (int b = 0; pad && b < SDL_GAMEPAD_BUTTON_COUNT; b++) pressed |= SDL_GetGamepadButton(pad, SDL_GamepadButton(b));
            for (const SDL_GamepadAxis axis : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER})
                pressed |= pad && SDL_GetGamepadAxis(pad, axis) > 12000;
            float at_x = 0, at_y = 0;
            SDL_GetGlobalMouseState(&at_x, &at_y);
            if (const bool hide = cursor_hide.frame(pressed, at_x, at_y, SDL_GetTicks()); hide == SDL_CursorVisible())
                hide ? SDL_HideCursor() : SDL_ShowCursor();
            float mouse_x = 0, mouse_y = 0;
            // (a handheld PC's trackpad is a mouse (Steam says which): there it is the stylus, and the gamepad is still what is played with)
            static const bool s_handheld = SDL_getenv("SteamDeck") != nullptr;
            if (SDL_GetMouseFocus() == window && (SDL_GetMouseState(&mouse_x, &mouse_y) & SDL_BUTTON_LMASK) && !(s_handheld && pad)) menu.controls.used(false), shared.device = 0;
            shared.pad_play = menu.controls.pad_used();
            const std::array<uint32_t, 2> told{shared.tutorial_told[0].load(), shared.tutorial_told[1].load()};
            if (shared.started.load() == 1 && told != settings.tutorial) {  // (told: not again, whatever happens)
                settings.tutorial = told;
                save_settings(settings_path, settings);
            }
        }
#endif
        // The actions held (none while the menu is open). What closed the menu (Enter is Start, the gamepad's right face
        // button A, a click a touch) is not the game's until it is let go.
        const ph::PadNow pad_now = read_pad(pad);
        const uint32_t mouse_held = SDL_GetMouseFocus() == window ? SDL_GetMouseState(nullptr, nullptr) : 0u;
        const auto hold = [&] {
            return testing ? ph::ActionSet(0)
                           : held_actions.update(controls, SDL_GetKeyboardState(nullptr), mouse_held, pad ? &pad_now : nullptr, settings.stick || controls.direct);
        };
        ph::ActionSet held = hold();
#ifndef __ANDROID__
        {   // The gamepad's axes press things too (a trigger, a stick's way): asked for, or when they begin to.
            const ph::Binding asked = axis_ask.update(pad ? &pad_now : nullptr, menu.capturing());
            if (asked) {
                ph::MenuState ms = menu_state();
                menu_done(ms, menu.capture(asked, ms));
            }
            if (asked) held = hold();
            const ph::ActionSet by_axis = held_actions.by_stick() | held_actions.by_trigger();
            const ph::ActionSet begun = asked ? 0 : by_axis & ~axis_was;
            axis_was = by_axis;
            for (int i = 0; i < ph::kActionCount; i++) {
                const ph::Action a = ph::Action(i);
                if (!(begun & ph::action_bit(a))) continue;
                if (menu.open) {
                    const SDL_Scancode k = menu.key_for(ph::Binding{ph::Binding::Axis, 0}, a);
                    if (k == SDL_SCANCODE_UNKNOWN || menu.capturing()) continue;
                    ph::MenuState ms = menu_state();
                    menu_done(ms, menu.key(k, ms));
                } else if (i >= ph::kDsButtons || (held_actions.by_trigger() & ph::action_bit(a))) {
                    press(a, ph::Binding{ph::Binding::Axis, 0});
                }
            }
        }
#endif
        if (!testing) shared.actions = held;  // (a script says what is)
        if (menu_was_open && !menu_open) {
            held_over = held & ph::closing(controls);
            stylus.ignore_press();
        }
        if (menu_open && !menu_was_open) shared.hold_opened = true;
        menu_was_open = menu_open;
        held_over &= held;
        const ph::ActionSet live = menu_open ? 0 : held & ~held_over, begun = live & ~held_was;
        held_was = held;
        uint32_t ds_held = uint32_t(live & ph::kDsButtonSet);
#ifndef __ANDROID__
        {
            const ph::StartHold::Out start = start_hold.update((held & ph::action_bit(ph::Action::Start)) != 0,
                                                               !menu_open && !(held_over & ph::action_bit(ph::Action::Start)), SDL_GetTicks());
            ds_held = (ds_held & ~uint32_t(ntr::KeyStart)) | (start.start ? uint32_t(ntr::KeyStart) : 0u);
            shared.start_part = start.part;
            if (start.menu && !testing) menu.open_at(ph::kPagePause), shared.hold_opened = true, publish(false);
        }
#endif
        shared.held = menu_open ? 0u : ds_held | ph::pad::held.load();
        // The analog stick: the gamepad's left stick or the phone's on-screen one, whichever is pushed farther; or the
        // keys that move Link.
        if (const int want = ph::pad::stick_mode.exchange(-1); want >= 0) settings.stick = want != 0;
        bool link_keys = false;
        for (const ph::Action a : {ph::Action::LinkUp, ph::Action::LinkDown, ph::Action::LinkLeft, ph::Action::LinkRight})
            link_keys |= controls[a][0] || controls[a][ph::kPadSlot];
        const bool analog = settings.stick || controls.direct;
        shared.stick_on = (analog || link_keys) && !menu_open;
        shared.direct_on = (controls.direct || new_controls_arg) && !menu_open;
        shared.moves_held = uint32_t((live & ph::kMoveSet) >> ph::kFirstMove) | (live & ph::action_bit(ph::Action::Item) ? kItemBit : 0u) |
                            (live & ph::action_bit(ph::Action::Lock) ? kLockBit : 0u);
        {   // (the right stick, where nothing else is on it)
            const auto free_axis = [&](int axis) {
                return ph::action_of(controls, ph::Binding::axis(axis, false)) == ph::Action::None &&
                       ph::action_of(controls, ph::Binding::axis(axis, true)) == ph::Action::None;
            };
            const bool use = pad && !menu_open && free_axis(SDL_GAMEPAD_AXIS_RIGHTX) && free_axis(SDL_GAMEPAD_AXIS_RIGHTY);
            shared.right_x = use ? int(pad_now.axis[SDL_GAMEPAD_AXIS_RIGHTX]) * 1000 / 32767 : 0;
            shared.right_y = use ? int(pad_now.axis[SDL_GAMEPAD_AXIS_RIGHTY]) * 1000 / 32767 : 0;
        }
        shared.aim_speed = controls.aim_speed;
        shared.draw_slow = controls.draw_slow;
        shared.stick_dead = int(std::lround(ph::link_dead_zone(controls.dead_zone) * 1000.0f));
        {
            float sx = float(ph::pad::stick_x.load()) / 1000.0f, sy = float(ph::pad::stick_y.load()) / 1000.0f;
            if (!analog) sx = sy = 0;
            if (pad && analog) {
                const float gx = float(pad_now.axis[SDL_GAMEPAD_AXIS_LEFTX]) / 32767.0f;
                const float gy = float(pad_now.axis[SDL_GAMEPAD_AXIS_LEFTY]) / 32767.0f;
                if (std::hypot(gx, gy) > std::hypot(sx, sy)) sx = gx, sy = gy;
            }
            if (live & ph::kLinkSet) ph::link_direction(live, sx, sy);
            shared.stick_x = int(std::clamp(sx, -1.0f, 1.0f) * 1000.0f);
            shared.stick_y = int(std::clamp(sy, -1.0f, 1.0f) * 1000.0f);
        }
        // Fast-forward, and the microphone (generated noise for shouting, the blow sample): while held, or turned on and
        // off if the player would rather.
        if (shared.state_loaded.exchange(false)) toggles.clear();
        const ph::ActionSet on = toggles.update(controls, live, begun, pad != nullptr, analog) & (menu_open ? 0 : ~ph::ActionSet(0));
        shared.fast_forward = (on & ph::action_bit(ph::Action::FastForward)) != 0;
        shared.blow = (on & ph::action_bit(ph::Action::Shout)) != 0 || ph::pad::blow.load();
        shared.blow_sample = (on & ph::action_bit(ph::Action::Blow)) != 0 || ph::pad::blow_sample.load();
        // The lid: closed while its key is held (or the pad's Lid button is on).
        ntr::set_lid_closed((live & ph::action_bit(ph::Action::Lid)) != 0 || ph::pad::lid.load() || shared.lid_now.load());
        // Choices from the Android app's on-screen pad and menu.
        bool changed = false;
        if (const int want = ph::pad::show.exchange(-1); want >= 0 && want <= 2) settings.layout = Layout(want), changed = true;
        if (const int want = ph::pad::smooth.exchange(-1); want >= 0) settings.smooth = want != 0, changed = true;
        if (const int want = ph::pad::hd_text.exchange(-1); want >= 0) {
            settings.hd_text = want != 0;
            ph::set_hd_text_enabled(settings.hd_text);
            changed = true;
        }
        if (const int want = ph::pad::stretch.exchange(-1); want >= 0) settings.stretch = want != 0, changed = true;
        bool video = false;
        if (const int want = ph::pad::wide_mode.exchange(-1); want >= 0 && want <= 2) {
            const bool on = want != 0;
            const int mode = on ? want : settings.wide_mode;
            if (settings.wide != on || (on && settings.wide_mode != mode))
                settings.wide = on, settings.wide_mode = mode, changed = video = true;
        }
        if (const int want = ph::pad::textures.exchange(-1); want >= 0 && want <= 2 && want != settings.textures)
            settings.textures = want, changed = video = true;
        if (const int want = ph::pad::fixes.exchange(-1); want >= 0 && want <= 3 && want != settings.fixes)
            settings.fixes = want, changed = video = true;
        if (const int want = ph::pad::compute.exchange(-1); want >= 0 && (want != 0) != settings.compute)
            settings.compute = want != 0, changed = video = true;
        ph::pad::compute_failed = shared.compute_failed.load();
        if (const int want = ph::pad::video.exchange(-1); want >= 0) {  // (gpu << 8) | scale
            settings.gpu = (want >> 8) != 0;
            if (std::find(std::begin(kScales), std::end(kScales), want & 0xFF) != std::end(kScales)) settings.scale = want & 0xFF;
            changed = video = true;
        }
        ph::pad::gpu_failed = shared.gpu_failed.load();
        if (ph::pad::resume_request.exchange(false)) {  // (the phone's Quit, before it ends the app)
            shared.resume_done = false;
            if (testing || shared.started.load() != 1) shared.resume_done = true;
            else shared.state_save = kResumeSlot;
        }
        ph::pad::resume_done = shared.resume_done.load();
        if (const int slot = ph::pad::state_save.exchange(0); slot >= 1 && slot <= kSlots) shared.state_save = slot;
        if (const int slot = ph::pad::state_load.exchange(0); slot >= 1 && slot <= kSlots) shared.state_load = slot;
        if (changed) publish(video);

        // The stylus: the mouse's left button or the finger, where the touch screen is shown.
        float mx = 0, my = 0;
        bool down = !menu_open && (SDL_GetMouseState(&mx, &my) & SDL_BUTTON_LMASK) && SDL_GetMouseFocus() == window;
        mx *= density, my *= density;  // (window coordinates to pixels)
        if (finger_down && !menu_open) down = true, mx = finger_x, my = finger_y;
        const int wide_extra = settings.wide ? shared.wide_extra.load() : 0, wide_layer = shared.wide_layer.load();
        const ph::Views views = ph::views_for(float(win_pw), float(win_ph), settings.layout, shared.auto_view(),
                                              settings.stretch, wide_extra, wide_layer, settings.decorated(), settings.console(),
                                              settings.always_both());
#ifndef __ANDROID__
        // The mouse's cursor: the game's stylus, as big as its pixels are.
        if (settings.stylus && shared.showcase.rects.size() >= size_t(kShowcaseSprites)) {
            const ph::SpriteRect src = shared.showcase.rects[kShPen];
            const int n = std::clamp(int(std::lround(std::max(views.bottom_shown ? views.bottom.h : 0.0f, views.top_shown ? views.top.h : 0.0f) / 192.0f)), 1, 5);
            if (n != pen_cursor_n && src.w > 0) {
                pen_cursor_n = n;
                std::vector<uint32_t> big(size_t(src.w * n) * size_t(src.h * n));
                for (int y = 0; y < src.h * n; y++)
                    for (int x = 0; x < src.w * n; x++)
                        big[size_t(y) * size_t(src.w * n) + size_t(x)] = shared.showcase.rgba[size_t(src.y + y / n) * size_t(shared.showcase.width) + size_t(src.x + x / n)];
                SDL_Surface* s = SDL_CreateSurfaceFrom(src.w * n, src.h * n, SDL_PIXELFORMAT_RGBA32, big.data(), src.w * n * 4);
                SDL_Cursor* c = s ? SDL_CreateColorCursor(s, n * 3 / 2, src.h * n - 1 - n * 3 / 2) : nullptr;  // (its tip)
                SDL_DestroySurface(s);
                std::fprintf(stderr, "cursor: the stylus, %dx%d%s\n", src.w * n, src.h * n, c ? "" : ": not made");
                if (c) {
                    SDL_SetCursor(c);
                    if (pen_cursor) SDL_DestroyCursor(pen_cursor);
                    pen_cursor = c;
                }
            }
        }
        menu.screen = ph::pause_place(views);
        menu.touch = views.bottom_shown ? views.bottom : ph::Rect{};
#endif
        // (a touch that began on the touch screen stays on it, at its edge, as against the DS's frame: stylus.hpp)
        const bool touching = stylus.update(down, ph::touch_screen(views), mx, my);
        if (touching) {
            int tx = 0, ty = 0;
            std::array<ph::HudMove, 32> hud{};
            int hud_count = 0;
            if (wide_layer == 1 && wide_extra) {
                std::lock_guard<std::mutex> lock(shared.hud_mutex);
                hud = shared.hud;
                hud_count = shared.hud_count;
            }
            ph::to_ds(views.bottom, wide_layer == 1 ? wide_extra : 0, mx, my, tx, ty, hud.data(), hud_count);
            shared.touch_x = tx;
            shared.touch_y = ty;
        }
        shared.touching = touching;
        {   // (the mouse, moved lately over the touch screen: an item is aimed at it. Not while a gamepad is played with.)
            static float s_mx = -1, s_my = -1;
            static uint64_t s_moved = 0;
            float x = 0, y = 0;
            SDL_GetMouseState(&x, &y);
            if (x != s_mx || y != s_my) s_mx = x, s_my = y, s_moved = SDL_GetTicks();
            x *= density, y *= density;
            int at = -1;
#ifndef __ANDROID__
            const bool pad_play = menu.controls.pad_used();
#else
            const bool pad_play = true;
#endif
            if (!pad_play && s_moved && SDL_GetTicks() - s_moved < 3000 && SDL_GetMouseFocus() == window && views.bottom_shown &&
                views.bottom.contains(x, y)) {
                int tx = 0, ty = 0;
                ph::to_ds(views.bottom, wide_layer == 1 ? wide_extra : 0, x, y, tx, ty);
                at = tx | ty << 16;
            }
            shared.mouse_aim = at;
        }
#ifndef __ANDROID__
        // The mouse kept on the touch screen (the system stops it at the edges), but while the menu is open.
        {
            const bool playing = shared.started.load() == 1 && !menu_open && !testing && !hidden_arg && !quit_deadline &&
                                 (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS);
            const ph::PointRect want = ph::mouse_frame(ph::mouse_mode(settings.mouse, pen || absolute_driver), views, density,
                                                       playing, stylus.dragging() && !finger_down);
            if (want != mouse_kept) {
                mouse_kept = want;
                const SDL_Rect area{want.x, want.y, want.w, want.h};
                if (!SDL_SetWindowMouseRect(window, want.w > 0 ? &area : nullptr))
                    std::fprintf(stderr, "mouse: cannot be kept on the touch screen: %s\n", SDL_GetError());
            }
        }
#else
        (void)mouse_kept, (void)pen, (void)absolute_driver;
#endif

#ifdef __ANDROID__
        if (!renderer) {  // (the game thread draws)
            SDL_Delay(2);
        } else {
        // The fallback: draw the newest frame (vsync paces this loop to the display).
        bool fresh = false;
        {
            std::lock_guard<std::mutex> lock(shared.frame_mutex);
            if (shared.frame_new) {
                pixels = shared.frame;
                shared.frame_new = false;
                fresh = true;
            }
        }
        if (fresh) SDL_UpdateTexture(texture, nullptr, pixels.data(), kW * int(sizeof(uint32_t)));
        SDL_SetTextureScaleMode(texture, settings.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        const SDL_FRect top{0, 0, float(kW), float(kH)}, bottom{0, float(kH), float(kW), float(kH)};
        const SDL_FRect top_at{views.top.x, views.top.y, views.top.w, views.top.h};
        const SDL_FRect bottom_at{views.bottom.x, views.bottom.y, views.bottom.w, views.bottom.h};
        if (views.top_shown) SDL_RenderTexture(renderer, texture, &top, &top_at);
        if (views.bottom_shown) SDL_RenderTexture(renderer, texture, &bottom, &bottom_at);
        // Frames per second: the game's frames that reached the screen, counted over a second.
        if (fresh) fps_frames++;
        if (const uint64_t now = SDL_GetTicks(); now - fps_since >= 1000) {
            ph::pad::game_fps10 = int(fps_frames * 10000 / (now - fps_since));
            fps_frames = 0;
            fps_since = now;
        }
        if (ph::pad::fps.load()) {
            char text[16];
            std::snprintf(text, sizeof text, "%d.%d", ph::pad::game_fps10.load() / 10, ph::pad::game_fps10.load() % 10);
            const float k = std::max(1.0f, float(win_ph) / 360.0f);  // (8x8 text, scaled to the screen)
            SDL_SetRenderScale(renderer, k, k);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 160);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            const SDL_FRect box{2, 2, 8.0f * float(std::strlen(text)) + 4, 12};
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderDebugText(renderer, 4, 4, text);
            SDL_SetRenderScale(renderer, 1, 1);
        }
        if (const std::string note = shared.current_note(); !note.empty()) {  // "Saved to slot 3"
            const float k = std::max(1.0f, float(win_ph) / 360.0f);
            const float tw = 8.0f * float(note.size()), lw = float(win_pw) / k, lh = float(win_ph) / k;
            SDL_SetRenderScale(renderer, k, k);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 192);
            const SDL_FRect box{(lw - tw) / 2 - 6, lh - 26, tw + 12, 16};
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderDebugText(renderer, (lw - tw) / 2, lh - 22, note.c_str());
            SDL_SetRenderScale(renderer, 1, 1);
        }
        {
            ph::AchievementToast toast;
            if (shared.achievements.active_toast(SDL_GetTicks(), toast)) {
                const float k = std::max(1.0f, float(win_ph) / 360.0f);
                const std::string line = ph::tr("TROPHY: ", "LOGRO: ") + toast.title + " (+" + std::to_string(toast.points) + " pts)";
                const float tw = 8.0f * float(line.size()), lw = float(win_pw) / k;
                SDL_SetRenderScale(renderer, k, k);
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer, 22, 24, 34, 232);
                const SDL_FRect box{(lw - tw) / 2 - 8, 8, tw + 16, 18};
                SDL_RenderFillRect(renderer, &box);
                SDL_SetRenderDrawColor(renderer, 245, 197, 66, 255);
                SDL_RenderDebugText(renderer, (lw - tw) / 2, 13, line.c_str());
                SDL_SetRenderScale(renderer, 1, 1);
            }
        }
        SDL_RenderPresent(renderer);
        if (!fresh) SDL_Delay(1);
        }
#else
        (void)fps_since, (void)fps_frames;
        SDL_Delay(2);  // (the game thread draws; this loop only reads input)
#endif

        if (SDL_GetTicks() - last_flush > 2000) {
            flush_save();
            last_flush = SDL_GetTicks();
        }
        if (quit_deadline && (shared.resume_done.load() || SDL_GetTicks() > quit_deadline)) shared.quit = true;
    }

    shared.quit = true;
    SDL_SetWindowMouseRect(window, nullptr);
    SDL_WaitThread(thread, nullptr);
    ph::pad::achievements.store(nullptr);
#ifdef __ANDROID__
    if (lifecycle_watch_registered) SDL_RemoveEventWatch(watch_android_lifecycle, &shared);
#endif
    flush_save();
    if (shared.started == -1) error_box(shared.start_error, window);
    if (!testing) save_settings(settings_path, settings);
    const int rc = shared.started == -1 ? 1 : shared.exit_code;
    if (rc != 0 && ntr::last_fatal()[0]) error_box(std::string("The game stopped: ") + ntr::last_fatal(), window);
    if (pad) SDL_CloseGamepad(pad);
    if (audio) SDL_DestroyAudioStream(audio);
#ifdef __ANDROID__
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
#endif
    SDL_DestroyWindow(window);
    SDL_Quit();
    return rc;
}
