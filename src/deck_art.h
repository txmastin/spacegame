#ifndef DECK_ART_H
#define DECK_ART_H

#include <SDL.h>
#include "walker.h"
#include "appearance.h"
#include "geo.h"

/* The station drawn with the Starship Interiors tileset (bubbabba): floors,
   wall tops, the two-row wall fronts, doorways, landing pads, the furniture
   standing on the deck, and the people. Everything is drawn at TILE_SCALE,
   so one 16 px tile fills one tile of the map.

   Draw order for a frame: deck_art_tile for every tile in view, then, row by
   row from the top, deck_art_props_on_row and the people standing on that row,
   so whoever is lower on the screen stands in front. */

// The floor, wall or wall front of one tile, at its screen corner.
void deck_art_tile(SDL_Renderer* r, int x, int y, int sx, int sy);
/* Inside a ship: 1 docked, its star windows still; 2 out flying, the stars
   going by in them (the animated ones). 0 anywhere else. */
void deck_art_set_in_flight(int on);

// Furniture whose tile is on `row`, from x0 to x1. Tall pieces reach up
// into the row above.
void deck_art_props_on_row(SDL_Renderer* r, int row, int x0, int x1, int cam_x, int cam_y);

/* Decor (decor.h): call deck_art_marks after the tiles, for what hangs on the
   walls and lies on the deck; the props themselves come with
   deck_art_props_on_row. deck_art_glows goes after the night has been laid
   over everything, and deck_art_air last of all. */
void deck_art_marks(SDL_Renderer* r, int x0, int y0, int x1, int y1, int cam_x, int cam_y);
void deck_art_glows(SDL_Renderer* r, int x0, int y0, int x1, int y1, int cam_x, int cam_y);
void deck_art_air(SDL_Renderer* r, int x0, int y0, int x1, int y1, int cam_x, int cam_y);
// In a cave: the light you carry, centred on (cx, cy), over the dark.
void deck_art_cave_light(SDL_Renderer* r, int cx, int cy);

/* For decorate mode (orient: ORIENT_MIRROR and quarter turns, as in
   station_map.h): one piece of `layer` (DECOR_*) drawn as it would stand
   with its anchor at tile (x, y) and nudged off it (NUDGE_PACK), see-through
   and tinted; the screen box it covers; and a catalogue piece fitted into a
   box, for picking from. */
void deck_art_piece(SDL_Renderer* r, int layer, int id, int orient, int nudge, int x, int y,
                    int cam_x, int cam_y, Uint8 alpha, SDL_Color tint);
// What sits on a floor piece, drawn on it while the piece is carried about.
void deck_art_top_on(SDL_Renderer* r, int prop_id, int prop_nudge, int top_id, int top_orient, int top_nudge,
                     int x, int y, int cam_x, int cam_y, Uint8 alpha, SDL_Color tint);
void deck_art_piece_bounds(int layer, int id, int orient, int nudge, int x, int y, int cam_x, int cam_y,
                           SDL_Rect* out);
// The catalogue piece the dice drew for the standing piece at (x, y), when it has no id of its own.
int  deck_art_dice_piece(int x, int y);
void deck_art_prop_icon(SDL_Renderer* r, int id, SDL_Rect box);

/* Doorways through a wall's front slide open when someone comes near, and
   shut behind them. Once a frame, before drawing: deck_art_doors_begin, then
   deck_art_doors_near for everyone on the deck (tile coordinates, fractional
   mid-step), then deck_art_doors_step with the time. */
void deck_art_doors_begin(void);
void deck_art_doors_near(float tx, float ty);
void deck_art_doors_step(Uint32 now_ms);

/* The frames of the doorways whose lower row is `row`, drawn again after the
   people on that row, so anyone in a doorway passes between its posts. */
void deck_art_door_fronts_on_row(SDL_Renderer* r, int row, int x0, int x1, int cam_x, int cam_y);

/* A hacked robot (foe.h's art) standing on tile (tx, ty), drawn at screen
   (sx, sy) the way people are: red-cast, or a dark wreck. */
void deck_art_robot(SDL_Renderer* r, int tx, int ty, int sx, int sy, const char* name,
                    int frames, int frame_ms, Uint32 phase, int mirror, int wrecked);

/* For the first-person view (fp_view.c), each at TILE_SCREEN to a tile:
   whether a standing piece is anchored at (x, y), and how many tiles wide;
   that piece alone; a plain run of wall front (row 1 or 2, variant 0-3:
   middle, middle again, left end, right end) in (x, y)'s style; a lift door
   over it; and a plain wall top, for the ceiling. */
int  deck_art_has_standing(int x, int y, int* wide);
void deck_art_standing(SDL_Renderer* r, int x, int y, int cam_x, int cam_y);
void deck_art_wall_face(SDL_Renderer* r, int x, int y, int row, int variant, int sx, int sy);
void deck_art_gate_face(SDL_Renderer* r, int x, int y, int row, int sx, int sy);
/* A door as it stands now, both rows of it, its top-left at (sx, sy): shut,
   or sliding with the way through cut out. `top` is its upper row. 0 if
   there is no door there (or a wide way in, with none). */
int  deck_art_door_look(SDL_Renderer* r, int x, int top, int sx, int sy);
void deck_art_ceiling(SDL_Renderer* r, int x, int y, int sx, int sy);

// The colour a counter or shop sign of `dest` is marked in.
SDL_Color deck_art_dest_color(StationDest dest);

/* People. Crew art is 16 x 32: feet on the tile, head in the tile above.
   Each Appearance is built into its own sprites the first time it is drawn. */

// How one of the station's people looks, steady for that person.
Appearance deck_art_person_appearance(int person);

/* Someone standing on the tile whose corner is (sx, sy). `walking` picks the
   walk cycle over the idle one; `phase` (ms) keeps people out of step. `tint`
   multiplies the art: white for none. */
/* The same, posed for a reaction (emote.h): raised `lift` pixels off the
   deck, `dw` wider and `dh` taller, about the feet. */
void deck_art_character_posed(SDL_Renderer* r, int sx, int sy, const Appearance* look, Facing facing,
                              int walking, Uint32 phase, SDL_Color tint, int lift, int dw, int dh);
void deck_art_character(SDL_Renderer* r, int sx, int sy, const Appearance* look, Facing facing,
                        int walking, Uint32 phase, SDL_Color tint);

/* Someone standing still, facing you: one 16 x 32 frame, a new surface the
   caller frees. NULL if the art can't be read. */
SDL_Surface* deck_art_character_still(const Appearance* look);

// Someone asleep in the bed on that tile: just a head on the pillow.
// Someone down, lying on their side across their tile.
void deck_art_character_fallen(SDL_Renderer* r, int sx, int sy, const Appearance* look, Facing facing,
                               SDL_Color tint);
void deck_art_sleeper(SDL_Renderer* r, int sx, int sy, const Appearance* look);
// ...on a camp kit's bedroll on the floor instead (no bed there).
void deck_art_sleeper_rough(SDL_Renderer* r, int sx, int sy, const Appearance* look);

#endif // DECK_ART_H
