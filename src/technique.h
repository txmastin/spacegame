#ifndef TECHNIQUE_H
#define TECHNIQUE_H

#include "skills.h"

/* Special attacks: fighting tricks, learned once and kept, taught by
   mercenaries for a fee the way the Order's teachers sell psionics.

   Using one costs fatigue, full at the start of every fight like psi. Any
   weapon will do for most of them, but each goes with one kind of weapon:
   used with it, it works a good deal better. Scatter shot needs a gun. */

typedef enum {
    TECH_OVERHEAD_SLAM,
    TECH_SPINNING_SLASH,
    TECH_BACKSTAB,
    TECH_PRECISE_SHOT,
    TECH_SCATTER_SHOT,
    TECH_LEG_SWEEP,
    TECH_COUNT
} Technique;

typedef enum {
    TECH_AIM_CLOSE,   // someone next to you (no diagonals)
    TECH_AIM_REACH,   // someone your weapon reaches
    TECH_AIM_AROUND   // everyone around you; no target to pick
} TechAim;

typedef struct {
    const char* name;
    Skill       synergy;        // the weapons it goes with, by their skill
    int         needs_synergy;  // 1: no use at all without one
    TechAim     aim;
    int         cost;           // fatigue
    int         price;          // from a mercenary
    const char* blurb;          // what it does
    const char* with;           // what the right weapon adds
} TechniqueDef;

const TechniqueDef* technique_def(Technique t);

int  technique_known(Technique t);
int  technique_known_count(void);
void technique_learn(Technique t);
// Pays and learns. Returns 1 on success, 0 if already known or too poor.
int  technique_buy(Technique t);

// Whether the weapon in hand is the one it goes with.
int  technique_synergy(Technique t);

#endif
