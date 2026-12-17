#include "rumor.h"
#include "network.h"
#include "daily.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

void rumor_init(void) {
    memset(world.rumors, 0, sizeof(world.rumors));
}

int rumor_start(RumorKind kind, int node, float weight, int artifact,
                const char* text, const char* deed) {
    // The same thing again, from the same place, is the old news retold:
    // it starts spreading afresh rather than being told twice.
    for (int i = 0; i < RUMOR_MAX; i++) {
        Rumor* old = &world.rumors[i];
        if (!old->live || old->origin != node || strcmp(old->text, text ? text : "") != 0) continue;
        old->day = world.daily.last_day;
        old->fresh |= 1u << node;
        return i;
    }

    // A free slot, else the oldest.
    int slot = -1;
    for (int i = 0; i < RUMOR_MAX; i++)
        if (!world.rumors[i].live) { slot = i; break; }
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < RUMOR_MAX; i++)
            if (world.rumors[i].day < world.rumors[slot].day) slot = i;
    }

    Rumor* r = &world.rumors[slot];
    memset(r, 0, sizeof(*r));
    r->kind = (unsigned char)kind;
    r->live = 1;
    r->origin = (signed char)node;
    r->artifact = (signed char)artifact;
    r->day = world.daily.last_day;
    r->weight = weight;
    r->heard = r->fresh = 1u << node;
    snprintf(r->text, sizeof(r->text), "%s", text ? text : "");
    snprintf(r->deed, sizeof(r->deed), "%s", deed ? deed : "");
    return slot;
}

void rumor_step(int today) {
    (void)today;
    for (int i = 0; i < RUMOR_MAX; i++) {
        Rumor* r = &world.rumors[i];
        if (!r->live || !r->fresh) continue;

        unsigned told = 0;
        for (int node = 0; node < network_node_count(); node++) {
            if (!(r->fresh & (1u << node))) continue;

            int to[NODE_MAX];
            float strength[NODE_MAX];
            int links = network_links(node, to, strength, NODE_MAX);
            for (int k = 0; k < links; k++) {
                unsigned bit = 1u << to[k];
                if ((r->heard | told) & bit) continue;
                float p = strength[k] * r->weight;
                if (p > 0.95f) p = 0.95f;
                if (daily_chance(p)) told |= bit;
            }
        }
        r->heard |= told;
        r->fresh = told;
    }
}

int rumor_count(void) { return RUMOR_MAX; }

const Rumor* rumor_get(int slot) {
    if (slot < 0 || slot >= RUMOR_MAX) return NULL;
    return &world.rumors[slot];
}

int rumor_known(unsigned nodes, int today, int out[], int max) {
    int n = 0;
    for (int i = 0; i < RUMOR_MAX; i++) {
        const Rumor* r = &world.rumors[i];
        if (!r->live || !(r->heard & nodes)) continue;
        if (today - r->day > RUMOR_FORGOTTEN) continue;
        // Insertion, newest first.
        int at = n < max ? n : max - 1;
        if (n >= max && world.rumors[out[at]].day >= r->day) continue;
        while (at > 0 && world.rumors[out[at - 1]].day < r->day) {
            out[at] = out[at - 1];
            at--;
        }
        out[at] = i;
        if (n < max) n++;
    }
    return n;
}

int rumor_reach(const Rumor* r) {
    int n = 0;
    for (unsigned bits = r->heard; bits; bits &= bits - 1) n++;
    return n;
}
