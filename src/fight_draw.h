#ifndef FIGHT_DRAW_H
#define FIGHT_DRAW_H

#include "icons.h"
#include <SDL.h>
#include <SDL_ttf.h>

/* Drawing a fight over the station: the grid that appears in place, where you
   could move or strike, everyone's health and turn timer, and the shots and
   numbers flying about. Draw after station_draw_world. */

typedef enum {
    FIGHT_VIEW_WATCH,    // not your turn
    FIGHT_VIEW_MENU,     // your turn, choosing what to do
    FIGHT_VIEW_ACTION,   // choosing attack, special or psionics
    FIGHT_VIEW_MOVE,     // choosing a tile
    FIGHT_VIEW_ATTACK,   // choosing a target
    FIGHT_VIEW_PSI,      // choosing an ability
    FIGHT_VIEW_CAST,     // choosing who to use it on
    FIGHT_VIEW_SPECIAL,  // choosing a special attack
    FIGHT_VIEW_TECH,     // choosing who to use it on
    FIGHT_VIEW_ITEMS     // choosing something to eat or drink
} FightView;

// Which ability FIGHT_VIEW_PSI and FIGHT_VIEW_CAST are showing the range of.
void fight_draw_set_ability(int ability);
// And which special attack FIGHT_VIEW_SPECIAL and FIGHT_VIEW_TECH show.
void fight_draw_set_technique(int tech);

void fight_draw_overlay(SDL_Renderer* r, TTF_Font* font, FightView view,
                        int cursor_x, int cursor_y, int target);

// The row of orders along the bottom. `enabled` greys out what cannot be done;
// `icons` (may be NULL) puts a picture before each label.
void fight_draw_menu(SDL_Renderer* r, TTF_Font* font, const char* const labels[],
                     const Icon icons[], const int enabled[], int count, int selected,
                     const char* status);

// The same orders as a grid, `columns` across, every button one size, read
// left to right and top to bottom.
void fight_draw_grid(SDL_Renderer* r, TTF_Font* font, const char* const labels[],
                     const Icon icons[], const int enabled[], int count, int columns,
                     int selected, const char* status);

#endif // FIGHT_DRAW_H
