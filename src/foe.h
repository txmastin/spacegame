#ifndef FOE_H
#define FOE_H

#include "gear.h"
#include "walker.h"

/* Hostile things on foot: vermin in the service passages, thugs on the way
   to the outposts, pirates holding the far end of Halcyon. They stand where
   they are, visible, until they notice you; then a fight starts in place.

   The world never scales to you: a passage that killed you early stays
   exactly as dangerous. The fallen come back a few days later. No graphics
   here. */

#define FOE_MAX       128
#define FOE_RESPAWN_DAYS 3

typedef enum {
    FOE_VERMIN,
    FOE_THUG,
    FOE_PIRATE,
    FOE_PIRATE_CAPTAIN,
    // The station's own machines, hacked into turning on people.
    FOE_SWEEPER,
    FOE_DRONE,
    FOE_BUTLER,
    FOE_LOADER,
    FOE_TURRET,
    FOE_KIND_COUNT
} FoeKind;

typedef struct {
    const char* name;
    int    health;
    Weapon weapon;
    int    skill;          // with that weapon, 1..100
    int    protection;
    float  turn_seconds;   // how long their timer takes to fill
    int    move;           // tiles per turn
    int    tier;           // how threatening, 1..5, for what you learn from them
    int    sight;          // tiles they notice you from, lights up
    int    credits_min, credits_max;
    unsigned char r, g, b; // clothes, for the placeholder art
    int    small;          // one tile tall, health bar low
    // Robots are drawn from the starship pack rather than as people:
    const char* art;       // its strip in animated/ (frames > 1) or props/, else NULL
    int    frames, frame_ms;
} FoeDef;

// Hacked machinery rather than people or vermin.
int foe_is_robot(FoeKind kind);

typedef struct {
    unsigned char kind;
    unsigned char alive;
    signed char   station;
    signed char   group;     // foes in a group fight together
    short         x, y;
    short         home_x, home_y;
    Facing        facing;
    int           down_day;  // when they fell
} Foe;

const FoeDef* foe_def(FoeKind kind);

/* What this one fights with and in: people pick from what their kind carries,
   at a grade their tier runs to; machines use their own parts (armor none).
   The same every time for the same foe, so what it fought with is what it
   drops. */
void foe_gear(int index, Weapon* weapon, Grade* weapon_grade, Armor* armor, Grade* armor_grade);

void foes_generate(void);     // needs station_map_init()
int  foe_count(void);
Foe* foe_get(int i);

// The living foe standing on (x, y), or -1.
int foe_at(int station, int x, int y);

// One more, standing at (x, y) on `station`'s map (a cave's, say). 0 if full.
int  foe_add(FoeKind kind, int station, int x, int y, int group);
/* A one-off: someone sent to waylay you (a job's ambush). Their own group,
   and once down they stay down; one still standing is gone by morning. */
#define FOE_GROUP_AMBUSH 120
int  foe_add_ambusher(FoeKind kind, int station, int x, int y);

// Takes one off the list (later ones move down: never with a fight on).
void foe_remove(int i);
// Takes every foe off `station`'s map, alive or not.
void foes_remove_station(int station);

// The fallen return home after a few days. Called by the daily update.
void foes_daily(int today);

#endif // FOE_H
