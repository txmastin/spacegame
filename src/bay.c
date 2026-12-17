#include "bay.h"
#include "station_map.h"
#include "clock.h"

#include <stdio.h>
#include <string.h>

#define NAIRAN   "assets/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Designs - Base/PNGs/Nairan - "
#define NAUTOLAN "assets/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Designs - Base/PNGs/Nautolan Ship - "

// Other people's ships: the two fleets you never fly yourself.
static const struct { const char* path; int size; const char* what; } VISITORS[] = {
    { NAIRAN "Scout - Base.png",           64, "A Nairan scout" },
    { NAIRAN "Fighter - Base.png",         64, "A Nairan fighter" },
    { NAIRAN "Bomber - Base.png",          64, "A Nairan bomber" },
    { NAIRAN "Frigate - Base.png",         64, "A Nairan frigate" },
    { NAIRAN "Support Ship - Base.png",    64, "A Nairan support ship" },
    { NAIRAN "Torpedo Ship - Base.png",    64, "A Nairan torpedo ship" },
    { NAIRAN "Battlecruiser - Base.png",  128, "A Nairan battlecruiser" },
    { NAUTOLAN "Scout - Base.png",         64, "A Nautolan scout" },
    { NAUTOLAN "Fighter - Base.png",       64, "A Nautolan fighter" },
    { NAUTOLAN "Bomber - Base.png",        64, "A Nautolan bomber" },
    { NAUTOLAN "Frigate - Base.png",       64, "A Nautolan frigate" },
    { NAUTOLAN "Support - Base.png",       64, "A Nautolan support ship" },
    { NAUTOLAN "Torpedo Ship.png",         64, "A Nautolan torpedo ship" },
    { NAUTOLAN "Dreadnought - Base.png",  128, "A Nautolan dreadnought" },
};
#define VISITOR_KINDS ((int)(sizeof(VISITORS) / sizeof(VISITORS[0])))

// The same answer all day for a station and pad; a new one tomorrow.
static unsigned mix(unsigned a, unsigned b, unsigned c) {
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

static int big(const SpriteSheet* art) { return art->frame_w >= 128; }

// Where a ship of this size can go: a free pad, or a free pair in one row.
static int find_room(const int taken[], int span, int from) {
    for (int b = from; b < BERTH_MAX; b++) {
        if (taken[b]) continue;
        if (span == 1) return b;
        if (b % BERTHS_PER_ROW < BERTHS_PER_ROW - 1 && !taken[b + 1]) return b;
    }
    return -1;
}

static void place(BerthShip ships[], int taken[], int b, const BerthShip* ship) {
    for (int k = 0; k < ship->span; k++) {
        ships[b + k] = *ship;
        ships[b + k].first = b;
        taken[b + k] = 1;
    }
}

/* The whole bay, worked out afresh: cheap, and never out of date. */
static void lay_out(BerthShip ships[BERTH_MAX]) {
    int taken[BERTH_MAX] = { 0 };
    int pads = station_map_berth_count();
    for (int b = 0; b < BERTH_MAX; b++) {
        memset(&ships[b], 0, sizeof(ships[b]));
        ships[b].kind = BERTH_EMPTY;
        ships[b].first = b;
        ships[b].span = 1;
        if (b >= pads) taken[b] = 1;
    }

    // Yours first, in fleet order.
    for (int f = 0; f < ship_fleet_count(); f++) {
        const Ship* s = ship_fleet_get(f);
        const ShipClassDef* d = ship_class_def(s->ship_class);
        BerthShip ship;
        memset(&ship, 0, sizeof(ship));
        ship.kind = BERTH_YOURS;
        ship.fleet = f;
        ship.active = f == ship_fleet_active();
        ship.art = d->hull;
        ship.span = big(&ship.art) ? 2 : 1;
        snprintf(ship.label, sizeof(ship.label), "Your %s", d->name);
        int b = find_room(taken, ship.span, 0);
        if (b < 0 && ship.span == 2) { ship.span = 1; b = find_room(taken, 1, 0); }   // squeezed in
        if (b >= 0) place(ships, taken, b, &ship);
    }

    // Then visitors, on a little under half of what is left.
    for (int b = 0; b < BERTH_MAX; b++) {
        if (taken[b]) continue;
        unsigned h = mix((unsigned)station_map_current(), (unsigned)clock_day(), (unsigned)b);
        if (h % 100 >= 45) continue;
        int v = (int)((h >> 8) % VISITOR_KINDS);
        BerthShip ship;
        memset(&ship, 0, sizeof(ship));
        ship.kind = BERTH_VISITOR;
        ship.art = (SpriteSheet){ VISITORS[v].path, VISITORS[v].size, VISITORS[v].size, 1, 0 };
        ship.span = big(&ship.art) ? 2 : 1;
        if (ship.span == 2 && find_room(taken, 2, b) != b) continue;   // no room for it here
        snprintf(ship.label, sizeof(ship.label), "%s", VISITORS[v].what);
        place(ships, taken, b, &ship);
    }
}

void bay_berth(int berth, BerthShip* out) {
    BerthShip ships[BERTH_MAX];
    lay_out(ships);
    if (berth < 0 || berth >= BERTH_MAX) { memset(out, 0, sizeof(*out)); out->first = -1; return; }
    *out = ships[berth];
}

int bay_berth_of_fleet(int fleet) {
    BerthShip ships[BERTH_MAX];
    lay_out(ships);
    for (int b = 0; b < BERTH_MAX; b++)
        if (ships[b].kind == BERTH_YOURS && ships[b].fleet == fleet) return ships[b].first;
    return -1;
}

int bay_berth_at(int x, int y) {
    int b = station_map_berth_at(x, y);
    BerthShip ship;
    if (b >= 0) {
        bay_berth(b, &ship);
        return ship.kind == BERTH_EMPTY ? -1 : ship.first;
    }
    // The plating between two pads: under a big ship's middle?
    b = station_map_berth_at(x - 1, y);
    if (b < 0) return -1;
    bay_berth(b, &ship);
    return (ship.kind != BERTH_EMPTY && ship.span == 2 && ship.first == b) ? b : -1;
}
