#ifndef FP_VIEW_H
#define FP_VIEW_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "walker.h"
#include "appearance.h"

/* The underways seen in first person: walls, deck and ceiling cast ray by
   ray into a coarse picture, in the floor's own tile art (baked from the
   top-down pieces once a floor is made), with everyone and everything
   standing on it drawn as sprites turned to the eye -- each showing the
   side of itself it has toward you. Positions are the deck's: in tiles,
   a walker's (x, y) standing in the middle of tile x, y. */

#define FP_FOV 1.40f   // radians across the view

/* The view from (x, y), looking along `yaw` (radians, 0 along +x, positive
   turning toward +y), and `pitch` radians up (down below 0), all the way
   to straight up or down: the view tilts, the aim stays level. `others`:
   the other players about this floor. */
#define FP_PITCH_MAX 1.55f
void fp_view_draw(SDL_Renderer* r, float x, float y, float yaw, float pitch,
                  const Walker* others, const Appearance* looks, int other_count);

/* Over it, after: in a fight the bars over the foes, the numbers and the
   shots; always the sight in the middle and the little map. */
void fp_view_forget(void);   // the deck was changed: bake it again
void fp_view_overlay(SDL_Renderer* r, TTF_Font* font, int in_fight);

#endif // FP_VIEW_H
