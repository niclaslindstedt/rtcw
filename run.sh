#!/bin/sh
# Launch Return to Castle Wolfenstein (id Software GPL source, SDL2 port for macOS and Linux).
# Extra args go to the engine, e.g.  ./run.sh +set r_fullscreen 0   or   ./run.sh +devmap escape1
cd "$(dirname "$0")" || exit 1
[ -x ./wolfsp ] || make || exit 1
exec ./wolfsp "$@"
