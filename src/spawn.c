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

/* A random direction, every way equally likely: an even height, an even
   turn about it. */
void spawn_direction(float* dx, float* dy, float* dz) {
    float h = frand() * 2.0f - 1.0f, ring = sqrtf(1.0f - h * h);
    float a = frand() * 2.0f * (float)M_PI;
    *dx = cosf(a) * ring;
    *dy = sinf(a) * ring;
    *dz = h;
}

// Fills in the size, shape and drift shared by every rock.
/* A rock's size, from pebbles to the odd giant that dwarfs a ship: mostly
   small and middling, now and then big, rarely huge -- spread evenly in
   scale within each band, so the belt never looks like one size of rock. */
static float rock_size(void) {
    static const struct { float share, lo, hi; } BANDS[] = {
        { 0.38f,   8.0f,  20.0f },   // pebbles
        { 0.36f,  20.0f,  45.0f },   // the common run
        { 0.18f,  45.0f,  90.0f },   // big
        { 0.06f,  90.0f, 160.0f },   // boulders the size of a frigate
        { 0.02f, 160.0f, 260.0f },   // giants
    };
    float roll = frand(), at = 0.0f;
    for (int i = 0; i < (int)(sizeof(BANDS) / sizeof(BANDS[0])); i++) {
        at += BANDS[i].share;
        if (roll < at || i == (int)(sizeof(BANDS) / sizeof(BANDS[0])) - 1)
            return BANDS[i].lo * powf(BANDS[i].hi / BANDS[i].lo, frand());
    }
    return 30.0f;
}

static void init_asteroid_body(Asteroid* a) {
    a->radius = rock_size();
    generate_asteroid_outline(a);

    float dx, dy, dz;
    spawn_direction(&dx, &dy, &dz);
    // The small ones skitter, the big ones barely move.
    float pace = 30.0f / (a->radius + 10.0f);
    if (pace > 1.2f) pace = 1.2f;
    float speed = 0.05f + frand() * 0.6f * pace;
    a->vx = dx * speed;
    a->vy = dy * speed;
    a->vz = dz * speed;

    a->dominant_ore = ore_roll_composition(a->composition, threat_here(a->x, a->y));

    // Richer rock is tougher rock: cutting platinum is a real commitment.
    // Bigger is more to cut, but a giant is a long job, not an endless one.
    int base_hits = a->radius <= 50.0f ? (int)a->radius / 6 : 8 + (int)(a->radius - 50.0f) / 15;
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

/* The field is a ball about the ship, seen from the cockpit out to its fog. */
float spawn_field_radius(void)  { return ASTEROID_FIELD_RADIUS; }
float spawn_rock_min(void)      { return ASTEROID_SPAWN_MIN; }
float spawn_rock_despawn(void)  { return DESPAWN_ASTEROID_RADIUS; }
float spawn_enemy_despawn(void) { return DESPAWN_ENEMY_RADIUS; }
float spawn_ship_ring(void)     { return 7000.0f + frand() * 450.0f; }   // past the fog
int   spawn_rock_target(void)   { return ASTEROID_TARGET; }

void spawn_asteroid(Asteroid* a, float px, float py, float pz, float vx, float vy, float vz) {
    float dx, dy, dz;
    spawn_direction(&dx, &dy, &dz);

    // Most new rock appears in the half of the sky the ship is heading into, so
    // the field stays ahead of it. The rest fills in around and behind.
    float speed = sqrtf(vx * vx + vy * vy + vz * vz);
    if (speed > 0.25f && frand() < 0.75f) {
        float along = (dx * vx + dy * vy + dz * vz) / speed;
        if (along < 0.0f) { dx = -dx; dy = -dy; dz = -dz; }
    }

    float distance = spawn_rock_min() + frand() * (spawn_field_radius() - spawn_rock_min());

    a->x = px + dx * distance;
    a->y = py + dy * distance;
    a->z = pz + dz * distance;
    init_asteroid_body(a);
}

void spawn_asteroids(Asteroid asteroids[], int count, float px, float py, float pz) {
    srand((unsigned int)time(NULL));

    for (int i = 0; i < count; i++) {
        // Even coverage of the ball needs cube-root-distributed radii; a flat
        // random radius would bunch everything around the ship.
        float dx, dy, dz;
        spawn_direction(&dx, &dy, &dz);
        float distance = ASTEROID_CLEAR_RADIUS +
                         cbrtf(frand()) * (spawn_field_radius() - ASTEROID_CLEAR_RADIUS);

        asteroids[i].x = px + dx * distance;
        asteroids[i].y = py + dy * distance;
        asteroids[i].z = pz + dz * distance;
        init_asteroid_body(&asteroids[i]);
    }
}

static const PirateRank RANKS[PIRATE_RANK_MAX] = {
    //  hull  shield  dmg  fire  handling  pay
    { 1.0f, 0.40f, 14, 700, 0.00f, 1.0f },
    { 1.5f, 0.55f, 19, 620, 0.10f, 1.5f },
    { 2.1f, 0.70f, 25, 540, 0.20f, 2.2f },
    { 2.8f, 0.85f, 32, 470, 0.30f, 3.0f },
    { 3.5f, 1.00f, 40, 400, 0.40f, 4.0f },
};

const PirateRank* pirate_rank(int rank) {
    if (rank < 1) rank = 1;
    if (rank > PIRATE_RANK_MAX) rank = PIRATE_RANK_MAX;
    return &RANKS[rank - 1];
}

/* Centred on a rank that climbs from 1 at the first threat level to 5 at the
   last, give or take one: near the port nearly all are 1s, a few 2s; out at
   the edge, 5s with some 4s. */
int pirate_rank_roll(int threat_level) {
    if (threat_level < 1) threat_level = 1;
    if (threat_level > DIFFICULTY_MAX_LEVEL) threat_level = DIFFICULTY_MAX_LEVEL;
    float centre = 1.0f + (float)(threat_level - 1) * (PIRATE_RANK_MAX - 1) / (DIFFICULTY_MAX_LEVEL - 1);
    float spread = (frand() + frand() - 1.0f) * 1.2f;
    int rank = (int)floorf(centre + spread + 0.5f);
    if (rank < 1) rank = 1;
    if (rank > PIRATE_RANK_MAX) rank = PIRATE_RANK_MAX;
    return rank;
}

static int clamp_level(int L) { return L < 1 ? 1 : L > DIFFICULTY_MAX_LEVEL ? DIFFICULTY_MAX_LEVEL : L; }
float pirate_threat_hull(int threat_level)   { return 1.0f + 0.10f * (clamp_level(threat_level) - 1); }
float pirate_threat_damage(int threat_level) { return 1.0f + 0.05f * (clamp_level(threat_level) - 1); }

void spawn_enemy(Enemy* e, float px, float py, float pz) {
    // In from past the fog, any way round, drifting in toward you.
    float dx, dy, dz, d = spawn_ship_ring();
    spawn_direction(&dx, &dy, &dz);
    e->x = px + dx * d;
    e->y = py + dy * d;
    e->z = pz + dz * d;
    e->vx = -dx * 0.4f;
    e->vy = -dy * 0.4f;
    e->vz = -dz * 0.4f;
    e->angle = atan2f(-dy, -dx);
    e->pitch = asinf(-dz);
    e->speed = 0.2f + ((float)(rand() % 100) / 100.0f);
    e->last_shot_time = SDL_GetTicks();
    e->alive = 1;
    e->jitter_angle = (float)(rand() % 628) / 100.0f;
    // Everyone arrives under control; a quarter fly the heavier hulls.
    e->type = ENEMY_BASIC;
    e->spin = 0.0f;
    e->bounty_id = 0;
    int heavy = rand() % 4 == 0;

    // How dangerous: likelier worse the further out it works.
    e->rank = pirate_rank_roll(difficulty_level());
    const PirateRank* rk = pirate_rank(e->rank);
    e->speed += rk->handling;
    // The crew's rank, and on top the further out the tougher (a tenth more a level).
    e->max_health = (int)((heavy ? ENEMY_HEAVY_HEALTH : ENEMY_BASIC_HEALTH) * rk->hull *
                          pirate_threat_hull(difficulty_level()));
    e->health = e->max_health;
    e->max_shield = e->shield = (int)(e->max_health * rk->shield_share);
    e->shield_seen = 0;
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
    // A wanted name ranks a step above the crews it works among.
    e->rank = pirate_rank_roll(m->threat) + 1;
    if (e->rank > PIRATE_RANK_MAX) e->rank = PIRATE_RANK_MAX;
    e->speed += pirate_rank(e->rank)->handling;
    e->max_shield = e->shield = (int)(e->max_health * pirate_rank(e->rank)->shield_share);
    e->shield_seen = 0;
    e->faction = FACTION_PIRATE;
    e->color = (SDL_Color){ 255, 60, 60, 255 };
    e->fleet = fleet_pick_line();
    e->art = fleet_pick_heavy((FleetArt)e->fleet);
    e->flashy = fleet_pick_flashy(3);   // a wanted name likes to be seen
    e->bounty_id = m->id;
}

void spawn_police(Enemy* e, float px, float py, float pz) {
    memset(e, 0, sizeof(*e));

    // They set out from the nearest port. If the player is far from it, they
    // arrive from that direction rather than from an unreachable start.
    int home = station_nearest(px, py);
    if (home < 0) home = 0;
    float dx = station_x(home) - px;
    float dy = station_y(home) - py;
    float dz = 0.0f - pz;                  // ports sit at height 0
    float distance = sqrtf(dx * dx + dy * dy + dz * dz);
    if (distance < 1.0f) { dx = 0.0f; dy = -1.0f; dz = 0.0f; distance = 1.0f; }

    float approach = spawn_ship_ring();
    if (distance < approach) approach = distance;

    e->x = px + (dx / distance) * approach;
    e->y = py + (dy / distance) * approach;
    e->z = pz + (dz / distance) * approach;

    e->angle = atan2f(-dy, -dx);
    e->pitch = asinf(-dz / distance);
    e->speed = 0.5f + (float)(rand() % 70) / 100.0f;   // in line with pirate hulls
    e->last_shot_time = SDL_GetTicks();
    e->alive = 1;
    e->jitter_angle = (float)(rand() % 628) / 100.0f;
    e->type = ENEMY_BASIC;
    e->max_health = ENEMY_HEAVY_HEALTH;
    e->health = e->max_health;
    e->max_shield = e->shield = (int)(e->max_health * POLICE_SHIELD_SHARE);
    e->shield_seen = 0;
    e->faction = FACTION_POLICE;
    // Each station's patrol flies one design in its own colour, so it's
    // recognisable on sight, and whose it is.
    const PoliceLook* look = fleet_police(home);
    e->color = look->color;
    e->fleet = look->fleet;
    e->art = fleet_hull_named(look->fleet, look->hull);
}



