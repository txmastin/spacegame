#ifndef RENDER_H
#define RENDER_H

#include <SDL2/SDL.h>
#include "entity.h"
#include "pixel.h"
#include "rover.h"
#include "npc.h"

void draw_station(SDL_Renderer* renderer, const PlayerShip* player);
void draw_cave_site(SDL_Renderer* renderer, const PlayerShip* player);   // a hollow asteroid, if one is out there
void draw_npc_miners(SDL_Renderer* renderer, const NpcMiner miners[], int count,
                     const Asteroid asteroids[], int acount);
void draw_stars(SDL_Renderer* renderer, const Star stars[], int count);
void draw_streak_stars(SDL_Renderer* renderer, const StreakStar stars[], int count);
/* Bracket every world draw with these. With a fixed camera they do nothing;
   with a pinned one the world is drawn to an offscreen target and copied back
   rotated so the ship's nose points up the screen. */
void world_pass_begin(SDL_Renderer* renderer, float ship_angle);
void world_pass_end(SDL_Renderer* renderer);
void render_shutdown(void);

// How far the open pass will turn the world, in radians. Zero when unpinned.
float world_pass_turn(void);
// The chase view's turn, which sprites that stand up on screen undo (view3d.c).
void render_set_view_turn(int on, float turn);

// How far the prow juts past the front of the hull box. Only the fallback
// wireframe uses it; the sprite has a nose of its own.
#define PLAYER_NOSE_LENGTH 10.0f

/* The hull art, its shield envelope and its weapon effects all come from the
   ship class now -- see the table in ship.c -- so a new hull needs nothing here.
   Every sheet is optional: with the file missing, or the wireframe forced on,
   the shapes that were drawn before the sprites went in are drawn instead. */
void render_set_hull_wireframe(int on);
int  render_hull_is_wireframe(void);

/* Weapon effects are drawn at the same size whoever fires them: a Dreadnought's
   rounds are heavier art, not bigger pixels. */
/* A hull shown in a box, for the shipyard and outfitter: the ship alone, or
   one of its parts at work on it. Loops on its own clock. */
typedef enum {
    PREVIEW_HULL,
    PREVIEW_SHIELD,
    PREVIEW_CANNON,
    PREVIEW_MINING_LASER,
    PREVIEW_AUTO_MINER,
    PREVIEW_ROVER,
    PREVIEW_AMMO_FAB,
    PREVIEW_REFINER,
    PREVIEW_POWER,
    PREVIEW_THRUSTER,
    PREVIEW_BEAM_LASER
} ShipPreview;
/* Any other part, shown by arms.c: its slot class and type, packed. */
#define PREVIEW_PART(cls, type) (1000 + (cls) * 64 + (type))
// `look` is a class in a style (SHIP_LOOK, ship.h).
void draw_ship_preview(SDL_Renderer* renderer, SDL_Rect box, int look,
                       ShipPreview what, int size, Uint32 now);

#define PROJECTILE_SCALE ((float)PIXEL_SCALE)
#define BEAM_SCALE       ((float)PIXEL_SCALE)

void draw_player_ship(SDL_Renderer* renderer, const PlayerShip* player);
// Split screen: another player's ship, seen from yours: its hull (`look`, a
// SHIP_LOOK; -1 the wireframe) and its engines.
void draw_other_ship(SDL_Renderer* renderer, const PlayerShip* ship, int look);
void draw_player_status(SDL_Renderer* renderer, const PlayerShip* player, Uint32 now);
void draw_asteroids(SDL_Renderer* renderer, Asteroid asteroids[], int count);
void draw_fragments(SDL_Renderer* renderer, const Fragment fragments[], int count, Uint32 now);
void draw_rovers(SDL_Renderer* renderer, const Rover rovers[], int count, int active);

/* One object at a time, for the 3D view, which draws each into a cell of
   its own and then sets them out in depth. */
void draw_fragment(SDL_Renderer* renderer, const Fragment fragments[], int i, Uint32 now);
void track_rovers(const Rover rovers[], int count, int active);   // once a frame, before draw_rover
void draw_rover(SDL_Renderer* renderer, const Rover rovers[], int i);
void draw_station_one(SDL_Renderer* renderer, const PlayerShip* player, int s);
/* Port `s`'s picture straight on the screen, for when it is too far off for
   its own cell: centred on (x, y), its hull `radius` across, turned with the
   view. 0 if it has none. */
int  render_station_mark(SDL_Renderer* r, int s, float x, float y, float radius, float turn, Uint8 alpha);
// The hollow asteroid (which < 0), or the hideout of active mission `which`.
void draw_cave_site_one(SDL_Renderer* renderer, const PlayerShip* player, int which);
// Your mining and weapon beams, each end through the chase camera.
#define NPC_BEAM_REACH 400.0f   // the furthest a miner's beam shows, past its rock's face
// One prospector's beam, for drawing it at its own depth among the rest.
void draw_npc_beam_projected(SDL_Renderer* r, const NpcMiner* m, const Asteroid asteroids[], int acount);
void draw_npc_beams_projected(SDL_Renderer* r, const NpcMiner miners[], int count,
                              const Asteroid asteroids[], int acount);
void draw_beams_projected(SDL_Renderer* renderer, const PlayerShip* player, int mining,
                          const Asteroid asteroids[], int acount, const Enemy enemies[], int ecount);
void draw_projectiles(SDL_Renderer* renderer, const Projectile projectiles[], int count);
void draw_enemy(SDL_Renderer* renderer, const Enemy* enemy);
void draw_enemies(SDL_Renderer* renderer, const Enemy enemies[], int ecount);
void draw_mining_beam(SDL_Renderer* renderer, const PlayerShip* player,
                      const Asteroid asteroids[], int acount,
                      const Enemy enemies[], int ecount);

// A beam laser mid-burst: a hot red ray out to whatever it hits.
void draw_weapon_beam(SDL_Renderer* renderer, const PlayerShip* player,
                      const Asteroid asteroids[], int acount,
                      const Enemy enemies[], int ecount);

// A soft additive glow, `radius` screen pixels round (x, y), and an ore's colour.
void render_glow(SDL_Renderer* r, float x, float y, float radius, SDL_Color c, float strength);
SDL_Color render_ore_color(int ore);

// Which way drone i is flying: its heading across the old plane, and `dir`
// the whole way round. track_rovers keeps them, once a frame.
float rover_heading(int i, Vec3* dir);

#endif

