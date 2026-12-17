#include "gear.h"
#include "credits.h"
#include "world.h"

static const WeaponDef WEAPONS[WEAPON_COUNT] = {
    { "Fists",        SKILL_HAND_TO_HAND, ATTACK_JAB,   1, 1, 3,    0, 1 },
    { "Knife",        SKILL_SHORT_BLADE,  ATTACK_JAB,   1, 3, 5,   60, 0 },
    { "Lead pipe",    SKILL_BLUNT,        ATTACK_JAB,   1, 4, 7,   90, 0 },
    { "Sabre",        SKILL_LONG_BLADE,   ATTACK_SWEEP, 2, 4, 7,  400, 0 },
    { "Laser pistol", SKILL_FIREARMS,     ATTACK_SHOT, 10, 3, 6,  350, 0 },
    { "Plasma rifle", SKILL_FIREARMS,     ATTACK_SHOT, 10, 6, 10, 1400, 0 },
    { "Claws",        SKILL_HAND_TO_HAND, ATTACK_JAB,   1, 1, 2,    0, 0 },
};

static const ArmorDef ARMORS[ARMOR_COUNT] = {
    { "No armor",      SKILL_LIGHT_ARMOR, 0, 0,    0 },
    { "Padded vest",   SKILL_LIGHT_ARMOR, 1, 0,  150 },
    { "Armored coat",  SKILL_LIGHT_ARMOR, 2, 0,  600 },
    { "Plate harness", SKILL_HEAVY_ARMOR, 4, 1, 1500 },
};

const WeaponDef* weapon_def(Weapon w) {
    return &WEAPONS[(w >= 0 && w < WEAPON_COUNT) ? w : 0];
}

const ArmorDef* armor_def(Armor a) {
    return &ARMORS[(a >= 0 && a < ARMOR_COUNT) ? a : 0];
}

void gear_init(void) {
    world.player.weapons_owned = (1u << WEAPON_FISTS) | (1u << WEAPON_KNIFE);
    world.player.weapon = WEAPON_KNIFE;
    world.player.armors_owned = 1u << ARMOR_NONE;
    world.player.armor = ARMOR_NONE;
}

int gear_owns_weapon(Weapon w) { return (world.player.weapons_owned >> w) & 1u; }
int gear_owns_armor(Armor a)   { return (world.player.armors_owned >> a) & 1u; }
Weapon gear_weapon(void)       { return (Weapon)world.player.weapon; }
Armor  gear_armor(void)        { return (Armor)world.player.armor; }

void gear_equip_weapon(Weapon w) { if (gear_owns_weapon(w)) world.player.weapon = w; }
void gear_equip_armor(Armor a)   { if (gear_owns_armor(a))  world.player.armor = a; }

Weapon gear_next_weapon(void) {
    for (int i = 1; i <= WEAPON_COUNT; i++) {
        Weapon w = (Weapon)((world.player.weapon + i) % WEAPON_COUNT);
        if (gear_owns_weapon(w)) return w;
    }
    return gear_weapon();
}

int gear_buy_weapon(Weapon w) {
    if (gear_owns_weapon(w) || WEAPONS[w].price <= 0) return 0;
    if (!credits_spend(WEAPONS[w].price)) return 0;
    world.player.weapons_owned |= 1u << w;
    world.player.weapon = w;
    return 1;
}

int gear_buy_armor(Armor a) {
    if (gear_owns_armor(a) || ARMORS[a].price <= 0) return 0;
    if (!credits_spend(ARMORS[a].price)) return 0;
    world.player.armors_owned |= 1u << a;
    world.player.armor = a;
    return 1;
}

int gear_move_range(void) {
    int range = 3;
    const ArmorDef* armor = armor_def(gear_armor());
    if (armor->heavy && skill_level(SKILL_HEAVY_ARMOR) < 50) range--;

    // Keeping your distance suits a good shot.
    if (weapon_def(gear_weapon())->shape == ATTACK_SHOT) {
        int f = skill_level(SKILL_FIREARMS);
        if (f >= 85) range += 2;
        else if (f >= 60) range += 1;
    }
    return range < 2 ? 2 : range;
}
