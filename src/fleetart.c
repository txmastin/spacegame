#include "fleetart.h"

#include <stdlib.h>
#include <string.h>

#define NAIRAN   "assets/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Designs - Base/PNGs"
#define NAUTOLAN "assets/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Designs - Base/PNGs"
#define KLAED    "assets/Foozle_2DS0012_Void_EnemyFleet_1/Kla'ed/Base/PNGs"

#define HULL(label, file, scale) { label, { file, 64, 64, 1, 0 }, scale }

/* The light hulls come first in every line, so a pick can just choose a range.
   Heavier designs are drawn a little larger to read as the tougher ship. */
#define LIGHT_SCALE 1.0f
#define HEAVY_SCALE 1.2f

static const FleetHull KLAED_LINE[] = {
    HULL("Scout",        KLAED "/Kla'ed - Scout - Base.png",        LIGHT_SCALE),
    HULL("Fighter",      KLAED "/Kla'ed - Fighter - Base.png",      LIGHT_SCALE),
    HULL("Bomber",       KLAED "/Kla'ed - Bomber - Base.png",       LIGHT_SCALE),
    HULL("Support ship", KLAED "/Kla'ed - Support ship - Base.png", HEAVY_SCALE),
    HULL("Torpedo Ship", KLAED "/Kla'ed - Torpedo Ship - Base.png", HEAVY_SCALE),
    HULL("Frigate",      KLAED "/Kla'ed - Frigate - Base.png",      HEAVY_SCALE),
};

static const FleetHull NAIRAN_LINE[] = {
    HULL("Scout",        NAIRAN "/Nairan - Scout - Base.png",        LIGHT_SCALE),
    HULL("Fighter",      NAIRAN "/Nairan - Fighter - Base.png",      LIGHT_SCALE),
    HULL("Bomber",       NAIRAN "/Nairan - Bomber - Base.png",       LIGHT_SCALE),
    HULL("Support Ship", NAIRAN "/Nairan - Support Ship - Base.png", HEAVY_SCALE),
    HULL("Torpedo Ship", NAIRAN "/Nairan - Torpedo Ship - Base.png", HEAVY_SCALE),
    HULL("Frigate",      NAIRAN "/Nairan - Frigate - Base.png",      HEAVY_SCALE),
};

static const FleetHull NAUTOLAN_LINE[] = {
    HULL("Scout",        NAUTOLAN "/Nautolan Ship - Scout - Base.png",   LIGHT_SCALE),
    HULL("Fighter",      NAUTOLAN "/Nautolan Ship - Fighter - Base.png", LIGHT_SCALE),
    HULL("Bomber",       NAUTOLAN "/Nautolan Ship - Bomber - Base.png",  LIGHT_SCALE),
    HULL("Support",      NAUTOLAN "/Nautolan Ship - Support - Base.png", HEAVY_SCALE),
    HULL("Torpedo Ship", NAUTOLAN "/Nautolan Ship - Torpedo Ship.png",   HEAVY_SCALE),
    HULL("Frigate",      NAUTOLAN "/Nautolan Ship - Frigate - Base.png", HEAVY_SCALE),
};

// Where the light hulls stop and the heavier ones begin in each line above.
#define LIGHT_HULLS 3

#define NAIRAN_FX   "assets/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Weapon Effects - Projectiles/PNGs"
#define NAUTOLAN_FX "assets/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Weapon Effects - Projectiles/PNGs"
#define KLAED_FX    "assets/Foozle_2DS0012_Void_EnemyFleet_1/Kla'ed/Projectiles/PNGs"

/* Standard armament, one per line. Rays are the same shape in every pack --
   four 18x38 tiles -- but each is drawn in its own colours. */
static const SpriteSheet FLEET_CANNON[FLEET_ART_COUNT] = {
    { KLAED_FX    "/Kla'ed - Bullet.png",    4, 16, 4, 55 },
    { NAIRAN_FX   "/Nairan - Bolt.png",      9,  9, 5, 55 },
    { NAUTOLAN_FX "/Nautolan - Bullet.png",  9, 12, 8, 55 },
};

static const SpriteSheet FLEET_BEAM[FLEET_ART_COUNT] = {
    { KLAED_FX    "/Kla'ed - Ray.png",      18, 38, 4, 45 },
    { NAIRAN_FX   "/Nairan - Ray.png",      18, 38, 4, 45 },
    { NAUTOLAN_FX "/Nautolan - Ray.png",    18, 38, 4, 45 },
};

static FleetArt clamp_fleet(FleetArt fleet) {
    if (fleet < 0 || fleet >= FLEET_ART_COUNT) return FLEET_KLAED;
    return fleet;
}

const SpriteSheet* fleet_cannon(FleetArt fleet) { return &FLEET_CANNON[clamp_fleet(fleet)]; }
const SpriteSheet* fleet_beam(FleetArt fleet)   { return &FLEET_BEAM[clamp_fleet(fleet)]; }

static const FleetHull* line_of(FleetArt fleet, int* count) {
    switch (fleet) {
        case FLEET_NAIRAN:
            *count = (int)(sizeof(NAIRAN_LINE) / sizeof(NAIRAN_LINE[0]));
            return NAIRAN_LINE;
        case FLEET_NAUTOLAN:
            *count = (int)(sizeof(NAUTOLAN_LINE) / sizeof(NAUTOLAN_LINE[0]));
            return NAUTOLAN_LINE;
        case FLEET_KLAED:
        default:
            *count = (int)(sizeof(KLAED_LINE) / sizeof(KLAED_LINE[0]));
            return KLAED_LINE;
    }
}

int fleet_hull_count(FleetArt fleet) {
    int count = 0;
    line_of(fleet, &count);
    return count;
}

const FleetHull* fleet_hull(FleetArt fleet, int index) {
    int count = 0;
    const FleetHull* line = line_of(fleet, &count);
    if (index < 0 || index >= count) return &line[0];
    return &line[index];
}

int fleet_pick_light(FleetArt fleet) {
    int count = 0;
    line_of(fleet, &count);
    int pool = (count < LIGHT_HULLS) ? count : LIGHT_HULLS;
    return rand() % pool;
}

int fleet_pick_heavy(FleetArt fleet) {
    int count = 0;
    line_of(fleet, &count);
    if (count <= LIGHT_HULLS) return count - 1;
    return LIGHT_HULLS + rand() % (count - LIGHT_HULLS);
}

int fleet_hull_named(FleetArt fleet, const char* name) {
    int count = 0;
    const FleetHull* line = line_of(fleet, &count);
    for (int i = 0; i < count; i++)
        if (!strcmp(line[i].name, name)) return i;
    return 0;
}
