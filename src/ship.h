#ifndef SHIP_H
#define SHIP_H

#include <SDL2/SDL.h>

// Largest loadout any hull provides; the arrays below are sized to these, while
// each ship class reports how many of them it actually has.
#define HARDPOINT_MAX       4
#define AUX_SLOT_MAX        9
// Credits per point of hull restored at the outfitter.
#define REPAIR_COST_PER_POINT 9

// Baseline reach of the mining laser with no auxiliary support.
#define MINING_RANGE_BASE  1000.0f   // every mining beam's reach: size buys speed, not range

/* Modules that occupy a hardpoint. */
typedef enum {
    MODULE_NONE,
    MODULE_MINING_LASER,   // free with the base ship; manual unless automated
    MODULE_CANNON,         // ejects material as ammunition
    MODULE_BEAM_LASER,     // a weapon: short bursts of beam, no ammunition
    /* The rest of the armoury (arms.c says how each one fires). The ones that
       shoot rounds draw on the cannon's magazine; the launchers carry their
       own ordnance, bought by the box; the energy weapons need none. */
    MODULE_AUTOCANNON,     // a hail of tracer rounds
    MODULE_FLAK,           // a spread of pellets, short range
    MODULE_RAILGUN,        // one slug, instantly, through everything in line
    MODULE_PLASMA,         // a slow hot bolt that splashes
    MODULE_SPINNER,        // spinning slugs that go through a target or two
    MODULE_WAVE,           // a slow wide wave that passes through all it meets
    MODULE_ION,            // a pulse that barely scratches but stalls a ship
    MODULE_ARC,            // lightning that jumps from ship to ship
    MODULE_ROCKET_POD,     // unguided rockets (rockets)
    MODULE_SEEKER,         // homing missiles (rockets)
    MODULE_TORPEDO,        // slow, heavy, a little guided (torpedoes)
    MODULE_BOMB_RACK,      // a mine laid ahead, that goes off near a ship (bombs)
    MODULE_COUNT
} ModuleType;

/* Modules that occupy an auxiliary slot and use no hardpoint. */
typedef enum {
    AUX_NONE,
    AUX_AUTO_MINER,        // fires the mining laser for you and extends its range
    AUX_ROVER,       // reels in ore fragments so you need not fly into them
    AUX_AMMO_FAB,          // smelts iron from the hold into cannon rounds
    AUX_SHIELD,            // absorbs damage before the hull, recharging on its own
    AUX_REFINER,           // refines raw ore in the hold as you go (refine.h)
    AUX_POINT_DEFENSE,     // shoots down incoming rounds on its own
    /* Abilities (all but the Sensor, which just runs): each one fitted is given
       a key (1-4, or A B X Y on a pad), in the order of the slots, and has to
       recharge after use. */
    AUX_EMP,               // a pulse that stalls every ship near you
    AUX_CLOAK,             // unseen until you fire or it runs out
    AUX_BLINK,             // a short jump straight ahead
    AUX_SCANNER,           // the Sensor, passive: hostiles on the HUD, and hollow asteroids found
    AUX_DECOY,             // a hologram the hostiles shoot at instead
    AUX_CHAFF,             // a cloud that throws their aim off
    AUX_OVERDRIVE,         // every gun fires faster for a while
    AUX_BARRIER,           // nothing gets through for a moment
    /* A remote turret: a mount of its own for any hardpoint weapon (ship.c
       keeps what is in it, a slot after the auxiliaries). A gunner in the
       passenger chair aims it (one turret to a chair); with nobody there it picks the nearest
       hostile itself, at a shot a second. A mining laser on it cuts rock on
       its own, as the Auto-Miner does. */
    AUX_TURRET,
    AUX_COUNT
} AuxType;

/* Every part comes in three sizes. A part fits a slot its own size or bigger.
   For the auxiliaries the size is what the old marks were: a Shield M is the
   old Shield Mk2. */
typedef enum { SIZE_NONE, SIZE_S, SIZE_M, SIZE_L, SIZE_COUNT } PartSize;

/* What a slot takes. Every hull has one power slot (its middle) and one
   thruster slot (its stern), both of the hull's core size. */
typedef enum { SLOT_HARDPOINT, SLOT_AUX, SLOT_POWER, SLOT_THRUSTER, SLOT_COMPUTER,
               SLOT_TURRET,   // the remote turret's mount: takes a hardpoint part
               SLOT_CLASS_COUNT } SlotClass;

// The one kind of part that goes in a power or thruster slot.
#define CORE_PART 1

/* A part, wherever it is: `type` is a ModuleType for a hardpoint, an AuxType
   for an auxiliary, CORE_PART for the core slots; 0 for none. */
typedef struct {
    unsigned char cls;    // SlotClass
    unsigned char type;
    unsigned char size;   // PartSize
} PartSpec;

// A part in a slot. Off, it draws no power and does nothing.
typedef struct {
    unsigned char type;   // 0: the slot is empty
    unsigned char size;
    unsigned char on;
} Fitted;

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

    /* How big a target it is, in art pixels (times PIXEL_SCALE on screen).
       The collision box cannot turn with the hull, so it is square: the
       ship's own size, taken a little forgiving. */
    int         hit_size;

    /* What it looks like, and what comes out of its guns. The shield envelope
       is cut to fit its own hull, and the projectile art is the faction's. */
    SpriteSheet hull;
    SpriteSheet shield;
    SpriteSheet cannon;
    SpriteSheet beam;

    /* Slot sizes: hardpoints from the nose back, auxiliaries in order, and
       the core (power and thrusters). Mass sets how hard thrusters push it. */
    unsigned char hardpoint_size[HARDPOINT_MAX];
    unsigned char aux_size[AUX_SLOT_MAX];
    unsigned char core_size;
    float         mass;
} ShipClassDef;

/* A fleet slot's `owned`: empty, yours to fly, or a wreck waiting on an
   insurance claim at a shipyard (ship_insurance_claim). */
enum { SHIP_EMPTY = 0, SHIP_FLYABLE = 1, SHIP_WRECKED = 2 };

typedef struct {
    int        owned;                     // SHIP_EMPTY, SHIP_FLYABLE, or SHIP_WRECKED once destroyed
    ShipClass  ship_class;
    int        hull;                      // damage persists until repaired
    int        max_hull;
    int        shield;                    // absorbed before the hull takes any
    int        hardpoint_count;           // how many of the arrays below are real
    int        aux_slot_count;
    Fitted     hardpoint[HARDPOINT_MAX];
    Fitted     aux[AUX_SLOT_MAX];
    Fitted     power;                     // the Power System, in the middle
    Fitted     thruster;                  // at the stern
    /* The flight computer: on, it flies the momentum for you (Assisted);
       off or missing, you fly it yourself (Newtonian). It sits in what was
       the padding before `ammo`, so a ship is the size it was and older
       saves still load (their ships get one on loading: ship_after_load). */
    Fitted     computer;
    int        ammo;                      // cannon rounds in the magazine
    int        ordnance[3];               // launcher stores: ORDNANCE_*
    int        style;                     // whose design: SHIP_STYLE_* (its art)
} Ship;

/* Every class comes in each of the three shipwrights' styles: the same hull,
   the same numbers, drawn in their own art. (The order matches fleetart.h.) */
enum { SHIP_STYLE_KLAED, SHIP_STYLE_NAIRAN, SHIP_STYLE_NAUTOLAN, SHIP_STYLE_COUNT };
const char* ship_style_name(int style);

/* A look: a class in a style, as one number (for anything that draws a hull
   and was handed a class before). A plain class number is its Kla'ed look. */
#define SHIP_LOOK(cls, style) ((int)(cls) + (style) * SHIP_CLASS_COUNT)
#define SHIP_LOOK_COUNT       (SHIP_CLASS_COUNT * SHIP_STYLE_COUNT)
#define SHIP_LOOK_CLASS(look) ((ShipClass)((look) % SHIP_CLASS_COUNT))
#define SHIP_LOOK_STYLE(look) ((look) / SHIP_CLASS_COUNT)
int                ship_look_of(const Ship* ship);
const SpriteSheet* ship_look_hull(int look);
const SpriteSheet* ship_look_shield(int look);   // path NULL: no envelope art, the plain bubble
const char*        ship_look_engine(int look);   // the engine flame sheet

// Spare parts, fleet-wide: bought and not fitted, or taken off a hull.
#define STORAGE_MAX 48

/* What a store row sells. */
typedef enum {
    STORE_PART,
    STORE_AMMO      // a consumable: buyable again and again
} StoreKind;

typedef struct {
    char        name[32];
    int         price;
    StoreKind   kind;
    PartSpec    part;          // STORE_PART only
    int         ammo_rounds;   // STORE_AMMO only
    int         ordnance;      // STORE_AMMO: -1 cannon rounds, else ORDNANCE_*
} StoreItem;

/* What the launchers fire, carried apart from the cannon's rounds. */
enum { ORDNANCE_ROCKET, ORDNANCE_TORPEDO, ORDNANCE_BOMB, ORDNANCE_COUNT };
const char* ordnance_name(int kind);       // "Rockets"
int   ship_ordnance(int kind);
int   ship_ordnance_capacity(int kind);
int   ship_use_ordnance(int kind);         // 1 if one was there and spent
// Whether an aux part is an ability, fired from its own key.
int   aux_is_ability(AuxType type);

// You can own several hulls at once and fit them differently.
#define FLEET_MAX 8

void  ship_init(void);
Ship* ship_get(void);              // the hull you are currently flying
int   ship_is_owned(void);

/* Insurance. A destroyed ship is a wreck (SHIP_WRECKED), kept as it was
   fitted; at any shipyard it is yours again, hull whole, for a tenth of its
   hull's price and every part on it (the starter Scout too). With no other
   ship to fly, the yard lends you what you're short: your credits go below
   zero, and what you earn pays it off (credits_borrow). */
int   ship_wreck_count(void);
int   ship_wreck_slot(int k);          // fleet slot of the k-th wreck, or -1
int   ship_insurance_cost(int slot);
int   ship_insurance_claim(int slot);  // what was paid, or -1 (too poor, say)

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
int         shipyard_look(int index);  // the class and style that row sells (SHIP_LOOK)
const char* shipyard_name(int index);  // "Nairan Scout"

/* The hold: how many units of ore (raw and refined together) the hull being
   flown carries. The Fighter's is the smallest, the Support ship (a hauler)
   the biggest. What you have stays yours over it (a smaller hull, say): you
   just take no more till there is room. */
int   ship_hold_capacity(void);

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
// How long the auto-miner takes over a cut, against the laser's own pace: a
// bigger one cuts faster.
float ship_auto_mine_pace(void);
int   ship_mining_is_automatic(void);
// The biggest mining laser on the hull, a hardpoint's or the turret's.
int   ship_mining_size(void);
/* The remote turrets: one to a passenger chair, so one on most hulls and
   two on the big ones (ship_passenger_seats). Turret k (in aux slot order)
   is the gunner's in chair k. How many are fitted on the hull flown, and
   the weapon in turret k's mount (NULL if empty, or the turret is off). */
#define TURRET_MAX 2
int           ship_passenger_seats(ShipClass cls);
int           ship_turret_count(void);
const Fitted* ship_turret_gun(int k);
int   ship_has_module(ModuleType type);

// Size of `type` fitted to an auxiliary slot and switched on, or 0 if none.
int   ship_aux_level(AuxType type);

// Size of the largest switched-on hardpoint module of `type`, 0 if none.
int   ship_module_size(ModuleType type);

/* Power, in kW: what the Power System gives and what the parts switched on
   take. Never more taken than given: switching on refuses past the budget. */
int   ship_power_supply_of(const Ship* ship);
int   ship_power_draw_of(const Ship* ship);

// Thrust over mass: what one frame of full burn adds to the speed. 0 with no
// thrusters running.
float ship_acceleration(void);

/* How quickly the hull comes round, as a share of the quickest there is:
   the hull's own handling, a little more on bigger thrusters. The starter
   Scout is a bit over half; a Fighter on its thrusters, the whole. */
float ship_agility(void);

// The core slots, then the guns and auxiliaries.
#define SLOT_CORE_COUNT  3
#define SLOT_POWER_AT    0
#define SLOT_THRUSTER_AT 1
#define SLOT_COMPUTER_AT 2

/* Whether the flight computer is fitted and running: Assisted flight. Off,
   or with none fitted, the ship flies Newtonian. */
int  ship_flight_computer_on(void);
int  ship_has_flight_computer(void);
// Switches it on or off; 0 if there is none, or no power to spare for it.
int  ship_toggle_flight_computer(void);
// After a save is loaded: every ship gets the flight computer it came with.
void ship_after_load(void);

// Why this hull can't fly, or NULL if it can.
const char* ship_flight_problem(void);

// Reach of the fitted rover, or 0 when the ship has none.
float ship_rover_range(void);

// How many rover drones the fitted module launches.
int   ship_rover_drones(void);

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
// When the shield, and the hull under it, last took a hit (0: never). For the edge flash.
Uint32 ship_last_hull_hit(void);
Uint32 ship_last_shield_hit(void);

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
int ship_can_install(const StoreItem* item);   // is there an empty slot for it right now
int ship_install(const StoreItem* item);       // fits it: 1 switched on, 2 fitted but off, 0 failed

/* Slots of one hull, numbered: 0 the power slot, 1 the thrusters, then the
   hardpoints, then the auxiliaries. */
int        ship_slot_count(const Ship* ship);
SlotClass  ship_slot_class(const Ship* ship, int slot);
int        ship_slot_index(const Ship* ship, int slot);    // within its class
int        ship_slot_size(const Ship* ship, int slot);
Fitted*    ship_slot(Ship* ship, int slot);
PartSpec   ship_slot_part(const Ship* ship, int slot);     // type 0 if empty

/* Fitting. A part fits a slot of its class its size or bigger; whatever was
   there goes back to storage. It comes on if the power allows, else off. */
int  ship_part_fits(const Ship* ship, int slot, PartSpec part);
int  ship_fit(Ship* ship, int slot, int stored);   // 1 on, 2 fitted but off, 0 failed
int  ship_unfit(Ship* ship, int slot);             // to storage; 0 if storage is full
/* Switches a slot's part on or off. Refuses to switch on past the budget
   (returns 0); the Power System itself is always on. */
int  ship_toggle(Ship* ship, int slot);

int             ship_storage_count(void);
const PartSpec* ship_storage_get(int index);
int             ship_storage_has(PartSpec part);    // how many of this exact part
int             ship_storage_take(PartSpec part);   // one out of storage, sold: 0 if there was none

/* Parts in words, and their power. */
const char* part_name(PartSpec part);              // "Shield (M)"
const char* part_base_name(PartSpec part);         // "Shield"
const char* slot_class_name(SlotClass cls);        // "Hardpoint"
char        size_letter(int size);                 // 'S', 'M', 'L'
int         part_power_draw(PartSpec part);        // kW taken; 0 for the Power System
int         part_power_supply(PartSpec part);      // kW given; Power Systems only
float       part_thrust(PartSpec part);            // thrusters only

const char* module_name(ModuleType type);
const char* aux_name(AuxType type, int level);

#endif // SHIP_H
