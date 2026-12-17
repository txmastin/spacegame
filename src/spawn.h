#ifndef SPAWN_H
#define SPAWN_H

#include "entity.h"
#include "mission.h"

// The field is kept populated across a disc around the ship, not just the view.
// Density is chosen so the number visible on screen matches how the old fixed
// arena felt, while the surplus fills the ring you are about to fly into.
#define ASTEROID_COUNT 60

#define ASTEROID_FIELD_RADIUS  1500.0f   // outer edge of the populated disc
#define ASTEROID_SPAWN_MIN     1200.0f   // new rocks appear beyond the view edge
#define ASTEROID_CLEAR_RADIUS   200.0f   // never drop one on top of the ship
#define ENEMY_COUNT 14
#define STAR_COUNT 1000
#define STREAK_STAR_COUNT 150

void generate_asteroid_outline(Asteroid* asteroid);
// Scatters a fresh field across the disc centred on (px, py).
void spawn_asteroids(Asteroid asteroids[], int count, float px, float py);

// Places one rock on the ring outside the view, biased toward the direction the
// ship is travelling so the field keeps up with it.
void spawn_asteroid(Asteroid* asteroid, float px, float py, float vx, float vy);
void spawn_enemy(Enemy* enemy);

// A patrol dispatched from the spaceport, closing on the player from that side.
void spawn_police(Enemy* enemy, float px, float py);

// A named pirate from a bounty contract, at its lair.
void spawn_bounty(Enemy* enemy, const Mission* m);
void spawn_enemies(Enemy enemies[], int count);
void spawn_stars(Star stars[], int count);
void spawn_streak_stars(StreakStar stars[], int count);

#endif

