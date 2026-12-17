#ifndef LIMPET_H
#define LIMPET_H

#include "entity.h"
#include "ore.h"

#define LIMPET_MAX_DRONES 4

typedef enum {
    LIMPET_IDLE,        // riding on the hull, looking for work
    LIMPET_OUTBOUND,    // flying out to a claimed piece of ore
    LIMPET_RETURNING    // ferrying it home (cargo 0 if the piece got away)
} LimpetState;

typedef struct {
    float x, y;
    LimpetState state;
    int target;   // fragment index while outbound, else -1
    OreType cargo_ore;
    int cargo_amount;   // units aboard while returning
} Limpet;

void limpets_reset(Limpet limpets[], int count);

// Flies `active` drones: claim a fragment, fetch it, carry it back to the hull.
// Ore is only banked on delivery, so a drone shot down mid-run loses its load.
void limpets_update(Limpet limpets[], int count, int active,
                    PlayerShip* player, Fragment fragments[], int fcount,
                    float range);

#endif // LIMPET_H
