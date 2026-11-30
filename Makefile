# Return to Castle Wolfenstein (id Software GPL releases, single player and multiplayer) -- SDL2
# build for macOS and Linux, kept as a vanilla reference.
#   make              build ./wolfsp, ./wolfmp and their game modules in main/
#   make sp / make mp build only one of them (mp includes the dedicated server ./wolfded)
#   make data         copy the game data from your own RTCW install or CD image (GAMEDIR) into main/
#   make run          build (if needed) and start the single player game
#   make run-mp       build (if needed) and start multiplayer
#   make run-ded      build (if needed) and start a dedicated server (ARGS="+map mp_beach" by default)
#   make clean        remove build output
# Pass engine arguments with ARGS, e.g.  make run ARGS="+set r_fullscreen 0 +devmap escape1"
# Game data is copyrighted and is never part of this repository.

MAKE_SP   = $(MAKE) -s -C RTCW-SP -f Makefile.sdl INSTALLDIR=$(CURDIR)
MAKE_MP   = $(MAKE) -s -C RTCW-MP -f Makefile.sdl INSTALLDIR=$(CURDIR)
GAMEDIR  ?= $(HOME)/Games/rtcw
PYTHON   ?= python3.12
ARGS     ?=

all: sp mp

sp:
	$(MAKE_SP) install

mp:
	$(MAKE_MP) install

data:
	$(PYTHON) -I tools/extract_data.py "$(GAMEDIR)" --dest main

run: sp
	@[ -f main/pak0.pk3 ] || { echo "main/pak0.pk3 missing: run 'make data' (GAMEDIR=/path/to/rtcw or the .iso)"; exit 1; }
	./wolfsp $(ARGS)

run-mp: mp
	@[ -f main/mp_pak0.pk3 ] || { echo "main/mp_pak0.pk3 missing: run 'make data' (GAMEDIR=/path/to/rtcw or the .iso)"; exit 1; }
	./wolfmp $(ARGS)

DED_ARGS ?= +map mp_beach
run-ded: mp
	@[ -f main/mp_pak0.pk3 ] || { echo "main/mp_pak0.pk3 missing: run 'make data' (GAMEDIR=/path/to/rtcw or the .iso)"; exit 1; }
	./wolfded $(if $(ARGS),$(ARGS),$(DED_ARGS))

clean:
	$(MAKE_SP) clean
	$(MAKE_MP) clean
	rm -f wolfsp wolfmp wolfded main/qagame*.so main/cgame*.so main/ui*.so

.PHONY: all sp mp data run run-mp run-ded clean
