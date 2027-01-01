#include "geo.h"
#include "stock.h"
#include "mission.h"
#include "world.h"
#include "credits.h"
#include "cargo.h"
#include "difficulty.h"
#include "reputation.h"
#include "station.h"
#include "people.h"
#include "journal.h"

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
            return "Construction supply. Bulk ore for the port; no pay, but the port remembers who built it.";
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

// A pirate with a name worth putting on a notice.
static void pirate_name(char* out, size_t size) {
    static const char* const EPITHETS[] = {
        "Red", "Mad", "Black", "Cinder", "Old", "Hollow", "Quiet", "Iron", "Lucky",
        "Grim", "Gutter", "Velvet", "Ashen", "Long", "Crooked", "Sly",
    };
    char who[24];
    people_random_name(who, sizeof(who));
    snprintf(out, size, "%s %s", EPITHETS[rand() % (int)(sizeof(EPITHETS) / sizeof(EPITHETS[0]))], who);
}

/* Somewhere inside the threat band the bounty is worth: out from one of the
   ports, checked against whichever port is nearest the spot, since that is
   what sets the threat there. */
static void bounty_lair(Mission* m, int port) {
    float best_x = 0.0f, best_y = 0.0f;
    int best_miss = 1 << 30;
    for (int tries = 0; tries < 40; tries++) {
        float into_band = 0.15f + (rand() % 71) / 100.0f;   // clear of either edge
        float reach = THREAT_SAFE_RADIUS + (m->threat + into_band) * THREAT_DISTANCE_PER_LEVEL;
        float angle = (rand() % 6283) / 1000.0f;
        float x = station_x(port) + cosf(angle) * reach;
        float y = station_y(port) + sinf(angle) * reach;
        int miss = abs(difficulty_level_at(station_range_from(x, y)) - m->threat);
        if (miss < best_miss) { best_miss = miss; best_x = x; best_y = y; }
        if (miss == 0) break;
    }
    m->x = best_x;
    m->y = best_y;
}

static void generate_mission(Mission* m, MissionFaction faction, int port) {
    memset(m, 0, sizeof(*m));
    m->faction    = faction;
    m->type       = (faction == MFACTION_PORT_AUTHORITY) ? MISSION_KILL : MISSION_MINE;
    if (faction == MFACTION_PORT_AUTHORITY && rand() % 100 < BOUNTY_SHARE) m->type = MISSION_BOUNTY;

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
        case MISSION_BOUNTY: {
            static unsigned next_id = 0;
            // The same ladder as the ore contracts: threat 1, 3, 5, 7, 9.
            m->threat = 1 + (m->difficulty - 1) * 2;
            m->target = 1;
            m->reward = 300 + m->threat * 220;
            pirate_name(m->name, sizeof(m->name));
            bounty_lair(m, port);   // out from the port that posted it
            m->id = (++next_id) ^ ((unsigned)rand() << 8);
            if (m->id == 0) m->id = 1;
            // Some have gone to ground, and have to be dug out on foot.
            m->holed_up = rand() % 100 < BOUNTY_HIDEOUT_SHARE;
            if (m->holed_up) m->reward += BOUNTY_HIDEOUT_BONUS;
            break;
        }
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
            // A hold or two of it, not a dozen trips (ship.c's holds run 30 to 280).
            m->target = (int)((m->difficulty * 24) / scarcity);
            if (m->target < 5) m->target = 5;

            m->reward = m->target * ore_value(m->ore) * 3 + m->difficulty * 150;
            // Port Development pays in standing, not credits: building the port.
            if (faction == MFACTION_DEVELOPMENT) m->reward = 0;
            break;
        }
    }
}

void missions_init(void) {
    world.missions.active_count = 0;
    memset(world.missions.active, 0, sizeof(world.missions.active));
    mission_board_generate();
}

// The counter where a faction posts its work. Port Development has no
// counter: its liaison in Kestrel Port's Hub hands out the work in person
// (people_development_contact), so its board is that district's alone.
static StationDest office_of(MissionFaction faction) {
    switch (faction) {
        case MFACTION_DEVELOPMENT:    return DEST_NONE;
        case MFACTION_PORT_AUTHORITY: return DEST_AUTHORITY;
        case MFACTION_HIGH_TECH:      return DEST_HELION;
        case MFACTION_BLACKMARKET:    return DEST_BACKROOM;
        default:                      return DEST_NONE;
    }
}

void mission_board_generate(void) {
    memset(world.missions.board, 0, sizeof(world.missions.board));
    for (int d = 0; d < GEO_DISTRICT_COUNT; d++)
        for (int f = 0; f < MFACTION_COUNT; f++) {
            if (mission_board_count(d, (MissionFaction)f) == 0) continue;
            for (int i = 0; i < mission_board_count(d, (MissionFaction)f); i++)
                generate_mission(&world.missions.board[d][f][i], (MissionFaction)f, geo_district(d)->station);
        }
}

Mission* mission_board_get(int district, MissionFaction faction, int index) {
    if (index < 0 || index >= mission_board_count(district, faction)) return NULL;
    return &world.missions.board[district][faction][index];
}

int mission_board_count(int district, MissionFaction faction) {
    if (district < 0 || district >= GEO_DISTRICT_COUNT) return 0;
    if (faction < 0 || faction >= MFACTION_COUNT || !mission_faction_is_open(faction)) return 0;
    if (faction == MFACTION_DEVELOPMENT) {
        if (district != DEVELOPMENT_DISTRICT) return 0;
    } else if (!geo_district_has(district, office_of(faction))) return 0;
    return stock_board_size(district);
}

int mission_accept(int district, MissionFaction faction, int index) {
    Mission* m = mission_board_get(district, faction, index);
    if (!m || m->taken) return 0;
    if (world.missions.active_count >= MAX_ACTIVE_MISSIONS) return 0;

    world.missions.active[world.missions.active_count] = *m;
    world.missions.active[world.missions.active_count].taken = 1;
    world.missions.active_count++;
    m->taken = 1;

    char what[96];
    mission_describe(m, what, sizeof(what));
    if (m->type == MISSION_BOUNTY)
        journal_add("Took a bounty from the %s: %s, last seen near %s. %d cr when it's done.",
                    mission_faction_name(faction), m->name, station_name(station_nearest(m->x, m->y)),
                    m->reward);
    else if (faction == MFACTION_DEVELOPMENT)
        journal_add("Took a contract from the %s: %s, for their good word.", mission_faction_name(faction), what);
    else
        journal_add("Took a contract from the %s: %s, for %d cr.", mission_faction_name(faction),
                    what, m->reward);
    return 1;
}

Mission* mission_active_get(int index) {
    if (index < 0 || index >= world.missions.active_count) return NULL;
    return &world.missions.active[index];
}

int mission_active_count(void) {
    return world.missions.active_count;
}

static int is_bounty_work(const Mission* m) {
    return m->faction == MFACTION_PORT_AUTHORITY;
}

int mission_bounties_ready(int* reward) {
    int count = 0, pay = 0;
    for (int i = 0; i < world.missions.active_count; i++) {
        const Mission* m = &world.missions.active[i];
        if (!m->complete || !is_bounty_work(m)) continue;
        count++;
        pay += m->reward;
    }
    if (reward) *reward = pay;
    return count;
}

int mission_turn_in_completed(void) {
    int paid = 0;
    int kept = 0;

    for (int i = 0; i < world.missions.active_count; i++) {
        if (world.missions.active[i].complete && is_bounty_work(&world.missions.active[i])) {
            char what[96];
            mission_describe(&world.missions.active[i], what, sizeof(what));
            journal_add("Paid %d cr for the %s contract: %s.", world.missions.active[i].reward,
                        mission_faction_name(world.missions.active[i].faction), what);
            journal_contract_closed(&world.missions.active[i], 0);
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
    for (int i = 0; i < world.missions.active_count; i++) {
        char what[96];
        mission_describe(&world.missions.active[i], what, sizeof(what));
        journal_add("Lost the ship, and the contract with it: %s.", what);
        journal_contract_closed(&world.missions.active[i], 1);
    }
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
            if (type == MISSION_KILL)
                journal_add("That's the last of the %d pirates for the %s. Turn it in at any Port Authority desk.",
                            m->target, mission_faction_name(m->faction));
        }
    }
}

void mission_report_kill(int amount) {
    report_progress(MISSION_KILL, ORE_COUNT, amount);
}

void mission_report_bounty(unsigned id) {
    if (id == 0) return;
    for (int i = 0; i < world.missions.active_count; i++) {
        Mission* m = &world.missions.active[i];
        if (m->type != MISSION_BOUNTY || m->id != id || m->complete) continue;
        m->progress = m->target;
        m->complete = 1;   // paid at the station, like the rest
        journal_add("%s is dead. Turn the bounty in at any Port Authority desk.", m->name);
    }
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
        // Port Development's pay is its good word (contracts taken before it
        // stopped paying credits included).
        int pay = m->faction == MFACTION_DEVELOPMENT ? 0 : m->reward;
        int standing = reputation_award_for(m->difficulty);
        credits_add(pay);
        reputation_add(m->faction, standing);
        if (pay > 0)
            journal_add("Handed over the last of the %s for the %s, and took %d cr.", ore_name(m->ore),
                        mission_faction_name(m->faction), pay);
        else
            journal_add("Handed over the last of the %s for the %s. They won't forget it (+%d standing).",
                        ore_name(m->ore), mission_faction_name(m->faction), standing);
        journal_contract_closed(m, 0);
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
    else if (m->type == MISSION_BOUNTY)
        snprintf(out, out_size, m->holed_up ? "Clear out %s's hideout (threat %d)" : "Hunt %s (threat %d)",
                 m->name, m->threat);
    else
        snprintf(out, out_size, "Mine %d %s", m->target, ore_name(m->ore));
}

/* The contract as a list of things to do, for the journal's tasks page. */
int mission_checklist(const Mission* m, int finished, char lines[][MISSION_STEP_TEXT], int done[], int max) {
    int n = 0;
    if (!m || max < 2) return 0;
    const char* who = mission_faction_name(m->faction);
    int met = finished || m->complete;
    switch (m->type) {
        case MISSION_KILL:
            snprintf(lines[n], MISSION_STEP_TEXT, "Shoot down %d pirates (%d of %d)", m->target,
                     met ? m->target : m->progress, m->target);
            done[n++] = met;
            snprintf(lines[n], MISSION_STEP_TEXT, "Turn it in at any Port Authority desk");
            done[n++] = finished;
            break;
        case MISSION_BOUNTY: {
            const char* near = station_name(station_nearest(m->x, m->y));
            if (m->holed_up)
                snprintf(lines[n], MISSION_STEP_TEXT, "Find %s's hideout in a hollow rock near %s, and clear it out",
                         m->name, near);
            else
                snprintf(lines[n], MISSION_STEP_TEXT, "Hunt down %s, last seen near %s", m->name, near);
            done[n++] = met;
            snprintf(lines[n], MISSION_STEP_TEXT, "Turn the bounty in at any Port Authority desk");
            done[n++] = finished;
            break;
        }
        default:
            snprintf(lines[n], MISSION_STEP_TEXT, "Mine %d %s (%d in the hold)", m->target, ore_name(m->ore),
                     cargo_get(m->ore));
            done[n++] = finished || cargo_get(m->ore) >= m->target - m->progress;
            if (m->faction == MFACTION_DEVELOPMENT)
                snprintf(lines[n], MISSION_STEP_TEXT, "Hand it to the %s liaison in Kestrel Port's Hub (%d of %d delivered)",
                         who, finished ? m->target : m->progress, m->target);
            else
                snprintf(lines[n], MISSION_STEP_TEXT, "Hand it over at a %s office (%d of %d delivered)", who,
                         finished ? m->target : m->progress, m->target);
            done[n++] = finished;
            break;
    }
    return n;
}
