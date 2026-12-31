#include "gear.h"
#include "skills.h"
#include "world.h"
#include "session.h"

static const char* const NAMES[SKILL_COUNT] = {
    "Long blades", "Blunt weapons", "Hand-to-hand", "Firearms", "Block", "Heavy armor",
    "Elemental", "Healing", "Illusion", "Kinesis",
    "Short blades", "Light armor", "Athletics", "Sneaking", "Lockpicking", "Speechcraft",
};

/* What went up, waiting to be shown. Not saved: it is gone in a moment. */
#define NEWS_MAX 16
static int news[NEWS_MAX];
static int news_count = 0;
// Each player's own: what player 2 learned goes up over player 2 (session.h).
SESSION_STATE(skills, SESSION_VAR(news) SESSION_VAR(news_count))

void skills_init(void) {
    for (int s = 0; s < SKILL_COUNT; s++) {
        world.player.skill[s] = 1;
        world.player.skill_uses[s] = 0;
    }
    news_count = 0;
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

/* ---- what went up, waiting to be shown ---- */


static void tell(int what) {
    if (news_count < NEWS_MAX) news[news_count++] = what;
}

int skills_take_news(void) {
    if (news_count == 0) return SKILL_NEWS_NONE;
    int first = news[0];
    for (int i = 1; i < news_count; i++) news[i - 1] = news[i];
    news_count--;
    return first;
}

static int skill_levels_gained(void) {
    int gained = 0;
    for (int s = 0; s < SKILL_COUNT; s++) gained += world.player.skill[s] - 1;
    return gained;
}

int character_level(void) { return 1 + skill_levels_gained() / SKILLS_PER_LEVEL; }
int character_level_progress(void) { return skill_levels_gained() % SKILLS_PER_LEVEL; }

int skill_use(Skill s) {
    if (s < 0 || s >= SKILL_COUNT || world.player.skill[s] >= SKILL_MAX) return 0;

    // A tougher body is a bigger one: health rises with the combat skills,
    // and the extra is yours right away.
    int health_before = stat_health_max();
    if (++world.player.skill_uses[s] < uses_for(world.player.skill[s])) return 0;
    world.player.skill_uses[s] = 0;
    int level_before = character_level();
    world.player.skill[s]++;
    world.player.health += stat_health_max() - health_before;
    tell(s);
    if (character_level() > level_before) tell(SKILL_NEWS_LEVEL);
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

// What you have from your skills, and from the jewelry you wear (gear.h).
// Health starts higher than the others: 30 on a new character.
#define HEALTH_EXTRA 10
int stat_health_max(void)  { return group_stat(GROUP_COMBAT) + HEALTH_EXTRA + gear_bonus_health(); }
int stat_psi_max(void)     { return group_stat(GROUP_PSIONICS) + gear_bonus_psi(); }
int stat_fatigue_max(void) { return group_stat(GROUP_FINESSE)  + gear_bonus_fatigue(); }

const char* skill_group_stat(SkillGroup g) {
    static const char* const STATS[GROUP_COUNT] = { "Health", "Psi", "Fatigue" };
    return (g >= 0 && g < GROUP_COUNT) ? STATS[g] : "";
}
