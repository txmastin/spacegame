#ifndef SKILLS_H
#define SKILLS_H

/* You get better at what you use. Every skill runs 1..100 and starts at 1.
   Each group raises one base stat: 20 plus 60% of the average of its best
   three skills, up to 80. Going up from a level takes 3 + level/6 successful
   uses, and 6 more for each level past 80. Uses only count against things
   that can still threaten you. No graphics here. */

typedef enum {
    // Combat: raises health.
    SKILL_LONG_BLADE, SKILL_BLUNT, SKILL_HAND_TO_HAND, SKILL_FIREARMS,
    SKILL_BLOCK, SKILL_HEAVY_ARMOR,
    // Psionics: raises psi.
    SKILL_ELEMENTAL, SKILL_HEALING, SKILL_ILLUSION, SKILL_KINESIS,
    // Finesse: raises fatigue.
    SKILL_SHORT_BLADE, SKILL_LIGHT_ARMOR, SKILL_ATHLETICS, SKILL_SNEAKING,
    SKILL_LOCKPICKING, SKILL_SPEECHCRAFT,
    SKILL_COUNT
} Skill;

typedef enum { GROUP_COMBAT, GROUP_PSIONICS, GROUP_FINESSE, GROUP_COUNT } SkillGroup;

#define SKILL_MAX 100
#define STAT_MAX   80

void        skills_init(void);
int         skill_level(Skill s);
const char* skill_name(Skill s);
SkillGroup  skill_group(Skill s);

// Uses still needed for the next level.
int skill_uses_to_next(Skill s);

// One successful use. Returns 1 if that raised the level.
int skill_use(Skill s);

/* Your level: one more for every SKILLS_PER_LEVEL skill levels gained. Every
   skill starts at 1, so it comes straight from the skills and is never
   stored. */
#define SKILLS_PER_LEVEL 10
int character_level(void);
// Skill levels gained since your last character level.
int character_level_progress(void);

/* What just went up, oldest first, for the screen to announce: a skill, or
   SKILL_NEWS_LEVEL for your level. SKILL_NEWS_NONE once there is nothing. */
#define SKILL_NEWS_NONE  (-2)
#define SKILL_NEWS_LEVEL (-1)
int skills_take_news(void);

int stat_health_max(void);
int stat_psi_max(void);
int stat_fatigue_max(void);
const char* skill_group_stat(SkillGroup g);   // "Health", "Psi", "Fatigue"

#endif // SKILLS_H
