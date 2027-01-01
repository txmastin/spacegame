#include "session.h"
#include "ship.h"
#include "ship_wear.h"
#include "pixel.h"
#include "world.h"
#include "credits.h"

#include <stdio.h>
#include <string.h>

#define AUX_MAX_LEVEL 3
#define SHIP_AMMO_CAPACITY 400

/* The fleet and the parts you own live in world.ships, so they are saved.
   Hulls are bought at the shipyard and fitted individually, so a module bolted
   to one ship is not available to another. */

static Uint32 last_damage_time = 0;
static Uint32 last_regen_tick = 0;

/* Where the art lives. Hulls are one frame; shields, bullets and rays are
   strips. The Kla'ed pack has no Support ship shield, so that hull falls back
   to the plain bubble. */
#define KLAED "assets/Foozle_2DS0012_Void_EnemyFleet_1/Kla'ed"
#define HULL_ART(ship, size)  { KLAED "/Base/PNGs/Kla'ed - " ship " - Base.png", \
                                size, size, 1, 0 }
#define SHIELD_ART(ship, size, n) { KLAED "/Shield/PNGs/Kla'ed - " ship " - Shield.png", \
                                    size, size, n, 70 }
#define NO_SHIELD             { NULL, 0, 0, 0, 0 }

#define ART_BULLET     { KLAED "/Projectiles/PNGs/Kla'ed - Bullet.png",      4, 16, 4, 55 }
#define ART_BIG_BULLET { KLAED "/Projectiles/PNGs/Kla'ed - Big Bullet.png",  8, 16, 4, 55 }
#define ART_TORPEDO    { KLAED "/Projectiles/PNGs/Kla'ed - Torpedo.png",    11, 32, 3, 70 }
#define ART_RAY        { KLAED "/Projectiles/PNGs/Kla'ed - Ray.png",        18, 38, 4, 45 }
#define ART_WAVE       { KLAED "/Projectiles/PNGs/Kla'ed - Wave.png",       64, 64, 6, 60 }

/* The hit box a hull with no class to speak of falls back to -- about a
   Scout's, which is what the ship was before the sprites went in. In art
   pixels, like the hit sizes below. */
#define DEFAULT_HIT_SIZE 17

/* The line-up. Price and hull climb all the way up; guns and auxiliaries do
   not move in step, because the hulls have different jobs -- the torpedo boat
   and the support ship carry payload where the bomber carries guns. Four
   hardpoints and nine auxiliaries are the ceilings the arrays are sized for.
   The Scout keeps two hardpoints: the free starter has to be able to carry a
   cannon beside the laser it comes with. The capitals are drawn from 128px
   frames, so at the shared PIXEL_SCALE they are twice the size on screen.
   Slot sizes are 1 small, 2 medium, 3 large; the big guns sit on the nose. */
static const ShipClassDef SHIP_CLASSES[SHIP_CLASS_COUNT] = {
    { "Scout",          3200, 2, 3,  90, 17,
      HULL_ART("Scout", 64),        SHIELD_ART("Scout", 64, 14),
      ART_BULLET,     ART_RAY,
      {1,1}, {1,1,1}, 1, 1.0f  },

    { "Fighter",        6500, 2, 4, 120, 19,
      HULL_ART("Fighter", 64),      SHIELD_ART("Fighter", 64, 10),
      ART_BULLET,     ART_RAY,
      {2,1}, {1,1,1,1}, 1, 1.15f  },

    { "Bomber",        11000, 3, 4, 160, 23,
      HULL_ART("Bomber", 64),       SHIELD_ART("Bomber", 64, 6),
      ART_BIG_BULLET, ART_RAY,
      {2,2,1}, {2,1,1,1}, 2, 1.6f  },

    { "Torpedo Ship",  15000, 2, 5, 190, 26,
      HULL_ART("Torpedo Ship", 64), SHIELD_ART("Torpedo Ship", 64, 10),
      ART_TORPEDO,    ART_RAY,
      {3,1}, {2,2,1,1,1}, 2, 1.8f  },

    { "Frigate",       24000, 3, 6, 240, 29,
      HULL_ART("Frigate", 64),      SHIELD_ART("Frigate", 64, 40),
      ART_BIG_BULLET, ART_RAY,
      {2,2,2}, {2,2,1,1,1,1}, 2, 2.4f  },

    { "Support ship",  30000, 2, 7, 220, 21,
      HULL_ART("Support ship", 64), NO_SHIELD,
      ART_BULLET,     ART_RAY,
      {1,1}, {3,2,2,1,1,1,1}, 2, 2.2f  },

    { "Battlecruiser", 48000, 4, 8, 340, 62,
      HULL_ART("Battlecruiser", 128), SHIELD_ART("Battlecruiser", 128, 16),
      ART_BIG_BULLET, ART_RAY,
      {3,3,2,2}, {3,2,2,2,1,1,1,1}, 3, 3.5f  },

    { "Dreadnought",   75000, 4, 9, 460, 69,
      HULL_ART("Dreadnought", 128), SHIELD_ART("Dreadnought", 128, 10),
      ART_BIG_BULLET, ART_RAY,
      {3,3,3,2}, {3,3,2,2,2,1,1,1,1}, 3, 4.5f  },
};

/* ---------- styles: each class in each shipwright's art ---------- */

#define NAIRAN_DIR   "assets/Foozle_2DS0013_Void_EnemyFleet_2/Nairan"
#define NAUTOLAN_DIR "assets/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan"

static const char* const STYLE_NAMES[SHIP_STYLE_COUNT] = { "Kla'ed", "Nairan", "Nautolan" };

const char* ship_style_name(int style) {
    return style >= 0 && style < SHIP_STYLE_COUNT ? STYLE_NAMES[style] : STYLE_NAMES[0];
}

/* Each pack's name for each class, in SHIP_CLASSES order, and the frames in
   its shield strip (0: it has none). The packs don't quite agree on names. */
static const char* const STYLE_CLASS_NAME[SHIP_STYLE_COUNT][SHIP_CLASS_COUNT] = {
    { "Scout", "Fighter", "Bomber", "Torpedo Ship", "Frigate", "Support ship", "Battlecruiser", "Dreadnought" },
    { "Scout", "Fighter", "Bomber", "Torpedo Ship", "Frigate", "Support Ship", "Battlecruiser", "Dreadnought" },
    { "Scout", "Fighter", "Bomber", "Torpedo Ship", "Frigate", "Support",      "Battlecruiser", "Dreadnought" },
};
static const int SHIELD_FRAMES[SHIP_STYLE_COUNT][SHIP_CLASS_COUNT] = {
    { 14, 10,  6, 10, 40, 0, 16, 10 },
    { 18, 20, 10,  8,  8, 0,  8,  8 },
    { 13, 10, 10,  8, 36, 0, 11, 20 },
};

static int look_ok(int look) { return look >= 0 && look < SHIP_LOOK_COUNT; }

int ship_look_of(const Ship* ship) {
    if (!ship) return 0;
    int style = ship->style >= 0 && ship->style < SHIP_STYLE_COUNT ? ship->style : 0;
    return SHIP_LOOK(ship->ship_class, style);
}

static char look_paths[SHIP_LOOK_COUNT][3][192];   // hull, shield, engine
static SpriteSheet look_hull[SHIP_LOOK_COUNT], look_shield[SHIP_LOOK_COUNT];
static int look_made[SHIP_LOOK_COUNT];

static void make_look(int look) {
    if (look_made[look]) return;
    look_made[look] = 1;
    ShipClass cls = SHIP_LOOK_CLASS(look);
    int style = SHIP_LOOK_STYLE(look);
    const char* n = STYLE_CLASS_NAME[style][cls];
    int size = SHIP_CLASSES[cls].hull.frame_w;
    char* hull = look_paths[look][0];
    char* shield = look_paths[look][1];
    char* engine = look_paths[look][2];
    size_t len = sizeof(look_paths[0][0]);
    switch (style) {
        case SHIP_STYLE_NAIRAN:
            snprintf(hull, len, NAIRAN_DIR "/Designs - Base/PNGs/Nairan - %s - Base.png", n);
            snprintf(shield, len, NAIRAN_DIR "/Shields/PNGs/Nairan - %s - Shield.png", n);
            snprintf(engine, len, NAIRAN_DIR "/Engine Effects/PNGs/Nairan - %s - Engine.png", n);
            break;
        case SHIP_STYLE_NAUTOLAN:
            if (cls == SHIP_CLASS_TORPEDO)   // the one file without "- Base"
                snprintf(hull, len, NAUTOLAN_DIR "/Designs - Base/PNGs/Nautolan Ship - %s.png", n);
            else
                snprintf(hull, len, NAUTOLAN_DIR "/Designs - Base/PNGs/Nautolan Ship - %s - Base.png", n);
            snprintf(shield, len, NAUTOLAN_DIR "/Shields/PNGs/Nautolan Ship - %s - Shield.png", n);
            snprintf(engine, len, NAUTOLAN_DIR "/Engine Effects/PNGs/Nautolan Ship - %s - Engine Effect.png", n);
            break;
        default:
            snprintf(hull, len, KLAED "/Base/PNGs/Kla'ed - %s - Base.png", n);
            snprintf(shield, len, KLAED "/Shield/PNGs/Kla'ed - %s - Shield.png", n);
            snprintf(engine, len, KLAED "/Engine/PNGs/Kla'ed - %s - Engine.png", n);
            break;
    }
    look_hull[look] = (SpriteSheet){ hull, size, size, 1, 0 };
    int frames = SHIELD_FRAMES[style][cls];
    // One Nautolan frigate strip is drawn a pixel short: 63 square.
    int fsize = (style == SHIP_STYLE_NAUTOLAN && cls == SHIP_CLASS_FRIGATE) ? 63 : size;
    look_shield[look] = frames ? (SpriteSheet){ shield, fsize, fsize, frames, 70 } : (SpriteSheet){ NULL, 0, 0, 0, 0 };
}

const SpriteSheet* ship_look_hull(int look) {
    if (!look_ok(look)) look = 0;
    make_look(look);
    return &look_hull[look];
}

const SpriteSheet* ship_look_shield(int look) {
    if (!look_ok(look)) look = 0;
    make_look(look);
    return &look_shield[look];
}

const char* ship_look_engine(int look) {
    if (!look_ok(look)) look = 0;
    make_look(look);
    return look_paths[look][2];
}

/* ---------- what each part does, by size (index 0 = none) ---------- */

static const int   SHIELD_CAPACITY[SIZE_COUNT]      = { 0, 20, 45, 80 };
static const int   SHIELD_REGEN_PER_SEC[SIZE_COUNT] = { 0,  6, 10, 15 };
#define SHIELD_RECHARGE_DELAY_MS 3500

// Share of the laser's own cutting time the auto-miner takes, by its size.
static const float AUTO_MINER_PACE[SIZE_COUNT] = { 1.0f, 1.0f, 0.8f, 0.62f };
static const float ROVER_RANGE[SIZE_COUNT]      = { 0.0f, 900.0f, 1100.0f, 1300.0f };   // out to where the beam reaches, and past
static const int   ROVER_DRONES[SIZE_COUNT]     = { 0, 1, 2, 3 };

// Kilowatts. A Power System gives; everything else takes.
static const int POWER_SUPPLY[SIZE_COUNT] = { 0, 12, 22, 36 };
static const int MODULE_DRAW[MODULE_COUNT][SIZE_COUNT] = {
    [MODULE_MINING_LASER] = { 0, 2, 3, 5 },
    [MODULE_CANNON]       = { 0, 3, 5, 8 },
    [MODULE_BEAM_LASER]   = { 0, 4, 7, 11 },
    [MODULE_AUTOCANNON]   = { 0, 3, 5, 8 },
    [MODULE_FLAK]         = { 0, 3, 5, 8 },
    [MODULE_RAILGUN]      = { 0, 6, 10, 15 },
    [MODULE_PLASMA]       = { 0, 5, 8, 12 },
    [MODULE_SPINNER]      = { 0, 3, 5, 8 },
    [MODULE_WAVE]         = { 0, 6, 9, 13 },
    [MODULE_ION]          = { 0, 5, 8, 11 },
    [MODULE_ARC]          = { 0, 6, 9, 13 },
    [MODULE_ROCKET_POD]   = { 0, 2, 3, 5 },
    [MODULE_SEEKER]       = { 0, 3, 4, 6 },
    [MODULE_TORPEDO]      = { 0, 3, 5, 7 },
    [MODULE_BOMB_RACK]    = { 0, 2, 3, 5 },
};
static const int AUX_DRAW[AUX_COUNT][SIZE_COUNT] = {
    [AUX_AUTO_MINER] = { 0, 1, 2, 3 },
    [AUX_ROVER]      = { 0, 2, 3, 4 },
    [AUX_AMMO_FAB]   = { 0, 2, 3, 5 },
    [AUX_SHIELD]     = { 0, 3, 5, 8 },
    [AUX_REFINER]    = { 0, 2, 4, 6 },
    [AUX_POINT_DEFENSE] = { 0, 3, 5, 7 },
    [AUX_EMP]        = { 0, 3, 4, 6 },
    [AUX_CLOAK]      = { 0, 4, 6, 8 },
    [AUX_BLINK]      = { 0, 3, 4, 6 },
    [AUX_SCANNER]    = { 0, 1, 2, 3 },
    [AUX_DECOY]      = { 0, 2, 3, 4 },
    [AUX_CHAFF]      = { 0, 2, 3, 4 },
    [AUX_OVERDRIVE]  = { 0, 4, 6, 9 },
    [AUX_BARRIER]    = { 0, 4, 6, 8 },
    [AUX_TURRET]     = { 0, 2, 3, 4 },   // the mount; what's in it draws its own
};
static const int THRUSTER_DRAW[SIZE_COUNT] = { 0, 2, 4, 7 };
#define FLIGHT_COMPUTER_DRAW 1   // kW, whatever the hull

/* Thruster push, divided by the hull's mass for its acceleration. A Scout on
   small thrusters handles as every ship did before thrusters were parts. */
static const float THRUST[SIZE_COUNT] = { 0.0f, 0.10f, 0.22f, 0.40f };

/* ---------- names ---------- */

const char* module_name(ModuleType type) {
    switch (type) {
        case MODULE_MINING_LASER: return "Mining Laser";
        case MODULE_CANNON:       return "Cannon";
        case MODULE_BEAM_LASER:   return "Beam Laser";
        case MODULE_AUTOCANNON:   return "Autocannon";
        case MODULE_FLAK:         return "Flak Cannon";
        case MODULE_RAILGUN:      return "Railgun";
        case MODULE_PLASMA:       return "Plasma Caster";
        case MODULE_SPINNER:      return "Spin Driver";
        case MODULE_WAVE:         return "Wave Emitter";
        case MODULE_ION:          return "Ion Pulser";
        case MODULE_ARC:          return "Arc Projector";
        case MODULE_ROCKET_POD:   return "Rocket Pod";
        case MODULE_SEEKER:       return "Seeker Launcher";
        case MODULE_TORPEDO:      return "Torpedo Tube";
        case MODULE_BOMB_RACK:    return "Bomb Rack";
        default:                  return "-- empty --";
    }
}

static const char* aux_base_name(AuxType type) {
    switch (type) {
        case AUX_AUTO_MINER: return "Auto-Miner";
        case AUX_ROVER:      return "Rover Drone";
        case AUX_AMMO_FAB:   return "Ammo Fab";
        case AUX_SHIELD:     return "Shield";
        case AUX_REFINER:    return "Ore Refiner";
        case AUX_POINT_DEFENSE: return "Point Defense";
        case AUX_EMP:        return "EMP Burst";
        case AUX_CLOAK:      return "Cloak";
        case AUX_BLINK:      return "Blink Drive";
        case AUX_SCANNER:    return "Sensor";
        case AUX_DECOY:      return "Holo Decoy";
        case AUX_CHAFF:      return "Chaff Launcher";
        case AUX_OVERDRIVE:  return "Overdrive";
        case AUX_BARRIER:    return "Barrier";
        case AUX_TURRET:     return "Remote Turret";
        default:             return "-- empty --";
    }
}

char size_letter(int size) {
    return size == SIZE_S ? 'S' : size == SIZE_M ? 'M' : size == SIZE_L ? 'L' : '-';
}

const char* aux_name(AuxType type, int level) {
    static char buffer[32];
    if (type == AUX_NONE) return "-- empty --";
    snprintf(buffer, sizeof(buffer), "%s (%c)", aux_base_name(type), size_letter(level));
    return buffer;
}

const char* part_base_name(PartSpec part) {
    if (part.type == 0) return "-- empty --";
    switch (part.cls) {
        case SLOT_HARDPOINT: return module_name((ModuleType)part.type);
        case SLOT_AUX:       return aux_base_name((AuxType)part.type);
        case SLOT_POWER:     return "Power System";
        case SLOT_THRUSTER:  return "Thrusters";
        case SLOT_COMPUTER:  return "Flight Computer";
    }
    return "?";
}

const char* part_name(PartSpec part) {
    static char buffer[4][40];
    static int next = 0;
    if (part.type == 0) return "-- empty --";
    char* out = buffer[next++ & 3];   // a few at once, for one line of text
    snprintf(out, 40, "%s (%c)", part_base_name(part), size_letter(part.size));
    return out;
}

const char* slot_class_name(SlotClass cls) {
    switch (cls) {
        case SLOT_HARDPOINT: return "Hardpoint";
        case SLOT_AUX:       return "Auxiliary";
        case SLOT_POWER:     return "Power";
        case SLOT_THRUSTER:  return "Thrusters";
        case SLOT_COMPUTER:  return "Flight Computer";
        default:             return "?";
    }
}

static int clamp_size(int size) { return size < 0 ? 0 : size >= SIZE_COUNT ? SIZE_COUNT - 1 : size; }

int part_power_draw(PartSpec part) {
    if (part.type == 0) return 0;
    int z = clamp_size(part.size);
    switch (part.cls) {
        case SLOT_HARDPOINT: return part.type < MODULE_COUNT ? MODULE_DRAW[part.type][z] : 0;
        case SLOT_AUX:       return part.type < AUX_COUNT ? AUX_DRAW[part.type][z] : 0;
        case SLOT_THRUSTER:  return THRUSTER_DRAW[z];
        case SLOT_COMPUTER:  return FLIGHT_COMPUTER_DRAW;
        default:             return 0;
    }
}

int part_power_supply(PartSpec part) {
    return (part.cls == SLOT_POWER && part.type) ? POWER_SUPPLY[clamp_size(part.size)] : 0;
}

float part_thrust(PartSpec part) {
    return (part.cls == SLOT_THRUSTER && part.type) ? THRUST[clamp_size(part.size)] : 0.0f;
}

const ShipClassDef* ship_class_def(ShipClass cls) {
    if (cls < 0 || cls >= SHIP_CLASS_COUNT) return &SHIP_CLASSES[SHIP_CLASS_SCOUT];
    return &SHIP_CLASSES[cls];
}

/* ---------- the fleet ---------- */

Ship* ship_get(void) {
    static Ship none;   // a zeroed hull, so callers never dereference null
    if (world.ships.active < 0) { memset(&none, 0, sizeof(none)); return &none; }
    return &world.ships.fleet[world.ships.active];
}

int ship_is_owned(void) {
    return world.ships.active >= 0 && world.ships.fleet[world.ships.active].owned == SHIP_FLYABLE;
}

int ship_fleet_count(void) {
    int n = 0;
    for (int i = 0; i < FLEET_MAX; i++) if (world.ships.fleet[i].owned == SHIP_FLYABLE) n++;
    return n;
}

// Fleet indices are packed, so index 2 is always the third ship you own.
static int slot_of(int index) {
    int seen = 0;
    for (int i = 0; i < FLEET_MAX; i++) {
        if (world.ships.fleet[i].owned != SHIP_FLYABLE) continue;
        if (seen == index) return i;
        seen++;
    }
    return -1;
}

Ship* ship_fleet_get(int index) {
    int slot = slot_of(index);
    return (slot < 0) ? NULL : &world.ships.fleet[slot];
}

int ship_fleet_active(void) {
    if (world.ships.active < 0) return -1;

    int seen = 0;
    for (int i = 0; i < FLEET_MAX; i++) {
        if (world.ships.fleet[i].owned != SHIP_FLYABLE) continue;
        if (i == world.ships.active) return seen;
        seen++;
    }
    return -1;
}

void ship_fleet_set_active(int index) {
    int slot = slot_of(index);
    if (slot >= 0) world.ships.active = slot;
}

// "Nairan Scout": the style, then the class.
static const char* styled_name(ShipClass cls, int style) {
    static char names[4][48];
    static int next = 0;
    char* out = names[next];
    next = (next + 1) % 4;
    snprintf(out, sizeof(names[0]), "%s %s", ship_style_name(style), ship_class_def(cls)->name);
    return out;
}

const char* ship_fleet_name(int index) {
    Ship* s = ship_fleet_get(index);
    return s ? styled_name(s->ship_class, s->style) : "";
}

static const int HOLD_BY_CLASS[SHIP_CLASS_COUNT] = {
    [SHIP_CLASS_SCOUT] = 160,  [SHIP_CLASS_FIGHTER] = 120,  [SHIP_CLASS_BOMBER] = 280,
    [SHIP_CLASS_TORPEDO] = 360, [SHIP_CLASS_FRIGATE] = 560, [SHIP_CLASS_SUPPORT] = 960,
    [SHIP_CLASS_BATTLECRUISER] = 800, [SHIP_CLASS_DREADNOUGHT] = 1120,
};
int ship_hold_capacity(void) {
    if (!ship_is_owned()) return HOLD_BY_CLASS[SHIP_CLASS_SCOUT];
    int c = ship_get()->ship_class;
    return c >= 0 && c < SHIP_CLASS_COUNT ? HOLD_BY_CLASS[c] : HOLD_BY_CLASS[SHIP_CLASS_SCOUT];
}

const char* ship_class_name(void) {
    return ship_is_owned() ? styled_name(ship_get()->ship_class, ship_get()->style) : "-- none --";
}

int ship_hit_size(void) {
    if (!ship_is_owned()) return DEFAULT_HIT_SIZE * PIXEL_SCALE;
    int size = ship_class_def(ship_get()->ship_class)->hit_size;
    return (size > 0 ? size : DEFAULT_HIT_SIZE) * PIXEL_SCALE;
}

int ship_hardpoint_count(void) { return ship_is_owned() ? ship_get()->hardpoint_count : 0; }
int ship_aux_slot_count(void)  { return ship_is_owned() ? ship_get()->aux_slot_count : 0; }

/* ---------- storage ---------- */

int ship_storage_count(void) { return world.ships.stored_count; }

const PartSpec* ship_storage_get(int index) {
    if (index < 0 || index >= world.ships.stored_count) return NULL;
    return &world.ships.stored[index];
}

static int same_part(PartSpec a, PartSpec b) {
    return a.cls == b.cls && a.type == b.type && a.size == b.size;
}

int ship_storage_has(PartSpec part) {
    int n = 0;
    for (int i = 0; i < world.ships.stored_count; i++) if (same_part(world.ships.stored[i], part)) n++;
    return n;
}

static PartSpec take_stored(int index);
static int stored_index(PartSpec part);

int ship_storage_take(PartSpec part) {
    int i = stored_index(part);
    if (i < 0) return 0;
    take_stored(i);
    return 1;
}

static int store_part(PartSpec part) {
    if (part.type == 0) return 1;
    if (world.ships.stored_count >= STORAGE_MAX) return 0;
    world.ships.stored[world.ships.stored_count++] = part;
    return 1;
}

static PartSpec take_stored(int index) {
    PartSpec part = world.ships.stored[index];
    memmove(&world.ships.stored[index], &world.ships.stored[index + 1],
            sizeof(PartSpec) * (size_t)(world.ships.stored_count - index - 1));
    world.ships.stored_count--;
    return part;
}

static int stored_index(PartSpec part) {
    for (int i = 0; i < world.ships.stored_count; i++) if (same_part(world.ships.stored[i], part)) return i;
    return -1;
}

/* ---------- slots ---------- */

/* ---------- the remote turrets' mounts ---------- */

/* A passenger chair for each turret: one in every hull, two in the big ones
   (station_map.c lays the chairs out by the same rule). */
int ship_passenger_seats(ShipClass cls) {
    const ShipClassDef* def = ship_class_def(cls);
    return def && def->hit_size > 40 ? 2 : 1;
}

// How many turrets are fitted (on or off), and the k-th one's aux slot.
static int turrets_of(const Ship* ship) {
    int n = 0;
    for (int i = 0; i < ship->aux_slot_count; i++) if (ship->aux[i].type == AUX_TURRET) n++;
    return n < TURRET_MAX ? n : TURRET_MAX;
}
static int turret_aux(const Ship* ship, int k) {
    for (int i = 0; i < ship->aux_slot_count; i++)
        if (ship->aux[i].type == AUX_TURRET && k-- == 0) return i;
    return -1;
}
// Which turret the one in aux slot `aux` is, counting from the first.
static int turret_ordinal(const Ship* ship, int aux) {
    int n = 0;
    for (int i = 0; i < aux; i++) if (ship->aux[i].type == AUX_TURRET) n++;
    return n;
}

// The size of turret k's mount, 0 with no such turret.
static int mount_size_of(const Ship* ship, int k) {
    int i = turret_aux(ship, k);
    return i < 0 || k >= TURRET_MAX ? 0 : ship->aux[i].size ? ship->aux[i].size : SIZE_S;
}

// What turret k's mount holds: kept in the fleet record, by the hull's fleet slot.
static Fitted* mount_of(const Ship* ship, int k) {
    static Fitted none;
    int f = (int)(ship - world.ships.fleet);
    if (f < 0 || f >= FLEET_MAX || k < 0 || k >= TURRET_MAX) { memset(&none, 0, sizeof(none)); return &none; }
    return &world.ships.turret_gun[f][k];
}

static int store_part(PartSpec part);
static int put_away(Fitted* g) {
    if (!g->type) return 1;
    if (!store_part((PartSpec){ SLOT_HARDPOINT, g->type, g->size })) return 0;
    memset(g, 0, sizeof(*g));
    return 1;
}

// Turret k came off: what was in its mount goes to storage, the later ones' move up.
static void mount_removed(Ship* ship, int k) {
    if (k < 0 || k >= TURRET_MAX) return;
    put_away(mount_of(ship, k));
    for (int j = k; j + 1 < TURRET_MAX; j++) *mount_of(ship, j) = *mount_of(ship, j + 1);
    memset(mount_of(ship, TURRET_MAX - 1), 0, sizeof(Fitted));
}
// A turret went on as turret k: an empty mount there, the later ones' move down.
static void mount_added(Ship* ship, int k) {
    if (k < 0 || k >= TURRET_MAX) return;
    put_away(mount_of(ship, TURRET_MAX - 1));   // (never full: there are never more turrets than mounts)
    for (int j = TURRET_MAX - 1; j > k; j--) *mount_of(ship, j) = *mount_of(ship, j - 1);
    memset(mount_of(ship, k), 0, sizeof(Fitted));
}
// A smaller turret, or one gone: a weapon that no longer fits its mount goes to storage.
static void settle_mounts(Ship* ship) {
    for (int k = 0; k < TURRET_MAX; k++) {
        Fitted* g = mount_of(ship, k);
        if (g->type && (!mount_size_of(ship, k) || g->size > mount_size_of(ship, k))) put_away(g);
    }
}

int ship_turret_count(void) {
    return ship_is_owned() ? turrets_of(ship_get()) : 0;
}

const Fitted* ship_turret_gun(int k) {
    if (!ship_is_owned()) return NULL;
    const Ship* ship = ship_get();
    int i = turret_aux(ship, k);
    if (i < 0 || k >= TURRET_MAX || !ship->aux[i].on) return NULL;
    const Fitted* g = mount_of(ship, k);
    return g->type && g->on && g->type < MODULE_COUNT ? g : NULL;
}

int ship_slot_count(const Ship* ship) {
    if (!ship || ship->owned != SHIP_FLYABLE) return 0;
    return SLOT_CORE_COUNT + ship->hardpoint_count + ship->aux_slot_count + turrets_of(ship);
}

SlotClass ship_slot_class(const Ship* ship, int slot) {
    if (slot == SLOT_POWER_AT)    return SLOT_POWER;
    if (slot == SLOT_THRUSTER_AT) return SLOT_THRUSTER;
    if (slot == SLOT_COMPUTER_AT) return SLOT_COMPUTER;
    int s = slot - SLOT_CORE_COUNT;
    if (s < ship->hardpoint_count) return SLOT_HARDPOINT;
    return s - ship->hardpoint_count < ship->aux_slot_count ? SLOT_AUX : SLOT_TURRET;   // the mounts come last
}

int ship_slot_index(const Ship* ship, int slot) {
    if (slot < SLOT_CORE_COUNT) return 0;
    int s = slot - SLOT_CORE_COUNT;
    if (s < ship->hardpoint_count) return s;
    s -= ship->hardpoint_count;
    return s < ship->aux_slot_count ? s : s - ship->aux_slot_count;   // a mount: which turret's
}

int ship_slot_size(const Ship* ship, int slot) {
    const ShipClassDef* def = ship_class_def(ship->ship_class);
    int i = ship_slot_index(ship, slot);
    switch (ship_slot_class(ship, slot)) {
        case SLOT_HARDPOINT: return def->hardpoint_size[i] ? def->hardpoint_size[i] : SIZE_S;
        case SLOT_AUX:       return def->aux_size[i] ? def->aux_size[i] : SIZE_S;
        case SLOT_TURRET:    return mount_size_of(ship, i);
        default:             return def->core_size ? def->core_size : SIZE_S;
    }
}

Fitted* ship_slot(Ship* ship, int slot) {
    if (!ship || slot < 0 || slot >= ship_slot_count(ship)) return NULL;
    int i = ship_slot_index(ship, slot);
    switch (ship_slot_class(ship, slot)) {
        case SLOT_POWER:     return &ship->power;
        case SLOT_THRUSTER:  return &ship->thruster;
        case SLOT_COMPUTER:  return &ship->computer;
        case SLOT_HARDPOINT: return &ship->hardpoint[i];
        case SLOT_TURRET:    return mount_of(ship, i);
        default:             return &ship->aux[i];
    }
}

PartSpec ship_slot_part(const Ship* ship, int slot) {
    SlotClass cls = ship_slot_class(ship, slot);
    // The mount holds a hardpoint's part, and gives it back as one.
    PartSpec part = { (unsigned char)(cls == SLOT_TURRET ? SLOT_HARDPOINT : cls), 0, 0 };
    const Fitted* f = ship_slot((Ship*)ship, slot);
    if (f && f->type) { part.type = f->type; part.size = f->size; }
    return part;
}

/* ---------- power ---------- */

int ship_power_supply_of(const Ship* ship) {
    if (!ship || ship->owned != SHIP_FLYABLE) return 0;
    return part_power_supply(ship_slot_part(ship, 0));
}

int ship_power_draw_of(const Ship* ship) {
    if (!ship || ship->owned != SHIP_FLYABLE) return 0;
    int draw = 0;
    for (int s = 1; s < ship_slot_count(ship); s++) {
        const Fitted* f = ship_slot((Ship*)ship, s);
        if (f->type && f->on) draw += part_power_draw(ship_slot_part(ship, s));
    }
    return draw;
}

// After the supply drops: the last slots go dark first, the thrusters last.
static void hold_to_budget(Ship* ship) {
    for (int s = ship_slot_count(ship) - 1; s >= 1; s--) {
        if (ship_power_draw_of(ship) <= ship_power_supply_of(ship)) return;
        Fitted* f = ship_slot(ship, s);
        if (f->type && f->on && part_power_draw(ship_slot_part(ship, s)) > 0) f->on = 0;
    }
}

static int power_free(const Ship* ship) {
    return ship_power_supply_of(ship) - ship_power_draw_of(ship);
}

/* ---------- fitting ---------- */

int ship_part_fits(const Ship* ship, int slot, PartSpec part) {
    if (!ship || slot < 0 || slot >= ship_slot_count(ship) || part.type == 0) return 0;
    SlotClass cls = ship_slot_class(ship, slot);
    if (cls == SLOT_TURRET) return part.cls == SLOT_HARDPOINT && part.size <= ship_slot_size(ship, slot);
    // A turret for each passenger chair, and no more.
    if (cls == SLOT_AUX && part.cls == SLOT_AUX && part.type == AUX_TURRET &&
        ship->aux[ship_slot_index(ship, slot)].type != AUX_TURRET &&
        turrets_of(ship) >= ship_passenger_seats(ship->ship_class)) return 0;
    return part.cls == cls && part.size <= ship_slot_size(ship, slot);
}

// Puts `part` in the slot (which must be empty), on if the power allows.
static int seat(Ship* ship, int slot, PartSpec part) {
    Fitted* f = ship_slot(ship, slot);
    f->type = part.type;
    f->size = part.size;
    f->on = 0;
    if (slot == 0) {   // the Power System is always on; a smaller one sheds load
        f->on = 1;
        hold_to_budget(ship);
        return 1;
    }
    if (part_power_draw(part) <= power_free(ship)) f->on = 1;
    return f->on ? 1 : 2;
}

int ship_fit(Ship* ship, int slot, int stored) {
    const PartSpec* want = ship_storage_get(stored);
    if (!want || !ship_part_fits(ship, slot, *want)) return 0;
    int aux = ship_slot_class(ship, slot) == SLOT_AUX ? ship_slot_index(ship, slot) : -1;
    int was_turret = aux >= 0 && ship->aux[aux].type == AUX_TURRET, k = aux >= 0 ? turret_ordinal(ship, aux) : -1;
    int is_turret = want->cls == SLOT_AUX && want->type == AUX_TURRET;
    if (was_turret && !is_turret && mount_of(ship, k)->type && world.ships.stored_count >= STORAGE_MAX)
        return 0;   // no room for what's in its mount
    PartSpec part = take_stored(stored);
    PartSpec old = ship_slot_part(ship, slot);
    Fitted* f = ship_slot(ship, slot);
    f->type = f->size = f->on = 0;
    store_part(old);   // room: one just came out
    if (was_turret && !is_turret) mount_removed(ship, k);
    int r = seat(ship, slot, part);
    if (!was_turret && is_turret) mount_added(ship, k);
    settle_mounts(ship);
    return r;
}

int ship_unfit(Ship* ship, int slot) {
    Fitted* f = ship_slot(ship, slot);
    if (!f || !f->type) return 0;
    int aux = ship_slot_class(ship, slot) == SLOT_AUX ? ship_slot_index(ship, slot) : -1;
    int k = aux >= 0 && ship->aux[aux].type == AUX_TURRET ? turret_ordinal(ship, aux) : -1;
    // A turret: room for what's in its mount too.
    if (k >= 0 && mount_of(ship, k)->type && world.ships.stored_count + 2 > STORAGE_MAX) return 0;
    if (!store_part(ship_slot_part(ship, slot))) return 0;
    f->type = f->size = f->on = 0;
    if (k >= 0) mount_removed(ship, k);
    settle_mounts(ship);
    hold_to_budget(ship);
    return 1;
}

int ship_toggle(Ship* ship, int slot) {
    Fitted* f = ship_slot(ship, slot);
    if (!f || !f->type || slot == 0) return 0;
    if (f->on) { f->on = 0; return 1; }
    if (part_power_draw(ship_slot_part(ship, slot)) > power_free(ship)) return 0;
    f->on = 1;
    return 1;
}

// The emptiest-fitting empty slot for `part`: the smallest it fits in.
static int empty_slot_for(const Ship* ship, PartSpec part) {
    int best = -1;
    for (int s = 0; s < ship_slot_count(ship); s++) {
        if (!ship_part_fits(ship, s, part)) continue;
        if (ship_slot_part(ship, s).type) continue;
        if (best < 0 || ship_slot_size(ship, s) < ship_slot_size(ship, best)) best = s;
    }
    return best;
}

static int ship_has_aux_type(const Ship* ship, int type) {
    for (int i = 0; i < ship->aux_slot_count; i++) if (ship->aux[i].type == type) return 1;
    return 0;
}

/* A new hull takes spare parts from storage: guns first, the biggest that
   fit, then one of each auxiliary it hasn't got. */
static void refit_from_storage(Ship* ship) {
    for (int s = SLOT_CORE_COUNT; s < ship_slot_count(ship); s++) {
        if (ship_slot_part(ship, s).type) continue;
        int best = -1;
        for (int i = 0; i < world.ships.stored_count; i++) {
            PartSpec p = world.ships.stored[i];
            if (!ship_part_fits(ship, s, p)) continue;
            if (p.cls == SLOT_AUX && ship_has_aux_type(ship, p.type)) continue;
            if (best < 0 || p.size > world.ships.stored[best].size) best = i;
        }
        if (best >= 0) ship_fit(ship, s, best);
    }
}

// Adds a bare hull of `cls` to the fleet and makes it active. -1 if full.
static int commission(ShipClass cls, int style) {
    int slot = -1;
    for (int i = 0; i < FLEET_MAX; i++) if (!world.ships.fleet[i].owned) { slot = i; break; }
    if (slot < 0) return -1;

    const ShipClassDef* def = ship_class_def(cls);
    Ship* ship = &world.ships.fleet[slot];

    memset(ship, 0, sizeof(*ship));
    memset(&world.ships.turret_gun[slot], 0, sizeof(world.ships.turret_gun[slot]));
    ship->owned = 1;
    ship->ship_class = cls;
    ship->style = style;
    ship->max_hull = def->max_hull;
    ship->hull = def->max_hull;
    ship->hardpoint_count = def->hardpoints;
    ship->aux_slot_count = def->aux_slots;

    // Every hull leaves the yard able to fly: a Power System and thrusters of its size.
    ship->power    = (Fitted){ CORE_PART, def->core_size, 1 };
    ship->thruster = (Fitted){ CORE_PART, def->core_size, 1 };
    ship->computer = (Fitted){ CORE_PART, SIZE_S, 1 };   // and on: Assisted, to start

    refit_from_storage(ship);
    world.ships.active = slot;
    last_damage_time = 0;
    return slot;
}

void ship_init(void) {
    memset(&world.ships, 0, sizeof(world.ships));
    world.ships.active = -1;
    last_damage_time = 0;
    ship_claim_base();
}

void ship_claim_base(void) {
    if (ship_fleet_count() > 0) return;   // only when you have nothing left

    // The starter hull is a gift, and it comes with a laser if storage has none.
    PartSpec laser = { SLOT_HARDPOINT, MODULE_MINING_LASER, SIZE_S };
    if (stored_index(laser) < 0) store_part(laser);
    commission(SHIP_CLASS_SCOUT, SHIP_STYLE_KLAED);
}

void ship_destroy(void) {
    if (!ship_is_owned()) return;

    /* A wreck, not gone: insured, it is yours again for a tenth of what it
       and everything on it cost (ship_insurance_claim, at any shipyard),
       just as it was fitted. Till then it is nobody's to fly. */
    Ship* s = &world.ships.fleet[world.ships.active];
    s->owned = SHIP_WRECKED;
    s->hull = 0;
    s->shield = 0;
    world.ships.active = -1;

    // Another hull of yours, if you have one; else none till a claim is paid.
    for (int i = 0; i < FLEET_MAX; i++) if (world.ships.fleet[i].owned == SHIP_FLYABLE) { world.ships.active = i; break; }
}

/* ---------- insurance ---------- */

int ship_wreck_count(void) {
    int n = 0;
    for (int i = 0; i < FLEET_MAX; i++) n += world.ships.fleet[i].owned == SHIP_WRECKED;
    return n;
}

int ship_wreck_slot(int k) {
    for (int i = 0; i < FLEET_MAX; i++)
        if (world.ships.fleet[i].owned == SHIP_WRECKED && k-- == 0) return i;
    return -1;
}

// A part's price at the outfitter, 0 if nobody deals in it.
static int part_price(PartSpec p) {
    if (!p.type) return 0;
    for (int i = 0; i < ship_store_count(); i++) {
        const StoreItem* it = ship_store_get(i);
        if (it->kind == STORE_PART && it->part.cls == p.cls && it->part.type == p.type && it->part.size == p.size)
            return it->price;
    }
    return 0;
}

int ship_insurance_cost(int slot) {
    if (slot < 0 || slot >= FLEET_MAX || world.ships.fleet[slot].owned != SHIP_WRECKED) return 0;
    Ship* s = &world.ships.fleet[slot];
    int total = ship_class_def(s->ship_class)->price;
    s->owned = SHIP_FLYABLE;   // counted as it would be afloat (the slot readers want a live one)
    for (int k = 0; k < ship_slot_count(s); k++) total += part_price(ship_slot_part(s, k));
    s->owned = SHIP_WRECKED;
    int cost = (total + 5) / 10;
    return cost < 1 ? 1 : cost;
}

int ship_insurance_claim(int slot) {
    int cost = ship_insurance_cost(slot);
    if (cost <= 0) return -1;
    // With nothing else to fly, the yard lends you what you're short rather than strand you.
    int paid = cost;
    if (credits_get() < cost) {
        if (ship_fleet_count() > 0) return -1;
        credits_borrow(cost);
    } else if (!credits_spend(cost)) return -1;
    Ship* s = &world.ships.fleet[slot];
    s->owned = SHIP_FLYABLE;
    s->hull = s->max_hull;
    s->shield = 0;
    if (!ship_is_owned()) world.ships.active = slot;
    last_damage_time = 0;
    return paid;
}

/* ---------- derived stats for the active hull ---------- */

int ship_module_size(ModuleType type) {
    if (!ship_is_owned()) return 0;
    const Ship* ship = ship_get();
    int best = 0;
    for (int i = 0; i < ship->hardpoint_count; i++)
        if (ship->hardpoint[i].type == type && ship->hardpoint[i].on && ship->hardpoint[i].size > best)
            best = ship->hardpoint[i].size;
    return best;
}

int ship_has_module(ModuleType type) { return ship_module_size(type) > 0; }

int ship_aux_level(AuxType type) {
    if (!ship_is_owned() || type == AUX_NONE) return 0;
    const Ship* ship = ship_get();
    int best = 0;
    for (int i = 0; i < ship->aux_slot_count; i++)
        if (ship->aux[i].type == type && ship->aux[i].on && ship->aux[i].size > best)
            best = ship->aux[i].size;
    return best;
}

/* Handling by hull: the Fighter is built to turn, the starter Scout is not,
   and the heavies come round slowly. */
static const float AGILITY[SHIP_CLASS_COUNT] = {
    [SHIP_CLASS_SCOUT] = 0.55f,   [SHIP_CLASS_FIGHTER] = 1.0f,
    [SHIP_CLASS_BOMBER] = 0.70f,  [SHIP_CLASS_TORPEDO] = 0.62f,
    [SHIP_CLASS_FRIGATE] = 0.50f, [SHIP_CLASS_SUPPORT] = 0.48f,
    [SHIP_CLASS_BATTLECRUISER] = 0.38f, [SHIP_CLASS_DREADNOUGHT] = 0.32f,
};
static const float THRUSTER_AGILITY[SIZE_COUNT] = { 1.0f, 1.0f, 1.12f, 1.25f };

float ship_agility(void) {
    if (!ship_is_owned()) return AGILITY[SHIP_CLASS_SCOUT];
    const Ship* ship = ship_get();
    int cls = ship->ship_class >= 0 && ship->ship_class < SHIP_CLASS_COUNT ? ship->ship_class : 0;
    float a = AGILITY[cls];
    if (ship->thruster.type) a *= THRUSTER_AGILITY[clamp_size(ship_slot_part(ship, 1).size)];
    return a > 1.0f ? 1.0f : a;
}

float ship_acceleration(void) {
    if (!ship_is_owned()) return 0.0f;
    const Ship* ship = ship_get();
    if (!ship->thruster.type || !ship->thruster.on) return 0.0f;
    float mass = ship_class_def(ship->ship_class)->mass;
    return part_thrust(ship_slot_part(ship, 1)) / (mass > 0.1f ? mass : 1.0f);
}

const char* ship_flight_problem(void) {
    if (!ship_is_owned()) return "You have no ship.";
    const Ship* ship = ship_get();
    if (!ship->power.type)    return "No Power System fitted.";
    if (!ship->thruster.type) return "No thrusters fitted.";
    if (!ship->thruster.on)   return "The thrusters are switched off.";
    return NULL;
}

int ship_has_flight_computer(void) {
    return ship_is_owned() && ship_get()->computer.type != 0;
}

int ship_flight_computer_on(void) {
    return ship_has_flight_computer() && ship_get()->computer.on;
}

int ship_toggle_flight_computer(void) {
    if (!ship_has_flight_computer()) return 0;
    return ship_toggle(&world.ships.fleet[world.ships.active], SLOT_COMPUTER_AT);
}

void ship_after_load(void) {
    // Saves from before the flight computer: give each ship the one it would have
    // left the yard with -- unless there is one in storage already.
    for (int i = 0; i < world.ships.stored_count; i++)
        if (world.ships.stored[i].cls == SLOT_COMPUTER) return;
    for (int i = 0; i < FLEET_MAX; i++) {
        Ship* ship = &world.ships.fleet[i];
        if (!ship->owned) continue;
        if (ship->computer.type != 0 && ship->computer.type != CORE_PART) ship->computer = (Fitted){ 0, 0, 0 };
        if (ship->computer.type == 0) ship->computer = (Fitted){ CORE_PART, SIZE_S, 1 };
    }
}

// A mining laser in the turret: it cuts on its own (the Auto-Miner's way).
static int turret_mines(void) {
    for (int k = 0; k < TURRET_MAX; k++) {
        const Fitted* g = ship_turret_gun(k);
        if (g && g->type == MODULE_MINING_LASER) return 1;
    }
    return 0;
}

float ship_mining_range(void) {
    if (!ship_has_module(MODULE_MINING_LASER) && !turret_mines()) return 0.0f;
    return MINING_RANGE_BASE;
}
float ship_auto_mine_pace(void) {
    return AUTO_MINER_PACE[clamp_size(ship_aux_level(AUX_AUTO_MINER))];
}
int ship_mining_is_automatic(void) {
    return (ship_has_module(MODULE_MINING_LASER) && ship_aux_level(AUX_AUTO_MINER) > 0) || turret_mines();
}

int ship_mining_size(void) {
    int z = ship_module_size(MODULE_MINING_LASER);
    for (int k = 0; k < TURRET_MAX; k++) {
        const Fitted* g = ship_turret_gun(k);
        if (g && g->type == MODULE_MINING_LASER && g->size > z) z = g->size;
    }
    return z;
}
float ship_rover_range(void)  { return ROVER_RANGE[clamp_size(ship_aux_level(AUX_ROVER))]; }
int   ship_rover_drones(void) { return ROVER_DRONES[clamp_size(ship_aux_level(AUX_ROVER))]; }
int   ship_fabricator_level(void) { return ship_aux_level(AUX_AMMO_FAB); }

Uint32 ship_last_damage_time(void) { return last_damage_time; }
static Uint32 last_hull_hit = 0, last_shield_hit = 0;
Uint32 ship_last_hull_hit(void)   { return last_hull_hit; }
Uint32 ship_last_shield_hit(void) { return last_shield_hit; }

int ship_hull(void)     { return ship_is_owned() ? ship_get()->hull : 0; }
int ship_max_hull(void) { return ship_is_owned() ? ship_get()->max_hull : 0; }
int ship_shield(void)   { return ship_is_owned() ? ship_get()->shield : 0; }

int ship_shield_capacity(void) {
    return SHIELD_CAPACITY[clamp_size(ship_aux_level(AUX_SHIELD))];
}

int ship_take_damage(int amount, Uint32 now) {
    if (!ship_is_owned() || amount <= 0) return 0;
    Ship* ship = ship_get();

    last_damage_time = now;

    int absorbed = (ship->shield < amount) ? ship->shield : amount;
    ship->shield -= absorbed;
    amount -= absorbed;
    if (absorbed > 0) last_shield_hit = now ? now : 1;
    if (amount > 0)   last_hull_hit = now ? now : 1;

    ship->hull -= amount;
    if (ship->hull <= 0) { ship->hull = 0; return 1; }
    return 0;
}

void ship_update_shield(Uint32 now) {
    if (!ship_is_owned()) return;
    Ship* ship = ship_get();

    int capacity = ship_shield_capacity();
    if (capacity <= 0) { ship->shield = 0; return; }
    if (ship->shield > capacity) ship->shield = capacity;
    if (ship->shield >= capacity) return;
    if (!ship_wear_online(SYS_SHIELDS)) { ship->shield = 0; return; }   // a panel is down (ship_wear.h): no shield at all
    if (now - last_damage_time < SHIELD_RECHARGE_DELAY_MS) return;
    if (now - last_regen_tick < 1000) return;

    last_regen_tick = now;
    ship->shield += SHIELD_REGEN_PER_SEC[clamp_size(ship_aux_level(AUX_SHIELD))];
    if (ship->shield > capacity) ship->shield = capacity;
}

int ship_repair_cost(void) {
    if (!ship_is_owned()) return 0;
    return (ship_get()->max_hull - ship_get()->hull) * REPAIR_COST_PER_POINT;
}

int ship_repair(void) {
    int cost = ship_repair_cost();
    if (cost <= 0) return 0;
    if (!credits_spend(cost)) return 0;

    Ship* ship = ship_get();
    int restored = ship->max_hull - ship->hull;
    ship->hull = ship->max_hull;
    last_damage_time = 0;
    return restored;
}

int ship_ammo(void)          { return ship_is_owned() ? ship_get()->ammo : 0; }
int ship_ammo_capacity(void) { return SHIP_AMMO_CAPACITY; }

void ship_add_ammo(int rounds) {
    if (!ship_is_owned() || rounds <= 0) return;
    Ship* ship = ship_get();
    ship->ammo += rounds;
    if (ship->ammo > SHIP_AMMO_CAPACITY) ship->ammo = SHIP_AMMO_CAPACITY;
}

int ship_use_ammo(void) {
    if (!ship_is_owned() || ship_get()->ammo <= 0) return 0;
    ship_get()->ammo--;
    return 1;
}

/* ---------- ordnance ---------- */

static const int ORDNANCE_CAPACITY[ORDNANCE_COUNT] = { 40, 12, 20 };
static const char* const ORDNANCE_NAMES[ORDNANCE_COUNT] = { "Rockets", "Torpedoes", "Bombs" };

static int ordnance_ok(int kind) { return kind >= 0 && kind < ORDNANCE_COUNT; }

const char* ordnance_name(int kind) { return ordnance_ok(kind) ? ORDNANCE_NAMES[kind] : "?"; }
int ship_ordnance_capacity(int kind) { return ordnance_ok(kind) ? ORDNANCE_CAPACITY[kind] : 0; }

int ship_ordnance(int kind) {
    return ship_is_owned() && ordnance_ok(kind) ? ship_get()->ordnance[kind] : 0;
}

int ship_use_ordnance(int kind) {
    if (!ordnance_ok(kind) || ship_ordnance(kind) <= 0) return 0;
    ship_get()->ordnance[kind]--;
    return 1;
}

int aux_is_ability(AuxType type) {
    return type >= AUX_EMP && type < AUX_COUNT && type != AUX_SCANNER && type != AUX_TURRET;   // the Sensor and the turret aren't keys
}

/* ---------- the shipyard ---------- */

/* Every class in every style: a class's three side by side. */
int shipyard_count(void) { return SHIP_LOOK_COUNT; }

const ShipClassDef* shipyard_get(int index) {
    if (index < 0 || index >= SHIP_LOOK_COUNT) return NULL;
    return &SHIP_CLASSES[index / SHIP_STYLE_COUNT];
}

int shipyard_look(int index) {
    if (index < 0 || index >= SHIP_LOOK_COUNT) return 0;
    return SHIP_LOOK(index / SHIP_STYLE_COUNT, index % SHIP_STYLE_COUNT);
}

const char* shipyard_name(int index) {
    if (index < 0 || index >= SHIP_LOOK_COUNT) return "";
    return styled_name((ShipClass)(index / SHIP_STYLE_COUNT), index % SHIP_STYLE_COUNT);
}

int shipyard_price(int index) {
    const ShipClassDef* def = shipyard_get(index);
    return def ? def->price : 0;
}

int shipyard_buy(int index) {
    const ShipClassDef* def = shipyard_get(index);
    if (!def) return 0;
    if (ship_fleet_count() >= FLEET_MAX) return 0;
    if (!credits_spend(def->price)) return 0;

    return commission((ShipClass)(index / SHIP_STYLE_COUNT), index % SHIP_STYLE_COUNT) >= 0;
}

/* ---------- the outfitter ---------- */

/* Every part in every size, small first. Medium costs two and a half times
   the small, large six times. */
typedef struct { unsigned char cls, type; int price; } PartLine;
static const PartLine LINES[] = {
    { SLOT_POWER,     CORE_PART,           2000 },
    { SLOT_THRUSTER,  CORE_PART,           1200 },
    { SLOT_COMPUTER,  CORE_PART,            900 },   // one size: any hull takes it
    { SLOT_HARDPOINT, MODULE_MINING_LASER,  600 },
    { SLOT_HARDPOINT, MODULE_CANNON,       1500 },
    { SLOT_HARDPOINT, MODULE_BEAM_LASER,   2400 },
    { SLOT_HARDPOINT, MODULE_AUTOCANNON,   1800 },
    { SLOT_HARDPOINT, MODULE_FLAK,         1700 },
    { SLOT_HARDPOINT, MODULE_SPINNER,      2000 },
    { SLOT_HARDPOINT, MODULE_PLASMA,       2800 },
    { SLOT_HARDPOINT, MODULE_RAILGUN,      3600 },
    { SLOT_HARDPOINT, MODULE_WAVE,         3200 },
    { SLOT_HARDPOINT, MODULE_ION,          3000 },
    { SLOT_HARDPOINT, MODULE_ARC,          3400 },
    { SLOT_HARDPOINT, MODULE_ROCKET_POD,   2200 },
    { SLOT_HARDPOINT, MODULE_SEEKER,       3000 },
    { SLOT_HARDPOINT, MODULE_TORPEDO,      3800 },
    { SLOT_HARDPOINT, MODULE_BOMB_RACK,    2400 },
    { SLOT_AUX,       AUX_AUTO_MINER,      1200 },
    { SLOT_AUX,       AUX_ROVER,            900 },
    { SLOT_AUX,       AUX_AMMO_FAB,        1400 },
    { SLOT_AUX,       AUX_SHIELD,          1100 },
    { SLOT_AUX,       AUX_REFINER,         2800 },
    { SLOT_AUX,       AUX_POINT_DEFENSE,   2600 },
    { SLOT_AUX,       AUX_EMP,             3000 },
    { SLOT_AUX,       AUX_CLOAK,           3600 },
    { SLOT_AUX,       AUX_BLINK,           2800 },
    { SLOT_AUX,       AUX_SCANNER,         1500 },
    { SLOT_AUX,       AUX_DECOY,           2400 },
    { SLOT_AUX,       AUX_CHAFF,           1800 },
    { SLOT_AUX,       AUX_OVERDRIVE,       3200 },
    { SLOT_AUX,       AUX_BARRIER,         3000 },
    { SLOT_AUX,       AUX_TURRET,          2600 },
};
#define LINE_COUNT ((int)(sizeof(LINES) / sizeof(LINES[0])))
static StoreItem store[LINE_COUNT * 3 + 1 + ORDNANCE_COUNT];
static int store_size = 0;
#define STORE_MAX (LINE_COUNT * 3 + 1 + ORDNANCE_COUNT)

/* A box of ordnance, sold beside the first launcher that fires it. */
static void add_ammo_item(int ordnance, const char* name, int count, int price) {
    StoreItem* ammo = &store[store_size++];
    memset(ammo, 0, sizeof(*ammo));
    snprintf(ammo->name, sizeof(ammo->name), "%s", name);
    ammo->price = price;
    ammo->kind = STORE_AMMO;
    ammo->ammo_rounds = count;
    ammo->ordnance = ordnance;
}


static void build_store(void) {
    if (store_size) return;
    static const float FACTOR[SIZE_COUNT] = { 0, 1.0f, 2.5f, 6.0f };
    for (int l = 0; l < LINE_COUNT; l++) {
        int top = LINES[l].cls == SLOT_COMPUTER ? SIZE_S : SIZE_L;
        for (int z = SIZE_S; z <= top; z++) {
            StoreItem* it = &store[store_size++];
            memset(it, 0, sizeof(*it));
            it->kind = STORE_PART;
            it->part = (PartSpec){ LINES[l].cls, LINES[l].type, (unsigned char)z };
            it->price = (int)(LINES[l].price * FACTOR[z] / 50.0f + 0.5f) * 50;
            snprintf(it->name, sizeof(it->name), "%s", part_name(it->part));
        }
        if (LINES[l].cls != SLOT_HARDPOINT) continue;
        switch (LINES[l].type) {
            case MODULE_CANNON:     add_ammo_item(-1, "Cannon Ammo x50", 50, 250); break;
            case MODULE_ROCKET_POD: add_ammo_item(ORDNANCE_ROCKET, "Rockets x10", 10, 300); break;
            case MODULE_TORPEDO:    add_ammo_item(ORDNANCE_TORPEDO, "Torpedoes x2", 2, 400); break;
            case MODULE_BOMB_RACK:  add_ammo_item(ORDNANCE_BOMB, "Bombs x5", 5, 350); break;
            default: break;
        }
    }
}

int ship_store_count(void) { build_store(); return store_size; }

const StoreItem* ship_store_get(int index) {
    build_store();
    if (index < 0 || index >= store_size) return NULL;
    return &store[index];
}

// How many of it are spare in storage (parts are not one-per-customer).
int ship_store_is_owned(int index) {
    const StoreItem* item = ship_store_get(index);
    return item && item->kind == STORE_PART ? ship_storage_has(item->part) : 0;
}

int ship_store_buy(int index) {
    const StoreItem* item = ship_store_get(index);
    if (!item) return 0;

    if (item->kind == STORE_AMMO && item->ordnance >= 0) {
        int k = item->ordnance;
        if (!ship_is_owned() || ship_get()->ordnance[k] >= ship_ordnance_capacity(k)) return 0;
        if (!credits_spend(item->price)) return 0;
        Ship* ship = ship_get();
        ship->ordnance[k] += item->ammo_rounds;
        if (ship->ordnance[k] > ship_ordnance_capacity(k)) ship->ordnance[k] = ship_ordnance_capacity(k);
        return 1;
    }
    if (item->kind == STORE_AMMO) {
        if (!ship_is_owned() || ship_get()->ammo >= SHIP_AMMO_CAPACITY) return 0;
        if (!credits_spend(item->price)) return 0;
        ship_add_ammo(item->ammo_rounds);
        return 1;
    }

    if (world.ships.stored_count >= STORAGE_MAX) return 0;
    if (!credits_spend(item->price)) return 0;
    return store_part(item->part);
}

/* After buying: an empty slot it fits, or for a core part the core slot,
   swapping out what is there. */
static int install_slot(const Ship* ship, PartSpec part) {
    if (part.cls == SLOT_POWER || part.cls == SLOT_THRUSTER || part.cls == SLOT_COMPUTER) {
        int s = part.cls == SLOT_POWER ? SLOT_POWER_AT : part.cls == SLOT_THRUSTER ? SLOT_THRUSTER_AT : SLOT_COMPUTER_AT;
        return ship_part_fits(ship, s, part) ? s : -1;
    }
    return empty_slot_for(ship, part);
}

int ship_can_install(const StoreItem* item) {
    if (!item || item->kind != STORE_PART || !ship_is_owned()) return 0;
    if (stored_index(item->part) < 0) return 0;
    return install_slot(ship_get(), item->part) >= 0;
}

int ship_install(const StoreItem* item) {
    if (!ship_can_install(item)) return 0;
    Ship* ship = ship_get();
    return ship_fit(ship, install_slot(ship, item->part), stored_index(item->part));
}

/* Split screen: one player's ship's clocks -- when it was last hit, its
   shield's regeneration (session.h). */
SESSION_STATE(ship,
    SESSION_VAR(last_damage_time) SESSION_VAR(last_regen_tick)
    SESSION_VAR(last_hull_hit) SESSION_VAR(last_shield_hit))
