#include "field.h"
#include "fragment.h"
#include "camera.h"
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
static void emit_shard(Fragment fragments[], int count, float x, float y, float z,
                       float vx, float vy, float vz, OreType ore, int amount, Uint32 now) {
    int slot = find_free_slot(fragments, count);
    if (slot < 0 || amount <= 0) return;

    Fragment* f = &fragments[slot];
    // Flung off in any direction: an even height, an even turn about it.
    float angle = (float)(rand() % 360) * (float)M_PI / 180.0f;
    float h = (float)(rand() % 2001) / 1000.0f - 1.0f, ring = sqrtf(1.0f - h * h);
    float speed = BURST_SPEED_MIN +
                  (float)(rand() % 100) / 100.0f * (BURST_SPEED_MAX - BURST_SPEED_MIN);

    f->x = x;
    f->y = y;
    f->z = z;
    f->vx = vx + cosf(angle) * ring * speed;
    f->vy = vy + sinf(angle) * ring * speed;
    f->vz = vz + h * speed;
    f->radius = 3.0f;
    f->ore = ore;
    f->amount = amount;
    f->alive = 1;
    f->spawn_time = now;
}

void fragments_burst(Fragment fragments[], int count,
                     float x, float y, float z, float vx, float vy, float vz,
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
            emit_shard(fragments, count, x, y, z, vx, vy, vz,
                       (OreType)i, base + (p < extra ? 1 : 0), now);
    }
}

static Pickup feed[PICKUP_FEED_MAX];

static Uint32 hold_full_at = 0;
void fragments_note_hold_full(void) { hold_full_at = SDL_GetTicks() | 1; }
int  fragments_hold_full_recently(Uint32 now) { return hold_full_at && now - hold_full_at < 1500; }

void fragments_note_pickup(int ore, int amount, int by_drone) {
    Uint32 now = SDL_GetTicks();
    if (amount <= 0) return;
    if (feed[0].amount > 0 && feed[0].ore == ore && feed[0].by_drone == by_drone &&
        now - feed[0].at < PICKUP_SHOW_MS) {
        feed[0].amount += amount;
        feed[0].at = now;
        return;
    }
    memmove(&feed[1], &feed[0], sizeof(Pickup) * (PICKUP_FEED_MAX - 1));
    feed[0] = (Pickup){ ore, amount, now, by_drone };
}

int fragments_pickups(Pickup out[PICKUP_FEED_MAX], Uint32 now) {
    int n = 0;
    for (int i = 0; i < PICKUP_FEED_MAX; i++)
        if (feed[i].amount > 0 && now - feed[i].at < PICKUP_SHOW_MS) out[n++] = feed[i];
    return n;
}

void fragments_update(Fragment fragments[], int count, PlayerShip* player,
                      Uint32 now) {
    float px = player->x + player->width / 2.0f;
    float py = player->y + player->height / 2.0f;
    float pz = player->z;

    for (int i = 0; i < count; i++) {
        Fragment* f = &fragments[i];
        if (!f->alive) continue;

        // Split screen: the first pass ages and moves it; every ship's draws it in.
        int first = field_pass_first();
        if (first && now - f->spawn_time > FRAGMENT_LIFETIME_MS) {
            f->alive = 0;
            continue;
        }

        float dx = px - f->x;
        float dy = py - f->y;
        float dz = pz - f->z;
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);

        if (first) {
            f->vx *= DRIFT_DAMPING;
            f->vy *= DRIFT_DAMPING;
            f->vz *= DRIFT_DAMPING;
        }
        /* The scoop's magnet: what is near is drawn in, gently at the edge of
           its reach and firmly close by. It steers the piece toward a closing
           speed measured from the ship's own, so a piece still comes in while
           you fly past it -- not chasing where you were. */
        if (dist < FRAGMENT_SCOOP_PULL && dist > 0.01f) {
            float near = 1.0f - dist / FRAGMENT_SCOOP_PULL;   // 0 at the edge, 1 at the hull
            float closing = 0.6f + 3.4f * near;               // units a frame, toward you
            float grip = 0.015f + 0.10f * near * near;        // how hard it is steered there
            float want_x = player->vx + dx / dist * closing;
            float want_y = player->vy + dy / dist * closing;
            float want_z = player->vz + dz / dist * closing;
            f->vx += (want_x - f->vx) * grip;
            f->vy += (want_y - f->vy) * grip;
            f->vz += (want_z - f->vz) * grip;
        }
        if (field_pass() == field_ship_count() - 1 || field_ship_count() <= 1) {   // moved once, by the last
            f->x += f->vx;
            f->y += f->vy;
            f->z += f->vz;
        }

        if (dist < FRAGMENT_PICKUP_RADIUS) {
            // Straight from the rock, as much as the hold has room for; the rest stays out here.
            int take = f->amount < cargo_room() ? f->amount : cargo_room();
            if (take <= 0) { fragments_note_hold_full(); continue; }
            cargo_add_raw(f->ore, take);
            fragments_note_pickup(f->ore, take, 0);
            f->amount -= take;
            if (f->amount <= 0) f->alive = 0;
        }
    }
}
