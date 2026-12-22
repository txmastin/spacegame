#ifndef JOURNAL_VIEW_H
#define JOURNAL_VIEW_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"

// The journal screen, from the pause menu (journal.h keeps what is in it).
void journal_open(void);
int  journal_update(const InputState* input); // 0 once it is closed
void journal_draw(SDL_Renderer* r, TTF_Font* font);

#endif
