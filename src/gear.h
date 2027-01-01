#ifndef GEAR_H
#define GEAR_H

#include "skills.h"

/* What you fight with and in. Every weapon in a class shares one basic
   attack: a knife jabs the tile in front, a long blade sweeps around you, a
   gun shoots down a clear line. Armor protects and, if heavy and unskilled,
   slows you. No graphics here. */

typedef enum { ATTACK_JAB, ATTACK_SWEEP, ATTACK_SHOT } AttackShape;

typedef enum {
    WEAPON_FISTS,
    WEAPON_KNIFE,
    WEAPON_PIPE,
    WEAPON_SABRE,
    WEAPON_LASER_PISTOL,
    WEAPON_PLASMA_RIFLE,
    WEAPON_CLAWS,          // vermin only
    // Artifacts (artifact.h): yours while you carry them, never sold here.
    WEAPON_WIDOWS_CARBINE,
    WEAPON_BREACHING_MAUL,
    WEAPON_LANTERN_PISTOL,
    WEAPON_HELION_RIFLE,
    WEAPON_SAINT_OF_KNIVES,
    WEAPON_QUIET_NEEDLE,
    WEAPON_DUELING_SABRE,
    WEAPON_FLARE_GUN,
    // What hacked robots fight with: built in, never yours.
    WEAPON_BRUSHES,
    WEAPON_ZAPPER,
    WEAPON_SERVO_ARMS,
    WEAPON_HYDRAULIC_CLAMP,
    WEAPON_AUTOGUN,
    // Added later; at the end so saves keep their numbers.
    WEAPON_COMBAT_KNIFE,
    WEAPON_VIBRO_KNIFE,
    WEAPON_WRENCH,
    WEAPON_STUN_BATON,
    WEAPON_SHOCK_MAUL,
    WEAPON_MACHETE,
    WEAPON_MONO_EDGE,
    WEAPON_SLUG_PISTOL,
    WEAPON_ION_PISTOL,
    WEAPON_SMG,
    WEAPON_SCATTERGUN,
    WEAPON_RAIL_CARBINE,
    WEAPON_COUNT
} Weapon;

typedef struct {
    const char* name;
    Skill       skill;
    AttackShape shape;
    int         range;          // tiles
    int         damage_min, damage_max;
    int         price;          // 0: not sold
    int         knocks_out;     // drops people unconscious rather than dead
    const char* artifact;       // the artifact it is, by name; NULL for an ordinary one
    float       weight;         // kg, against what you can carry
} WeaponDef;

typedef enum {
    ARMOR_NONE,
    ARMOR_VEST,       // light
    ARMOR_COAT,       // light
    ARMOR_PLATE,      // heavy
    // Artifacts, as the weapons.
    ARMOR_GUILD_COAT,
    ARMOR_GLASS_CARAPACE,
    ARMOR_DIVERS_HELMET,
    ARMOR_PENITENTS_MAIL,
    ARMOR_RIOT_SHIELD,
    // Added later, at the end as the weapons.
    ARMOR_FLAK_JACKET,
    ARMOR_BALLISTIC_WEAVE,
    ARMOR_HARDSUIT,
    ARMOR_EXO_FRAME,
    ARMOR_COUNT
} Armor;

typedef struct {
    const char* name;
    Skill       skill;        // light or heavy armor
    int         protection;   // taken off every hit
    int         heavy;
    int         price;
    const char* artifact;     // as WeaponDef's
    float       weight;       // kg
} ArmorDef;

/* How well a weapon or armor was made: one of five grades of every ordinary
   piece. A grade scales what it does (damage, protection) and what it is
   worth. Artifacts are one of a kind and count as Standard. */
typedef enum {
    GRADE_SCRAP,
    GRADE_STANDARD,
    GRADE_FINE,
    GRADE_MILITARY,
    GRADE_PROTOTYPE,
    GRADE_COUNT
} Grade;

const char* grade_name(Grade g);        // "Scrap", "Standard", ...
float grade_power(Grade g);             // times damage or protection
float grade_value(Grade g);             // times price
// "Fine shotgun"; a Standard piece goes by its own name.
void  gear_item_name(int kind, int type, Grade g, char* out, int size);

/* Salvage: the tech you strip from wrecks and machines, carried to sell. */
typedef enum {
    SALVAGE_FRAYED_WIRING,
    SALVAGE_CRACKED_BOARD,
    SALVAGE_SPENT_CELL,
    SALVAGE_BENT_SERVO,
    SALVAGE_CIRCUIT_BOARD,
    SALVAGE_POWER_CELL,
    SALVAGE_SERVO_MOTOR,
    SALVAGE_OPTIC_LENS,
    SALVAGE_SENSOR_CORE,
    SALVAGE_DATA_SHARD,
    SALVAGE_GYRO,
    SALVAGE_FUSION_CAPACITOR,
    SALVAGE_NAV_PROCESSOR,
    SALVAGE_LATTICE_CHIP,
    SALVAGE_REACTOR_COIL,
    SALVAGE_COUNT
} Salvage;

typedef struct {
    const char* name;
    float       weight;   // kg each
    int         value;    // credits each, what a buyer pays
    int         tier;     // 1..5: how deep, or how dangerous, the place it comes from
    const char* about;
} SalvageDef;

const SalvageDef* salvage_def(Salvage s);
// A piece of the given tier or near it, for a drop or a find.
Salvage salvage_roll(int tier);

/* The bag: everything ordinary you carry, each kind and grade of thing one
   entry with a count. Fists are always yours and never in it; artifacts go
   by who holds them (artifact.h) and never in it either. */
typedef enum { BAG_EMPTY, BAG_WEAPON, BAG_ARMOR, BAG_SALVAGE, BAG_KIT } BagKind;
/* Kits (BAG_KIT, type KIT_CAMP): one use each. A camp kit beds you down
   wherever you stand, for a proper night's sleep away from a bed (rest.h).
   Sold at the armories. */
enum { KIT_CAMP, KIT_COUNT };
#define CAMP_KIT_PRICE  60
#define CAMP_KIT_WEIGHT 2.5f
#define BAG_MAX 64
typedef struct {
    unsigned char kind;    // BagKind
    unsigned char type;    // Weapon, Armor or Salvage
    unsigned char grade;   // Grade (salvage: unused)
    unsigned char count;
} BagItem;

int            bag_count(void);                 // entries, not pieces
const BagItem* bag_item(int i);                 // NULL past the end
int  bag_find(int kind, int type, Grade g);     // entry, or -1
// Puts n in. 0 if the bag has no entry left for a new kind (it never refuses
// for weight: being over is slow, not impossible).
int  bag_add(int kind, int type, Grade g, int n);
// Takes n out (fewer if there are fewer); unequips it if that was the last.
int  bag_remove(int kind, int type, Grade g, int n);
float bag_item_weight(const BagItem* it);       // one piece
int   bag_item_value(const BagItem* it);        // one piece, what a buyer pays

/* Weight against what you can carry. Over it you are slower in a fight;
   far over (half again), barely able to move. */
float gear_load(void);         // kg on you: bag, artifacts worn, food
float gear_capacity(void);     // kg, from Athletics
int   gear_overloaded(void);   // 0 within, 1 over, 2 far over

/* Jewelry: two to wear at once, each with something to give. Simple pieces
   are sold at the armories; the artifact jewels are stronger, and rarer. */
#define JEWEL_SLOTS 2

typedef enum {
    JEWEL_COPPER_RING,
    JEWEL_QUARTZ_PENDANT,
    JEWEL_WRISTBAND,
    JEWEL_SILVER_ANKLET,
    JEWEL_IRON_TORC,
    // Artifacts.
    JEWEL_GOVERNORS_SIGNET,
    JEWEL_NINE_OF_CUPS,
    JEWEL_PILOTS_WINGS,
    JEWEL_MERIDIAN_PEARL,
    JEWEL_PLATINUM_RING,
    JEWEL_BELLWEATHER_LOCKET,
    JEWEL_COUNT
} Jewel;

typedef struct {
    const char* name;
    int         health, psi, fatigue;   // added to the maximum
    int         move;                   // tiles per turn in a fight
    int         protection;             // taken off every hit, on top of armor
    int         price;                  // 0: not sold
    const char* artifact;
} JewelDef;

const JewelDef* jewel_def(Jewel j);
int   gear_owns_jewel(Jewel j);
Jewel gear_jewel(int slot);              // JEWEL_COUNT for an empty slot
int   gear_wearing_jewel(Jewel j);       // in either slot
// On if off, off if on. Into an empty slot, or else in place of the first.
// Returns the jewel it took off to make room, or JEWEL_COUNT.
Jewel gear_toggle_jewel(Jewel j);
// Into that slot, in place of whatever is there (moved from the other if worn).
void  gear_wear_jewel(Jewel j, int slot);
void  gear_take_off_jewel(int slot);
int   gear_buy_jewel(Jewel j);           // spends credits, puts it on if there is room
// What everything worn adds up to.
int   gear_bonus_health(void);
int   gear_bonus_psi(void);
int   gear_bonus_fatigue(void);
// What a hit has taken off it: armor and jewelry together.
int   gear_protection(void);
// Puts down anything worn that is no longer yours (an artifact sold or lost)
// and keeps health within its maximum. Cheap: call whenever things change.
void  gear_check(void);

const WeaponDef* weapon_def(Weapon w);
/* How long a blow with it takes, against a plain one (1.0): knives and the
   SMG are quick, the mauls and long guns slow; and the word for it. */
float       weapon_pace(Weapon w);
const char* weapon_pace_name(Weapon w);
/* Armor cuts a share of every blow: this much for `protection` points,
   8% a point, never more than 60%. */
float       armor_cut(int protection);
const ArmorDef*  armor_def(Armor a);

void gear_init(void);        // fists and a knife, no armor

int    gear_owns_weapon(Weapon w);
int    gear_owns_armor(Armor a);
Weapon gear_weapon(void);
Armor  gear_armor(void);
Grade  gear_weapon_grade(void);    // of the one in hand: Standard for fists, artifacts
Grade  gear_armor_grade(void);
// Takes up the best grade of it you have.
void   gear_equip_weapon(Weapon w);
void   gear_equip_armor(Armor a);
// That grade of it exactly.
void   gear_equip_weapon_graded(Weapon w, Grade g);
void   gear_equip_armor_graded(Armor a, Grade g);
// The damage a weapon of that grade does, low and high.
void   gear_damage(Weapon w, Grade g, int* lo, int* hi);
int    gear_armor_protection(Armor a, Grade g);
// Its own price at that grade (what a shop asks; a buyer pays less).
int    gear_price(int kind, int type, Grade g);
// Fills in the new bag from what a save of an older version owned.
void   gear_after_load(int old_version);
Weapon gear_next_weapon(void);     // the next one you own, for switching in a fight

// Spends credits on a Standard one; returns 1 if bought (and equips it).
int gear_buy_weapon(Weapon w);
int gear_buy_armor(Armor a);
// What a shop pays for one of a bag entry, and selling it (1 if sold).
#define GEAR_SELL_SHARE 0.3f
int gear_sell_value(const BagItem* it);
int gear_sell(int bag_index);

// Tiles per turn: 3, less in heavy armor you cannot wear, more with a gun you
// handle well.
int gear_move_range(void);

// Short words for a jewel's gifts, e.g. "+3 health +1 move".
void gear_jewel_describe(Jewel j, char* out, int size);

#endif // GEAR_H
