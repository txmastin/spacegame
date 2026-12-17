#ifndef FLEETART_H
#define FLEETART_H

#include "ship.h"   /* SpriteSheet */

/* Who flies what. Each pack in assets/ is one faction's line of hulls, so the
   art alone says who is coming at you: the player and the local prospectors fly
   Kla'ed, pirates fly Nairan, and the Port Authority flies Nautolan.

   Hulls are listed lightest first. The two capital designs in each pack are
   left out for now: an enemy's hit radius is fixed, and a 128px hull drawn over
   a 16px circle would promise a target that is not there. */
typedef enum {
    FLEET_KLAED,      // local traffic, and the player
    FLEET_NAIRAN,     // pirates
    FLEET_NAUTOLAN,   // the Port Authority
    FLEET_ART_COUNT
} FleetArt;

typedef struct {
    const char* name;
    SpriteSheet sheet;
    float       scale;
} FleetHull;

/* What a faction shoots with. The player's guns come from the hull in the
   shipyard; everyone else fires their own line's standard round and cuts rock
   with their own ray. */
const SpriteSheet* fleet_cannon(FleetArt fleet);
const SpriteSheet* fleet_beam(FleetArt fleet);

int              fleet_hull_count(FleetArt fleet);
const FleetHull* fleet_hull(FleetArt fleet, int index);

/* A hull at random. `light` are the small fry, `heavy` the ones with enough
   about them to look like they can take a beating. Both return an index into
   the same table, so an entity need only remember the one number. */
int fleet_pick_light(FleetArt fleet);
int fleet_pick_heavy(FleetArt fleet);

// The index of a named hull, or 0 (the lightest) when the name is not in the line.
int fleet_hull_named(FleetArt fleet, const char* name);

#endif // FLEETART_H
