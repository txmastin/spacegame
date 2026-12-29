#ifndef STATION_MODE_H
#define STATION_MODE_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"

void update_station_mode(const InputState* input);
void draw_station_mode(SDL_Renderer* renderer, TTF_Font* font);

// Non-zero while a counter screen is open over the room.
int station_board_is_open(void);

// Returns 1 once after the player uses the hangar to launch, then clears.
int station_take_launch_request(void);

// Returns 1 once after the player picks Exit Game from the pause menu.
int station_take_quit_request(void);

// Non-zero while the pause menu is up; the clock stops.
int station_mode_is_paused(void);

// Returns the station to how it looks on arrival: you stand in the hangar with
// nothing open. Called at startup and whenever the player docks or loses a ship.
void station_mode_reset(void);

// Like station_mode_reset, but puts the player where the loaded world record
// says they were standing.
void station_mode_restore(void);

// Puts the player inside the cave cave_enter() has just made.
void station_mode_enter_cave(void);

// DEV: opens screen number `i` of a tour of them all, for test programs.
// Returns 0 past the last; `label` names it.
int station_mode_dev_tour(int i, char* label, int label_size);

#endif
