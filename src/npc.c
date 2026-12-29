#include "field.h"
#include "npc.h"
#include "damage.h"
#include "fleetart.h"
#include "camera.h"
#include "spawn.h"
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

static void spawn_miner(NpcMiner* m, float focus_x, float focus_y, float focus_z) {
    // In from past the edge of what the cockpit shows, any way round.
    float dx, dy, dz, distance = spawn_ship_ring();
    spawn_direction(&dx, &dy, &dz);

    m->x = focus_x + dx * distance;
    m->y = focus_y + dy * distance;
    m->z = focus_z + dz * distance;
    m->vx = m->vy = m->vz = 0.0f;
    m->angle = atan2f(dy, dx);
    m->pitch = 0.0f;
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
    // Some prospectors carry a shield against the rock that flies about.
    m->max_shield = rand() % 3 == 0 ? NPC_MINER_SHIELD : 0;
    m->shield = m->max_shield;
    m->shield_seen = 0;
    m->alive = 1;
    m->target = -1;
    m->retarget_at = 0;
}

int npc_take_damage(NpcMiner* miner, int damage, int kind, Enemy enemies[], int ecount) {
    if (!miner->alive || damage <= 0) return 0;

    miner->shield_hit_at = SDL_GetTicks();
    if (miner->max_shield > 0) miner->shield_seen = 1;
    damage_take(&miner->shield, &miner->health, damage, (DamageKind)kind);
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
        enemies[i].z = miner->z;
        enemies[i].angle = miner->angle;
        enemies[i].pitch = miner->pitch;
        enemies[i].speed = 0.6f + (float)(rand() % 60) / 100.0f;
        enemies[i].jitter_angle = (float)(rand() % 628) / 100.0f;
        enemies[i].last_shot_time = SDL_GetTicks();
        enemies[i].alive = 1;
        enemies[i].type = ENEMY_BASIC;
        enemies[i].max_health = miner->max_health;
        enemies[i].health = miner->health;
        enemies[i].max_shield = miner->max_shield;   // and whatever shield it carries
        enemies[i].shield = miner->shield;
        enemies[i].shield_hit_at = miner->shield_hit_at;
        enemies[i].shield_seen = miner->shield_seen;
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

void npc_drop_loot_at(float x, float y, float z, float vx, float vy, float vz,
                      Fragment fragments[], int fcount, int threat_level, Uint32 now) {
    // Whatever it had already cut, scattered the same way a rock scatters.
    int composition[ORE_COUNT];
    ore_roll_composition(composition, threat_level);

    int units = 14 + rand() % 22;
    fragments_burst(fragments, fcount, x, y, z, vx, vy, vz, composition, units, now);
}

void npc_drop_loot(const NpcMiner* miner, Fragment fragments[], int fcount,
                   int threat_level, Uint32 now) {
    npc_drop_loot_at(miner->x, miner->y, miner->z, miner->vx, miner->vy, miner->vz,
                     fragments, fcount, threat_level, now);
}

// Nearest live rock to (x, y, z), or -1 if there is nothing worth flying to.
static int nearest_rock(const Asteroid asteroids[], int acount, float x, float y, float z) {
    int best = -1;
    float best_dist = 2000.0f;

    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;

        float dist = dist3(asteroids[i].x, asteroids[i].y, asteroids[i].z, x, y, z);
        if (dist < best_dist) { best_dist = dist; best = i; }
    }
    return best;
}

void npc_update(NpcMiner miners[], int count,
                const Asteroid asteroids[], int acount,
                float focus_x, float focus_y, float focus_z, int threat_level, Uint32 now) {
    // They only work the safe space. Out in pirate country there are none, and
    // any still on screen drift off as the player leaves them behind.
    int wanted = (threat_level <= 0) ? NPC_TARGET_MINERS : 0;
    if (wanted > count) wanted = count;

    int alive = 0;
    for (int i = 0; i < count; i++) if (miners[i].alive) alive++;
    for (int i = 0; i < count; i++)
        if (miners[i].alive && miners[i].max_shield > 0)
            damage_regen(&miners[i].shield, miners[i].max_shield, miners[i].shield_hit_at, &miners[i].shield_tick, now);

    for (int i = 0; i < count && alive < wanted; i++) {
        if (miners[i].alive) continue;
        spawn_miner(&miners[i], focus_x, focus_y, focus_z);
        alive++;
    }

    for (int i = 0; i < count; i++) {
        NpcMiner* m = &miners[i];
        if (!m->alive) continue;

        if (field_far(m->x, m->y, m->z, focus_x, focus_y, focus_z, spawn_enemy_despawn())) {
            m->alive = 0;
            continue;
        }

        // Pick a rock, and get bored of it after a while.
        int target_gone = (m->target < 0 || m->target >= acount ||
                           !asteroids[m->target].alive);
        if (target_gone || now >= m->retarget_at) {
            m->target = nearest_rock(asteroids, acount, m->x, m->y, m->z);
            m->retarget_at = now + NPC_RETARGET_MIN_MS +
                             (Uint32)(rand() % (NPC_RETARGET_MAX_MS - NPC_RETARGET_MIN_MS));
        }

        if (m->target < 0) continue;   // nothing to work; hold station

        float tx = asteroids[m->target].x - m->x;
        float ty = asteroids[m->target].y - m->y;
        float tz = asteroids[m->target].z - m->z;
        float dist = sqrtf(tx * tx + ty * ty + tz * tz);
        if (dist > 0.01f) {
            m->angle = atan2f(ty, tx);
            m->pitch = asinf(tz / dist);
        }

        // Close in until in working range, then hold and cut.
        if (dist > NPC_WORK_RANGE + asteroids[m->target].radius) {
            m->x += (tx / dist) * NPC_SPEED;
            m->y += (ty / dist) * NPC_SPEED;
            m->z += (tz / dist) * NPC_SPEED;
        }
    }
}
