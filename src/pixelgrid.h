#ifndef PIXELGRID_H
#define PIXELGRID_H

#include <SDL.h>
#include <SDL_ttf.h>

/* TRYING OUT: the whole flight frame -- world, cockpit, HUD and text -- on one
   coarse pixel grid. It is drawn at full size as ever, then each k x k block is
   averaged into one pixel and blown up again with hard edges, so a line too
   thin for the grid dims instead of breaking. F6 steps 1x -> 2x -> 3x -> 4x.

   Around a frame's drawing: begin, draw as usual, end. */
void pixelgrid_begin(SDL_Renderer* r);
void pixelgrid_end(SDL_Renderer* r, TTF_Font* font);
void pixelgrid_set(int k);   // for tests: 1..4

#endif // PIXELGRID_H
