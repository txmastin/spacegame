#ifndef BARTER_H
#define BARTER_H

#include <SDL.h>
#include <SDL_ttf.h>

#include "input.h"
#include "geo.h"

/* Trading at a counter, the outfitter's or the armory's. What you could sell
   them is on the left, what they sell on the right, both alike. Picking a
   thing moves it across, and picking it again moves it back; the total
   says who pays whom as it changes, and nothing changes hands until the
   deal is confirmed. Leaving without confirming leaves everything as it was. */

typedef enum {
    BARTER_NONE,
    BARTER_CLOSE,   // walked away
    BARTER_DEAL,    // a deal went through: save
    BARTER_FIT,     // open the fitting view, then come back here
    BARTER_STORY,   // the story's thing on the shelf: talk to its keeper
    BARTER_DEAL_CLOSE   // a deal went through on the way out: save, and away
} BarterAct;

void      barter_open(StationDest dest, int building);
void      barter_refresh(void);   // after the fitting view, say: the spares may differ
BarterAct barter_update(const InputState* input);
void      barter_draw(SDL_Renderer* r, TTF_Font* font, const char* title);
const char* barter_message(void);   // once, then NULL

#endif // BARTER_H
