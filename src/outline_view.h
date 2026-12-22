#ifndef OUTLINE_VIEW_H
#define OUTLINE_VIEW_H

#include <SDL.h>
#include "hull_shape.h"

/* The outline view: a shape (a ship's hull, a person) drawn to fill the
   screen as a lit edge, with the places things go as boxes inside it. The
   fitting screen and the outfit screen both work this way. */

// Where a box would like to be, as shares of the shape's solid bounds (v from the top).
typedef struct { float u, v; } OutlineTarget;

// How big the shape is drawn: as big as the screen allows. NULL: a stand-in.
float outline_scale(const HullShape* h);
// Where the shape's frame centre goes, so its solid part sits mid-screen.
void  outline_origin(const HullShape* h, float* ox, float* oy);

/* Lays out n boxes, each as near its target as it goes inside the shape and
   clear of the others, placed in order. Each of `alts` is a whole set of n
   targets; each of `sizes` a box size {w, h}, tried in order only while the
   last left a box off the shape. The best arrangement goes in `out`. */
void  outline_arrange(const HullShape* h, int n, const OutlineTarget* const alts[], int alt_count,
                      const int sizes[][2], int size_count, SDL_Rect out[]);

// The screen dimmed with a faint drafting grid, then the shape's lit edge and dark glass.
void  outline_draw_backdrop(SDL_Renderer* r);
void  outline_draw_shape(SDL_Renderer* r, const HullShape* h, Uint32 now);

// The nearest box in the direction pressed (dx, dy), favouring ones straight ahead.
int   outline_step(const SDL_Rect boxes[], int n, int from, int dx, int dy);

#endif // OUTLINE_VIEW_H
