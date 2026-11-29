# Return to Castle Wolfenstein for macOS and Linux (id Software GPL source) — vanilla reference

Native macOS (Apple Silicon / x86_64) and Linux (x86_64 / aarch64) build of the original Return to
Castle Wolfenstein **single player** source released by id Software under the GPL
(https://github.com/id-Software/RTCW-SP, commit `70951bc`, version 1.41).
It is meant as a **vanilla reference**: you can check how the original game works, looks and
performs. The engine and game code in `RTCW-SP/src/` are unchanged except for 64-bit and compiler
fixes. The SDL2 platform layer (video, input, audio) and the automation tooling live in
`RTCW-SP/src/sdl/` and `tools/`. The game modules (qagame, cgame, ui) are built from the GPL source
as native shared libraries, as id shipped them.

The first commit is the pristine upstream import, so `git diff <first commit>` shows every change.

## Requirements

macOS (Homebrew):

    brew install sdl2 pkg-config

Debian / Ubuntu:

    sudo apt install build-essential libsdl2-dev zlib1g-dev libgl-dev

## Game data (not included)

This repository contains source code only. The game data is copyrighted: copy it from your own
copy of the game, an installed game or the retail CD image:

    make data                                # from ~/Games/rtcw (an install, or e.g. RCWUSA.iso)
    make data GAMEDIR=/path/to/RCWUSA.iso    # main/pak0.pk3, sp_pak1.pk3, sp_pak2.pk3, ...

The CD's Wise installer is unpacked by `tools/extract_data.py` (Python 3, no Wine needed).

## Build and run

    make             # build ./wolfsp and main/{qagame,cgame,ui}<arch>.so
    make run         # build if needed, then play (ARGS="+set r_fullscreen 0")
    ./run.sh         # same as make run

Vanilla defaults: 640x480 fullscreen (`r_mode 3`; on displays without that mode, the closest one).
For a native resolution use `+set r_mode -1 +set r_customwidth 1920 +set r_customheight 1080`.
Cmd/Alt+Enter toggles fullscreen, Cmd+Q quits on macOS, the key left of "1" opens the console.
Start a level directly with `+set com_introplayed 1 +spmap escape1`.

## Automation

    tools/agentshot.py --map escape1 --pos 1808 1600 -760 --angles 0 -110 0 --weapon mp40 --out /tmp/shot

This loads the map, places the player, writes `/tmp/shot.png` and `/tmp/shot.json` (fps, render
timings, the renderer's `r_speeds` counters, player state). See `AGENTS.md`.

## License

GPL v3 with id's additional terms: see `LICENSE` and `RTCW-SP/COPYING.txt`.
