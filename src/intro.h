#ifndef INTRO_H
#define INTRO_H

#include <SDL2/SDL.h>
#include <SDL_ttf.h>
#include "input.h"

/* A brand new character's welcome: a few lines, each fading in out of the
   black and back to it, over the start menu's song. Confirm moves on to the
   next line; Esc (or Start) skips the rest. main.c starts the game after. */
void intro_start(void);
int  intro_active(void);
// 1 while it runs; 0 the frame it is over.
int  intro_update(const InputState* input);
void intro_draw(SDL_Renderer* r, TTF_Font* font);

#endif
