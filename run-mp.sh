#!/bin/sh
# Launch Return to Castle Wolfenstein multiplayer (id Software GPL source, SDL2 port for macOS and
# Linux). Extra args go to the engine, e.g.  ./run-mp.sh +set r_fullscreen 0   or   ./run-mp.sh +devmap mp_beach
cd "$(dirname "$0")" || exit 1
[ -x ./wolfmp ] || make mp || exit 1
exec ./wolfmp "$@"
