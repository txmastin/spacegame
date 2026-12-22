#include "broker.h"
#include "world.h"
#include "credits.h"

#include <math.h>

static const struct { const char* name; float base; float swing; } GOODS[BROKER_GOODS] = {
    { "Helium-3",          220.0f, 0.060f },
    { "Water ice",          40.0f, 0.030f },
    { "Polymer feedstock",  75.0f, 0.040f },
    { "Medical gel",       160.0f, 0.050f },
    { "Coffee",            120.0f, 0.080f },
    { "Synthetic silk",     95.0f, 0.050f },
    { "Rare earths",       310.0f, 0.070f },
    { "Spice rations",      55.0f, 0.090f },
};

static BrokerRecord* B(void) { return &world.broker; }

static float uniform(void) {
    B()->rng = B()->rng * 1664525u + 1013904223u;
    return ((B()->rng >> 8) + 0.5f) / 16777216.0f;
}

// Roughly normal: the sum of a few uniforms.
static float wobble(void) {
    float s = 0.0f;
    for (int i = 0; i < 4; i++) s += uniform();
    return (s - 2.0f) * 1.732f;   // mean 0, spread about 1
}

void broker_init(unsigned seed) {
    B()->rng = seed ^ 0x9e3779b9u;
    for (int g = 0; g < BROKER_GOODS; g++) {
        B()->price[g] = GOODS[g].base * (0.85f + 0.3f * uniform());
        B()->yesterday[g] = B()->price[g];
        B()->held[g] = 0;
        B()->paid[g] = 0;
    }
    B()->day = 0;
}

void broker_daily(int today) {
    if (today <= B()->day) return;
    B()->day = today;
    for (int g = 0; g < BROKER_GOODS; g++) {
        B()->yesterday[g] = B()->price[g];
        // A step in the log of the price, pulled a little back toward usual.
        float pull = -0.06f * logf(B()->price[g] / GOODS[g].base);
        float p = B()->price[g] * expf(pull + GOODS[g].swing * wobble());
        float lo = GOODS[g].base * 0.35f, hi = GOODS[g].base * 2.8f;
        B()->price[g] = p < lo ? lo : p > hi ? hi : p;
    }
}

static int ok(int g) { return g >= 0 && g < BROKER_GOODS; }

const char* broker_name(int good) { return ok(good) ? GOODS[good].name : ""; }
int broker_price(int good)  { return ok(good) ? (int)(B()->price[good] + 0.5f) : 0; }
int broker_change(int good) { return ok(good) ? broker_price(good) - (int)(B()->yesterday[good] + 0.5f) : 0; }
int broker_held(int good)   { return ok(good) ? B()->held[good] : 0; }
int broker_paid(int good)   { return ok(good) ? B()->paid[good] : 0; }
int broker_gain(int good)   { return ok(good) ? B()->held[good] * broker_price(good) - B()->paid[good] : 0; }

int broker_buy(int good) {
    if (!ok(good) || !credits_spend(broker_price(good))) return 0;
    B()->held[good]++;
    B()->paid[good] += broker_price(good);
    return 1;
}

int broker_sell(int good) {
    if (!ok(good) || B()->held[good] <= 0) return 0;
    // What the lot sold cost you: its share of what you paid, on average.
    int share = B()->paid[good] / B()->held[good];
    B()->paid[good] -= share;
    B()->held[good]--;
    int got = broker_price(good);
    credits_add(got);
    return got;
}
