#ifndef FLEETART_H
#define FLEETART_H

#include "ship.h"   /* SpriteSheet */

/* The shipwrights' lines: each pack in assets/ is one line of hulls. Anyone
   may fly any of them: pirates and prospectors pick a line at random. The
   police are the exception: each station's patrol flies one design of its
   own, in a colour nobody else wears (fleet_police).

   Hulls are listed lightest first. The two capital designs in each pack are
   left out for now: an enemy's hit radius is fixed, and a 128px hull drawn over
   a 16px circle would promise a target that is not there. */
typedef enum {
    FLEET_KLAED,
    FLEET_NAIRAN,
    FLEET_NAUTOLAN,
    FLEET_ART_COUNT
} FleetArt;

typedef struct {
    const char* name;
    SpriteSheet sheet;
    const char* engine;    // its engine flame sheet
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

// A line at random, for anyone but the police.
FleetArt fleet_pick_line(void);

// Whether a ship is one of the rare flashy ones: 1 in `odds`.
int fleet_pick_flashy(int odds);
#define FLASHY_ODDS 20   // the ordinary pirate, prospector or visitor

/* A station's police: their line, their hull in it, and their colour (a tint
   over the art). No other ship is painted these colours. */
typedef struct { FleetArt fleet; const char* hull; SDL_Color color; } PoliceLook;
const PoliceLook* fleet_police(int station);

#endif // FLEETART_H
