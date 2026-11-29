#!/usr/bin/env python3.12
"""agentshot.py -- drive vanilla Return to Castle Wolfenstein (single player, or multiplayer with --mp)
from scripts: load a map, place the player, pick a weapon, take a screenshot and collect fps /
renderer statistics.
Same interface as the Quake 1-3 tools (../quake, ../quake2, ../quake3: tools/agentshot.py).

Examples
  tools/agentshot.py --map escape1 --out /tmp/escape1
  tools/agentshot.py --map escape1 --pos 1808 1600 -760 --angles 0 -110 0 --weapon mp40 \\
      --pause --bench 120 --out /tmp/shot
  tools/agentshot.py --map village1 --width 1280 --height 720 --nohud --cmd "cg_drawGun 0" --out /tmp/x
  tools/agentshot.py --map escape1 --no-notarget --settle 600 --out /tmp/fight   # let the guards react
  tools/agentshot.py --demo mydemo --out /tmp/d        # timedemo of main/demos/mydemo.dm_* (none ship)
  tools/agentshot.py --mp --map mp_beach --team allies --class medic --out /tmp/beach   # multiplayer

Headless Linux: run under a virtual X server, e.g. xvfb-run -a tools/agentshot.py ... (Mesa llvmpipe).

Outputs <out>.png (native engine resolution), <out>.json (bench + state), <out>.log
(engine output). Prints the JSON to stdout. Exit status 0 on success.
Positions are the player origin (the eye is origin + 40 z when standing: DEFAULT_VIEWHEIGHT).
Angles are pitch yaw roll in degrees (pitch > 0 looks down, yaw 0 = +x, 90 = +y).
"""

import argparse
import json
import os
import re
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINE_SP = os.path.join(ROOT, "wolfsp")
ENGINE_MP = os.path.join(ROOT, "wolfmp")
AGENT_DIR = os.path.join(ROOT, "main", "agent")   # cfg scratch files (exec'd as agent/*.cfg)
MODULE_SUFFIX = {"arm64": "arm64", "aarch64": "aarch64"}.get(os.uname().machine, "x86_64")

# name -> (item pickup name for "give", weapon number for the cgame "weapon" command)
# (game/bg_misc.c:bg_itemlist, game/bg_public.h:weapon_t)
WEAPONS = {
    "knife": ("Knife", 1),
    "luger": ("Luger", 2),
    "mp40": ("MP40", 3),
    "mauser": ("Mauser Rifle", 4),
    "fg42": ("FG42 Paratroop Rifle", 5),
    "grenade": ("Grenade", 6),
    "panzerfaust": ("Panzerfaust", 7),
    "venom": ("Venom", 8),
    "flamethrower": ("Flamethrower", 9),
    "tesla": ("Tesla Gun", 10),
    "colt": ("Colt", 11),
    "thompson": ("Thompson", 12),
    "pineapple": ("Pineapple", 14),
    "sniperrifle": ("Sniper Scope", 15),
    "sten": ("Sten", 18),
    "akimbo": ("Dual Colts", 20),
    "dynamite": ("Dynamite Weapon", 22),
}
# multiplayer (RTCW-MP game/bg_public.h:weapon_t, bg_misc.c:bg_itemlist)
WEAPONS_MP = {
    "knife": ("Knife", 1),
    "luger": ("Luger", 2),
    "mp40": ("MP40", 3),
    "mauser": ("Mauser Rifle", 4),
    "grenade": ("Grenade", 6),
    "panzerfaust": ("Panzerfaust", 7),
    "venom": ("Venom", 8),
    "flamethrower": ("Flamethrower", 9),
    "colt": ("Colt", 13),
    "thompson": ("Thompson", 14),
    "pineapple": ("Pineapple", 17),
    "sniperrifle": ("Sniper Scope", 19),
    "sten": ("Sten", 25),
    "dynamite": ("Dynamite Weapon", 32),
}
# team <r|b> <class> <weapon> <pistol> <grenade> (game/g_cmds.c:Cmd_Team_f, SetWolfData)
# The class and the spawn weapon also come from the cgame cvars mp_team / mp_playerType / mp_weapon
# (cg_view.c:CG_GetMPSetupValue, sent with every usercmd; g_client.c:SetWolfUserVars), so both are set.
MP_TEAMS = {"axis": ("r", 0, 3), "allies": ("b", 1, 4)}   # team letter, mp_team, default weapon (MP40 / Thompson)
MP_CLASSES = {"soldier": 0, "medic": 1, "engineer": 2, "lieutenant": 3}
# spawn weapon codes (g_client.c:SetWolfSpawnWeapons): soldiers get any, lieutenants 3-5
MP_SPAWN_WEAPONS = {"mp40": 3, "thompson": 4, "sten": 5, "mauser": 6, "sniperrifle": 6, "panzerfaust": 8,
                    "venom": 9, "flamethrower": 10}
WEAPON_ALIASES = {"k": "knife", "mauserrifle": "mauser", "rifle": "mauser", "panzer": "panzerfaust",
                  "pf": "panzerfaust", "flame": "flamethrower", "ft": "flamethrower", "tommy": "thompson",
                  "sniper": "sniperrifle", "scope": "sniperrifle", "dualcolts": "akimbo",
                  "grenadepineapple": "pineapple", "teslagun": "tesla"}


def parse_args():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--map", help="map to load, e.g. escape1, castle, village1, forest, xlabs, end "
                                 "(--mp: mp_beach, mp_assault, mp_base, mp_castle, mp_depot, mp_destruction, "
                                 "mp_sub, mp_village)")
    p.add_argument("--mp", action="store_true", help="multiplayer: run ./wolfmp, join a team (devmap, a listen server)")
    p.add_argument("--team", choices=sorted(MP_TEAMS), default="axis", help="--mp: team to join (default axis)")
    p.add_argument("--class", dest="pclass", choices=sorted(MP_CLASSES), default="soldier",
                   help="--mp: player class (default soldier)")
    p.add_argument("--demo", help="run a timedemo instead (e.g. four) and report fps")
    p.add_argument("--pos", nargs=3, type=float, metavar=("X", "Y", "Z"), help="player origin")
    p.add_argument("--angles", nargs=3, type=float, metavar=("PITCH", "YAW", "ROLL"), help="view angles")
    p.add_argument("--weapon", help="knife luger mp40 mauser fg42 grenade panzerfaust venom flamethrower tesla "
                                    "colt thompson pineapple sniperrifle sten akimbo dynamite "
                                    "(or the weapon number, or the item name)")
    p.add_argument("--skill", type=int, help="g_gameskill 0-3 (vanilla default 2: 'Bring 'em on')")
    p.add_argument("--no-god", action="store_true", help="don't enable god mode")
    p.add_argument("--no-notarget", action="store_true", help="don't enable notarget")
    p.add_argument("--pause", action="store_true", help="freeze the world before measuring/capturing (cl_paused)")
    p.add_argument("--nohud", action="store_true", help="hide the 2D HUD (cg_draw2D 0)")
    p.add_argument("--fov", type=float, help="cg_fov (default 90)")
    p.add_argument("--save", help="after measuring, write a savegame (savegame <name>: main/save/<name>.svg)")
    p.add_argument("--load", help="load this savegame (loadgame <name>) instead of --map")
    p.add_argument("--maxfps", type=int, help="com_maxfps (vanilla default 85 caps the frame rate)")
    p.add_argument("--settle", type=int, default=150,
                   help="frames to wait after setup (default 150: the weapon switch and its name overlay)")
    p.add_argument("--bench", type=int, default=60, help="frames to measure (default 60)")
    p.add_argument("--width", type=int, default=640)
    p.add_argument("--height", type=int, help="default: width * 3/4")
    p.add_argument("--cmd", action="append", default=[], help="extra console command (repeatable), run after setup")
    p.add_argument("--show", action="store_true", help="show the window (default: hidden); implies --windowed")
    p.add_argument("--windowed", action="store_true",
                   help="render like a window: no overbright lighting (default: like the fullscreen game)")
    p.add_argument("--sound", action="store_true", help="enable sound/music (default: off)")
    p.add_argument("--timeout", type=float, default=90)
    p.add_argument("--out", required=True, help="output path without extension")
    a = p.parse_args()
    if not a.map and not a.demo and not a.load:
        p.error("--map, --load or --demo is required")
    if a.mp and (a.load or a.save):
        p.error("--load/--save are single player only")
    if a.angles and not a.pos:
        p.error("--angles requires --pos")
    return a


def weapon_cmds(name, mp=False):
    if name is None:
        return []
    table = WEAPONS_MP if mp else WEAPONS
    key = name.lower().replace(" ", "").replace("-", "")
    if key.isdigit():
        n = int(key)
        key = next((k for k, v in table.items() if v[1] == n), key)
    key = WEAPON_ALIASES.get(key, key)
    if key not in table:
        key = next((k for k, v in table.items() if v[0].lower().replace(" ", "") == key), key)
    if key not in table:
        sys.exit(f"unknown weapon {name!r}; choose from {', '.join(table)}")
    item, num = table[key]
    return [f"give {item}", "give ammo", f"weapon {num}"]


def write_cfg(name, lines):
    with open(os.path.join(AGENT_DIR, name), "w") as f:
        f.write("\n".join(lines) + "\n")


def run(args):
    engine = ENGINE_MP if args.mp else ENGINE_SP
    module = f"qagame.mp.{MODULE_SUFFIX}.so" if args.mp else f"qagame{MODULE_SUFFIX}.so"
    if not os.path.exists(engine) or not os.path.exists(os.path.join(ROOT, "main", module)):
        subprocess.run(["make", "-s", "-C", ROOT, "mp" if args.mp else "sp"], check=True)
    pak = "mp_pak0.pk3" if args.mp else "pak0.pk3"
    if not os.path.exists(os.path.join(ROOT, "main", pak)):
        sys.exit(f"main/{pak} missing: run 'make data'")
    os.makedirs(AGENT_DIR, exist_ok=True)
    out = os.path.abspath(args.out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    png, js, log = out + ".png", out + ".json", out + ".log"
    for f in (png, js):
        if os.path.exists(f):
            os.remove(f)
    tag = f"{os.getpid()}"
    height = args.height or args.width * 3 // 4

    # +safe: don't exec your wolfconfig.cfg (vanilla defaults); fs_homepath: the engine saves
    # archived cvars every frame, so point it at a scratch dir instead of main/wolfconfig.cfg.
    # com_introplayed 1: the startup intro cinematic (common.c:Com_Init) would take over the
    # client and the +devmap connection never completes. agent_pregame 1: click through the
    # single player "click to begin" screen.
    home = os.path.join(AGENT_DIR, "home")
    os.makedirs(home, exist_ok=True)
    cmdline = [engine, "+safe", "+set", "fs_homepath", home, "+set", "ttycon", "0", "+set", "com_introplayed", "1", "+set", "agent_pregame", "1",
               "+set", "r_fullscreen", "0" if (args.windowed or args.show) else "1",
               "+set", "r_mode", "-1", "+set", "r_customwidth", str(args.width),
               "+set", "r_customheight", str(height), "+set", "r_swapInterval", "0",
               "+set", "con_notifytime", "0"]
    if args.maxfps:
        cmdline += ["+set", "com_maxfps", str(args.maxfps)]
    if not args.show:
        cmdline += ["+set", "vid_hidden", "1"]
    if not args.sound:
        cmdline += ["+set", "s_initsound", "0"]

    if args.demo:
        # timedemo: the engine prints "N frames, S seconds: F fps"; capture a frame on the way
        write_cfg(f"d{tag}.cfg", [f"agent_capture {png}"])
        cmdline += ["+set", "timedemo", "1", "+demo", args.demo,
                    "+agent_sleep", "200", "exec", f"agent/d{tag}.cfg"]
    else:
        setup = []
        if not args.no_god:
            setup.append("god")
        if not args.no_notarget:
            setup.append("notarget")
        mp_weapon = None
        if args.mp and args.weapon:
            key = WEAPON_ALIASES.get(args.weapon.lower(), args.weapon.lower())
            mp_weapon = MP_SPAWN_WEAPONS.get(key)
        if mp_weapon is None:
            setup += weapon_cmds(args.weapon, args.mp)
        if args.fov:
            setup.append(f"cg_fov {args.fov}")
        if args.nohud:
            setup.append("cg_draw2D 0")
        setpos = ""
        if args.pos:
            ang = " ".join(str(v) for v in args.angles) if args.angles else ""
            setpos = f"setpos {' '.join(str(v) for v in args.pos)} {ang}".strip()
        if setpos:
            setup.append(setpos)
        setup += args.cmd
        setup.append(f"agent_sleep {args.settle} exec agent/b{tag}.cfg")
        write_cfg(f"a{tag}.cfg", setup)

        # re-apply the position right before freezing, so falling/sliding doesn't move it;
        # let the new position reach the client (a few frames) before pausing
        p2 = []
        if setpos:
            p2.append(setpos)
        if args.pause:
            p2.append(f"agent_sleep 3 exec agent/p{tag}.cfg")
            write_cfg(f"p{tag}.cfg", ["agent_pause 1", f"agent_sleep 5 exec agent/c{tag}.cfg"])
        else:
            p2.append(f"agent_sleep 5 exec agent/c{tag}.cfg")
        write_cfg(f"b{tag}.cfg", p2)

        write_cfg(f"c{tag}.cfg", [
            f"agent_bench {args.bench} {js}",
            f"agent_sleep {args.bench + 2} exec agent/e{tag}.cfg",
        ])
        end = [f"agent_capture {png}"]
        if args.save:
            end += [f"savegame {args.save}", "agent_sleep 10 agent_quit"]
        else:
            end += ["agent_sleep 3 agent_quit"]
        write_cfg(f"e{tag}.cfg", end)

        if args.skill is not None:
            cmdline += ["+set", "g_gameskill", str(args.skill)]
        if args.mp:
            # join a team from the limbo menu (agent_team, src/sdl/agent.c), spawn after 1 s
            # instead of the 30 s reinforcement wave, no warmup
            letter, mp_team, weapon = MP_TEAMS[args.team]
            weapon = mp_weapon or weapon
            pclass = MP_CLASSES[args.pclass]
            cmdline += ["+set", "agent_team", f"{letter} {pclass} {weapon} 0 0",
                        "+set", "mp_team", str(mp_team), "+set", "mp_playerType", str(pclass),
                        "+set", "mp_weapon", str(weapon),
                        "+set", "g_redlimbotime", "1000", "+set", "g_bluelimbotime", "1000",
                        "+set", "g_warmup", "0", "+devmap", args.map]
        elif args.load:
            # loadgame reads the map name from the savegame and runs "spdevmap save/<name>.svg"
            # (with sv_cheats 1). It appends that command without a newline
            # (server/sv_ccmds.c:SV_LoadGame_f), so run it from a frame where nothing follows it
            # in the command buffer.
            cmdline += ["+set", "sv_cheats", "1", "+agent_sleep", "5", "loadgame", args.load]
        else:
            # spdevmap: a single player game (g_gametype GT_SINGLE_PLAYER: AI, saves, objectives;
            # plain devmap starts a deathmatch type game) with cheats (god, give, noclip) allowed
            cmdline += ["+spdevmap", args.map]
        cmdline += ["+agent_when_ready", "exec", f"agent/a{tag}.cfg"]

    start = time.time()
    demo_re = re.compile(r"(\d+) frames, ([\d.]+) seconds: ([\d.]+) fps")
    demo_result = None
    lines = []

    def reader(stream):
        for line in stream:
            lines.append(line)

    env = os.environ.copy()
    if sys.platform.startswith("linux") and not (env.get("DISPLAY") or env.get("WAYLAND_DISPLAY")):
        sys.exit("no display for OpenGL: run under xvfb-run -a")
    if sys.platform.startswith("linux") and not args.sound:
        env.setdefault("SDL_AUDIODRIVER", "dummy")       # no ALSA errors on machines without sound

    with open(log, "w") as logf:
        proc = subprocess.Popen(cmdline, cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL, text=True, errors="replace")
        t = threading.Thread(target=reader, args=(proc.stdout,), daemon=True)
        t.start()
        try:
            while proc.poll() is None:
                if args.demo:
                    m = demo_re.search("".join(lines[-5:]))
                    if m:
                        demo_result = {"frames": int(m.group(1)), "seconds": float(m.group(2)),
                                       "fps": float(m.group(3))}
                        time.sleep(0.5)     # let a pending capture finish
                        break
                # the engine drops to the console/menu on these and would just sit there
                fatal = next((l.strip() for l in lines[-30:]
                              if l.startswith(("Can't find map", "ERROR:", "Sys_Error:", "********************")) or
                              "couldn't open" in l or "Protocol" in l and "not supported" in l), None)
                if fatal:
                    print(f"engine error: {fatal}; see {log}", file=sys.stderr)
                    break
                if time.time() - start > args.timeout:
                    print(f"timeout after {args.timeout}s; see {log}", file=sys.stderr)
                    break
                time.sleep(0.05)
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.wait()
            t.join(timeout=2)
            logf.write("".join(lines))

    for f in os.listdir(AGENT_DIR):
        if tag in f:
            os.remove(os.path.join(AGENT_DIR, f))

    if args.demo:
        if demo_result is None:
            return 1
        result = {"timedemo": dict(demo=args.demo, **demo_result),
                  "screenshot": png if os.path.exists(png) else None, "log": log}
        with open(js, "w") as f:
            json.dump(result, f, indent=2)
        print(json.dumps(result, indent=2))
        return 0

    if not os.path.exists(js):
        print(f"no stats written; see {log}", file=sys.stderr)
        return 1
    with open(js) as f:
        result = json.load(f)
    result["screenshot"] = png if os.path.exists(png) else None
    result["log"] = log
    with open(js, "w") as f:
        json.dump(result, f, indent=2)
    print(json.dumps(result, indent=2))
    return 0 if result["screenshot"] else 1


if __name__ == "__main__":
    sys.exit(run(parse_args()))
