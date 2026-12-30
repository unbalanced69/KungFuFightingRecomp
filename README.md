# Kung Fu Fighting — native PC port (work in progress)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A native Windows build of **Kung Fu Fighting (USA) (Proto) (2001-04-30)** for the PlayStation 2, made by statically
recompiling the game's EE executable to C++ with [BozoEngine](https://github.com/TheBozos/BozoEngine) and linking it
against BozoEngine's runtime, which answers the game's library calls natively (no PS2 hardware is emulated).

**You must supply your own copy of the game.** This repository contains no game data, no executables from the disc and
no code generated from them; everything is rebuilt from your disc image on your machine.

## Status

Playable early build. The launcher opens the game in a window with sound, its movies, the title menu and the fights
(fighters, stages, sky, textures, HUD), at the game's own speed. Nothing has been checked past the first fights.

| Area | State |
|---|---|
| Recompilation | `SLUS_200.00` (the only EE executable) recompiles completely: 2,799 functions, 0 untranslated instructions |
| Boot | boots through the C runtime, IOP module loading, EA's CD layer and sound start-up, plays the intro movie and the scripted attract scenes, and reaches the title screen, where it waits for input. A 100,000-frame headless run ends cleanly |
| Sound | EA's IOP sound driver (`SNDDRV.IRX`) runs, translated from your disc at build time, and plays through your speakers in the window |
| Movies | decoded natively (FFmpeg) and shown in the window, with their soundtrack |
| Graphics | in progress: the port reads the game's GIF and VIF1 DMA, runs its VU1 microprograms (translated to C++ from your disc at build time, an interpreter for the rest), and translates the GS packets into BozoEngine's renderer (`src/gs.cpp`, `src/vu1.cpp`). The menu and fights run at about 60 fps, with short dips |
| Speed | 60 fps in the menus and fights with short dips; the intro movie at its own 29.97 fps; the game's 120 Hz timer kept on time, so walking and running are at full speed |
| Input | keyboard and gamepads reach the game as its controllers; the launcher's Controls page sets up two players |
| Widescreen | 16:9, 16:10, 21:9 and 32:9 from the launcher's Mods page: a wider camera in the fights, the HUD kept in shape (checked on the title screen and one fight) |
| RecompLauncher | `recomplauncher.json`: the launcher checks your disc and builds the game on your PC (tested outside the launcher, not inside it yet) |
| Saves | not reached yet |

## Requirements

Windows 10/11 with:

- **Git** (Git for Windows, whose Git Bash runs the scripts) and **Python 3**;
- a C++20 toolchain, CMake 3.20+ and Ninja — either
  - **Visual Studio 2022** (Build Tools are enough) with *Desktop development with C++* and the
    *C++ Clang tools for Windows* component (the scripts use its clang++, CMake and Ninja), or
  - **MSYS2 UCRT64** with `mingw-w64-ucrt-x86_64-gcc`, `-cmake`, `-ninja` on `PATH` (BozoEngine's own toolchain);
- **FFmpeg** development files for the game's movies: a folder with `include/`, `lib/` (`avcodec`, `avutil`) and,
  for a shared build, `bin/` with its DLLs (copied beside the launcher). For example an LGPL *shared* Windows build
  from the FFmpeg-Builds project on GitHub, unpacked anywhere outside the repository. Point `KFF_FFMPEG_ROOT` at it.

The window's libraries, SDL3 and Dear ImGui, are downloaded from GitHub the first time the build is configured
(pinned releases, checked by SHA-256); `KFF_APP=0 scripts/setup.sh ...` builds without them (no window). The window
needs OpenGL 3.3.

About 2 GB of disk for the build. Linux should work with GCC 13+, CMake and Ninja but is untested.

## Build

### From a release (Windows)

Unzip the [release](https://github.com/unbalanced69/KungFuFightingRecomp/releases) to a plain folder, double-click
**Setup.cmd** and choose your disc image. It checks for Python and the C++ compiler and offers to install what is
missing, finds FFmpeg or offers to download it (about 90 MB, from the FFmpeg-Builds project), builds the game into
`recompdata\` and makes a **Kung Fu Fighting** shortcut (Start menu and desktop ones too if you like). Git is not needed.
Memory cards and settings are kept in `%APPDATA%\KungFuFighting_Recomp`. Its options are at the top of
`scripts/setup-windows.ps1`.

### From the repository

```sh
git clone --recursive <this repository> kungfufighting-recomp
cd kungfufighting-recomp
scripts/setup.sh "/path/to/Kung Fu Fighting (USA) (Proto) (2001-04-30).cue"
```

`setup.sh` accepts the `.cue`, the raw `.bin` or a 2048-byte `.iso`. It:

1. fetches BozoEngine (the `ps2recomp` submodule) if needed;
2. writes the disc's data track to `disc/game.iso` and extracts `SLUS_200.00` and the IOP modules into `disc/`,
   checking their SHA-1s against the known release;
3. recompiles the executable into `build/generated/`, translates the game's VU1 microcode (listed in
   `port/vu1_programs.txt`, read from `disc/game.iso` by `scripts/vu1gen.py`), and builds `build/kff-recomp`.

| Variable | Effect |
|---|---|
| `JOBS` | parallel compile jobs (default: one per 4 GB of RAM; the generated C++ is large) |
| `KFF_SKIP_VERIFY=1` | accept a disc whose files do not match the known release |
| `KFF_ENGINE_DIR` | build against another BozoEngine tree instead of the submodule |
| `KFF_CXX` | the C++ compiler to use (default: `g++` if on `PATH`, else Visual Studio's `clang++`) |
| `KFF_FFMPEG_ROOT` | **required**: the FFmpeg folder (see Requirements) |

## Run

```sh
./kff.sh
```

opens the launcher, then the game in a window. From Explorer or PowerShell you can also start `build\kff-recomp.exe` directly: it finds
the `disc/` folder the build was set up with. Without a window (tests, a quick check), `./kff.sh --headless --frames 600` runs as fast as
it can and exits.

| Option / variable | Effect |
|---|---|
| `--frames N` / `KFF_FRAMES` | stop after N game frames (0: never) |
| `--disc-dir DIR` / `KFF_DISC_DIR` | the folder `setup.sh` prepared (default: `disc/`) |
| `--iso FILE` / `KFF_ISO` | the disc image the game reads at run time (default: `disc/game.iso`) |
| `--pad-script FILE` / `KFF_PAD_SCRIPT` | scripted controller input (BozoEngine's frame-keyed pad script) |
| `--card-dir DIR` / `KFF_CARD_DIR` | where memory cards are kept (default: fresh cards in memory) |
| `--aspect 4:3\|16:9\|16:10\|21:9\|32:9` / `KFF_ASPECT` | widescreen / ultrawide (default: the launcher's Mods choice, else 4:3) |
| `--printf` / `KFF_PRINTF=1` | show the game's own debug output |
| `--quiet` | less engine output |
| `--headless` / `KFF_HEADLESS=1` | no window, no sound output, no input but a pad script; as fast as possible |
| `--fullscreen` | start in full screen |
| `--no-launcher` / `KFF_NO_LAUNCHER=1` | skip the launcher (its saved debug options still apply) |
| `KFF_LAUNCHER_PAGE=controls` | open the launcher on a page (`controls`, `display`, `disc`, `debug`, `mods`) |
| `KFF_LAUNCHER_MOD=Widescreen` | open the Mods page on that feature, or `packages` for the texture packs (tests) |
| `KFF_LAUNCHER_SHOT=file.png` | save the launcher's picture, then close it (tests) |
| `KFF_LAUNCHER_CLICKS=x,y;-1,41` | before that picture, click those points, or press a key by its SDL scancode (tests) |
| `KFF_LAUNCHER_PADS=ps5,xbox` | plug in virtual gamepads (tests) |
| `KFF_LAUNCHER_AUTOPLAY=1` | press PLAY at once (tests) |
| `KFF_WINDOW_STATS=1` | every 2 s, the frame rate and picture timing |
| `KFF_CAPTURE=300,900` | save the window's picture as a PNG after those frames (in `KFF_CAPTURE_DIR`, else the current folder; keep them out of the repository) |
| `KFF_STATS=1` | at the end, how many times each native library function was called, and the kernel's state |
| `KFF_GS=0` | don't translate the game's graphics (movies only) |
| `KFF_GS_STATS=1` | at the end, what the game sent the GS and VU1 (primitives, registers, formats, VIF codes, programs) |
| `KFF_GS_TRACE=N`, `KFF_GS_TRACE_AT=frame` | print N primitives as they are drawn, from that frame |
| `KFF_GS_UPLOADS=N` | print the first N image uploads to GS memory |
| `KFF_AUDIO_DUMP=file` | also write what goes to the speakers there (raw 48 kHz stereo 16-bit; debugging) |
| `KFF_IOP_AWAIT_US=n` | how long the sound driver waits for the game's next block, in EE microseconds (default 4000; 0: never waits, the old crackle) |
| `KFF_IOP_STEPS=n` | how often per frame the IOP catches up with the game (default 8; 0: only at frame ends) |
| `KFF_TIMER_ON_TIME=0` | run EA's timer interrupt handlers when they are reached, not at their due time (the old slow movement) |
| `KFF_VU_COMPILED=0` | run every VU1 program in the interpreter instead of the translated code (comparisons) |
| `KFF_VU_MPGLOG=file` | list each distinct microcode upload (address, size, FNV): how `port/vu1_programs.txt` was made |
| `KFF_VU_DUMP=folder` | save VU1's memories and last steps when a clipped polygon lands off-screen (debugging) |
| `KFF_GS_DUMP=1` | save the first 200 textures as PNGs (game pictures: keep them out of the repository) |
| `KFF_STACKS=1` | at the end, each thread's likely call chain (return addresses found on its stack) |
| `KFF_PROFILE_IO=1` | with `KFF_STATS=1`, the busiest hardware-register accesses by game function |
| `BOZO_FAULT_REGISTERS=1` | on a fault, print the guest registers |
| `BOZO_SIF_TRACE=1` | trace SIF commands between the game and the sound driver |
| `BOZO_CD_TRACE=1` | trace disc reads |
| `BOZO_IRX_CALLS=<file>` | log every library call the translated IOP driver makes |

The launcher exits non-zero when the game faults or calls a library function BozoEngine does not answer, and prints
what happened. A crash prints a symbolised stack (Windows).

### The launcher

The launcher comes first. **Home** shows whether your disc's files are ready, with **PLAY**. Its pages:

- **Controls**: the keyboard and gamepads connected now, and each player's bindings (`input.ini`). Clicking a connected
  device shows its buttons on the controller; a label picks the button to change. Clicking a player lists the controllers
  connected now (name, kind, which players use it) to give that player; Automatic gives player n the nth plugged in.
- **Display**: window or full screen, resolution, render options (`video.ini`).
- **Disc check**: each file setup extracted, hashed (SHA-1): the executable against the known release, the IOP modules
  against what setup recorded.
- **Mods** (the button at the top right): features switched on in one click, as in Shrek SuperSlam's launcher:
  **Widescreen** (16:9, 16:10, 21:9 ultrawide, 32:9), texture packs, texture upscaling and smoothing, sharp pixels,
  anti-aliasing, and the debug output. Widescreen widens the fights' camera instead of stretching; the HUD keeps its
  shape in the middle, and the menus' 2D and the movies stay 4:3.
- **Debug options**: the game's own debug output, the end-of-run report, frame timing and frame captures
  (`launcher.ini`).

Escape or **< Back** returns to Home; a gamepad steers it too. `--no-launcher` (or `KFF_NO_LAUNCHER=1`) goes straight to
the game with the saved options, as does a start from [RecompLauncher](https://recomplauncher.com). Settings and logs
are kept in `%APPDATA%\KungFuFighting_Recomp`.

### RecompLauncher

[RecompLauncher](https://recomplauncher.com) can set the game up and start it (`recomplauncher.json`). It asks for
your disc image and an FFmpeg shared development folder. Its setup step (`prepare.cmd`, which runs
`scripts/prepare.py`) then checks the disc and builds the game on your PC, the same way `scripts/setup.sh` does. This
needs Python 3.8+ and Visual Studio 2022 Build Tools with "C++ Clang tools for Windows". Everything it writes stays in
the launcher's `recompdata` folder:

- `disc/`: the files read from your disc.
- `build/`: the recompiled game.
- `memcards/`: memory cards.
- `user/`: settings and logs.

A rebuild after an update reuses `disc/` and needs no disc. The release zip (`scripts/package.py --version X.Y.Z`)
holds only sources: no game data and no code made from the disc.

### In the window

| Key | Controller |
|---|---|
| Arrows / WASD | D-pad and left stick |
| X or Space, C or Esc, Z, V | Cross, Circle, Square, Triangle |
| Q, E, Left Shift, Right Shift | L1, R1, L2, R2 |
| Enter, Tab | Start, Select |

Start, Cross or Circle (Enter, X, Space, C or Esc) skips the intro movie, as Select does.

A gamepad works as player 1's controller as soon as it is plugged in. **F11** or **Alt+Enter** switches full screen,
**F2** opens the settings (controls, video, display), **F12** saves a screenshot, **Pause** pauses, and the backquote
key held fast-forwards. Closing the window ends the game. The bindings and settings are kept in
`%APPDATA%\KungFuFighting_Recomp` (`input.ini`, `video.ini`).

## Repository layout

| Path | What |
|---|---|
| `ps2recomp/` | BozoEngine, a git submodule pinned to this game's branch (`feature/kungfufighting-support`) of the fork [unbalanced69/BozoEngine](https://github.com/unbalanced69/BozoEngine) |
| `CMakeLists.txt` | recompiles the executable at build time and builds the launcher |
| `src/` | the launcher, the port (its overrides of game functions), its sound driver wiring, the window's picture, the GS translator (`gs.cpp`) and the VIF1 / VU1 unit (`vu1.cpp`: the interpreter, and the generated programs it includes) |
| `port/overrides.txt` | addresses of game functions the port replaces |
| `port/vu1_programs.txt` | where the game's VU1 microcode is on the disc (file, offset, hash): no code, only places |
| `scripts/setup.sh` | the one-command build; `disc.py` prepares the disc, `toolchain.sh` finds the compiler, `vu1gen.py` translates the VU1 microcode |
| `recomplauncher.json`, `prepare.cmd`, `kff.cmd` | RecompLauncher support: the manifest, its setup step (`scripts/prepare.py`) and the start program; `scripts/package.py` packs a release |
| `scripts/hooks/` | the pre-commit hook that refuses game data (installed by `setup.sh`) |
| `AGENTS.md` | how to work on this repository (for people and AI coding agents): the rules, the build, where things are |

## Contributing

- Never commit game data or generated code: `disc/`, `build*/` and `generated/` are ignored and the pre-commit hook
  refuses disc images, PS2 executables and modules, saves, captures and anything over 512 KB.
- Never hand-edit generated code. Fix the port (`src/`, `port/`), or BozoEngine (on its branch, then update the
  submodule pointer here), so the fix is general.

## Legal

This project is not affiliated with, endorsed or sponsored by the game's publisher or developer, or by Sony Interactive
Entertainment. "PlayStation" is a trademark of Sony Interactive Entertainment. No copyrighted game content is
distributed here: you must own the game and use your own disc image. The port's own code is offered under the MIT
licence (see BozoEngine for the engine's). `src/vu1.cpp` is adapted from
[Shinobido_WOTN_Recomp](https://github.com/TheBozos/Shinobido_WOTN_Recomp), MIT licence, copyright (c) 2026 The Bozos
(boubou666, Arzaroth) and Shinobido_WOTN_Recomp contributors; its notice is in `THIRD_PARTY.md`.
