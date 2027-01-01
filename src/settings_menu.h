#ifndef SETTINGS_MENU_H
#define SETTINGS_MENU_H

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "input.h"

/* The settings screen, from the start menu and either pause menu: how the
   window is (display.h) and its resolution, and the controls (controls_menu.h,
   opened from here). Each change takes at once and is kept. */
void settings_menu_open(void);
int  settings_menu_is_open(void);
// Takes the frame's input. Returns 0 once it has been closed.
int  settings_menu_update(const InputState* input);
void settings_menu_draw(SDL_Renderer* renderer, TTF_Font* font);

#endif // SETTINGS_MENU_H
