#include "foe.h"
#include "station_map.h"
#include "geo.h"
#include "world.h"

#include <string.h>

static const FoeDef DEFS[FOE_KIND_COUNT] = {
    //  name              hp  weapon               skl prot  turn  mv tier sight  cr      color          small
    { "Vent rat",          8, WEAPON_CLAWS,         10, 0,  2.0f, 4, 1, 4,    2,   6,  120, 100,  90,  1 },
    { "Thug",             22, WEAPON_KNIFE,         30, 1,  2.4f, 3, 2, 6,   10,  40,  120,  60,  60,  0 },
    { "Pirate",           28, WEAPON_LASER_PISTOL,  40, 1,  2.3f, 3, 3, 7,   30,  90,  110, 120,  60,  0 },
    { "Pirate captain",   40, WEAPON_PLASMA_RIFLE,  55, 2,  2.2f, 3, 4, 7,  150, 300,  160,  50,  40,  0 },
};

const FoeDef* foe_def(FoeKind kind) {
    return &DEFS[(kind >= 0 && kind < FOE_KIND_COUNT) ? kind : 0];
}

/* Who stands where: a passage (counted from the hub), what, and how many. */
static const struct { int station, passage; FoeKind kind; int count; } SPAWNS[] = {
    { 0, 0, FOE_VERMIN, 2 },            // The Hub - Foundry Row
    { 0, 1, FOE_THUG, 2 },              // Foundry Row - Far Reach
    { 1, 0, FOE_VERMIN, 3 },            // Exchange - Old Spire
    { 1, 1, FOE_THUG, 3 },              // Old Spire - Lantern Deck
    { 2, 0, FOE_PIRATE, 2 },            // Gate Ward - Drift End
    { 2, 0, FOE_PIRATE_CAPTAIN, 1 },
};
#define SPAWN_COUNT ((int)(sizeof(SPAWNS) / sizeof(SPAWNS[0])))

static unsigned rng;
static int roll(int n) {
    rng = rng * 1103515245u + 12345u;
    return n > 0 ? (int)((rng >> 8) % (unsigned)n) : 0;
}

// Enemies keep to the tunnels proper, out of sight of the districts.
#define CLEAR_OF_DISTRICTS 6
static int near_district(int station, int x, int y) {
    for (int dy = -CLEAR_OF_DISTRICTS; dy <= CLEAR_OF_DISTRICTS; dy++)
        for (int dx = -CLEAR_OF_DISTRICTS; dx <= CLEAR_OF_DISTRICTS; dx++)
            if (station_map_district_at_in(station, x + dx, y + dy) >= 0) return 1;
    return 0;
}

static int near_another(int station, int x, int y) {
    for (int i = 0; i < world.foe_count; i++) {
        const Foe* f = &world.foes[i];
        if (f->station != station) continue;
        int dx = f->x - x, dy = f->y - y;
        if (dx * dx + dy * dy < 4) return 1;
    }
    return 0;
}

void foes_generate(void) {
    rng = 0xBADF00Du;
    memset(world.foes, 0, sizeof(world.foes));
    world.foe_count = 0;

    for (int s = 0; s < SPAWN_COUNT; s++) {
        int station = SPAWNS[s].station;
        // The passage's open floor.
        static short xs[4096], ys[4096];
        int n = 0;
        for (int y = 0; y < station_map_height_in(station); y++)
            for (int x = 0; x < station_map_width_in(station) && n < 4096; x++)
                if (station_map_passage_at_in(station, x, y) == SPAWNS[s].passage &&
                    station_map_kind_in(station, x, y) == TILE_FLOOR &&
                    !near_district(station, x, y)) {
                    xs[n] = (short)x; ys[n] = (short)y; n++;
                }
        if (n == 0) continue;

        // The group's group: every spawn line in the same passage fights as one.
        int group = s;
        for (int t = 0; t < s; t++)
            if (SPAWNS[t].station == station && SPAWNS[t].passage == SPAWNS[s].passage) { group = t; break; }

        for (int k = 0; k < SPAWNS[s].count && world.foe_count < FOE_MAX; k++) {
            int pick = -1;
            for (int tries = 0; tries < 50; tries++) {
                int i = roll(n);
                if (!near_another(station, xs[i], ys[i])) { pick = i; break; }
            }
            if (pick < 0) continue;
            Foe* f = &world.foes[world.foe_count++];
            f->kind = (unsigned char)SPAWNS[s].kind;
            f->alive = 1;
            f->station = (signed char)station;
            f->group = (signed char)group;
            f->x = f->home_x = xs[pick];
            f->y = f->home_y = ys[pick];
            f->facing = (Facing)roll(4);
        }
    }
}

int  foe_count(void) { return world.foe_count; }
Foe* foe_get(int i)  { return (i >= 0 && i < world.foe_count) ? &world.foes[i] : NULL; }

int foe_at(int station, int x, int y) {
    for (int i = 0; i < world.foe_count; i++) {
        const Foe* f = &world.foes[i];
        if (f->alive && f->station == station && f->x == x && f->y == y) return i;
    }
    return -1;
}

int foe_add(FoeKind kind, int station, int x, int y, int group) {
    if (world.foe_count >= FOE_MAX) return 0;
    Foe* f = &world.foes[world.foe_count++];
    memset(f, 0, sizeof(*f));
    f->kind = (unsigned char)kind;
    f->alive = 1;
    f->station = (signed char)station;
    f->group = (signed char)group;
    f->x = f->home_x = (short)x;
    f->y = f->home_y = (short)y;
    f->facing = FACE_DOWN;
    return 1;
}

void foes_remove_station(int station) {
    int n = 0;
    for (int i = 0; i < world.foe_count; i++)
        if (world.foes[i].station != station) world.foes[n++] = world.foes[i];
    world.foe_count = n;
}

void foes_daily(int today) {
    for (int i = 0; i < world.foe_count; i++) {
        Foe* f = &world.foes[i];
        if (f->alive) {
            // Wanderers drift home overnight.
            f->x = f->home_x;
            f->y = f->home_y;
            continue;
        }
        if (today - f->down_day < FOE_RESPAWN_DAYS) continue;
        f->alive = 1;
        f->x = f->home_x;
        f->y = f->home_y;
    }
}
