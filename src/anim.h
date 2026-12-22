#ifndef ANIM_H
#define ANIM_H

#include <SDL2/SDL.h>
#include "entity.h"
#include "camera.h"

// How close to the mining beam a hostile tolerates before sliding out of it,
// and how hard it pushes clear.
#define BEAM_AVOID_RADIUS  70.0f
#define BEAM_AVOID_FORCE 3000.0f

/* Hostiles fly with their nose on you and manoeuvre with thrusters, so evading
   never costs them their aim. Thrust is decided in ship-local axes: forward and
   reverse to hold range, left and right to sidestep. */
#define ENEMY_WEAVE_RATE    0.07f   // how fast the idle weave oscillates
#define ENEMY_WEAVE_STRAFE  0.55f   // how wide that weave swings
#define ENEMY_EVADE_GAIN   0.0001f  // repulsion converted into a thruster burst
#define ENEMY_EVADE_BURST     1.2f  // ceiling on a single frame's dodge
#define ENEMY_THRUST_LIMIT    1.6f  // ceiling on cruise thrust

// A crippled ship (see ENEMY_CRIPPLE_FRACTION): how it tumbles and fires.
#define CRIPPLED_SPIN_MIN     0.025f // radians a frame: a lazy tumble
#define CRIPPLED_SPIN_MAX     0.055f
#define CRIPPLED_DRAG         0.99f  // momentum kept each frame
#define CRIPPLED_KICK         0.006f // random thruster sputter, per frame
#define CRIPPLED_SHOT_MIN_MS  80     // gap between rounds, picked at random
#define CRIPPLED_SHOT_MAX_MS  420

/* Newtonian handling. Torque accumulates into a spin the same way thrust
   accumulates into a velocity, so a turn has to be stopped as deliberately as
   it was started; the brake is a retro burst that bleeds off both at once. */
#define PLAYER_TURN_THRUST   0.0010f   // rad/frame^2 at full stick
#define PLAYER_SPIN_MAX      0.045f    // ceiling on the resulting spin
#define PLAYER_SPIN_BRAKE    0.90f     // per frame while the brake is held

/* Rate steering: the stick sets the turn rate directly and the ship stops
   turning the moment it is let go. Used by the lighter models under a pinned
   camera, where snapping the nose to an aim device would whip the whole view
   around. Full deflection matches the Newtonian model's top rate. */
#define RATE_TURN_SPEED PLAYER_SPIN_MAX

void turn_player_ship(PlayerShip* player, float turn);

/* Simple handling: the stick names a cruise velocity and the ship eases toward
   it, so there is weight to get moving and a short glide on release -- but
   nothing that has to be braked off deliberately. `dir_x`/`dir_y` are a
   world-space direction. */
#define SIMPLE_SPEED     5.0f      // pixels per frame at full deflection
#define SIMPLE_RESPONSE  0.09f     // share of the gap closed each frame, at...
#define SIMPLE_BASE_THRUST 0.1f    // ...a Scout's small thrusters

void move_player_ship_simple(PlayerShip* player, float dir_x, float dir_y, int boost);

// Ship-local (forward, strafe) to a world-space direction.
void ship_local_axes(const PlayerShip* player, float forward, float strafe,
                     float* world_x, float* world_y);

void move_player_ship(PlayerShip* player, float move_x, float move_y, int boost, int brake);

/* What another ship's thrusters must have done this frame, from how its
   velocity and heading changed, in its own axes (forward, side, turn). A burn
   fades over a few frames rather than flickering, and a ship cruising nose
   first keeps its main engine alight. `last` is kept between frames. */
void track_jets(float vx, float vy, float angle, float last[3], float jet[3]);

/* Thrust in ship-local axes: `forward` drives the nose, `strafe` the beam, and
   `turn` is torque about the hull. Leaves move_player_ship untouched. */
void move_player_ship_newtonian(PlayerShip* player, float forward, float strafe,
                                float turn, int boost, int brake);
// How fast a rock may tumble, in radians per frame.
#define ASTEROID_MAX_SPIN 0.004f

void update_asteroids(Asteroid asteroids[], int count, float focus_x, float focus_y);
void update_enemy(Enemy* enemy, const PlayerShip* player, Projectile projectiles[], int max_projectiles);
void update_enemies(Enemy enemies[], int ecount, const PlayerShip* player, Projectile projectiles[], int max_projectiles);

// True when something at (x, y) has drifted further than `radius` from (fx, fy).
int out_of_range(float x, float y, float fx, float fy, float radius);

#endif

