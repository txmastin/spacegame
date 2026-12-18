#ifndef ICONS_H
#define ICONS_H

/* The little pictures beside things in the UI. Just names here: skin.c owns
   the art (assets/ui/icons, white, so any of them can be tinted). Rows that
   carry one say ICON_NONE when they have nothing to show. */

typedef enum {
    ICON_NONE,
    // Readouts
    ICON_HEART, ICON_SHIELD, ICON_AMMO, ICON_SKULL, ICON_CREDITS, ICON_STAR,
    ICON_LIGHTNING, ICON_POLICE, ICON_ROCKET, ICON_BOOT, ICON_MAGIC, ICON_INFO,
    // Menus
    ICON_RESUME, ICON_EXIT, ICON_SETTINGS, ICON_CHECK, ICON_MOVE, ICON_RELOAD,
    ICON_BAG, ICON_NOTEPAD, ICON_HELMET, ICON_DISH, ICON_CROSSHAIR, ICON_MEDAL,
    // Weapons
    ICON_FIST, ICON_CLAW, ICON_KNIFE, ICON_DAGGER, ICON_HAMMER, ICON_WRENCH,
    ICON_SWORD, ICON_SWORD2, ICON_SWORDS, ICON_PISTOL, ICON_PISTOL2, ICON_RIFLE,
    ICON_SMG, ICON_TORCH,
    // Armor and jewelry
    ICON_VEST, ICON_ARMOR_LIGHT, ICON_ARMOR_HEAVY, ICON_RING, ICON_NECKLACE,
    ICON_BELT, ICON_TORC, ICON_FEATHER,
    // Things carried, ship parts, work
    ICON_CHEST, ICON_PAPER, ICON_RESOURCES, ICON_PICKAXE, ICON_POTION,
    ICON_AMMO_BOX, ICON_GEARS, ICON_GEAR_BOX, ICON_TOOLS, ICON_REPAIR,
    // Psionic abilities: painted in colour, so a tint only dims them.
    ICON_SPELL_SPARK, ICON_SPELL_FIREBOLT, ICON_SPELL_MEND, ICON_SPELL_FEAR, ICON_SPELL_PUSH,
    ICON_COUNT
} Icon;

// The icon for a piece of gear or a kind of artifact (gear.h, artifact.h).
Icon icon_for_weapon(int weapon);
Icon icon_for_armor(int armor);
Icon icon_for_jewel(int jewel);
Icon icon_for_artifact(int artifact);
Icon icon_for_mission(int type);        // MissionType
Icon icon_for_dest(int dest);           // StationDest; DEST_NONE is a home for sale
Icon icon_for_ability(int ability);   // Ability (psionics.h)
Icon icon_for_technique(int tech);    // Technique (technique.h)
int  icon_is_painted(Icon icon);      // full colour: tinting would spoil it

#endif // ICONS_H
