#include "scrap.h"
#include "decor.h"
#include "gear.h"
#include "psionics.h"
#include "station_map.h"
#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Which passages have stocked containers: so many, at a tier from how rough
   the passage is (the foes in it). */
static const struct { int station, passage, count, tier_lo, tier_hi; } PLACES[] = {
    { 0, 0, 8, 1, 1 },   // The Hub - Foundry Row: vermin and sweepers
    { 0, 1, 8, 1, 2 },   // Foundry Row - Far Reach: thugs, drones
    { 1, 0, 8, 1, 2 },   // Exchange - Old Spire
    { 1, 1, 8, 2, 2 },   // Old Spire - Lantern Deck: thugs, butlers
    { 2, 0, 9, 3, 4 },   // Gate Ward - Drift End: pirates
};
#define PLACE_COUNT ((int)(sizeof(PLACES) / sizeof(PLACES[0])))

#define SCRAP_SPACING 6   // tiles between stocked ones, at the least

// What counts as a container, by the start of its prop's name.
static const struct { const char* prefix; const char* noun; } KINDS[] = {
    { "crate_", "crate" }, { "ration_crate", "crate" }, { "barrel_", "barrel" },
    { "toolbox", "toolbox" }, { "cable_spool", "cable spool" },
};
#define KIND_COUNT ((int)(sizeof(KINDS) / sizeof(KINDS[0])))

static unsigned rng;
static int roll(int n) {
    rng = rng * 1103515245u + 12345u;
    return n > 0 ? (int)((rng >> 8) % (unsigned)n) : 0;
}

// The container kind of the prop anchored at (x, y) of the current map, or -1.
static int container_at(int x, int y) {
    int ax, ay, id = station_map_decor_at(x, y, DECOR_PROP, &ax, &ay);
    if (id < 0 || ax != x || ay != y) return -1;
    if (id == 0) return 0;   // a plain crate
    const PropDef* p = decor_prop(id);
    if (!p) return -1;
    for (int k = 0; k < KIND_COUNT; k++)
        if (strncmp(p->name, KINDS[k].prefix, strlen(KINDS[k].prefix)) == 0) return k;
    return -1;
}

int scrap_count(void) { return world.scrap.count; }

const ScrapPile* scrap_get(int i) {
    return (i >= 0 && i < world.scrap.count && world.scrap.piles[i].used) ? &world.scrap.piles[i] : NULL;
}

static int add(int station, int x, int y, int tier, int searched_day) {
    ScrapRecord* s = &world.scrap;
    if (s->count >= SCRAP_MAX) return 0;
    ScrapPile* p = &s->piles[s->count++];
    memset(p, 0, sizeof(*p));
    p->station = (signed char)station;
    p->x = (short)x;
    p->y = (short)y;
    p->tier = (unsigned char)(tier < 1 ? 1 : tier > 5 ? 5 : tier);
    p->used = 1;
    p->searched_day = searched_day;
    return 1;
}

void scrap_remove_station(int station) {
    ScrapRecord* s = &world.scrap;
    int kept = 0;
    for (int i = 0; i < s->count; i++)
        if (s->piles[i].station != station) s->piles[kept++] = s->piles[i];
    for (int i = kept; i < s->count; i++) memset(&s->piles[i], 0, sizeof(s->piles[i]));
    s->count = kept;
}

static int near_stocked(int station, int x, int y) {
    for (int i = 0; i < world.scrap.count; i++) {
        const ScrapPile* p = &world.scrap.piles[i];
        if (p->station != station) continue;
        int dx = p->x - x, dy = p->y - y;
        if (dx * dx + dy * dy < SCRAP_SPACING * SCRAP_SPACING) return 1;
    }
    return 0;
}

void scrap_generate(void) {
    // What was searched when, to carry over to the same containers.
    static ScrapPile before[SCRAP_MAX];
    int had = 0;
    for (int i = 0; i < world.scrap.count; i++)
        if (world.scrap.piles[i].station < GEO_STATION_COUNT) before[had++] = world.scrap.piles[i];
    for (int st = 0; st < GEO_STATION_COUNT; st++) scrap_remove_station(st);

    rng = 0x5C2A9u;
    int was = station_map_current();
    for (int p = 0; p < PLACE_COUNT; p++) {
        int station = PLACES[p].station;
        station_map_set_current(station);
        static short xs[1024], ys[1024];
        int n = 0;
        for (int y = 0; y < station_map_height_in(station); y++)
            for (int x = 0; x < station_map_width_in(station) && n < 1024; x++)
                if (station_map_passage_at_in(station, x, y) == PLACES[p].passage && container_at(x, y) >= 0) {
                    xs[n] = (short)x; ys[n] = (short)y; n++;
                }
        for (int k = 0, tries = 0; k < PLACES[p].count && n > 0 && tries < 400; tries++) {
            int i = roll(n);
            int span = PLACES[p].tier_hi - PLACES[p].tier_lo + 1, tier = PLACES[p].tier_lo + roll(span);
            if (near_stocked(station, xs[i], ys[i])) continue;
            int day = -1;
            for (int b = 0; b < had; b++)
                if (before[b].station == station && before[b].x == xs[i] && before[b].y == ys[i])
                    day = before[b].searched_day;
            if (!add(station, xs[i], ys[i], tier, day)) break;
            k++;
        }
    }
    station_map_set_current(was);
}

void scrap_place_cave(unsigned seed, int threat, int hideout) {
    scrap_remove_station(STATION_MAP_CAVE);
    rng = seed ^ 0x5C2A9u;
    int tier = 1 + threat / 2;
    int was = station_map_current();
    station_map_set_current(STATION_MAP_CAVE);
    int rooms = station_map_cave_room_count();
    for (int i = 1; i < rooms; i++) {   // never the room you come in by
        int last = i == rooms - 1;
        // Most rooms have something worth a look; a hideout's last, its stash.
        if (!last && roll(100) >= 60) continue;
        int x0, y0, x1, y1;
        station_map_cave_room(i, &x0, &y0, &x1, &y1);
        int found = 0;
        // Any container in the room (and just around it), from a random start.
        int w = x1 - x0 + 3, h = y1 - y0 + 3, start = roll(w * h);
        for (int k = 0; k < w * h && !found; k++) {
            int c = (start + k) % (w * h), x = x0 - 1 + c % w, y = y0 - 1 + c / w;
            if (container_at(x, y) < 0) continue;
            add(STATION_MAP_CAVE, x, y, tier + (last && hideout), -1);
            found = 1;
        }
    }
    station_map_set_current(was);
}

void scrap_place_deep(int map, unsigned seed, int tier) {
    scrap_remove_station(map);
    rng = seed ^ 0xDEE9u;
    int was = station_map_current();
    station_map_set_current(map);
    int rooms = station_map_room_count_in(map);
    const StationPortal* hatch = station_map_find_portal(map, PORTAL_HATCH, -1, -1);
    for (int i = 1; i < rooms; i++) {
        int x0, y0, x1, y1;
        station_map_room_in(map, i, &x0, &y0, &x1, &y1);
        // The hatch's room keeps something better: what they were guarding.
        int stash = hatch && hatch->x >= x0 && hatch->x <= x1 && hatch->y >= y0 && hatch->y <= y1;
        int want = stash ? 2 : roll(100) < 55;
        int w = x1 - x0 + 3, h = y1 - y0 + 3, start = roll(w * h);
        for (int k = 0; k < w * h && want > 0; k++) {
            int c = (start + k) % (w * h), x = x0 - 1 + c % w, y = y0 - 1 + c / w;
            if (container_at(x, y) < 0 || scrap_at_tile(x, y) >= 0) continue;
            if (!add(map, x, y, tier + (stash && want == 2), -1)) break;
            want--;
        }
    }
    station_map_set_current(was);
}

void scrap_remove_outside_districts(void) {
    ScrapRecord* s = &world.scrap;
    int kept = 0;
    for (int i = 0; i < s->count; i++) {
        const ScrapPile* p = &s->piles[i];
        if (p->station >= 0 && p->station < GEO_STATION_COUNT &&
            station_map_district_at_in(p->station, p->x, p->y) < 0)
            continue;   // in the old tunnels
        s->piles[kept++] = *p;
    }
    for (int i = kept; i < s->count; i++) memset(&s->piles[i], 0, sizeof(s->piles[i]));
    s->count = kept;
}

int scrap_at_tile(int x, int y) {
    int ax, ay;
    if (station_map_decor_at(x, y, DECOR_PROP, &ax, &ay) < 0) return -1;
    int station = station_map_current();
    for (int i = 0; i < world.scrap.count; i++) {
        const ScrapPile* p = &world.scrap.piles[i];
        if (p->used && p->station == station && p->x == ax && p->y == ay) return i;
    }
    return -1;
}

const char* scrap_noun(int i) {
    const ScrapPile* p = scrap_get(i);
    if (!p || p->station != station_map_current()) return "crate";
    int k = container_at(p->x, p->y);
    return k < 0 ? "crate" : KINDS[k].noun;
}

int scrap_full(int i, int today) {
    const ScrapPile* p = scrap_get(i);
    if (!p) return 0;
    // A cave's is emptied for good; a station's fills again.
    if (p->searched_day < 0) return 1;
    if (p->station >= GEO_STATION_COUNT) return 0;
    return today - p->searched_day >= SCRAP_REFILL_DAYS;
}

#define RECORDING_CHANCE 12   // in a hundred, a cave pile searched

int scrap_search(int i, int today, char* out, int size) {
    out[0] = '\0';
    if (!scrap_full(i, today)) {
        snprintf(out, (size_t)size, "Empty. Someone's been through it.");
        return 0;
    }
    ScrapPile* p = &world.scrap.piles[i];
    // One to three pieces of the place's tier, the odd one better.
    int n = 1 + rand() % 3, got = 0, kinds = 0, len = 0;
    Salvage found[3];
    int many[3];
    for (int k = 0; k < n; k++) {
        Salvage s = salvage_roll(p->tier);
        if (!bag_add(BAG_SALVAGE, s, GRADE_STANDARD, 1)) break;
        got++;
        int j = 0;
        while (j < kinds && found[j] != s) j++;
        if (j == kinds) { found[kinds] = s; many[kinds++] = 0; }
        many[j]++;
    }
    if (!got) {
        snprintf(out, (size_t)size, "There's salvage in it, but no room in your pack for another kind of thing.");
        return 0;
    }
    p->searched_day = today;
    len = snprintf(out, (size_t)size, "Inside the %s: ", scrap_noun(i));
    for (int k = 0; k < kinds && len < size; k++) {
        char count[16] = "";
        if (many[k] > 1) snprintf(count, sizeof(count), "%d x ", many[k]);
        len += snprintf(out + len, (size_t)(size - len), "%s%s%s", k ? (k + 1 == kinds ? " and " : ", ") : "",
                        count, salvage_def(found[k])->name);
    }
    if (len < size) snprintf(out + len, (size_t)(size - len), ".");
    /* Out in the wrecks, now and then, a psionic recording someone left:
       played through, it teaches what no Order hall does. */
    if (p->station >= GEO_STATION_COUNT && rand() % 100 < RECORDING_CHANCE) {
        Ability a = ability_unknown_recording();
        if (a != ABILITY_COUNT) {
            ability_learn(a);
            // Said instead of the salvage (still in your pack): a notice has room for one thing.
            snprintf(out, (size_t)size, "In the %s, with the salvage: a psionic recording. You learn %s.",
                     scrap_noun(i), ability_def(a)->name);
        }
    }
    return got;
}
