#include "mission.h"
#include "world.h"
#include "credits.h"
#include "cargo.h"
#include "difficulty.h"
#include "reputation.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Which minerals each commercial faction deals in. */
static const int DEVELOPMENT_ORES[ORE_COUNT] = { 1, 1, 1, 0, 0, 0 };
static const int HIGH_TECH_ORES[ORE_COUNT]   = { 0, 0, 0, 1, 1, 1 };

const char* mission_faction_name(MissionFaction faction) {
    switch (faction) {
        case MFACTION_PORT_AUTHORITY: return "Port Authority";
        case MFACTION_DEVELOPMENT:    return "Port Development";
        case MFACTION_HIGH_TECH:      return "Helion Technologies";
        case MFACTION_BLACKMARKET:    return "???";
        default:                      return "Unknown";
    }
}

const char* mission_faction_blurb(MissionFaction faction) {
    switch (faction) {
        case MFACTION_PORT_AUTHORITY:
            return "Bounty work. Keep the lanes clear of pirates.";
        case MFACTION_DEVELOPMENT:
            return "Construction supply. Bulk ore, steady pay.";
        case MFACTION_HIGH_TECH:
            return "Precious metals only. We pay for what is hard to reach.";
        case MFACTION_BLACKMARKET:
        default:
            return "\"Whatchu lookin' at, kid?\"";
    }
}

int mission_faction_is_open(MissionFaction faction) {
    return faction != MFACTION_BLACKMARKET;
}

static void generate_mission(Mission* m, MissionFaction faction) {
    m->faction    = faction;
    m->type       = (faction == MFACTION_PORT_AUTHORITY) ? MISSION_KILL : MISSION_MINE;

    // What they are willing to trust you with depends on your standing.
    int lowest, highest;
    reputation_difficulty_range(faction, &lowest, &highest);
    m->difficulty = lowest + rand() % (highest - lowest + 1);
    m->progress   = 0;
    m->taken      = 0;
    m->complete   = 0;

    switch (m->type) {
        case MISSION_KILL:
            m->target = 2 + m->difficulty * 2;             // 4 .. 12
            m->reward = m->target * 120 + m->difficulty * 100;
            break;
        case MISSION_MINE:
        default: {
            // A harder contract wants ore from deeper space, so pick against
            // the threat level the player will have to reach to find it, from
            // whatever this faction actually deals in.
            int threat = 1 + (m->difficulty - 1) * 2;
            m->ore = ore_random_weighted_in(threat,
                        (faction == MFACTION_HIGH_TECH) ? HIGH_TECH_ORES
                                                        : DEVELOPMENT_ORES);

            // Scale the quota down as the mineral gets rarer, so a platinum
            // contract is a short list of hard rocks rather than an impossible
            // pile. The reward pays a premium over simply selling the ore.
            float scarcity = sqrtf((float)ore_value(m->ore));
            m->target = (int)((m->difficulty * 50) / scarcity);
            if (m->target < 5) m->target = 5;

            m->reward = m->target * ore_value(m->ore) * 3 + m->difficulty * 150;
            break;
        }
    }
}

void missions_init(void) {
    world.missions.active_count = 0;
    memset(world.missions.active, 0, sizeof(world.missions.active));
    mission_board_generate();
}

void mission_board_generate(void) {
    for (int f = 0; f < MFACTION_COUNT; f++) {
        if (!mission_faction_is_open((MissionFaction)f)) continue;
        for (int i = 0; i < MISSION_BOARD_SIZE; i++)
            generate_mission(&world.missions.board[f][i], (MissionFaction)f);
    }
}

Mission* mission_board_get(MissionFaction faction, int index) {
    if (faction < 0 || faction >= MFACTION_COUNT) return NULL;
    if (index < 0 || index >= mission_board_count(faction)) return NULL;
    return &world.missions.board[faction][index];
}

int mission_board_count(MissionFaction faction) {
    if (faction < 0 || faction >= MFACTION_COUNT) return 0;
    return mission_faction_is_open(faction) ? MISSION_BOARD_SIZE : 0;
}

int mission_accept(MissionFaction faction, int index) {
    Mission* m = mission_board_get(faction, index);
    if (!m || m->taken) return 0;
    if (world.missions.active_count >= MAX_ACTIVE_MISSIONS) return 0;

    world.missions.active[world.missions.active_count] = *m;
    world.missions.active[world.missions.active_count].taken = 1;
    world.missions.active_count++;
    m->taken = 1;
    return 1;
}

Mission* mission_active_get(int index) {
    if (index < 0 || index >= world.missions.active_count) return NULL;
    return &world.missions.active[index];
}

int mission_active_count(void) {
    return world.missions.active_count;
}

int mission_turn_in_completed(void) {
    int paid = 0;
    int kept = 0;

    for (int i = 0; i < world.missions.active_count; i++) {
        if (world.missions.active[i].complete) {
            paid += world.missions.active[i].reward;
            reputation_add(world.missions.active[i].faction,
                           reputation_award_for(world.missions.active[i].difficulty));
            continue;
        }
        world.missions.active[kept++] = world.missions.active[i];
    }

    world.missions.active_count = kept;
    credits_add(paid);
    return paid;
}

void mission_abandon_all(void) {
    // Losing the ship means losing the contracts with it -- nothing is paid,
    // including quotas that were already filled.
    world.missions.active_count = 0;
}

// Credits work against matching contracts one at a time, oldest first. Holding
// two contracts for the same thing means filling them in sequence: a single
// pirate or a single unit of ore is never counted twice. Genuine surplus spills
// forward to the next contract rather than being thrown away.
static void report_progress(MissionType type, OreType ore, int amount) {
    if (amount <= 0) return;

    for (int i = 0; i < world.missions.active_count && amount > 0; i++) {
        Mission* m = &world.missions.active[i];
        if (m->complete || m->type != type) continue;
        if (type == MISSION_MINE && m->ore != ore) continue;

        int needed = m->target - m->progress;
        int applied = (amount < needed) ? amount : needed;

        m->progress += applied;
        amount -= applied;

        if (m->progress >= m->target) {
            m->progress = m->target;
            m->complete = 1;  // reward is paid at the station, not here
        }
    }
}

void mission_report_kill(int amount) {
    report_progress(MISSION_KILL, ORE_COUNT, amount);
}

// Drops a finished contract off the active list once it has been paid.
static void retire_mission(int index) {
    for (int i = index; i < world.missions.active_count - 1; i++)
        world.missions.active[i] = world.missions.active[i + 1];
    world.missions.active_count--;
}

int mission_deliverable(int index) {
    Mission* m = mission_active_get(index);
    if (!m || m->type != MISSION_MINE || m->complete) return 0;

    int needed = m->target - m->progress;
    int have = cargo_get(m->ore);
    return (have < needed) ? have : needed;
}

int mission_deliver(int index) {
    Mission* m = mission_active_get(index);
    if (!m) return 0;

    int amount = mission_deliverable(index);
    if (amount <= 0) return 0;

    cargo_take(m->ore, amount);
    m->progress += amount;

    // Finishing at the counter pays on the spot: the goods are already handed
    // over, so there is nothing left to carry home.
    if (m->progress >= m->target) {
        credits_add(m->reward);
        reputation_add(m->faction, reputation_award_for(m->difficulty));
        retire_mission(index);
    }
    return amount;
}

int mission_pending_reward(void) {
    int pending = 0;
    for (int i = 0; i < world.missions.active_count; i++)
        if (world.missions.active[i].complete) pending += world.missions.active[i].reward;
    return pending;
}

void mission_describe(const Mission* m, char* out, size_t out_size) {
    if (!m || !out || out_size == 0) return;

    if (m->type == MISSION_KILL)
        snprintf(out, out_size, "Kill %d pirates", m->target);
    else
        snprintf(out, out_size, "Mine %d %s", m->target, ore_name(m->ore));
}
