#pragma once
#include <SDL2/SDL.h>
#include <SDL_ttf.h>
#include "entity.h"
#include "input.h"

// What the space mode is asking the main loop to do after a frame.
typedef enum {
    SPACE_ACTION_NONE,
    SPACE_ACTION_REDOCK,   // fly home and hand in finished contracts
    SPACE_ACTION_EXIT,     // quit the game
    SPACE_ACTION_LAND      // down onto a hollow asteroid (cave.h)
} SpaceAction;

void init_space_mode(PlayerShip* player);
void start_space_mode(void);
SpaceAction update_space_mode(PlayerShip* player, SDL_Renderer* renderer,
                              const InputState* input, TTF_Font* font);
int space_mode_is_paused(void);
// The scene with your ship gone, while it finishes blowing up.
void space_mode_draw_wreck(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font);

// Shows "Recovered: <name>" for a few seconds. -1 does nothing.
void space_mode_artifact_recovered(int artifact);

