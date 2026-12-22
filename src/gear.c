#include "artifact.h"
#include <stdio.h>
#include "gear.h"
#include "food.h"
#include <string.h>
#include "credits.h"
#include "world.h"

static const WeaponDef WEAPONS[WEAPON_COUNT] = {
    { "Fists",        SKILL_HAND_TO_HAND, ATTACK_JAB,   1, 1, 3,    0, 1, NULL },
    { "Knife",        SKILL_SHORT_BLADE,  ATTACK_JAB,   1, 3, 5,   60, 0, NULL },
    { "Lead pipe",    SKILL_BLUNT,        ATTACK_JAB,   1, 4, 7,   90, 0, NULL },
    { "Sabre",        SKILL_LONG_BLADE,   ATTACK_SWEEP, 2, 4, 7,  400, 0, NULL },
    { "Laser pistol", SKILL_FIREARMS,     ATTACK_SHOT, 10, 3, 6,  350, 0, NULL },
    { "Plasma rifle", SKILL_FIREARMS,     ATTACK_SHOT, 10, 6, 10, 1400, 0, NULL },
    { "Claws",        SKILL_HAND_TO_HAND, ATTACK_JAB,   1, 1, 2,    0, 0, NULL },
    // Artifacts: better than anything for sale, each in its own way.
    { "Widow's Carbine",  SKILL_FIREARMS,     ATTACK_SHOT, 10, 7, 11,  0, 0, "the Widow's Carbine" },
    { "Breaching maul",   SKILL_BLUNT,        ATTACK_JAB,   1, 8, 12,  0, 0, "Koss's Breaching Maul" },
    { "Lantern Pistol",   SKILL_FIREARMS,     ATTACK_SHOT, 10, 5, 8,   0, 0, "the Lantern Pistol" },
    { "Helion rifle",     SKILL_FIREARMS,     ATTACK_SHOT, 12, 9, 14,  0, 0, "a Helion prototype rifle" },
    { "Saint of Knives",  SKILL_SHORT_BLADE,  ATTACK_JAB,   1, 6, 9,   0, 0, "the Saint of Knives" },
    { "Quiet Needle",     SKILL_FIREARMS,     ATTACK_SHOT, 10, 4, 7,   0, 1, "the Quiet Needle" },
    { "Earth sabre",      SKILL_LONG_BLADE,   ATTACK_SWEEP, 2, 6, 10,  0, 0, "a dueling sabre from Earth" },
    { "Red Signal",       SKILL_FIREARMS,     ATTACK_SHOT,  8, 4, 9,   0, 0, "the Red Signal flare gun" },
    // Robots' own, never sold and never dropped.
    { "Scrub brushes",    SKILL_HAND_TO_HAND, ATTACK_JAB,   1, 1, 3,   0, 0, NULL },
    { "Arc zapper",       SKILL_FIREARMS,     ATTACK_SHOT,  6, 2, 5,   0, 0, NULL },
    { "Servo arms",       SKILL_BLUNT,        ATTACK_JAB,   1, 2, 5,   0, 0, NULL },
    { "Hydraulic clamp",  SKILL_BLUNT,        ATTACK_JAB,   1, 7, 12,  0, 0, NULL },
    { "Autogun",          SKILL_FIREARMS,     ATTACK_SHOT,  9, 3, 7,   0, 0, NULL },
};

static const ArmorDef ARMORS[ARMOR_COUNT] = {
    { "No armor",      SKILL_LIGHT_ARMOR, 0, 0,    0, NULL },
    { "Padded vest",   SKILL_LIGHT_ARMOR, 1, 0,  150, NULL },
    { "Armored coat",  SKILL_LIGHT_ARMOR, 2, 0,  600, NULL },
    { "Plate harness", SKILL_HEAVY_ARMOR, 4, 1, 1500, NULL },
    { "Guild coat",     SKILL_LIGHT_ARMOR, 3, 0, 0, "a Guild captain's coat" },
    { "Glass Carapace", SKILL_HEAVY_ARMOR, 6, 1, 0, "the Glass Carapace" },
    { "Diver's helmet", SKILL_LIGHT_ARMOR, 2, 0, 0, "a vacuum diver's helmet" },
    { "Penitent's Mail", SKILL_HEAVY_ARMOR, 5, 1, 0, "the Penitent's Mail" },
    { "Riot shield",    SKILL_BLOCK,       3, 0, 0, "a riot shield of the first Authority" },
};

static const JewelDef JEWELS[JEWEL_COUNT] = {
    //  name               hp psi fat move prot price
    { "Copper ring",        3, 0, 0, 0, 0,  150, NULL },
    { "Quartz pendant",     0, 3, 0, 0, 0,  150, NULL },
    { "Runner's wristband", 0, 0, 3, 0, 0,  150, NULL },
    { "Silver anklet",      0, 0, 0, 1, 0,  700, NULL },
    { "Iron torc",          0, 0, 0, 0, 1,  600, NULL },
    { "Governor's signet",  6, 6, 6, 0, 0,  0, "the Governor's signet" },
    { "Nine of Cups",       0, 2, 4, 1, 0,  0, "Nine of Cups' deck" },
    { "Pilot's wings",      0, 0, 5, 1, 0,  0, "a necklace of pilot's wings" },
    { "Meridian pearl",     0,10, 0, 0, 0,  0, "the Meridian pearl" },
    { "Platinum ring",      8, 0, 0, 0, 1,  0, "a ring of platinum ore" },
    { "Bellweather locket", 5, 3, 0, 0, 0,  0, "the Bellweather locket" },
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
    world.player.jewels_owned = 0;
    for (int s = 0; s < JEWEL_SLOTS; s++) world.player.jewel[s] = JEWEL_COUNT;
    // Nothing learned yet; something to eat in your pockets.
    world.player.abilities_known = 0;
    memset(world.player.food, 0, sizeof(world.player.food));
    world.player.food[FOOD_RATION_BAR] = 2;
    world.player.food[FOOD_COFFEE] = 1;
}

// An artifact piece is yours exactly while you carry the artifact.
static int carrying(const char* artifact) {
    int a = artifact_find(artifact);
    return a >= 0 && artifact_state(a)->holder.kind == HOLD_PLAYER;
}

int gear_owns_weapon(Weapon w) {
    if (w < 0 || w >= WEAPON_COUNT) return 0;
    if (WEAPONS[w].artifact) return carrying(WEAPONS[w].artifact);
    return (world.player.weapons_owned >> w) & 1u;
}
int gear_owns_armor(Armor a) {
    if (a < 0 || a >= ARMOR_COUNT) return 0;
    if (ARMORS[a].artifact) return carrying(ARMORS[a].artifact);
    return (world.player.armors_owned >> a) & 1u;
}
// What you have in hand: whatever you were holding, unless it has gone (sold).
Weapon gear_weapon(void) {
    if (!gear_owns_weapon((Weapon)world.player.weapon)) gear_check();   // it has gone: pick up another
    return (Weapon)world.player.weapon;
}
Armor gear_armor(void) {
    return gear_owns_armor((Armor)world.player.armor) ? (Armor)world.player.armor : ARMOR_NONE;
}

/* ---- jewelry ---- */

const JewelDef* jewel_def(Jewel j) { return &JEWELS[(j >= 0 && j < JEWEL_COUNT) ? j : 0]; }

int gear_owns_jewel(Jewel j) {
    if (j < 0 || j >= JEWEL_COUNT) return 0;
    if (JEWELS[j].artifact) return carrying(JEWELS[j].artifact);
    return (world.player.jewels_owned >> j) & 1u;
}

Jewel gear_jewel(int slot) {
    if (slot < 0 || slot >= JEWEL_SLOTS) return JEWEL_COUNT;
    Jewel j = (Jewel)world.player.jewel[slot];
    return gear_owns_jewel(j) ? j : JEWEL_COUNT;
}

int gear_wearing_jewel(Jewel j) {
    for (int s = 0; s < JEWEL_SLOTS; s++) if (gear_jewel(s) == j) return 1;
    return 0;
}

Jewel gear_toggle_jewel(Jewel j) {
    if (!gear_owns_jewel(j)) return JEWEL_COUNT;
    for (int s = 0; s < JEWEL_SLOTS; s++)
        if (gear_jewel(s) == j) { world.player.jewel[s] = JEWEL_COUNT; gear_check(); return JEWEL_COUNT; }
    for (int s = 0; s < JEWEL_SLOTS; s++)
        if (gear_jewel(s) == JEWEL_COUNT) { world.player.jewel[s] = (signed char)j; return JEWEL_COUNT; }
    // Both full: the first comes off, the second moves up, this goes on last.
    Jewel off = gear_jewel(0);
    for (int s = 0; s + 1 < JEWEL_SLOTS; s++) world.player.jewel[s] = world.player.jewel[s + 1];
    world.player.jewel[JEWEL_SLOTS - 1] = (signed char)j;
    gear_check();
    return off;
}

void gear_wear_jewel(Jewel j, int slot) {
    if (slot < 0 || slot >= JEWEL_SLOTS || !gear_owns_jewel(j)) return;
    // Worn in the other slot already: it moves here.
    for (int s = 0; s < JEWEL_SLOTS; s++) if (gear_jewel(s) == j) world.player.jewel[s] = JEWEL_COUNT;
    world.player.jewel[slot] = (signed char)j;
    gear_check();
}

void gear_take_off_jewel(int slot) {
    if (slot < 0 || slot >= JEWEL_SLOTS) return;
    world.player.jewel[slot] = JEWEL_COUNT;
    gear_check();
}

int gear_buy_jewel(Jewel j) {
    if (j < 0 || j >= JEWEL_COUNT || gear_owns_jewel(j) || JEWELS[j].price <= 0) return 0;
    if (!credits_spend(JEWELS[j].price)) return 0;
    world.player.jewels_owned |= 1u << j;
    for (int s = 0; s < JEWEL_SLOTS; s++)
        if (gear_jewel(s) == JEWEL_COUNT) { world.player.jewel[s] = (signed char)j; break; }
    return 1;
}

#define WORN_SUM(field) \
    int total = 0; \
    for (int s = 0; s < JEWEL_SLOTS; s++) { Jewel j = gear_jewel(s); if (j != JEWEL_COUNT) total += JEWELS[j].field; } \
    return total

int gear_bonus_health(void)  { WORN_SUM(health); }
int gear_bonus_psi(void)     { WORN_SUM(psi); }
int gear_bonus_fatigue(void) { WORN_SUM(fatigue); }
static int bonus_move(void)  { WORN_SUM(move); }
static int bonus_protection(void) { WORN_SUM(protection); }

int gear_protection(void) { return armor_def(gear_armor())->protection + bonus_protection(); }

void gear_check(void) {
    if (!gear_owns_weapon((Weapon)world.player.weapon)) {
        // Back to the best of what is left, by the hardest it can hit.
        int best = WEAPON_FISTS;
        for (int w = 0; w < WEAPON_COUNT; w++)
            if (w != WEAPON_CLAWS && gear_owns_weapon((Weapon)w) && WEAPONS[w].damage_max > WEAPONS[best].damage_max)
                best = w;
        world.player.weapon = best;
    }
    if (!gear_owns_armor((Armor)world.player.armor))    world.player.armor = ARMOR_NONE;
    for (int s = 0; s < JEWEL_SLOTS; s++)
        if (!gear_owns_jewel((Jewel)world.player.jewel[s])) world.player.jewel[s] = JEWEL_COUNT;
    if (world.player.health > stat_health_max()) world.player.health = stat_health_max();
}

void gear_jewel_describe(Jewel j, char* out, int size) {
    const JewelDef* d = jewel_def(j);
    int n = 0;
    out[0] = '\0';
    if (d->health)     n += snprintf(out + n, (size_t)(size - n), "%s+%d health", n ? " " : "", d->health);
    if (d->psi)        n += snprintf(out + n, (size_t)(size - n), "%s+%d psi", n ? " " : "", d->psi);
    if (d->fatigue)    n += snprintf(out + n, (size_t)(size - n), "%s+%d fatigue", n ? " " : "", d->fatigue);
    if (d->move)       n += snprintf(out + n, (size_t)(size - n), "%s+%d move", n ? " " : "", d->move);
    if (d->protection) n += snprintf(out + n, (size_t)(size - n), "%s+%d protection", n ? " " : "", d->protection);
}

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
    if (w < 0 || w >= WEAPON_COUNT || gear_owns_weapon(w) || WEAPONS[w].price <= 0) return 0;
    if (!credits_spend(WEAPONS[w].price)) return 0;
    world.player.weapons_owned |= 1u << w;
    world.player.weapon = w;
    return 1;
}

int gear_buy_armor(Armor a) {
    if (a < 0 || a >= ARMOR_COUNT || gear_owns_armor(a) || ARMORS[a].price <= 0) return 0;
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
    range += bonus_move();
    return range < 2 ? 2 : range;
}
