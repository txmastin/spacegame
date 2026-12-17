#ifndef REPUTATION_H
#define REPUTATION_H

#include "mission.h"

// Standing with each faction, earned by completing their contracts. Better
// standing gets you better work: a stranger is only trusted with errands, while
// a long-standing partner is offered the jobs that actually pay.

#define REPUTATION_MAX_RANK 5

void reputation_init(void);

int  reputation_get(MissionFaction faction);
void reputation_add(MissionFaction faction, int amount);

// Standing lost through bad conduct. Never falls below zero: a faction can stop
// trusting you, but the rank ladder has no basement.
void reputation_lose(MissionFaction faction, int amount);

int         reputation_rank(MissionFaction faction);      // 0 .. REPUTATION_MAX_RANK
const char* reputation_rank_name(MissionFaction faction);
int         reputation_to_next_rank(MissionFaction faction);  // 0 once maxed

// The difficulty band this faction will currently offer you.
void reputation_difficulty_range(MissionFaction faction, int* lowest, int* highest);

// Standing earned by finishing a contract of the given difficulty.
int  reputation_award_for(int difficulty);

#endif // REPUTATION_H
