#include "stock.h"
#include "geo.h"
#include "mission.h"

#include <string.h>

typedef struct {
    const char* district;
    const char* ships[9];
    const char* parts[13];
    const char* gear[16];
} Stock;

/* By district name (geo.c), each list ended by NULL. A district with no
   entry, or a counter with an empty list, sells nothing of that kind. */
static const Stock STOCK[] = {
    // Kestrel Port's hub: where you start. Ship work: the small hulls and the basics.
    { "The Hub",
      { "Scout", "Fighter", "Bomber", "Torpedo Ship", NULL },
      { "Mining Laser", "Cannon", "Cannon Ammo x50", "Auto-Miner Mk1", "Auto-Limpet Mk1",
        "Shield Mk1", "Ammo Fab Mk1", NULL },
      { "Knife", "Lead pipe", "Laser pistol", "Padded vest", "Armored coat",
        "Copper ring", "Quartz pendant", "Runner's wristband", NULL } },

    // Refining: everything for cutting rock, up to the best auto-miner there is.
    { "Foundry Row",
      { NULL },
      { "Mining Laser", "Cannon Ammo x50", "Auto-Miner Mk1", "Auto-Miner Mk2", "Auto-Miner Mk3",
        "Auto-Limpet Mk1", "Auto-Limpet Mk2", NULL },
      { NULL } },

    // Helion's: the clever parts. Shields and fabricators, the better drones.
    { "Exchange",
      { NULL },
      { "Cannon Ammo x50", "Shield Mk1", "Shield Mk2", "Ammo Fab Mk1", "Ammo Fab Mk2",
        "Auto-Miner Mk2", "Auto-Limpet Mk2", NULL },
      { NULL } },

    // The mercenaries' deck: guns, for the ship and for you, and the heavy armor.
    { "Lantern Deck",
      { NULL },
      { "Cannon", "Cannon Ammo x50", "Shield Mk1", "Shield Mk2", "Ammo Fab Mk1", "Ammo Fab Mk2", NULL },
      { "Knife", "Sabre", "Laser pistol", "Plasma rifle", "Padded vest", "Armored coat",
        "Plate harness", "Copper ring", "Quartz pendant", "Runner's wristband", "Silver anklet",
        "Iron torc", NULL } },

    // The Governor's yard, far out at Halcyon: warships and the capitals.
    { "Gate Ward",
      { "Fighter", "Frigate", "Support ship", "Battlecruiser", "Dreadnought", NULL },
      { NULL },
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
    return s && listed(s->parts, 13, item_name);
}

int stock_gear(int district, const char* gear_name) {
    if (district < 0) return 1;
    const Stock* s = stock_of(district);
    return s && listed(s->gear, 16, gear_name);
}

int stock_board_size(int district) {
    static const int BY_SIZE[] = { [DSIZE_OUTPOST] = 2, [DSIZE_MEDIUM] = 3, [DSIZE_LARGE] = 4 };
    int n = BY_SIZE[geo_district(district)->size];
    return n < MISSION_BOARD_SIZE ? n : MISSION_BOARD_SIZE;
}
