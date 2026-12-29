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
SpaceAction update_space_mode(PlayerShip* player, const InputState* input);
// The frame as update_space_mode left it. Can be drawn more than once a frame.
void draw_space_mode(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font);
int space_mode_is_paused(void);
// A hostile ship is close, or was a moment ago: there's a fight on (for the music).
int space_mode_in_combat(void);
// The scene with your ship gone, while it finishes blowing up.
void space_mode_draw_wreck(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font);

// Shows "Recovered: <name>" for a few seconds. -1 does nothing.
void space_mode_artifact_recovered(int artifact);


/* Split screen (field.h): everything out there besides each ship, updated
   once a frame after every ship's update_space_mode, for every ship still
   flying; `who` is each one's player. The field stays while anyone flies:
   drop it once the last ship is in, and the next launch makes a new one. */
void space_mode_update_field(PlayerShip* const ships[], const int who[], int n);
void space_mode_drop_field(void);
int  space_mode_field_live(void);

/* Split screen: a passenger aboard the other player's ship -- their own
   pause menu, and drawn over the pilot's view (pilot: whose ship). */
SpaceAction update_space_passenger(const InputState* input);
void draw_space_passenger(SDL_Renderer* renderer, TTF_Font* font, int pilot);
// Player 1 asked, from the flight pause menu, for a second player to come
// aboard from a save slot (-1: no).
int  space_take_join_request(void);

/* Versus: no pirates or police, and players' shots hit each other.
   versus_place puts a ship at (x, y), still, nose along `angle`. */
void space_mode_set_versus(int on);
void space_mode_versus_place(PlayerShip* player, float x, float y, float angle);
void space_mode_clear_shots(void);
