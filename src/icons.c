#include "icons.h"
#include "psionics.h"
#include "technique.h"
#include "gear.h"
#include "artifact.h"
#include "mission.h"
#include "geo.h"

static const Icon WEAPON_ICONS[] = {
    [WEAPON_FISTS]           = ICON_FIST,
    [WEAPON_KNIFE]           = ICON_KNIFE,
    [WEAPON_PIPE]            = ICON_WRENCH,
    [WEAPON_SABRE]           = ICON_SWORD,
    [WEAPON_LASER_PISTOL]    = ICON_PISTOL,
    [WEAPON_PLASMA_RIFLE]    = ICON_RIFLE,
    [WEAPON_CLAWS]           = ICON_CLAW,
    [WEAPON_WIDOWS_CARBINE]  = ICON_SMG,
    [WEAPON_BREACHING_MAUL]  = ICON_HAMMER,
    [WEAPON_LANTERN_PISTOL]  = ICON_PISTOL2,
    [WEAPON_HELION_RIFLE]    = ICON_RIFLE,
    [WEAPON_SAINT_OF_KNIVES] = ICON_DAGGER,
    [WEAPON_QUIET_NEEDLE]    = ICON_PISTOL2,
    [WEAPON_DUELING_SABRE]   = ICON_SWORD2,
    [WEAPON_FLARE_GUN]       = ICON_TORCH,
    [WEAPON_BRUSHES]         = ICON_GEARS,
    [WEAPON_ZAPPER]          = ICON_LIGHTNING,
    [WEAPON_SERVO_ARMS]      = ICON_WRENCH,
    [WEAPON_HYDRAULIC_CLAMP] = ICON_HAMMER,
    [WEAPON_AUTOGUN]         = ICON_SMG,
    [WEAPON_COMBAT_KNIFE]    = ICON_KNIFE,
    [WEAPON_VIBRO_KNIFE]     = ICON_DAGGER,
    [WEAPON_WRENCH]          = ICON_WRENCH,
    [WEAPON_STUN_BATON]      = ICON_LIGHTNING,
    [WEAPON_SHOCK_MAUL]      = ICON_HAMMER,
    [WEAPON_MACHETE]         = ICON_SWORD2,
    [WEAPON_MONO_EDGE]       = ICON_SWORD,
    [WEAPON_SLUG_PISTOL]     = ICON_PISTOL2,
    [WEAPON_ION_PISTOL]      = ICON_PISTOL,
    [WEAPON_SMG]             = ICON_SMG,
    [WEAPON_SCATTERGUN]      = ICON_RIFLE,
    [WEAPON_RAIL_CARBINE]    = ICON_RIFLE,
};
typedef char weapon_icons_complete[sizeof(WEAPON_ICONS) / sizeof(WEAPON_ICONS[0]) == WEAPON_COUNT ? 1 : -1];

static const Icon ARMOR_ICONS[] = {
    [ARMOR_NONE]           = ICON_ARMOR_LIGHT,
    [ARMOR_VEST]           = ICON_VEST,
    [ARMOR_COAT]           = ICON_ARMOR_LIGHT,
    [ARMOR_PLATE]          = ICON_ARMOR_HEAVY,
    [ARMOR_GUILD_COAT]     = ICON_ARMOR_LIGHT,
    [ARMOR_GLASS_CARAPACE] = ICON_ARMOR_HEAVY,
    [ARMOR_DIVERS_HELMET]  = ICON_HELMET,
    [ARMOR_PENITENTS_MAIL] = ICON_ARMOR_HEAVY,
    [ARMOR_RIOT_SHIELD]    = ICON_SHIELD,
    [ARMOR_FLAK_JACKET]    = ICON_VEST,
    [ARMOR_BALLISTIC_WEAVE] = ICON_ARMOR_LIGHT,
    [ARMOR_HARDSUIT]       = ICON_ARMOR_HEAVY,
    [ARMOR_EXO_FRAME]      = ICON_ARMOR_HEAVY,
};
typedef char armor_icons_complete[sizeof(ARMOR_ICONS) / sizeof(ARMOR_ICONS[0]) == ARMOR_COUNT ? 1 : -1];

static const Icon JEWEL_ICONS[] = {
    [JEWEL_COPPER_RING]     = ICON_RING,
    [JEWEL_QUARTZ_PENDANT]  = ICON_NECKLACE,
    [JEWEL_WRISTBAND]       = ICON_BELT,
    [JEWEL_SILVER_ANKLET]   = ICON_RING,
    [JEWEL_IRON_TORC]       = ICON_TORC,
    [JEWEL_GOVERNORS_SIGNET] = ICON_RING,
    [JEWEL_NINE_OF_CUPS]    = ICON_STAR,
    [JEWEL_PILOTS_WINGS]    = ICON_FEATHER,
    [JEWEL_MERIDIAN_PEARL]  = ICON_NECKLACE,
    [JEWEL_PLATINUM_RING]   = ICON_RING,
    [JEWEL_BELLWEATHER_LOCKET] = ICON_NECKLACE,
};
typedef char jewel_icons_complete[sizeof(JEWEL_ICONS) / sizeof(JEWEL_ICONS[0]) == JEWEL_COUNT ? 1 : -1];

Icon icon_for_weapon(int w) { return (w >= 0 && w < WEAPON_COUNT) ? WEAPON_ICONS[w] : ICON_NONE; }
Icon icon_for_armor(int a)  { return (a >= 0 && a < ARMOR_COUNT)  ? ARMOR_ICONS[a]  : ICON_NONE; }
Icon icon_for_jewel(int j)  { return (j >= 0 && j < JEWEL_COUNT)  ? JEWEL_ICONS[j]  : ICON_NONE; }

Icon icon_for_artifact(int a) {
    switch (artifact_def(a)->kind) {
        case ART_WEAPON:    return ICON_SWORDS;
        case ART_ARMOR:     return ICON_ARMOR_LIGHT;
        case ART_RELIC:     return ICON_CHEST;
        case ART_TOOL:      return ICON_TOOLS;
        case ART_JEWEL:     return ICON_RING;
        case ART_RECORD:    return ICON_PAPER;
        case ART_SHIP_PART: return ICON_GEARS;
    }
    return ICON_CHEST;
}

Icon icon_for_mission(int type) {
    switch (type) {
        case MISSION_MINE:   return ICON_PICKAXE;
        case MISSION_KILL:   return ICON_CROSSHAIR;
        case MISSION_BOUNTY: return ICON_SKULL;
    }
    return ICON_NOTEPAD;
}

Icon icon_for_dest(int dest) {
    switch (dest) {
        case DEST_MISSIONS:  return ICON_NOTEPAD;
        case DEST_SHIPYARD:  return ICON_TOOLS;
        case DEST_OUTFITTER: return ICON_GEARS;
        case DEST_TRADER:    return ICON_RESOURCES;
        case DEST_LOUNGE:    return ICON_POTION;
        case DEST_HANGAR:    return ICON_ROCKET;
        case DEST_TRAM:      return ICON_MOVE;
        case DEST_POST:      return ICON_BAG;
        case DEST_ASCENSION: return ICON_DISH;
        case DEST_BROKER:    return ICON_DISH;
        case DEST_ARMORY:    return ICON_SWORDS;
        case DEST_AUTHORITY: return ICON_POLICE;
        case DEST_HELION:    return ICON_LIGHTNING;
        case DEST_BACKROOM:  return ICON_SKULL;
        case DEST_ORDER:     return ICON_MAGIC;
        default:             return ICON_CREDITS;   // for sale
    }
}

static const Icon ABILITY_ICONS[] = {
    ICON_SPELL_SPARK, ICON_SPELL_FIREBOLT, ICON_SPELL_MEND, ICON_SPELL_FEAR, ICON_SPELL_PUSH,
    // Slice 2: no painted icons of their own yet; the nearest of the first five, or a plain one.
    ICON_SPELL_SPARK,      // frost lance
    ICON_LIGHTNING,        // chain lightning
    ICON_SPELL_FIREBOLT,   // fire nova
    ICON_HEART,            // regenerate
    ICON_SHIELD,           // ward
    ICON_STAR,             // cleanse
    ICON_SPELL_MEND,       // restore
    ICON_FEATHER,          // pacify
    ICON_SKULL,            // enrage
    ICON_SPELL_FEAR,       // daze
    ICON_MOVE,             // blink
    ICON_SPELL_PUSH,       // tidal wave
    ICON_SHIELD,           // water prison
    ICON_FEATHER,          // vine snare
    ICON_POTION,           // poison cloud
    ICON_STAR,             // smite
    ICON_SKULL,            // soul drain
    ICON_MOVE,             // shadow step
    ICON_SPELL_PUSH,       // gale
    ICON_SPELL_SPARK,      // frost nova
    ICON_LIGHTNING,        // thunderclap
    ICON_MAGIC,            // gravity well
};
typedef char ability_icons_complete[sizeof(ABILITY_ICONS) / sizeof(ABILITY_ICONS[0]) == ABILITY_COUNT ? 1 : -1];

Icon icon_for_ability(int ability) {
    return ability >= 0 && ability < ABILITY_COUNT ? ABILITY_ICONS[ability] : ICON_MAGIC;
}

static const Icon TECHNIQUE_ICONS[] = {
    ICON_HAMMER, ICON_SWORDS, ICON_DAGGER, ICON_CROSSHAIR, ICON_SMG, ICON_FIST,
    ICON_KNIFE, ICON_DAGGER,      // flurry, open a vein
    ICON_SWORD, ICON_SWORD2,      // lunge, cross cut
    ICON_HAMMER, ICON_WRENCH,     // ground pound, skull crack
    ICON_FIST, ICON_BOOT,         // uppercut, palm strike
    ICON_PISTOL, ICON_RIFLE,      // double tap, suppressing fire
};
typedef char technique_icons_complete[sizeof(TECHNIQUE_ICONS) / sizeof(TECHNIQUE_ICONS[0]) == TECH_COUNT ? 1 : -1];

Icon icon_for_technique(int tech) {
    return tech >= 0 && tech < TECH_COUNT ? TECHNIQUE_ICONS[tech] : ICON_STAR;
}

int icon_is_painted(Icon icon) {
    return icon >= ICON_SPELL_SPARK && icon <= ICON_SPELL_PUSH;
}
