#ifndef INVENTORY_H
#define INVENTORY_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"

/* The inventory: everything you have on you, a line each, by kind: what you
   fight with and wear (pick one to take it up or put it on), food, the odd
   artifact, and what you're carrying for someone else. */

void inventory_open(void);
// Where you stand (tiles), for what you drop.
void inventory_set_feet(float x, float y);
// 0 once it is closed. `changed`: gear was put on or taken off (save).
// `look`: the equipment outline was asked for.
int  inventory_update(const InputState* input, int* changed, int* look);
void inventory_draw(SDL_Renderer* r, TTF_Font* font);
const char* inventory_message(void);   // once, then NULL
// A camp kit used: 1 once, for the station to bed you down where you stand.
int  inventory_take_camp(void);

#endif
