# Where each change is

A map of what this fork changes, so that anything useful here can be found, read and taken on its own. It was written for
[Daniel Guillot](https://github.com/dguillot-gh/phantom-hourglass-recomp), whose project this is, with thanks.

Every link goes to the exact line, in one fixed commit (`7ac857a`; the gamepad mode's, `093d56b`), so it will not move. The branch, `pc-improvements`,
starts from `8b85adf`.

## Taking something

```sh
git fetch https://github.com/Vizpok/phantom-hourglass-recomp pc-improvements

git checkout FETCH_HEAD -- frontend/src/autosave.hpp        # one file, as it is
git diff 8b85adf FETCH_HEAD -- runtime/src/gx_match.cpp     # what changed in another
```

## Find it by what you see

| On the screen | Go to |
|---|---|
| Grass, bushes or water jump or slide while walking; the camera stutters | [Smooth 3D](#smooth-3d-at-60-fps) |
| Shadows or parts of a character tremble or come apart | [Smooth 3D](#smooth-3d-at-60-fps) |
| Flames, or the rays and bubble of an item, flicker | [Smooth 3D](#smooth-3d-at-60-fps) |
| In widescreen a touch lands beside what is touched | [Widescreen](#widescreen) |
| In widescreen the pause, a cutscene's bars or a door's circle cover only the middle | [Widescreen](#widescreen) |
| HD text does nothing on a European dump, or its letters are uneven | [Europe and HD text](#europe-and-hd-text) |
| Both screens should show, or only one, depending on the moment | [The two screens](#the-two-screens) |
| The mouse leaves the touch screen and Link stops | [The mouse's edge](#the-mouses-edge) |
| The picture tears | [Smaller things](#smaller-things) |
| Pause, autosaves, controls, showcase, frames, Spanish | [Interface](#interface) |
| Playing with a gamepad: Link with the sticks, the crane, fishing, the lid, the hourglass | [The gamepad mode](#the-gamepad-mode) |

## Smooth 3D at 60 fps

This may be the most useful part, next to the `feature/interpolation` branch. Most of it is one file, with no SDL and no
OpenGL, which compares two scenes and decides which object of one is which of the other.

| What was seen | Why | Where |
|---|---|---|
| Grass and bushes slid into their neighbours | Alike objects were paired in the order they are drawn | [`paired_chunks`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L811): paired by where they are; [`anchors_of`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L412): where each one is, in the world |
| The whole picture stuttered for an instant | The camera was inside the first object's piece, and went unpaired with it | [`camera_load`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L38), [`chunks`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L87) |
| Shadows and characters trembled | They load the camera again before they are drawn | [`camera_reload`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L49), [`camera_copy`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L59) |
| Flames, an item's rays and bubble flickered | A move that places nothing was taken for a place | [`places_nothing`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L72) |
| Water moved backwards for a frame | Its texture's matrix wraps round | [`texture_axis`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L664) |
| The view of the ship as the camera turns | The camera was blended number by number; now from its eye | [`blend_camera`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L343), [`follow_camera`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_match.cpp#L695) |

- **20 Hz scenes shown at 60:** two blends in each step of three or four frames, [`fill`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_stream.hpp#L38) in [`gx_stream.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/gx_stream.cpp).
- **What it costs:** what is worked out of one scene on its own (its matrix modes, its pieces and where they are, the
  camera loads) is kept with it, so each scene is looked at once, not once for every blend it takes part in; the pairs
  of one step are kept for the next, whose old scene is this step's new one. Walking about at 60 fps runs about 8 %
  faster for it (`--unpaced`, the same frames), and the picture is the same to the byte.
- **Scenes with 3D on both screens** (the title, the intro, the shops) are told apart: [`Dual3D`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/dual_3d.hpp#L11).
- **Tests:** [`test_gx.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_gx.cpp), one for each row above and more. [`gx_pairs.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/gx_pairs.cpp) pairs two scenes dumped with `--gx-dump-at-frame N`.
- **To take it:** `runtime/src/gx_match.*`, `gx_stream.*`, `gx_hook.hpp`, and the few lines of `runtime.cpp` that call them.

## Widescreen

The game goes on projecting 4:3 and the 3D engine squeezes the result, so touches, culling and the 2D agree with it.

- **The squeeze:** [`ph_squeeze`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/third_party/CMakeLists.txt#L69) in the vertices, and [`the same in BoxTest`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/third_party/CMakeLists.txt#L71).
- **What fills the sides:** [`the compositor`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/third_party/CMakeLists.txt#L307): the veil of the game's pause, a cutscene's bars, and [`the circle that closes at a door`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/third_party/CMakeLists.txt#L67).
- **What the camera thinks is in view:** [`ph_camera_planes`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/ph_hooks.cpp#L48), [`ph_camera_test`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/ph_hooks.cpp#L54).

## Europe and HD text

- **The European dump's hooks** (AZEP): [`the camera`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/config/azep/hooks.txt#L17) and [`the seven of the HD text`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/config/azep/hooks.txt#L25). They are the functions at the same place in the list as the USA release's, with the same sizes all round.
- **The one address that differs:** [`kOamMgrEurope`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/ph_text.cpp#L19), set by [`set_text_release`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/ph_text.cpp#L196).
- **Evenly spaced letters:** [`hd_layout`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/hd_layout.hpp#L28): a word begins where the game's does, and text typed out letter by letter does not move. Its test: [`test_hd_layout`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_layout.cpp#L187).
- Still missing on Europe: `ph_find_exit` (the Temple of the Ocean King's floors).

## The two screens

They stretch or shrink with what is going on.

- **What the game shows:** [`the frame's signals`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/runtime.cpp#L401): which screen has the 3D, whether the other is empty, whether the HUD is there.
- **What to do with it:** [`settle_auto_view`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/main.cpp#L1336), which waits until it has held for a moment.
- **Where they go:** [`views_for`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/layout.hpp#L122).
- **Right click swaps them:** [`swap_screens`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/main.cpp#L2298). It feels like a DS emulator's, but the map is needed all the time in this game.

## The mouse's edge

While playing, the pointer stays inside the touch screen, as the console's frame holds the stylus. Without it, as the
mouse went past the edge, Link stopped walking.

- [`Stylus`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/stylus.hpp#L31): a touch that began on the touch screen stays on it.
- [`mouse_frame`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/stylus.hpp#L70): where the pointer is kept; applied [`here`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/main.cpp#L2670).
- Tests: [`test_stylus.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_stylus.cpp).

## Interface

| | Where | Tests |
|---|---|---|
| **Esc also opens the game's own pause**, and closes it | [`GamePause`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/game_pause.hpp#L8); how it is seen: [`veiled`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/runtime.cpp#L357) | [`test_game_pause`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_layout.cpp#L65) |
| **Autosaves** every few minutes of play | [`AutoSave`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/autosave.hpp#L8); packed and written off the game's thread: [`on_state_taken`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/include/ntr/runtime.hpp#L117) | [`test_autosave`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_layout.cpp#L316) |
| **Controls**: every key, mouse button and gamepad button | [`Controls`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/controls.hpp#L54) (the table, no SDL calls), [`controls_page.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/controls_page.cpp) (the page) | [`test_controls.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_controls.cpp), [`test_controls_dynamic`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_menu.cpp#L1027) |
| **The showcase**: the player's progress with the game's own pictures, read from their ROM | [`build_sprite_atlas`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/rom_sprites.hpp#L30), [`which picture is which`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/main.cpp#L562), [`draw_showcase`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/main.cpp#L1444) | |
| **The hourglass's sand**, grain by grain | [`SandGlass`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/sand_glass.hpp#L27) | [`test_sand_glass`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_layout.cpp#L252) |
| **The frame** round the screens, simple or a drawn console | [`Surround`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/layout.hpp#L30), [`console_shader.hpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/console_shader.hpp), [`frame_colors.hpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/frame_colors.hpp) | [`test_console_places`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_layout.cpp#L368) |
| **The pause page** in the game's letters | [`draw_pause`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/menu.cpp#L597) | [`test_pause_place`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_menu.cpp#L224) |
| **Spanish**: the menus and the 67 achievements | [`tr`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/tr.hpp#L14), [`achievements_es.hpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/achievements_es.hpp) | [`in test_achievements`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/tests/test_achievements.cpp#L270) |

One thing that cost some time: [`set_buttons`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/runtime/src/runtime.cpp#L982)'s `pressed` waits for the
game to read it, however late. Pressed for several frames while the game does not read its keys (its pause opening), it
arrives again afterwards.

## The gamepad mode

*Movement: New* on the Controls page; off, the game plays as it always did. Link with the sticks and a button for each
attack, and every moment where the game wants a stylus answered from the gamepad. The whole game was finished this way.

**How it is put together, in three layers** (take them in this order):

1. **The game asks, the port answers.** [Hooks](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/config/azep/hooks.txt#L33) on the game's `PlayerControl`
   (where it reads the stylus) call [`ph_direct.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp), which answers from the buttons instead: which way Link
   goes and how fast ([`ph_direct_angle`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L699), [`ph_direct_speed`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L706)), an attack ([`ph_direct_attack`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L717)),
   a roll ([`ph_direct_roll`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L745)), a tap ([`ph_direct_tap`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L758)), throwing and putting down ([`ph_direct_throw`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L836),
   [`ph_direct_put`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L837)), rubbing free ([`ph_direct_rub`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L866)). What the port needs to know of the game
   (locked on, carrying, at sea, an item out...) is read in [`ph_direct_frame`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.cpp#L597). The interface is
   [`ph::direct::Input`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_direct.hpp#L24). The hooks are AZEP's and AZEE's.
2. **Each frame, the buttons become that input:** [`direct_frame`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L822) in main.cpp gathers the sticks and buttons
   and calls the small classes below.
3. **The small classes**, header only, no SDL and no game, each with its test: they are what is worth reading first.

| What | Where | Tests |
|---|---|---|
| **Buttons and their names**: slash, thrust, spin, roll, act, item, lock on, next/previous item | [`Controls`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/controls.hpp#L63) (the actions and their defaults), the page's rows: [`controls_page.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/controls_page.cpp) | [`test_direct_keys`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L843), [`test_controls_direct`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_menu.cpp#L1021) |
| **When a button may act** (a rub, a press that waits its turn) | [`direct_rules.hpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/direct_rules.hpp#L37) | [`test_direct_rules`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L921), [`test_rub`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1640) |
| **Items aimed** with either stick or the mouse; bombs kept in hand; the hammer and the grappling hook | [`ItemAim`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/direct_touch.hpp#L64), [`AimSpeed`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/direct_touch.hpp#L29) | [`test_item_aim`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1055), [`test_bomb`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1279), [`test_hammer_again`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1014), [`test_hook_caught`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L970) |
| **The right stick's pointer**, only where the game asks for a stylus (menus, charts, shops, answers) | [`Pointer`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/direct_touch.hpp#L332) | [`test_pointer`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1856), [`test_pointer_asked`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1710), [`test_pointer_leash`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1798) |
| **The stick's touch and the player's take turns**; one that never lets go gives way | [`TouchTurns`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/touch_turns.hpp#L22) | [`test_touch_turns`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L693) |
| **The salvage crane**: left stick along, right stick its speed | [`CraneSticks`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/crane.hpp#L17); used at [`main.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L900) | [`test_crane`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1439) |
| **The ship's wheel** in the fog | [`HelmSticks`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/crane.hpp#L77); used at [`main.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L923) | [`test_helm`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1485) |
| **Fishing**: right stick pulls, left stick winds; the icon that says which | [`FishSticks`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/fishing.hpp#L21); used at [`main.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L903), drawn by [`draw_fish`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L1979) | [`test_fish`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1399) |
| **Closing the DS**: a button where the game wants the lid shut | [`lid_frame`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L1215), [`draw_lid`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L1235) | |
| **Blowing and shouting** reach the game's own meters | [`ph_mic_breath`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_hooks.cpp#L80), [`ph_mic_loud`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/ph_hooks.cpp#L88); hooks: [hooks.txt](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/config/azep/hooks.txt#L48) | |
| **The Sand of Hours** (Bellum): the game slower while the hourglass is drawn, and only then | [`hourglass_asked`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L1187), [`slowed_`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L949); the setting: [`draw_slow`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/controls.hpp#L71) | |
| **The DS clock**, set from the menu | [`clock_hour`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/menu.cpp#L43) | [`test_clock_row`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_menu.cpp#L348) |
| **Micro-tutorials**: a line at a time, when it is of use, with the button really assigned | [`Tutorial`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/tutorial.hpp#L14) (when), [`tutorial_line`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/main.cpp#L1086) (what it says), [`hints.cpp`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/hints.cpp) (how it is drawn) | [`test_tutorial`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1512) |
| **Start held** opens the port's menu, a short press is the game's pause | [`StartHold`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/start_hold.hpp#L10) | [`test_start_hold`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1676) |
| **The mouse hidden** while a gamepad is played with | [`CursorHide`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/cursor_hide.hpp#L11) | [`test_cursor`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_controls.cpp#L1385) |
| **A boss's two cameras** told apart, for the automatic screens | [`TwoPictures`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/frontend/src/cameras.hpp#L35) | [`test_cameras`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/093d56b543999b9c2f8c9454df2e0b639373a28e/tests/test_layout.cpp#L599) |

`crane.hpp`, `fishing.hpp` and `direct_touch.hpp` need only `touch_turns.hpp`; `direct_rules.hpp`, `tutorial.hpp`,
`start_hold.hpp`, `cursor_hide.hpp` and `cameras.hpp` need nothing.

## Smaller things

- **Tearing:** [`set_vsync`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/gl_present.cpp#L715), on by default.
- **No click in the sound** when the game is held: [`SoundFade`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/sound_fade.hpp#L13).
- **Files written whole or not at all:** [`write_file_atomic`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/file_write.hpp#L12).
- **The stick and the stylus take turns:** [`TouchTurns`](https://github.com/Vizpok/phantom-hourglass-recomp/blob/7ac857ad3536aaa1abc5da4f86bb89faee06772f/frontend/src/touch_turns.hpp#L16).

### Headers that stand alone

No SDL, no OpenGL, with tests: `autosave.hpp`, `game_pause.hpp`, `touch_turns.hpp`, `sound_fade.hpp`, `file_write.hpp` and
`dual_3d.hpp` need nothing else. `sand_glass.hpp` needs `rom_sprites.hpp`, `hd_layout.hpp` needs `ph_text.hpp`, and
`stylus.hpp` needs `layout.hpp`.

## How it was checked

Played with the European dump from the start to the end of the game: up to the Temple of Fire with the mouse, the rest
with a gamepad on Linux (another screen size, too), and with the unit tests above. The USA dump has not been played with
these changes.
