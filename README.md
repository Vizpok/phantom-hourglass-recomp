# Phantom Hourglass Recomp

A native port of **The Legend of Zelda: Phantom Hourglass** (Nintendo DS) to Windows, Linux and Android. The game's
ARM9 code is statically recompiled to C and compiled ahead of time instead of emulated; the rest of the DS comes from
[melonDS](https://github.com/melonDS-emu/melonDS).

> **This is Vizpok's version**, a fork of [Daniel Guillot's project](https://github.com/dguillot-gh/phantom-hourglass-recomp)
> for the PC: a complete gamepad mode, screens that change by themselves, a configurable interface, and fixes to the 3D's
> motion, shadows and textures. **All the credit for the project goes to Daniel**, who made it: go there for the original,
> its Android version and its news.
>
> **Status:** the whole game has been played from start to end with this version, fixing what came up along the way: it
> plays without errors. At most a small graphical detail here and there, nothing that stands out; some of those are the
> game's own design and models, not the port.

## Two versions, kept apart

| | This version (Vizpok) | The original (Daniel Guillot) |
|---|---|---|
| Code | branch [`pc-improvements`](https://github.com/Vizpok/phantom-hourglass-recomp/tree/pc-improvements) | [dguillot-gh/phantom-hourglass-recomp](https://github.com/dguillot-gh/phantom-hourglass-recomp) (copied here, untouched, as [`main`](https://github.com/Vizpok/phantom-hourglass-recomp/tree/main)) |
| Download | [this repository's Releases](https://github.com/Vizpok/phantom-hourglass-recomp/releases) | [Daniel's Releases](https://github.com/dguillot-gh/phantom-hourglass-recomp/releases) |
| Played on | Windows, and Linux built from source | Windows, Linux and Android |
| What it has | the gamepad mode, automatic screens, the frame and the showcase, the controls page, autosaves | Daniel's newer work: this version starts from one before his v0.3.0 |

The two use the same data folder on Windows (`%APPDATA%\PH-Recomp\PhantomHourglass`), so the saves are the same; keep a
copy of it before going from one to the other.

## Contributions to the original project

What may be useful to Daniel's project is offered to it apart, so that nothing of this version gets mixed into his:

- **The guide:** [docs/PC-IMPROVEMENTS.md](docs/PC-IMPROVEMENTS.md) says, for each change, what it fixes or does, the
  exact file and line, and its test; most of them are small headers with no SDL and no game, to be taken on their own.
- **Where it was offered:** [dguillot-gh/phantom-tracks#39](https://github.com/dguillot-gh/phantom-tracks/issues/39).
- **How:** `main` here stays a copy of Daniel's. Anything for his project is made from his code, in a branch of its own
  (`upstream/<part>`), one part at a time, and never from this version's branch.

> **No game data is included**, nor pictures of it. The game is built from your own dump, on your own PC. The download
> (`PhantomHourglass.exe`) contains only the program. If you build it yourself (below), please
> don't share what you make: that game folder and APK contain the game.

## Features

- Software, OpenGL and Compute renderers, up to 8x on PC and 4x on Android
- Widescreen (16:9 and 21:9) with Compute
- HD dialogue text (vector font at screen resolution)
- 67 offline achievements with a Trophies viewer (matching RetroAchievements set #14323), in English or Spanish
- 12 save-state slots, plus Continue from where you quit, and (PC) the last four autosaves, one every five minutes of play
  (Settings: 5, 10, 15 or 30 minutes, or none)
- Language selector: English, French and Spanish, plus German and Italian on Europe dumps
- Touch, keyboard and gamepad, every key and button of them to choose on PC; analog-stick movement; mic and blow buttons
- (PC) *New* movement: Link moved directly, a lock-on, and a button each for the slash, the thrust (a jump at an enemy near), the
  spin, the roll, the action (talk, open, lift, throw, push) and the item, without the stylus; the items turned to with a button or
  the wheel (Controls: Movement, Original or New)
- Android: movable on-screen controls, portrait mode with both screens stacked
- Android: a minimap of the other screen in the bottom-left corner (landscape), like a game's corner map: tap it to
  swap the screens, hold it to move it, pinch it to resize it, or hide it with the MAP button. It moves above dialogue
  boxes and hides in cutscenes.
- Temple of the Ocean King floor checkpoints: every floor Link reaches is remembered, and 1F's stairs down can take
  him straight to any of them (see below)

Tested devices and fps measurements: [docs/TESTED.md](docs/TESTED.md).

Ideas and features being considered next: [docs/WISHLIST.md](docs/WISHLIST.md).

## Download and play

No building needed: download the program from this repository's [Releases](https://github.com/Vizpok/phantom-hourglass-recomp/releases)
page and bring your own dump (any one from the table below).

- **Windows:** download `PhantomHourglass.exe`, run it and select your ROM. The game is built on your PC from it, once
  (about a minute); nothing from the game is downloaded.
- **Android:** this version has none; [Daniel's](https://github.com/dguillot-gh/phantom-hourglass-recomp/releases) does.

**D-pad:** with a clean dump the D-pad doesn't move Link yet; turn on **Analog stick** in the menu and move with a
gamepad's stick (on Android it turns the on-screen D-pad into a stick). With the USA or Europe **D-pad patch** dump, the D-pad works. D-pad movement
on clean dumps is in progress (Spirit Tracks Recomp already has it).

## What you need

- Your own dump. Supported (checked by SHA-1):

  | Dump | SHA-1 |
  |---|---|
  | USA | `4c8f52dd719918bbcd46e73a8bae8628139c1b85` |
  | USA, D-pad patch | `7e0d26d143992f1eee182b24f1abb9e7f038eacf` |
  | USA, Button controls patch | `8915d99da2dd99bd2c05bc7a79fd2660a5e8ce5e` |
  | Europe | `02be55db55cf254bd064d2b3eb368b92a5b4156d` |
  | Europe, D-pad patch | `8e3bbda6056c47f06fecf1a06d9f144a19283d88` |

  With a clean dump the D-pad doesn't move Link (the patch adds that); turn on **Analog stick** in the menu instead.
- Windows 10/11 64-bit or Linux, about 10 GB of disk, and an OpenGL 3.3 GPU for the GPU renderer.
- For Android: an Android 8+ arm64 phone (OpenGL ES 3.2 for the GPU renderer) and a USB cable.

## Quick start (new to this?)

You build the game on a Windows PC from your own copy of the game. It takes about an hour the first time, mostly
waiting. Step by step:

1. **Install Git** (to download this project): open the Start menu, type `PowerShell`, open it, and paste this line
   (right-click pastes), then press Enter:
   ```powershell
   winget install --id Git.Git -e
   ```
   Close PowerShell and open it again afterwards.
2. **Make a folder for everything**, for example `C:\Games\ph-workspace`, and inside it a folder named `roms`. Put
   your Phantom Hourglass dump in `roms` (any file name).
3. **Download the project** into that folder. In PowerShell, paste these two lines (change the path if you used another
   folder):
   ```powershell
   cd C:\Games\ph-workspace
   git clone --recurse-submodules -b pc-improvements https://github.com/Vizpok/phantom-hourglass-recomp.git ph-recomp
   ```
   Don't use GitHub's green "Download ZIP" button: the ZIP leaves out melonDS, and the build then fails.
   The folder should now look like this:
   ```
   C:\Games\ph-workspace\
     ph-recomp\           (the project)
     roms\your-dump.nds   (your game)
   ```
4. **Build it** (installs the build tools the first time; Windows asks for admin once):
   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File ph-recomp\scripts\RUN-ALL.ps1
   ```
   When it says it's done, open `C:\Games\ph-workspace\games\PhantomHourglass\` and double-click
   `PhantomHourglass.exe` (`PLAY.cmd` does the same). That folder is the whole game: move it anywhere you like.
5. **For an Android phone** (Daniel's scripts, not tested with this version):
   - Turn on USB debugging once: Settings → About phone → tap **Build number** seven times; then Settings → System →
     Developer options → **USB debugging** on.
   - Plug the phone into the PC with a USB cable and tap **Allow** on the phone when it asks.
   - In the same PowerShell window:
     ```powershell
     powershell -NoProfile -ExecutionPolicy Bypass -File ph-recomp\scripts\RUN-ANDROID.ps1
     ```
     It builds the app, installs it and copies your game in. Without a cable, add `-NoPhone`: it only makes the app (in
     `apks\`); copy that file to the phone, tap it to install, and pick your ROM on the app's start screen.

**If something goes wrong:** the script stops with a `FAIL` line that says what's missing. Every step's full output is
in the `logs\` folder; attach the newest log when you [open an issue](../../issues). Don't attach your ROM.

## Building

The short version, for people who already use Git and PowerShell.


Put the repository and your ROM side by side:

```
workspace/
  ph-recomp/          (this repository)
  roms/your-dump.nds  (any name)
```

**Windows**

```powershell
git clone --recurse-submodules -b pc-improvements https://github.com/Vizpok/phantom-hourglass-recomp.git ph-recomp
powershell -NoProfile -ExecutionPolicy Bypass -File ph-recomp\scripts\RUN-ALL.ps1
```

This installs the build tools, builds the game and makes a `PhantomHourglass\` folder; run its `PLAY.cmd`. For the phone,
run `scripts\RUN-ANDROID.ps1` next. Every script takes `-DryRun`. Details and what each script changes on your PC:
[scripts/README.md](scripts/README.md).

**Linux**

```sh
nix develop --command ./scripts/build-linux.sh
nix develop --command games/PhantomHourglass/play.sh
```

Without Nix, install CMake 3.28+, Ninja, GCC and SDL3's build dependencies, then run `./scripts/build-linux.sh --rom
<path>`. Details: [scripts/README-LINUX.md](scripts/README-LINUX.md).

## Controls

**PC:** mouse is the stylus. Arrows = D-pad, X/Z/S/A = A/B/X/Y, Q/W = L/R, Enter/Right Shift = Start/Select.
M = mic (shout), N = blow, C = close the lid. Start (Enter) is the game's pause when it is let go; held, it is the menu. Esc pauses, and opens the game's own pause with it (a gamepad: Start, held, or its Guide button; its sticks, clicked, blow and shout), F1 opens the settings. F5/F8
save/load a state, F9 continues. The mouse stays on the touch screen while you play, as the DS's frame keeps the stylus
(Esc frees it; Settings, Mouse).
Tab (or the right mouse button, a gamepad's left trigger) swaps the two screens, F2 stacks them (in a drawn console, as the Auto layout does in the
title, the menus and the shops; Settings, Frame: a DS, DS Lite, DSi or DSi XL in nine colours, also all the time), F11 fullscreen, \` (hold) fast-forward. Gamepads work too.

Those are the defaults: **Controls** (Esc) changes every key, mouse button and gamepad button. *Simple* is the DS itself: choose a button of
it, or a line beside it, and press what should do it; *Advanced* lists every action with two keys and two gamepad buttons each, and the assists (WASD to
move Link with J/K/U/I as A/B/X/Y, hold or toggle for the mic and fast-forward, the stick's dead zone). Esc is always the pause. The
changes are in `controls.ini` (data folder); deleted, the defaults are back.

**Movement: New** (PC, the Controls page) is played like the series' other games. Keyboard: WASD move, J slash, K thrust (a jump at an
enemy a little away), L spin, Space roll, E action, Q item, R and F (or the wheel) the next and the previous item, left Shift lock on.
Gamepad, by its face buttons' place: left slash, bottom action (a roll with nothing there), right roll (what is carried: put down), top
item; right shoulder thrust, right trigger spin, left trigger lock on, left shoulder the screens; the D-pad's left and right turn the
items, up is the menu, down the map. The item's button is held to aim (either stick moves its mark, so fast as *Aiming speed* says, or
the mouse) and let go to use it. A bomb stays in Link's hands: the action throws it, the roll's button lays it down, the item's button held
aims it, and pressed again puts it away. Gongoron, played in Link's stead, rolls with the stick pushed all the way and walks with it pushed a little. A bombchu brings down the map: its way is drawn from Link, in the middle, with the action and a stick, and the action answers Go; the item's button again puts it away. On the ship the left stick looks round (the right one and the action only press what they touch); on the sea chart the action draws the route from its pen at once, and the stylus stays a little ahead of the pen (farther, so faster, with a faster aim speed). The right stick moves a stylus for what is the stylus's alone; in the game's
menus, its charts, its shops and a question's answers either stick does, or the action brings it, and the action touches there. It stays
away from talks, animations and the way from a place to another. What holds Link lets go when the sticks are shaken. Mouse and touch go
on as ever. Each way keeps its own keys.

The first time with the keyboard, and the first with a gamepad, what each does is told as you play, a line at a time, when it is of use
(Controls, Advanced, Tutorial: again). The game's pause says how the menu opens.

Where the game wants the DS closed (an emblem on a wall, against the sea chart: lend it the chart, touch the sea), a button on the
screen does it.

In the fog, where Link takes the ship's wheel, the left stick turns it. A trackpad's mouse is the stylus, and the prompts stay the gamepad's. The treasure hunt's crane: the left stick moves it, the right one is how fast it goes, down and back up; Roll's button is back on the ship. The mouse's
cursor is the game's stylus (`stylus=0` in settings.ini: the system's).

In a dungeon the map shows the chests of that floor still shut, with the game's own mark (`chests=0` in settings.ini: not).

**Layout: Auto** (Settings) follows what the game shows: the touch screen big and the map small; one tall picture where one screen goes on
with the other's; both alike, one over the other, where each looks from its own place (a boss and Link); one screen where the other is empty.

**Android:** touch is the stylus. The small buttons are the menu (≡), TOP (top screen), ⟳ (portrait), MAP (the minimap), MIC, BLOW and
LID.
The menu has the renderer, save states and "Move and resize controls".

**Temple of the Ocean King checkpoints:** every floor Link walks down to is remembered (in `temple_floors.txt`, in
the data folder). Once he has been past B1, the Entry Hall (before 1F) shows *1F Stairs Down: B1 (L)* at the top of
the screen: press L to step through the floors reached (B1, then the deeper ones). Then go down to 1F as usual, where
the sand timer starts, and 1F's stairs down lead to the floor picked instead of B1. Link arrives as if he had come
down that floor's own stairs: the floor starts fresh, and keys from floors above are not carried down. L is used only
while the picker is shown; R and everything else go to the game. The floors are kept for every save file alike.

## Testing and reporting issues

Known issues and the devices it's been tested on are in [docs/TESTED.md](docs/TESTED.md).

Found a bug? [Open an issue](../../issues) and include:

- **Where:** PC (Windows or Linux) or phone, with the phone model
- **Settings:** renderer (Software, OpenGL or Compute), resolution, widescreen on or off
- **Dump:** USA or Europe, clean or D-pad patch
- **What happened:** the steps to get there, plus a screenshot or a save state if you can
- **Logs:** build problems: the log in the workspace's `logs/` folder. Game problems on Android: `adb logcat` output.

Please don't attach your ROM or any game files.

**For contributors:** the unit tests need no ROM. After building, run `ctest --preset release` (Windows) or
`ctest --preset linux-release` (Linux). On Windows, `scripts\4-TEST.ps1` also plays the game for a minute as a smoke
test. Before a PR that touches settings or menus, check both the PC menu and the Android menu and settings.

## How it works

`ntr-recomp` turns the ROM's functions into C, which compiles into a game module that `ntr-runtime` runs natively,
with melonDS providing the rest of the DS hardware. Porting notes: [PH-PORT.md](PH-PORT.md).

## Credits and licence

Recompiler and runtime from [FFCCEOT-Recomp](https://github.com/JonathanDC64/FFCCEOT-Recomp) by JonathanDC64; DS
hardware from [melonDS](https://github.com/melonDS-emu/melonDS); function boundaries from the
[zeldaret/ph](https://github.com/zeldaret/ph) decompilation. Details in [NOTICE.md](NOTICE.md).

GPL-3.0 ([LICENSE](LICENSE)). *The Legend of Zelda: Phantom Hourglass* is © Nintendo; this project is not affiliated
with or endorsed by Nintendo.
