#include "technique.h"
#include "credits.h"
#include "gear.h"
#include "world.h"

static const TechniqueDef TECHNIQUES[TECH_COUNT] = {
    [TECH_OVERHEAD_SLAM]  = { "Overhead slam",  SKILL_BLUNT,        0, TECH_AIM_CLOSE,  6, 300,
                              "Everything into one blow from above.",
                              "Blunt: twice as hard, and they reel." },
    [TECH_SPINNING_SLASH] = { "Spinning slash", SKILL_LONG_BLADE,   0, TECH_AIM_AROUND, 7, 350,
                              "Turn and cut at everyone beside you.",
                              "Long blade: reaches two tiles, cuts deep." },
    [TECH_BACKSTAB]       = { "Backstab",       SKILL_SHORT_BLADE,  0, TECH_AIM_CLOSE,  5, 300,
                              "Worse for them looking the other way.",
                              "Short blade: sure, twice over, three times from behind." },
    [TECH_PRECISE_SHOT]   = { "Precise shot",   SKILL_FIREARMS,     0, TECH_AIM_REACH,  5, 350,
                              "Take your time and pick the spot.",
                              "Gun: all but certain, and through armor." },
    [TECH_SCATTER_SHOT]   = { "Scatter shot",   SKILL_FIREARMS,     1, TECH_AIM_REACH,  7, 400,
                              "Spray them and whoever's beside them.",
                              "Needs a gun." },
    [TECH_LEG_SWEEP]      = { "Leg sweep",      SKILL_HAND_TO_HAND, 0, TECH_AIM_CLOSE,  4, 200,
                              "Put them on the floor: their turn starts over.",
                              "Bare hands: sure, and it hurts too." },
};

/* Kept with the psionics in the player's one word of known abilities:
   psionics take the low bits, techniques from here up. */
#define TECH_FIRST_BIT 24
typedef char techniques_fit[TECH_FIRST_BIT + TECH_COUNT <= 32 ? 1 : -1];

const TechniqueDef* technique_def(Technique t) {
    if (t < 0 || t >= TECH_COUNT) t = TECH_OVERHEAD_SLAM;
    return &TECHNIQUES[t];
}

int technique_known(Technique t) {
    return t >= 0 && t < TECH_COUNT && (world.player.abilities_known & (1u << (TECH_FIRST_BIT + t))) != 0;
}

int technique_known_count(void) {
    int n = 0;
    for (int t = 0; t < TECH_COUNT; t++) n += technique_known((Technique)t);
    return n;
}

void technique_learn(Technique t) {
    if (t >= 0 && t < TECH_COUNT) world.player.abilities_known |= 1u << (TECH_FIRST_BIT + t);
}

int technique_buy(Technique t) {
    if (technique_known(t) || !credits_spend(technique_def(t)->price)) return 0;
    technique_learn(t);
    return 1;
}

int technique_synergy(Technique t) {
    return weapon_def(gear_weapon())->skill == technique_def(t)->synergy;
}
