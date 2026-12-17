#ifndef STATION_MODE_H
#define STATION_MODE_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"

void update_station_mode(const InputState* input);
void draw_station_mode(SDL_Renderer* renderer, TTF_Font* font);

// Non-zero while a terminal screen is open.
int station_board_is_open(void);

// Returns 1 once after the player uses the hangar to launch, then clears.
int station_take_launch_request(void);

// Returns the station to how it looks on arrival: the mission board highlighted
// but not opened. Called whenever the player docks or loses a ship.
void station_mode_reset(void);

// Which destination is selected, and how many there are.
int station_current_tab(void);
int station_tab_count(void);
const char* station_tab_name(int index);

#endif
