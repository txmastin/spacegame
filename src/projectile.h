#ifndef PROJECTILE_H
#define PROJECTILE_H

#include <SDL2/SDL.h>
#include "entity.h"

#define MAX_PROJECTILES 1028

/* `fleet` is a FleetArt: whose round it is, and so which art it flies in. */
void spawn_projectile(Projectile projectiles[], float x, float y, float angle,
                      int owner, int fleet);
void update_projectiles(Projectile projectiles[], int count, float focus_x, float focus_y);
void clear_projectiles(Projectile projectiles[], int count);

#endif

