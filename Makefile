CC = gcc
# -MMD -MP emit .d files so objects rebuild when a header they include changes.
CFLAGS = -O2 -Wall -Wextra -std=c99 -MMD -MP `sdl2-config --cflags`
LDFLAGS = `sdl2-config --libs` -lSDL2_ttf -lSDL2_image -lSDL2_mixer -lm
SRC_DIR = src
OBJ_DIR = obj

SOURCES := $(wildcard $(SRC_DIR)/*.c)
OBJECTS := $(patsubst $(SRC_DIR)/%.c, $(OBJ_DIR)/%.o, $(SOURCES))
DEPS    := $(OBJECTS:.o=.d)
TARGET = game

$(TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) -o $@ $(LDFLAGS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# The world with no window: `make sim`, then ./sim [days] [seed] [-v]. Only the
# graphics-free modules are linked, so the build fails if SDL creeps into them.
WORLD_MODULES = geo faction decor station_map people walker clock world daily rumor journal story mail broker \
                artifact network influence credits foe skills gear combat job psionics technique food loot session deep scrap
WORLD_OBJECTS = $(patsubst %, $(OBJ_DIR)/%.o, $(WORLD_MODULES))

sim: tools/sim.c $(WORLD_OBJECTS)
	$(CC) -Wall -Wextra -std=c99 tools/sim.c $(WORLD_OBJECTS) -o $@ -lm

# Windows, cross-built with llvm-mingw: `make windows` gives build/win64/game.exe
# with the DLLs it needs; `make windows-dist` adds the assets beside it, ready
# to zip. WIN_TOOLCHAIN and WIN_PREFIX (SDL's MinGW packages, merged) can be
# set elsewhere.
WIN_TOOLCHAIN ?= $(HOME)/.local/opt/llvm-mingw
WIN_PREFIX    ?= $(HOME)/.local/opt/win64
WIN_CC        = $(WIN_TOOLCHAIN)/bin/x86_64-w64-mingw32-clang
WIN_PKG       = PKG_CONFIG_LIBDIR=$(WIN_PREFIX)/lib/pkgconfig pkg-config --define-prefix
WIN_LIBS      = sdl2 SDL2_ttf SDL2_image SDL2_mixer
WIN_OBJ_DIR   = obj-win
WIN_OUT       = build/win64
WIN_OBJECTS   = $(patsubst $(SRC_DIR)/%.c, $(WIN_OBJ_DIR)/%.o, $(SOURCES))
WIN_CFLAGS    = -O2 -Wall -Wextra -Wno-missing-field-initializers -std=c99 -MMD -MP $(shell $(WIN_PKG) --cflags $(WIN_LIBS) 2>/dev/null)
WIN_LDFLAGS   = $(shell $(WIN_PKG) --libs $(WIN_LIBS) 2>/dev/null) -lws2_32 -lm -static-libgcc
WIN_DLLS      = $(wildcard $(WIN_PREFIX)/bin/*.dll)

windows: $(WIN_OUT)/game.exe

$(WIN_OUT)/game.exe: $(WIN_OBJECTS)
	@mkdir -p $(WIN_OUT)
	$(WIN_CC) $(WIN_OBJECTS) -o $@ $(WIN_LDFLAGS)
	cp -u $(WIN_DLLS) $(WIN_OUT)/

$(WIN_OBJ_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(WIN_OBJ_DIR)
	$(WIN_CC) $(WIN_CFLAGS) -c $< -o $@

windows-dist: windows
	rsync -a --delete assets/ $(WIN_OUT)/assets/

.PHONY: clean windows windows-dist

clean:
	rm -rf $(OBJ_DIR) $(TARGET) sim $(WIN_OBJ_DIR) $(WIN_OUT)

-include $(DEPS)
-include $(WIN_OBJECTS:.o=.d)

