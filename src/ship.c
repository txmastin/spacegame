#include "ship.h"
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
   hardpoints and eight auxiliaries are the ceilings the arrays are sized for.
   The Scout keeps two hardpoints: the free starter has to be able to carry a
   cannon beside the laser it comes with. The capitals are drawn from 128px
   frames, so at the shared PIXEL_SCALE they are twice the size on screen. */
static const ShipClassDef SHIP_CLASSES[SHIP_CLASS_COUNT] = {
    { "Scout",          3200, 2, 2,  90, 17,
      HULL_ART("Scout", 64),        SHIELD_ART("Scout", 64, 14),
      ART_BULLET,     ART_RAY },

    { "Fighter",        6500, 2, 3, 120, 19,
      HULL_ART("Fighter", 64),      SHIELD_ART("Fighter", 64, 10),
      ART_BULLET,     ART_RAY },

    { "Bomber",        11000, 3, 3, 160, 23,
      HULL_ART("Bomber", 64),       SHIELD_ART("Bomber", 64, 6),
      ART_BIG_BULLET, ART_RAY },

    { "Torpedo Ship",  15000, 2, 4, 190, 26,
      HULL_ART("Torpedo Ship", 64), SHIELD_ART("Torpedo Ship", 64, 10),
      ART_TORPEDO,    ART_RAY },

    { "Frigate",       24000, 3, 5, 240, 29,
      HULL_ART("Frigate", 64),      SHIELD_ART("Frigate", 64, 40),
      ART_BIG_BULLET, ART_RAY },

    { "Support ship",  30000, 2, 6, 220, 21,
      HULL_ART("Support ship", 64), NO_SHIELD,
      ART_BULLET,     ART_RAY },

    { "Battlecruiser", 48000, 4, 7, 340, 62,
      HULL_ART("Battlecruiser", 128), SHIELD_ART("Battlecruiser", 128, 16),
      ART_BIG_BULLET, ART_RAY },

    { "Dreadnought",   75000, 4, 8, 460, 69,
      HULL_ART("Dreadnought", 128), SHIELD_ART("Dreadnought", 128, 10),
      ART_BIG_BULLET, ART_RAY },
};

/* Shield capacity and regeneration per installed mark (index 0 = none). */
static const int SHIELD_CAPACITY[AUX_MAX_LEVEL + 1] = { 0, 20, 45, 45 };
static const int SHIELD_REGEN_PER_SEC[AUX_MAX_LEVEL + 1] = { 0, 6, 10, 10 };
#define SHIELD_RECHARGE_DELAY_MS 3500

// Reach of the mining laser per installed auto-miner mark (index 0 = none).
static const float AUTO_MINER_RANGE[AUX_MAX_LEVEL + 1] = {
    MINING_RANGE_BASE, 140.0f, 190.0f, 250.0f
};
static const float LIMPET_RANGE[AUX_MAX_LEVEL + 1] = { 0.0f, 260.0f, 420.0f, 420.0f };
static const int   LIMPET_DRONES[AUX_MAX_LEVEL + 1] = { 0, 1, 2, 2 };

/* The outfitter's stock: parts only. Hulls are the shipyard's business. */
static const StoreItem STORE[] = {
    { "Mining Laser",      600, STORE_MODULE, MODULE_MINING_LASER, AUX_NONE,        0, SHIP_CLASS_SCOUT,  0 },
    { "Cannon",           1500, STORE_MODULE, MODULE_CANNON,       AUX_NONE,        0, SHIP_CLASS_SCOUT,  0 },
    { "Cannon Ammo x50",   250, STORE_AMMO,   MODULE_NONE,         AUX_NONE,        0, SHIP_CLASS_SCOUT, 50 },
    { "Auto-Miner Mk1",   1200, STORE_AUX,    MODULE_NONE,         AUX_AUTO_MINER,  1, SHIP_CLASS_SCOUT,  0 },
    { "Auto-Miner Mk2",   3000, STORE_AUX,    MODULE_NONE,         AUX_AUTO_MINER,  2, SHIP_CLASS_SCOUT,  0 },
    { "Auto-Miner Mk3",   6000, STORE_AUX,    MODULE_NONE,         AUX_AUTO_MINER,  3, SHIP_CLASS_SCOUT,  0 },
    { "Auto-Limpet Mk1",   900, STORE_AUX,    MODULE_NONE,         AUX_AUTO_LIMPET, 1, SHIP_CLASS_SCOUT,  0 },
    { "Auto-Limpet Mk2",  2200, STORE_AUX,    MODULE_NONE,         AUX_AUTO_LIMPET, 2, SHIP_CLASS_SCOUT,  0 },
    { "Ammo Fab Mk1",     1400, STORE_AUX,    MODULE_NONE,         AUX_AMMO_FAB,    1, SHIP_CLASS_SCOUT,  0 },
    { "Ammo Fab Mk2",     3200, STORE_AUX,    MODULE_NONE,         AUX_AMMO_FAB,    2, SHIP_CLASS_SCOUT,  0 },
    { "Shield Mk1",       1100, STORE_AUX,    MODULE_NONE,         AUX_SHIELD,      1, SHIP_CLASS_SCOUT,  0 },
    { "Shield Mk2",       2600, STORE_AUX,    MODULE_NONE,         AUX_SHIELD,      2, SHIP_CLASS_SCOUT,  0 },
};
static const int STORE_SIZE = (int)(sizeof(STORE) / sizeof(STORE[0]));

/* ---------- names ---------- */

const char* module_name(ModuleType type) {
    switch (type) {
        case MODULE_MINING_LASER: return "Mining Laser";
        case MODULE_CANNON:       return "Cannon";
        default:                  return "-- empty --";
    }
}

const char* aux_name(AuxType type, int level) {
    static char buffer[32];
    switch (type) {
        case AUX_AUTO_MINER:  snprintf(buffer, sizeof(buffer), "Auto-Miner Mk%d", level);  return buffer;
        case AUX_AUTO_LIMPET: snprintf(buffer, sizeof(buffer), "Auto-Limpet Mk%d", level); return buffer;
        case AUX_AMMO_FAB:    snprintf(buffer, sizeof(buffer), "Ammo Fab Mk%d", level);    return buffer;
        case AUX_SHIELD:      snprintf(buffer, sizeof(buffer), "Shield Mk%d", level);      return buffer;
        default:              return "-- empty --";
    }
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
    return world.ships.active >= 0 && world.ships.fleet[world.ships.active].owned;
}

int ship_fleet_count(void) {
    int n = 0;
    for (int i = 0; i < FLEET_MAX; i++) if (world.ships.fleet[i].owned) n++;
    return n;
}

// Fleet indices are packed, so index 2 is always the third ship you own.
static int slot_of(int index) {
    int seen = 0;
    for (int i = 0; i < FLEET_MAX; i++) {
        if (!world.ships.fleet[i].owned) continue;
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
        if (!world.ships.fleet[i].owned) continue;
        if (i == world.ships.active) return seen;
        seen++;
    }
    return -1;
}

void ship_fleet_set_active(int index) {
    int slot = slot_of(index);
    if (slot >= 0) world.ships.active = slot;
}

const char* ship_fleet_name(int index) {
    Ship* s = ship_fleet_get(index);
    return s ? ship_class_def(s->ship_class)->name : "";
}

const char* ship_class_name(void) {
    return ship_is_owned() ? ship_class_def(ship_get()->ship_class)->name : "-- none --";
}

int ship_hit_size(void) {
    if (!ship_is_owned()) return DEFAULT_HIT_SIZE * PIXEL_SCALE;
    int size = ship_class_def(ship_get()->ship_class)->hit_size;
    return (size > 0 ? size : DEFAULT_HIT_SIZE) * PIXEL_SCALE;
}

int ship_hardpoint_count(void) { return ship_is_owned() ? ship_get()->hardpoint_count : 0; }
int ship_aux_slot_count(void)  { return ship_is_owned() ? ship_get()->aux_slot_count : 0; }

/* ---------- parts accounting, across the whole fleet ---------- */

static int equipped_count(ModuleType type) {
    int count = 0;
    for (int s = 0; s < FLEET_MAX; s++) {
        if (!world.ships.fleet[s].owned) continue;
        for (int i = 0; i < world.ships.fleet[s].hardpoint_count; i++)
            if (world.ships.fleet[s].hardpoint[i] == type) count++;
    }
    return count;
}

// A module can go on a hardpoint only if a spare is sitting in storage.
static int module_available(ModuleType type) {
    if (type == MODULE_NONE) return 1;
    return world.ships.owned_modules[type] - equipped_count(type) > 0;
}

// An auxiliary is a single unit: fitted to one ship at a time, fleet-wide.
static int aux_fitted_elsewhere(AuxType type, const Ship* except, int except_slot) {
    for (int s = 0; s < FLEET_MAX; s++) {
        if (!world.ships.fleet[s].owned) continue;
        for (int i = 0; i < world.ships.fleet[s].aux_slot_count; i++) {
            if (&world.ships.fleet[s] == except && i == except_slot) continue;
            if (world.ships.fleet[s].aux[i] == type) return 1;
        }
    }
    return 0;
}

static int fit_aux_to(Ship* ship, AuxType type, int level) {
    for (int i = 0; i < ship->aux_slot_count; i++) {
        if (ship->aux[i] == type) { ship->aux_level[i] = level; return 1; }
    }
    for (int i = 0; i < ship->aux_slot_count; i++) {
        if (ship->aux[i] == AUX_NONE && !aux_fitted_elsewhere(type, ship, i)) {
            ship->aux[i] = type;
            ship->aux_level[i] = level;
            return 1;
        }
    }
    return 0;
}

// Bolts on whatever is spare, filling this hull's slots in order.
static void refit_from_storage(Ship* ship) {
    for (int i = 0; i < ship->hardpoint_count; i++) {
        if (ship->hardpoint[i] != MODULE_NONE) continue;
        for (int type = MODULE_NONE + 1; type < MODULE_COUNT; type++) {
            if (!module_available((ModuleType)type)) continue;
            ship->hardpoint[i] = (ModuleType)type;
            break;
        }
    }
    for (int type = AUX_NONE + 1; type < AUX_COUNT; type++)
        if (world.ships.owned_aux_level[type] > 0 && !aux_fitted_elsewhere((AuxType)type, NULL, -1))
            fit_aux_to(ship, (AuxType)type, world.ships.owned_aux_level[type]);
}

// Adds a bare hull of `cls` to the fleet and makes it active. -1 if full.
static int commission(ShipClass cls) {
    int slot = -1;
    for (int i = 0; i < FLEET_MAX; i++) if (!world.ships.fleet[i].owned) { slot = i; break; }
    if (slot < 0) return -1;

    const ShipClassDef* def = ship_class_def(cls);
    Ship* ship = &world.ships.fleet[slot];

    memset(ship, 0, sizeof(*ship));
    ship->owned = 1;
    ship->ship_class = cls;
    ship->max_hull = def->max_hull;
    ship->hull = def->max_hull;
    ship->hardpoint_count = def->hardpoints;
    ship->aux_slot_count = def->aux_slots;

    refit_from_storage(ship);
    world.ships.active = slot;
    last_damage_time = 0;
    return slot;
}

void ship_init(void) {
    memset(world.ships.fleet, 0, sizeof(world.ships.fleet));
    memset(world.ships.owned_modules, 0, sizeof(world.ships.owned_modules));
    memset(world.ships.owned_aux_level, 0, sizeof(world.ships.owned_aux_level));
    world.ships.active = -1;
    last_damage_time = 0;
    ship_claim_base();
}

void ship_claim_base(void) {
    if (ship_fleet_count() > 0) return;   // only when you have nothing left

    // The starter hull is a gift, and comes with a laser if you own none.
    if (world.ships.owned_modules[MODULE_MINING_LASER] < 1)
        world.ships.owned_modules[MODULE_MINING_LASER] = 1;

    commission(SHIP_CLASS_SCOUT);
}

void ship_destroy(void) {
    if (!ship_is_owned()) return;

    Ship* ship = &world.ships.fleet[world.ships.active];

    // Everything bolted to this hull goes down with it; the rest of the fleet
    // and anything in storage is untouched.
    for (int i = 0; i < ship->hardpoint_count; i++) {
        ModuleType type = ship->hardpoint[i];
        if (type != MODULE_NONE && world.ships.owned_modules[type] > 0) world.ships.owned_modules[type]--;
    }
    for (int i = 0; i < ship->aux_slot_count; i++)
        if (ship->aux[i] != AUX_NONE) world.ships.owned_aux_level[ship->aux[i]] = 0;

    memset(ship, 0, sizeof(*ship));
    world.ships.active = -1;

    // Fall back to another hull if you have one; otherwise start over.
    for (int i = 0; i < FLEET_MAX; i++) if (world.ships.fleet[i].owned) { world.ships.active = i; break; }
    if (world.ships.active < 0) ship_claim_base();
}

/* ---------- derived stats for the active hull ---------- */

int ship_has_module(ModuleType type) {
    if (!ship_is_owned()) return 0;
    const Ship* ship = ship_get();
    for (int i = 0; i < ship->hardpoint_count; i++)
        if (ship->hardpoint[i] == type) return 1;
    return 0;
}

int ship_aux_level(AuxType type) {
    if (!ship_is_owned() || type == AUX_NONE) return 0;
    const Ship* ship = ship_get();
    for (int i = 0; i < ship->aux_slot_count; i++)
        if (ship->aux[i] == type) return ship->aux_level[i];
    return 0;
}

static int clamp_level(int level) {
    if (level < 0) return 0;
    if (level > AUX_MAX_LEVEL) return AUX_MAX_LEVEL;
    return level;
}

float ship_mining_range(void) {
    if (!ship_has_module(MODULE_MINING_LASER)) return 0.0f;
    return AUTO_MINER_RANGE[clamp_level(ship_aux_level(AUX_AUTO_MINER))];
}
int ship_mining_is_automatic(void) {
    return ship_has_module(MODULE_MINING_LASER) && ship_aux_level(AUX_AUTO_MINER) > 0;
}
float ship_limpet_range(void)  { return LIMPET_RANGE[clamp_level(ship_aux_level(AUX_AUTO_LIMPET))]; }
int   ship_limpet_drones(void) { return LIMPET_DRONES[clamp_level(ship_aux_level(AUX_AUTO_LIMPET))]; }
int   ship_fabricator_level(void) { return ship_aux_level(AUX_AMMO_FAB); }

Uint32 ship_last_damage_time(void) { return last_damage_time; }

int ship_hull(void)     { return ship_is_owned() ? ship_get()->hull : 0; }
int ship_max_hull(void) { return ship_is_owned() ? ship_get()->max_hull : 0; }
int ship_shield(void)   { return ship_is_owned() ? ship_get()->shield : 0; }

int ship_shield_capacity(void) {
    return SHIELD_CAPACITY[clamp_level(ship_aux_level(AUX_SHIELD))];
}

int ship_take_damage(int amount, Uint32 now) {
    if (!ship_is_owned() || amount <= 0) return 0;
    Ship* ship = ship_get();

    last_damage_time = now;

    int absorbed = (ship->shield < amount) ? ship->shield : amount;
    ship->shield -= absorbed;
    amount -= absorbed;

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
    if (now - last_damage_time < SHIELD_RECHARGE_DELAY_MS) return;
    if (now - last_regen_tick < 1000) return;

    last_regen_tick = now;
    ship->shield += SHIELD_REGEN_PER_SEC[clamp_level(ship_aux_level(AUX_SHIELD))];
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

/* ---------- the shipyard ---------- */

int shipyard_count(void) { return SHIP_CLASS_COUNT; }

const ShipClassDef* shipyard_get(int index) {
    if (index < 0 || index >= SHIP_CLASS_COUNT) return NULL;
    return &SHIP_CLASSES[index];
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

    return commission((ShipClass)index) >= 0;
}

/* ---------- the outfitter ---------- */

int ship_store_count(void) { return STORE_SIZE; }

const StoreItem* ship_store_get(int index) {
    if (index < 0 || index >= STORE_SIZE) return NULL;
    return &STORE[index];
}

int ship_store_is_owned(int index) {
    const StoreItem* item = ship_store_get(index);
    if (!item) return 0;

    switch (item->kind) {
        case STORE_AMMO: return 0;   // a consumable is never "owned"
        case STORE_AUX:  return world.ships.owned_aux_level[item->aux] >= item->aux_level;
        case STORE_MODULE:
        default:         return world.ships.owned_modules[item->module] > 0;
    }
}

int ship_store_buy(int index) {
    const StoreItem* item = ship_store_get(index);
    if (!item) return 0;

    if (item->kind == STORE_AMMO) {
        if (!ship_is_owned() || ship_get()->ammo >= SHIP_AMMO_CAPACITY) return 0;
        if (!credits_spend(item->price)) return 0;
        ship_add_ammo(item->ammo_rounds);
        return 1;
    }

    if (item->kind == STORE_AUX) {
        if (world.ships.owned_aux_level[item->aux] >= item->aux_level) return 0;
        if (!credits_spend(item->price)) return 0;

        world.ships.owned_aux_level[item->aux] = item->aux_level;

        // A unit already fitted anywhere is upgraded in place; a new one waits
        // in storage until the outfitter asks whether to fit it.
        for (int s = 0; s < FLEET_MAX; s++) {
            if (!world.ships.fleet[s].owned) continue;
            for (int i = 0; i < world.ships.fleet[s].aux_slot_count; i++)
                if (world.ships.fleet[s].aux[i] == item->aux) world.ships.fleet[s].aux_level[i] = item->aux_level;
        }
        return 1;
    }

    if (!credits_spend(item->price)) return 0;
    world.ships.owned_modules[item->module]++;
    return 1;
}

int ship_can_install(const StoreItem* item) {
    if (!item || !ship_is_owned()) return 0;
    const Ship* ship = ship_get();

    if (item->kind == STORE_MODULE) {
        if (!module_available(item->module)) return 0;
        for (int i = 0; i < ship->hardpoint_count; i++)
            if (ship->hardpoint[i] == MODULE_NONE) return 1;
        return 0;
    }

    if (item->kind == STORE_AUX) {
        if (world.ships.owned_aux_level[item->aux] <= 0) return 0;
        if (aux_fitted_elsewhere(item->aux, NULL, -1)) return 0;
        for (int i = 0; i < ship->aux_slot_count; i++)
            if (ship->aux[i] == AUX_NONE) return 1;
        return 0;
    }
    return 0;
}

int ship_install(const StoreItem* item) {
    if (!ship_can_install(item)) return 0;
    Ship* ship = ship_get();

    if (item->kind == STORE_MODULE) {
        for (int i = 0; i < ship->hardpoint_count; i++) {
            if (ship->hardpoint[i] == MODULE_NONE) { ship->hardpoint[i] = item->module; return 1; }
        }
        return 0;
    }
    return fit_aux_to(ship, item->aux, world.ships.owned_aux_level[item->aux]);
}

/* ---------- loadout cycling on the active hull ---------- */

int ship_cycle_hardpoint(int index) {
    if (!ship_is_owned()) return 0;
    Ship* ship = ship_get();
    if (index < 0 || index >= ship->hardpoint_count) return 0;

    ModuleType current = ship->hardpoint[index];
    ship->hardpoint[index] = MODULE_NONE;   // free it so the spare count is honest

    for (int step = 1; step <= MODULE_COUNT; step++) {
        ModuleType candidate = (ModuleType)((current + step) % MODULE_COUNT);
        if (module_available(candidate)) { ship->hardpoint[index] = candidate; return 1; }
    }

    ship->hardpoint[index] = current;
    return 0;
}

int ship_cycle_aux(int index) {
    if (!ship_is_owned()) return 0;
    Ship* ship = ship_get();
    if (index < 0 || index >= ship->aux_slot_count) return 0;

    AuxType current = ship->aux[index];
    for (int step = 1; step <= AUX_COUNT; step++) {
        AuxType candidate = (AuxType)((current + step) % AUX_COUNT);

        if (candidate != AUX_NONE) {
            if (world.ships.owned_aux_level[candidate] <= 0) continue;
            if (aux_fitted_elsewhere(candidate, ship, index)) continue;
        }

        ship->aux[index] = candidate;
        ship->aux_level[index] = (candidate == AUX_NONE) ? 0 : world.ships.owned_aux_level[candidate];
        return 1;
    }
    return 0;
}
