#ifndef BAY_H
#define BAY_H

#include "ship.h"

/* What is parked on each landing pad of the hangar bay. Your ships take the
   first pads, in fleet order; the rest hold a changing few of other people's,
   different each day and at each station. Big ships (battlecruisers and
   up) go on the bay's large pads. Nothing here is saved: it is all worked out
   from the fleet, the station and the day. */

typedef enum { BERTH_EMPTY, BERTH_YOURS, BERTH_VISITOR } BerthKind;

typedef struct {
    BerthKind   kind;
    int         first;      // the pad the ship is listed under (its left one)
    int         span;       // always 1 now (big ships have large pads of their own)
    int         fleet;      // yours: the fleet index
    int         active;     // yours: the one you fly
    SpriteSheet art;        // the hull, nose up
    int         flashy;     // a visitor in bright paint, as it came (rare)
    char        label[48];  // "Your Scout" / "A Nairan frigate"
} BerthShip;

// What is on this pad.
void bay_berth(int berth, BerthShip* out);

// The pad your ship is on (its first), or -1.
int bay_berth_of_fleet(int fleet);

// The ship covering this tile, as the first pad it is listed under, or -1.
int bay_berth_at(int x, int y);

#endif // BAY_H
