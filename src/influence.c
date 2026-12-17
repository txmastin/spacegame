#include "influence.h"
#include "world.h"
#include "geo.h"
#include "mission.h"

static const Faction GROUPS[][3] = {
    { FACTION_MERCENARY_GUILD, FACTION_PSIONIC_ORDER, FACTION_NONE },
    { FACTION_HELION, FACTION_PORT_DEVELOPMENT, FACTION_NONE },
    { FACTION_PORT_AUTHORITY, FACTION_BLACK_MARKET, FACTION_PIRATES },
};
#define GROUP_COUNT ((int)(sizeof(GROUPS) / sizeof(GROUPS[0])))

static int group_of(Faction f) {
    for (int g = 0; g < GROUP_COUNT; g++)
        for (int i = 0; i < 3; i++)
            if (GROUPS[g][i] == f) return g;
    return -1;
}

void influence_init(void) {
    for (int f = 0; f < FACTION_COUNT; f++) world.influence[f] = INFLUENCE_START;
}

int influence_get(Faction f) {
    if (f < 0 || f >= FACTION_COUNT) return 0;
    return world.influence[f];
}

int influence_help(Faction f, int amount) {
    int g = group_of(f);
    if (g < 0 || amount <= 0) return 0;

    // One point at a time from whichever rival has the most to spare, so the
    // cost is shared and the floor is respected.
    int moved = 0;
    for (int n = 0; n < amount; n++) {
        Faction richest = FACTION_NONE;
        for (int i = 0; i < 3; i++) {
            Faction r = GROUPS[g][i];
            if (r == FACTION_NONE || r == f) continue;
            if (world.influence[r] <= INFLUENCE_FLOOR) continue;
            if (richest == FACTION_NONE || world.influence[r] > world.influence[richest])
                richest = r;
        }
        if (richest == FACTION_NONE) break;
        world.influence[richest]--;
        world.influence[f]++;
        moved++;
    }
    return moved;
}

Faction influence_desk_faction(int mission_faction) {
    switch (mission_faction) {
        case MFACTION_DEVELOPMENT:    return FACTION_PORT_DEVELOPMENT;
        case MFACTION_PORT_AUTHORITY: return FACTION_PORT_AUTHORITY;
        case MFACTION_HIGH_TECH:      return FACTION_HELION;
        case MFACTION_BLACKMARKET:    return FACTION_BLACK_MARKET;
        default:                      return FACTION_NONE;
    }
}

Faction influence_district_leader(int district) {
    Faction home = geo_district(district)->home_faction;
    int g = group_of(home);
    if (g < 0) return home;

    Faction best = home;
    for (int i = 0; i < 3; i++) {
        Faction r = GROUPS[g][i];
        if (r == FACTION_NONE || r == home) continue;
        if (world.influence[r] * 2 > world.influence[home] * 3 &&
            world.influence[r] > world.influence[best])
            best = r;
    }
    return best;
}
