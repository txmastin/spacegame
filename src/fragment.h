#ifndef FRAGMENT_H
#define FRAGMENT_H

#include "entity.h"
#include "ore.h"

#define FRAGMENT_MAX_COUNT   160
#define FRAGMENT_LIFETIME_MS 30000   // debris drifts off after half a minute
#define FRAGMENT_PICKUP_RADIUS 26.0f // how close the hull must get to scoop one

void fragments_reset(Fragment fragments[], int count);

// Shatters `total_units` of ore into shards flung outward from (x, y),
// inheriting the rock's drift. Each shard carries a single ore, allocated in
// proportion to `composition`, so the debris shows what the rock was made of.
void fragments_burst(Fragment fragments[], int count,
                     float x, float y, float vx, float vy,
                     const int composition[ORE_COUNT], int total_units, Uint32 now);

// Drifts debris, expires what has sat too long, and collects anything the hull
// flies into. Limpet drones fetch ore separately, in limpet.c.
void fragments_update(Fragment fragments[], int count, PlayerShip* player,
                      Uint32 now);

int fragments_alive_count(const Fragment fragments[], int count);

#endif // FRAGMENT_H
