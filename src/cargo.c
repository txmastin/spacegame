#include "cargo.h"
#include "credits.h"

#include <string.h>

static int hold[ORE_COUNT];

void cargo_init(void) {
    memset(hold, 0, sizeof(hold));
}

void cargo_add(OreType ore, int amount) {
    if (ore < 0 || ore >= ORE_COUNT || amount <= 0) return;
    hold[ore] += amount;
}

int cargo_get(OreType ore) {
    if (ore < 0 || ore >= ORE_COUNT) return 0;
    return hold[ore];
}

int cargo_take(OreType ore, int amount) {
    if (ore < 0 || ore >= ORE_COUNT || amount <= 0) return 0;

    int taken = (hold[ore] < amount) ? hold[ore] : amount;
    hold[ore] -= taken;
    return taken;
}

int cargo_units(void) {
    int units = 0;
    for (int i = 0; i < ORE_COUNT; i++) units += hold[i];
    return units;
}

int cargo_value(void) {
    int value = 0;
    for (int i = 0; i < ORE_COUNT; i++) value += hold[i] * ore_value((OreType)i);
    return value;
}

void cargo_clear(void) {
    memset(hold, 0, sizeof(hold));
}

int cargo_sell_all(void) {
    int value = cargo_value();
    if (value > 0) credits_add(value);
    cargo_clear();
    return value;
}
