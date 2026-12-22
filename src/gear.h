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
    ARMOR_COUNT
} Armor;

typedef struct {
    const char* name;
    Skill       skill;        // light or heavy armor
    int         protection;   // taken off every hit
    int         heavy;
    int         price;
    const char* artifact;     // as WeaponDef's
} ArmorDef;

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
const ArmorDef*  armor_def(Armor a);

void gear_init(void);        // fists and a knife, no armor

int    gear_owns_weapon(Weapon w);
int    gear_owns_armor(Armor a);
Weapon gear_weapon(void);
Armor  gear_armor(void);
void   gear_equip_weapon(Weapon w);
void   gear_equip_armor(Armor a);
Weapon gear_next_weapon(void);     // the next one you own, for switching in a fight

// Spends credits; returns 1 if bought (and equips it).
int gear_buy_weapon(Weapon w);
int gear_buy_armor(Armor a);

// Tiles per turn: 3, less in heavy armor you cannot wear, more with a gun you
// handle well.
int gear_move_range(void);

// Short words for a jewel's gifts, e.g. "+3 health +1 move".
void gear_jewel_describe(Jewel j, char* out, int size);

#endif // GEAR_H
