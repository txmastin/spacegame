#ifndef MISSION_H
#define MISSION_H

#include <stddef.h>

#include "ore.h"

#define MISSION_BOARD_SIZE   4
#define MAX_ACTIVE_MISSIONS  4
// Where Port Development hands out its work: Kestrel Port, The Hub (geo.c).
#define DEVELOPMENT_DISTRICT 0

// Bounties: a share of the Port Authority's postings, each one named pirate.
#define BOUNTY_SHARE          40       // percent of their board
#define BOUNTY_SPAWN_RANGE  2200.0f    // the pirate shows up when you come this close
#define BOUNTY_HEALTH_BASE   220       // tougher than the rank and file,
#define BOUNTY_HEALTH_PER_THREAT 30    // and tougher the deeper they work
#define BOUNTY_HIDEOUT_SHARE  45       // percent of bounties holed up in a hollow rock (cave.h)
#define BOUNTY_HIDEOUT_BONUS 250       // going in on foot pays better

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
    MISSION_BOUNTY,   // one named pirate, out at a known spot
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
    int threat;      // a bounty: the threat level its pirate works in

    // A bounty: who, and where they were last seen. The spot follows the
    // pirate once it is out flying, so it is where to look for them.
    char     name[28];
    float    x, y;
    unsigned id;     // ties the contract to the ship carrying the pirate
    int holed_up;    // a bounty: not flying but dug into a hollow rock at (x, y), crew and all
} Mission;

void missions_init(void);

/* Boards (station side): one per faction's office, district by district,
   each with its own offers. A district without that office has none. */
void     mission_board_generate(void);
Mission* mission_board_get(int district, MissionFaction faction, int index);
int      mission_board_count(int district, MissionFaction faction);
int      mission_accept(int district, MissionFaction faction, int index);  // 1 on success

/* Active list (carried into space) */
Mission* mission_active_get(int index);
int      mission_active_count(void);
// Pays out finished bounty work (the Port Authority's), turned in at any
// Port Authority desk. Returns the credits.
int      mission_turn_in_completed(void);
int      mission_bounties_ready(int* reward);   // finished Port Authority work: count, and its pay
void     mission_abandon_all(void);        // ship lost: drop every active mission, pay nothing

/* Progress hooks, called from gameplay code */
void mission_report_kill(int amount);
void mission_report_bounty(unsigned id);   // the named pirate is dead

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

/* The contract as steps to tick off, for the journal: each step's words and
   whether it is done. `finished`: it is over and paid. Returns how many. */
#define MISSION_STEPS_MAX  2
#define MISSION_STEP_TEXT  160
int  mission_checklist(const Mission* m, int finished, char lines[][MISSION_STEP_TEXT], int done[], int max);

#endif // MISSION_H
