#ifndef COLLISION_H
#define COLLISION_H

#include <SDL2/SDL.h>
#include "entity.h"
#include "projectile.h"
#include "spawn.h"
#include "npc.h"

void handle_collisions(
    PlayerShip* player,
    Projectile projectiles[], int pcount,
    Asteroid asteroids[], int acount,
    Enemy enemies[], int ecount,
    Fragment fragments[], int fcount,
    NpcMiner miners[], int ncount,
    int threat_level,
    Uint32 current_time
);

// When you last hurt a hostile ship or a prospector (SDL ticks); 0 never.
Uint32 collision_enemy_hurt_at(void);

// Split screen: which player's pass this is, whether it is the frame's first,
// and whether theirs is the only ship out (collision.c).
// Versus: players' shots hit each other's ships.
void collision_set_versus(int on);
/* Versus online: where ship `target` was as the player who fired the shot
   (`shooter`) saw it, into x, y, z; 1 if moved back, 0 to judge it where it is. */
typedef int (*CollisionRewind)(int target, int shooter, float* x, float* y, float* z);
void collision_set_rewind(CollisionRewind fn);
void collision_set_pass(int who, int first, int alone);

#endif
