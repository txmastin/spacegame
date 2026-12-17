#include "bounty.h"
#include "credits.h"
#include "reputation.h"

// Patrols come faster the worse your record, down to a floor so it never
// becomes a solid wall of police.
#define PATROL_BASE_INTERVAL_MS 45000
#define PATROL_MIN_INTERVAL_MS   6000
#define PATROL_BOUNTY_PER_STEP    400
#define PATROL_MAX_ON_STATION       5
#define PATROL_BOUNTY_PER_SHIP   1000

static int bounty = 0;

void bounty_init(void) {
    bounty = 0;
}

int bounty_get(void) {
    return bounty;
}

void bounty_add(int amount) {
    if (amount <= 0) return;

    bounty += amount;

    // The Port Authority keeps the warrant, so it is their good opinion you are
    // spending. Paying the fine later clears the warrant, not the grudge.
    int standing_lost = amount / BOUNTY_REPUTATION_DIVISOR;
    if (standing_lost < 1) standing_lost = 1;
    reputation_lose(MFACTION_PORT_AUTHORITY, standing_lost);
}

int bounty_pay_cost(void) {
    return bounty;
}

int bounty_pay(void) {
    if (bounty <= 0) return 0;
    if (!credits_spend(bounty)) return 0;

    int settled = bounty;
    bounty = 0;
    return settled;
}

Uint32 bounty_police_interval_ms(void) {
    if (bounty <= 0) return 0;   // nothing to answer for

    Uint32 interval = PATROL_BASE_INTERVAL_MS / (1 + bounty / PATROL_BOUNTY_PER_STEP);
    if (interval < PATROL_MIN_INTERVAL_MS) interval = PATROL_MIN_INTERVAL_MS;
    return interval;
}

int bounty_police_cap(void) {
    if (bounty <= 0) return 0;

    int cap = 1 + bounty / PATROL_BOUNTY_PER_SHIP;
    if (cap > PATROL_MAX_ON_STATION) cap = PATROL_MAX_ON_STATION;
    return cap;
}
