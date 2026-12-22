#ifndef PROJECTILE_H
#define PROJECTILE_H

#include <SDL2/SDL.h>
#include "entity.h"

#define MAX_PROJECTILES 1028

/* `fleet` is a FleetArt: whose round it is, and so which art it flies in. */
/* A shot leaves the muzzle at its own speed on top of the shooter's
   velocity (base_vx, base_vy), so a ship can never outrun its own fire. */
/* Returns the shot, NULL if every slot is in flight. It does CANNON_DAMAGE
   unless the shooter sets otherwise. */
Projectile* spawn_projectile(Projectile projectiles[], float x, float y, float angle,
                             float base_vx, float base_vy, int owner, int fleet);
void update_projectiles(Projectile projectiles[], int count, float focus_x, float focus_y);
void clear_projectiles(Projectile projectiles[], int count);

#endif

