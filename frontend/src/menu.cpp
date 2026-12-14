#include "menu.hpp"
#include "frame_colors.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "gl_present.hpp"

namespace ph {

namespace {

// The decorated frame's colours ("Mar de noche": the night sea's blues, its two golds).
constexpr uint32_t kShade = 0x66040A18, kPanel = 0xF20A1224, kRow = 0xFF1C2C4E, kRowOff = 0xFF121C34,
                   kAccent = 0xFFD6B468, kWhite = 0xFFF4EFE0, kHint = 0xFF8C9CBC, kOff = 0xFF56647E,
                   kEmpty = 0xFF0C1528, kGold = 0xFFF5C542, kGoldBg = 0xFF2D2514, kDanger = 0xFF9E3A3A,
                   kGoldLine = 0xFFD6B468, kGoldDeep = 0xFF96783C;

std::vector<const AchievementView*> filtered_achievements(const AchievementsSnapshot& snap, int filter) {
    std::vector<const AchievementView*> out;
    out.reserve(snap.items.size());
    for (const auto& a : snap.items) {
        if (filter == 1 && !a.unlocked) continue;
        if (filter == 2 && a.unlocked) continue;
        out.push_back(&a);
    }
    return out;
}

enum RowId { kScreen, kFrame, kModel, kColor, kMouse, kRenderer, kResolution, kTextures, kFixes, kMotion, kVsync, kPicture, kHdText, kSize, kWide, kFps, kFullscreen, kStick, kAutosave, kClock, kLanguage,
             kContinue, kQuit, kRowCount };
constexpr int kScales[] = {2, 4, 6, 8};
constexpr int kUsaLanguages[] = {-1, 1, 2, 5};        // Auto, English, French, Spanish (AZEE)
constexpr int kEurLanguages[] = {-1, 1, 2, 3, 4, 5};  // Auto, English, French, German, Italian, Spanish (AZEP)
constexpr int kColumns = 4;  // of the save state slots
constexpr int kMinutes[] = {0, 5, 10, 15, 30};  // between autosaves

// The DS clock's hour as the row shows it: the one chosen, or (Real) the computer's now, where the arrows start from.
int clock_hour(const MenuState& s) {
    if (s.clock >= 0) return s.clock;
    const std::time_t now = std::time(nullptr);
    const std::tm* local = std::localtime(&now);
    return local ? local->tm_hour : 12;
}

}  // namespace

Rect Menu::panel(float win_w, float win_h, float ui) {
    const float w = std::min(win_w, std::max(420.0f * ui, win_w * 0.42f));
    return {win_w - w, 0, w, win_h};
}

Menu::Geometry Menu::geometry(const MenuState& s, float win_w, float win_h, float ui) {
    Geometry g;
    g.panel = panel(win_w, win_h, ui);
    const Rect& p = g.panel;
    const float pad = 16 * ui, text = 16 * ui, chip_h = 36 * ui, gap = 6 * ui;
    float y = pad + text * 2.2f;
    const float half = (p.w - 2 * pad - gap) / 2;
    const float third = (p.w - 2 * pad - 2 * gap) / 3;
    g.tabs = {
        Rect{p.x + pad, y, third, chip_h},
        Rect{p.x + pad + third + gap, y, third, chip_h},
        Rect{p.x + pad + 2 * (third + gap), y, third, chip_h},
    };
    y += chip_h + 18 * ui;

    // Settings: each row's label over its line of chips.
    std::vector<Row>& r = g.rows;
    r.resize(kRowCount);
    const std::string off = tr("Off", "No"), on = tr("On", "Sí");
    // (Spanish labels kept to ~12 letters: longer ones shrink to unreadable beside their chips)
    // (Auto: the screens follow what the game shows, main.cpp settle_auto_view; the chips in Layout's order)
    r[kScreen] = {tr("Screen", "Pantalla"), {tr("Touch", "Táctil"), tr("Top", "Arriba"), tr("Both", "Ambas"), "Auto"},
                  int(s.layout), {true, true, true, true}, {}, {}};
    // (in Surround's order. Mixed: the console when both screens are shown together -- the intro, the title, the menus,
    // a shop -- and the lines the rest of the time)
    r[kFrame] = {tr("Frame", "Marco"), {tr("None", "Nada"), tr("Simple", "Sencillo"), "DS", tr("Mixed", "Mixto")},
                 std::clamp(int(s.frame), 0, 3), {true, true, true, true}, {}, {}};
    {
        const bool ds = s.frame == Surround::Ds || s.frame == Surround::Mixed;
        r[kModel] = {tr("DS model", "Modelo DS"), {"DS", "Lite", "DSi", "DSi XL"}, std::clamp(s.ds_model, 0, 3),
                     {ds, ds, ds, ds}, {}, {}};
        Row& c = r[kColor];
        const int chosen = std::clamp(s.frame_color, 0, kFrameColorCount - 1);
        c = {"Color: " + tr(kFrameColors[chosen].en, kFrameColors[chosen].es), {}, chosen, {}, {}, {}};
        for (const FrameColor& f : kFrameColors) {
            c.choices.push_back(tr(f.en, f.es));
            c.enabled.push_back(s.frame != Surround::None);
            c.swatches.push_back(f.swatch);
        }
    }
    // (the touch screen's frame for the mouse, stylus.hpp: none, while it draws there, always; the menu frees it)
    r[kMouse] = {tr("Mouse", "Ratón"), {tr("Free", "Libre"), tr("On drag", "Al tocar"), tr("Framed", "Con marco")},
                 std::clamp(s.mouse, 0, 2), {true, true, true}, {}, {}};
    r[kRenderer] = {tr("Renderer", "Gráficos"), {"Software", "GPU", "Compute"}, !s.gpu ? 0 : s.compute ? 2 : 1,
                    {true, !s.gpu_failed, !s.gpu_failed}, {}, {}};
    {
        int chosen = 0;
        for (int i = 0; i < 4; i++)
            if (s.gpu && kScales[i] == s.scale) chosen = i + 1;
        r[kResolution] = {tr("Resolution", "Resolución"), {"1x", "2x", "4x", "6x", "8x"}, chosen,
                          {!s.gpu, s.gpu, s.gpu, s.gpu, s.gpu}, {}, {}};
    }
    const bool gl = s.gpu && !s.compute;  // texture filtering is only implemented by the classic OpenGL renderer
    r[kTextures] = {tr("3D textures (GPU)", "Texturas 3D"),
                    {tr("Pixels", "Píxeles"), tr("Smooth", "Suaves"), tr("Sharp", "Nítidas")}, gl ? s.textures : 0,
                    {true, gl, gl}, {}, {}};
    // (Seams: the GPU renderer's better polygons. Warp: textures the DS bends with the view, cut into a grid.)
    r[kFixes] = {tr("3D fixes", "Arreglos 3D"), {off, tr("Seams", "Bordes"), tr("Warp", "Curvas"), tr("Both", "Ambos")},
                 s.gpu ? s.fixes : s.fixes & 2, {true, s.gpu, true, s.gpu}, {}, {}};
    // (the game's 20/30 Hz 3D blended up to 60: gx_stream.cpp; one or two frames of latency)
    r[kMotion] = {tr("3D motion", "Fluidez 3D"), {tr("As on DS", "Como en DS"), "60 fps"}, s.interp ? 1 : 0,
                  {true, true}, {}, {}};
    r[kVsync] = {"VSync", {off, on}, s.vsync ? 1 : 0, {true, true}, {}, {}};
    r[kPicture] = {tr("Picture", "Imagen"), {tr("Sharp", "Nítida"), tr("Smooth", "Suave")}, s.smooth ? 1 : 0,
                   {true, true}, {}, {}};
    r[kHdText] = {tr("HD text", "Texto HD"), {off, on}, s.hd_text ? 1 : 0, {true, true}, {}, {}};
    r[kSize] = {tr("Picture size", "Tamaño"), {tr("Fit", "Ajustar"), tr("Stretch", "Estirar")},
                s.stretch ? 1 : 0, {true, true}, {}, {}};
    r[kWide] = {tr("Widescreen (test)", "Panorámica"), {"4:3", "16:9"}, s.wide && s.gpu ? 1 : 0,
                {true, s.gpu}, {}, {}};
    r[kFps] = {tr("FPS counter", "Ver FPS"),
               {off, tr("Top L", "Arr-I"), tr("Top R", "Arr-D"), tr("Bot L", "Ab-I"), tr("Bot R", "Ab-D")},
               s.fps ? s.fps_corner + 1 : 0, {true, true, true, true, true}, {}, {}};
    r[kFullscreen] = {tr("Fullscreen", "Ventana"), {tr("Off", "Normal"), tr("On", "Completa")}, s.fullscreen ? 1 : 0,
                      {true, true}, {}, {}};
    r[kStick] = {tr("Gamepad's left stick", "Stick izq."), {tr("D-pad", "Cruceta"), tr("Analog", "Analógico")},
                 s.stick ? 1 : 0, {true, true}, {}, {}};
    {
        int chosen = 0;
        for (int i = 0; i < 5; i++)
            if (s.autosave >= kMinutes[i]) chosen = i;
        r[kAutosave] = {tr("Autosave", "Autoguardado"), {off, "5 min", "10 min", "15 min", "30 min"}, chosen,
                        {true, true, true, true, true}, {}, {}};
    }
    {
        // (the hour: the earlier and the later one, either side of it; choosing any of the three sets it)
        const int hour = clock_hour(s);
        r[kClock] = {tr("DS clock", "Hora del DS"), {tr("Real", "Real"), "<", std::to_string(hour) + ":00", ">"},
                     s.clock < 0 ? 0 : 2, {true, true, true, true}, {}, {}};
    }
    {
        const int* codes = s.europe ? kEurLanguages : kUsaLanguages;
        const int count = s.europe ? 6 : 4;
        int chosen = -1;
        for (int i = 0; i < count; i++)
            if (codes[i] == s.language) chosen = i;
        const std::string lang = tr("Language (restart)", "Idioma");  // (the notice says it applies on restart)
        if (s.europe)
            r[kLanguage] = {lang, {"Auto", "EN", "FR", "DE", "IT", "ES"}, chosen,
                            {true, true, true, true, true, true}, {}, {}};
        else
            r[kLanguage] = {lang, {"Auto", "EN", "FR", "ES"}, chosen,
                            {true, true, true, true}, {}, {}};
    }
    r[kContinue] = {"", {s.resume_time.empty() ? tr("Continue: nothing yet", "Continuar: nada aún")
                                               : tr("Continue from ", "Continuar desde ") + s.resume_time},
                    -1, {!s.resume_time.empty()}, {}, {}};
    r[kQuit] = {"", {tr("Quit the game", "Salir del juego")}, -1, {true}, {}, {}};
    // Each row's label over its chips, or (when that does not fit the window) beside them.
    float stacked = y;
    for (const Row& row : r) stacked += (row.label.empty() ? 0 : text + 8 * ui) + chip_h + 14 * ui;
    const float room = win_h - pad - 10 * ui * 1.5f;  // (the hint's line under them)
    const bool beside = stacked > room;
    const float label_w = beside ? (p.w - 2 * pad) * 0.36f : 0;
    // (beside, a short window: the rows as low as it takes to show them all)
    const float row_h = beside ? std::min(chip_h + 8 * ui, std::max(1.0f, (room - 4 * ui - y) / float(kRowCount))) : 0;
    const float rch = beside ? row_h * chip_h / (chip_h + 8 * ui) : chip_h;
    const float ltext = beside ? std::min(text, rch * 0.55f) : text;
    float ry = y;
    for (Row& row : r) {
        float cx = p.x + pad, cwidth = p.w - 2 * pad;
        if (!row.label.empty()) {
            if (beside) {
                row.label_at = {cx, ry + (rch - ltext) / 2, label_w - gap, ltext};
                cx += label_w, cwidth -= label_w;
            } else {
                row.label_at = {cx, ry, cwidth, text};
                ry += text + 8 * ui;
            }
        }
        const int n = int(row.choices.size());
        const float cw = (cwidth - gap * float(n - 1)) / float(n);
        for (int i = 0; i < n; i++) row.chips.push_back({cx + float(i) * (cw + gap), ry, cw, rch});
        ry += beside ? row_h : chip_h + 14 * ui;
    }

    // Save states: a grid of cards (the picture, then the slot's number and time), then Save and Load.
    // (as high as the window has room for, over the buttons and the two lines of hints)
    const float cw = (p.w - 2 * pad - gap * float(kColumns - 1)) / float(kColumns);
    const float label = 10 * ui, heading = 26 * ui, rest = heading + 12 * ui + chip_h + 6 * ui + 8 * ui + 12 * ui * 3.6f + pad;
    constexpr int kSlotRows = (kStateSlots + kColumns - 1) / kColumns, kCardRows = kSlotRows + (kAutoSlots + kColumns - 1) / kColumns;
    const float fits = (win_h - y - rest) / float(kCardRows) - gap;
    const float ch = std::max(label + 22 * ui, std::min(cw * 0.75f + label + 10 * ui, fits)), th = ch - label - 10 * ui;
    const float tw = std::min(cw, th * 4 / 3);
    g.autos_y = y + float(kSlotRows) * (ch + gap) + 2 * ui;
    for (int i = 0; i < kStateCards; i++) {
        const int row = i < kStateSlots ? i / kColumns : kSlotRows + (i - kStateSlots) / kColumns;
        const float cx = p.x + pad + float(i % kColumns) * (cw + gap);
        const float cy = y + float(row) * (ch + gap) + (i < kStateSlots ? 0 : heading);
        g.cards[size_t(i)] = {cx, cy, cw, ch};
        g.thumbs[size_t(i)] = {cx + (cw - tw) / 2 + 2 * ui, cy + 2 * ui, tw - 4 * ui, th - 4 * ui};
    }
    const float by = y + float(kCardRows) * (ch + gap) + heading + 12 * ui;
    g.buttons = {Rect{p.x + pad, by, half, chip_h + 6 * ui}, Rect{p.x + pad + half + gap, by, half, chip_h + 6 * ui}};

    // Achievements page layout: summary header, filter chips, scrollable card list, bottom nav/reset bar
    const float ach_filter_y = y + 48 * ui;
    const float f_h = 30 * ui;
    g.ach_filters = {
        Rect{p.x + pad, ach_filter_y, third, f_h},
        Rect{p.x + pad + third + gap, ach_filter_y, third, f_h},
        Rect{p.x + pad + 2 * (third + gap), ach_filter_y, third, f_h},
    };
    const float list_top = ach_filter_y + f_h + 10 * ui;
    const float footer_h = 34 * ui + 24 * ui;
    const float list_h = std::max(80 * ui, win_h - pad - footer_h - list_top);
    g.ach_list = {p.x + pad, list_top, p.w - 2 * pad, list_h};
    const float nav_y = list_top + list_h + 8 * ui;
    g.ach_buttons = {
        Rect{p.x + pad, nav_y, third, 30 * ui},
        Rect{p.x + pad + third + gap, nav_y, third, 30 * ui},
        Rect{p.x + pad + 2 * (third + gap), nav_y, third, 30 * ui},
    };
    return g;
}

MenuResult Menu::choose(int row, int choice, MenuState& s) {
    switch (row) {
        case kScreen: s.layout = Layout(choice); break;
        case kFrame: s.frame = Surround(choice); break;
        case kModel:
            if (s.frame != Surround::Ds && s.frame != Surround::Mixed) return MenuResult::None;
            s.ds_model = choice;
            break;
        case kColor:
            if (s.frame == Surround::None) return MenuResult::None;
            s.frame_color = choice;
            break;
        case kMouse: s.mouse = choice; break;
        case kRenderer:
            if (choice >= 1 && s.gpu_failed) return MenuResult::None;
            s.gpu = choice >= 1;
            s.compute = choice == 2;
            break;
        case kResolution:
            if (!s.gpu || choice == 0) return MenuResult::None;  // (1x is the software renderer's)
            s.scale = kScales[choice - 1];
            break;
        case kTextures:
            if (choice != 0 && (!s.gpu || s.compute)) return MenuResult::None;
            s.textures = choice;
            break;
        case kFixes:
            if ((choice & 1) && !s.gpu) return MenuResult::None;
            s.fixes = choice;
            break;
        case kMotion: s.interp = choice == 1; break;
        case kVsync: s.vsync = choice == 1; break;
        case kPicture: s.smooth = choice == 1; break;
        case kHdText: s.hd_text = choice == 1; break;
        case kSize: s.stretch = choice == 1; break;
        case kWide:
            if (choice == 1 && !s.gpu) return MenuResult::None;
            s.wide = choice == 1;
            break;
        case kFps:
            s.fps = choice != 0;
            if (choice) s.fps_corner = choice - 1;
            break;
        case kFullscreen: s.fullscreen = choice == 1; break;
        case kStick: s.stick = choice == 1; break;
        case kAutosave: s.autosave = kMinutes[choice]; break;
        case kClock: {
            const int hour = clock_hour(s);
            s.clock = choice == 0 ? -1 : choice == 1 ? (hour + 23) % 24 : choice == 3 ? (hour + 1) % 24 : hour;
            break;
        }
        case kLanguage: s.language = (s.europe ? kEurLanguages : kUsaLanguages)[choice]; break;
        case kContinue: return s.resume_time.empty() ? MenuResult::None : MenuResult::Continue;
        case kQuit: return MenuResult::Quit;
        default: return MenuResult::None;
    }
    return MenuResult::Changed;
}

SDL_Scancode menu_key_for(int button, bool by_letter) {
    if (by_letter && (button == SDL_GAMEPAD_BUTTON_EAST || button == SDL_GAMEPAD_BUTTON_SOUTH))  // (A chooses, B goes back)
        button = button == SDL_GAMEPAD_BUTTON_EAST ? SDL_GAMEPAD_BUTTON_SOUTH : SDL_GAMEPAD_BUTTON_EAST;
    switch (button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return SDL_SCANCODE_UP;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return SDL_SCANCODE_DOWN;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return SDL_SCANCODE_LEFT;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return SDL_SCANCODE_RIGHT;
        case SDL_GAMEPAD_BUTTON_EAST:
        case SDL_GAMEPAD_BUTTON_START: return SDL_SCANCODE_RETURN;
        case SDL_GAMEPAD_BUTTON_SOUTH:
        case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        case SDL_GAMEPAD_BUTTON_GUIDE: return SDL_SCANCODE_ESCAPE;
        case SDL_GAMEPAD_BUTTON_WEST: return SDL_SCANCODE_S;   // (save states: save)
        case SDL_GAMEPAD_BUTTON_NORTH: return SDL_SCANCODE_L;  // (and load)
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return SDL_SCANCODE_TAB;
        default: return SDL_SCANCODE_UNKNOWN;
    }
}

void Menu::back() {
    controls.close();
    if (from_pause && page != kPagePause) page = kPagePause;
    else open = false;
    quit_armed = load_armed = save_armed = ach_reset_confirm = false;
    armed_row = -1;
}

// The settings' buttons: Continue loses what was played since, Quit ends the game. Asked for twice.
MenuResult Menu::press_button(int row, MenuState& s) {
    if (row == kContinue && s.resume_time.empty()) return MenuResult::None;
    if (armed_row != row) {
        armed_row = row;
        return MenuResult::None;
    }
    armed_row = -1;
    return choose(row, 0, s);
}

// The pause page's chosen line.
MenuResult Menu::choose_pause() {
    switch (pause_item) {
        case 0: back(); break;
        case 1: page = kPageStates; break;
        case 2: page = kPageSettings, selected = 0; break;
        case 3: page = kPageControls, controls.open(); break;
        case 4: page = kPageTrophies; break;
        default:
            if (quit_armed) return MenuResult::Quit;
            quit_armed = true;
            break;
    }
    return MenuResult::None;
}

MenuResult Menu::controls_did(ControlsPage::Result r) {
    if (r == ControlsPage::Result::Back) back();
    return r == ControlsPage::Result::Changed ? MenuResult::Changed : MenuResult::None;
}

MenuResult Menu::capture(const Binding& b, MenuState& s) {
    return capturing() ? controls_did(controls.capture(b, s)) : MenuResult::None;
}

SDL_Scancode Menu::pad_key(int button) const { return page == kPageControls ? controls.pad_key(button, by_letter) : menu_key_for(button, by_letter); }

SDL_Scancode Menu::key_for(const Binding& by, Action a) const {
    SDL_Scancode k = SDL_SCANCODE_UNKNOWN;
    if (by.kind == Binding::Key && uses(SDL_Scancode(by.code))) k = SDL_Scancode(by.code);
    if (by.kind == Binding::Button) k = pad_key(by.code);
    if (k != SDL_SCANCODE_UNKNOWN) return k;
    if (a == Action::Pause) return SDL_SCANCODE_ESCAPE;
    if (a == Action::Settings) return SDL_SCANCODE_F1;
    return by.kind == Binding::Key ? SDL_Scancode(by.code) : SDL_SCANCODE_UNKNOWN;
}

bool Menu::uses(SDL_Scancode key) {
    switch (key) {
        case SDL_SCANCODE_UP:
        case SDL_SCANCODE_DOWN:
        case SDL_SCANCODE_LEFT:
        case SDL_SCANCODE_RIGHT:
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_SPACE:
        case SDL_SCANCODE_ESCAPE:
        case SDL_SCANCODE_TAB:
        case SDL_SCANCODE_PAGEUP:
        case SDL_SCANCODE_PAGEDOWN:
        case SDL_SCANCODE_DELETE:
        case SDL_SCANCODE_BACKSPACE:
        case SDL_SCANCODE_F1:
        case SDL_SCANCODE_S:
        case SDL_SCANCODE_L: return true;
        default: return false;
    }
}

MenuResult Menu::key(SDL_Scancode key, MenuState& s) {
    if (quitting) return MenuResult::None;
    if (capturing()) return capture(Binding::key(key), s);
    if (page != kPageStates || key != SDL_SCANCODE_RETURN) load_armed = false;
    if (page != kPageStates || key != SDL_SCANCODE_S) save_armed = false;
    if (key != SDL_SCANCODE_RETURN && key != SDL_SCANCODE_SPACE) armed_row = -1;
    if (key == SDL_SCANCODE_ESCAPE) {
        back();
        return MenuResult::None;
    }
    if (key == SDL_SCANCODE_F1) {  // (the pause page: on to the settings; they close)
        if (page == kPagePause) page = kPageSettings, selected = 0;
        else open = false;
        controls.close();
        quit_armed = load_armed = save_armed = ach_reset_confirm = false;
        return MenuResult::None;
    }
    if (page == kPageControls) return controls_did(controls.key(key, s));
    if (page == kPagePause) {
        if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN) {
            pause_item = (pause_item + (key == SDL_SCANCODE_UP ? kPauseItems - 1 : 1)) % kPauseItems;
            quit_armed = false;
        }
        if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE) return choose_pause();
        return MenuResult::None;
    }
    if (key == SDL_SCANCODE_TAB) {
        page = (page + 1) % 3;
        ach_reset_confirm = false;
        return MenuResult::None;
    }
    if (page == 2) {
        const auto items = filtered_achievements(s.achievements, ach_filter);
        const int max_scroll = std::max(0, int(items.size()) - 1);
        if (key == SDL_SCANCODE_UP) ach_scroll = std::max(0, ach_scroll - 1);
        else if (key == SDL_SCANCODE_DOWN) ach_scroll = std::min(max_scroll, ach_scroll + 1);
        else if (key == SDL_SCANCODE_PAGEUP) ach_scroll = std::max(0, ach_scroll - 6);
        else if (key == SDL_SCANCODE_PAGEDOWN) ach_scroll = std::min(max_scroll, ach_scroll + 6);
        else if (key == SDL_SCANCODE_LEFT) { ach_filter = (ach_filter + 2) % 3; ach_scroll = 0; ach_reset_confirm = false; }
        else if (key == SDL_SCANCODE_RIGHT) { ach_filter = (ach_filter + 1) % 3; ach_scroll = 0; ach_reset_confirm = false; }
        return MenuResult::None;
    }
    if (page == 1) {  // arrows choose the slot; S saves to it, L (or Enter, twice) loads it
        const int i = card(s);
        int to = i;
        if (key == SDL_SCANCODE_LEFT) to = (i + kStateCards - 1) % kStateCards;
        if (key == SDL_SCANCODE_RIGHT) to = (i + 1) % kStateCards;
        if (key == SDL_SCANCODE_UP) to = (i + kStateCards - kColumns) % kStateCards;
        if (key == SDL_SCANCODE_DOWN) to = (i + kColumns) % kStateCards;
        if (to != i) return choose_card(to, s);
        if (key == SDL_SCANCODE_S) {  // (it may be a key that walks, with what was saved there lost)
            if (auto_slot) return MenuResult::None;  // (the program's own)
            if (s.slot_time[size_t(i)].empty() || save_armed) return save_armed = false, MenuResult::SaveState;
            save_armed = true;
            return MenuResult::None;
        }
        if (card_time(s, i).empty()) return MenuResult::None;
        // (Enter is also what chose this page, a gamepad's A what chooses everything: what was not saved would be lost)
        if (key == SDL_SCANCODE_RETURN && !load_armed) load_armed = true;
        else if (key == SDL_SCANCODE_L || key == SDL_SCANCODE_RETURN) return MenuResult::LoadState;
        return MenuResult::None;
    }
    const std::vector<Row> r = geometry(s, 1000, 1000, 1).rows;  // (choices only: the geometry does not matter here)
    if (key == SDL_SCANCODE_UP) selected = (selected + kRowCount - 1) % kRowCount;
    if (key == SDL_SCANCODE_DOWN) selected = (selected + 1) % kRowCount;
    const Row& row = r[size_t(selected)];
    const int n = int(row.choices.size());
    auto step = [&](int dir) {
        for (int i = 1; i < n; i++) {  // the next enabled choice that way
            const int c = (std::max(row.chosen, 0) + dir * i + n * 4) % n;
            if (row.enabled[size_t(c)]) return choose(selected, c, s);
        }
        return MenuResult::None;
    };
    // (the DS clock: the arrows an hour earlier and later, from Real too; A or Enter between Real and the hour)
    if (selected == kClock && (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT))
        return choose(kClock, key == SDL_SCANCODE_LEFT ? 1 : 3, s);
    if (selected == kClock && (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE))
        return choose(kClock, s.clock < 0 ? 2 : 0, s);
    if (key == SDL_SCANCODE_LEFT) return step(-1);
    if (key == SDL_SCANCODE_RIGHT) return step(1);
    if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE) {
        if (selected == kQuit || selected == kContinue) return press_button(selected, s);
        return step(1);
    }
    return MenuResult::None;
}

MenuResult Menu::choose_card(int to, MenuState& s) {
    auto_slot = to < kStateSlots ? 0 : to - kStateSlots + 1;
    if (auto_slot) return MenuResult::None;  // (the slot stays: it is what F5 and F8 use)
    s.slot = to + 1;
    return MenuResult::Changed;
}

void Menu::wheel(float delta_y, const MenuState& s, float win_w, float win_h) {
    if (open && page == kPageControls && win_w > 0) return controls.wheel(delta_y, win_w, win_h);
    if (!open || page != 2) return;
    const auto items = filtered_achievements(s.achievements, ach_filter);
    const int max_scroll = std::max(0, int(items.size()) - 1);
    const int step = delta_y > 0 ? -3 : (delta_y < 0 ? 3 : 0);
    ach_scroll = std::clamp(ach_scroll + step, 0, max_scroll);
}

Menu::PauseGeometry Menu::pause_geometry(float win_w, float win_h) const {
    PauseGeometry g;
    g.u = std::max(0.1f, std::min(win_w, win_h) / 900.0f);
    // (whole scales, so the letters' pixels are all the same size; in between only where that would be too small)
    const auto whole = [](float k) { return k >= 1.5f ? std::round(k) : k; };
    g.title = whole(3.6f * g.u), g.text = whole(2.2f * g.u);
    const float u = g.u, row = 62.0f * u, list = 440.0f * u, head = 142.0f * u, foot = 66.0f * u, m = 12.0f * u;
    // Over the game's own pause, whose two buttons (158 of the DS's pixels wide, in the middle of the touch screen) do
    // nothing while the game is held: as wide as covers them, whole in the window.
    constexpr float kCover = 168.0f / 192.0f;
    const bool over = touch.w > 0 && touch == screen;
    const float w = std::min(std::max(list, over ? touch.h * kCover : 0.0f), std::max(list, win_w - 2 * m)), h = head + row * kPauseItems + foot;
    const float cx = screen.w > 0 ? screen.x + screen.w / 2 : win_w / 2, cy = screen.h > 0 ? screen.y + screen.h / 2 : win_h / 2;
    g.panel = {std::max(std::min(m, (win_w - w) / 2), std::min(cx - w / 2, win_w - w - m)),
               std::max(std::min(m, (win_h - h) / 2), std::min(cy - h / 2, win_h - h - m)), w, h};
    g.list = {g.panel.x + (w - list) / 2, g.panel.y, list, h};
    for (int i = 0; i < kPauseItems; i++)
        g.items[size_t(i)] = {g.list.x + 26.0f * u, g.panel.y + head + row * float(i), list - 52.0f * u, row};
    return g;
}

bool Menu::hover(float x, float y, float win_w, float win_h, const MenuState* s) {
    if (open && page == kPageControls && s && !quitting) return controls.hover(x, y, win_w, win_h, *s);
    if (!open || page != kPagePause || quitting) return false;
    const PauseGeometry g = pause_geometry(win_w, win_h);
    for (int i = 0; i < kPauseItems; i++)
        if (g.items[size_t(i)].contains(x, y) && i != pause_item) {
            pause_item = i;
            quit_armed = false;
            return true;
        }
    return false;
}

MenuResult Menu::right_click(float x, float y, float win_w, float win_h, MenuState& s) {
    if (quitting || page != kPageControls) return MenuResult::None;
    return controls_did(controls.click(x, y, win_w, win_h, s, true));
}

MenuResult Menu::click(float x, float y, float win_w, float win_h, float ui, MenuState& s) {
    if (quitting) return MenuResult::None;
    if (page == kPageControls) return controls_did(controls.click(x, y, win_w, win_h, s));
    load_armed = save_armed = false;
    const int was_armed = armed_row;
    armed_row = -1;
    if (page == kPagePause) {
        hover(x, y, win_w, win_h);
        return pause_geometry(win_w, win_h).items[size_t(pause_item)].contains(x, y) ? choose_pause() : MenuResult::None;
    }
    const Geometry g = geometry(s, win_w, win_h, ui);
    if (!g.panel.contains(x, y)) {
        back();
        return MenuResult::None;
    }
    for (int t = 0; t < 3; t++)
        if (g.tabs[size_t(t)].contains(x, y)) {
            page = t;
            ach_reset_confirm = false;
            return MenuResult::None;
        }
    if (page == 2) {
        for (int f = 0; f < 3; f++) {
            if (g.ach_filters[size_t(f)].contains(x, y)) {
                ach_filter = f;
                ach_scroll = 0;
                ach_reset_confirm = false;
                return MenuResult::None;
            }
        }
        const auto items = filtered_achievements(s.achievements, ach_filter);
        const int max_scroll = std::max(0, int(items.size()) - 1);
        if (g.ach_buttons[0].contains(x, y)) {
            ach_scroll = std::max(0, ach_scroll - 5);
            ach_reset_confirm = false;
            return MenuResult::None;
        }
        if (g.ach_buttons[1].contains(x, y)) {
            ach_scroll = std::min(max_scroll, ach_scroll + 5);
            ach_reset_confirm = false;
            return MenuResult::None;
        }
        if (g.ach_buttons[2].contains(x, y)) {
            if (!ach_reset_confirm) {
                ach_reset_confirm = true;
                return MenuResult::None;
            }
            ach_reset_confirm = false;
            ach_scroll = 0;
            return MenuResult::ResetAchievements;
        }
        ach_reset_confirm = false;
        return MenuResult::None;
    }
    if (page == 1) {
        for (int i = 0; i < kStateCards; i++)
            if (g.cards[size_t(i)].contains(x, y)) return choose_card(i, s);
        if (g.buttons[0].contains(x, y)) return auto_slot ? MenuResult::None : MenuResult::SaveState;
        if (g.buttons[1].contains(x, y) && !card_time(s, card(s)).empty()) return MenuResult::LoadState;
        return MenuResult::None;
    }
    for (size_t i = 0; i < g.rows.size(); i++)
        for (size_t c = 0; c < g.rows[i].chips.size(); c++)
            if (g.rows[i].chips[c].contains(x, y) && g.rows[i].enabled[c]) {
                selected = int(i);
                if (selected != kQuit && selected != kContinue) return choose(int(i), int(c), s);
                armed_row = was_armed;
                return press_button(selected, s);
            }
    return MenuResult::None;
}

namespace {
void chip(GlPresenter& gl, const Rect& b, const std::string& t, bool chosen, bool on, float text, float ui,
          bool filled = false) {
    if (!filled) gl.fill(b, chosen ? kAccent : on ? kRow : kRowOff);
    const float size = std::min({text, (b.w - 8 * ui) / float(std::max<size_t>(t.size(), 1)), b.h * 0.55f});
    gl.text(b.x + (b.w - size * float(t.size())) / 2, b.y + (b.h - size) / 2, size, t,
            chosen ? 0xFF000000 : on ? kWhite : kOff);
}
// A colour to choose: its sample, in a lit frame when it is the chosen one, dimmed when it cannot be.
void swatch(GlPresenter& gl, const Rect& b, uint32_t color, bool chosen, bool on, float ui) {
    gl.fill(b, chosen && on ? kAccent : kRow);
    const float t = (chosen && on ? 3.0f : 1.0f) * ui;
    gl.fill({b.x + t, b.y + t, b.w - 2 * t, b.h - 2 * t}, on ? color : (color & 0x00FFFFFFu) | 0x40000000u);
}
}  // namespace

// The pause page: the game dimmed, a night-blue panel in the golden frame with the rose faint behind it, and its lines
// in the game's own letters; the fairy points at the chosen one.
void Menu::draw_pause(GlPresenter& gl, const MenuState& s, float win_w, float win_h, const MenuArt& art) const {
    const PauseGeometry g = pause_geometry(win_w, win_h);
    const Rect& p = g.list;
    const float u = g.u, cx = p.x + p.w / 2;
    gl.fill({0, 0, win_w, win_h}, 0x8C040A18);
    if (veiled && touch.w > 0 && !(touch == screen)) gl.fill(touch, 0xE0050C1C);  // (the game's own buttons, not to be read as these)
    gl.soft_shadow(g.panel, 36.0f * u, 0xC8000000);
    gl.fill(g.panel, 0xF8000000u | (kPanel & 0xFFFFFFu));
    gl.compass(cx, p.y + p.h * 0.5f, 170.0f * u, 0x16000000u | (kGoldLine & 0xFFFFFFu), kGoldDeep);
    gl.gold_frame(g.panel, 0, 9.0f * u, u);

    const auto centred = [&](float y, float scale, const std::string& t, uint32_t argb) {  // (with its shadow)
        const float x = std::round(cx - gl.rom_text_width(scale, t) / 2);
        y = std::round(y);
        gl.rom_text(x + scale * 0.5f, y + scale * 0.75f, scale, t, 0xB0000000);
        gl.rom_text(x, y, scale, t, argb);
    };
    constexpr float kBox = 16.0f;  // the letters' box, font pixels
    centred(p.y + 62.0f * u - kBox * g.title / 2, g.title, tr("Paused", "Pausa"), kGoldLine);
    const float ly = p.y + 112.0f * u, half = 130.0f * u, t = std::max(1.0f, 1.5f * u);
    gl.fill({cx - half, ly - t / 2, 2 * half, t}, kGoldDeep);
    gl.diamond(cx, ly, 7.0f * u, kGoldLine, kGoldDeep);

    const std::array<std::string, kPauseItems> lines = {
        tr("Resume", "Continuar"), tr("Save states", "Guardados"), tr("Settings", "Ajustes"),
        tr("Controls", "Controles"), tr("Trophies", "Trofeos"),
        quitting     ? tr("Saving...", "Guardando...")
        : quit_armed ? tr("Quit? Once more", "¿Salir? Otra vez") : tr("Quit the game", "Salir del juego")};
    for (int i = 0; i < kPauseItems; i++) {
        const Rect& b = g.items[size_t(i)];
        const bool chosen = i == pause_item, danger = chosen && quit_armed && !quitting;
        if (chosen) {
            const Rect bar{b.x, b.y + 5.0f * u, b.w, b.h - 10.0f * u};
            gl.fill(bar, danger ? 0x4C9E3A3A : 0x3AC08A30);
            gl.fill({bar.x, bar.y, bar.w, t}, danger ? kDanger : kGoldDeep);
            gl.fill({bar.x, bar.y + bar.h - t, bar.w, t}, danger ? kDanger : kGoldDeep);
        }
        const std::string& line = lines[size_t(i)];
        // (as wide as leaves room for the fairy inside the frame; its picture's sides are empty, a sixth of it each)
        const float fairy_w = float(art.fairy[0].w) * g.text, inset = 9.0f * u;
        const float widest = std::min(b.w * 0.8f, 2 * (p.w / 2 - inset - 0.85f * fairy_w));
        const float scale = std::min(g.text, g.text * widest / std::max(1.0f, gl.rom_text_width(g.text, line)));
        centred(b.y + b.h / 2 - kBox * scale / 2, scale, line, chosen ? 0xFFFFF0BE : 0xFFD8DCE8);
        if (chosen) {
            const SpriteRect& f = art.fairy[size_t(int(art.seconds * 7.0f) & 1)];
            const float fw = float(f.w) * g.text, fh = float(f.h) * g.text;
            const float fx = std::max(p.x + inset, cx - gl.rom_text_width(scale, line) / 2 - fw - 10.0f * u);
            const float fy = b.y + b.h / 2 - fh / 2 + std::sin(art.seconds * 3.2f) * 3.0f * u;
            if (f.w > 0) {
                gl.soft_shadow({fx + fw * 0.35f, fy + fh * 0.35f, fw * 0.3f, fh * 0.3f}, fw * 0.7f, 0x508CD8FF);  // (its light)
                gl.sprite(f, {std::round(fx), std::round(fy), fw, fh}, false, 0);
            } else {
                gl.diamond(fx + fw - 4.0f * u, b.y + b.h / 2, 7.0f * u, kGoldLine, kGoldDeep);
            }
        }
    }
    // (with the mouse kept on the touch screen, what swaps the screens is worth knowing)
    const Slots& swaps = s.controls[Action::Swap];
    const bool by_click = swaps[0] == Binding::mouse(SDL_BUTTON_RIGHT) || swaps[1] == Binding::mouse(SDL_BUTTON_RIGHT);
    std::string swap = by_click ? tr("Right click", "Clic derecho") : key_of(s.controls, Action::Swap);
    if (controls.pad_used()) swap = swaps[kPadSlot] ? binding_name(swaps[kPadSlot]) : swaps[kPadSlot + 1] ? binding_name(swaps[kPadSlot + 1]) : "";
    const std::string tip = s.layout == Layout::Auto && s.frame != Surround::Ds && !swap.empty() ? swap + tr(": swap screens", ": cambiar pantallas")
                            : controls.pad_used() ? std::string() : tr("Esc: resume", "Esc: continuar");
    float hint = g.text >= 2 ? g.text - 1 : g.text * 0.7f;
    if (art.device != 0 && !quitting) {  // (keys or a gamepad: its buttons, as the game's caps: move, choose, back)
        const bool pad = art.device == 2;
        std::string choose = binding_name(Binding::key(SDL_SCANCODE_RETURN)), away = binding_name(Binding::key(SDL_SCANCODE_ESCAPE));
        if (pad)
            for (const int b : {SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH}) {
                const SDL_Scancode k = menu_key_for(b, by_letter);
                if (k == SDL_SCANCODE_RETURN) choose = binding_name(Binding::pad(b));
                if (k == SDL_SCANCODE_ESCAPE) away = binding_name(Binding::pad(b));
            }
        const std::string names[4] = {"\x81", "\x82", choose, away};
        const float gap = 4.0f * u, apart = 22.0f * u;
        float w = 2 * gap + apart;
        const float cap = std::max(hint, g.text * 0.8f);  // (as big as the foot lets them be)
        for (const std::string& n : names) w += cap_width(gl, cap, n);
        float x = std::round(cx - w / 2);
        const float cy = std::round(p.y + p.h - 34.0f * u);
        for (int i = 0; i < 4; i++) x += plain_cap(gl, x, cy, cap, names[i], pad) + (i == 1 ? apart : gap);
        return;
    }
    hint = std::min(hint, hint * (p.w - 40.0f * u) / std::max(1.0f, gl.rom_text_width(hint, tip)));
    centred(p.y + p.h - 34.0f * u - kBox * hint / 2, hint, tip, kHint);
}

void Menu::draw_panel(GlPresenter& gl, const MenuState& s, float win_w, float win_h, float ui, float fps) const {
    const Geometry g = geometry(s, win_w, win_h, ui);
    const Rect& p = g.panel;
    const float pad = 16 * ui, text = 16 * ui;
    gl.fill({0, 0, win_w, win_h}, kShade);
    gl.fill(p, kPanel);
    const float line = std::max(1.0f, win_h / 900.0f);  // (the decorated frame's golden lines down its side)
    gl.fill({p.x, 0, 2 * line, win_h}, kGoldLine);
    gl.fill({p.x + 5 * line, 0, line, win_h}, kGoldDeep);
    gl.text(p.x + pad, pad, text * 1.4f, tr("Menu", "Menú"), kWhite);
#ifdef PH_BUILD_LABEL
    gl.text(p.x + pad + text * 1.4f * 5, pad + text * 0.3f, 8 * ui * 1.5f, PH_BUILD_LABEL, kHint);  // version (commit)
#endif
    char rate[32];
    std::snprintf(rate, sizeof rate, "%.1f fps", double(fps));
    const float small = 8 * ui * 1.5f;
    const auto hint_line = [&](float y, const std::string& t) {  // (as large as its line allows)
        gl.text(p.x + pad, y, std::min(small, (p.w - 2 * pad) / float(std::max<size_t>(t.size(), 1))), t, kHint);
    };
    gl.text(p.x + p.w - pad - small * float(std::string(rate).size()), pad + text * 0.3f, small, rate, kHint);
    chip(gl, g.tabs[0], tr("Settings", "Ajustes"), page == 0, true, text, ui);
    chip(gl, g.tabs[1], tr("States", "Guardados"), page == 1, true, text, ui);
    chip(gl, g.tabs[2], tr("Trophies", "Trofeos"), page == 2, true, text, ui);

    if (page == 2) {
        const auto& snap = s.achievements;
        const float sum_y = g.tabs[0].y + g.tabs[0].h + 14 * ui;
        const int pct = snap.total_count > 0 ? (snap.unlocked_count * 100 / snap.total_count) : 0;
        char hdr[96];
        const std::string fmt = tr("%d / %d unlocked  |  %d / %d pts (%d%%)", "%d / %d logrados  |  %d / %d pts (%d%%)");
        std::snprintf(hdr, sizeof hdr, fmt.c_str(),
                      snap.unlocked_count, snap.total_count, snap.unlocked_points, snap.total_points, pct);
        const float hdr_sz = std::min(13 * ui, (p.w - 2 * pad) / float(std::max<size_t>(1, std::strlen(hdr))));
        gl.text(p.x + pad, sum_y, hdr_sz, hdr, kGold);
        // Progress bar
        const Rect bar{p.x + pad, sum_y + hdr_sz + 8 * ui, p.w - 2 * pad, 8 * ui};
        gl.fill(bar, kRowOff);
        if (snap.total_count > 0 && snap.unlocked_count > 0) {
            const float frac = float(snap.unlocked_count) / float(snap.total_count);
            gl.fill({bar.x, bar.y, bar.w * frac, bar.h}, kGold);
        }

        const int locked_cnt = std::max(0, snap.total_count - snap.unlocked_count);
        chip(gl, g.ach_filters[0], tr("All (", "Todos (") + std::to_string(snap.total_count) + ")", ach_filter == 0, true, 12 * ui, ui);
        chip(gl, g.ach_filters[1], tr("Done (", "Logrados (") + std::to_string(snap.unlocked_count) + ")", ach_filter == 1, true, 12 * ui, ui);
        chip(gl, g.ach_filters[2], tr("Left (", "Faltan (") + std::to_string(locked_cnt) + ")", ach_filter == 2, true, 12 * ui, ui);

        const auto items = filtered_achievements(snap, ach_filter);
        const float card_h = 54 * ui;
        const float card_gap = 6 * ui;
        const int visible = std::max(1, int((g.ach_list.h + card_gap) / (card_h + card_gap)));
        const int max_scroll = std::max(0, int(items.size()) - visible);
        const int start = std::clamp(ach_scroll, 0, max_scroll);

        if (items.empty()) {
            const std::string empty_msg = ach_filter == 1 ? tr("No achievements unlocked yet.", "Aún no hay logros.")
                                                          : tr("All achievements unlocked!", "¡Todos los logros conseguidos!");
            gl.text(g.ach_list.x + 8 * ui, g.ach_list.y + 16 * ui, 12 * ui, empty_msg, kHint);
        } else {
            for (int i = 0; i < visible && start + i < int(items.size()); i++) {
                const AchievementView& a = *items[size_t(start + i)];
                const Rect card{g.ach_list.x, g.ach_list.y + float(i) * (card_h + card_gap), g.ach_list.w, card_h};
                gl.fill(card, a.unlocked ? kGoldBg : kRowOff);
                // Left accent stripe
                gl.fill({card.x, card.y, 4 * ui, card.h}, a.unlocked ? kGold : kOff);

                const float tx = card.x + 10 * ui;
                const float inner_w = card.w - 18 * ui;
                const std::string pts_str = "+" + std::to_string(a.points) + " pts";
                const float pts_sz = 10 * ui;
                const float pts_w = pts_sz * float(pts_str.size());
                const std::string title_line = std::string(a.unlocked ? "[*] " : "[ ] ") + a.title;
                const float title_max_w = std::max(60 * ui, inner_w - pts_w - 8 * ui);
                const float title_sz = std::min(12 * ui, title_max_w / float(std::max<size_t>(1, title_line.size())));
                gl.text(tx, card.y + 7 * ui, title_sz, title_line, a.unlocked ? kGold : kWhite);
                gl.text(card.x + card.w - 8 * ui - pts_w, card.y + 8 * ui, pts_sz, pts_str, a.unlocked ? kGold : kHint);

                std::string desc = a.description;
                if (a.progress_max > 0) {
                    desc += " (" + std::to_string(a.progress_cur) + "/" + std::to_string(a.progress_max) + ")";
                }
                const float desc_sz = 9.5f * ui;
                const size_t max_chars = size_t(std::max(18.0f, inner_w / desc_sz));
                if (desc.size() > max_chars && max_chars > 4) desc = desc.substr(0, max_chars - 3) + "...";
                const float desc_draw = std::min(desc_sz, inner_w / float(std::max<size_t>(1, desc.size())));
                gl.text(tx, card.y + 24 * ui, desc_draw, desc, a.unlocked ? kWhite : kHint);

                if (a.progress_max > 0) {
                    const Rect pbar{tx, card.y + card.h - 10 * ui, inner_w, 4 * ui};
                    gl.fill(pbar, 0xFF14141C);
                    if (a.progress_cur > 0) {
                        const float f = std::clamp(float(a.progress_cur) / float(a.progress_max), 0.0f, 1.0f);
                        gl.fill({pbar.x, pbar.y, pbar.w * f, pbar.h}, a.unlocked ? kGold : kAccent);
                    }
                }
            }
        }

        chip(gl, g.ach_buttons[0], tr("Prev", "Ant."), false, start > 0, 12 * ui, ui);
        chip(gl, g.ach_buttons[1], tr("Next", "Sig."), false, start < max_scroll, 12 * ui, ui);
        if (ach_reset_confirm) {
            gl.fill(g.ach_buttons[2], kDanger);
            const std::string lbl = tr("Confirm?", "¿Seguro?");
            const float sz = std::min(12 * ui, (g.ach_buttons[2].w - 8 * ui) / float(lbl.size()));
            gl.text(g.ach_buttons[2].x + (g.ach_buttons[2].w - sz * float(lbl.size())) / 2,
                    g.ach_buttons[2].y + (g.ach_buttons[2].h - sz) / 2, sz, lbl, kWhite);
        } else {
            chip(gl, g.ach_buttons[2], tr("Reset", "Borrar"), false, snap.unlocked_count > 0, 12 * ui, ui);
        }
        hint_line(win_h - pad - small,
                  tr("Arrows/Wheel: scroll. Left/Right: filter. Tab: page.", "Rueda: mover. Izq/Der: filtrar."));
        return;
    }

    if (page == 1) {
        const float label = 10 * ui;
        const int chosen = card(s);
        const std::string every = s.autosave > 0 ? tr(", every ", ", cada ") + std::to_string(s.autosave) + " min" : tr(" (off)", " (apagado)");
        gl.text(g.cards[0].x, g.autos_y, small, tr("Autosaves", "Autoguardados") + every, kAccent);
        for (int i = 0; i < kStateCards; i++) {
            const Rect& c = g.cards[size_t(i)];
            const std::string& when = card_time(s, i);
            if (i == chosen) gl.fill(c, kAccent);  // the chosen slot: framed
            const Rect& t = g.thumbs[size_t(i)];
            gl.fill(t, when.empty() ? kEmpty : kRow);  // (the picture is drawn over this, see draw())
            if (i != chosen) gl.fill({c.x, t.y + t.h + 2 * ui, c.w, c.h - t.h - 4 * ui}, kRowOff);
            std::string name = std::to_string(i + 1) + (when.empty() ? tr(" empty", " vacía") : " " + when);
            if (i >= kStateSlots) name = when.empty() ? tr("empty", "vacío") : when;
            const float size = std::min(label, (c.w - 6 * ui) / float(name.size()));
            gl.text(c.x + 3 * ui, t.y + t.h + 4 * ui, size, name, i == chosen ? 0xFF000000 : when.empty() ? kOff : kWhite);
        }
        const bool used = !card_time(s, chosen).empty();
        const std::string which = auto_slot ? "auto " + std::to_string(auto_slot) : std::to_string(s.slot);
        if (save_armed && used) gl.fill(g.buttons[0], kDanger);
        chip(gl, g.buttons[0], auto_slot ? tr("By itself", "Solo automático")
                               : save_armed && used ? tr("Over it? Once more", "¿Encima? Otra vez") : tr("Save to ", "Guardar en ") + which,
             false, !auto_slot, text, ui, save_armed && used);
        if (load_armed && used) gl.fill(g.buttons[1], kDanger);
        chip(gl, g.buttons[1],
             load_armed && used ? tr("Load? Once more", "¿Cargar? Otra vez") : tr("Load ", "Cargar ") + which,
             false, used, text, ui, load_armed && used);
        hint_line(win_h - pad - small * 2.6f, tr("Arrows: slot. S: save. L or Enter: load.", "Flechas: ranura. S guarda, L o Enter carga."));
        const std::string save = key_of(s.controls, Action::SaveState), load = key_of(s.controls, Action::LoadState);
        if (!save.empty() && !load.empty())
            hint_line(win_h - pad - small, tr("", "Sin menú: ") + save + tr(" saves, ", " guarda, ") + load + tr(" loads (menu closed). Tab: page.", " carga."));
        return;
    }

    for (size_t i = 0; i < g.rows.size(); i++) {
        const Row& row = g.rows[i];
        if (!row.label.empty()) {  // (beside its chips: as large as its room allows)
            const float size = std::min(row.label_at.h, row.label_at.w / float(row.label.size()));
            gl.text(row.label_at.x, row.label_at.y + (row.label_at.h - size) / 2, size, row.label, kAccent);
        }
        if (int(i) == selected) {  // the keyboard's place: a bar beside the row's chips
            const Rect& c0 = row.chips.front();
            gl.fill({c0.x - 8 * ui, c0.y, 3 * ui, c0.h}, kAccent);
        }
        if (int(i) == armed_row) {  // (a button asked for once)
            gl.fill(row.chips.front(), kDanger);
            chip(gl, row.chips.front(), int(i) == kQuit ? tr("Quit? Once more", "¿Salir? Otra vez")
                                                        : tr("Continue from there? Once more", "¿Continuar desde ahí? Otra vez"),
                 false, true, text, ui, true);
            continue;
        }
        for (size_t c = 0; c < row.chips.size(); c++) {
            if (row.swatches.empty()) chip(gl, row.chips[c], row.choices[c], int(c) == row.chosen, row.enabled[c], text, ui);
            else swatch(gl, row.chips[c], row.swatches[c], int(c) == row.chosen, row.enabled[c], ui);
        }
    }
    const std::string hint = s.gpu_failed
        ? tr("The GPU renderer could not start: software only.", "No arrancaron los gráficos por GPU: solo software.")
        : tr("Esc: back. F1: close. Arrows: choose. Tab: page.", "Esc: atrás. F1: cerrar. Tab: página.");
    hint_line(win_h - pad - small, hint);
}

}  // namespace ph
