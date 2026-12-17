#ifndef ORE_H
#define ORE_H

#include <SDL2/SDL.h>

// Every asteroid is a blend of these. Value rises with rarity, and so does
// hardness, so the richest rock is also the longest commitment to cut.
typedef enum {
    ORE_SILICA,
    ORE_IRON,
    ORE_LEAD,
    ORE_SILVER,
    ORE_GOLD,
    ORE_PLATINUM,
    ORE_COUNT
} OreType;

const char* ore_name(OreType ore);
int         ore_value(OreType ore);       // credits per unit
SDL_Color   ore_color(OreType ore);
float       ore_hardness(OreType ore);    // multiplier on hits required

// Rolls a composition summing to 100, dominated by one ore. `out` must hold
// ORE_COUNT entries. Returns the dominant ore, which colours the rock.
// `threat` biases the roll: the deeper and more dangerous the space, the more
// often the valuable minerals dominate.
OreType ore_roll_composition(int out[ORE_COUNT], int threat);

// Which ore makes up the largest share of a composition.
OreType ore_dominant(const int composition[ORE_COUNT]);

// Picks an ore weighted by how common it is at the given threat level.
OreType ore_random_weighted(int threat);

// The same, restricted to the ores flagged in `allowed`. Falls back to the first
// allowed ore if none of them occur at this threat.
OreType ore_random_weighted_in(int threat, const int allowed[ORE_COUNT]);

#endif // ORE_H
