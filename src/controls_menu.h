#ifndef CONTROLS_MENU_H
#define CONTROLS_MENU_H

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "input.h"

/* The flight controls screen, from either pause menu: every flight action
   with its keyboard-and-mouse and controller bindings. Pick one and press
   what should do it; Backspace or X clears one. Saved as it changes. */
void controls_menu_open(void);
int  controls_menu_is_open(void);
// Takes the frame's input. Returns 0 once it has been closed.
int  controls_menu_update(const InputState* input);
void controls_menu_draw(SDL_Renderer* renderer, TTF_Font* font);

#endif // CONTROLS_MENU_H
