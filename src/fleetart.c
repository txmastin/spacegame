#include "fleetart.h"

#include <stdlib.h>
#include <string.h>

#define NAIRAN   "assets/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Designs - Base/PNGs"
#define NAUTOLAN "assets/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Designs - Base/PNGs"
#define KLAED    "assets/Foozle_2DS0012_Void_EnemyFleet_1/Kla'ed/Base/PNGs"

#define KLAED_ENG    "assets/Foozle_2DS0012_Void_EnemyFleet_1/Kla'ed/Engine/PNGs/Kla'ed - "
#define NAIRAN_ENG   "assets/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Engine Effects/PNGs/Nairan - "
#define NAUTOLAN_ENG "assets/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Engine Effects/PNGs/Nautolan Ship - "

// A hull, and the engine flame sheet drawn behind it (the same frame size).
#define HULL(label, file, engine) { label, { file, 64, 64, 1, 0 }, engine }

/* The light hulls come first in every line, so a pick can just choose a range.
   Heavier designs read as tougher from their art alone: every hull is drawn at
   the shared PIXEL_SCALE. */

static const FleetHull KLAED_LINE[] = {
    HULL("Scout",        KLAED "/Kla'ed - Scout - Base.png", KLAED_ENG "Scout - Engine.png"),
    HULL("Fighter",      KLAED "/Kla'ed - Fighter - Base.png", KLAED_ENG "Fighter - Engine.png"),
    HULL("Bomber",       KLAED "/Kla'ed - Bomber - Base.png", KLAED_ENG "Bomber - Engine.png"),
    HULL("Support ship", KLAED "/Kla'ed - Support ship - Base.png", KLAED_ENG "Support ship - Engine.png"),
    HULL("Torpedo Ship", KLAED "/Kla'ed - Torpedo Ship - Base.png", KLAED_ENG "Torpedo Ship - Engine.png"),
    HULL("Frigate",      KLAED "/Kla'ed - Frigate - Base.png", KLAED_ENG "Frigate - Engine.png"),
};

static const FleetHull NAIRAN_LINE[] = {
    HULL("Scout",        NAIRAN "/Nairan - Scout - Base.png", NAIRAN_ENG "Scout - Engine.png"),
    HULL("Fighter",      NAIRAN "/Nairan - Fighter - Base.png", NAIRAN_ENG "Fighter - Engine.png"),
    HULL("Bomber",       NAIRAN "/Nairan - Bomber - Base.png", NAIRAN_ENG "Bomber - Engine.png"),
    HULL("Support Ship", NAIRAN "/Nairan - Support Ship - Base.png", NAIRAN_ENG "Support Ship - Engine.png"),
    HULL("Torpedo Ship", NAIRAN "/Nairan - Torpedo Ship - Base.png", NAIRAN_ENG "Torpedo Ship - Engine.png"),
    HULL("Frigate",      NAIRAN "/Nairan - Frigate - Base.png", NAIRAN_ENG "Frigate - Engine.png"),
};

static const FleetHull NAUTOLAN_LINE[] = {
    HULL("Scout",        NAUTOLAN "/Nautolan Ship - Scout - Base.png", NAUTOLAN_ENG "Scout - Engine Effect.png"),
    HULL("Fighter",      NAUTOLAN "/Nautolan Ship - Fighter - Base.png", NAUTOLAN_ENG "Fighter - Engine Effect.png"),
    HULL("Bomber",       NAUTOLAN "/Nautolan Ship - Bomber - Base.png", NAUTOLAN_ENG "Bomber - Engine Effect.png"),
    HULL("Support",      NAUTOLAN "/Nautolan Ship - Support - Base.png", NAUTOLAN_ENG "Support - Engine Effect.png"),
    HULL("Torpedo Ship", NAUTOLAN "/Nautolan Ship - Torpedo Ship.png", NAUTOLAN_ENG "Torpedo Ship - Engine Effect.png"),
    HULL("Frigate",      NAUTOLAN "/Nautolan Ship - Frigate - Base.png", NAUTOLAN_ENG "Frigate - Engine Effect.png"),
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

FleetArt fleet_pick_line(void) { return (FleetArt)(rand() % FLEET_ART_COUNT); }

int fleet_pick_flashy(int odds) { return odds > 0 && rand() % odds == 0; }

/* One patrol design per station. The colours are kept off everyone else's
   livery (npc.c leaves out the blues, greens and reds). */
static const PoliceLook POLICE[] = {
    { FLEET_NAUTOLAN, "Fighter", {  90, 125, 255, 255 } },   // Kestrel Port: royal blue
    { FLEET_KLAED,    "Frigate", {  80, 235, 120, 255 } },   // Meridian: emerald
    { FLEET_NAIRAN,   "Fighter", { 255,  85,  95, 255 } },   // Halcyon: crimson
};

const PoliceLook* fleet_police(int station) {
    int n = (int)(sizeof(POLICE) / sizeof(POLICE[0]));
    return &POLICE[station >= 0 && station < n ? station : 0];
}

int fleet_hull_named(FleetArt fleet, const char* name) {
    int count = 0;
    const FleetHull* line = line_of(fleet, &count);
    for (int i = 0; i < count; i++)
        if (!strcmp(line[i].name, name)) return i;
    return 0;
}
