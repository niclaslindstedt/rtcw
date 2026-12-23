# Return to Castle Wolfenstein (single player and multiplayer) — vanilla reference

## Purpose

This directory is a **reference copy of the original Return to Castle Wolfenstein (2001; id Software /
Gray Matter / Nerve; GPL source releases of SP 1.41 and MP 1.41b, 2010)**: the single player game
in `RTCW-SP/` (`./wolfsp`) and the multiplayer game in `RTCW-MP/` (`./wolfmp`). Use it to check
how the original game does things, and how it looks and behaves: engine, renderer, shaders, game
logic (weapons, AI casts and their scripts, movement, save games), cgame (HUD, effects,
prediction), the menus, file formats. Its value depends on it staying vanilla:

- **Do not "improve" the engine or the game code.** No gameplay or bug fixes, no renderer upgrades,
  no new features, no modernised defaults. Answer "how does RTCW do X" from the code as id wrote it.
- The only acceptable changes are those needed to compile and run on modern macOS and Linux:
  platform layer, 64-bit correctness, compiler fixes. Keep them minimal and comment them
  (`// SDL port: ...`). Add any new deviation to the list below.
- When you cite behavior, cite file and function (e.g. `RTCW-SP/src/game/g_weapon.c:Weapon_Knife`).

Siblings with the same layout and tooling: `../quake`, `../quake2`, `../quake3`.

## Layout

```
rtcw/
  Makefile           make / make data / make run / make clean  (wraps RTCW-SP/Makefile.sdl)
  run.sh             starts ./wolfsp (builds first if missing); extra args are passed through
  run-mp.sh          starts ./wolfmp the same way
  tools/agentshot.py automation: place player, screenshot, fps/render stats (see Agent tooling)
  tools/extract_data.py  `make data`: copies the game data from an install, or unpacks it from the CD image
  .github/workflows/build.yml  CI: compile on Linux (gcc, clang, x86_64 + aarch64) and macOS; no game data
  wolfsp             built single player engine (renderer, client, server, botlib in one binary)
  wolfmp             built multiplayer engine (client + listen server)
  wolfded            built multiplayer dedicated server (no client, renderer, sound, SDL or GL)
  main/              game data and the built game modules: local only, git-ignored, NEVER commit or publish
    pak0.pk3 sp_pak1.pk3 sp_pak2.pk3   id's single player paks (from make data)
    mp_pak0-2.pk3    the multiplayer paks (the SP engine doesn't load mp_*; wolfmp loads pak0 + mp_*)
    qagame<arch>.so cgame<arch>.so ui<arch>.so   built: the SP game modules from this source
    qagame.mp.<arch>.so cgame.mp.<arch>.so ui.mp.<arch>.so   built: the MP game modules
    rtcwkey          the installer's CD key file (SP never asks for a key)
    wolfconfig.cfg   written by the game (your settings); save/ (savegames), screenshots/
    agent/           scratch cfgs and home dir of tools/agentshot.py
  RTCW-SP/           source of https://github.com/id-Software/RTCW-SP (commit 70951bc) + SDL2 port
    Makefile.sdl     build file for this port (detects Darwin/Linux); output in RTCW-SP/build-darwin/
                     or build-linux/
    src/sdl/         new SDL2 platform layer (macOS and Linux) and agent commands (all new code lives here)
    src/client/ server/ qcommon/ renderer/ botlib/ splines/ jpeg-6/   engine
    src/game/ botai/ cgame/ ui/   game modules (qagame, cgame, ui), built as native shared libraries
    src/unix/        id's Linux platform layer (reference; unix_shared.c, unix_net.c and, on Linux,
                     linux_common.c are compiled; unix_main.c was the starting point of sdl/sys_sdl.c)
    src/win32/ macosx/ bspc/ extractfuncs/ ft2/ idLib/   id's other platform layers and tools: not built
    main/ui/menudef.h   id's menu definitions header (the .menu files themselves are in the paks)
  RTCW-MP/           source of https://github.com/id-Software/RTCW-MP (commit 937b209) + the same SDL2 port
    Makefile.sdl     as RTCW-SP's, with MP's file lists (src/unix/Conscript-*); wolfmp, *.mp.<arch>.so
    src/sdl/         the SP port's SDL layer and agent commands, adapted (sys_sdl.c from MP's unix_main.c,
                     agent_team instead of agent_pregame) + sdl_qgl_linked.h (see Deviations)
    MAIN/            id's menudef.h headers (upper case in id's repo)
```

## Game data (never committed)

The repository contains **source code only**. Paks, the CD key file, the built binaries and
everything the game writes (wolfconfig.cfg, savegames, demos, screenshots, logs) are git-ignored
(`.gitignore` ignores the whole top-level `main/`, `*.pk3`, `*.iso`, `rtcwkey`). Never add them, not
even with `git add -f`. Check `git status` before committing. To set up a checkout:

```
make data                              # GAMEDIR defaults to ~/Games/rtcw
make data GAMEDIR=/path/to/RCWUSA.iso  # the CD image, an install directory, or a dir holding either
```

On this machine `~/Games/rtcw` holds only the retail CD image `RCWUSA.iso` (US, version 1.0). Its
files are inside a Wise installer (`Setup/Setup.exe`); `tools/extract_data.py` unpacks them without
running it: it reads the ISO 9660 directory, inflates the installer's deflate streams and names
them by matching each stream's CRC-32 with the WiseScript's install entries. That takes ~3 s and
writes what the installer puts in `Main/`. From an installed game it copies `Main/*.pk3` instead.
Images whose ISO 9660 tree holds only mangled 8.3 names (`SETUP_E4` for `Setup.exe`, as some
retail rips have) are read through their Joliet tree. The Platinum edition's first disc has no
installer for RTCW: its `Setup/Data/Main/sp_pak1-4.pk3` are copied as they are (`sp_pak3`/`sp_pak4`
are the 1.3x/1.41 single player updates); it has no `pak0.pk3` or multiplayer paks, so run
`make data` with the retail CD (or an install) first and the Platinum disc after it.

Without a display or GPU (a cloud Linux container) everything runs: `make`, `make data` from an
image, and `tools/agentshot.py` (it starts `xvfb-run` itself; Mesa llvmpipe renders). Install
`build-essential libsdl2-dev zlib1g-dev libgl-dev xvfb xauth libgl1-mesa-dri` first.

The GPL sources are SP 1.41 and MP 1.41b; the retail CD is 1.0 (no `sp_pak3`/`sp_pak4`,
`mp_pak3-5`, `mp_bin` from the patches). Everything tested so far works with the 1.0 paks: SP menus,
all 25 campaign maps, save/load; the MP menu and all 8 MP maps for both teams (one UI edit, see
Deviations). Paks from an installed patched game are copied too (`make data` takes all `Main/*.pk3`).

Official updates: `make data GAMEDIR=~/Downloads/Wolf_Update_1_41.zip` (or the `.exe` inside it)
adds the update's paks. Its installer is a zip behind a Wise exe stub; `extract_data.py` copies the
`.pk3` entries. The 1.41 update (Dec 2002) is multiplayer only: `mp_pak5.pk3` (77 files: the 1.41
`ui_mp` menus, translations) and `mp_bin.pk3` (id's x86 Windows/Linux cgame/ui, unused by this
port); the rest is Windows executables and PunkBuster. With it, the MP UI loads id's 1.41
`ui_mp/ingame.txt` (main menu included; the `_UI_Init` workaround stays inactive). Its
`menus.txt` also lists `ui_mp/pbinfo.menu` and `ui_mp/mods.menu`, which are in none of these paks:
they come from earlier updates' paks (`mp_pak3`/`mp_pak4`) that this one assumes; the engine
skips them. Tested with it: the MP main menu, all 8 maps for both teams, SP unchanged (SP doesn't
load `mp_*`). It doesn't make pure servers work (`mp_bin.pk3` holds x86 modules only).

Without the full game (e.g. in the cloud or CI) there is nothing to run. CI only compiles.

## Build and run

macOS: Homebrew `sdl2` (and `pkg-config`; zlib is in the SDK). Linux (Debian/Ubuntu; x86_64 and
aarch64, gcc or clang):

```
sudo apt install build-essential libsdl2-dev zlib1g-dev libgl-dev
```

```
make                                   # build ./wolfsp, ./wolfmp and their game modules in main/
make sp / make mp                      # only one of them
make CC=gcc CXX=g++                    # pick the compiler (Linux: gcc or clang)
make run                               # build if needed, then play (fails if main/pak0.pk3 is missing)
make run ARGS="+set r_fullscreen 0 +spdevmap escape1"
./run.sh +set r_mode -1 +set r_customwidth 1920 +set r_customheight 1080
make run-mp                            # multiplayer (./run-mp.sh)
./run-mp.sh +set g_warmup 0 +devmap mp_beach   # a listen server; the limbo menu picks team / class
make run-ded                           # dedicated server on mp_beach (ARGS="+map mp_depot" for another)
./wolfded +set net_port 27961 +map mp_beach    # then: ./wolfmp +connect 127.0.0.1:27961
```

- Defaults are vanilla: `r_mode 3` (640x480) **fullscreen**, the intro cinematic (`wolfintro.RoQ`)
  on every start (`com_introplayed 1` skips it; vanilla forces it on, `common.c:Com_Init`).
  On a display without a 640x480 mode SDL picks the closest one. Cmd/Alt+Enter toggles fullscreen
  (`r_fullscreen` + `vid_restart`), Cmd+Q quits (macOS), the key left of "1" opens the console.
- Start a level from the console like the menus do: `spmap escape1` (or `spdevmap escape1` with
  cheats). Plain `map`/`devmap` start a *deathmatch* type game (`g_gametype` 0): no savegames,
  `server/sv_ccmds.c:SV_Map_f`. The campaign's maps: escape1 escape2 tram village1 crypt1 crypt2
  church boss1 forest rocket baseout assault sfm factory trainyard swf norway xlabs boss2 dam
  village2 chateau dark dig castle end (+ cutscene*).
- With `+devmap` on the command line the intro cinematic takes over the client and the connection
  never completes (vanilla); add `+set com_introplayed 1`.
- Multiplayer: `wolfmp` writes `main/wolfconfig_mp.cfg`. The MP maps: mp_assault mp_base mp_beach
  mp_castle mp_depot mp_destruction mp_sub mp_village. `sv_pure` defaults to 0 in this port (see
  Deviations); `g_redlimbotime`/`g_bluelimbotime` (ms, vanilla 30000) are the respawn waves. The SP
  menu's MULTIPLAYER and the MP menu's SINGLE PLAYER buttons start the other executable.
- `main/wolfconfig.cfg` is written whenever an archived cvar changes (vanilla). Delete it to get the
  defaults back, or start with `+safe` to ignore it once.
- Savegames: `savegame name` / `loadgame name` (`main/save/name.svg`), plus `save/current.svg`
  and `save/autosave/<map>.svg` written by the game. Save and load round-trip in this build;
  loading saves made by the original Windows game is untested.

## Game modules

RTCW has no QVMs: id shipped the game modules as native libraries (`qagamex86.dll`,
`qagamei386.so`, ...). `Makefile.sdl` builds them for the host from `src/game` + `src/botai`
(qagame, `-DGAMEDLL`), `src/cgame` (`-DCGAMEDLL`) and `src/ui`, with id's file lists
(`src/unix/Conscript-*`), and installs them as `main/qagame<arch>.so`, `cgame<arch>.so`,
`ui<arch>.so` (`<arch>` = `arm64` on Apple Silicon, `aarch64` or `x86_64` on Linux).
`sys_sdl.c:Sys_LoadDll` loads them from the current directory, fs_homepath or fs_basepath (+
`main/`), as id's Linux build did. Edit game code, run `make`, and the next start uses it.

The engine/module interface had to change for 64-bit (see Deviations): `vmMain` and the syscall
callback pass `intptr_t` instead of `int`, because the modules pass pointers through them.

## Agent tooling

Use this to look at how the original game renders a place, or to measure it.
`screencapture` does not work from the agent sandbox, so always use these tools.
The interface is the same as in the Quake 1-3 references (`../quake`, `../quake2`, `../quake3`).

### tools/agentshot.py (start here)

```
tools/agentshot.py --map escape1 --out /tmp/rtcw/escape1
tools/agentshot.py --map escape1 --pos 1808 1600 -760 --angles 10 -110 0 --weapon mp40 \
    --pause --bench 120 --out /tmp/rtcw/shot
tools/agentshot.py --map village1 --width 1280 --height 720 --nohud --cmd "cg_drawGun 0" --out /tmp/rtcw/x
tools/agentshot.py --map escape1 --no-notarget --settle 900 --save t1 --out /tmp/rtcw/fight
tools/agentshot.py --load t1 --out /tmp/rtcw/loaded      # main/agent/home/main/save/t1.svg
tools/agentshot.py --mp --map mp_beach --team allies --class lieutenant --weapon sten --out /tmp/rtcw/beach
```

The script runs a hidden window (`--show` to see it) with sound off (`--sound` turns it on), with
`+safe` (your wolfconfig.cfg is not read), `fs_homepath` = `main/agent/home` (the cvars it sets and
its savegames are not mixed with yours), `com_introplayed 1` (no intro cinematic) and
`agent_pregame 1` (the briefing screen is dismissed like its arrow button does). It loads the
map with `spdevmap` (single player game, cheats on), waits until the first snapshot is in, the 3D
view is drawn and no menu or console is up, then:

1. enables god and notarget (`--no-god`, `--no-notarget` to skip; without notarget the AI attacks)
2. gives the weapon and ammo (`give <item>`, `give ammo`), then selects it (`weapon N`)
3. runs `setpos`, then any `--cmd` lines
4. waits `--settle` frames (default 150: the weapon switch)
5. runs `setpos` again and, with `--pause`, freezes the world 3 frames later (`agent_pause 1`)
6. measures `--bench` frames (default 60), captures the screenshot, optionally `savegame --save`,
   and quits

With `--mp` it runs `./wolfmp` instead: `devmap <map>` (a listen server, `g_gametype` 5), sets the
limbo cvars `mp_team`/`mp_playerType`/`mp_weapon` and `agent_team` so the player joins `--team`
(axis/allies) as `--class` (soldier/medic/engineer/lieutenant) with `--weapon` as spawn weapon
(mp40 thompson sten mauser sniperrifle panzerfaust venom flamethrower; others are given), with
`g_redlimbotime`/`g_bluelimbotime` 1000 (spawn after 1 s) and `g_warmup 0`. The JSON's `state` has
`team` (1 axis, 2 allies, 3 spectator) and `class` instead of `skill`. `--save/--load` are SP only.

Outputs: `<out>.png` (native engine resolution, gamma corrected like the `screenshot` command),
`<out>.json` and `<out>.log` (engine output). The JSON is also printed to stdout. Exit code 0 means
success. A run takes about 4-5 s.

- Weapons: `knife luger mp40 mauser fg42 grenade panzerfaust venom flamethrower tesla colt thompson
  pineapple sniperrifle sten akimbo dynamite`, the weapon numbers (`game/bg_public.h:weapon_t`),
  or the item name (`"Mauser Rifle"`).
- Other options: `--width/--height` (default 640x480, any size via `r_mode -1`), `--fov` (`cg_fov`),
  `--nohud` (`cg_draw2D 0`), `--skill` (`g_gameskill` 0-3), `--maxfps` (`com_maxfps`),
  `--windowed`, `--timeout`, `--game` (`fs_game`; the mod's game modules must be built for this CPU; `agent_ents` under a mod's own qagame writes only the fields the engine shares, `"source": "engine"` below), `--demo` (timedemo of a recorded demo; none ship with the game).
- Headless Linux (no `DISPLAY`/`WAYLAND_DISPLAY`, e.g. a cloud container with no GPU): the tool runs
  the engine under `xvfb-run` by itself, and Mesa's llvmpipe renders the GL frames on the CPU
  (packages `xvfb xauth libgl1-mesa-dri`). The JSON's `state.gl_renderer` says `llvmpipe`.
- Observing outcomes (numbers, not pictures):
  - `--ents T[,T...]`: at each game time T (seconds since the map started; `0` = the first frame
    of the level) write `<out>.ents.<T>.json` (the `agent_ents` format below; T printed with `%g`).
    `--ents-filter PREFIX` keeps only classnames starting with PREFIX (`ai_` for the AI casts,
    `func_`, `misc_`). The run quits once the last dump is written; the result JSON lists them
    under `ents`. Not with `--pause` (a paused world's clock stops).
  - `--shot-at T`: take the screenshot at game time T with the world running (instead of after the
    bench). Not with `--pause`.
  - `--fixed [MS]`: every engine frame advances the clock by exactly MS milliseconds (default 10;
    `-agentstep MS` below, `com_maxfps` 1000/MS), so a run repeats: same inputs, same dumps, same
    picture. Without it the frame times and the random seeds follow the wall clock and runs
    differ. The game then runs faster than real time, so the bench numbers mean nothing. The
    result JSON gets `agentstep_ms`.
  - The first sample of a map reads time 0.3 (the server runs frames while spawning). The AI casts
    (`ai_soldier`, `ai_zombie`, ...) join as clients a few frames later, so they are missing from a
    dump at 0.
  - In single player the world waits on the briefing screen until `agent_pregame` starts the level,
    so the AI begins moving a little after time 0. The server runs at `sv_fps` 20: game time moves
    in 50 ms steps.
- Captures look like the fullscreen game: the hidden window is created with `r_fullscreen 1`, so the
  renderer uses overbright lighting and the capture is gamma corrected the way
  `tr_init.c:RB_TakeScreenshot` does it. `--windowed` (and `--show`) renders like a window: darker.
- `--pos` is the player **origin**; the eye is origin + 40 z when standing (`DEFAULT_VIEWHEIGHT`;
  `state.eye` in the JSON is the actual view origin of the last frame).
- `--angles` is pitch yaw roll in degrees: pitch > 0 looks **down**, yaw 0 = +X, 90 = +Y.
- Find coordinates with `getpos` (or the vanilla cgame command `viewpos`) in the console, or read
  `state.setpos` from a previous run's JSON: it is a ready-to-paste `setpos` line. The start of
  escape1 (the cell) is `1808 1600 -760`, yaw -110. A point outside the map shows up as `view_cluster` -1.

JSON fields:
- `bench.fps`: real frame rate. It is **capped by `com_maxfps`** (vanilla 85) in
  `qcommon/common.c:Com_Frame`, which waits whole milliseconds: 1000/85 = 11 ms frames, so 90.9 fps.
  The tool turns vsync off (`r_swapInterval 0`). Use `--maxfps 1000` to measure higher.
- `bench.fps_uncapped`: 1000 / (render_ms + present_ms).
- `bench.render_ms`: `re.BeginFrame` to the buffer swap: the cgame module building the scene and
  2D, the renderer front end and back end (CPU time to issue GL commands).
  `bench.backend_ms`: `re.EndFrame` to the swap (the back end, `tr_backend.c`).
  `bench.present_ms`: `SDL_GL_SwapWindow` (the GPU finishes here).
- `bench.per_frame_avg` / `per_frame_max`: the renderer's own counters (what `r_speeds` prints,
  `tr_cmds.c:R_PerformanceCounters`): `shaders`, `surfaces`, `leafs`, `vertexes`, `triangles`,
  `triangles_total` (all passes), `texture_mb`, the patch/md3 cull counts, dlight and flare counts,
  and the scene contents cgame added (`refentities`, `dlights`, `polys`, `polyverts`), `view_cluster`.
- `state`: the player **in the captured frame** (`agent_capture`'s state file; `bench_state` holds the
  same fields at the end of the bench): map, in_game, `cls_state` / `key_catchers` / `ui_menu` (client state, `KEYCATCH_*`,
  `ui/ui_public.h:uiMenuCommand_t`), origin, eye, angles, `setpos`, velocity, weapon, health, armor,
  `ammo` / `ammoclip` (by ammo index, `bg_misc.c:BG_FindAmmoForWeapon`), `weapons_owned`, score,
  `skill` (g_gameskill), time, paused, view leaf/cluster/area/contents, resolution, refdef rect,
  fov, cg_fov, hud, GL renderer/version.

### Console commands (src/sdl/agent.c; not in vanilla RTCW)

| Command | Effect |
|---|---|
| `setpos x y z [pitch yaw roll]` | Move the local player (needs a local server). Sets the shared `playerState_t` origin, zeroes velocity and the pm timers, toggles `EF_TELEPORT_BIT` (no interpolation), sets `delta_angles`, and relinks the entity. No teleport effect, no telefrag (unlike the vanilla cheat `setviewpos`). |
| `getpos` | Print the current position as a `setpos ...` line. |
| `agent_when_ready <cmds>` | Run `<cmds>` once in the game (first snapshot, 3D view drawn, no menu or console) and `agent_settle` (default 10) more frames have passed. |
| `agent_sleep <frames> <cmds>` | Run `<cmds>` after N rendered frames. Quote multiple commands: `agent_sleep 10 "give MP40; weapon 3"`. |
| `agent_capture <file.png> [state.json]` | Write the next finished frame as a PNG at native resolution (`.bmp` also works); with a second path, also write the state JSON (`{"state": {...}}`) of that same frame. |
| `agent_bench <frames> <file.json>` | Measure the next N frames and write bench + state JSON (also prints a summary line). |
| `agent_info [file.json]` | Write the state JSON (or print to stdout) and print a `setpos` line. |
| `agent_pause [0\|1]` | Freeze the world: sets `cl_paused` (what the in-game menus do). |
| `agent_key <key>` | Press and release a key (key names as for `bind`: `MOUSE1`, `ESCAPE`, `SPACE`, ...). |
| `agent_quit` | Exit immediately: no `wolfconfig.cfg` write. |
| `agent_ents <file.json> [prefix]` | Write every in-use game entity (only those whose classname starts with `prefix`, if given) as JSON and print `agent_ents: N entities -> file`. Needs a local server. Read-only. Shape below. A mod's own qagame (no agent code): the fields the engine shares (`"source": "engine"`, below). |
| `agent_at <seconds> <cmds>` | Run `<cmds>` once the game time (seconds since the map started: `level.time - level.startTime`) reaches `<seconds>`; checked after every engine frame; fires at once if already past. Up to 32 pending, run in the order queued; waits while no local game runs, so it can be queued before the map: `+exec` a cfg of `agent_at 0 agent_ents /tmp/e.json` lines. The rest of the line is the command (quotes are not kept). |
| `agent_loadtimes 0\|1` | GE timing addition. With 1, the first frame drawn in a newly loaded map prints the map's load by stage, in ms: `load: <stage> <ms> ms <count>x` and `load: total`. Stages as in `../quake3`: `sv.start`, `sv.shutdown`, `sv.fs`, `sv.world` (the collision map), `sv.game` (qagame and its entities), `sv.settle`, `sv.end`, `cl.gamestate`, `cl.downloads`, `cl.renderer`, `cl.sound`, `cl.ui`, `cl.flush`, `cl.load`, `cl.cgvm`, `cg.init`, `cg.cmap`, `cg.sounds`, `cg.world` (the renderer's map), `cg.media` (the rest of cgame's init), `frame.first`. Set it before the map loads: `./wolfsp +safe +set vid_hidden 1 +set s_initsound 0 +set com_introplayed 1 +set agent_loadtimes 1 +spdevmap escape1 +agent_when_ready agent_quit`. |
| `-agentstep <ms>` (command-line option) | Every main-loop pass advances `Sys_Milliseconds` by exactly `<ms>` (a fake clock, no wall time), so frame times and the clock-taken random seeds (`G_InitGame`'s `srand`, `SV_SpawnServer`'s checksum feed) repeat. `com_maxfps` must allow `<ms>` frames (`1000 / com_maxfps <= ms`) or `Com_Frame` waits forever. Keep sound off (`s_initsound 0`). |
| `+set agent_team "<args>"` | MP only: when the limbo menu shows for a spectator, run `team <args>` (e.g. `r 0 3 0 0`: axis, soldier, MP40; `game/g_cmds.c:Cmd_Team_f`) until the team is joined, then close the menu. |
| `+set agent_pregame 1` | SP only: start the level as soon as the single player briefing screen shows (`UIMENU_PREGAME`): `fade`, `g_playerstart 1`, close the menus, as its arrow button's `uiScript playerstart` does. |
| `+set vid_hidden 1` | Create the window hidden; rendering and capture still work; hardware gamma is not applied. |

`agent_ents` JSON: `{"map", "skill" (g_gameskill), "gametype", "time" (seconds since the map started),
"level_time_ms" (the game's `level.time`), "source", "filter", "entities": [{"num" (entity number), "classname",
"targetname", "target", "model", "model2", "aiName" (strings, `""` when unset), "origin"
(`r.currentOrigin`), "angles" (a client's view angles, else `r.currentAngles`), "mins", "maxs",
"velocity" (a client's `ps.velocity`, else `s.pos.trDelta`), "health", "takedamage", "eType", "trType",
"contents", "flags", "onground" (bool), "groundentity" (entity number or -1; the world is 1022,
`ENTITYNUM_WORLD`), "waterlevel", "frame", "nextthink" (seconds since the map started, 0 when none),
"enemy" (entity number or -1), "spawnflags", "aiCharacter", "aiInactive", "pm_type" (clients and AI
casts, else -1), "weapon", "team" (clients, else -1)}]}`. Floats are written with 9 significant
digits (round-trip exact), NaN/inf as `null`. The AI casts are clients (entities 1-63 in single
player; classname `ai_soldier`, `ai_zombie`, ...). `"source"` is `"game"` when the qagame built
from this source wrote it.

**Any mod (`"source": "engine"`).** A mod's own qagame (no `Agent_Module_WriteEnts`) gets what the
engine shares with every game module (`sharedEntity_t`: `entityState_t` + `entityShared_t`, a
client's `playerState_t`, the client slots), with the same keys: num, model (a brush model's `*N`),
origin, angles, mins, maxs, velocity, eType, trType, contents, onground, groundentity, frame,
weapon, and for clients pm_type, team (`PERS_TEAM`) and health (`STAT_HEALTH`). The rest is
`null`, including `level_time_ms`; classname is `player` for the player and `null` for the AI casts
and bots. `time` (and `agent_at`) run on the engine's clock from the game's start (the `sv.game`
load stage). A prefix filter can only match `player`. An entity is in use when its `s.number` is
its own number (the game clears a freed one). Checked with this source's qagame built without the
agent code: every non-null field matched the full dump on escape1 (815 and 804 entities at 1 s and
3 s) and on mp_beach (430), and the times matched.

Vanilla commands that are useful here: `god`, `notarget`, `noclip`, `give <item>|all|weapons|ammo|health`,
`weapon <n>`, `spmap`/`spdevmap`, `savegame`/`loadgame`, `viewpos`, `cg_fov`, `cg_draw2D 0`,
`cg_drawGun 0`, `r_speeds 1`, `timescale`, `screenshot` / `screenshotJPEG`, `r_showtris`,
`r_lockpvs`, `r_drawworld 0`, `cinematic <name>.RoQ`.

You can also drive the engine by hand:
`./wolfsp +safe +set vid_hidden 1 +set s_initsound 0 +set com_introplayed 1 +set agent_pregame 1 +spdevmap escape1 +agent_when_ready exec agent/x.cfg`.
Write the cfg into `main/agent/` and end it with `agent_quit`. Always make sure no `wolfsp`
process is left running (`pkill -x wolfsp`).

### The same in every reference (`../quake`, `../quake2`, `../quake3`, `../rtcw`)

The four reference repos keep one agent interface; this table is the same in each AGENTS.md, so keep
them in step when one changes. Where a game differs, the cell says how.

| Piece | Quake | Quake II | Quake III | RtCW |
|---|---|---|---|---|
| `agentshot.py` map run: `--map --pos --angles --weapon --skill --fov --nohud --settle --bench --pause --cmd --width --height --show --sound --timeout --out` | yes | yes | yes (`--skill` is the bots' skill) | yes |
| `--demo` (timedemo + a capture) | yes | yes | yes | yes |
| `--game` (a mission pack or mod beside the base folder) | `-game` | `game` | `fs_game` | `fs_game` |
| `--ents`, `--ents-filter`, `--shot-at` (game time, s) | `sv.time` (map loads at 1.2) | level time (first frame 0.2) | since map start | since map start |
| `--fixed` (runs repeat byte for byte) | `-agentstep` + 1/72 s | `fixedtime` MS | `-agentstep` MS | `-agentstep` MS |
| `agent_ents` under a mod's own game code (`"source"`: `"game"` = every field, `"engine"` = only what the engine shares with any game, the rest `null`) | every field in every mod (`entvars_t` is the same in every progs.dat) | mission packs: every field (their library has the agent code); other mods: `"engine"` | Team Arena: every field (its qagame is built from this source); other mods: `"engine"` | other mods: `"engine"` |
| `state` = the screenshot's frame, `bench_state` = end of the bench | yes | yes | yes | yes |
| Headless Linux with no display | software and GL run (SDL offscreen) | soft runs offscreen; GL starts `xvfb-run` itself | starts `xvfb-run` itself | starts `xvfb-run` itself |
| Commands `setpos getpos agent_when_ready agent_sleep agent_capture <png> [state.json] agent_bench agent_info agent_quit agent_ents agent_at agent_key agent_loadtimes` | yes | yes | yes | yes |
| Pausing the world | vanilla `pause` (`pausable 1`) | vanilla `pause` | `agent_pause` | `agent_pause` |
| Hiding the HUD | vanilla `viewsize 120` | `agent_hud 0` | vanilla `cg_draw2D 0` | vanilla `cg_draw2D 0` |
| Game-specific extras | `--renderer soft\|gl` | `--renderer soft\|gl` | `--bots`, `--gametype`, `--maxfps`, `--windowed` | `--mp --team --class`, `--save/--load`, `agent_pregame`, `agent_team`, `--maxfps`, `--windowed` |

## Deviations from upstream id source

To see the exact edits, diff against the first commit (the pristine import of id-Software/RTCW-SP
70951bc). Every edited line in id's files carries a `SDL port` comment.

Platform layer (new files in `RTCW-SP/src/sdl/`, replacing the X11/OSS parts of `src/unix/`; one
code base for macOS and Linux, built by `RTCW-SP/Makefile.sdl`; adapted from `../quake3`):
- `sys_sdl.c`: id's `unix/unix_main.c` (main, tty console, event queue, `Sys_*`) adapted: chdir to
  the executable's directory (`_NSGetExecutablePath` or `/proc/self/exe`), **`fs_homepath` defaults
  to the install directory** (configs, saves and screenshots go to `./main`, not `~/.wolf`), arch
  strings, module file names `<name><arch>.so`, the intptr_t module ABI, command line arguments
  with spaces are quoted.
- `sdl_glimp.c`: `GLimp_*` over SDL (OpenGL 2.1 compatibility context), the same extensions and
  cvars as `unix/linux_glimp.c` (`GL_ARB_multitexture`, `GL_EXT_texture_env_add`,
  `GL_EXT_compiled_vertex_array`, `GL_S3_s3tc`, `GL_NV_fog_distance` when present; no ATI truform
  or anisotropic filtering, as on Linux), hardware gamma via `SDL_SetWindowGammaRamp`. Window title
  "Wolfenstein". The 1999 chipset workarounds are dropped. `r_logFile` and `r_glDriver` do nothing.
- `sdl_qgl.c`: with `USE_SDL`, `renderer/qgl.h` maps `qgl*` to `gl*` (id's `qgl_linked.h`) and the
  binary links OpenGL.framework / libGL; only the extension pointers remain.
- `sdl_input.c`: keyboard/mouse (relative mouse mode; released while the console is down in a
  window), the key left of "1" always toggles the console, Cmd/Alt+Enter, Cmd+Q. No joystick.
- `sdl_snd.c`: `SNDDMA_*` over SDL audio (cvars `sndbits`, `sndspeed`, `sndchannels`, `s_khz`).
- `vm_none.c`: stubs for the QVM compiler (no QVMs exist for Wolf; the interpreter still builds).
- No x86 assembly (`ftol.nasm`, `snapvector.nasm`, `matha.s`, `snd_mixa.s`); id's C fallbacks are used.

Agent tooling (debug aids, not original; none of it changes game or renderer behavior):
- `agent.c`, `agent_sv.c`, `agent_ref.c`, `agent_ref.h` (as in `../quake3`; RTCW weapons and player
  state; `agent_key`, `agent_pregame`, `agent_ents`, `agent_at`). `sys_sdl.c` calls `Agent_Init` in
  `Sys_Init` and `Agent_Frame` after every `Com_Frame`.
- `agent_game.c`: built into qagame (`Makefile.sdl` `GAME_SRC`) against the game's own `g_local.h`,
  exporting `Agent_Module_WriteEnts` and `Agent_Module_LevelTime` for `agent_ents`/`agent_at`;
  read-only. `sys_sdl.c:Sys_LoadDll` remembers the qagame handle and `Sys_GameSymbol` dlsyms into it.
  A mod's own qagame has neither: `agent_sv.c:Agent_SV_WriteSharedEnts` writes the shared fields and
  `Agent_SV_LevelTime` (started by the `sv.game` load stage) is the clock.
- `-agentstep` (opt-in): `sys_sdl.c` advances a fake clock once per main-loop pass, and
  `unix/unix_shared.c:Sys_Milliseconds` returns it while the option is on (the one id file the
  tooling touches, marked `SDL port`). Without the option the clock is unchanged.
- GE timing addition (map-load stages, `agent_loadtimes`): `Agent_LoadStage` in `sdl/agent.c`, its
  prototype in `qcommon/qcommon.h` (an empty macro for the dedicated server), and one-line calls
  marked `// GE timing addition` in `server/sv_init.c` (`SV_SpawnServer`), `client/cl_parse.c`
  (`CL_ParseGamestate`), `client/cl_main.c` (`CL_DownloadsComplete`, `CL_StartHunkUsers`) and
  `client/cl_cgame.c` (`CL_InitCGame` and the cgame's map syscalls). They read the clock only; game
  behaviour is unchanged. The same in RTCW-MP.

64-bit module ABI (the modules pass pointers to the engine and back):
- `qcommon/qcommon.h`, `vm_local.h`, `vm.c`: `VM_DllSyscall`, the `systemCall` handlers
  (`cl_cgame.c:CL_CgameSystemCalls`, `cl_ui.c:CL_UISystemCalls`, `sv_game.c:SV_GameSystemCalls`),
  `VM_Call`, `VM_ArgPtr` use `intptr_t` (were `int`); `vmMainProc_t` is the non-variadic `vmMain`
  type; `VMF(x)` reads the float bits from the low 32 bits (`_vmf`); handlers return the real
  pointers of `memset`/`memcpy`/`strncpy`. `VM_Call` copies its varargs for the interpreter.
- `game/q_shared.h:QVA_INTPTR`: every argument of a module's `syscall(...)`
  (`g_syscalls.c`, `cg_syscalls.c`, `ui_syscalls.c`) and of the engine's `VM_Call(...)` is cast to
  `intptr_t` by a macro, because an `int` passed through `...` and read back as `intptr_t` has
  undefined upper bits on x86_64 and arm64.
- `vmMain` (`g_main.c`, `cg_main.c`, `ui_main.c`) takes 12 `intptr_t` arguments and returns
  `intptr_t` (`GAME_CLIENT_CONNECT` returns a pointer); `dllEntry` takes the intptr_t syscall
  (also in the extractfuncs-generated `g_func_decs.h`). `sv_bot.c` passes the AICast positions as
  pointers (were `(int)` casts).

Engine and game edits (64-bit and toolchain; each marked `SDL port`):
- `client/cl_main.c:CL_RefPrintf` (SP): `vsnprintf` into its 4 KB buffer (was `vsprintf`; Mesa lists
  more than 4 KB of GL extensions, which `GfxInfo_f` prints, and `_FORTIFY_SOURCE` aborted). MP's
  1.41b code already used `Q_vsnprintf`.
- `Makefile.sdl`: botlib is built with `-fno-tree-vectorize` (SP, MP and the dedicated server):
  `l_memory.c:GetMemory` blocks are only 8-byte aligned and GCC's vectorizer stores 16 bytes aligned
  into them, a SIGSEGV in `l_precomp.c:PC_Directive_define` when the UI parses its menus on x86_64
  Linux.
- `botlib/be_aas_route.c`: the route cache (`maps/*.rcd`, 64 in pak0) holds `aas_routingcache_t`
  records in the 32-bit memory layout (3 pointers); `AAS_ReadCache`/`AAS_WriteCache` convert them
  (it crashed reading the retail files). `AAS_DecompressVis` end pointer without an int cast.
- `ui/ui_shared.c`: the menu memory pool (`MEM_POOL_SIZE`) scales with the pointer size (the menu
  structs are mostly pointers; "UI_Alloc: Failure. Out of memory!" otherwise).
- `qcommon/md4.c`: `UINT4` is `unsigned int` (was `unsigned long`).
- `qcommon/files.c`: pak list `qsort` element size `sizeof(char *)` (was 4).
- `qcommon/common.c`: hunk alignment through `intptr_t`.
- `renderer/tr_main.c`: `SWAP_DRAW_SURF` swaps the whole `drawSurf_t` (16 bytes with a 64-bit pointer).
- `client/cl_cin.c`: RoQ motion offsets `mcomp[]` are signed `int`, and the buffer delta `t[]` is
  computed without 32-bit pointer wrap-around.
- `game/q_math.c:Q_rsqrt`, `qcommon/cm_trace.c:SquareRootFloat`: the float bit hack uses `int` (was `long`).
- `renderer/tr_image.c:LoadBMP` reads 32-bit header fields as `int` (was `long`).
- Pointer-to-int casts made explicit (`(int)(size_t)` / `intptr_t`, same values): field offset macros
  (`msg.c` NETF/PSF, `g_local.h` FOFS/CFOFS, `ai_cast.h` CSFOFS, `cg_event.c` PEFOFS,
  `be_ai_goal.c`, `be_ai_weap.c`), `tr_bsp.c`, `cm_polylib.c`, `tr_init.c`, `vm.c`,
  `vm_interpreted.c`, `sv_client.c`.
- `game/q_shared.h`: a modern macOS block (not id's PowerPC/hard-linked one; `CPUSTRING`
  `macos-arm64`/`macos-x86_64`), Linux `CPUSTRING`s for x86_64/aarch64, `<stdint.h>`.
- `renderer/qgl.h`: `USE_SDL` includes `<OpenGL/gl.h>` / `<GL/gl.h>` and uses `qgl_linked.h`.
- `unix/unix_shared.c`: the C `Sys_SnapVector`/`fastftol` are used on all non-x86 builds.
- Toolchain: `-fsigned-char` (as id's Construct; `char` is unsigned on arm64),
  `-fno-strict-aliasing -ffp-contract=off -fgnu89-inline -fno-common`.

Vanilla behaviour kept on purpose (worked around in the tooling, not fixed):
- The intro cinematic on every start overrides a `+devmap`/`+spdevmap` connect (`com_introplayed 1`).
- `server/sv_ccmds.c:SV_LoadGame_f` appends `spdevmap save/x.svg` without a newline, so a
  `+loadgame` followed by more startup commands runs them into one line (agentshot delays it).
- `WARNING: tess.xyz not 16 byte aligned` at startup (`tr_init.c:R_Init` checks the alignment of
  the global `tess`; only a warning).

### Multiplayer (RTCW-MP)

The MP tree got the same platform layer, tooling and 64-bit edits as SP (the shared code is nearly
identical; the edits carry the same `SDL port` comments). MP-specific:
- `src/sdl/sys_sdl.c` (from MP's `unix/unix_main.c`): module names `<name>.mp.<arch>.so`
  (`Sys_GetDLLName`). The client block of `Sys_LoadDll` that checks the version of a module in
  fs_homepath (deleting it on a mismatch) and extracts cgame/ui from `mp_bin.pk3` for pure servers
  is compiled out: no pak has modules for these CPUs, and fs_homepath is the install directory, so
  it would delete the modules built from this source.
- `server/sv_init.c`: `sv_pure` defaults to 0 (was 1). A pure server requires the client's cgame/ui
  to come from `mp_bin.pk3` (`sv_client.c:SV_VerifyPaks_f`), so every client, even the local one,
  was kicked as unpure. `+set sv_pure 1` restores it (and kicks you).
- `qcommon/qcommon.h`: the `SYS_DLLNAME_*` names (used only by that pure check) are also defined
  for macOS (they were Linux / Mac OS 9 only: `#error unknown OS`).
- `renderer/qgl.h` + `src/sdl/sdl_qgl_linked.h`: MP's `renderer/qgl_linked.h` is empty, so the SP
  release's (same renderer) is used.
- `renderer/tr_shader.c:FixRenderCommandList` stops at the end of the frame's commands
  (`cmdList->used`): `RC_END_OF_LIST` is only written when the frame is issued, so registering a
  shader mid-frame (the HUD's `CG_DrawPlayerAmmoValue`) walked into the previous frame's bytes and
  took two floats for the drawSurfs pointer: a crash in ~40% of MP starts. Not in SP's renderer.
- `botlib/l_script.c:StripDoubleQuotes`, `StripSingleQuotes` move the string with `memmove` (was a
  `strcpy` onto itself, which newer glibc garbles: picture names in the menu scripts were spoiled and
  the limbo menu showed grey panels).
- `ui/ui_main.c:_UI_Init`: if `ui_mp/ingame.txt` doesn't load the "main" menu (the 1.0 paks; the
  1.41 code expects the patch's paks), `uiInfo.inGameLoad` is set so `UIMENU_MAIN` loads
  `ui_mp/menus.txt` (`UI_LoadNonIngame`, otherwise dead code). Without it the main menu was black.
- `game/bg_animation.c:BG_GetConditionValue` casts the address of an `int[2]` with `(intptr_t)`
  (vanilla reads the truncated address there; kept).
- `unix/linux_common.c` includes `<string.h>` (Linux; SP's already did).
- `sdl/sys_sdl.c` declares `InitSig` (`unix/linux_signals.c`) for the dedicated build.
- `src/sdl/sdl_input.c` always defines `in_subframe` (MP's `unix_shared.c` references it on macOS).
- `client/cl_main.c` (SP and MP): `startMultiplayer` / `startSingleplayer` run `./wolfmp` /
  `./wolfsp` (were `WolfMP.exe`, `./wolf.x86`, ...).
- Dedicated server `wolfded` (`Makefile.sdl`, id's `Conscript-dedicated` list): `null/` client,
  input and sound, `-DDEDICATED -DC_ONLY`, `sdl/sys_sdl.c` without the agent hooks, links only zlib
  (no SDL, GL). It reads the console from stdin (tty console unless `+set ttycon 0`), writes
  `main/wolfconfig_mp.cfg` (the same file as `wolfmp`, as in vanilla), and loads `main/qagame.mp.<arch>.so`. Tested: a `wolfmp` client
  connects over UDP, joins a team and spawns.
- Not built: `mp_bin.pk3` packing. The auto-update,
  master server and CD key authorization code is built unchanged and untested (it needs id's
  servers). Tested: local listen servers (`devmap`).

## Where things are

| Area | Files |
|---|---|
| Main loop, cvars, commands, filesystem (pk3) | `qcommon/common.c`, `cvar.c`, `cmd.c`, `files.c` |
| Module loading / syscalls | `qcommon/vm.c`; `client/cl_cgame.c`, `cl_ui.c`, `server/sv_game.c` (syscall tables); `sdl/sys_sdl.c:Sys_LoadDll` |
| Network protocol / delta compression | `qcommon/msg.c`, `net_chan.c`, `huffman.c`, `client/cl_parse.c`, `server/sv_snapshot.c` |
| Collision / BSP / patches | `qcommon/cm_load.c`, `cm_trace.c`, `cm_patch.c`, `cm_test.c`, `qcommon/qfiles.h` |
| Server, map/save commands | `server/sv_main.c`, `sv_init.c`, `sv_ccmds.c` (`spmap`, `loadgame`), `sv_client.c`, `sv_game.c`, `sv_bot.c` |
| Client | `client/cl_main.c`, `cl_input.c`, `cl_cgame.c`, `cl_scrn.c`, `cl_console.c`, `cl_keys.c`, `cl_cin.c` (RoQ) |
| Sound | `client/snd_dma.c`, `snd_mix.c`, `snd_mem.c`, `snd_adpcm.c`, `snd_wavelet.c` |
| Renderer | `renderer/tr_main.c`, `tr_world.c`, `tr_shader.c`, `tr_shade.c`, `tr_shade_calc.c`, `tr_backend.c`, `tr_bsp.c`, `tr_image.c`, `tr_sky.c`, `tr_flares.c`, `tr_marks.c`, `tr_mesh.c` (md3), `tr_cmesh.c` (mdc), `tr_animation.c` (mds skeletal), `tr_init.c` |
| Game logic (qagame) | `game/g_*.c` (entities, items, combat, weapons `g_weapon.c`, movers, triggers, scripts `g_script*.c`, save games `g_save.c`) |
| AI (casts) | `game/ai_cast*.c` (characters, sight, fight, scripts `ai_cast_script*.c`), `botai/` (Q3 bot code, mostly unused in SP) |
| Shared player movement | `game/bg_pmove.c`, `bg_slidemove.c`, `bg_misc.c` (item list), `bg_animation.c`, `bg_public.h` |
| Bot / AAS library (engine side) | `botlib/be_aas_*.c` (navigation, route cache), `be_ai_*.c`, `l_*.c` |
| cgame (HUD, effects, prediction) | `cgame/cg_draw.c`, `cg_view.c`, `cg_ents.c`, `cg_weapons.c`, `cg_effects.c`, `cg_particles.c`, `cg_flamethrower.c`, `cg_players.c`, `cg_event.c` |
| Menus (ui) | `ui/ui_main.c`, `ui_shared.c` (menu script interpreter); the `.menu` files are in `sp_pak1.pk3` |
| Shared types / API | `game/q_shared.h`, `game/g_public.h`, `cgame/cg_public.h`, `ui/ui_public.h`, `cgame/tr_types.h`, `renderer/tr_public.h` |
