#ifndef PSIONICS_H
#define PSIONICS_H

#include "skills.h"

/* Psionic abilities: learned once and kept. The Order's teachers sell the
   common ones in its halls; rarer ones will come from recordings found out
   in the world.

   Casting costs psi; low skill makes an ability cost more. Each one has a
   tier, and you need its school's skill up to that tier to cast it at all
   (you can learn it before then). Once you can cast it, it always works. */

typedef enum {
    ABILITY_SPARK,
    ABILITY_FIREBOLT,
    ABILITY_MEND,
    ABILITY_FEAR,
    ABILITY_PUSH,
    // Slice 2 (kept in this order: saves hold a bit each).
    ABILITY_FROST_LANCE,
    ABILITY_CHAIN_LIGHTNING,
    ABILITY_FIRE_NOVA,
    ABILITY_REGENERATE,
    ABILITY_WARD,
    ABILITY_CLEANSE,
    ABILITY_RESTORE,
    ABILITY_PACIFY,
    ABILITY_ENRAGE,
    ABILITY_DAZE,
    ABILITY_BLINK,
    // Slice 3.
    ABILITY_TIDAL_WAVE,
    ABILITY_WATER_PRISON,
    ABILITY_VINE_SNARE,
    ABILITY_POISON_CLOUD,
    ABILITY_SMITE,
    ABILITY_SOUL_DRAIN,
    ABILITY_SHADOW_STEP,
    ABILITY_GALE,
    ABILITY_FROST_NOVA,
    ABILITY_THUNDERCLAP,
    ABILITY_GRAVITY_WELL,
    ABILITY_COUNT
} Ability;

typedef enum {
    AIM_SELF,    // on yourself, no target to pick
    AIM_FOE,     // someone in range and in sight
    AIM_WAY      // the way you face, no one in particular (Blink, Tidal wave, Gale)
} AbilityAim;

typedef struct {
    const char* name;
    Skill       skill;          // the psionic skill it uses and trains
    AbilityAim  aim;
    int         range;          // tiles, for AIM_FOE
    int         cost;           // psi, for a master; more below that
    int         power_min, power_max;   // damage, healing, or turns, by ability
    int         price;          // at an Order hall
    const char* blurb;          // one line, for the teacher's list
    int         recording;      // 1: no teacher has it; found on recordings, out in the wrecks
} AbilityDef;

const AbilityDef* ability_def(Ability a);

int  ability_known(Ability a);
int  ability_known_count(void);
void ability_learn(Ability a);
// Pays and learns. Returns 1 on success, 0 if already known or too poor.
int  ability_buy(Ability a);

/* The spell you have ready: the one picked, else the first you know;
   ABILITY_COUNT if you know none. */
Ability ability_ready(void);
void    ability_make_ready(Ability a);

/* 1 if it takes a moment to come together in your hands (the attacks);
   0 if it goes the moment it's cast (healing, the mind's, Blink). */
int   ability_winds_up(Ability a);
// What casting it costs you now, with your skill as it stands.
int   ability_cost(Ability a);
/* Its tier: Novice from the start, then Apprentice, Adept and Expert as the
   school's skill gets to ability_tier_skill. */
typedef enum { TIER_NOVICE, TIER_APPRENTICE, TIER_ADEPT, TIER_EXPERT, TIER_COUNT } AbilityTier;
AbilityTier ability_tier(Ability a);
const char* ability_tier_name(AbilityTier t);
int         ability_tier_skill(AbilityTier t);
// 1 if your skill is up to its tier.
int         ability_skilled(Ability a);
// "Adept Elemental (50)": what casting it takes, for the refusal and the lists.
void        ability_needs(Ability a, char* out, int size);
// Its strength this time: power, plus a little for skill.
int   ability_roll(Ability a);
/* A recording you don't know yet, picked at random, for a search to turn up;
   ABILITY_COUNT if you know them all. */
Ability ability_unknown_recording(void);

#endif
