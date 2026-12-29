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

#endif
