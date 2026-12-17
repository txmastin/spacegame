#ifndef CARGO_H
#define CARGO_H

#include "ore.h"

// The ship's hold. Ore is banked here as it is collected, survives docking, and
// is only turned into credits by selling it to the station trader.

void cargo_init(void);
void cargo_add(OreType ore, int amount);
int  cargo_get(OreType ore);

// Removes up to `amount` units. Returns how many were actually taken.
int  cargo_take(OreType ore, int amount);

int  cargo_units(void);          // total units across every ore
int  cargo_value(void);          // what the whole hold is worth in credits

void cargo_clear(void);          // the hold is spilled (the ship blew up)
int  cargo_sell_all(void);       // banks the value, empties the hold, returns it

#endif // CARGO_H
