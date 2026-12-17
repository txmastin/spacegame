#ifndef RENDER_H
#define RENDER_H

#include <SDL2/SDL.h>
#include "entity.h"
#include "limpet.h"
#include "npc.h"

void draw_station(SDL_Renderer* renderer, const PlayerShip* player);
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

/* A filled rect in world space that stays square to the screen: status bars and
   the like, which would otherwise tip over with a pinned camera. */
void fill_world_rect(SDL_Renderer* renderer, SDL_FRect rect, SDL_Color color);

// How far the open pass will turn the world, in radians. Zero when unpinned.
float world_pass_turn(void);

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
#define PROJECTILE_SCALE 1.4f
#define BEAM_SCALE       1.0f

void draw_player_ship(SDL_Renderer* renderer, const PlayerShip* player);
void draw_player_status(SDL_Renderer* renderer, const PlayerShip* player, Uint32 now);
void draw_asteroids(SDL_Renderer* renderer, Asteroid asteroids[], int count);
void draw_fragments(SDL_Renderer* renderer, const Fragment fragments[], int count, Uint32 now);
void draw_limpets(SDL_Renderer* renderer, const Limpet limpets[], int count, int active);
void draw_projectiles(SDL_Renderer* renderer, const Projectile projectiles[], int count);
void draw_enemy(SDL_Renderer* renderer, const Enemy* enemy);
void draw_enemies(SDL_Renderer* renderer, const Enemy enemies[], int ecount);
void draw_mining_beam(SDL_Renderer* renderer, const PlayerShip* player,
                      const Asteroid asteroids[], int acount,
                      const Enemy enemies[], int ecount);

#endif

