#include "artifact.h"
#include <stdio.h>
#include "gear.h"
#include "skills.h"
#include <stdlib.h>
#include "food.h"
#include <string.h>
#include "credits.h"
#include "world.h"

static const WeaponDef WEAPONS[WEAPON_COUNT] = {
    //                                                 rng dmg    price KO artifact   kg
    { "Fists",        SKILL_HAND_TO_HAND, ATTACK_JAB,   1, 1, 3,    0, 1, NULL, 0.0f },
    { "Knife",        SKILL_SHORT_BLADE,  ATTACK_JAB,   1, 3, 5,   60, 0, NULL, 0.5f },
    { "Lead pipe",    SKILL_BLUNT,        ATTACK_JAB,   1, 4, 7,   90, 0, NULL, 2.5f },
    { "Sabre",        SKILL_LONG_BLADE,   ATTACK_SWEEP, 2, 4, 7,  400, 0, NULL, 2.0f },
    { "Laser pistol", SKILL_FIREARMS,     ATTACK_SHOT, 10, 3, 6,  350, 0, NULL, 1.2f },
    { "Plasma rifle", SKILL_FIREARMS,     ATTACK_SHOT, 10, 6, 10, 1400, 0, NULL, 5.0f },
    { "Claws",        SKILL_HAND_TO_HAND, ATTACK_JAB,   1, 1, 2,    0, 0, NULL, 0.0f },
    // Artifacts: better than anything for sale, each in its own way.
    { "Widow's Carbine",  SKILL_FIREARMS,     ATTACK_SHOT, 10, 7, 11,  0, 0, "the Widow's Carbine", 3.5f },
    { "Breaching maul",   SKILL_BLUNT,        ATTACK_JAB,   1, 8, 12,  0, 0, "Koss's Breaching Maul", 7.0f },
    { "Lantern Pistol",   SKILL_FIREARMS,     ATTACK_SHOT, 10, 5, 8,   0, 0, "the Lantern Pistol", 1.3f },
    { "Helion rifle",     SKILL_FIREARMS,     ATTACK_SHOT, 12, 9, 14,  0, 0, "a Helion prototype rifle", 4.5f },
    { "Saint of Knives",  SKILL_SHORT_BLADE,  ATTACK_JAB,   1, 6, 9,   0, 0, "the Saint of Knives", 0.6f },
    { "Quiet Needle",     SKILL_FIREARMS,     ATTACK_SHOT, 10, 4, 7,   0, 1, "the Quiet Needle", 1.0f },
    { "Earth sabre",      SKILL_LONG_BLADE,   ATTACK_SWEEP, 2, 6, 10,  0, 0, "a dueling sabre from Earth", 1.8f },
    { "Red Signal",       SKILL_FIREARMS,     ATTACK_SHOT,  8, 4, 9,   0, 0, "the Red Signal flare gun", 1.5f },
    // Robots' own, never sold and never dropped.
    { "Scrub brushes",    SKILL_HAND_TO_HAND, ATTACK_JAB,   1, 1, 3,   0, 0, NULL, 0.0f },
    { "Arc zapper",       SKILL_FIREARMS,     ATTACK_SHOT,  6, 2, 5,   0, 0, NULL, 0.0f },
    { "Servo arms",       SKILL_BLUNT,        ATTACK_JAB,   1, 2, 5,   0, 0, NULL, 0.0f },
    { "Hydraulic clamp",  SKILL_BLUNT,        ATTACK_JAB,   1, 7, 12,  0, 0, NULL, 0.0f },
    { "Autogun",          SKILL_FIREARMS,     ATTACK_SHOT,  9, 3, 7,   0, 0, NULL, 0.0f },
    // The wider armory.
    { "Combat knife",     SKILL_SHORT_BLADE,  ATTACK_JAB,   1, 4, 6,  180, 0, NULL, 0.7f },
    { "Vibro-knife",      SKILL_SHORT_BLADE,  ATTACK_JAB,   1, 5, 9,  900, 0, NULL, 0.8f },
    { "Wrench",           SKILL_BLUNT,        ATTACK_JAB,   1, 3, 6,   40, 0, NULL, 2.0f },
    { "Stun baton",       SKILL_BLUNT,        ATTACK_JAB,   1, 3, 6,  450, 1, NULL, 1.5f },
    { "Shock maul",       SKILL_BLUNT,        ATTACK_JAB,   1, 7, 11, 1600, 0, NULL, 6.0f },
    { "Machete",          SKILL_LONG_BLADE,   ATTACK_SWEEP, 2, 3, 6,  160, 0, NULL, 1.5f },
    { "Mono-edge blade",  SKILL_LONG_BLADE,   ATTACK_SWEEP, 2, 7, 11, 2200, 0, NULL, 1.8f },
    { "Slug pistol",      SKILL_FIREARMS,     ATTACK_SHOT,  9, 3, 7,  250, 0, NULL, 1.4f },
    { "Ion pistol",       SKILL_FIREARMS,     ATTACK_SHOT,  8, 2, 5,  600, 1, NULL, 1.3f },
    { "SMG",              SKILL_FIREARMS,     ATTACK_SHOT,  8, 4, 8,  900, 0, NULL, 3.0f },
    { "Scattergun",       SKILL_FIREARMS,     ATTACK_SHOT,  4, 7, 12, 1100, 0, NULL, 4.0f },
    { "Rail carbine",     SKILL_FIREARMS,     ATTACK_SHOT, 14, 7, 12, 2600, 0, NULL, 4.5f },
};

static const ArmorDef ARMORS[ARMOR_COUNT] = {
    //                                     prot heavy price artifact   kg
    { "No armor",      SKILL_LIGHT_ARMOR, 0, 0,    0, NULL, 0.0f },
    { "Padded vest",   SKILL_LIGHT_ARMOR, 1, 0,  150, NULL, 4.0f },
    { "Armored coat",  SKILL_LIGHT_ARMOR, 2, 0,  600, NULL, 8.0f },
    { "Plate harness", SKILL_HEAVY_ARMOR, 4, 1, 1500, NULL, 18.0f },
    { "Guild coat",     SKILL_LIGHT_ARMOR, 3, 0, 0, "a Guild captain's coat", 6.0f },
    { "Glass Carapace", SKILL_HEAVY_ARMOR, 6, 1, 0, "the Glass Carapace", 14.0f },
    { "Diver's helmet", SKILL_LIGHT_ARMOR, 2, 0, 0, "a vacuum diver's helmet", 3.0f },
    { "Penitent's Mail", SKILL_HEAVY_ARMOR, 5, 1, 0, "the Penitent's Mail", 20.0f },
    { "Riot shield",    SKILL_BLOCK,       3, 0, 0, "a riot shield of the first Authority", 6.0f },
    { "Flak jacket",     SKILL_LIGHT_ARMOR, 2, 0,  450, NULL, 7.0f },
    { "Ballistic weave", SKILL_LIGHT_ARMOR, 3, 0, 1200, NULL, 5.0f },
    { "Hardsuit",        SKILL_HEAVY_ARMOR, 5, 1, 2800, NULL, 22.0f },
    { "Exo-frame",       SKILL_HEAVY_ARMOR, 6, 1, 4500, NULL, 30.0f },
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

float weapon_pace(Weapon w) {
    switch (w) {
        case WEAPON_FISTS: case WEAPON_CLAWS:           return 0.80f;
        case WEAPON_KNIFE: case WEAPON_COMBAT_KNIFE:
        case WEAPON_VIBRO_KNIFE: case WEAPON_SAINT_OF_KNIVES: return 0.80f;
        case WEAPON_SMG:                                return 0.75f;
        case WEAPON_SABRE: case WEAPON_DUELING_SABRE:
        case WEAPON_MONO_EDGE: case WEAPON_MACHETE:     return 1.10f;
        case WEAPON_PIPE:                               return 1.10f;
        case WEAPON_SHOCK_MAUL:                         return 1.30f;
        case WEAPON_BREACHING_MAUL:                     return 1.30f;
        case WEAPON_PLASMA_RIFLE: case WEAPON_WIDOWS_CARBINE:
        case WEAPON_HELION_RIFLE:                       return 1.10f;
        case WEAPON_SCATTERGUN:                         return 1.20f;
        case WEAPON_RAIL_CARBINE:                       return 1.25f;
        default:                                        return 1.00f;
    }
}
const char* weapon_pace_name(Weapon w) {
    float p = weapon_pace(w);
    return p < 0.9f ? "quick" : p > 1.15f ? "slow" : "steady";
}
float armor_cut(int protection) {
    float cut = protection * 0.08f;
    return cut < 0.0f ? 0.0f : cut > 0.60f ? 0.60f : cut;
}

const ArmorDef* armor_def(Armor a) {
    return &ARMORS[(a >= 0 && a < ARMOR_COUNT) ? a : 0];
}

/* ---- grades ---- */

static const char* const GRADE_NAMES[GRADE_COUNT] = { "Scrap", "Standard", "Fine", "Military", "Prototype" };
static const float GRADE_POWER[GRADE_COUNT] = { 0.70f, 1.00f, 1.25f, 1.50f, 1.85f };
static const float GRADE_VALUE[GRADE_COUNT] = { 0.40f, 1.00f, 1.80f, 3.20f, 5.50f };

static Grade clamp_grade(int g) { return (Grade)(g < 0 ? 0 : g >= GRADE_COUNT ? GRADE_COUNT - 1 : g); }
const char* grade_name(Grade g) { return GRADE_NAMES[clamp_grade(g)]; }
float grade_power(Grade g)      { return GRADE_POWER[clamp_grade(g)]; }
float grade_value(Grade g)      { return GRADE_VALUE[clamp_grade(g)]; }

void gear_item_name(int kind, int type, Grade g, char* out, int size) {
    const char* base = kind == BAG_WEAPON ? weapon_def((Weapon)type)->name
                     : kind == BAG_ARMOR  ? armor_def((Armor)type)->name
                     : kind == BAG_KIT    ? "Camp kit"
                     : salvage_def((Salvage)type)->name;
    if (kind == BAG_SALVAGE || kind == BAG_KIT || g == GRADE_STANDARD) { snprintf(out, (size_t)size, "%s", base); return; }
    // "Fine shotgun": the grade leads, the piece follows in lower case.
    char lower[48];
    snprintf(lower, sizeof(lower), "%s", base);
    if (lower[0] >= 'A' && lower[0] <= 'Z' && !(lower[1] >= 'A' && lower[1] <= 'Z')) lower[0] = (char)(lower[0] - 'A' + 'a');
    snprintf(out, (size_t)size, "%s %s", grade_name(g), lower);
}

void gear_damage(Weapon w, Grade g, int* lo, int* hi) {
    const WeaponDef* d = weapon_def(w);
    float k = d->artifact ? 1.0f : grade_power(g);
    *lo = (int)(d->damage_min * k + 0.5f);
    *hi = (int)(d->damage_max * k + 0.5f);
    if (*lo < 1) *lo = 1;
    if (*hi < *lo) *hi = *lo;
}

int gear_armor_protection(Armor a, Grade g) {
    const ArmorDef* d = armor_def(a);
    if (d->artifact || d->protection == 0) return d->protection;
    int p = (int)(d->protection * grade_power(g) + 0.5f);
    return p < 1 ? 1 : p;
}

int gear_price(int kind, int type, Grade g) {
    int base = kind == BAG_WEAPON ? weapon_def((Weapon)type)->price
             : kind == BAG_ARMOR  ? armor_def((Armor)type)->price
             : kind == BAG_KIT    ? CAMP_KIT_PRICE
             : salvage_def((Salvage)type)->value;
    if (kind == BAG_SALVAGE || kind == BAG_KIT) return base;
    return (int)(base * grade_value(g) + 0.5f);
}

/* ---- salvage ---- */

static const SalvageDef SALVAGE[SALVAGE_COUNT] = {
    //  name                    kg   cr  tier
    { "Frayed wiring",          0.5f,   8, 1, "A tangle of cable, some of it still good. The copper is worth something." },
    { "Cracked circuit board",  0.3f,  15, 1, "Half the traces are gone. A recycler takes it for the gold." },
    { "Spent power cell",       1.0f,  12, 1, "Flat and swollen, but a cell shop will recharge or strip it." },
    { "Bent servo",             2.0f,  18, 1, "A joint motor knocked out of true. Fixable, by someone." },
    { "Circuit board",          0.3f,  35, 2, "Clean and whole: a controller board from something mechanical." },
    { "Power cell",             1.0f,  40, 2, "Still holds a charge. Every machine on the station wants one." },
    { "Servo motor",            2.0f,  55, 2, "A working actuator, the kind loaders and butlers are full of." },
    { "Optic lens",             0.2f,  45, 2, "Ground glass from a camera or a scope, unscratched." },
    { "Sensor core",            0.8f, 110, 3, "The sealed heart of a scanner. Navigators and the Port Authority both pay for these." },
    { "Data shard",             0.1f,  90, 3, "Encrypted storage. Somebody wants what is on it, or wants it wiped." },
    { "Gyro stabilizer",        1.5f, 140, 3, "Keeps a drone or a gun level. Precision work, hard to make." },
    { "Fusion capacitor",       2.0f, 260, 4, "Military surplus, or off a pirate's sidearm. Handle it gently." },
    { "Nav processor",          0.5f, 300, 4, "A ship's course computer, pulled whole. Worth a lot to a shipwright." },
    { "Lattice chip",           0.1f, 600, 5, "A quantum lattice in a sliver of crystal. Few on the station could make one." },
    { "Reactor coil",           3.0f, 750, 5, "A prototype containment coil. Nobody admits to having lost it." },
};

const SalvageDef* salvage_def(Salvage s) { return &SALVAGE[(s >= 0 && s < SALVAGE_COUNT) ? s : 0]; }

Salvage salvage_roll(int tier) {
    // Usually its own tier; sometimes one below, now and then one above.
    int r = rand() % 10;
    int t = tier + (r < 2 ? -1 : r == 9 ? 1 : 0);
    if (t < 1) t = 1;
    if (t > 5) t = 5;
    Salvage pick[SALVAGE_COUNT];
    int n = 0;
    for (int i = 0; i < SALVAGE_COUNT; i++) if (SALVAGE[i].tier == t) pick[n++] = (Salvage)i;
    return n ? pick[rand() % n] : SALVAGE_FRAYED_WIRING;
}

/* ---- the bag ---- */

int bag_count(void) {
    int n = 0;
    for (int i = 0; i < BAG_MAX; i++) if (world.player.bag[i].kind != BAG_EMPTY) n = i + 1;
    return n;
}

const BagItem* bag_item(int i) {
    if (i < 0 || i >= BAG_MAX || world.player.bag[i].kind == BAG_EMPTY) return NULL;
    return &world.player.bag[i];
}

int bag_find(int kind, int type, Grade g) {
    if (kind == BAG_SALVAGE || kind == BAG_KIT) g = GRADE_STANDARD;
    for (int i = 0; i < BAG_MAX; i++) {
        const BagItem* it = &world.player.bag[i];
        if (it->kind == kind && it->type == type && it->grade == g && it->count > 0) return i;
    }
    return -1;
}

int bag_add(int kind, int type, Grade g, int n) {
    if (n <= 0 || kind == BAG_EMPTY) return 0;
    if (kind == BAG_SALVAGE || kind == BAG_KIT) g = GRADE_STANDARD;
    int i = bag_find(kind, type, g);
    if (i < 0) {
        for (i = 0; i < BAG_MAX && world.player.bag[i].kind != BAG_EMPTY; i++) {}
        if (i >= BAG_MAX) return 0;
        world.player.bag[i] = (BagItem){ (unsigned char)kind, (unsigned char)type, (unsigned char)g, 0 };
    }
    int c = world.player.bag[i].count + n;
    world.player.bag[i].count = (unsigned char)(c > 255 ? 255 : c);
    return 1;
}

int bag_remove(int kind, int type, Grade g, int n) {
    int i = bag_find(kind, type, g);
    if (i < 0 || n <= 0) return 0;
    BagItem* it = &world.player.bag[i];
    int took = n < it->count ? n : it->count;
    it->count = (unsigned char)(it->count - took);
    if (it->count == 0) {
        // Close the gap, so the bag keeps its order.
        for (int k = i; k + 1 < BAG_MAX; k++) world.player.bag[k] = world.player.bag[k + 1];
        memset(&world.player.bag[BAG_MAX - 1], 0, sizeof(BagItem));
        gear_check();   // it may have been the one in hand
    }
    return took;
}

float bag_item_weight(const BagItem* it) {
    if (!it) return 0.0f;
    switch (it->kind) {
        case BAG_WEAPON:  return weapon_def((Weapon)it->type)->weight;
        case BAG_ARMOR:   return armor_def((Armor)it->type)->weight;
        case BAG_SALVAGE: return salvage_def((Salvage)it->type)->weight;
        case BAG_KIT:     return CAMP_KIT_WEIGHT;
    }
    return 0.0f;
}

int bag_item_value(const BagItem* it) { return gear_sell_value(it); }

int gear_sell_value(const BagItem* it) {
    if (!it) return 0;
    // Salvage is priced at what it fetches; gear at a share of what it costs new.
    if (it->kind == BAG_SALVAGE) return salvage_def((Salvage)it->type)->value;
    int v = (int)(gear_price(it->kind, it->type, (Grade)it->grade) * GEAR_SELL_SHARE + 0.5f);
    return v < 1 ? 1 : v;
}

int gear_sell(int i) {
    const BagItem* it = bag_item(i);
    if (!it) return 0;
    int value = gear_sell_value(it);
    BagItem copy = *it;
    // The one in hand or worn is only sold if it is not the last of its kind.
    if (copy.count == 1 &&
        ((copy.kind == BAG_WEAPON && world.player.weapon == copy.type && world.player.weapon_grade == copy.grade) ||
         (copy.kind == BAG_ARMOR && world.player.armor == copy.type && world.player.armor_grade == copy.grade)))
        return 0;
    if (!bag_remove(copy.kind, copy.type, (Grade)copy.grade, 1)) return 0;
    credits_add(value);
    return 1;
}

/* ---- weight ---- */

float gear_load(void) {
    float kg = 0.0f;
    for (int i = 0; i < BAG_MAX; i++) {
        const BagItem* it = bag_item(i);
        if (it) kg += bag_item_weight(it) * it->count;
    }
    // Artifact pieces count while carried; food a little each.
    for (int w = 0; w < WEAPON_COUNT; w++)
        if (WEAPONS[w].artifact && gear_owns_weapon((Weapon)w)) kg += WEAPONS[w].weight;
    for (int a = 0; a < ARMOR_COUNT; a++)
        if (ARMORS[a].artifact && gear_owns_armor((Armor)a)) kg += ARMORS[a].weight;
    for (int f = 0; f < FOOD_COUNT; f++) kg += 0.3f * food_carried((Food)f);
    return kg;
}

float gear_capacity(void) { return 75.0f + skill_level(SKILL_ATHLETICS) * 0.5f; }

int gear_overloaded(void) {
    float load = gear_load(), cap = gear_capacity();
    return load > cap * 1.5f ? 2 : load > cap ? 1 : 0;
}

/* ---- what you have ---- */

void gear_init(void) {
    memset(world.player.bag, 0, sizeof(world.player.bag));
    world.player.gear_version = 2;   // techs_known its own (gear_after_load)
    bag_add(BAG_WEAPON, WEAPON_KNIFE, GRADE_STANDARD, 1);
    world.player.weapons_owned = (1u << WEAPON_FISTS) | (1u << WEAPON_KNIFE);   // read by older checks only
    world.player.weapon = WEAPON_KNIFE;
    world.player.weapon_grade = GRADE_STANDARD;
    world.player.techs_known = 0;
    world.player.armor = ARMOR_NONE;
    world.player.armor_grade = GRADE_STANDARD;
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

// Any grade of it in the bag.
static int in_bag(int kind, int type) {
    for (int i = 0; i < BAG_MAX; i++) {
        const BagItem* it = &world.player.bag[i];
        if (it->kind == kind && it->type == type && it->count > 0) return 1;
    }
    return 0;
}

int gear_owns_weapon(Weapon w) {
    if (w < 0 || w >= WEAPON_COUNT) return 0;
    if (w == WEAPON_FISTS) return 1;
    if (WEAPONS[w].artifact) return carrying(WEAPONS[w].artifact);
    return in_bag(BAG_WEAPON, w);
}
int gear_owns_armor(Armor a) {
    if (a < 0 || a >= ARMOR_COUNT) return 0;
    if (a == ARMOR_NONE) return 1;
    if (ARMORS[a].artifact) return carrying(ARMORS[a].artifact);
    return in_bag(BAG_ARMOR, a);
}

// The one in hand, at its grade, still there?
static int holding_weapon(void) {
    Weapon w = (Weapon)world.player.weapon;
    if (w == WEAPON_FISTS || (w >= 0 && w < WEAPON_COUNT && WEAPONS[w].artifact)) return gear_owns_weapon(w);
    return bag_find(BAG_WEAPON, w, clamp_grade(world.player.weapon_grade)) >= 0;
}
static int wearing_armor(void) {
    Armor a = (Armor)world.player.armor;
    if (a == ARMOR_NONE || (a >= 0 && a < ARMOR_COUNT && ARMORS[a].artifact)) return gear_owns_armor(a);
    return bag_find(BAG_ARMOR, a, clamp_grade(world.player.armor_grade)) >= 0;
}

Grade gear_weapon_grade(void) {
    Weapon w = gear_weapon();
    if (w == WEAPON_FISTS || WEAPONS[w].artifact) return GRADE_STANDARD;
    return clamp_grade(world.player.weapon_grade);
}
Grade gear_armor_grade(void) {
    Armor a = gear_armor();
    if (a == ARMOR_NONE || ARMORS[a].artifact) return GRADE_STANDARD;
    return clamp_grade(world.player.armor_grade);
}

// The best grade of it in the bag, or Standard.
static Grade best_grade(int kind, int type) {
    for (int g = GRADE_COUNT - 1; g >= 0; g--) if (bag_find(kind, type, (Grade)g) >= 0) return (Grade)g;
    return GRADE_STANDARD;
}
// What you have in hand: whatever you were holding, unless it has gone (sold).
Weapon gear_weapon(void) {
    if (!holding_weapon()) gear_check();   // it has gone: pick up another
    return (Weapon)world.player.weapon;
}
Armor gear_armor(void) {
    return wearing_armor() ? (Armor)world.player.armor : ARMOR_NONE;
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

int gear_protection(void) { return gear_armor_protection(gear_armor(), gear_armor_grade()) + bonus_protection(); }

void gear_check(void) {
    if (!holding_weapon()) {
        // Back to the best of what is left, by the hardest it can hit.
        int best = WEAPON_FISTS, best_hi = 0, lo, hi;
        Grade best_g = GRADE_STANDARD;
        gear_damage(WEAPON_FISTS, GRADE_STANDARD, &lo, &best_hi);
        for (int w = 0; w < WEAPON_COUNT; w++) {
            if (w == WEAPON_CLAWS || !gear_owns_weapon((Weapon)w)) continue;
            Grade g = WEAPONS[w].artifact ? GRADE_STANDARD : best_grade(BAG_WEAPON, w);
            gear_damage((Weapon)w, g, &lo, &hi);
            if (hi > best_hi) { best = w; best_hi = hi; best_g = g; }
        }
        world.player.weapon = best;
        world.player.weapon_grade = (unsigned char)best_g;
    }
    if (!wearing_armor()) { world.player.armor = ARMOR_NONE; world.player.armor_grade = GRADE_STANDARD; }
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

void gear_equip_weapon(Weapon w) {
    if (!gear_owns_weapon(w)) return;
    world.player.weapon = w;
    world.player.weapon_grade = (unsigned char)(WEAPONS[w].artifact || w == WEAPON_FISTS ? GRADE_STANDARD
                                                                                      : best_grade(BAG_WEAPON, w));
}
void gear_equip_armor(Armor a) {
    if (!gear_owns_armor(a)) return;
    world.player.armor = a;
    world.player.armor_grade = (unsigned char)(ARMORS[a].artifact || a == ARMOR_NONE ? GRADE_STANDARD
                                                                                   : best_grade(BAG_ARMOR, a));
}
void gear_equip_weapon_graded(Weapon w, Grade g) {
    if (WEAPONS[w].artifact || w == WEAPON_FISTS) { gear_equip_weapon(w); return; }
    if (bag_find(BAG_WEAPON, w, g) < 0) return;
    world.player.weapon = w;
    world.player.weapon_grade = (unsigned char)g;
}
void gear_equip_armor_graded(Armor a, Grade g) {
    if (ARMORS[a].artifact || a == ARMOR_NONE) { gear_equip_armor(a); return; }
    if (bag_find(BAG_ARMOR, a, g) < 0) return;
    world.player.armor = a;
    world.player.armor_grade = (unsigned char)g;
}

Weapon gear_next_weapon(void) {
    for (int i = 1; i <= WEAPON_COUNT; i++) {
        Weapon w = (Weapon)((world.player.weapon + i) % WEAPON_COUNT);
        if (gear_owns_weapon(w)) return w;
    }
    return gear_weapon();
}

int gear_buy_weapon(Weapon w) {
    if (w < 0 || w >= WEAPON_COUNT || WEAPONS[w].price <= 0) return 0;
    if (!credits_spend(WEAPONS[w].price)) return 0;
    if (!bag_add(BAG_WEAPON, w, GRADE_STANDARD, 1)) { credits_add(WEAPONS[w].price); return 0; }
    gear_equip_weapon_graded(w, GRADE_STANDARD);
    return 1;
}

int gear_buy_armor(Armor a) {
    if (a < 0 || a >= ARMOR_COUNT || ARMORS[a].price <= 0) return 0;
    if (!credits_spend(ARMORS[a].price)) return 0;
    if (!bag_add(BAG_ARMOR, a, GRADE_STANDARD, 1)) { credits_add(ARMORS[a].price); return 0; }
    gear_equip_armor_graded(a, GRADE_STANDARD);
    return 1;
}

static void gear_bag_after_load(void);

void gear_after_load(int old_version) {
    if (!(old_version >= 36 && world.player.gear_version)) {
        gear_bag_after_load();
        world.player.techs_known = 0;   // was armor owned, read just now
    }
    /* gear_version 1 kept special attacks in the top byte of abilities_known;
       from 2 they have a word of their own, and spells all of that one. */
    if (world.player.gear_version < 2) {
        world.player.techs_known = world.player.abilities_known >> 24;
        world.player.abilities_known &= 0xFFFFFFu;
        world.player.gear_version = 2;
    }
}

static void gear_bag_after_load(void) {
    // Before the bag: everything owned comes over as Standard.
    memset(world.player.bag, 0, sizeof(world.player.bag));
    for (int w = 0; w < WEAPON_COUNT && w < 32; w++)
        if (w != WEAPON_FISTS && !WEAPONS[w].artifact && ((world.player.weapons_owned >> w) & 1u))
            bag_add(BAG_WEAPON, w, GRADE_STANDARD, 1);
    for (int a = 1; a < ARMOR_COUNT && a < 32; a++)
        if (!ARMORS[a].artifact && ((world.player.techs_known >> a) & 1u))   // armor owned, then
            bag_add(BAG_ARMOR, a, GRADE_STANDARD, 1);
    world.player.weapon_grade = world.player.armor_grade = GRADE_STANDARD;
    world.player.gear_version = 1;
}

int gear_move_range(void) {
    int range = 3;
    // Carrying too much: slower, and far too much, barely moving at all.
    int over = gear_overloaded();
    if (over == 2) return 1;
    if (over == 1) range--;
    const ArmorDef* armor = armor_def(gear_armor());
    if (armor->heavy && skill_level(SKILL_HEAVY_ARMOR) < 50) range--;

    // Keeping your distance suits a good shot.
    if (weapon_def(gear_weapon())->shape == ATTACK_SHOT) {
        int f = skill_level(SKILL_FIREARMS);
        if (f >= 85) range += 2;
        else if (f >= 60) range += 1;
    }
    range += bonus_move();
    return range < (over ? 1 : 2) ? (over ? 1 : 2) : range;
}
