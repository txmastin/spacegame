#include "spawn.h"
#include "fleetart.h"
#include "rockart.h"
#include "anim.h"
#include "camera.h"
#include "ore.h"
#include "difficulty.h"
#include "station.h"
#include "camera.h"

#include <string.h>
#include <stdlib.h>
#include <time.h>


#ifndef M_PI
#define M_PI 3.1415926535
#endif

void spawn_stars(Star stars[], int count) {
    for (int i = 0; i < count; i++) {
        stars[i].x = rand() % VIEW_WIDTH;
        stars[i].y = rand() % VIEW_HEIGHT;
    }
}

void spawn_streak_stars(StreakStar stars[], int count) {
    for (int i = 0; i < count; i++) {
        stars[i].x = rand() % VIEW_WIDTH;
        stars[i].y = rand() % VIEW_HEIGHT;

        // 50/50 chance: short (3-5 px) or long (8-12 px)
        int long_streak = rand() % 2;
        if (long_streak) {
            stars[i].length = 5 + rand() % 5;  // 8–12 px
        } else {
            stars[i].length = 3 + rand() % 3;  // 3–5 px
        }

        // Speed is proportional to length
        stars[i].speed = stars[i].length * 0.3f;
    }
}

void generate_asteroid_outline(Asteroid* a) {
    a->vertex_count = ASTEROID_MAX_VERTICES;
    float step = 2 * M_PI / a->vertex_count;

    for (int i = 0; i < a->vertex_count; i++) {
        float angle = i * step;
        float noise = 0.7f + ((rand() % 30) / 100.0f);  // random between 0.7 - 1.0
        float r = a->radius * noise;
        a->outline[i].x = cosf(angle) * r;
        a->outline[i].y = sinf(angle) * r;
    }
}

// Uniform random float in [0, 1).
static float frand(void) {
    return (float)(rand() % 10000) / 10000.0f;
}

// Threat where this rock sits, which decides how rich it is allowed to be.
static int threat_here(float x, float y) {
    return difficulty_level_at(station_range_from(x, y));
}

// Fills in the size, shape and drift shared by every rock.
static void init_asteroid_body(Asteroid* a) {
    a->radius = 20 + rand() % 30;
    generate_asteroid_outline(a);

    float angle = frand() * 2.0f * (float)M_PI;
    float speed = 0.2f + (rand() % (70 - (int)(a->radius))) / 100.0f;
    a->vx = cosf(angle) * speed;
    a->vy = sinf(angle) * speed;

    a->dominant_ore = ore_roll_composition(a->composition, threat_here(a->x, a->y));

    // Richer rock is tougher rock: cutting platinum is a real commitment.
    int base_hits = (int)a->radius / 6;
    a->hits_required = (int)(base_hits * ore_hardness(a->dominant_ore) + 0.5f);
    if (a->hits_required < 1) a->hits_required = 1;

    a->hits_taken = 0;
    a->alive = 1;
    a->being_mined = 0;

    // One of its mineral's shapes, at some angle, tumbling gently.
    a->art = rand() % rock_variant_count(a->dominant_ore);
    a->angle = frand() * 2.0f * (float)M_PI;
    a->spin = (frand() - 0.5f) * ASTEROID_MAX_SPIN;
}

void spawn_asteroid(Asteroid* a, float px, float py, float vx, float vy) {
    float angle;
    float speed = sqrtf(vx * vx + vy * vy);

    // Most new rock appears in the hemisphere the ship is heading into, so the
    // field stays ahead of it. The rest fills in around and behind.
    if (speed > 0.25f && frand() < 0.75f) {
        float heading = atan2f(vy, vx);
        angle = heading + (frand() - 0.5f) * (float)M_PI;
    } else {
        angle = frand() * 2.0f * (float)M_PI;
    }

    float distance = ASTEROID_SPAWN_MIN +
                     frand() * (ASTEROID_FIELD_RADIUS - ASTEROID_SPAWN_MIN);

    a->x = px + cosf(angle) * distance;
    a->y = py + sinf(angle) * distance;
    init_asteroid_body(a);
}

void spawn_asteroids(Asteroid asteroids[], int count, float px, float py) {
    srand((unsigned int)time(NULL));

    for (int i = 0; i < count; i++) {
        // Even coverage of the disc needs sqrt-distributed radii; a flat random
        // radius would bunch everything around the ship.
        float angle = frand() * 2.0f * (float)M_PI;
        float distance = ASTEROID_CLEAR_RADIUS +
                         sqrtf(frand()) * (ASTEROID_FIELD_RADIUS - ASTEROID_CLEAR_RADIUS);

        asteroids[i].x = px + cosf(angle) * distance;
        asteroids[i].y = py + sinf(angle) * distance;
        init_asteroid_body(&asteroids[i]);
    }
}

void spawn_enemy(Enemy* e) {
    int side = rand() % 4; // 0 = top, 1 = right, 2 = bottom, 3 = left
    e->vx = 0;
    e->vy = 0;
    switch (side) {
        case 0: // Top edge
            e->x = camera_x() + rand() % VIEW_WIDTH;
            e->y = camera_y() - SPAWN_MARGIN;
            e->vy = 0.4;
            break;
        case 1: // Right edge
            e->x = camera_x() + VIEW_WIDTH + SPAWN_MARGIN;
            e->y = camera_y() + rand() % VIEW_HEIGHT;
            e->vx = -0.4;
            break;
        case 2: // Bottom edge
            e->x = camera_x() + rand() % VIEW_WIDTH;
            e->y = camera_y() + VIEW_HEIGHT + SPAWN_MARGIN;
            e->vy = -0.4;
            break;
        case 3: // Left edge
            e->x = camera_x() - SPAWN_MARGIN;
            e->y = camera_y() + rand() % VIEW_HEIGHT;
            e->vx = 0.4;
            break;
    } 
    e->angle = 0.0f;
    e->speed = 0.2f + ((float)(rand() % 100) / 100.0f);
    e->last_shot_time = SDL_GetTicks();
    e->alive = 1;
    e->jitter_angle = (float)(rand() % 628) / 100.0f;
    // Everyone arrives under control; a quarter fly the heavier hulls.
    e->type = ENEMY_BASIC;
    e->spin = 0.0f;
    e->bounty_id = 0;
    int heavy = rand() % 4 == 0;

    e->max_health = heavy ? ENEMY_HEAVY_HEALTH : ENEMY_BASIC_HEALTH;
    e->health = e->max_health;
    e->faction = FACTION_PIRATE;
    e->color = (SDL_Color){ 255, 60, 60, 255 };

    // Raiders fly whatever they have, anyone's design. The bigger hulls go to
    // the ones that soak more, so what is coming at you is legible before it opens fire.
    e->fleet = fleet_pick_line();
    e->art = heavy ? fleet_pick_heavy((FleetArt)e->fleet) : fleet_pick_light((FleetArt)e->fleet);
    e->flashy = fleet_pick_flashy(FLASHY_ODDS);
}

void spawn_bounty(Enemy* e, const Mission* m) {
    memset(e, 0, sizeof(*e));
    e->x = m->x;
    e->y = m->y;
    e->angle = (float)(rand() % 628) / 100.0f;
    e->speed = 0.9f + (float)(rand() % 50) / 100.0f;   // quicker than the crews
    e->last_shot_time = SDL_GetTicks();
    e->alive = 1;
    e->jitter_angle = (float)(rand() % 628) / 100.0f;
    e->type = ENEMY_BASIC;
    e->max_health = BOUNTY_HEALTH_BASE + m->threat * BOUNTY_HEALTH_PER_THREAT;
    e->health = e->max_health;
    e->faction = FACTION_PIRATE;
    e->color = (SDL_Color){ 255, 60, 60, 255 };
    e->fleet = fleet_pick_line();
    e->art = fleet_pick_heavy((FleetArt)e->fleet);
    e->flashy = fleet_pick_flashy(3);   // a wanted name likes to be seen
    e->bounty_id = m->id;
}

void spawn_police(Enemy* e, float px, float py) {
    memset(e, 0, sizeof(*e));

    // They set out from the nearest port. If the player is far from it, they
    // arrive from that direction rather than from an unreachable start.
    int home = station_nearest(px, py);
    if (home < 0) home = 0;
    float dx = station_x(home) - px;
    float dy = station_y(home) - py;
    float distance = sqrtf(dx * dx + dy * dy);
    if (distance < 1.0f) { dx = 0.0f; dy = -1.0f; distance = 1.0f; }

    float approach = VIEW_WIDTH * 0.6f + SPAWN_MARGIN;
    if (distance < approach) approach = distance;

    e->x = px + (dx / distance) * approach;
    e->y = py + (dy / distance) * approach;

    e->angle = atan2f(py - e->y, px - e->x);
    e->speed = 0.5f + (float)(rand() % 70) / 100.0f;   // in line with pirate hulls
    e->last_shot_time = SDL_GetTicks();
    e->alive = 1;
    e->jitter_angle = (float)(rand() % 628) / 100.0f;
    e->type = ENEMY_BASIC;
    e->max_health = ENEMY_HEAVY_HEALTH;
    e->health = e->max_health;
    e->faction = FACTION_POLICE;
    // Each station's patrol flies one design in its own colour, so it's
    // recognisable on sight, and whose it is.
    const PoliceLook* look = fleet_police(home);
    e->color = look->color;
    e->fleet = look->fleet;
    e->art = fleet_hull_named(look->fleet, look->hull);
}


void spawn_enemies(Enemy enemies[], int count) {
    for (int i = 0; i < count; i++) {
        enemies[i].x = rand() % 1800 + 60;
        enemies[i].y = rand() % 1000 + 40;
        enemies[i].vx = 0;
        enemies[i].vy = 0;
        enemies[i].speed = 1.5f;
        enemies[i].last_shot_time = SDL_GetTicks();
        enemies[i].alive = 1;
        enemies[i].jitter_angle = (float)(rand() % 628) / 100.0f;
        enemies[i].max_health = ENEMY_BASIC_HEALTH;
        enemies[i].health = enemies[i].max_health;
        enemies[i].bounty_id = 0;
    }
}


