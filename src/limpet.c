#include "limpet.h"
#include "cargo.h"

#include <math.h>
#include <string.h>

#define LIMPET_SPEED        2.6f
#define LIMPET_GRAB_RADIUS  9.0f
#define LIMPET_DOCK_RADIUS 18.0f

void limpets_reset(Limpet limpets[], int count) {
    memset(limpets, 0, sizeof(Limpet) * (size_t)count);
    for (int i = 0; i < count; i++) {
        limpets[i].state = LIMPET_IDLE;
        limpets[i].target = -1;
    }
}

// True when another drone has already claimed this piece of ore.
static int already_claimed(const Limpet limpets[], int count, int self, int fragment) {
    for (int i = 0; i < count; i++) {
        if (i == self) continue;
        if (limpets[i].state == LIMPET_OUTBOUND && limpets[i].target == fragment)
            return 1;
    }
    return 0;
}

// Moves at a fixed speed toward a point; returns the distance that remained.
static float fly_toward(Limpet* drone, float tx, float ty) {
    float dx = tx - drone->x;
    float dy = ty - drone->y;
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < 0.001f) return dist;

    float step = (dist < LIMPET_SPEED) ? dist : LIMPET_SPEED;
    drone->x += (dx / dist) * step;
    drone->y += (dy / dist) * step;
    return dist;
}

void limpets_update(Limpet limpets[], int count, int active,
                    PlayerShip* player, Fragment fragments[], int fcount,
                    float range) {
    float px = player->x + player->width / 2.0f;
    float py = player->y + player->height / 2.0f;

    for (int i = 0; i < count; i++) {
        Limpet* drone = &limpets[i];

        // Drones beyond the fitted count are stowed, dropping any load.
        if (i >= active) {
            drone->state = LIMPET_IDLE;
            drone->target = -1;
            drone->cargo_amount = 0;
            drone->x = px;
            drone->y = py;
            continue;
        }

        switch (drone->state) {
            case LIMPET_IDLE: {
                drone->x = px;   // rides along until it has somewhere to be
                drone->y = py;

                int best = -1;
                float best_dist = range;
                for (int f = 0; f < fcount; f++) {
                    if (!fragments[f].alive) continue;
                    if (already_claimed(limpets, count, i, f)) continue;

                    float dx = fragments[f].x - px;
                    float dy = fragments[f].y - py;
                    float dist = sqrtf(dx * dx + dy * dy);
                    if (dist > best_dist) continue;

                    best_dist = dist;
                    best = f;
                }

                if (best >= 0) {
                    drone->target = best;
                    drone->state = LIMPET_OUTBOUND;
                }
                break;
            }

            case LIMPET_OUTBOUND: {
                // The ore may have been scooped by the ship or timed out.
                if (drone->target < 0 || drone->target >= fcount ||
                    !fragments[drone->target].alive) {
                    drone->target = -1;
                    drone->state = LIMPET_RETURNING;
                    break;
                }

                Fragment* ore = &fragments[drone->target];
                if (fly_toward(drone, ore->x, ore->y) <= LIMPET_GRAB_RADIUS) {
                    drone->cargo_ore = ore->ore;
                    drone->cargo_amount = ore->amount;
                    ore->alive = 0;
                    drone->target = -1;
                    drone->state = LIMPET_RETURNING;
                }
                break;
            }

            case LIMPET_RETURNING: {
                if (fly_toward(drone, px, py) <= LIMPET_DOCK_RADIUS) {
                    if (drone->cargo_amount > 0) {
                        cargo_add(drone->cargo_ore, drone->cargo_amount);
                        drone->cargo_amount = 0;
                    }
                    drone->state = LIMPET_IDLE;
                }
                break;
            }
        }
    }
}
