#ifndef OUTFIT_H
#define OUTFIT_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"

/* The outfit view: you, drawn to fill the screen as a lit outline, with a box
   inside it for each thing you wield or wear (weapon, armor, two pieces of
   jewelry). Choosing a box swaps what is there for something else you own.
   What you carry that is not for wearing is listed beside you. */

void outfit_open(void);

// One frame of input. Returns 0 once the player has backed out. `changed`
// is set when what you wear changed, so the caller can save.
int  outfit_update(const InputState* input, int* changed);

void outfit_draw(SDL_Renderer* r, TTF_Font* font);

// Something to tell the player, once; NULL when there is nothing.
const char* outfit_message(void);

#endif // OUTFIT_H
