#ifndef DECORATE_MODE_H
#define DECORATE_MODE_H

#include <SDL.h>
#include <SDL_ttf.h>

/* DEVELOPMENT TOOL, not part of the game: it edits the one shared world, not
   a save. (Players arrange a home they own with its catalog: home_deco.c.)

   Decorate mode: F2 in a station. The game stops and the mouse arranges the
   station's decor: pick pieces up, drag them about, turn them, take them
   away, add new ones from the catalogue. Ctrl+S writes the station's layout
   to assets/layouts/, which every game, new or loaded, builds the station
   from; saves hold nothing of the map. */

// Feed it every SDL event while in a station.
void decorate_mode_handle_event(const SDL_Event* e);

// F2 was pressed: the station mode opens or closes it when it may.
int  decorate_mode_take_toggle(void);

void decorate_mode_open(void);
void decorate_mode_close(void);
int  decorate_mode_is_open(void);

void decorate_mode_update(void);
void decorate_mode_draw(SDL_Renderer* r, TTF_Font* font);   // over the world

#endif // DECORATE_MODE_H
