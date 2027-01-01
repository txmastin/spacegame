#include "ore.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const char* name;
    int         value;        // credits per unit
    float       hardness;     // multiplier on an asteroid's hits_required
    int         weight;       // relative chance of dominating a rock at threat 1
    int         tier;         // how far up the value ladder, for threat scaling
    int         min_threat;   // simply does not occur in calmer space than this
    SDL_Color   color;
} OreDef;

static const OreDef ORES[ORE_COUNT] = {
    /* name        value hardness weight tier min  colour                    */
    { "Silica",        1,    0.8f,    32,   0,  0, { 170, 168, 150, 255 } },
    { "Iron",          3,    1.0f,    30,   1,  0, { 176, 120,  84, 255 } },
    { "Lead",          6,    1.2f,    20,   2,  0, { 116, 122, 138, 255 } },
    { "Silver",       12,    1.6f,     9,   3,  1, { 222, 230, 240, 255 } },
    { "Gold",         22,    2.1f,     5,   4,  1, { 232, 188,  70, 255 } },
    { "Platinum",     40,    2.9f,     2,   5,  2, { 150, 232, 236, 255 } },
};

// How strongly each step up the value ladder is favoured per level of threat.
#define THREAT_ORE_BIAS 0.13f

// Weight of `ore` dominating a rock in space of the given threat, or 0 where the
// mineral does not occur at all. Each tier is multiplied again by the bias, so
// the effect compounds up the ladder: deep space is not slightly better rock,
// it is a different kind of rock.
static int ore_weight_at(OreType ore, int threat) {
    if (threat < 0) threat = 0;
    if (threat < ORES[ore].min_threat) return 0;

    float bias = 1.0f + (float)threat * THREAT_ORE_BIAS;
    float weight = (float)ORES[ore].weight;
    for (int t = 0; t < ORES[ore].tier; t++) weight *= bias;

    int rounded = (int)(weight + 0.5f);
    return (rounded < 1) ? 1 : rounded;
}

static int total_weight(int threat) {
    int sum = 0;
    for (int i = 0; i < ORE_COUNT; i++) sum += ore_weight_at((OreType)i, threat);
    return sum;
}

const char* ore_name(OreType ore) {
    if (ore < 0 || ore >= ORE_COUNT) return "Unknown";
    return ORES[ore].name;
}

int ore_value(OreType ore) {
    if (ore < 0 || ore >= ORE_COUNT) return 0;
    return ORES[ore].value;
}

SDL_Color ore_color(OreType ore) {
    if (ore < 0 || ore >= ORE_COUNT) {
        SDL_Color fallback = { 255, 255, 255, 255 };
        return fallback;
    }
    return ORES[ore].color;
}

float ore_hardness(OreType ore) {
    if (ore < 0 || ore >= ORE_COUNT) return 1.0f;
    return ORES[ore].hardness;
}

// Picks an ore at random, weighted so the valuable ones stay scarce near home.
// Silica is always available, so the total can never be zero.
static OreType weighted_pick(int threat) {
    int total = total_weight(threat);
    if (total <= 0) return ORE_SILICA;

    int roll = rand() % total;
    for (int i = 0; i < ORE_COUNT; i++) {
        roll -= ore_weight_at((OreType)i, threat);
        if (roll < 0) return (OreType)i;
    }
    return ORE_SILICA;
}

OreType ore_random_weighted(int threat) {
    return weighted_pick(threat);
}

OreType ore_random_weighted_in(int threat, const int allowed[ORE_COUNT]) {
    int total = 0;
    for (int i = 0; i < ORE_COUNT; i++)
        if (allowed[i]) total += ore_weight_at((OreType)i, threat);

    if (total > 0) {
        int roll = rand() % total;
        for (int i = 0; i < ORE_COUNT; i++) {
            if (!allowed[i]) continue;
            roll -= ore_weight_at((OreType)i, threat);
            if (roll < 0) return (OreType)i;
        }
    }

    // Nothing on the list occurs this close in; name the cheapest of them so the
    // contract is still well formed.
    for (int i = 0; i < ORE_COUNT; i++)
        if (allowed[i]) return (OreType)i;
    return ORE_SILICA;
}

OreType ore_dominant(const int composition[ORE_COUNT]) {
    OreType best = ORE_SILICA;
    int best_share = -1;

    for (int i = 0; i < ORE_COUNT; i++) {
        if (composition[i] > best_share) {
            best_share = composition[i];
            best = (OreType)i;
        }
    }
    return best;
}

OreType ore_roll_composition(int out[ORE_COUNT], int threat) {
    memset(out, 0, sizeof(int) * ORE_COUNT);

    OreType dominant = weighted_pick(threat);

    // Strictly over half, so the trace veins can never tie with it however the
    // remainder is divided up. A tie would let the colour disagree with the ore
    // the roll actually picked.
    int share = 52 + rand() % 29;      // 52-80% of the rock
    out[dominant] = share;

    int remaining = 100 - share;
    int veins = 1 + rand() % 3;        // one to three trace minerals

    for (int i = 0; i < veins && remaining > 0; i++) {
        OreType trace = weighted_pick(threat);
        if (trace == dominant) continue;

        // The last vein takes whatever is left so the blend always sums to 100.
        int amount = (i == veins - 1) ? remaining : 1 + rand() % remaining;
        out[trace] += amount;
        remaining -= amount;
    }

    // Anything unassigned falls back to the dominant ore.
    out[dominant] += remaining;

    // Report what the table actually says, so colour and composition can never
    // drift apart even if the rules above change.
    return ore_dominant(out);
}
