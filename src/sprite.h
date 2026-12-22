#ifndef SPRITE_H
#define SPRITE_H

#include <SDL.h>

/* Textures loaded from disk and kept for the life of the process. Art in the
   Foozle packs is drawn nose-up, so a sprite's own heading is a quarter turn
   off the headings the game uses; sprite_draw takes care of that. */

// Loads (or returns the already-loaded) texture for `path`. NULL if it cannot
// be read, which callers treat as "draw it the old way" rather than an error.
/* Ship hulls are toned down as they load (sprite.c). The path this returns
   loads the same hull with its paint as it came: for the rare flashy ship.
   (Use it straight away: it is kept in a small ring.) */
const char* sprite_flashy(const char* path);

SDL_Texture* sprite_load(SDL_Renderer* renderer, const char* path);

/* Draws a nose-up sprite centred on (cx, cy) in screen pixels, turned to face
   `angle` (radians, clockwise from +x as everywhere else) and scaled about its
   own centre. Drawn as geometry rather than SDL_RenderCopyEx, which renders
   nothing at all on some GL drivers once a rotation is involved. */
void sprite_draw(SDL_Renderer* renderer, SDL_Texture* texture,
                 float cx, float cy, float scale, float angle);

/* One frame out of a horizontal strip. Frames are `frame_w` x `frame_h` and run
   left to right; `frame` is taken modulo however many fit. `color` multiplies
   the art, so it doubles as a tint and an alpha. */
void sprite_draw_frame(SDL_Renderer* renderer, SDL_Texture* texture,
                       int frame_w, int frame_h, int frame,
                       float cx, float cy, float scale, float angle,
                       SDL_Color color);

/* The same, keeping only the tail end of the frame: `keep` is the share of
   its length to draw, 0..1, measured from the back. The quad stays where the
   whole frame would sit, so a strip of tiles can end mid-tile -- a beam stops
   exactly where it hits. */
void sprite_draw_frame_tail(SDL_Renderer* renderer, SDL_Texture* texture,
                            int frame_w, int frame_h, int frame,
                            float cx, float cy, float scale, float angle,
                            SDL_Color color, float keep);

/* Part of a sheet, `src` in the file's own pixels, centred on (cx, cy) and
   turned like a nose-up sprite: its top faces `angle`. */
void sprite_draw_region(SDL_Renderer* renderer, SDL_Texture* texture, SDL_Rect src,
                        float cx, float cy, float scale, float angle, SDL_Color color);

/* Which frame a loop that started at `since` is showing at `now`. Each thing
   animates from its own birth, so a dozen of them on screen are not in step. */
int sprite_frame_at(Uint32 now, Uint32 since, int frames, int frame_ms);

// How many sheets are held right now, for anything that wants to keep an eye
// on it. The cache never grows without bound and never rebuilds what it holds.
int sprite_cache_count(void);

/* The size the file was on disk, which is what a sheet's frame layout is
   written against -- a sheet may have been scaled down on the way in. */
int sprite_source_size(SDL_Texture* texture, int* w, int* h);

void sprite_shutdown(void);

#endif // SPRITE_H
