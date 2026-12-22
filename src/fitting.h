#ifndef FITTING_H
#define FITTING_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"

/* The fitting view: the hull you fly drawn to fill the screen as a lit
   outline (outline_view.h), with a box inside it for every slot near where
   the slot sits: the Power System in the middle, thrusters at the stern.
   Choosing a box fits a spare part, takes one off, or switches one on or off
   within the power budget. */

void fitting_open(void);

// One frame of input. Returns 0 once the player has backed out. `changed`
// is set when the loadout changed, so the caller can save.
int  fitting_update(const InputState* input, int* changed);

void fitting_draw(SDL_Renderer* r, TTF_Font* font);

// Something to tell the player, once; NULL when there is nothing.
const char* fitting_message(void);

#endif // FITTING_H
