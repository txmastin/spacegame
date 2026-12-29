#include "mining.h"
#include "npc.h"
#include "station.h"
#include "camera.h"

#include <math.h>

// Distance along the ray at which it first enters a ball, or -1 for a miss.
// The direction is unit-length, so the result is in world units.
static float ray_hits_ball(Vec3 o, Vec3 d, float cx, float cy, float cz, float radius) {
    Vec3 l = v3sub(v3(cx, cy, cz), o);
    float tca = v3dot(l, d);                // projection of the centre onto the ray
    float d2 = v3dot(l, l) - tca * tca;
    float r2 = radius * radius;
    if (d2 > r2) return -1.0f;              // ray passes it entirely

    float thc = sqrtf(r2 - d2);
    float near = tca - thc;
    float far = tca + thc;

    if (near >= 0.0f) return near;
    if (far >= 0.0f) return 0.0f;           // ship is sitting inside it
    return -1.0f;                           // it is behind us
}

// Straight-line gap from the ship to the skin of a ball, never negative.
static float edge_distance(Vec3 o, float cx, float cy, float cz, float radius) {
    float d = dist3(o.x, o.y, o.z, cx, cy, cz) - radius;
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

static Vec3 hull_middle(const PlayerShip* player) {
    return v3(player->x + player->width / 2.0f, player->y + player->height / 2.0f, player->z);
}

// Auto-miner targeting: the closest rock in range regardless of where the ship
// points. Rock only -- automating the cutting must not automate the shooting.
MiningBeam mining_trace_auto(const PlayerShip* player,
                             const Asteroid asteroids[], int acount) {
    Vec3 o = hull_middle(player);
    float range = player->mining_range;

    MiningBeam beam = { .hit = 0, .kind = BEAM_HIT_NONE, .index = -1,
                        .end_x = o.x, .end_y = o.y, .end_z = o.z };
    float nearest = range;

    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;
        consider(&beam, &nearest,
                 edge_distance(o, asteroids[i].x, asteroids[i].y, asteroids[i].z, ROCK_HIT(asteroids[i].radius)),
                 BEAM_HIT_ASTEROID, i);
    }

    if (beam.hit) {
        const Asteroid* a = &asteroids[beam.index];
        Vec3 dir = v3norm(v3sub(v3(a->x, a->y, a->z), o));
        beam.end_x = o.x + dir.x * nearest;
        beam.end_y = o.y + dir.y * nearest;
        beam.end_z = o.z + dir.z * nearest;
    }
    return beam;
}

MiningBeam mining_trace_aimed(const PlayerShip* player,
                              const Asteroid asteroids[], int acount,
                              const Enemy enemies[], int ecount,
                              const NpcMiner miners[], int ncount) {
    // From your eye, down the nose: so it meets what is under the gunsight.
    Vec3 o = v3add(hull_middle(player), v3scale(player->up, CAMERA_EYE_UP));
    Vec3 d = player->fwd;
    float range = player->mining_range;

    MiningBeam beam = {
        .hit = 0,
        .kind = BEAM_HIT_NONE,
        .index = -1,
        .end_x = o.x + d.x * range,
        .end_y = o.y + d.y * range,
        .end_z = o.z + d.z * range
    };

    float nearest = range;
    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;
        consider(&beam, &nearest,
                 ray_hits_ball(o, d, asteroids[i].x, asteroids[i].y, asteroids[i].z, ROCK_HIT(asteroids[i].radius)),
                 BEAM_HIT_ASTEROID, i);
    }
    for (int i = 0; i < ecount; i++) {
        if (!enemies[i].alive) continue;
        consider(&beam, &nearest,
                 ray_hits_ball(o, d, enemies[i].x, enemies[i].y, enemies[i].z, ENEMY_HIT_RADIUS),
                 BEAM_HIT_ENEMY, i);
    }
    for (int i = 0; i < ncount; i++) {
        if (!miners[i].alive) continue;
        consider(&beam, &nearest,
                 ray_hits_ball(o, d, miners[i].x, miners[i].y, miners[i].z, ENEMY_HIT_RADIUS),
                 BEAM_HIT_NPC, i);
    }
    for (int s = 0; s < station_count(); s++)
        if (station_is_alive(s))
            consider(&beam, &nearest,
                     ray_hits_ball(o, d, station_x(s), station_y(s), 0.0f, STATION_RADIUS),
                     BEAM_HIT_STATION, s);

    if (beam.hit) {
        beam.end_x = o.x + d.x * nearest;
        beam.end_y = o.y + d.y * nearest;
        beam.end_z = o.z + d.z * nearest;
    }
    return beam;
}
