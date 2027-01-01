#ifndef WORLD_H
#define WORLD_H

/* The world record: everything that has to outlive a session. Both modes read
   and write it through their usual module APIs (credits_get, ship_get, ...),
   and the save file is this struct and nothing else.

   Keep it plain data -- no pointers, no SDL handles, no textures -- so it can be
   written straight to disk and so the world can be run headless. Changing its
   layout means bumping WORLD_VERSION, which retires older saves -- unless
   save.c is taught to carry the one before forward, as it is for 35. */

#include "scrap.h"
#include "home.h"
#include "appearance.h"
#include "ore.h"
#include "mission.h"
#include "ship.h"
#include "walker.h"
#include "people.h"
#include "geo.h"
#include "faction.h"
#include "rumor.h"
#include "artifact.h"
#include "journal.h"
#include "story.h"
#include "skills.h"
#include "gear.h"
#include "foe.h"
#include "job.h"
#include "refine.h"
#include "mail.h"
#include "broker.h"

#define WORLD_VERSION 41

typedef struct {
    char name[24];           // the character's, chosen at the start
    Appearance look;         // how they look, chosen at the start
    int credits;
    int bounty;
    int cargo[ORE_COUNT];    // refined: what sells and what contracts take
    int raw[ORE_COUNT];      // straight from the rock: needs a refiner first
    int reputation[MFACTION_COUNT];

    int      station;        // the station you are on, or last left
    unsigned visited;        // bit per station you have docked at

    /* Where you stand when docked, so a reload puts you back there. */
    int    foot_x, foot_y;
    Facing foot_facing;
    int    foot_valid;   // 0 until the player has stood somewhere

    /* On foot. */
    int            health;
    unsigned char  skill[SKILL_COUNT];
    unsigned short skill_uses[SKILL_COUNT];   // toward the next level
    unsigned       weapons_owned;             // bit per Weapon
    int            weapon;
    /* Bit per Technique (technique.h) from gear_version 2. Before the bag
       (gear_version 0) it was a bit per Armor owned, read once by
       gear_after_load; between them, techniques sat in abilities_known. */
    unsigned       techs_known;
    int            armor;
    unsigned       jewels_owned;              // bit per Jewel (bought ones; artifacts go by holder)
    signed char    jewel[JEWEL_SLOTS];        // worn, JEWEL_COUNT for an empty slot
    unsigned       abilities_known;           // bit per Ability (psionics.h)
    unsigned char  food[16];                  // how many of each Food you carry (food.h)

    /* Version 36: the bag (gear.h). Last in the record, and a multiple of 8
       bytes, so a version-35 save comes forward by opening a gap here. The
       bit fields above are kept but no longer read once this is set. */
    int            gear_version;              // 0: not filled in yet
    BagItem        bag[BAG_MAX];
    unsigned char  weapon_grade, armor_grade; // of the weapon and armor in hand (Grade)
    // Ready for a fight: one special attack and one spell, each one more than
    // its Technique or Ability; 0 for the first you know (technique.h, psionics.h).
    unsigned char  tech_ready, ability_ready;
} PlayerRecord;

typedef struct {
    Ship fleet[FLEET_MAX];
    int  active;                       // index into fleet, -1 if none
    PartSpec stored[STORAGE_MAX];      // spare parts, fleet-wide
    int      stored_count;
    /* 41: what each hull's remote turret mounts hold (hardpoint parts), by
       fleet slot. Last, so an older save opens a gap here (save.c). */
    Fitted   turret_gun[FLEET_MAX][TURRET_MAX];
} FleetRecord;

typedef struct {
    Mission board[GEO_DISTRICT_COUNT][MFACTION_COUNT][MISSION_BOARD_SIZE];   // each office its own
    Mission active[MAX_ACTIVE_MISSIONS];
    int     active_count;
} MissionRecord;

typedef struct {
    int hull[GEO_STATION_COUNT];   // each station's port, in open space
} PortRecord;

typedef struct {
    unsigned minutes;        // game minutes since the start of day 1
    float    carry;          // fraction of a minute not yet counted
} TimeRecord;

typedef struct {
    unsigned rng;        // the world's dice
    int      last_day;   // the last day the daily update ran for
} DailyRecord;

/* A hollow asteroid with something living in it: turned up now and then in
   open space, landed on, cleared out. One at a time. */
typedef struct {
    int      active;     // one is out there
    int      spent;      // been inside: no more landing, gone once out of range
    float    x, y;       // where, in space
    unsigned seed;       // its rooms, which are made again from this
    int      danger;     // 0..3, by how far out it is (a hideout's: its bounty's threat)
    int      threat;     // the threat level where it sits: what its kills pay
    int      cursed;     // way out (threat 9+): alien growth inside, not rock
    int      inside;     // the player is in it now
    // A bounty's hideout (mission.h holed_up), or 0: whose, and where they wait.
    unsigned bounty_id;
    char     boss[28];
    int      boss_x, boss_y;   // the boss's own spot (its home), to know them by
} CaveRecord;

/* Quick slots, 1 to 0 on the keyboard and round a dial on a pad: each a
   spell or a special attack (quick.h). Each player's own, like the record. */
#define QUICK_SLOTS 10
typedef struct {
    unsigned char slot[QUICK_SLOTS];   // 0 empty; 1 + an Ability; QUICK_TECH + a Technique
    /* Kept here, in what were two spare bytes, so no save changes shape:
       fallen asleep on your feet (rest.h), and not yet slept it off. */
    unsigned char exhausted;
    unsigned char pad;
    unsigned      seen_abilities;      // what has been offered a slot already, as learned
    unsigned      seen_techs;
} QuickRecord;

/* Each of your ships' insides as you have furnished them (station_map.h's
   ship interiors), by fleet slot: laid over the yard's own furniture when
   you board her. Only for the hull it was made in (a slot sold and filled
   again starts as the yard made it). Each player's own, like the fleet. */
#define SHIP_DECOR_PIECES 160
typedef struct {
    unsigned char hull;        // 1 + the ShipClass it was furnished in; 0 as the yard made it
    unsigned char style;       // ...and its style
    short         count;
    HomePiece     pieces[SHIP_DECOR_PIECES];
} ShipDecor;
typedef struct {
    ShipDecor      ship[FLEET_MAX];
    /* Which of each ship's panels are broken (ship_wear.h), a bit each, bow
       first, by fleet slot. */
    unsigned short broken[FLEET_MAX];
} ShipDecorRecord;

typedef struct {
    TimeRecord    time;
    DailyRecord   daily;
    PlayerRecord  player;
    FleetRecord   ships;
    MissionRecord missions;
    PortRecord    port;
    Person        people[PEOPLE_MAX];
    int           people_count;
    int           influence[FACTION_COUNT];
    Rumor         rumors[RUMOR_MAX];
    ArtifactState artifacts[ARTIFACT_COUNT];
    Foe           foes[FOE_MAX];
    int           foe_count;
    Job           jobs[JOB_MAX];
    CaveRecord    cave;
    RefineRecord  refine;
    JournalRecord journal;
    StoryRecord   story;
    MailRecord    mail;
    BrokerRecord  broker;
    ScrapRecord   scrap;     // 37: last, so older worlds just end before it
    HomeRecord    homes;     // 38: after that, for the same reason
    QuickRecord   quick;     // 39: the same again
    ShipDecorRecord ship_decor;   // 40: and again
} World;

extern World world;

#endif // WORLD_H
