#include "reputation.h"
#include "world.h"

#include <string.h>

/* Standing needed to reach each rank. */
static const int RANK_THRESHOLD[REPUTATION_MAX_RANK + 1] = {
    0, 120, 350, 800, 1600, 3000
};

static const char* RANK_NAME[REPUTATION_MAX_RANK + 1] = {
    "Stranger", "Registered", "Associate", "Trusted", "Preferred", "Partner"
};

void reputation_init(void) {
    memset(world.player.reputation, 0, sizeof(world.player.reputation));
}

static int valid(MissionFaction faction) {
    return faction >= 0 && faction < MFACTION_COUNT;
}

int reputation_get(MissionFaction faction) {
    return valid(faction) ? world.player.reputation[faction] : 0;
}

void reputation_add(MissionFaction faction, int amount) {
    if (!valid(faction) || amount <= 0) return;
    world.player.reputation[faction] += amount;
}

void reputation_lose(MissionFaction faction, int amount) {
    if (!valid(faction) || amount <= 0) return;

    world.player.reputation[faction] -= amount;
    if (world.player.reputation[faction] < 0) world.player.reputation[faction] = 0;
}

int reputation_rank(MissionFaction faction) {
    int points = reputation_get(faction);

    int rank = 0;
    for (int r = REPUTATION_MAX_RANK; r >= 0; r--) {
        if (points >= RANK_THRESHOLD[r]) { rank = r; break; }
    }
    return rank;
}

const char* reputation_rank_name(MissionFaction faction) {
    return RANK_NAME[reputation_rank(faction)];
}

int reputation_to_next_rank(MissionFaction faction) {
    int rank = reputation_rank(faction);
    if (rank >= REPUTATION_MAX_RANK) return 0;
    return RANK_THRESHOLD[rank + 1] - reputation_get(faction);
}

void reputation_difficulty_range(MissionFaction faction, int* lowest, int* highest) {
    int rank = reputation_rank(faction);

    // Both ends of the band climb, so a trusted pilot stops being offered the
    // errands and starts being offered the work worth doing.
    int high = 2 + rank;
    if (high > 5) high = 5;

    int low = 1 + rank / 2;
    if (low > high) low = high;

    if (lowest)  *lowest = low;
    if (highest) *highest = high;
}

int reputation_award_for(int difficulty) {
    if (difficulty < 1) difficulty = 1;
    return difficulty * 20;
}
