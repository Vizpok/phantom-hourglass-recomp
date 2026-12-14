// The menu's Controls page (PC), over the whole window, with two tabs: Simple, the DS itself with the key of each of its
// buttons round it, and two lists beside its lid (what Link does, with the new way of playing; the port's own things) --
// choose one and press what should do it, and what is pressed pushes its buttons in --; Advanced, every action's keys and
// gamepad buttons, to change, and the helps (WASD, hold or toggle, the sticks' dead zone). (controls.hpp: what does what.)
// Also the names of keys, buttons and actions, and the key caps that hints.hpp draws too. Drawn with GlPresenter; the
// console's buttons from console_buttons.hpp; Rect from layout.hpp. Implementation: controls_page.cpp.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <string>

#include "console_buttons.hpp"
#include "controls.hpp"
#include "layout.hpp"

namespace ph {

class GlPresenter;
struct RomFont;
struct MenuArt;
struct MenuState;

// The gamepad's buttons go by what is written on them.
enum class PadStyle { Xbox, PlayStation, Nintendo };
void set_pad_style(PadStyle style);
// What is written on a key (its letter on the player's keyboard, Latin-1); "" as on a US one.
void set_key_label(int scancode, const std::string& label);
// That, for the character a key types (an SDL_Keycode): "" if it is none, or the game's letters have no such one.
std::string key_label(uint32_t keycode, const RomFont& font);

// Names, in the menu's language (Latin-1; 0x81-0x84 are arrows: up, down, left, right).
// (binding_name: a key by set_key_label's label if any; a gamepad's by the style set.)
std::string action_name(Action a);
std::string binding_name(const Binding& b);
// What an action's first key is called, for a line of text ("": it has none, or one only a picture says).
std::string key_of(const Controls& c, Action a);

// A key's cap as the page draws it, for a line of words elsewhere (hints.hpp): how wide, and drawn, from x, about cy.
float cap_width(const GlPresenter& gl, float scale, const std::string& name);
void draw_cap(GlPresenter& gl, float x, float cy, float scale, const std::string& name, const Binding& b, bool lit);
// The same, plain: a key's, or a gamepad's (`pad`). Returns how wide it is.
float plain_cap(GlPresenter& gl, float x, float cy, float scale, const std::string& name, bool pad);
// As the DS's own: a gamepad's (`pad`) A, B, X, Y, L, R the game's pictures of them, its cross's left or right
// ("\x83", "\x84") the cross with that arm lit; anything else (a key) the DS's grey, round. Returns how wide it is.
float ds_cap_width(const GlPresenter& gl, float scale, const std::string& name, bool pad);
float ds_cap(GlPresenter& gl, float x, float cy, float scale, const std::string& name, bool pad);

// The page's state and its input and drawing. The menu (menu.cpp) forwards keys, gamepad buttons (as keys: pad_key),
// what is pressed while asking (capture), the mouse and the time, and draws it; it changes MenuState::controls and says
// so (Result::Changed), or asks to leave (Result::Back). Window sizes and positions are in pixels.
class ControlsPage {
public:
    enum Tab { kSimple, kAdvanced, kTabs };
    enum Under { kButtons, kWays, kRestoreBox };  // (the simple page: what of it the arrows are in)
    enum class Result { None, Changed, Back };

    int tab = kSimple;
    bool on_tabs = true;       // the arrows choose the tab (else what is in it)
    int row = 1, col = 0;      // the advanced page's: its line (of the whole list), the cell in it
    Action button = Action::A; // the simple page's button (or a line of its lists)
    Under under = kButtons;    // or under them, the way of playing; Restore

    // open: as at first (the simple tab, the A button); close: nothing asked for, no note.
    void open();
    void close() { asked_ = Action::None, restore_armed_ = false, note_until_ = 0; }
    // The player used the keyboard, or a gamepad.
    void used(bool pad);
    bool pad_used() const { return last_device_ == 1; }  // (what was used last)
    // Asking for a key for an action: what is pressed next is it. (slot -1: the key or the gamepad's first one.)
    bool capturing() const { return asked_ != Action::None; }
    bool capturing_pad() const { return capturing() && asked_slot_ != 0 && asked_slot_ != 1; }
    // ask: wait kAskMs for `a`'s key in `slot` (not the pause's Esc); capture: what was pressed meanwhile; key: a key of the
    // menu's; click: the left (or `right`) button at window pixel (x, y).
    void ask(Action a, int slot);
    Result capture(const Binding& b, MenuState& s);
    Result key(SDL_Scancode k, MenuState& s);
    Result click(float x, float y, float win_w, float win_h, MenuState& s, bool right = false);
    // The mouse moved: what is under it is chosen. True if that changed.
    bool hover(float x, float y, float win_w, float win_h, const MenuState& s);
    // The mouse's wheel: the advanced page scrolls.
    void wheel(float delta_y, float win_w, float win_h);
    // The time (milliseconds): what was asked for is not waited for any longer. True if something changed.
    bool tick(uint64_t now);
    // The page over the whole window (win_w x win_h pixels).
    void draw(GlPresenter& gl, const MenuState& s, float win_w, float win_h, const MenuArt& art) const;
    // A gamepad's button as a key of the menu's here. (The simple page leaves it the shoulders: they are to be seen.)
    // (`by_letter`: what is written on an Xbox gamepad's is what it does: A chooses, B goes back)
    SDL_Scancode pad_key(int gamepad_button, bool by_letter) const;
    // The simple page: a button of the DS's was pressed, by a key the menu has no use for: that one is chosen.
    void show(Action a);

    // Milliseconds: how long a key is waited for; how long a note stays in the foot.
    static constexpr uint64_t kAskMs = 5000, kNoteMs = 4000;
    // The advanced page's lines: the groups' heads, the actions and the helps.
    struct Line {
        enum Kind : uint8_t { Head, Act, Help } kind;
        int8_t what;  // the group, the Action, the help
    };
    // The helps' lines (Line::what of a Help).
    enum Help { kMovement, kWasd, kLetters, kStick, kDeadZone, kAimSpeed, kDrawSlow, kMic, kFastForward, kMouse, kTutorial, kRestore };
    // (of the way of playing chosen: each has its own)
    static int lines(bool direct = false);
    static Line line(int i, bool direct = false);

private:
    // What the foot says for a while after a change (say()).
    enum class Note : uint8_t { TakenFrom, PauseNeeds, Reserved, StickMoves, Restored, Tutorial };
    struct Frame {  // what every tab shares
        float u = 1;                             // the design's pixel (1600 x 900)
        float text = 2, tab_text = 2, title = 3;  // the letters' scales
        Rect panel, head, body, foot;
        std::array<Rect, kTabs> tabs{};
        std::array<Rect, 2> devices{};
        Rect restore;
    };
    struct Leader {  // a label's line to its button
        int count = 0;
        std::array<std::array<float, 2>, 4> at{};
    };
    // The simple page's console: its model (console::kModels) and finish, its scale (k: pixels per DS pixel), and where
    // its parts, buttons and labels are on the screen.
    struct Ds {
        int model = 1, color = 0;
        float k = 1;
        Rect body, top, bottom;  // the console, its screens
        std::array<Rect, size_t(kDsButtons)> buttons{}, labels{};  // (a label's: its whole room beside the console)
        std::array<Leader, size_t(kDsButtons)> leaders{};
        Rect left, right;  // the room beside the lid, over the labels
    };
    // The advanced page's list: a line's height and the heads', how many show and from which, the names' column.
    struct List {
        float row = 1, head = 1;
        int visible = 1, scroll = 0;
        float name_x = 0, name_w = 0;
        std::array<Rect, size_t(kSlotCount)> cells{};  // (their x and width)
        Rect track;
    };
    static Frame frame(float win_w, float win_h);
    static Ds ds(const Frame& f, const MenuState& s);
    List list(const Frame& f) const;
    Rect line_at(const Frame& f, const List& l, int i) const;
    // The two ways of playing, on the DS's bottom screen.
    static std::array<Rect, 2> ways(const Frame& f, const Rect& screen);
    // The simple page's lists beside the lid: six lines each, the left one's first; each way of playing has its own.
    static constexpr int kMoveLines = 12;
    static Action move_line(int i, bool direct);
    static int move_line_of(Action a, bool direct);  // (-1: none of them)
    // Where the lists are: a line's height, the letters' scale, the two panels and the twelve lines.
    struct MoveLists {
        float pitch = 1, scale = 1;
        std::array<Rect, 2> panels{};
        std::array<Rect, size_t(kMoveLines)> lines{};
    };
    static MoveLists move_lists(const Frame& f, const Ds& d);
    Result choose_way(bool direct, MenuState& s);
    void heard(const MenuState& s);  // (which way is chosen: the list is its)
    static constexpr int kMostChoices = 5;
    static std::array<Rect, size_t(kMostChoices)> help_chips(const Frame& f, const List& l, const Rect& line, int count);
    // A help line: its label, its choices (count of them), and the one chosen (-1: none).
    struct Choices {
        std::string label;
        std::array<std::string, size_t(kMostChoices)> names;
        int count = 0, chosen = 0;
    };
    Choices help(int what, const MenuState& s) const;
    Result choose_help(int what, int choice, MenuState& s);
    Result restore(MenuState& s);
    Result erase(Action a, int slot, MenuState& s);
    void say(Note n, Action a = Action::None);
    void move_row(int by);
    int slot_under(const Frame& f, const List& l, float x) const;

    void draw_simple(GlPresenter& gl, const Frame& f, const MenuState& s, const MenuArt& art) const;
    void draw_advanced(GlPresenter& gl, const Frame& f, const MenuState& s, const MenuArt& art) const;
    void draw_ds(GlPresenter& gl, const Frame& f, const Ds& d, ActionSet held, Action chosen, const MenuArt& art) const;

    mutable bool direct_ = false;  // the new way of playing is chosen (as last heard)
    Action asked_ = Action::None;
    int asked_slot_ = -1;
    uint64_t now_ = 0, asked_until_ = 0;
    Note note_ = Note::Restored;
    Action note_action_ = Action::None;
    uint64_t note_until_ = 0;
    bool restore_armed_ = false;
    int last_device_ = 0;
    int scroll_ = 0;
    bool follow_ = true;  // the list shows the chosen line (else it is where the wheel left it)
};

}  // namespace ph
