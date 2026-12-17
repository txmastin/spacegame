#ifndef FIGHT_DRAW_H
#define FIGHT_DRAW_H

#include <SDL.h>
#include <SDL_ttf.h>

/* Drawing a fight over the station: the grid that appears in place, where you
   could move or strike, everyone's health and turn timer, and the shots and
   numbers flying about. Draw after station_draw_world. */

typedef enum {
    FIGHT_VIEW_WATCH,    // not your turn
    FIGHT_VIEW_MENU,     // your turn, choosing what to do
    FIGHT_VIEW_MOVE,     // choosing a tile
    FIGHT_VIEW_ATTACK    // choosing a target
} FightView;

void fight_draw_overlay(SDL_Renderer* r, TTF_Font* font, FightView view,
                        int cursor_x, int cursor_y, int target);

// The row of orders along the bottom. `enabled` greys out what cannot be done.
void fight_draw_menu(SDL_Renderer* r, TTF_Font* font, const char* const labels[],
                     const int enabled[], int count, int selected, const char* status);

#endif // FIGHT_DRAW_H
