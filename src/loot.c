#include "loot.h"
#include "foe.h"
#include "station_map.h"
#include "credits.h"
#include "food.h"
#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int     live;
    BagItem item;        // kind BAG_EMPTY: credits
    int     credits;
    float   x, y;        // tiles, where it lies
    int     map;         // station_map_current() it is on
    int     fight;       // the fight it fell in (0: you dropped it)
    int     refused;     // you stood on it with no room: said once till you step off
    int     wait;        // you dropped it here: not picked up again till you step off
} Drop;

typedef struct {
    int     live;
    int     foe;         // foe.h index
    int     x, y, map;
    int     fight;
    BagItem items[BODY_ITEMS];
    int     count;
} Body;

/* One floor for everyone: split screen, either of you can take it. */
static Drop drops[LOOT_MAX];
static Body bodies[BODY_MAX];
static int fight_serial = 0;

void loot_fight_begins(void) { fight_serial++; }

int loot_take_back(void) {
    int credits = 0;
    for (int i = 0; i < LOOT_MAX; i++)
        if (drops[i].live && drops[i].fight == fight_serial) {
            credits += drops[i].credits;
            drops[i].live = 0;
        }
    for (int i = 0; i < BODY_MAX; i++) if (bodies[i].live && bodies[i].fight == fight_serial) bodies[i].live = 0;
    return credits;
}

static float frand_signed(void) { return (rand() % 1001) / 500.0f - 1.0f; }

// A free floor slot, else the oldest goes.
static Drop* new_drop(void) {
    static int next = 0;
    int slot = -1;
    for (int i = 0; i < LOOT_MAX && slot < 0; i++) if (!drops[i].live) slot = i;
    if (slot < 0) { slot = next; next = (next + 1) % LOOT_MAX; }
    Drop* d = &drops[slot];
    memset(d, 0, sizeof(*d));
    d->live = 1;
    d->map = station_map_current();
    return d;
}

static int chance(int percent) { return rand() % 100 < percent; }

static void on_body(Body* b, int kind, int type, Grade g) {
    if (b->count >= BODY_ITEMS) return;
    if (kind == BAG_SALVAGE) g = GRADE_STANDARD;
    // The same thing twice: one entry, two of it.
    for (int i = 0; i < b->count; i++)
        if (b->items[i].kind == kind && b->items[i].type == type && b->items[i].grade == g) { b->items[i].count++; return; }
    b->items[b->count++] = (BagItem){ (unsigned char)kind, (unsigned char)type, (unsigned char)g, 1 };
}

void loot_from_foe(int index, int credits) {
    const Foe* foe = foe_get(index);
    if (!foe) return;
    FoeKind kind = (FoeKind)foe->kind;
    const FoeDef* d = foe_def(kind);

    if (credits > 0) {
        // Spilled on the floor round them, in a few piles.
        int piles = credits >= 30 ? 3 : credits >= 8 ? 2 : 1, left = credits;
        for (int p = 0; p < piles; p++) {
            Drop* c = new_drop();
            c->credits = p == piles - 1 ? left : credits / piles;
            left -= c->credits;
            c->x = (float)foe->x + frand_signed() * 0.45f;
            c->y = (float)foe->y + frand_signed() * 0.45f;
            c->fight = fight_serial;
        }
    }
    if (kind == FOE_VERMIN) return;   // nothing worth carrying off a rat

    Body b;
    memset(&b, 0, sizeof(b));
    if (foe_is_robot(kind)) {
        // A machine comes apart: a piece or two of its own tier.
        int n = 1 + rand() % 2;
        for (int i = 0; i < n; i++) on_body(&b, BAG_SALVAGE, salvage_roll(d->tier), GRADE_STANDARD);
    } else {
        // A person: what they fought with, and in, sometimes; a bit of tech, sometimes.
        Weapon w; Grade wg; Armor a; Grade ag;
        foe_gear(index, &w, &wg, &a, &ag);
        int weapon_odds = d->tier >= 4 ? 70 : d->tier >= 3 ? 50 : 40;
        int armor_odds  = d->tier >= 4 ? 50 : d->tier >= 3 ? 35 : 25;
        if (!weapon_def(w)->artifact && weapon_def(w)->price > 0 && chance(weapon_odds)) on_body(&b, BAG_WEAPON, w, wg);
        if (a != ARMOR_NONE && !armor_def(a)->artifact && chance(armor_odds)) on_body(&b, BAG_ARMOR, a, ag);
        if (chance(20 + d->tier * 10)) on_body(&b, BAG_SALVAGE, salvage_roll(d->tier), GRADE_STANDARD);
    }
    if (!b.count) return;
    // A slot: a free one, an old body of this same foe, else the first.
    int slot = -1;
    for (int i = 0; i < BODY_MAX && slot < 0; i++) if (bodies[i].live && bodies[i].foe == index) slot = i;
    for (int i = 0; i < BODY_MAX && slot < 0; i++) if (!bodies[i].live) slot = i;
    if (slot < 0) { memmove(&bodies[0], &bodies[1], sizeof(Body) * (BODY_MAX - 1)); slot = BODY_MAX - 1; }
    b.live = 1;
    b.foe = index;
    b.x = foe->x; b.y = foe->y;
    b.map = station_map_current();
    b.fight = fight_serial;
    bodies[slot] = b;
}

#define PICK_REACH 0.6f   // tiles: standing on it, near enough

static void name_of(const BagItem* it, char* out, int size) {
    if (it->kind == LOOT_FOOD) snprintf(out, (size_t)size, "%s", food_def((Food)it->type)->name);
    else gear_item_name(it->kind, it->type, (Grade)it->grade, out, size);
}

// Into your pack (or your food): 0 if there is no room.
static int take(const BagItem* it) {
    if (it->kind == LOOT_FOOD) {
        unsigned char* have = &world.player.food[it->type];
        if (*have + it->count > FOOD_CARRY_MAX) return 0;
        *have = (unsigned char)(*have + it->count);
        return 1;
    }
    return bag_add(it->kind, it->type, (Grade)it->grade, it->count);
}

int loot_pick_up(float x, float y, char* said, int size) {
    said[0] = '\0';
    int took = 0, map = station_map_current(), coins = 0;
    for (int i = 0; i < LOOT_MAX; i++) {
        Drop* d = &drops[i];
        if (!d->live || d->map != map) continue;
        float dx = d->x - x, dy = d->y - y;
        if (dx * dx + dy * dy > PICK_REACH * PICK_REACH) { d->refused = 0; d->wait = 0; continue; }
        if (d->wait) continue;
        if (d->credits) {
            credits_add(d->credits);
            coins += d->credits;
            d->live = 0;
            took++;
            continue;
        }
        char name[48];
        name_of(&d->item, name, sizeof(name));
        if (take(&d->item)) {
            d->live = 0;
            took++;
            if (d->item.count > 1) snprintf(said, (size_t)size, "Picked up %d x %s.", d->item.count, name);
            else                   snprintf(said, (size_t)size, "Picked up the %s.", name);
        } else if (!d->refused) {
            d->refused = 1;
            snprintf(said, (size_t)size, "No room for the %s.", name);
        }
    }
    if (coins && !said[0]) snprintf(said, (size_t)size, "+%d cr", coins);
    return took;
}

int loot_put_down(int kind, int type, Grade g, int n, float x, float y) {
    if (n < 1) return 0;
    if (kind == LOOT_FOOD) {
        if (type < 0 || type >= FOOD_COUNT || world.player.food[type] < n) return 0;
        world.player.food[type] = (unsigned char)(world.player.food[type] - n);
    } else if (bag_remove(kind, type, g, n) < n) {
        return 0;
    }
    Drop* d = new_drop();
    d->item = (BagItem){ (unsigned char)kind, (unsigned char)type, (unsigned char)g, (unsigned char)n };
    d->x = x + frand_signed() * 0.15f;
    d->y = y + frand_signed() * 0.15f;
    d->wait = 1;
    return 1;
}

int loot_slots(void) { return LOOT_MAX; }

int loot_drop(int i, float* x, float* y, BagItem* item) {
    if (i < 0 || i >= LOOT_MAX || !drops[i].live || drops[i].map != station_map_current()) return 0;
    *x = drops[i].x; *y = drops[i].y;
    if (item) *item = drops[i].item;
    return 1;
}

int loot_drop_credits(int i) { return i >= 0 && i < LOOT_MAX && drops[i].live ? drops[i].credits : 0; }

// A body still worth searching: something on it, and its owner still down.
static int lying(const Body* b) {
    if (!b->live || b->map != station_map_current() || b->count == 0) return 0;
    const Foe* f = foe_get(b->foe);
    return f && !f->alive;
}

int loot_body_at(int x, int y) {
    for (int i = 0; i < BODY_MAX; i++) if (lying(&bodies[i]) && bodies[i].x == x && bodies[i].y == y) return i;
    return -1;
}

int loot_body_of_foe(int foe) {
    for (int i = 0; i < BODY_MAX; i++) if (lying(&bodies[i]) && bodies[i].foe == foe) return i;
    return -1;
}

int loot_body_foe(int body) { return body >= 0 && body < BODY_MAX ? bodies[body].foe : -1; }

int loot_search_body(int body, char* said, int size) {
    said[0] = '\0';
    if (body < 0 || body >= BODY_MAX || !lying(&bodies[body])) return 0;
    Body* b = &bodies[body];
    int took = 0, n = 0, left = 0;
    n = snprintf(said, (size_t)size, "You find");
    for (int i = 0; i < b->count; ) {
        char name[48];
        name_of(&b->items[i], name, sizeof(name));
        if (take(&b->items[i])) {
            if (n < size) n += snprintf(said + n, (size_t)(size - n), "%s %s", took ? "," : "", name);
            if (b->items[i].count > 1 && n < size) n += snprintf(said + n, (size_t)(size - n), " x%d", b->items[i].count);
            took++;
            memmove(&b->items[i], &b->items[i + 1], sizeof(BagItem) * (size_t)(b->count - i - 1));
            b->count--;
        } else {
            left++;
            i++;
        }
    }
    if (!took) snprintf(said, (size_t)size, "No room in your pack for what's on them.");
    else if (n < size) snprintf(said + n, (size_t)(size - n), left ? ". No room for the rest." : ".");
    if (b->count == 0) b->live = 0;
    return took;
}

/* ---- online (online.c): the floor's things, as tables ---- */

void* loot_drop_table(size_t* elem, int* count) { *elem = sizeof(Drop); *count = LOOT_MAX; return drops; }
void* loot_body_table(size_t* elem, int* count) { *elem = sizeof(Body); *count = BODY_MAX; return bodies; }

/* What only matters to whoever stands there (said once, not picked up till
   they step off): kept as this game has it when the host's table comes in. */
void loot_keep_own(const void* was) {
    const Drop* w = was;
    for (int i = 0; i < LOOT_MAX; i++) {
        if (!drops[i].live || !w[i].live || drops[i].map != w[i].map || drops[i].x != w[i].x || drops[i].y != w[i].y) continue;
        drops[i].refused = w[i].refused;
        drops[i].wait = w[i].wait;
    }
}
void loot_clear_own(int i) {
    if (i < 0 || i >= LOOT_MAX) return;
    drops[i].refused = 0;
    drops[i].wait = 0;
}
