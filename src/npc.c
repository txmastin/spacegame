#include "npc.h"
#include "fleetart.h"
#include "camera.h"
#include "bounty.h"
#include "ore.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.1415926535
#endif

#define NPC_SPEED            0.9f    // unhurried: they are working, not racing
#define NPC_WORK_RANGE     130.0f    // how close they settle to a rock
#define NPC_SPAWN_MIN     1000.0f
#define NPC_SPAWN_MAX     1500.0f
#define NPC_DESPAWN       2200.0f
#define NPC_RETARGET_MIN_MS  6000
#define NPC_RETARGET_MAX_MS 14000

void npc_reset(NpcMiner miners[], int count) {
    memset(miners, 0, sizeof(NpcMiner) * (size_t)count);
    for (int i = 0; i < count; i++) miners[i].target = -1;
}

/* A readable, well-lit outline colour so each prospector is distinguishable.
   No blues, greens or reds: those are the police's (fleet_police). */
static SDL_Color random_livery(void) {
    static const SDL_Color LIVERY[] = {
        { 240, 160,  90, 255 },   /* amber   */
        { 235, 140, 200, 255 },   /* magenta */
        { 245, 225, 130, 255 },   /* straw   */
        { 140, 225, 235, 255 },   /* cyan    */
        { 210, 170, 245, 255 },   /* violet  */
    };
    int n = (int)(sizeof(LIVERY) / sizeof(LIVERY[0]));
    return LIVERY[rand() % n];
}

static void spawn_miner(NpcMiner* m, float focus_x, float focus_y) {
    float angle = (float)(rand() % 628) / 100.0f;
    float distance = NPC_SPAWN_MIN +
                     (float)(rand() % 100) / 100.0f * (NPC_SPAWN_MAX - NPC_SPAWN_MIN);

    m->x = focus_x + cosf(angle) * distance;
    m->y = focus_y + sinf(angle) * distance;
    m->vx = m->vy = 0.0f;
    m->angle = angle;
    m->fleet = fleet_pick_line();   // anyone's design
    m->art = fleet_pick_light((FleetArt)m->fleet);
    m->flashy = fleet_pick_flashy(FLASHY_ODDS);
    m->color = random_livery();
    if (!m->flashy) {
        // Worn paint: the livery halfway to a plain light grey, so it reads
        // without shouting. A flashy one keeps it bright.
        m->color.r = (Uint8)((m->color.r * 55 + 225 * 45) / 100);
        m->color.g = (Uint8)((m->color.g * 55 + 225 * 45) / 100);
        m->color.b = (Uint8)((m->color.b * 55 + 225 * 45) / 100);
    }
    m->max_health = NPC_MINER_HEALTH;
    m->health = m->max_health;
    m->alive = 1;
    m->target = -1;
    m->retarget_at = 0;
}

int npc_take_damage(NpcMiner* miner, int damage, Enemy enemies[], int ecount) {
    if (!miner->alive || damage <= 0) return 0;

    miner->health -= damage;
    if (miner->health <= 0) {
        miner->alive = 0;
        bounty_add(BOUNTY_CIVILIAN_KILL);
        return 1;
    }

    // Wounded but alive: it stops mining and fights back, flying the same AI as
    // any other hostile. Find it a slot; if the field is full it simply flees.
    for (int i = 0; i < ecount; i++) {
        if (enemies[i].alive) continue;

        memset(&enemies[i], 0, sizeof(enemies[i]));
        enemies[i].x = miner->x;
        enemies[i].y = miner->y;
        enemies[i].angle = miner->angle;
        enemies[i].speed = 0.6f + (float)(rand() % 60) / 100.0f;
        enemies[i].jitter_angle = (float)(rand() % 628) / 100.0f;
        enemies[i].last_shot_time = SDL_GetTicks();
        enemies[i].alive = 1;
        enemies[i].type = ENEMY_BASIC;
        enemies[i].max_health = miner->max_health;
        enemies[i].health = miner->health;
        enemies[i].faction = FACTION_CIVILIAN;
        enemies[i].color = miner->color;
        enemies[i].fleet = miner->fleet;
        enemies[i].art = miner->art;      // the same ship, now shooting back
        enemies[i].flashy = miner->flashy;
        break;
    }

    miner->alive = 0;
    bounty_add(BOUNTY_ASSAULT);
    return 0;
}

void npc_drop_loot_at(float x, float y, float vx, float vy,
                      Fragment fragments[], int fcount, int threat_level, Uint32 now) {
    // Whatever it had already cut, scattered the same way a rock scatters.
    int composition[ORE_COUNT];
    ore_roll_composition(composition, threat_level);

    int units = 14 + rand() % 22;
    fragments_burst(fragments, fcount, x, y, vx, vy, composition, units, now);
}

void npc_drop_loot(const NpcMiner* miner, Fragment fragments[], int fcount,
                   int threat_level, Uint32 now) {
    npc_drop_loot_at(miner->x, miner->y, miner->vx, miner->vy,
                     fragments, fcount, threat_level, now);
}

// Nearest live rock to (x, y), or -1 if there is nothing worth flying to.
static int nearest_rock(const Asteroid asteroids[], int acount, float x, float y) {
    int best = -1;
    float best_dist = 2000.0f;

    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;

        float dx = asteroids[i].x - x;
        float dy = asteroids[i].y - y;
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist < best_dist) { best_dist = dist; best = i; }
    }
    return best;
}

void npc_update(NpcMiner miners[], int count,
                const Asteroid asteroids[], int acount,
                float focus_x, float focus_y, int threat_level, Uint32 now) {
    // They only work the safe space. Out in pirate country there are none, and
    // any still on screen drift off as the player leaves them behind.
    int wanted = (threat_level <= 0) ? NPC_TARGET_MINERS : 0;
    if (wanted > count) wanted = count;

    int alive = 0;
    for (int i = 0; i < count; i++) if (miners[i].alive) alive++;

    for (int i = 0; i < count && alive < wanted; i++) {
        if (miners[i].alive) continue;
        spawn_miner(&miners[i], focus_x, focus_y);
        alive++;
    }

    for (int i = 0; i < count; i++) {
        NpcMiner* m = &miners[i];
        if (!m->alive) continue;

        float dx = m->x - focus_x;
        float dy = m->y - focus_y;
        if (sqrtf(dx * dx + dy * dy) > NPC_DESPAWN) {
            m->alive = 0;
            continue;
        }

        // Pick a rock, and get bored of it after a while.
        int target_gone = (m->target < 0 || m->target >= acount ||
                           !asteroids[m->target].alive);
        if (target_gone || now >= m->retarget_at) {
            m->target = nearest_rock(asteroids, acount, m->x, m->y);
            m->retarget_at = now + NPC_RETARGET_MIN_MS +
                             (Uint32)(rand() % (NPC_RETARGET_MAX_MS - NPC_RETARGET_MIN_MS));
        }

        if (m->target < 0) continue;   // nothing to work; hold station

        float tx = asteroids[m->target].x - m->x;
        float ty = asteroids[m->target].y - m->y;
        float dist = sqrtf(tx * tx + ty * ty);
        if (dist > 0.01f) m->angle = atan2f(ty, tx);

        // Close in until in working range, then hold and cut.
        if (dist > NPC_WORK_RANGE + asteroids[m->target].radius) {
            m->x += (tx / dist) * NPC_SPEED;
            m->y += (ty / dist) * NPC_SPEED;
        }
    }
}
