#ifndef LOOT_H
#define LOOT_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "gear.h"
#include "input.h"

/* What the fallen leave behind. As a fight goes, everyone you put down adds
   what they had to a pile: a person their weapon and armor, now and then;
   a machine its parts, as salvage. Win, and the pile is yours to go through:
   take what you want (watching the weight), leave the rest. Lose or run, and
   it stays where it fell. No graphics but the screen. */

#define LOOT_MAX 24

void loot_clear(void);
// The foe (foe.h index) went down: roll what it drops onto the pile.
void loot_from_foe(int foe);
int  loot_count(void);
const BagItem* loot_item(int i);   // NULL past the end
int  loot_take(int i);             // into the bag; 0 if it had no room for a new kind

// The pile, as a screen. loot_update returns 0 once you are done with it.
void loot_open(void);
int  loot_update(const InputState* input);
void loot_draw(SDL_Renderer* r, TTF_Font* font);
const char* loot_message(void);   // once, then NULL

#endif // LOOT_H
