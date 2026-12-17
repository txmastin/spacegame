#include "skills.h"
#include "world.h"

static const char* const NAMES[SKILL_COUNT] = {
    "Long blades", "Blunt weapons", "Hand-to-hand", "Firearms", "Block", "Heavy armor",
    "Elemental", "Healing", "Illusion", "Kinesis",
    "Short blades", "Light armor", "Athletics", "Sneaking", "Lockpicking", "Speechcraft",
};

void skills_init(void) {
    for (int s = 0; s < SKILL_COUNT; s++) {
        world.player.skill[s] = 1;
        world.player.skill_uses[s] = 0;
    }
    world.player.health = stat_health_max();
}

int skill_level(Skill s) {
    if (s < 0 || s >= SKILL_COUNT) return 1;
    return world.player.skill[s];
}

const char* skill_name(Skill s) {
    return (s >= 0 && s < SKILL_COUNT) ? NAMES[s] : "";
}

SkillGroup skill_group(Skill s) {
    if (s <= SKILL_HEAVY_ARMOR) return GROUP_COMBAT;
    if (s <= SKILL_KINESIS)     return GROUP_PSIONICS;
    return GROUP_FINESSE;
}

static int uses_for(int level) {
    int n = 3 + level / 6;
    if (level >= 80) n += 6 * (level - 80 + 1);
    return n;
}

int skill_uses_to_next(Skill s) {
    int level = skill_level(s);
    if (level >= SKILL_MAX) return 0;
    return uses_for(level) - world.player.skill_uses[s];
}

int skill_use(Skill s) {
    if (s < 0 || s >= SKILL_COUNT || world.player.skill[s] >= SKILL_MAX) return 0;

    // A tougher body is a bigger one: health rises with the combat skills,
    // and the extra is yours right away.
    int health_before = stat_health_max();
    if (++world.player.skill_uses[s] < uses_for(world.player.skill[s])) return 0;
    world.player.skill_uses[s] = 0;
    world.player.skill[s]++;
    world.player.health += stat_health_max() - health_before;
    return 1;
}

static int group_stat(SkillGroup g) {
    // The best three in the group.
    int best[3] = { 0, 0, 0 };
    for (int s = 0; s < SKILL_COUNT; s++) {
        if (skill_group((Skill)s) != g) continue;
        int v = world.player.skill[s];
        for (int i = 0; i < 3; i++)
            if (v > best[i]) { for (int j = 2; j > i; j--) best[j] = best[j - 1]; best[i] = v; break; }
    }
    int stat = 20 + (best[0] + best[1] + best[2]) * 60 / 300;
    return stat > STAT_MAX ? STAT_MAX : stat;
}

int stat_health_max(void)  { return group_stat(GROUP_COMBAT); }
int stat_psi_max(void)     { return group_stat(GROUP_PSIONICS); }
int stat_fatigue_max(void) { return group_stat(GROUP_FINESSE); }

const char* skill_group_stat(SkillGroup g) {
    static const char* const STATS[GROUP_COUNT] = { "Health", "Psi", "Fatigue" };
    return (g >= 0 && g < GROUP_COUNT) ? STATS[g] : "";
}
