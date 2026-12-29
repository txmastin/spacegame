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
                artifact network influence credits foe skills gear combat job psionics technique food loot session
WORLD_OBJECTS = $(patsubst %, $(OBJ_DIR)/%.o, $(WORLD_MODULES))

sim: tools/sim.c $(WORLD_OBJECTS)
	$(CC) -Wall -Wextra -std=c99 tools/sim.c $(WORLD_OBJECTS) -o $@ -lm

.PHONY: clean

clean:
	rm -rf $(OBJ_DIR) $(TARGET) sim

-include $(DEPS)

