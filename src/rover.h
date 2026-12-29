#ifndef ROVER_H
#define ROVER_H

#include "entity.h"
#include "ore.h"

#define ROVER_MAX_DRONES 4

typedef enum {
    ROVER_IDLE,        // riding on the hull, looking for work
    ROVER_OUTBOUND,    // flying out to a claimed piece of ore
    ROVER_RETURNING    // ferrying it home (cargo 0 if the piece got away)
} RoverState;

typedef struct {
    float x, y, z;
    RoverState state;
    int target;   // fragment index while outbound, else -1
    OreType cargo_ore;
    int cargo_amount;   // units aboard while returning
} Rover;

void rovers_reset(Rover rovers[], int count);

// Flies `active` drones: claim a fragment, fetch it, carry it back to the hull.
// Ore is only banked on delivery, so a drone shot down mid-run loses its load.
void rovers_update(Rover rovers[], int count, int active,
                    PlayerShip* player, Fragment fragments[], int fcount,
                    float range);

#endif // ROVER_H
