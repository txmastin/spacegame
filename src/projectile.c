#include "projectile.h"
#include "anim.h"
#include "vfx.h"
#include <math.h>

Projectile* spawn_projectile(Projectile projectiles[], float x, float y, float angle,
                             float base_vx, float base_vy, int owner, int fleet) {
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (!projectiles[i].alive) {
            projectiles[i].x = x;
            projectiles[i].y = y;
            if (owner == 0) { 
                projectiles[i].vx = cosf(angle) * 3.0f;
                projectiles[i].vy = sinf(angle) * 3.0f;
            }
            else {
                projectiles[i].vx = cosf(angle) * 1.8f;
                projectiles[i].vy = sinf(angle) * 1.8f;
            }
            projectiles[i].vx += base_vx;
            projectiles[i].vy += base_vy;
            projectiles[i].angle = angle;
            projectiles[i].alive = 1;
            projectiles[i].owner = owner;
            projectiles[i].fleet = fleet;
            projectiles[i].spawn_time = SDL_GetTicks();
            projectiles[i].damage = CANNON_DAMAGE;
            projectiles[i].art = 1;
            projectiles[i].kind = 0;
            projectiles[i].size = 1;
            projectiles[i].life = 0;
            projectiles[i].target = -1;
            projectiles[i].pierce = 0;
            for (int h = 0; h < 4; h++) projectiles[i].hits[h] = 0;
            projectiles[i].splash = 0.0f;
            projectiles[i].reach = 0.0f;
            projectiles[i].stun_ms = 0;
            projectiles[i].detonate = 0;
            /* A flash at the muzzle that keeps up with the gun. Yours spawn at
               the muzzle already; everyone else fires from mid-hull. */
            float ahead = owner == 0 ? 0.0f : 16.0f;
            vfx_spawn_moving(VFX_SPACE, VFX_MUZZLE, x + cosf(angle) * ahead, y + sinf(angle) * ahead,
                             base_vx * VFX_PER_FRAME, base_vy * VFX_PER_FRAME,
                             angle, owner == 0 ? 0.8f : 0.6f);
            return &projectiles[i];
        }
    }
    return NULL;
}


void update_projectiles(Projectile projectiles[], int count, float focus_x, float focus_y) {
    for (int i = 0; i < count; i++) {
        if (!projectiles[i].alive) continue;

        projectiles[i].x += projectiles[i].vx;
        projectiles[i].y += projectiles[i].vy;

        // Kill offscreen projectiles
        if (out_of_range(projectiles[i].x, projectiles[i].y, focus_x, focus_y,
                         DESPAWN_PROJECTILE_RADIUS)) {
            projectiles[i].alive = 0;
        }

        // Optional debug
        if (isnan(projectiles[i].x) || isnan(projectiles[i].y)) {
            printf("Projectile %d has NaN coords! (x=%.2f, y=%.2f)\n", i, projectiles[i].x, projectiles[i].y);
            projectiles[i].alive = 0;
        }
    }
}



void clear_projectiles(Projectile projectiles[], int count) {
    for (int i = 0; i < count; i++) {
        projectiles[i].alive = 0;
    }
}

