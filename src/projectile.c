#include <stdio.h>
#include "session.h"
#include "projectile.h"
#include "anim.h"
#include "vfx.h"
#include <math.h>

Projectile* spawn_projectile(Projectile projectiles[], float x, float y, float z, Vec3 dir,
                             float base_vx, float base_vy, float base_vz, int owner, int fleet) {
    dir = v3norm(dir);
    float angle = atan2f(dir.y, dir.x);
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (!projectiles[i].alive) {
            projectiles[i].x = x;
            projectiles[i].y = y;
            projectiles[i].z = z;
            float speed = owner == 0 ? 3.0f : 1.8f;
            projectiles[i].vx = dir.x * speed + base_vx;
            projectiles[i].vy = dir.y * speed + base_vy;
            projectiles[i].vz = dir.z * speed + base_vz;
            projectiles[i].angle = angle;
            projectiles[i].alive = 1;
            projectiles[i].owner = owner;
            projectiles[i].by = session_current();   // whose, in split screen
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
            /* A flash at the muzzle that keeps up with the gun, out of mid-hull.
               Your own guns are under the dash, out of sight of the seat: a
               flash there would only fill the canopy. */
            if (owner != 0) {
                const float ahead = 16.0f;
                vfx_height(z + dir.z * ahead, base_vz * VFX_PER_FRAME);
                vfx_spawn_moving(VFX_SPACE, VFX_MUZZLE, x + dir.x * ahead, y + dir.y * ahead,
                                 base_vx * VFX_PER_FRAME, base_vy * VFX_PER_FRAME, angle, 0.6f);
            }
            return &projectiles[i];
        }
    }
    return NULL;
}


void update_projectiles(Projectile projectiles[], int count, float focus_x, float focus_y, float focus_z) {
    for (int i = 0; i < count; i++) {
        if (!projectiles[i].alive) continue;

        projectiles[i].x += projectiles[i].vx;
        projectiles[i].y += projectiles[i].vy;
        projectiles[i].z += projectiles[i].vz;

        // Kill offscreen projectiles
        if (out_of_range(projectiles[i].x, projectiles[i].y, projectiles[i].z, focus_x, focus_y, focus_z,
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

