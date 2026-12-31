#include "psionics.h"
#include "credits.h"
#include "world.h"

#include <stdio.h>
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
    [ABILITY_FROST_LANCE]     = { "Frost lance", SKILL_ELEMENTAL, AIM_FOE,  6,  8,  3,  6, 450,
                                  "A shard of ice. They slow for a while." },
    [ABILITY_CHAIN_LIGHTNING] = { "Chain lightning", SKILL_ELEMENTAL, AIM_FOE, 6, 14, 4, 7, 0,
                                  "Leaps from one foe to the next.", 1 },
    [ABILITY_FIRE_NOVA]       = { "Fire nova",   SKILL_ELEMENTAL, AIM_SELF, 0, 15,  4,  8, 0,
                                  "Fire all round you, and it clings.", 1 },
    [ABILITY_REGENERATE]      = { "Regenerate",  SKILL_HEALING,   AIM_SELF, 0, 10, 12, 20, 450,
                                  "Heals a little at a time, for a while." },
    [ABILITY_WARD]            = { "Ward",        SKILL_HEALING,   AIM_SELF, 0, 10,  8, 12, 500,
                                  "Turns the next blows aside." },
    [ABILITY_CLEANSE]         = { "Cleanse",     SKILL_HEALING,   AIM_SELF, 0,  6,  6, 10, 0,
                                  "Shake it all off, and get your breath.", 1 },
    [ABILITY_RESTORE]         = { "Restore",     SKILL_HEALING,   AIM_SELF, 0, 18, 20, 30, 0,
                                  "Wounds closed, all at once.", 1 },
    [ABILITY_PACIFY]          = { "Pacify",      SKILL_ILLUSION,  AIM_FOE,  6, 10,  4,  6, 400,
                                  "Won't fight till hurt. Not machines." },
    [ABILITY_ENRAGE]          = { "Enrage",      SKILL_ILLUSION,  AIM_FOE,  6, 12,  4,  6, 0,
                                  "They turn on the nearest. Not machines.", 1 },
    [ABILITY_DAZE]            = { "Daze",        SKILL_ILLUSION,  AIM_FOE,  5,  8,  2,  3, 0,
                                  "They just stand there. Not machines.", 1 },
    [ABILITY_BLINK]           = { "Blink",       SKILL_KINESIS,   AIM_WAY,  4,  6,  3,  4, 400,
                                  "A few tiles on, in a blink." },
    [ABILITY_TIDAL_WAVE]      = { "Tidal wave",  SKILL_ELEMENTAL, AIM_WAY,  4, 14,  3,  6, 0,
                                  "All ahead of you, swept back.", 1 },
    [ABILITY_WATER_PRISON]    = { "Water prison", SKILL_KINESIS,  AIM_FOE,  6, 12,  3,  4, 0,
                                  "Held in a bubble. Machines too.", 1 },
    [ABILITY_VINE_SNARE]      = { "Vine snare",  SKILL_ELEMENTAL, AIM_FOE,  6,  7,  4,  6, 350,
                                  "Rooted, and the thorns bite." },
    [ABILITY_POISON_CLOUD]    = { "Poison cloud", SKILL_ELEMENTAL, AIM_FOE, 6, 13,  6, 10, 0,
                                  "A cloud that hangs there, and hurts.", 1 },
    [ABILITY_SMITE]           = { "Smite",       SKILL_HEALING,   AIM_FOE,  6, 12,  8, 14, 550,
                                  "Light from above. Armor won't help." },
    [ABILITY_SOUL_DRAIN]      = { "Soul drain",  SKILL_ILLUSION,  AIM_FOE,  5, 11,  4,  8, 0,
                                  "What it takes from them, you keep.", 1 },
    [ABILITY_SHADOW_STEP]     = { "Shadow step", SKILL_ILLUSION,  AIM_FOE,  6,  8,  1,  2, 0,
                                  "Behind them, and they lose you.", 1 },
    [ABILITY_GALE]            = { "Gale",        SKILL_KINESIS,   AIM_WAY,  3,  9,  2,  3, 400,
                                  "A blast of wind: all in front, back." },
    [ABILITY_FROST_NOVA]      = { "Frost nova",  SKILL_ELEMENTAL, AIM_SELF, 0, 12,  2,  4, 500,
                                  "Ice all round you. They can't move." },
    [ABILITY_THUNDERCLAP]     = { "Thunderclap", SKILL_KINESIS,   AIM_SELF, 0, 14,  2,  3, 0,
                                  "A clap that knocks all round you dizzy.", 1 },
    [ABILITY_GRAVITY_WELL]    = { "Gravity well", SKILL_KINESIS,  AIM_FOE,  6, 13,  2,  4, 0,
                                  "Drags all near them in together.", 1 },
};

// A bit each in the player's abilities_known.
typedef char abilities_fit[ABILITY_COUNT <= 32 ? 1 : -1];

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

/* Tiers, by school: the cheap and simple ones from the start, the big ones
   for those who've worked at it. */
static const unsigned char TIERS[ABILITY_COUNT] = {
    // Elemental
    [ABILITY_SPARK] = TIER_NOVICE, [ABILITY_VINE_SNARE] = TIER_NOVICE,
    [ABILITY_FIREBOLT] = TIER_APPRENTICE, [ABILITY_FROST_LANCE] = TIER_APPRENTICE,
    [ABILITY_FROST_NOVA] = TIER_ADEPT, [ABILITY_CHAIN_LIGHTNING] = TIER_ADEPT, [ABILITY_POISON_CLOUD] = TIER_ADEPT,
    [ABILITY_TIDAL_WAVE] = TIER_EXPERT, [ABILITY_FIRE_NOVA] = TIER_EXPERT,
    // Healing
    [ABILITY_MEND] = TIER_NOVICE, [ABILITY_CLEANSE] = TIER_NOVICE,
    [ABILITY_REGENERATE] = TIER_APPRENTICE, [ABILITY_WARD] = TIER_APPRENTICE,
    [ABILITY_SMITE] = TIER_ADEPT,
    [ABILITY_RESTORE] = TIER_EXPERT,
    // Illusion
    [ABILITY_FEAR] = TIER_NOVICE, [ABILITY_DAZE] = TIER_NOVICE,
    [ABILITY_PACIFY] = TIER_APPRENTICE, [ABILITY_SHADOW_STEP] = TIER_APPRENTICE,
    [ABILITY_SOUL_DRAIN] = TIER_ADEPT,
    [ABILITY_ENRAGE] = TIER_EXPERT,
    // Kinesis
    [ABILITY_PUSH] = TIER_NOVICE, [ABILITY_BLINK] = TIER_NOVICE,
    [ABILITY_GALE] = TIER_APPRENTICE,
    [ABILITY_WATER_PRISON] = TIER_ADEPT, [ABILITY_GRAVITY_WELL] = TIER_ADEPT,
    [ABILITY_THUNDERCLAP] = TIER_EXPERT,
};

AbilityTier ability_tier(Ability a) {
    return (a >= 0 && a < ABILITY_COUNT) ? (AbilityTier)TIERS[a] : TIER_NOVICE;
}

const char* ability_tier_name(AbilityTier t) {
    static const char* const NAMES[TIER_COUNT] = { "Novice", "Apprentice", "Adept", "Expert" };
    return (t >= 0 && t < TIER_COUNT) ? NAMES[t] : "";
}

int ability_tier_skill(AbilityTier t) {
    static const int AT[TIER_COUNT] = { 1, 25, 50, 75 };
    return (t >= 0 && t < TIER_COUNT) ? AT[t] : 1;
}

int ability_skilled(Ability a) {
    return skill_level(ability_def(a)->skill) >= ability_tier_skill(ability_tier(a));
}

void ability_needs(Ability a, char* out, int size) {
    AbilityTier t = ability_tier(a);
    snprintf(out, (size_t)size, "%s %s (%d)", ability_tier_name(t), skill_name(ability_def(a)->skill), ability_tier_skill(t));
}

int ability_roll(Ability a) {
    const AbilityDef* d = ability_def(a);
    int span = d->power_max - d->power_min;
    int base = d->power_min + (span > 0 ? rand() % (span + 1) : 0);
    // Seconds and tiles grow slower than damage does.
    int slow = a == ABILITY_FEAR || a == ABILITY_PACIFY || a == ABILITY_ENRAGE || a == ABILITY_DAZE || a == ABILITY_BLINK ||
               a == ABILITY_WATER_PRISON || a == ABILITY_SHADOW_STEP || a == ABILITY_GALE || a == ABILITY_FROST_NOVA ||
               a == ABILITY_THUNDERCLAP || a == ABILITY_GRAVITY_WELL || a == ABILITY_TIDAL_WAVE;
    int bonus = skill_level(d->skill) / (slow ? 40 : 20);
    return base + bonus;
}

Ability ability_unknown_recording(void) {
    Ability left[ABILITY_COUNT];
    int n = 0;
    for (int a = 0; a < ABILITY_COUNT; a++)
        if (ABILITIES[a].recording && !ability_known((Ability)a)) left[n++] = (Ability)a;
    return n ? left[rand() % n] : ABILITY_COUNT;
}

Ability ability_ready(void) {
    int a = world.player.ability_ready - 1;
    if (a >= 0 && a < ABILITY_COUNT && ability_known((Ability)a)) return (Ability)a;
    for (a = 0; a < ABILITY_COUNT; a++) if (ability_known((Ability)a)) return (Ability)a;
    return ABILITY_COUNT;
}

void ability_make_ready(Ability a) {
    if (ability_known(a)) world.player.ability_ready = (unsigned char)(a + 1);
}

int ability_winds_up(Ability a) {
    switch (a) {
        case ABILITY_MEND: case ABILITY_REGENERATE: case ABILITY_WARD: case ABILITY_CLEANSE:
        case ABILITY_RESTORE: case ABILITY_FEAR: case ABILITY_PACIFY: case ABILITY_ENRAGE:
        case ABILITY_DAZE: case ABILITY_BLINK: case ABILITY_SHADOW_STEP:
            return 0;
        default:
            return 1;
    }
}
