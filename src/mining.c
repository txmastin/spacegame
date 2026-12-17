#include "mining.h"
#include "npc.h"
#include "station.h"

#include <math.h>

// Distance along the ray at which it first enters a circle, or -1 for a miss.
// The direction is unit-length, so the result is in pixels.
static float ray_hits_circle(float ox, float oy, float dx, float dy,
                             float cx, float cy, float radius) {
    float lx = cx - ox;
    float ly = cy - oy;

    float tca = lx * dx + ly * dy;          // projection of the centre onto the ray
    float d2 = lx * lx + ly * ly - tca * tca;
    float r2 = radius * radius;
    if (d2 > r2) return -1.0f;              // ray passes it entirely

    float thc = sqrtf(r2 - d2);
    float near = tca - thc;
    float far = tca + thc;

    if (near >= 0.0f) return near;
    if (far >= 0.0f) return 0.0f;           // ship is sitting inside it
    return -1.0f;                           // it is behind us
}

// Straight-line gap from the ship to the edge of a circle, never negative.
static float edge_distance(float ox, float oy, float cx, float cy, float radius) {
    float lx = cx - ox;
    float ly = cy - oy;
    float d = sqrtf(lx * lx + ly * ly) - radius;
    return (d < 0.0f) ? 0.0f : d;
}

// Records a candidate if it is the closest thing found so far.
static void consider(MiningBeam* beam, float* nearest,
                     float distance, BeamHitKind kind, int index) {
    if (distance < 0.0f || distance > *nearest) return;

    *nearest = distance;
    beam->hit = 1;
    beam->kind = kind;
    beam->index = index;
}

// Auto-miner targeting: the closest rock in range regardless of where the ship
// points. Rock only -- automating the cutting must not automate the shooting.
MiningBeam mining_trace_auto(const PlayerShip* player,
                             const Asteroid asteroids[], int acount) {
    float ox = player->x + player->width / 2.0f;
    float oy = player->y + player->height / 2.0f;
    float range = player->mining_range;

    MiningBeam beam = { .hit = 0, .kind = BEAM_HIT_NONE, .index = -1,
                        .end_x = ox, .end_y = oy };
    float nearest = range;

    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;
        consider(&beam, &nearest,
                 edge_distance(ox, oy, asteroids[i].x, asteroids[i].y, asteroids[i].radius),
                 BEAM_HIT_ASTEROID, i);
    }

    if (beam.hit) {
        float lx = asteroids[beam.index].x - ox;
        float ly = asteroids[beam.index].y - oy;
        float length = sqrtf(lx * lx + ly * ly);
        if (length < 0.01f) length = 0.01f;

        beam.end_x = ox + (lx / length) * nearest;
        beam.end_y = oy + (ly / length) * nearest;
    }
    return beam;
}

MiningBeam mining_trace_aimed(const PlayerShip* player,
                              const Asteroid asteroids[], int acount,
                              const Enemy enemies[], int ecount,
                              const NpcMiner miners[], int ncount) {
    float ox = player->x + player->width / 2.0f;
    float oy = player->y + player->height / 2.0f;
    float range = player->mining_range;

    float dx = cosf(player->angle);
    float dy = sinf(player->angle);

    MiningBeam beam = {
        .hit = 0,
        .kind = BEAM_HIT_NONE,
        .index = -1,
        .end_x = ox + dx * range,
        .end_y = oy + dy * range
    };

    float nearest = range;
    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;
        consider(&beam, &nearest,
                 ray_hits_circle(ox, oy, dx, dy, asteroids[i].x, asteroids[i].y,
                                 asteroids[i].radius),
                 BEAM_HIT_ASTEROID, i);
    }
    for (int i = 0; i < ecount; i++) {
        if (!enemies[i].alive) continue;
        consider(&beam, &nearest,
                 ray_hits_circle(ox, oy, dx, dy, enemies[i].x, enemies[i].y,
                                 ENEMY_HIT_RADIUS),
                 BEAM_HIT_ENEMY, i);
    }
    for (int i = 0; i < ncount; i++) {
        if (!miners[i].alive) continue;
        consider(&beam, &nearest,
                 ray_hits_circle(ox, oy, dx, dy, miners[i].x, miners[i].y,
                                 ENEMY_HIT_RADIUS),
                 BEAM_HIT_NPC, i);
    }
    for (int s = 0; s < station_count(); s++)
        if (station_is_alive(s))
            consider(&beam, &nearest,
                     ray_hits_circle(ox, oy, dx, dy, station_x(s), station_y(s), STATION_RADIUS),
                     BEAM_HIT_STATION, s);

    if (beam.hit) {
        beam.end_x = ox + dx * nearest;
        beam.end_y = oy + dy * nearest;
    }
    return beam;
}
