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
} WeaponDef;

typedef enum {
    ARMOR_NONE,
    ARMOR_VEST,       // light
    ARMOR_COAT,       // light
    ARMOR_PLATE,      // heavy
    ARMOR_COUNT
} Armor;

typedef struct {
    const char* name;
    Skill       skill;        // light or heavy armor
    int         protection;   // taken off every hit
    int         heavy;
    int         price;
} ArmorDef;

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

#endif // GEAR_H
