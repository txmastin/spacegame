#ifndef SHIPFX_H
#define SHIPFX_H

#include <SDL2/SDL.h>

/* The hull packs' own animations of each hull: firing its guns, and coming
   apart. Both are found from the hull's base art path, so anything that knows
   what it looks like (yours, a pirate's, a prospector's) gets them. Not every
   hull has a firing sheet: the Bombers and Support ships were drawn without. */

/* Draws the hull's firing frame over it if it fired within the last cycle:
   `since_ms` ago. Returns 1 if it drew. */
int  shipfx_draw_firing(SDL_Renderer* r, const char* hull_path, int flashy,
                        float sx, float sy, float scale, float angle, Uint32 since_ms,
                        SDL_Color tint);

/* A hull breaking up where it died, drifting on at (vx, vy) px a frame. */
void shipfx_wreck(const char* hull_path, int flashy, float x, float y, float z,
                  float vx, float vy, float vz, float angle);
void shipfx_draw_wrecks(SDL_Renderer* r, float ox, float oy);
// One wreck, and where it is (3D view). WRECKS_MAX of them, live or not.
#define SHIPFX_WRECKS_MAX 24
int  shipfx_wreck_where(int i, float* x, float* y, float* z, float* reach);
void shipfx_draw_wreck(SDL_Renderer* r, int i, float ox, float oy);
void shipfx_clear(void);

#endif
