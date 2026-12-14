// The PC's menu; the game is paused while it is open. Esc (a gamepad: the left stick's click) opens the pause page, a
// panel in the middle of the window in the game's own letters: resume, and the ways to the side pages. F1 opens those
// directly, a panel over the right part of the window (laid out like the Android app's menu): Settings (screen,
// renderer and resolution (1x-8x with the GPU renderer), picture, FPS counter, fullscreen, continue from where you
// quit, quit), Save states (12 slots with a picture of each, save and load) and Trophies. Controls is a page of its own,
// over the whole window (controls_page.hpp).
// The main thread handles its input; the game thread draws it (both from the same geometry).
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <string>
#include <vector>

#include "achievements.hpp"
#include "controls.hpp"
#include "controls_page.hpp"
#include "layout.hpp"
#include "rom_sprites.hpp"
#include "tr.hpp"

namespace ph {

class GlPresenter;

constexpr int kStateSlots = 12;
constexpr int kAutoSlots = 4;  // what the program saved by itself (autosave.hpp), the newest first
constexpr int kStateCards = kStateSlots + kAutoSlots;

// What the menu shows and changes.
struct MenuState {
    Layout layout = Layout::Bottom;
    bool gpu = false;          // the GPU (OpenGL) renderer, else the software one
    int scale = 4;             // the GPU renderer's internal resolution: 2, 4, 6 or 8
    bool smooth = false;       // smooth instead of sharp pixels
    bool fps = false;          // FPS counter
    bool fullscreen = false;
    bool gpu_failed = false;   // the GPU renderer could not start (the game is on the software one)
    int slot = 1;              // the save state slot chosen (1-12)
    std::array<std::string, kStateSlots> slot_time{};  // when each slot was saved ("" = empty)
    std::array<std::string, kAutoSlots> auto_time{};   // and each autosave
    int fps_corner = 1;        // the FPS counter's corner of the picture (0 top left .. 3 bottom right)
    bool stretch = false;      // the picture stretched over the window
    std::string resume_time;   // when the resume state (Continue) was written ("" = none)
    bool stick = false;        // a gamepad's left stick moves Link as an analog stick (else it is the D-pad)
    bool wide = false;         // widescreen 16:9 (a test; GPU and Compute renderers)
    int textures = 0;          // the 3D's textures (GPU renderer): 0 the DS's pixels, 1 smooth, 2 sharp
    int fixes = 0;             // 3D fixes, bits: 1 fewer seams (GPU renderer), 2 stable textures
    bool compute = false;      // with gpu: the compute-shader renderer (texture filtering is unavailable)
    int language = -1;         // DS firmware language: -1 auto (system locale), 1 EN, 2 FR, 3 DE, 4 IT, 5 ES
    int clock = -1;            // the DS's clock: -1 the computer's time; 0-23 today at that hour
    bool europe = false;       // AZEP (Europe) ROM: also carries German and Italian
    bool hd_text = false;      // HD vector dialogue text (Inter Bold TrueType font)
    bool interp = false;       // 3D motion at 60 fps (the game's 20/30 Hz 3D interpolated)
    bool vsync = true;         // swaps wait for the display's refresh (no tearing)
    int autosave = 5;          // minutes of play between autosaves (0: none)
    Surround frame = Surround::Mixed;  // what is drawn round the screens
    int ds_model = 1;          // the console's model (console::kModels)
    int frame_color = 0;       // its colour, and the simple frame's (kFrameColors)
    int mouse = 2;             // where the mouse may go during play (MouseFrame): 0 free, 1 kept while it draws, 2 kept
    AchievementsSnapshot achievements{};
    Controls controls;         // what the keys and the gamepad's buttons do
    bool tutorial_again = false;  // the tutorial is to be told again
};

enum class MenuResult { None, Changed, Quit, SaveState, LoadState, Continue, ResetAchievements };

// The menu's pages: the side panel's three, the pause page, and the controls'.
constexpr int kPageSettings = 0, kPageStates = 1, kPageTrophies = 2, kPagePause = 3, kPageControls = 4;

// The game's own pictures for the pause page: the fairy that points at the chosen line (two pictures of its wings).
struct MenuArt {
    std::array<SpriteRect, 2> fairy{};
    float seconds = 0;  // (its wings and its bob)
    uint64_t now = 0;    // milliseconds, as Menu::tick's
    ActionSet held = 0;  // the actions held now (the Controls page shows them)
    int device = 0;      // what is played with: 0 the mouse or a finger, 1 the keyboard, 2 a gamepad (its buttons are shown)
};

// What a gamepad button does in the menu, as the key that does it (by position, as in the game: the right face button
// chooses, the bottom one goes back). SDL_SCANCODE_UNKNOWN: nothing.
SDL_Scancode menu_key_for(int gamepad_button, bool by_letter = false);

class Menu {
public:
    static constexpr int kPauseItems = 6;  // the pause page's lines
    bool open = false;
    int page = 0;  // kPageSettings ... kPageControls
    bool from_pause = false;  // the side page was reached from the pause page: closing it goes back there
    int pause_item = 0;       // the pause page's chosen line
    Rect screen{};            // what the pause page sits in the middle of (layout.hpp pause_place; none: the window)
    Rect touch{};             // the touch screen, where the game's own pause is: covered by it, or darkened if it is elsewhere
    bool veiled = false;      // the game's own pause shows
    bool quit_armed = false;  // its Quit was chosen once: once more quits
    bool quitting = false;    // the game is being quit (its resume state written): nothing more to choose
    bool load_armed = false;  // the save states page: Enter asked for the load once, once more loads
    bool save_armed = false;  // and S for a save over another, once more saves
    int auto_slot = 0;        // the save states page: the autosave chosen (1 the newest), 0: the slot
    int armed_row = -1;       // Settings: the button (Continue, Quit) asked for once
    int selected = 0;
    int ach_filter = 0;  // 0 All, 1 Unlocked, 2 Locked
    int ach_scroll = 0;
    bool ach_reset_confirm = false;
    ControlsPage controls;

    void open_at(int to) {
        open = true, page = to, from_pause = to == kPagePause, pause_item = 0;
        quit_armed = load_armed = save_armed = ach_reset_confirm = false;
        selected = 0, armed_row = -1, auto_slot = 0;
        controls.open();
    }
    // Quit was chosen: the pause page says so while the resume state is written, and takes nothing more.
    void start_quitting() { quitting = true, page = kPagePause, pause_item = kPauseItems - 1; }
    MenuResult key(SDL_Scancode key, MenuState& s);
    // The Controls page waits for a key or a button to be an action's: what is pressed is it, and nothing else.
    bool capturing() const { return open && page == kPageControls && controls.capturing(); }
    MenuResult capture(const Binding& b, MenuState& s);
    // What a key, a button, or the mouse's, does on the page shown, as a key of the menu's (`a`: the action it is set to;
    // what opens the menu closes it too). SDL_SCANCODE_UNKNOWN: nothing.
    SDL_Scancode key_for(const Binding& by, Action a) const;
    SDL_Scancode pad_key(int gamepad_button) const;
    bool by_letter = false;  // (the gamepad's face buttons go by their letters: Letters::Letter)
    // The menu has its own use for this key (a window's shortcut on it waits until the menu is closed).
    static bool uses(SDL_Scancode key);
    // The time (milliseconds): the Controls page's waits. True if something changed.
    bool tick(uint64_t now) { return controls.tick(now) && open; }
    // A click at window pixel (x, y); a click beside the side panel closes it (the pause page stays).
    MenuResult click(float x, float y, float win_w, float win_h, float ui, MenuState& s);
    // The right button: the Controls page clears what is under it.
    MenuResult right_click(float x, float y, float win_w, float win_h, MenuState& s);
    // The mouse moved to window pixel (x, y): the pause page's line under it is chosen, or what of the Controls page is
    // there (it needs the state: where the console's buttons are). True if that changed.
    bool hover(float x, float y, float win_w, float win_h, const MenuState* s = nullptr);
    // Mouse wheel scroll (positive y = scroll up).
    void wheel(float delta_y, const MenuState& s, float win_w = 0, float win_h = 0);
    // `thumbnail(card, where)` draws a slot's picture (0-11), or an autosave's (from 12).
    template <class Thumb>
    void draw(GlPresenter& gl, const MenuState& s, float win_w, float win_h, float ui, float fps, const MenuArt& art,
              Thumb thumbnail) const {
        if (page == kPagePause) return draw_pause(gl, s, win_w, win_h, art);
        if (page == kPageControls) return controls.draw(gl, s, win_w, win_h, art);
        draw_panel(gl, s, win_w, win_h, ui, fps);
        if (page == kPageStates) {
            const Geometry g = geometry(s, win_w, win_h, ui);
            for (int i = 0; i < kStateCards; i++)
                if (!card_time(s, i).empty()) thumbnail(i, g.thumbs[size_t(i)]);
        }
    }

private:
    // The save states page's cards: the slots, then the autosaves.
    static const std::string& card_time(const MenuState& s, int card) {
        return card < kStateSlots ? s.slot_time[size_t(card)] : s.auto_time[size_t(card - kStateSlots)];
    }
    int card(const MenuState& s) const { return auto_slot ? kStateSlots + auto_slot - 1 : s.slot - 1; }
    MenuResult choose_card(int card, MenuState& s);
    struct Row {
        std::string label;
        std::vector<std::string> choices;  // one choice: a button
        int chosen = 0;
        std::vector<bool> enabled;
        Rect label_at;
        std::vector<uint32_t> swatches;  // the choices as colours, not words
        std::vector<Rect> chips;
    };
    struct Geometry {
        Rect panel;
        std::array<Rect, 3> tabs;
        std::vector<Row> rows;                  // Settings
        std::array<Rect, kStateCards> cards{};  // Save states: each slot's card, its picture, the save/load buttons
        std::array<Rect, kStateCards> thumbs{};
        float autos_y = 0;  // (the autosaves' heading)
        std::array<Rect, 2> buttons{};
        // Achievements page: filter chips (All/Unlocked/Locked), scroll buttons (Prev/Next), Reset button
        std::array<Rect, 3> ach_filters{};
        std::array<Rect, 3> ach_buttons{};      // 0 Prev, 1 Next, 2 Reset
        Rect ach_list{};
    };

public:
    // Where the pause page's parts are.
    struct PauseGeometry {
        Rect panel;
        std::array<Rect, kPauseItems> items{};
        Rect list;                // the lines' part of it
        float u = 1;              // the design's pixel (900 high)
        float title = 4, text = 2;  // the letters' scales
    };
    PauseGeometry pause_geometry(float win_w, float win_h) const;
private:
    MenuResult choose_pause();
    MenuResult controls_did(ControlsPage::Result r);
    MenuResult press_button(int row, MenuState& s);
    void back();  // closes the page: to the pause page it came from, or the menu
    void draw_pause(GlPresenter& gl, const MenuState& s, float win_w, float win_h, const MenuArt& art) const;
    static Geometry geometry(const MenuState& s, float win_w, float win_h, float ui);
    static Rect panel(float win_w, float win_h, float ui);
    static MenuResult choose(int row, int choice, MenuState& s);
    void draw_panel(GlPresenter& gl, const MenuState& s, float win_w, float win_h, float ui, float fps) const;
};

}  // namespace ph
