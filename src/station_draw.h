#ifndef STATION_DRAW_H
#define STATION_DRAW_H

#include "appearance.h"
#include <SDL.h>
#include <SDL_ttf.h>
#include "walker.h"
#include "pixel.h"

/* Drawing for the walkable stations. Placeholder art for now: flat colored
   tiles and little block people, laid out in 16-pixel "art pixels" so real
   sprites can drop in at the same scale. */

#define TILE_PX      16
#define TILE_SCALE   STATION_PIXEL_SCALE
#define TILE_SCREEN  (TILE_PX * TILE_SCALE)   // one tile's size on screen

// The current station around the player, its people, and the night tint.
// With no player (NULL), just the place and its people, for the start menu:
// hold the camera first.
void station_draw_world(SDL_Renderer* r, TTF_Font* font, const Walker* player);
// The player lying in the bed whose tile they're on, as people sleep (1), or up (0).
void station_draw_player_in_bed(int in_bed);
/* Split screen: the other players about on this map, drawn with everyone
   (as station_mode has them, before each station_draw_world). */
void station_draw_set_others(const Walker* walk, const Appearance* look, const int* in_bed, int n);
int  station_draw_player_in_bed_for(int who);

// The strip across the top: wallet, warrant, where you are, and the time.
void station_draw_top_bar(SDL_Renderer* r, TTF_Font* font, const char* location);

// A highlighted line near the bottom of the screen, e.g. what E would do.
void station_draw_prompt(SDL_Renderer* r, TTF_Font* font, const char* text, int y);

// Small dim text in the bottom-left corner.
void station_draw_hint(SDL_Renderer* r, TTF_Font* font, const char* text);

// Where a tile (fractional, for things mid-step) lands on screen, as of the
// last station_draw_world.
void station_draw_tile_to_screen(float tx, float ty, int* sx, int* sy);

// Darkens everything drawn so far, under an open screen.
void station_draw_dim(SDL_Renderer* r);

/* The camera: where the world's top-left pixel is on screen. Holding it stops
   it following the player, for decorate mode, which pans it about. */
void station_draw_hold_camera(int held, int x, int y);
void station_draw_camera(int* x, int* y);
// Slides the view down by `pixels` (eased), 0 to put it back: in a
// conversation, so the people talking stand clear of the dialogue box.
void station_draw_set_lift(int pixels);
int  station_draw_lift_now(void);   // how far it has slid so far

#endif // STATION_DRAW_H
