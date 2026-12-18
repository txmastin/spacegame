#include "psionics.h"
#include "credits.h"
#include "world.h"

#include <stdlib.h>

static const AbilityDef ABILITIES[ABILITY_COUNT] = {
    //                name        skill            aim       range cost  power  price
    [ABILITY_SPARK]    = { "Spark",    SKILL_ELEMENTAL, AIM_FOE,  4,  4,  2,  5, 120,
                           "A crackle of current, close in. Cheap." },
    [ABILITY_FIREBOLT] = { "Firebolt", SKILL_ELEMENTAL, AIM_FOE,  7,  9,  5, 10, 400,
                           "Fire that carries across a room." },
    [ABILITY_MEND]     = { "Mend",     SKILL_HEALING,   AIM_SELF, 0,  8,  8, 14, 250,
                           "Close your own wounds." },
    [ABILITY_FEAR]     = { "Fear",     SKILL_ILLUSION,  AIM_FOE,  6, 10,  2,  3, 350,
                           "They run for a few turns. Not machines." },
    [ABILITY_PUSH]     = { "Push",     SKILL_KINESIS,   AIM_FOE,  3,  7,  3,  6, 300,
                           "Two tiles back. Into a wall, it hurts." },
};

// The bits above 24 of the known word are techniques (technique.c).
typedef char abilities_fit[ABILITY_COUNT <= 24 ? 1 : -1];

const AbilityDef* ability_def(Ability a) {
    if (a < 0 || a >= ABILITY_COUNT) a = ABILITY_SPARK;
    return &ABILITIES[a];
}

int ability_known(Ability a) {
    return a >= 0 && a < ABILITY_COUNT && (world.player.abilities_known & (1u << a)) != 0;
}

int ability_known_count(void) {
    int n = 0;
    for (int a = 0; a < ABILITY_COUNT; a++) n += ability_known((Ability)a);
    return n;
}

void ability_learn(Ability a) {
    if (a >= 0 && a < ABILITY_COUNT) world.player.abilities_known |= 1u << a;
}

int ability_buy(Ability a) {
    if (ability_known(a) || !credits_spend(ability_def(a)->price)) return 0;
    ability_learn(a);
    return 1;
}

// Half again the cost at skill 1, down to the listed cost at 100.
int ability_cost(Ability a) {
    const AbilityDef* d = ability_def(a);
    int skill = skill_level(d->skill);
    return (d->cost * (300 - skill) + 199) / 200;
}

// A third of the time at skill 1, never from 60 on.
float ability_fizzle_chance(Ability a) {
    float c = 0.35f - skill_level(ability_def(a)->skill) * 0.006f;
    return c > 0.0f ? c : 0.0f;
}

int ability_roll(Ability a) {
    const AbilityDef* d = ability_def(a);
    int span = d->power_max - d->power_min;
    int base = d->power_min + (span > 0 ? rand() % (span + 1) : 0);
    // Turns of fear grow slower than damage does.
    int bonus = skill_level(d->skill) / (a == ABILITY_FEAR ? 40 : 20);
    return base + bonus;
}
