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
//                        [--fixes 0-3] [--language auto|en|fr|de|it|es] [--hd-text]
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
#include "autosave.hpp"
#include "controls.hpp"
#include "file_write.hpp"
#include "game_module.hpp"
#include "layout.hpp"
#include "ntr/rom.hpp"
#include "ntr/runtime.hpp"
#include "pad_input.hpp"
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
    bool hd_text = false; // render OBJ dialogue text with an embedded vector TrueType font
    bool interp = false;  // 3D at 60 fps: the game's 20/30 Hz scenes blended in between (gx_stream.cpp)
    int display = 0;      // the monitor the window opens on: 0 the primary one, -1 the first other one, N the Nth
    bool vsync = true;    // swaps wait for the display's refresh: no tearing (the 3D at 60 makes it plain)
#ifdef __ANDROID__
    int autosave = 0;     // (its menu has no page for them)
#else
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
        else if (k == "wide") s.wide = v == "1";
        else if (k == "wide_mode") s.wide_mode = std::clamp(std::atoi(v.c_str()), 1, 2);
        else if (k == "textures") s.textures = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "fixes") s.fixes = std::clamp(std::atoi(v.c_str()), 0, 3);
        else if (k == "language") {
            const int parsed = parse_language(v);
            if (parsed >= kLangAuto) s.language = parsed;
        }
        else if (k == "hd_text") s.hd_text = v == "1";
        else if (k == "interp") s.interp = v == "1";
        else if (k == "display") s.display = v == "other" ? -1 : std::clamp(std::atoi(v.c_str()), -1, 16);
        else if (k == "vsync") s.vsync = v != "0";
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
    f << "interp=" << (s.interp ? 1 : 0) << "\n";
    f << "display=" << (s.display < 0 ? std::string("other") : std::to_string(s.display)) << "\n";
    f << "vsync=" << (s.vsync ? 1 : 0) << "\n";
    f << "autosave=" << s.autosave << "\n";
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
struct ScriptStep {
    uint64_t frame = 0, frames = 4;
    uint32_t buttons = 0;
    int tx = -1, ty = -1;
    std::string shot;
    bool quit = false;
    bool blow = false;  // the microphone hears blowing
    int save_slot = 0, load_slot = 0;  // savestate N / loadstate N
    std::string winshot;
    int win_w = 0, win_h = 0;
    int menu_page = -1, menu_line = 0, menu_redraws = 0;
    int controls_tab = 0;
    bool controls_pad = false, controls_ask = false;
    std::string bind;
};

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
        } else if (cmd == "blow") {
            s.blow = true;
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
                                                             {"dynamic", ph::ControlsPage::kDynamic}};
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
              kShowcaseSprites = kShHourglass + 1;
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
    // Continue: load the resume state as soon as the game runs. `resume`: write one when the app quits or goes to the
    // background (not in scripted test runs).
    void set_resume(bool continue_at_start, bool resume) { continue_ = continue_at_start, resume_ = resume; }
    void set_gl(ph::GlPresenter* gl) { gl_ = gl; }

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
        {   // (a finger on the touch screen comes first, and the stick's stylus is lifted before it: touch_turns.hpp)
            const ph::Touch player{touching, tx, ty};
            ph::Touch stick;
            if (live && s_.stick_on.load()) {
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
                if (st.tx >= 0) touching = true, tx = st.tx, ty = st.ty;
                if (st.blow) blow = true;
            }
        }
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
            const bool input = (held | pressed) != 0 || touching;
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
            c.tab = st.controls_tab, c.device = st.controls_pad;
            c.on_tabs = st.menu_line < 0;
            if (c.tab == ph::ControlsPage::kAdvanced) c.row = std::max(1, st.menu_line), c.col = st.controls_pad ? ph::kPadSlot : 0;
            if (c.tab == ph::ControlsPage::kDynamic) c.button = ph::Action(std::clamp(st.menu_line, 0, ph::kDsButtons - 1));
            if (st.controls_ask) c.ask(c.tab == ph::ControlsPage::kAdvanced ? ph::Action(c.line(c.row).what) : c.button,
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
            if (menu.open) controls = s_.controls;
            video_dirty = s_.video_dirty;
            s_.video_dirty = false;
        }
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
        menu.screen = v.bottom_shown ? v.bottom : ph::Rect{};
        const int extra = v.console >= 0 ? 0 : wide_extra;
        rt_->set_hud_inside(v.console >= 0);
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
                              : view.layout == Layout::Auto && s_.auto_view().mode != ph::AutoView::Stacked
                                  ? s_.auto_view().main : 1;  // the screen the player looks at
            ph::MenuArt art;
            art.now = SDL_GetTicks();
            art.seconds = float(art.now % 3600000) / 1000.0f;
            art.held = s_.actions.load();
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

    // Layout::Auto: what the game shows this frame, settled once it has held for three quarters of a second, and then
    // kept at least two seconds (the intro's logos and fades changed it every few frames: the screens grew and shrank
    // over and over). Measured in Phantom Hourglass (bench\senales.ps1):
    //   both screens in 3D, no HUD (intro, title, a shop: sooner, it is sure) -> both stacked, one tall picture;
    //   (the software renderer does not know the HUD: taken as without it)
    //   both screens in 3D with the HUD (a boss seen from above)             -> the touch screen big, the other small;
    //   the other screen shows nothing (a dialogue over a black top screen)  -> only the 3D screen;
    //   no HUD for half a second and the 3D on top (intro, title, menus)     -> both stacked, one tall picture;
    //   else (the game: the 3D below and the map above, or the map brought down to draw on, the 3D above)
    //                                                                        -> the touch screen big, the other small.
    // (The 3D below without a HUD, e.g. a talk in the field, stays big/small: no layout change for every talk.)
    void settle_auto_view(const ntr::Frame& f) {
        ph::AutoView c;
        if (f.dual_3d) c.mode = f.hud_absent >= 12 || f.top ? ph::AutoView::Stacked : ph::AutoView::BigSmall, c.main = 1;
        else if (f.other_blank) c.mode = ph::AutoView::Single, c.main = f.engine_a_top ? 0 : 1;
        else if (f.hud_absent >= 30 && f.engine_a_top) c.mode = ph::AutoView::Stacked;
        else c.mode = ph::AutoView::BigSmall, c.main = 1;
        if (c.mode == auto_cand_.mode && c.main == auto_cand_.main) {
            if (auto_cand_frames_ < 1000) auto_cand_frames_++;
        } else {
            auto_cand_ = c, auto_cand_frames_ = 0;
        }
        if (auto_hold_ > 0) auto_hold_--;
        const int settle = f.dual_3d && c.mode == ph::AutoView::Stacked ? 15 : 45;
        if (auto_cand_frames_ >= settle && auto_hold_ == 0 &&
            (auto_cand_.mode != s_.auto_mode.load() || auto_cand_.main != s_.auto_main.load())) {
            std::fprintf(stderr, "layout: auto -> %s (main %s)\n",
                         auto_cand_.mode == ph::AutoView::Single ? "single" : auto_cand_.mode == ph::AutoView::Stacked ? "stacked" : "big+small",
                         auto_cand_.main == 0 ? "top" : "bottom");
            s_.auto_main = auto_cand_.main;
            s_.auto_mode = int(auto_cand_.mode);
            s_.auto_swapped = false;  // (a new situation: its big screen again)
            auto_hold_ = 120;
        }
    }
    ph::AutoView auto_cand_{};
    int auto_cand_frames_ = 0;
    int auto_hold_ = 0;  // frames the layout stays as it is after a change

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
        if (v.top_shown && v.bottom_shown && v.small_layer < 0) {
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

    // The Phantom Hourglass's picture with its sand where the time is, falling.
    void turn_sand() {
        const ph::SpriteAtlas& atlas = s_.showcase;
        if (!glass_tried_ && atlas.rects.size() >= size_t(kShowcaseSprites)) {
            glass_tried_ = true;
            if (!glass_.build(atlas, atlas.rects[kShHourglassLow], atlas.rects[kShHourglassFull]))
                std::fprintf(stderr, "showcase: the hourglass's sand cannot be told from its glass; as it is\n");
        }
        if (!glass_.ok()) return;
        const ph::Achievements::Progress p = s_.achievements.progress();
        const float level = p.sand_frames ? std::min(1.0f, float(p.sand_left) / float(p.sand_frames)) : 1.0f;
        const int step = int(SDL_GetTicks() / 90 % 1000000), grains = glass_.grains_above(level);
        if (step == glass_step_ && grains == glass_grains_) return;
        glass_step_ = step, glass_grains_ = grains;
        gl_->update_sprite(atlas.rects[kShHourglass], glass_.picture(level, step).data());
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
            gl_->sprite(src, dst, !got, kSilhouette);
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
        const auto period = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(kFrameSeconds));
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
// ---- first-run setup (PC): the player's ROM → ph_game.dll in the data folder, built here (game_builder.cpp) ----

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
    bool fps_probe_arg = false, hd_text_arg = false, setup_arg = false, interp_arg = false;
    int display_arg = 0;
    bool display_set = false, no_vsync_arg = false, plain_frame_arg = false;
    int autosave_arg = -1;
    bool gx_probe_arg = false, hidden_arg = false;  // (unattended tests: GX stream statistics, no window shown)
    uint64_t gx_dump_arg = 0;
    std::string frame_arg, ds_model_arg, frame_color_arg;
    std::string renderer_arg, textures_arg;
    int scale_arg = 0, fixes_arg = -1, language_arg = -2;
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
        else if (a == "--language" && has) {
            language_arg = parse_language(argv[++i]);
            if (language_arg < kLangAuto) {
                std::fprintf(stderr, "unknown language %s (expected auto, en, fr, es, ja, de or it)\n", argv[i]);
                return 2;
            }
        }
        else if (a == "--hd-text") hd_text_arg = true;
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
        settings.interp = ms.interp;
        settings.vsync = ms.vsync;
        settings.autosave = ms.autosave;
        settings.frame = ms.frame;
        settings.ds_model = ms.ds_model;
        settings.frame_color = ms.frame_color;
        settings.mouse = ph::MouseFrame(ms.mouse);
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
    bool menu_was_open = false;
    [[maybe_unused]] int stick_nav = 0;  // the stick's direction in the menu (0: at rest)
    [[maybe_unused]] ph::ActionSet axis_was = 0;  // the actions the gamepad's axes held
    [[maybe_unused]] ph::AxisAsk axis_ask;
    // A pointer the system cannot stop at an edge: a pen; on X11, where a compositor (the Steam Deck's) sends fingers as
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
            shared.pressed |= uint32_t(ph::action_bit(a));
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
                    menu.controls.used(true);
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
                menu.controls.used(true);
                ph::MenuState ms = menu_state();
                menu_done(ms, menu.key(SDL_Scancode(dir), ms));
            }
            stick_nav = dir;
        }
#endif
        // The actions held (none while the menu is open). What closed the menu (Enter is Start, the gamepad's right face
        // button A, a click a touch) is not the game's until it is let go.
        const ph::PadNow pad_now = read_pad(pad);
        const uint32_t mouse_held = SDL_GetMouseFocus() == window ? SDL_GetMouseState(nullptr, nullptr) : 0u;
        const auto hold = [&] {
            return testing ? ph::ActionSet(0)
                           : held_actions.update(controls, SDL_GetKeyboardState(nullptr), mouse_held, pad ? &pad_now : nullptr, settings.stick);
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
        menu_was_open = menu_open;
        held_over &= held;
        const ph::ActionSet live = menu_open ? 0 : held & ~held_over, begun = live & ~held_was;
        held_was = held;
        shared.held = menu_open ? 0u : uint32_t(live & ph::kDsButtonSet) | ph::pad::held.load();
        // The analog stick: the gamepad's left stick or the phone's on-screen one, whichever is pushed farther; or the
        // keys that move Link.
        if (const int want = ph::pad::stick_mode.exchange(-1); want >= 0) settings.stick = want != 0;
        bool link_keys = false;
        for (const ph::Action a : {ph::Action::LinkUp, ph::Action::LinkDown, ph::Action::LinkLeft, ph::Action::LinkRight})
            link_keys |= controls[a][0] || controls[a][ph::kPadSlot];
        shared.stick_on = (settings.stick || link_keys) && !menu_open;
        shared.stick_dead = int(std::lround(ph::link_dead_zone(controls.dead_zone) * 1000.0f));
        {
            float sx = float(ph::pad::stick_x.load()) / 1000.0f, sy = float(ph::pad::stick_y.load()) / 1000.0f;
            if (!settings.stick) sx = sy = 0;
            if (pad && settings.stick) {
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
        const ph::ActionSet on = toggles.update(controls, live, begun, pad != nullptr, settings.stick) & (menu_open ? 0 : ~ph::ActionSet(0));
        shared.fast_forward = (on & ph::action_bit(ph::Action::FastForward)) != 0;
        shared.blow = (on & ph::action_bit(ph::Action::Shout)) != 0 || ph::pad::blow.load();
        shared.blow_sample = (on & ph::action_bit(ph::Action::Blow)) != 0 || ph::pad::blow_sample.load();
        // The lid: closed while its key is held (or the pad's Lid button is on).
        ntr::set_lid_closed((live & ph::action_bit(ph::Action::Lid)) != 0 || ph::pad::lid.load());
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
        menu.screen = views.bottom_shown ? views.bottom : ph::Rect{};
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
