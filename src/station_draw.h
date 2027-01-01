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
// A heavy blow held charged: the player sprite shakes slightly (station_mode.c).
void station_draw_set_charged(int on);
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

/* For the first-person view: where foe i is to be drawn (0: not at all),
   and foe i drawn standing on tile (tile_x, tile_y) at screen (sx, sy), as
   the top-down view draws it, facing `facing`. */
int  station_draw_foe_spot(int i, float* tx, float* ty, Facing* facing, int* down);
/* First person (fp_view.c): the shop placards drawn as if the view's top
   left were (at_x, at_y) in deck pixels, over a w x h area; and what goes
   over the view -- popups, a sign in reach, job markers -- placed by
   `project` (a spot on the deck, h up, to the screen; 0 if not in view). */
/* The ship on berth `berth`, if any (with draw: drawn, its middle at (cx,
   cy) on screen; draw 2: nose up, however it is parked), its pads, and
   (drawn) its art's height, nose to tail, in tiles. */
int  station_draw_berth_ship(SDL_Renderer* r, int berth, int draw, float cx, float cy,
                             int* x0, int* y0, int* x1, int* y1, float* tall);
void station_draw_placards_at(SDL_Renderer* r, int at_x, int at_y, int w, int h);
void station_draw_fp_overlay(SDL_Renderer* r, TTF_Font* font, float px, float py,
                             int (*project)(float x, float y, float h, float* sx, float* sy));
void station_draw_foe_at(SDL_Renderer* r, int i, int tile_x, int tile_y, int sx, int sy, Facing facing, int down);

// Darkens everything drawn so far, under an open screen.
void station_draw_dim(SDL_Renderer* r);

/* The camera: where the world's top-left pixel is on screen. Holding it stops
   it following the player, for decorate mode, which pans it about. */
void station_draw_hold_camera(int held, int x, int y);
void station_draw_camera(int* x, int* y);
// Brings the camera to where it would be drawn from this frame, without drawing.
void station_draw_follow(const Walker* player);
/* Split screen, the two players together: every view looks at tile (tx, ty),
   the point between them, until turned off. */
void station_draw_share_camera(int on, float tx, float ty);
int  station_draw_shared(void);   // one view for two just now
// Slides the view down by `pixels` (eased), 0 to put it back: in a
// conversation, so the people talking stand clear of the dialogue box.
void station_draw_set_lift(int pixels);
int  station_draw_lift_now(void);   // how far it has slid so far

#endif // STATION_DRAW_H
