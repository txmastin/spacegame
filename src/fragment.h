#ifndef FRAGMENT_H
#define FRAGMENT_H

#include "entity.h"
#include "ore.h"

#define FRAGMENT_MAX_COUNT   160
#define FRAGMENT_LIFETIME_MS 30000   // debris drifts off after half a minute
#define FRAGMENT_PICKUP_RADIUS 26.0f // how close the hull must get to scoop one
#define FRAGMENT_SCOOP_PULL   100.0f // the scoop's magnet reaches this far, weakly at the edge

void fragments_reset(Fragment fragments[], int count);

// Shatters `total_units` of ore into shards flung outward from (x, y),
// inheriting the rock's drift. Each shard carries a single ore, allocated in
// proportion to `composition`, so the debris shows what the rock was made of.
void fragments_burst(Fragment fragments[], int count,
                     float x, float y, float z, float vx, float vy, float vz,
                     const int composition[ORE_COUNT], int total_units, Uint32 now);

// Drifts debris, expires what has sat too long, and collects anything the hull
// flies into. Rover drones fetch ore separately, in rover.c.
void fragments_update(Fragment fragments[], int count, PlayerShip* player,
                      Uint32 now);

int fragments_alive_count(const Fragment fragments[], int count);

/* What was just scooped, for the cockpit to call out: a short list, newest
   first. A second scoop of the same ore soon after adds to its line. */
#define PICKUP_FEED_MAX 4
#define PICKUP_SHOW_MS  2600
typedef struct { int ore, amount; Uint32 at; int by_drone; } Pickup;
// A piece turned away, the hold full: said on the HUD for a moment (cockpit.c).
void fragments_note_hold_full(void);
int  fragments_hold_full_recently(Uint32 now);
void fragments_note_pickup(int ore, int amount, int by_drone);
int  fragments_pickups(Pickup out[PICKUP_FEED_MAX], Uint32 now);   // still showing, newest first

#endif // FRAGMENT_H
