#ifndef HULL_SHAPE_H
#define HULL_SHAPE_H

#include <SDL.h>

/* A hull's shape, read from its art: a white silhouette for drawing it as an
   outline, which of its pixels are solid, and its engine flame. Loaded once
   per art file on first use. */
typedef struct {
    SDL_Texture*   silhouette;      // the hull in white, its own alpha (made once a renderer asks)
    SDL_Surface*   white;           // what the silhouette is made from
    int            fw, fh;          // one frame
    unsigned char* solid;           // fw * fh
    int            x0, y0, x1, y1;  // the solid bounds, in the frame

    // The engine sheet, the same frame size as the hull, flame at the stern.
    const char*    engine_path;     // NULL if it has none
    int            engine_frames;
    SDL_Rect       flame;           // where any frame's flame lies within the frame
    int            full_frames[2];  // the two frames with the most flame, for short jets

    // Where manoeuvring jets sit on the hull's edge (render.c fills these in).
    float          jet[6][2];
    int            jets_found;
} HullShape;

/* Any hull: its art, frame size and engine sheet (NULL for none). NULL when
   the art can't be read. A NULL renderer reads the shape but leaves the
   silhouette for later. */
HullShape* hull_shape_for(SDL_Renderer* r, const char* hull_path, int fw, int fh,
                          const char* engine_path);

/* Any picture, one frame, known by `key` (it is read the first time the key
   is seen; later calls may pass NULL pixels). The caller keeps its surface. */
HullShape* hull_shape_of_pixels(SDL_Renderer* r, const char* key, SDL_Surface* pixels);

// One of the player's hulls: a class in a style (SHIP_LOOK, ship.h).
HullShape* hull_shape(SDL_Renderer* r, int look);

/* The solid pixel nearest a point given as shares of the solid bounds (u
   across, v from the nose), as art pixels from the frame's centre. */
void hull_shape_point(const HullShape* h, float u, float v, float* ox, float* oy);

// Is this art pixel (from the frame's top left) part of the hull?
int  hull_shape_solid(const HullShape* h, int x, int y);

#endif // HULL_SHAPE_H
