# Return to Castle Wolfenstein (id Software GPL release, single player) -- SDL2 build for macOS
# and Linux, kept as a vanilla reference.
#   make              build ./wolfsp and main/{qagame,cgame,ui}<arch>.so (the game modules)
#   make data         copy the game data from your own RTCW install or CD image (GAMEDIR) into main/
#   make run          build (if needed) and start the game
#   make clean        remove build output
# Pass engine arguments with ARGS, e.g.  make run ARGS="+set r_fullscreen 0 +devmap escape1"
# Game data is copyrighted and is never part of this repository.

SRC      := RTCW-SP
MAKE_SP   = $(MAKE) -s -C $(SRC) -f Makefile.sdl INSTALLDIR=$(CURDIR)
GAMEDIR  ?= $(HOME)/Games/rtcw
PYTHON   ?= python3.12
ARGS     ?=

all:
	$(MAKE_SP) install

data:
	$(PYTHON) -I tools/extract_data.py "$(GAMEDIR)" --dest main

run: all
	@[ -f main/pak0.pk3 ] || { echo "main/pak0.pk3 missing: run 'make data' (GAMEDIR=/path/to/rtcw or the .iso)"; exit 1; }
	./wolfsp $(ARGS)

clean:
	$(MAKE_SP) clean
	rm -f wolfsp main/qagame*.so main/cgame*.so main/ui*.so

.PHONY: all data run clean
