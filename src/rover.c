#include "rover.h"
#include "fragment.h"
#include "cargo.h"

#include <math.h>
#include <string.h>

#define ROVER_SPEED        3.4f
#define ROVER_GRAB_RADIUS  9.0f
#define ROVER_DOCK_RADIUS 18.0f

void rovers_reset(Rover rovers[], int count) {
    memset(rovers, 0, sizeof(Rover) * (size_t)count);
    for (int i = 0; i < count; i++) {
        rovers[i].state = ROVER_IDLE;
        rovers[i].target = -1;
    }
}

// True when another drone has already claimed this piece of ore.
static int already_claimed(const Rover rovers[], int count, int self, int fragment) {
    for (int i = 0; i < count; i++) {
        if (i == self) continue;
        if (rovers[i].state == ROVER_OUTBOUND && rovers[i].target == fragment)
            return 1;
    }
    return 0;
}

// Moves at a fixed speed toward a point; returns the distance that remained.
static float fly_toward(Rover* drone, float tx, float ty, float tz) {
    float dx = tx - drone->x;
    float dy = ty - drone->y;
    float dz = tz - drone->z;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    if (dist < 0.001f) return dist;

    float step = (dist < ROVER_SPEED) ? dist : ROVER_SPEED;
    drone->x += (dx / dist) * step;
    drone->y += (dy / dist) * step;
    drone->z += (dz / dist) * step;
    return dist;
}

void rovers_update(Rover rovers[], int count, int active,
                    PlayerShip* player, Fragment fragments[], int fcount,
                    float range) {
    float px = player->x + player->width / 2.0f;
    float py = player->y + player->height / 2.0f;
    float pz = player->z;

    for (int i = 0; i < count; i++) {
        Rover* drone = &rovers[i];

        // Drones beyond the fitted count are stowed, dropping any load.
        if (i >= active) {
            drone->state = ROVER_IDLE;
            drone->target = -1;
            drone->cargo_amount = 0;
            drone->x = px;
            drone->y = py;
            drone->z = pz;
            continue;
        }

        switch (drone->state) {
            case ROVER_IDLE: {
                drone->x = px;   // rides along until it has somewhere to be
                drone->y = py;
                drone->z = pz;

                int best = -1;
                float best_dist = range;
                for (int f = 0; f < fcount; f++) {
                    if (!fragments[f].alive) continue;
                    if (already_claimed(rovers, count, i, f)) continue;

                    float dx = fragments[f].x - px;
                    float dy = fragments[f].y - py;
                    float dz = fragments[f].z - pz;
                    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
                    if (dist > best_dist) continue;

                    best_dist = dist;
                    best = f;
                }

                if (best >= 0) {
                    drone->target = best;
                    drone->state = ROVER_OUTBOUND;
                }
                break;
            }

            case ROVER_OUTBOUND: {
                // The ore may have been scooped by the ship or timed out.
                if (drone->target < 0 || drone->target >= fcount ||
                    !fragments[drone->target].alive) {
                    drone->target = -1;
                    drone->state = ROVER_RETURNING;
                    break;
                }

                Fragment* ore = &fragments[drone->target];
                if (fly_toward(drone, ore->x, ore->y, ore->z) <= ROVER_GRAB_RADIUS) {
                    drone->cargo_ore = ore->ore;
                    drone->cargo_amount = ore->amount;
                    ore->alive = 0;
                    drone->target = -1;
                    drone->state = ROVER_RETURNING;
                }
                break;
            }

            case ROVER_RETURNING: {
                if (fly_toward(drone, px, py, pz) <= ROVER_DOCK_RADIUS) {
                    if (drone->cargo_amount > 0) {
                        // What fits; with the hold full it waits, loaded, by the ship.
                        int take = drone->cargo_amount < cargo_room() ? drone->cargo_amount : cargo_room();
                        if (take <= 0) { fragments_note_hold_full(); break; }
                        cargo_add_raw(drone->cargo_ore, take);
                        fragments_note_pickup(drone->cargo_ore, take, 1);
                        drone->cargo_amount -= take;
                        if (drone->cargo_amount > 0) break;
                    }
                    drone->state = ROVER_IDLE;
                }
                break;
            }
        }
    }
}
