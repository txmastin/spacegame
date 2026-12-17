#ifndef DEBUG_VIEW_H
#define DEBUG_VIEW_H

#include <SDL2/SDL.h>
#include <SDL_ttf.h>
#include "input.h"

/* DEBUG: F3 in a station shows what the world is doing behind the scenes:
   where every artifact is and has been, every rumor and how far it got, and
   the balance of faction influence. Left/right changes page, up/down scrolls,
   confirm skips ahead one day. None of this is meant for players. */

int  debug_view_open(void);
void debug_view_toggle(void);
void debug_view_update(const InputState* input);
void debug_view_draw(SDL_Renderer* renderer, TTF_Font* font);

#endif // DEBUG_VIEW_H
