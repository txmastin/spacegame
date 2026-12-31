#ifndef ABILITIES_MENU_H
#define ABILITIES_MENU_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"

/* What you can do rather than what you carry: your special attacks and
   psionics, from the pause menu. Enter makes one the one ready (Q / L2,
   R / R1); a number key, or LB's dial, puts it in that quick slot. The ten
   quick slots run along the foot of it. */

void abilities_menu_open(void);
// 0 once closed. `changed`: something was made ready or slotted (save).
int  abilities_menu_update(const InputState* input, int* changed);
void abilities_menu_draw(SDL_Renderer* r, TTF_Font* font);
const char* abilities_menu_message(void);   // once, then NULL

/* The quick-slot dial, LB held with the right stick tilted: the ten round a
   ring in the middle of the view, `pick` lit. */
void abilities_draw_dial(SDL_Renderer* r, int pick);
// Centred on (cx, cy): on the player, where one view shows two (kept on screen).
void abilities_draw_dial_at(SDL_Renderer* r, int pick, int cx, int cy);

#endif
