#include "fragment.h"
#include "vfx.h"
#include "cargo.h"

#include <math.h>

#ifndef M_PI
#define M_PI 3.1415926535
#endif
#include <stdlib.h>
#include <string.h>

#define PIECES_MAX        6
#define BURST_SPEED_MIN   0.35f
#define BURST_SPEED_MAX   1.10f
#define DRIFT_DAMPING     0.995f   // debris slowly coasts to a stop

void fragments_reset(Fragment fragments[], int count) {
    memset(fragments, 0, sizeof(Fragment) * (size_t)count);
}

int fragments_alive_count(const Fragment fragments[], int count) {
    int alive = 0;
    for (int i = 0; i < count; i++)
        if (fragments[i].alive) alive++;
    return alive;
}

// Index of a free slot, or -1 when the field is saturated.
static int find_free_slot(Fragment fragments[], int count) {
    for (int i = 0; i < count; i++)
        if (!fragments[i].alive) return i;
    return -1;
}

// Flings one shard of `ore` carrying `amount` units.
static void emit_shard(Fragment fragments[], int count, float x, float y,
                       float vx, float vy, OreType ore, int amount, Uint32 now) {
    int slot = find_free_slot(fragments, count);
    if (slot < 0 || amount <= 0) return;

    Fragment* f = &fragments[slot];
    float angle = (float)(rand() % 360) * (float)M_PI / 180.0f;
    float speed = BURST_SPEED_MIN +
                  (float)(rand() % 100) / 100.0f * (BURST_SPEED_MAX - BURST_SPEED_MIN);

    f->x = x;
    f->y = y;
    f->vx = vx + cosf(angle) * speed;
    f->vy = vy + sinf(angle) * speed;
    f->radius = 3.0f;
    f->ore = ore;
    f->amount = amount;
    f->alive = 1;
    f->spawn_time = now;
}

void fragments_burst(Fragment fragments[], int count,
                     float x, float y, float vx, float vy,
                     const int composition[ORE_COUNT], int total_units, Uint32 now) {
    if (total_units <= 0) return;

    // Split the yield by composition. Whole units only, with the shortfall from
    // rounding handed to the dominant ore so the rock is never worth less than
    // it should be.
    int assigned = 0;
    int per_ore[ORE_COUNT];

    for (int i = 0; i < ORE_COUNT; i++) {
        per_ore[i] = total_units * composition[i] / 100;
        assigned += per_ore[i];
    }
    per_ore[ore_dominant(composition)] += total_units - assigned;

    for (int i = 0; i < ORE_COUNT; i++) {
        if (per_ore[i] <= 0) continue;

        // Bigger veins break into more shards, so a rich rock scatters widely.
        int pieces = 1 + per_ore[i] / 8;
        if (pieces > PIECES_MAX) pieces = PIECES_MAX;

        int base = per_ore[i] / pieces;
        int extra = per_ore[i] % pieces;
        for (int p = 0; p < pieces; p++)
            emit_shard(fragments, count, x, y, vx, vy,
                       (OreType)i, base + (p < extra ? 1 : 0), now);
    }
}

void fragments_update(Fragment fragments[], int count, PlayerShip* player,
                      Uint32 now) {
    float px = player->x + player->width / 2.0f;
    float py = player->y + player->height / 2.0f;

    for (int i = 0; i < count; i++) {
        Fragment* f = &fragments[i];
        if (!f->alive) continue;

        if (now - f->spawn_time > FRAGMENT_LIFETIME_MS) {
            f->alive = 0;
            continue;
        }

        float dx = px - f->x;
        float dy = py - f->y;
        float dist = sqrtf(dx * dx + dy * dy);

        f->vx *= DRIFT_DAMPING;
        f->vy *= DRIFT_DAMPING;
        f->x += f->vx;
        f->y += f->vy;

        if (dist < FRAGMENT_PICKUP_RADIUS) {
            cargo_add(f->ore, f->amount);
            f->alive = 0;
            // A glint as it goes in; a burst of shards makes one, not dozens.
            static Uint32 last_glint = 0;
            if (now - last_glint > 120) {
                last_glint = now;
                vfx_spawn_moving(VFX_SPACE, VFX_GEM_PICKUP, f->x, f->y,
                                 player->vx * VFX_PER_FRAME, player->vy * VFX_PER_FRAME, 0.0f, 0.8f);
            }
        }
    }
}
