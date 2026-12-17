#ifndef SHIP_H
#define SHIP_H

#include <SDL2/SDL.h>

// Largest loadout any hull provides; the arrays below are sized to these, while
// each ship class reports how many of them it actually has.
#define HARDPOINT_MAX       4
#define AUX_SLOT_MAX        8
// Credits per point of hull restored at the outfitter.
#define REPAIR_COST_PER_POINT 9

// Baseline reach of the mining laser with no auxiliary support.
#define MINING_RANGE_BASE   100.0f

/* Modules that occupy a hardpoint. */
typedef enum {
    MODULE_NONE,
    MODULE_MINING_LASER,   // free with the base ship; manual unless automated
    MODULE_CANNON,         // ejects material as ammunition
    MODULE_COUNT
} ModuleType;

/* Modules that occupy an auxiliary slot and use no hardpoint. */
typedef enum {
    AUX_NONE,
    AUX_AUTO_MINER,        // fires the mining laser for you and extends its range
    AUX_AUTO_LIMPET,       // reels in ore fragments so you need not fly into them
    AUX_AMMO_FAB,          // smelts iron from the hold into cannon rounds
    AUX_SHIELD,            // absorbs damage before the hull, recharging on its own
    AUX_COUNT
} AuxType;

/* Hull types the player can fly: the Kla'ed line, smallest first. Each is named
   for the art it flies in, so a class and its sprite can never drift apart. */
typedef enum {
    SHIP_CLASS_SCOUT,          // free starter
    SHIP_CLASS_FIGHTER,
    SHIP_CLASS_BOMBER,
    SHIP_CLASS_TORPEDO,
    SHIP_CLASS_FRIGATE,
    SHIP_CLASS_SUPPORT,
    SHIP_CLASS_BATTLECRUISER,
    SHIP_CLASS_DREADNOUGHT,
    SHIP_CLASS_COUNT
} ShipClass;

/* A strip of same-sized frames, drawn nose-up and running left to right.
   `frames` is 1 for a still. A NULL path means this hull has no art of that
   kind, and whatever drew it before the sprites went in draws it instead. */
typedef struct {
    const char* path;
    int frame_w, frame_h;
    int frames;
    int frame_ms;         // how long each frame is held
} SpriteSheet;

typedef struct {
    const char* name;
    int         price;         // 0 for the free starter hull
    int         hardpoints;
    int         aux_slots;
    int         max_hull;

    /* How big a target it is. The collision box cannot turn with the hull, so
       it is square: the ship's own size, taken a little forgiving. */
    int         hit_size;

    /* What it looks like, and what comes out of its guns. The shield envelope
       is cut to fit its own hull, and the projectile art is the faction's. */
    SpriteSheet hull;
    SpriteSheet shield;
    SpriteSheet cannon;
    SpriteSheet beam;
    float       scale;         // the capitals are drawn from bigger frames
} ShipClassDef;

typedef struct {
    int        owned;                     // 0 once the ship is destroyed
    ShipClass  ship_class;
    int        hull;                      // damage persists until repaired
    int        max_hull;
    int        shield;                    // absorbed before the hull takes any
    int        hardpoint_count;           // how many of the arrays below are real
    int        aux_slot_count;
    ModuleType hardpoint[HARDPOINT_MAX];
    AuxType    aux[AUX_SLOT_MAX];
    int        aux_level[AUX_SLOT_MAX];   // mark of the module in each aux slot
    int        ammo;                      // cannon rounds in the magazine
} Ship;

/* What a store row sells. */
typedef enum {
    STORE_MODULE,
    STORE_AUX,
    STORE_AMMO      // a consumable: buyable again and again, never "owned"
} StoreKind;

typedef struct {
    const char* name;
    int         price;
    StoreKind   kind;
    ModuleType  module;
    AuxType     aux;
    int         aux_level;
    ShipClass   ship_class;
    int         ammo_rounds;   // STORE_AMMO only
} StoreItem;

// You can own several hulls at once and fit them differently.
#define FLEET_MAX 8

void  ship_init(void);
Ship* ship_get(void);              // the hull you are currently flying
int   ship_is_owned(void);

/* The fleet. Indices are stable while nothing is bought or lost. */
int   ship_fleet_count(void);
Ship* ship_fleet_get(int index);
int   ship_fleet_active(void);     // -1 when the fleet is empty
void  ship_fleet_set_active(int index);
const char* ship_fleet_name(int index);

/* The shipyard sells hulls; the outfitter sells the parts that go on them. */
int         shipyard_count(void);
const ShipClassDef* shipyard_get(int index);
int         shipyard_price(int index);
int         shipyard_buy(int index);   // 1 on success; the new hull becomes active

// Slot counts of the hull currently flown; 0 when the ship is gone.
int   ship_hardpoint_count(void);
int   ship_aux_slot_count(void);

// Side of the square collision box for the hull being flown.
int   ship_hit_size(void);

const ShipClassDef* ship_class_def(ShipClass cls);
const char*         ship_class_name(void);
void  ship_claim_base(void);   // hand out the free starter hull
void  ship_destroy(void);      // hull and everything mounted on it are gone

/* Derived combat/mining stats, read by the space mode each frame. */
float ship_mining_range(void);
int   ship_mining_is_automatic(void);
int   ship_has_module(ModuleType type);

// Mark of `type` fitted to an auxiliary slot, or 0 if none is installed.
int   ship_aux_level(AuxType type);

// Reach of the fitted limpet, or 0 when the ship has none.
float ship_limpet_range(void);

// How many limpet drones the fitted module launches.
int   ship_limpet_drones(void);

/* Hull and shields. Hull damage persists across docking and is only undone by
   paying for repairs; shields refill on their own once you stop taking fire. */
int   ship_hull(void);
int   ship_max_hull(void);
int   ship_shield(void);
int   ship_shield_capacity(void);

// Applies `amount` to the shield first, then the hull. Returns 1 if this blow
// destroyed the ship.
int   ship_take_damage(int amount, Uint32 now);

// Regenerates the shield once the ship has been left alone long enough.
void  ship_update_shield(Uint32 now);

// When the ship was last hit; 0 if it has never taken damage.
Uint32 ship_last_damage_time(void);

int   ship_repair_cost(void);   // credits to restore the hull fully, 0 if intact
int   ship_repair(void);        // pays and repairs; returns points restored

/* Cannon ammunition. Bought at the outfitter, carried between runs, and lost
   with the hull if the ship is destroyed. */
int   ship_ammo(void);
int   ship_ammo_capacity(void);
void  ship_add_ammo(int rounds);
int   ship_use_ammo(void);          // 1 if a round was available and spent

// Mark of the fitted ammo fabricator, 0 if none.
int   ship_fabricator_level(void);

/* Store */
int              ship_store_count(void);
const StoreItem* ship_store_get(int index);
int              ship_store_is_owned(int index);
int              ship_store_buy(int index);   // 1 on success

/* Installing. Buying a part puts it in storage; fitting it is a separate step,
   so the outfitter can ask rather than decide for you. */
int ship_can_install(const StoreItem* item);   // is there room for it right now
int ship_install(const StoreItem* item);       // fits it; 1 on success

/* Loadout: advance a slot to the next compatible module the player owns. */
int ship_cycle_hardpoint(int index);
int ship_cycle_aux(int index);

const char* module_name(ModuleType type);
const char* aux_name(AuxType type, int level);

#endif // SHIP_H
