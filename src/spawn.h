#ifndef SPAWN_H
#define SPAWN_H

#include "entity.h"
#include "mission.h"

// The field is kept populated across a disc around the ship, not just the view.
// Density is chosen so the number visible on screen matches how the old fixed
// arena felt, while the surplus fills the ring you are about to fly into.
/* The rock about the ship: as thick near you as a fifth more than the flat
   field had (384 in a ball of 2600), out to a ball of 5000 to fill the
   cockpit's longer sight (2730 rocks), and since, to 7500 to see further
   still: 3.375 times the volume, as thick. ASTEROID_COUNT holds the thickest
   field there is (the target times difficulty.c's densest, 0.625). */
#define ASTEROID_COUNT 6400
#define ASTEROID_TARGET 9210       // rocks kept in the ball about the ship, before density: 2730 in the 5000 ball, scaled to 7500

#define ASTEROID_FIELD_RADIUS  7500.0f   // outer edge of the populated ball
#define ASTEROID_SPAWN_MIN     7000.0f   // new rocks appear out past the fog
#define ASTEROID_CLEAR_RADIUS   200.0f   // never drop one on top of the ship
#define ENEMY_COUNT 14
#define STAR_COUNT 1000
#define STREAK_STAR_COUNT 150

void generate_asteroid_outline(Asteroid* asteroid);
// Scatters a fresh field through the ball centred on (px, py, pz).
void spawn_asteroids(Asteroid asteroids[], int count, float px, float py, float pz);
// A random unit direction, any way at all.
void spawn_direction(float* dx, float* dy, float* dz);

/* How far out things come and go. The cockpit sees much further than the flat
   views' screen, so there the field is wider -- as thick, with more rock in
   it -- and ships arrive and leave from past the edge of what it shows. */
float spawn_field_radius(void);       // the populated disc of rock
float spawn_rock_min(void);           // new rock arrives beyond this
float spawn_rock_despawn(void);       // and goes past this
float spawn_enemy_despawn(void);
float spawn_ship_ring(void);          // where ships turn up, as a radius from you
int   spawn_rock_target(void);        // rocks kept about the ship, before density

// Places one rock on the ring outside the view, biased toward the direction the
// ship is travelling so the field keeps up with it.
void spawn_asteroid(Asteroid* asteroid, float px, float py, float pz, float vx, float vy, float vz);
void spawn_enemy(Enemy* enemy, float px, float py, float pz);

/* A pirate's threat, 1..5: what it flies with, against what it is worth.
   Rank 1 is the rank and file; rank 5 the worst the deep lanes hold. */
#define PIRATE_RANK_MAX 5
typedef struct {
    float  hull;          // times the hull its frame would have
    float  shield_share;  // its shield, as a share of that hull
    int    shot_damage;   // each round
    Uint32 fire_ms;       // between rounds
    float  handling;      // added to its skill: quicker, tighter turns
    float  pay;           // times what it is worth to bring down
} PirateRank;
const PirateRank* pirate_rank(int rank);   // 0 or out of range: clamped
// The rank a pirate flying at this threat level is likely to have.
int pirate_rank_roll(int threat_level);
/* Out past the port, pirates are tougher and hit harder than their rank says:
   a tenth more hull a threat level, and a twentieth more to every shot. */
float pirate_threat_hull(int threat_level);
float pirate_threat_damage(int threat_level);

// A patrol dispatched from the spaceport, closing on the player from that side.
void spawn_police(Enemy* enemy, float px, float py, float pz);

// A named pirate from a bounty contract, at its lair.
void spawn_bounty(Enemy* enemy, const Mission* m);
void spawn_stars(Star stars[], int count);
void spawn_streak_stars(StreakStar stars[], int count);

#endif

