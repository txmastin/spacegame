#include "stock.h"
#include "geo.h"
#include "mission.h"

#include <string.h>

typedef struct {
    const char* district;
    const char* ships[9];
    const char* parts[64];
    const char* gear[40];
} Stock;

/* By district name (geo.c), each list ended by NULL. A district with no
   entry, or a counter with an empty list, sells nothing of that kind. */
static const Stock STOCK[] = {
    // Kestrel Port's hub: where you start. Ship work: the small hulls and the basics.
    { "The Hub",
      { "Scout", "Fighter", "Bomber", "Torpedo Ship", NULL },
      { "Power System (S)", "Thrusters (S)", "Flight Computer (S)", "Mining Laser (S)", "Cannon (S)", "Cannon Ammo x50",
        "Auto-Miner (S)", "Rover Drone (S)", "Shield (S)", "Ammo Fab (S)", "Ore Refiner (S)",
        "Autocannon (S)", "Rocket Pod (S)", "Rockets x10", "Sensor (S)", "Remote Turret (S)", NULL },
      { "Knife", "Combat knife", "Lead pipe", "Wrench", "Stun baton", "Machete", "Laser pistol", "Slug pistol",
        "Padded vest", "Flak jacket", "Armored coat",
        "Copper ring", "Quartz pendant", "Runner's wristband", NULL } },

    // Refining: everything for cutting rock, up to the best auto-miner there is.
    { "Foundry Row",
      { NULL },
      { "Power System (S)", "Power System (M)", "Thrusters (M)", "Mining Laser (S)", "Mining Laser (M)",
        "Mining Laser (L)", "Cannon Ammo x50", "Auto-Miner (S)", "Auto-Miner (M)", "Auto-Miner (L)",
        "Rover Drone (S)", "Rover Drone (M)", "Rover Drone (L)", "Ore Refiner (S)", "Ore Refiner (M)",
        "Ore Refiner (L)", NULL },
      { NULL } },

    // Helion's: the clever parts. Shields and fabricators, the better drones.
    { "Exchange",
      { NULL },
      { "Power System (M)", "Power System (L)", "Flight Computer (S)", "Cannon Ammo x50", "Shield (S)", "Shield (M)", "Shield (L)",
        "Ammo Fab (S)", "Ammo Fab (M)", "Ammo Fab (L)", "Auto-Miner (M)", "Rover Drone (M)",
        // and the strange ones: energy weapons, and the tricks
        "Plasma Caster (S)", "Plasma Caster (M)", "Ion Pulser (S)", "Ion Pulser (M)",
        "Arc Projector (S)", "Arc Projector (M)", "Wave Emitter (S)", "Wave Emitter (M)",
        "EMP Burst (S)", "EMP Burst (M)", "Cloak (S)", "Cloak (M)", "Blink Drive (S)", "Blink Drive (M)",
        "Sensor (S)", "Sensor (M)", "Sensor (L)", "Holo Decoy (S)", "Holo Decoy (M)",
        "Barrier (S)", "Barrier (M)", "Overdrive (S)", NULL },
      { NULL } },

    // The mercenaries' deck: guns, for the ship and for you, and the heavy armor.
    { "Lantern Deck",
      { NULL },
      { "Thrusters (S)", "Thrusters (M)", "Thrusters (L)", "Cannon (S)", "Cannon (M)", "Cannon (L)",
        "Beam Laser (S)", "Beam Laser (M)", "Beam Laser (L)", "Cannon Ammo x50", "Shield (S)", "Shield (M)", "Ammo Fab (S)", "Ammo Fab (M)",
        "Autocannon (S)", "Autocannon (M)", "Autocannon (L)", "Flak Cannon (S)", "Flak Cannon (M)",
        "Flak Cannon (L)", "Spin Driver (S)", "Spin Driver (M)", "Spin Driver (L)",
        "Rocket Pod (S)", "Rocket Pod (M)", "Rocket Pod (L)", "Rockets x10", "Bomb Rack (S)",
        "Bomb Rack (M)", "Bombs x5", "Seeker Launcher (S)", "Point Defense (S)", "Point Defense (M)",
        "Chaff Launcher (S)", "Chaff Launcher (M)", "Remote Turret (S)", "Remote Turret (M)", NULL },
      { "Knife", "Combat knife", "Vibro-knife", "Stun baton", "Shock maul", "Sabre", "Machete", "Mono-edge blade",
        "Laser pistol", "Slug pistol", "Ion pistol", "SMG", "Scattergun", "Plasma rifle", "Rail carbine",
        "Padded vest", "Flak jacket", "Armored coat", "Ballistic weave", "Plate harness", "Hardsuit", "Exo-frame",
        "Copper ring", "Quartz pendant", "Runner's wristband", "Silver anklet",
        "Iron torc", NULL } },

    // The Governor's yard, far out at Halcyon: warships and the capitals.
    { "Gate Ward",
      { "Fighter", "Frigate", "Support ship", "Battlecruiser", "Dreadnought", NULL },
      { "Power System (L)", "Thrusters (L)", "Cannon (L)", "Beam Laser (L)", "Shield (L)", "Cannon Ammo x50",
        "Railgun (S)", "Railgun (M)", "Railgun (L)", "Torpedo Tube (S)", "Torpedo Tube (M)",
        "Torpedo Tube (L)", "Torpedoes x2", "Seeker Launcher (S)", "Seeker Launcher (M)",
        "Seeker Launcher (L)", "Rockets x10", "Bomb Rack (L)", "Bombs x5", "Plasma Caster (L)",
        "Ion Pulser (L)", "Arc Projector (L)", "Wave Emitter (L)", "Point Defense (L)",
        "EMP Burst (L)", "Cloak (L)", "Blink Drive (L)", "Holo Decoy (L)", "Chaff Launcher (L)",
        "Overdrive (M)", "Overdrive (L)", "Barrier (L)", "Remote Turret (L)", NULL },
      { NULL } },
};
#define STOCK_COUNT ((int)(sizeof(STOCK) / sizeof(STOCK[0])))

static int open_district = -1;

void stock_at(int district) { open_district = district; }
int  stock_district(void)   { return open_district; }

static const Stock* stock_of(int district) {
    if (district < 0) return NULL;
    const char* name = geo_district(district)->name;
    for (int i = 0; i < STOCK_COUNT; i++)
        if (!strcmp(STOCK[i].district, name)) return &STOCK[i];
    return NULL;
}

static int listed(const char* const* list, int max, const char* name) {
    for (int i = 0; i < max && list[i]; i++)
        if (!strcmp(list[i], name)) return 1;
    return 0;
}

// -1 (no counter open) shows everything: nothing should ever come up empty by accident.
int stock_ship(int district, const char* class_name) {
    if (district < 0) return 1;
    const Stock* s = stock_of(district);
    return s && listed(s->ships, 9, class_name);
}

int stock_part(int district, const char* item_name) {
    if (district < 0) return 1;
    const Stock* s = stock_of(district);
    return s && listed(s->parts, 64, item_name);
}

int stock_gear(int district, const char* gear_name) {
    if (district < 0) return 1;
    const Stock* s = stock_of(district);
    return s && listed(s->gear, 40, gear_name);
}

int stock_board_size(int district) {
    static const int BY_SIZE[] = { [DSIZE_OUTPOST] = 2, [DSIZE_MEDIUM] = 3, [DSIZE_LARGE] = 4 };
    int n = BY_SIZE[geo_district(district)->size];
    return n < MISSION_BOARD_SIZE ? n : MISSION_BOARD_SIZE;
}
