#include "cargo.h"
#include "world.h"
#include "credits.h"
#include "ship.h"

#include <string.h>

void cargo_init(void) {
    cargo_clear();
}

void cargo_add_raw(OreType ore, int amount) {
    if (ore < 0 || ore >= ORE_COUNT || amount <= 0) return;
    world.player.raw[ore] += amount;
}

int cargo_room(void) {
    int room = ship_hold_capacity() - cargo_units();
    return room > 0 ? room : 0;
}

int cargo_raw(OreType ore) {
    if (ore < 0 || ore >= ORE_COUNT) return 0;
    return world.player.raw[ore];
}

int cargo_take_raw(OreType ore, int amount) {
    if (ore < 0 || ore >= ORE_COUNT || amount <= 0) return 0;
    int taken = world.player.raw[ore] < amount ? world.player.raw[ore] : amount;
    world.player.raw[ore] -= taken;
    return taken;
}

int cargo_raw_units(void) {
    int units = 0;
    for (int i = 0; i < ORE_COUNT; i++) units += world.player.raw[i];
    return units;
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

int cargo_refined_units(void) {
    int units = 0;
    for (int i = 0; i < ORE_COUNT; i++) units += world.player.cargo[i];
    return units;
}

int cargo_units(void) {
    return cargo_refined_units() + cargo_raw_units();
}

int cargo_value(void) {
    int value = 0;
    for (int i = 0; i < ORE_COUNT; i++) value += world.player.cargo[i] * ore_value((OreType)i);
    return value;
}

void cargo_clear(void) {
    memset(world.player.cargo, 0, sizeof(world.player.cargo));
    memset(world.player.raw, 0, sizeof(world.player.raw));
}

int cargo_sell_all(void) {
    int value = cargo_value();
    if (value > 0) credits_add(value);
    memset(world.player.cargo, 0, sizeof(world.player.cargo));
    return value;
}
