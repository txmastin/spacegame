#include "session.h"
#include "difficulty.h"
#include <math.h>
#include "spawn.h"

#define SPAWN_INTERVAL_BASE_MS  15000   /* a very quiet field near the port */
#define SPAWN_INTERVAL_MIN_MS    2000
#define ENEMIES_AT_LEVEL_ONE        1

/* The belt: sparse near the port, thickest in the mid ring where the mining is
   easy but the ore is ordinary, then thinning into deep space where rock is
   scarce, rich, and well defended. */
/* All of it, against the table: the field was thin enough to read as stars;
   this makes the belt feel like a belt (at most 0.25 * 2.5 of the target, well
   inside ASTEROID_COUNT). */
#define ASTEROID_PLENTY 2.5f
static const float ASTEROID_DENSITY[DIFFICULTY_MAX_LEVEL + 1] = {
    0.12f,          /* 0  home space: quiet, sparse, nothing precious */
    0.2f,
    0.25f,          /* 2  the thick of the belt */
    0.2f,
    0.14f,
    0.12f,
    0.1f,
    0.09f,
    0.08f,
    0.07f,
    0.06f,
    0.055f,
    0.05f           /* 12 deep space: little rock, but the best of it */
};

static float player_distance = 0.0f;

void difficulty_init(void) {
    player_distance = 0.0f;
}

int difficulty_level_at(float distance_from_station) {
    if (distance_from_station <= THREAT_SAFE_RADIUS) return 0;

    float beyond = distance_from_station - THREAT_SAFE_RADIUS;
    int level = (int)(beyond / THREAT_DISTANCE_PER_LEVEL);
    if (level > DIFFICULTY_MAX_LEVEL) level = DIFFICULTY_MAX_LEVEL;
    return level;
}

void difficulty_set_player_distance(float distance) {
    player_distance = (distance < 0.0f) ? 0.0f : distance;
}

float difficulty_player_distance(void) {
    return player_distance;
}

int difficulty_level(void) {
    return difficulty_level_at(player_distance);
}

float difficulty_distance_to_next_level(void) {
    if (difficulty_level() >= DIFFICULTY_MAX_LEVEL) return 0.0f;

    float next = THREAT_SAFE_RADIUS +
                 (float)(difficulty_level() + 1) * THREAT_DISTANCE_PER_LEVEL;
    return next - player_distance;
}

Uint32 difficulty_spawn_interval_ms(void) {
    // Spread the whole base..min span across the level range, so level 1 is
    // exactly the base interval and the top level is exactly the floor.
    int span = SPAWN_INTERVAL_BASE_MS - SPAWN_INTERVAL_MIN_MS;
    int steps = DIFFICULTY_MAX_LEVEL - 1;
    return (Uint32)(SPAWN_INTERVAL_BASE_MS - span * (difficulty_level() - 1) / steps);
}

float difficulty_asteroid_density_at(int level) {
    if (level < DIFFICULTY_MIN_LEVEL) level = DIFFICULTY_MIN_LEVEL;
    if (level > DIFFICULTY_MAX_LEVEL) level = DIFFICULTY_MAX_LEVEL;
    return ASTEROID_DENSITY[level] * ASTEROID_PLENTY;
}

float difficulty_asteroid_density(void) {
    return difficulty_asteroid_density_at(difficulty_level());
}

int difficulty_max_enemies(void) {
    int cap = ENEMIES_AT_LEVEL_ONE + (difficulty_level() - 1);
    if (cap > ENEMY_COUNT) cap = ENEMY_COUNT;
    return cap;
}

/* Split screen: how far out each player is: their threat (session.h). */
SESSION_STATE(difficulty, SESSION_VAR(player_distance))
