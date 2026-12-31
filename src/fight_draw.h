#ifndef FIGHT_DRAW_H
#define FIGHT_DRAW_H

#include "icons.h"
#include <SDL.h>
#include <SDL_ttf.h>

/* Drawing a fight over the station: the grid that appears in place, where you
   could move or strike, everyone's health and turn timer, and the shots and
   numbers flying about. Draw after station_draw_world. */

typedef enum {
    FIGHT_VIEW_PLAY,     // fighting: walking, striking
    FIGHT_VIEW_ITEMS     // choosing something to eat or drink (time stands still)
} FightView;

void fight_draw_overlay(SDL_Renderer* r, TTF_Font* font, FightView view);

/* Where whoever stands at tile (x, y) aims, at `angle`: a sight out along
   the line. `weapon` is for later (it draws the same for all). */
void fight_draw_aim(SDL_Renderer* r, int weapon, int x, int y, float angle);

/* Along the bottom, in a fight or out of one: health, fatigue and psi, and
   what each button does (`keys`, already worded). */
void fight_draw_hud(SDL_Renderer* r, TTF_Font* font, int health, int health_max,
                    int fatigue, int fatigue_max, int psi, int psi_max, const char* keys);

/* Out of a fight: a blow at nothing from whoever stands at tile (x, y)
   aimed at `angle`, or a spell from there to (tx, ty) (the same tile for one
   on yourself). Played once. */
// Sets off the art for whatever has happened in the fight since last time (the overlay does it too).
void fight_draw_play_new(void);
// Where you are walking about (tiles) and the way you face, each frame: your own effects out of a fight go with you.
void fight_draw_you_at(float x, float y, float aim);
// A spell coming together in your hands, walking about (station_mode.c lets it go after COMBAT_CAST_SECONDS).
void fight_draw_free_charge(int ability, float x, float y);
// A special attack walking about, at no one: its own look, the way you face (`with`: the right weapon).
void fight_draw_free_tech(int tech, int weapon, int with, float x, float y, float a);
/* What the fallen left on the floor: a glint held on each (both views), once
   a frame; and in top-down, the thing's icon lying there. */
void fight_draw_drops(void);
void fight_draw_drop_icons(SDL_Renderer* r);
// Blink, walking about: from (x, y) to (tx, ty).
void fight_draw_free_blink(float x, float y, float tx, float ty);
void fight_draw_free_swing(int weapon, float x, float y, float angle);
void fight_draw_free_cast(int ability, float x, float y, float tx, float ty);

// The same orders as a grid, `columns` across, every button one size, read
// left to right and top to bottom.
void fight_draw_grid(SDL_Renderer* r, TTF_Font* font, const char* const labels[],
                     const Icon icons[], const int enabled[], int count, int columns,
                     int selected, const char* status);

// Just the line of words, where the orders would sit above.
void fight_draw_status(SDL_Renderer* r, TTF_Font* font, const char* status);

#endif // FIGHT_DRAW_H
