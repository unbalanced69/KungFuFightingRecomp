# AGENTS.md: working on the Kung Fu Fighting port

Instructions for anyone changing this repository, people and AI coding agents alike. `README.md` covers what the port
is, how to build and run it, and its options; this file covers how to work on it.

## Rules (they are not negotiable)

1. **No game data in any repository, ever.** That means no disc images, no extracted executables or IOP modules, no
   BIOS dumps, and no code generated from the disc. It also means no screenshots, captures, texture dumps or audio
   dumps. `.gitignore` covers `disc/`, `build*/`, `generated/`, `work/`, `dist/`, `recompdata/` and the game-data
   extensions. The pre-commit hook (`scripts/hooks/pre-commit`, enabled by `git config core.hooksPath scripts/hooks`)
   refuses such files by name and refuses anything over 512 KB. Never bypass it (`--no-verify`). Every player supplies
   their own disc.
2. **Never hand-edit generated code.** Everything under `build/generated/` is rebuilt from the disc. Fix the cause
   instead, so the fix is general:
   - the seed or override lists (`port/overrides.txt`, `port/vu1_programs.txt`);
   - the port (`src/`);
   - the recompiler or the runtime (BozoEngine, in `ps2recomp/`).
3. **Engine fixes go in the engine, on this game's branch.** `ps2recomp/` is BozoEngine as a git submodule, on branch
   `feature/kungfufighting-support`:
   1. Commit the fix there first.
   2. Then commit the new submodule pointer here.
   3. Never leave a pointer to a commit that only exists locally once anything is pushed.
4. **Cap build parallelism.** The generated C++ is huge: use about one job per 4 GB of RAM (`-j7` on this 32 GB PC).
   A compiler that exits with no message, or with code -1, ran out of memory. After every build, check that no
   `ninja`, `cmake`, `clang` or `cc1plus` processes of yours are left running.
5. **Ask the owner first** before committing, pushing, creating remote repositories, or doing anything else hard to
   undo. Local commits use the placeholder author `Blake <blake@localhost>`. Rewrite that author before any push.

## Build and run

Run these from Git Bash.

```sh
scripts/setup.sh "<your disc image: .cue, .bin or .iso>"   # disc -> disc/, recompile, build build/kff-recomp(.exe)
cmake --build build -j7 --target kff-recomp                 # after a change (with the toolchain on PATH: scripts/toolchain.sh)
./kff.sh                                                    # the launcher, then the game in a window
./kff.sh --headless --frames 600                            # a quick check without a window
```

Testing without looking at the screen:

- `--pad-script FILE` plays scripted controller input.
- `KFF_CAPTURE=2600,4600 KFF_CAPTURE_DIR=<folder outside the repo>` saves pictures of the window.
- `KFF_LAUNCHER_PAGE=<page> KFF_LAUNCHER_SHOT=<png>` saves a picture of a launcher page
  (`KFF_LAUNCHER_CLICKS` and `KFF_LAUNCHER_PADS` click it and plug in virtual gamepads first).

At frame 2600 the script reaches the title menu. At 4600 it reaches the warehouse fight.

Point `PS2X_USER_DIR` at a scratch folder so test runs don't change the owner's settings in
`%APPDATA%\KungFuFighting_Recomp`.

## Where things are

| Path | What |
|---|---|
| `src/main.cpp` | options, start-up, the window or headless run |
| `src/port.cpp` | registers the port's overrides of game functions. The frame boundaries: `Screen_WaitVSync`, EAGL's `EndFrame` |
| `src/gs.cpp`, `src/vu1.cpp` | the GS translator (GIF and VIF1 DMA into BozoEngine's renderer), the VU1 interpreter, and the translated programs |
| `src/sound.cpp` | the IOP sound driver (`SNDDRV.IRX`, translated at build time) and its SIF wiring |
| `src/display.cpp` | frame pacing in the window |
| `src/widescreen.cpp` | widescreen: the `SetPerspective` override that widens the camera |
| `src/launcher.cpp` | the launcher: Home, Controls, Display, Disc check, Debug, and Mods (laid out like Shrek SuperSlam's) |
| `port/overrides.txt` | the game functions the port replaces. Each one must be registered in `src/` |
| `scripts/` | `setup.sh`, `disc.py`, `toolchain.sh`, `vu1gen.py`, plus the RecompLauncher support (`prepare.py`, `package.py`) and `hooks/` |
| `Setup.cmd` | a release's double-click setup (`scripts/setup-windows.ps1`): tools, disc, FFmpeg, then `prepare.py`, then shortcuts |
| `recomplauncher.json`, `prepare.cmd`, `kff.cmd` | RecompLauncher support: the launcher builds the game on the player's PC; no game-derived code is ever published |
| `work/NOTES.md` | the running log of findings and open questions (ignored by git: local only). Read it first, and keep it current |

## How the port is done (the short version)

- **Code.** `SLUS_200.00` is recompiled whole into `build/generated/kff/`. The game's own functions are replaced by
  overrides listed in `port/overrides.txt`. An override can call the original function (`<name>_0x<addr>`, declared
  in `kff_functions.h`).
- **Graphics.** There is no GS emulation. `src/gs.cpp` reads what the game sends to the GS and draws it with the
  engine's renderer, in GS screen space (640x448).
- **Timing.** The game is paced by its vblank waits. EA's 120 Hz timer is kept on time with
  `Libraries::timerHandlersOnTime`.
- **Widescreen** is Hor+:
  - `SetPerspective`'s field of view and aspect are scaled by k = shape / (4/3).
  - 3D frames are shown wide.
  - In wide frames, the 2D (sprites, and the HUD strips at one depth of 60000 or more) is narrowed by 1/k.

## State (2026-12-18)

- **Working:**
  - Boot, intro movie, title menu, fights, sound without crackle, correct game speed.
  - Keyboard and gamepads; widescreen and ultrawide.
  - RecompLauncher manifest.
- **Not checked:**
  - Past the first fights; saves.
  - Widescreen on other stages and at 16:10 and 32:9.
  - RecompLauncher inside the launcher itself, and Linux.
- **On GitHub:** this repository is unbalanced69/KungFuFightingRecomp; the engine branch is on the fork unbalanced69/BozoEngine.
