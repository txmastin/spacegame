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
/* Hostiles fly like planes: always forward down the nose, turning it only so
   fast, so a pass is followed by a long sweep round for the next. */
#define ENEMY_CRUISE        2.3f    // units a frame, the slowest of them...
#define ENEMY_CRUISE_SKILL  0.9f    // ...and up to this much faster for the quick ones
#define ENEMY_BURNER        1.5f    // speed, running down a far target
#define ENEMY_TURN_RATE     0.014f  // radians a frame the nose comes round, the slowest...
#define ENEMY_TURN_SKILL    0.008f  // ...and the handiest this much more
#define ENEMY_GRIP          0.05f   // share of the way velocity swings onto the nose each frame
#define ENEMY_FIRE_CONE     0.12f   // radians off its aim it will still fire
#define ENEMY_FIRE_RANGE    1500.0f
#define ENEMY_BREAK_RANGE   220.0f  // this close on a pass, it breaks off...
#define ENEMY_EXTEND_RANGE  750.0f  // ...and runs out to about here before coming round
#define ENEMY_DODGE         0       // 1: they jink from rounds and ease out of your beam
#define ENEMY_JINK_PASS     70.0f   // a round passing this close may make it jink...
#define ENEMY_JINK_CHANCE   0.25f   // ...this often...
#define ENEMY_JINK_MS       550     // ...holding one way this long...
#define ENEMY_JINK_REST_MS  2200    // ...and not again for this long after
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

/* Turning, Assisted: the stick sets a rate, and the hull stops turning the
   moment it is let go. Full deflection, radians a frame. */
#define RATE_TURN_SPEED   0.045f
#define RATE_ROLL_SPEED   0.050f
#define MOUSE_LOOK_RATE   0.0025f   // radians per pixel of mouse travel

/* Turning, Newtonian: the stick is torque. A turn keeps going once you let go,
   until you steer against it -- or brake, which bleeds off the turn along with
   the drift. The mouse gives the hull a shove for each pixel it travels. */
#define PLAYER_TURN_THRUST   0.0010f   // rad/frame^2 at full stick, pitch and yaw
#define PLAYER_ROLL_THRUST   0.0012f
#define PLAYER_SPIN_MAX      0.045f    // ceiling on the resulting rate, each axis
#define PLAYER_ROLL_MAX      0.050f
#define PLAYER_SPIN_BRAKE    0.90f     // per frame while the brake is held
#define MOUSE_TORQUE         0.00006f  // rad/frame of turn per pixel of mouse travel

/* Assisted handling: the stick fires the very same thrusters as Newtonian,
   just as hard; the flight computer only adds damping. On any axis you are
   not pushing, it burns against the drift (moving or turning) with a share of
   those same thrusters, so the ship coasts to a stop rather than flying on. */
#define ASSIST_DAMPING     0.6f   // the computer's damping, against the thrusters' full push
#define ASSIST_TURN_DAMPING 0.3f  // and its damping of a turn, against the stick's full torque
#define ASSIST_LEVER_TOP   12.0f  // units a frame: the speed a throttle lever asks for, wide open
#define NEWTONIAN_THRUST_SHARE 0.75f   // Newtonian burns, against the hull's rated thrust
#define LATERAL_SHARE    0.6f      // strafe and lift, against the main drive

// Square to the starting attitude: nose toward the old map's top, up off it.
void player_reset_attitude(PlayerShip* player);
// The hull's right-hand axis.
Vec3 player_right(const PlayerShip* player);
// Turn about the hull's own axes, by these many radians.
void player_turn(PlayerShip* player, float pitch, float yaw, float roll);
/* The flight computer's turn: the stick and mouse spin the hull just as
   player_turn_newtonian does; any axis left alone it damps (ASSIST_DAMPING). */
void player_turn_assisted(PlayerShip* player, float pitch, float yaw, float roll,
                          float shove_pitch, float shove_yaw, int brake, float agility);
/* Newtonian turning: torque on each axis (-1..1 sticks, plus a shove from the
   mouse in rad/frame), added to the rate the hull keeps; then the turn. */
void player_turn_newtonian(PlayerShip* player, float pitch, float yaw, float roll,
                           float shove_pitch, float shove_yaw, int brake, float agility);
// Thrust, each -1..1 along the hull's forward, right and up axes.
void player_move_assisted(PlayerShip* player, float forward, float strafe, float lift,
                          float throttle, int boost, int brake);
void player_move_newtonian(PlayerShip* player, float forward, float strafe, float lift,
                           int boost, int brake);
// The way a heading across the old plane, and a pitch off it, point.
Vec3 heading_dir(float angle, float pitch);

/* What another ship's thrusters must have done this frame, from how its
   velocity and heading changed, in its own axes (forward, side, turn). A burn
   fades over a few frames rather than flickering, and a ship cruising nose
   first keeps its main engine alight. `last` is kept between frames. */
void track_jets(float vx, float vy, float angle, float last[3], float jet[3]);

// How fast a rock may tumble, in radians per frame.
#define ASTEROID_MAX_SPIN 0.004f

void update_asteroids(Asteroid asteroids[], int count, float focus_x, float focus_y, float focus_z);
void update_enemy(Enemy* enemy, const PlayerShip* player, Projectile projectiles[], int max_projectiles);
void update_enemies(Enemy enemies[], int ecount, const PlayerShip* player, Projectile projectiles[], int max_projectiles);

// True when something at (x, y, z) has drifted further than `radius` from (fx, fy, fz).
int out_of_range(float x, float y, float z, float fx, float fy, float fz, float radius);

#endif

