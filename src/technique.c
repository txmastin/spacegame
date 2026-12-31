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
    [TECH_FLURRY]         = { "Flurry",         SKILL_SHORT_BLADE,  0, TECH_AIM_CLOSE,  6, 350,
                              "Three quick cuts, each lighter than one.",
                              "Short blade: four, and harder." },
    [TECH_OPEN_VEIN]      = { "Open a vein",    SKILL_SHORT_BLADE,  0, TECH_AIM_CLOSE,  5, 400,
                              "A shallow cut that keeps on bleeding.",
                              "Short blade: it bleeds twice as long." },
    [TECH_LUNGE]          = { "Lunge",          SKILL_LONG_BLADE,   0, TECH_AIM_LINE,   6, 400,
                              "Close three tiles and run them through.",
                              "Long blade: four tiles, through armor." },
    [TECH_CROSS_CUT]      = { "Cross cut",      SKILL_LONG_BLADE,   0, TECH_AIM_REACH,  7, 450,
                              "Two cuts, one across the other.",
                              "Long blade: both full, and they reel." },
    [TECH_GROUND_POUND]   = { "Ground pound",   SKILL_BLUNT,        0, TECH_AIM_AROUND, 8, 450,
                              "Hit the deck: everyone near staggers.",
                              "Blunt: farther, and it hurts them." },
    [TECH_SKULL_CRACK]    = { "Skull crack",    SKILL_BLUNT,        0, TECH_AIM_CLOSE,  6, 400,
                              "Not hard, but they see stars a while.",
                              "Blunt: stars for twice as long." },
    [TECH_UPPERCUT]       = { "Uppercut",       SKILL_HAND_TO_HAND, 0, TECH_AIM_CLOSE,  5, 300,
                              "Under the chin: a tile back, reeling.",
                              "Bare hands: nearly twice as hard." },
    [TECH_PALM_STRIKE]    = { "Palm strike",    SKILL_HAND_TO_HAND, 0, TECH_AIM_CLOSE,  6, 350,
                              "A shove: two tiles back. Walls hurt.",
                              "Bare hands: three tiles, and harder into the wall." },
    [TECH_DOUBLE_TAP]     = { "Double tap",     SKILL_FIREARMS,     1, TECH_AIM_REACH,  6, 450,
                              "Two rounds, quick, at the one spot.",
                              "Needs a gun." },
    [TECH_SUPPRESS]       = { "Covering fire",  SKILL_FIREARMS,     1, TECH_AIM_REACH,  8, 500,
                              "Rake all in front: heads down a while.",
                              "Needs a gun." },
};

// A bit each in the player's techs_known.
typedef char techniques_fit[TECH_COUNT <= 32 ? 1 : -1];

const TechniqueDef* technique_def(Technique t) {
    if (t < 0 || t >= TECH_COUNT) t = TECH_OVERHEAD_SLAM;
    return &TECHNIQUES[t];
}

int technique_known(Technique t) {
    return t >= 0 && t < TECH_COUNT && (world.player.techs_known & (1u << t)) != 0;
}

int technique_known_count(void) {
    int n = 0;
    for (int t = 0; t < TECH_COUNT; t++) n += technique_known((Technique)t);
    return n;
}

void technique_learn(Technique t) {
    if (t >= 0 && t < TECH_COUNT) world.player.techs_known |= 1u << t;
}

int technique_buy(Technique t) {
    if (technique_known(t) || !credits_spend(technique_def(t)->price)) return 0;
    technique_learn(t);
    return 1;
}

int technique_synergy(Technique t) {
    return weapon_def(gear_weapon())->skill == technique_def(t)->synergy;
}

Technique technique_ready(void) {
    int t = world.player.tech_ready - 1;
    if (t >= 0 && t < TECH_COUNT && technique_known((Technique)t)) return (Technique)t;
    for (t = 0; t < TECH_COUNT; t++) if (technique_known((Technique)t)) return (Technique)t;
    return TECH_COUNT;
}

void technique_make_ready(Technique t) {
    if (technique_known(t)) world.player.tech_ready = (unsigned char)(t + 1);
}
