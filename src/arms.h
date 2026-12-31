#ifndef ARMS_H
#define ARMS_H

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "entity.h"
#include "input.h"
#include "ship.h"

/* The ship's armoury: how every hardpoint weapon fires, what its shots do in
   flight, and the abilities fitted to the auxiliary slots. Each weapon is a
   part you buy and fit; its look (the round, its trail, the blast it makes)
   comes with it.

   Shots are ordinary Projectiles with a `kind`; collision.c lands them and
   calls back here for what they set off. */

typedef enum {
    SHOT_ROUND,      // the cannon's round, and every NPC's
    SHOT_TRACER,     // autocannon
    SHOT_FLAK,
    SHOT_PLASMA,
    SHOT_SPINNER,
    SHOT_WAVE,
    SHOT_ION,
    SHOT_ROCKET,
    SHOT_SEEKER,
    SHOT_TORPEDO,
    SHOT_BOMB,
    SHOT_KIND_COUNT
} ShotKind;

// A new flight (or a new hull): cooldowns cleared, everything running ends.
void arms_reset(void);

/* Fires what the triggers ask for: every hardpoint weapon but the mining laser
   and the beam laser, which space_mode still runs. `abilities_blocked` keeps
   the first ability key (A on a pad) for docking when a port is in reach. */
void arms_fire(PlayerShip* player, const InputState* input, Projectile projectiles[], int pcount,
               Enemy enemies[], int ecount, NpcMiner miners[], int ncount, int abilities_blocked);

/* The remote turrets (ship.h AUX_TURRET). Turret k manned: a gunner in
   passenger chair k, aiming down `dir` (world space) and firing while
   `firing`. Set each frame before the ship's update, NULL with nobody
   there: then it picks the nearest hostile itself, at a shot a second. */
typedef struct { int manned; Vec3 dir; int firing; } ArmsGunner;
void arms_set_gunner(int k, const ArmsGunner* g);
void arms_turret(PlayerShip* player, Projectile projectiles[], int pcount,
                 Enemy enemies[], int ecount, NpcMiner miners[], int ncount);

/* Steers and ages the shots in flight: rockets speed up, seekers turn, bombs
   coast and go off near a ship. Runs after update_projectiles. Also the point
   defence, which picks rounds out of the air. */
void arms_update(PlayerShip* player, Projectile projectiles[], int pcount, Enemy enemies[], int ecount);

/* Instant hits (railgun, arc) waiting for collision.c to apply: who, and how
   hard. Taken once a frame. `target` >= 0 is an enemy, < 0 is miner -(t+1). */
typedef struct { int target; int damage; Uint32 stun_ms; int energy; } ArmsStrike;
int  arms_take_strike(ArmsStrike* out);   // 1 while there are more

// What a shot sets off where it lands, or where it gives out.
void arms_shot_burst(const Projectile* p, float x, float y);

/* For the hostiles' AI: where they think you are. 0 when they cannot see you
   (cloaked); a decoy, while it runs, draws their aim instead. `spread` is how
   far off their aim is thrown, in radians (chaff). */
int   arms_enemy_target(const PlayerShip* player, float* x, float* y, float* z);
float arms_enemy_spread(void);

// Damage the barrier soaks up: returns what still gets through.
int   arms_absorb(int damage, float x, float y, float from_angle);

// A weapon fired that arms.c does not run (the beam laser): it gives you away too.
void   arms_fired(void);
// When you last fired anything: for the hull's firing animation.
Uint32 arms_last_fire(void);
int    arms_cloaked(void);

/* Drawing. A shot's own look (1 if this drew it); everything round the ship
   (cloak shimmer, overcharge, stalled and burning hostiles); the ability
   bar along the bottom of the screen. */
int  arms_draw_shot(SDL_Renderer* r, const Projectile* p, float sx, float sy, Uint32 now);
void arms_draw_world(SDL_Renderer* r, const PlayerShip* player, const Enemy enemies[], int ecount,
                     int boosting);
void arms_draw_bar(SDL_Renderer* r, TTF_Font* font);
// The pieces of arms_draw_world, for the 3D view's cells.
void arms_draw_enemy_fx(SDL_Renderer* r, const Enemy* e, int index);
int  arms_decoy_at(float* x, float* y, float* z);
void arms_draw_decoy(SDL_Renderer* r);
void arms_draw_player_fx(SDL_Renderer* r, const PlayerShip* player, int boosting);
// How far the Sensor picks out hostiles; 0 without one running.
float arms_sensor_range(void);
// The sensor's contacts on the HUD (screen space, after the world).
void arms_draw_sensors(SDL_Renderer* r, TTF_Font* font, const PlayerShip* player,
                       const Enemy enemies[], int ecount);

/* The outfitter's picture of a part at work, drawn round a hull at (cx, cy)
   with its nose at `nose` (screen up). Returns 0 for parts it has nothing for. */
int  arms_draw_preview(SDL_Renderer* r, SDL_Rect box, int slot_class, int type, int size,
                       float cx, float cy, float nose, float fx, Uint32 now);

/* The straight-flying gun to lead a target for, its rounds' speed (units a
   frame, over your own) and how far they go: 0 if none is fitted. */
int arms_lead_gun(float* speed, float* range);

#endif
