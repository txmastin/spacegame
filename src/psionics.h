#ifndef PSIONICS_H
#define PSIONICS_H

#include "skills.h"

/* Psionic abilities: learned once and kept. The Order's teachers sell the
   common ones in its halls; rarer ones will come from recordings found out
   in the world.

   Casting costs psi, which is full at the start of every fight (it refills
   when one ends). Low skill makes an ability cost more and sometimes fizzle,
   which still burns half the psi. */

typedef enum {
    ABILITY_SPARK,
    ABILITY_FIREBOLT,
    ABILITY_MEND,
    ABILITY_FEAR,
    ABILITY_PUSH,
    ABILITY_COUNT
} Ability;

typedef enum {
    AIM_SELF,    // on yourself, no target to pick
    AIM_FOE      // someone in range and in sight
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
} AbilityDef;

const AbilityDef* ability_def(Ability a);

int  ability_known(Ability a);
int  ability_known_count(void);
void ability_learn(Ability a);
// Pays and learns. Returns 1 on success, 0 if already known or too poor.
int  ability_buy(Ability a);

// What casting it costs you now, with your skill as it stands.
int   ability_cost(Ability a);
// The chance it fizzles, 0..1.
float ability_fizzle_chance(Ability a);
// Its strength this time: power, plus a little for skill.
int   ability_roll(Ability a);

#endif
