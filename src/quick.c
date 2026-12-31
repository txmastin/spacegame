#include "quick.h"
#include "world.h"
#include "psionics.h"
#include "technique.h"
#include "food.h"

static unsigned char value(int kind, int index) {
    return (unsigned char)(kind == QUICK_EAT ? QUICK_FOOD + index : kind == QUICK_SPECIAL ? QUICK_TECH + index : 1 + index);
}

int quick_get(int s, int* index) {
    if (s < 0 || s >= QUICK_SLOTS) return 0;
    int v = world.quick.slot[s];
    if (v >= QUICK_FOOD && v - QUICK_FOOD < FOOD_COUNT) {
        *index = v - QUICK_FOOD;
        return QUICK_EAT;
    }
    if (v >= QUICK_TECH && v < QUICK_FOOD && v - QUICK_TECH < TECH_COUNT && technique_known((Technique)(v - QUICK_TECH))) {
        *index = v - QUICK_TECH;
        return QUICK_SPECIAL;
    }
    if (v >= 1 && v - 1 < ABILITY_COUNT && ability_known((Ability)(v - 1))) {
        *index = v - 1;
        return QUICK_SPELL;
    }
    return 0;
}

int quick_slot_of(int kind, int index) {
    unsigned char v = value(kind, index);
    for (int s = 0; s < QUICK_SLOTS; s++) if (world.quick.slot[s] == v) return s;
    return -1;
}

void quick_set(int s, int kind, int index) {
    if (s < 0 || s >= QUICK_SLOTS) return;
    int was = quick_slot_of(kind, index);
    if (was >= 0) world.quick.slot[was] = 0;
    world.quick.slot[s] = value(kind, index);
}

void quick_clear(int s) { if (s >= 0 && s < QUICK_SLOTS) world.quick.slot[s] = 0; }

static void offer(int kind, int index) {
    if (quick_slot_of(kind, index) >= 0) return;
    int dummy;
    for (int s = 0; s < QUICK_SLOTS; s++)
        if (!quick_get(s, &dummy)) { world.quick.slot[s] = value(kind, index); return; }
}

void quick_sync(void) {
    // Specials first (one each, the plainer things), then spells.
    for (int t = 0; t < TECH_COUNT; t++)
        if (technique_known((Technique)t) && !(world.quick.seen_techs & (1u << t))) {
            world.quick.seen_techs |= 1u << t;
            offer(QUICK_SPECIAL, t);
        }
    for (int a = 0; a < ABILITY_COUNT; a++)
        if (ability_known((Ability)a) && !(world.quick.seen_abilities & (1u << a))) {
            world.quick.seen_abilities |= 1u << a;
            offer(QUICK_SPELL, a);
        }
}

const char* quick_name(int s) {
    int i, k = quick_get(s, &i);
    return k == QUICK_SPELL ? ability_def((Ability)i)->name : k == QUICK_SPECIAL ? technique_def((Technique)i)->name
         : k == QUICK_EAT ? food_def((Food)i)->name : "";
}

Icon quick_icon(int s) {
    int i, k = quick_get(s, &i);
    return k == QUICK_SPELL ? icon_for_ability(i) : k == QUICK_SPECIAL ? icon_for_technique(i)
         : k == QUICK_EAT ? (food_def((Food)i)->drink ? ICON_POTION : ICON_DISH) : ICON_NONE;
}
