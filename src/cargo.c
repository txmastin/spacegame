#include "cargo.h"
#include "world.h"
#include "credits.h"

#include <string.h>

void cargo_init(void) {
    memset(world.player.cargo, 0, sizeof(world.player.cargo));
}

void cargo_add(OreType ore, int amount) {
    if (ore < 0 || ore >= ORE_COUNT || amount <= 0) return;
    world.player.cargo[ore] += amount;
}

int cargo_get(OreType ore) {
    if (ore < 0 || ore >= ORE_COUNT) return 0;
    return world.player.cargo[ore];
}

int cargo_take(OreType ore, int amount) {
    if (ore < 0 || ore >= ORE_COUNT || amount <= 0) return 0;

    int taken = (world.player.cargo[ore] < amount) ? world.player.cargo[ore] : amount;
    world.player.cargo[ore] -= taken;
    return taken;
}

int cargo_units(void) {
    int units = 0;
    for (int i = 0; i < ORE_COUNT; i++) units += world.player.cargo[i];
    return units;
}

int cargo_value(void) {
    int value = 0;
    for (int i = 0; i < ORE_COUNT; i++) value += world.player.cargo[i] * ore_value((OreType)i);
    return value;
}

void cargo_clear(void) {
    memset(world.player.cargo, 0, sizeof(world.player.cargo));
}

int cargo_sell_all(void) {
    int value = cargo_value();
    if (value > 0) credits_add(value);
    cargo_clear();
    return value;
}
