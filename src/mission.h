#ifndef MISSION_H
#define MISSION_H

#include <stddef.h>

#include "ore.h"

#define MISSION_BOARD_SIZE   4
#define MAX_ACTIVE_MISSIONS  4

// Who is hiring. Each keeps its own board and only posts work of its own kind.
typedef enum {
    MFACTION_DEVELOPMENT,      // bulk construction ore
    MFACTION_PORT_AUTHORITY,   // bounty work: clearing pirates
    MFACTION_HIGH_TECH,        // precious metals
    MFACTION_BLACKMARKET,      // not talking to you yet
    MFACTION_COUNT
} MissionFaction;

const char* mission_faction_name(MissionFaction faction);
const char* mission_faction_blurb(MissionFaction faction);
int         mission_faction_is_open(MissionFaction faction);

typedef enum {
    MISSION_KILL,
    MISSION_MINE,
    MISSION_TYPE_COUNT
} MissionType;

typedef struct {
    MissionType type;
    MissionFaction faction;
    OreType ore;     // which mineral a MISSION_MINE contract wants
    int target;      // amount needed to finish
    int progress;    // amount done so far
    int reward;      // credits paid on completion
    int difficulty;  // 1..5, drives target size and reward
    int taken;       // board slot has been accepted already
    int complete;    // objective met (and reward paid)
} Mission;

void missions_init(void);

/* Boards (station side), one per faction */
void     mission_board_generate(void);
Mission* mission_board_get(MissionFaction faction, int index);
int      mission_board_count(MissionFaction faction);
int      mission_accept(MissionFaction faction, int index);  // 1 on success

/* Active list (carried into space) */
Mission* mission_active_get(int index);
int      mission_active_count(void);
int      mission_turn_in_completed(void);  // pay out finished missions, return credits earned
void     mission_abandon_all(void);        // ship lost: drop every active mission, pay nothing

/* Progress hooks, called from gameplay code */
void mission_report_kill(int amount);

// Hands ore from the hold to active contract `index`. Delivers as much as the
// hold can cover, up to what the contract still needs, so partial deliveries
// are normal. Returns the units handed over. A contract finished this way pays
// out immediately and leaves the list.
int mission_deliver(int index);

// Units the hold could hand to this contract right now, 0 for kill contracts.
int mission_deliverable(int index);

/* Credits */
// Value of finished-but-undelivered missions currently riding in the hold.
int  mission_pending_reward(void);

/* Text */
void mission_describe(const Mission* m, char* out, size_t out_size);

#endif // MISSION_H
