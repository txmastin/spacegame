#ifndef CARGO_H
#define CARGO_H

#include "ore.h"

/* The ship's hold. Ore comes aboard raw, as it is mined; a refiner (refine.h)
   turns it into refined ore, which is what sells and what contracts take.
   The plain calls below are about refined ore; the _raw ones about raw. */

void cargo_init(void);
void cargo_add(OreType ore, int amount);
int  cargo_get(OreType ore);

// Removes up to `amount` units. Returns how many were actually taken.
int  cargo_take(OreType ore, int amount);

int  cargo_units(void);          // total units aboard, raw and refined
int  cargo_refined_units(void);  // refined units across every ore

void cargo_add_raw(OreType ore, int amount);
// Units the hold has room for yet (ship_hold_capacity less what is in it), never below 0.
int  cargo_room(void);
int  cargo_raw(OreType ore);
int  cargo_take_raw(OreType ore, int amount);
int  cargo_raw_units(void);
int  cargo_value(void);          // what the refined ore is worth in credits

void cargo_clear(void);          // the hold is spilled (the ship blew up)
int  cargo_sell_all(void);       // sells the refined ore, returns the credits; raw stays

#endif // CARGO_H
