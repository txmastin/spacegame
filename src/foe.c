#include "foe.h"
#include "station_map.h"
#include "geo.h"
#include "world.h"

#include <string.h>
#include <stdlib.h>

static const FoeDef DEFS[FOE_KIND_COUNT] = {
    //  name              hp  weapon               skl prot  turn  mv tier sight  cr      color          small
    { "Vent rat",          8, WEAPON_CLAWS,         10, 0,  2.0f, 4, 1, 4,    2,   6,  120, 100,  90,  1, NULL, 0, 0 },
    { "Thug",             18, WEAPON_KNIFE,         25, 1,  2.4f, 3, 2, 6,   10,  40,  120,  60,  60,  0, NULL, 0, 0 },
    { "Pirate",           22, WEAPON_LASER_PISTOL,  40, 1,  2.3f, 3, 3, 7,   30,  90,  110, 120,  60,  0, NULL, 0, 0 },
    { "Pirate captain",   34, WEAPON_PLASMA_RIFLE,  55, 2,  2.2f, 3, 4, 7,  150, 300,  160,  50,  40,  0, NULL, 0, 0 },
    // Hacked machines. The credits are what the salvage fetches.
    { "Hacked sweeper",   10, WEAPON_BRUSHES,       15, 1,  1.8f, 4, 1, 3,    4,  10,  200, 200, 210,  1,
      "robot_sweeper", 8, 100 },
    { "Hacked drone",     12, WEAPON_ZAPPER,        35, 0,  2.0f, 5, 2, 7,   12,  30,  120, 125, 140,  0,
      "robot_drone", 8, 110 },
    { "Hacked butler",    18, WEAPON_SERVO_ARMS,    30, 1,  2.4f, 3, 2, 5,   20,  50,  220, 225, 230,  0,
      "robot_butler", 8, 130 },
    { "Rogue loader",     48, WEAPON_HYDRAULIC_CLAMP, 45, 4, 3.0f, 2, 4, 6, 120, 260,  230, 160,  40,  0,
      "loader_mech", 1, 0 },
    { "Hijacked turret",  20, WEAPON_AUTOGUN,       40, 2,  2.3f, 0, 3, 8,   40, 100,   90,  95, 110,  1,
      "turret_dormant", 1, 0 },
};

int foe_is_robot(FoeKind kind) { return foe_def(kind)->art != NULL; }

typedef struct { Weapon weapons[6]; int wn; Armor armors[4]; int an; } FoePool;
static const FoePool POOLS[FOE_KIND_COUNT] = {
    [FOE_THUG] = { { WEAPON_KNIFE, WEAPON_WRENCH, WEAPON_PIPE, WEAPON_COMBAT_KNIFE, WEAPON_MACHETE, WEAPON_SLUG_PISTOL }, 6,
                   { ARMOR_NONE, ARMOR_NONE, ARMOR_VEST, ARMOR_FLAK_JACKET }, 4 },
    [FOE_PIRATE] = { { WEAPON_LASER_PISTOL, WEAPON_SLUG_PISTOL, WEAPON_SMG, WEAPON_MACHETE, WEAPON_COMBAT_KNIFE,
                       WEAPON_STUN_BATON }, 6,
                     { ARMOR_VEST, ARMOR_FLAK_JACKET, ARMOR_COAT, ARMOR_NONE }, 4 },
    [FOE_PIRATE_CAPTAIN] = { { WEAPON_PLASMA_RIFLE, WEAPON_SCATTERGUN, WEAPON_SMG, WEAPON_SABRE, WEAPON_SHOCK_MAUL,
                               WEAPON_ION_PISTOL }, 6,
                             { ARMOR_COAT, ARMOR_BALLISTIC_WEAVE, ARMOR_PLATE, ARMOR_FLAK_JACKET }, 4 },
};

// A number that is always the same for a given foe and question.
static unsigned foe_hash(int index, unsigned salt) {
    unsigned h = (unsigned)index * 2654435761u ^ salt * 2246822519u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return h;
}

/* The grade a tier runs to: tier 1-2 mostly scrap and standard, 3 standard
   and fine, 4 fine and military, prototype now and then from 4 up. */
static Grade tier_grade(int tier, unsigned roll) {
    int r = (int)(roll % 100);
    switch (tier) {
        case 1:  return r < 60 ? GRADE_SCRAP : GRADE_STANDARD;
        case 2:  return r < 35 ? GRADE_SCRAP : r < 90 ? GRADE_STANDARD : GRADE_FINE;
        case 3:  return r < 15 ? GRADE_SCRAP : r < 65 ? GRADE_STANDARD : r < 95 ? GRADE_FINE : GRADE_MILITARY;
        case 4:  return r < 30 ? GRADE_STANDARD : r < 70 ? GRADE_FINE : r < 95 ? GRADE_MILITARY : GRADE_PROTOTYPE;
        default: return r < 30 ? GRADE_FINE : r < 80 ? GRADE_MILITARY : GRADE_PROTOTYPE;
    }
}

void foe_gear(int index, Weapon* weapon, Grade* weapon_grade, Armor* armor, Grade* armor_grade) {
    const Foe* foe = foe_get(index);
    FoeKind kind = foe ? (FoeKind)foe->kind : FOE_VERMIN;
    const FoeDef* d = foe_def(kind);
    const FoePool* pool = &POOLS[kind];
    // Keyed to where it lives too, so a slot reused for someone new draws anew.
    unsigned salt = foe ? (unsigned)(foe->home_x * 131 + foe->home_y * 7 + foe->station * 977) : 0u;
    *weapon = pool->wn ? pool->weapons[foe_hash(index, salt + 1) % (unsigned)pool->wn] : d->weapon;
    *armor = pool->an ? pool->armors[foe_hash(index, salt + 2) % (unsigned)pool->an] : ARMOR_NONE;
    *weapon_grade = pool->wn ? tier_grade(d->tier, foe_hash(index, salt + 3)) : GRADE_STANDARD;
    *armor_grade = pool->an ? tier_grade(d->tier, foe_hash(index, salt + 4)) : GRADE_STANDARD;
}

const FoeDef* foe_def(FoeKind kind) {
    return &DEFS[(kind >= 0 && kind < FOE_KIND_COUNT) ? kind : 0];
}

/* Who stands where: a passage (counted from the hub), what, and how many. */
static const struct { int station, passage; FoeKind kind; int count; } SPAWNS[] = {
    { 0, 0, FOE_VERMIN, 6 },            // The Hub - Foundry Row
    { 0, 1, FOE_THUG, 6 },              // Foundry Row - Far Reach
    { 1, 0, FOE_VERMIN, 6 },            // Exchange - Old Spire
    { 1, 1, FOE_THUG, 6 },              // Old Spire - Lantern Deck
    { 2, 0, FOE_PIRATE, 6 },            // Gate Ward - Drift End
    { 2, 0, FOE_PIRATE_CAPTAIN, 1 },
    // Machines someone has got into, among the rest.
    { 0, 0, FOE_SWEEPER, 4 },
    { 0, 1, FOE_DRONE, 3 },
    { 1, 0, FOE_SWEEPER, 2 },
    { 1, 0, FOE_DRONE, 3 },
    { 1, 1, FOE_BUTLER, 4 },
    { 2, 0, FOE_TURRET, 2 },
};
#define SPAWN_COUNT ((int)(sizeof(SPAWNS) / sizeof(SPAWNS[0])))

static unsigned rng;
static int roll(int n) {
    rng = rng * 1103515245u + 12345u;
    return n > 0 ? (int)((rng >> 8) % (unsigned)n) : 0;
}

/* Enemies keep to the tunnels proper, out of sight of the districts: six
   tiles clear where the passage is long enough, closer in a short one rather
   than leaving them out. */
#define CLEAR_OF_DISTRICTS 6
#define CLEAR_AT_LEAST     3
static int near_district(int station, int x, int y, int clear) {
    for (int dy = -clear; dy <= clear; dy++)
        for (int dx = -clear; dx <= clear; dx++)
            if (station_map_district_at_in(station, x + dx, y + dy) >= 0) return 1;
    return 0;
}

// Anyone on the station within `reach` tiles (straight line) of (x, y).
static int near_any(int station, int x, int y, int reach) {
    for (int i = 0; i < world.foe_count; i++) {
        const Foe* f = &world.foes[i];
        if (f->station != station) continue;
        int dx = f->x - x, dy = f->y - y;
        if (dx * dx + dy * dy < reach * reach) return 1;
    }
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
        // The passage's open floor, with room to spare for the whole line.
        static short xs[4096], ys[4096];
        int n = 0;
        for (int clear = CLEAR_OF_DISTRICTS; clear >= CLEAR_AT_LEAST; clear--) {
            n = 0;
            for (int y = 0; y < station_map_height_in(station); y++)
                for (int x = 0; x < station_map_width_in(station) && n < 4096; x++)
                    if (station_map_passage_at_in(station, x, y) == SPAWNS[s].passage &&
                        station_map_kind_in(station, x, y) == TILE_FLOOR && station_map_passable_in(station, x, y) &&
                        !near_district(station, x, y, clear) && !near_another(station, x, y)) {
                        xs[n] = (short)x; ys[n] = (short)y; n++;
                    }
            if (n >= SPAWNS[s].count * 3) break;
        }
        if (n == 0) continue;

        // The group's group: every spawn line in the same passage fights as one.
        int group = s;
        for (int t = 0; t < s; t++)
            if (SPAWNS[t].station == station && SPAWNS[t].passage == SPAWNS[s].passage) { group = t; break; }

        /* In packs of one to three, the packs spread through the passage
           (halls, bends, dead ends) and well apart, so each is its own
           fight: someone who sees you brings only those close by. */
        int left = SPAWNS[s].count, cx = -1, cy = -1, in_pack = 0, pack = 0;
        for (int k = 0; k < SPAWNS[s].count && world.foe_count < FOE_MAX; k++, left--) {
            int pick = -1;
            if (in_pack < pack && cx >= 0) {
                // The rest of the pack: close to its first.
                for (int tries = 0; tries < 80 && pick < 0; tries++) {
                    int i = roll(n);
                    if (abs(xs[i] - cx) <= 3 && abs(ys[i] - cy) <= 3 && !near_another(station, xs[i], ys[i])) pick = i;
                }
                if (pick < 0)
                    for (int i = 0; i < n && pick < 0; i++)
                        if (abs(xs[i] - cx) <= 3 && abs(ys[i] - cy) <= 3 && !near_another(station, xs[i], ys[i])) pick = i;
            }
            if (pick < 0) {
                // A new pack: as far from everyone else as the dice find.
                pack = 1 + roll(left < 3 ? left : 3);
                in_pack = 0;
                for (int spread = 9; spread >= 2 && pick < 0; spread -= 3)
                    for (int tries = 0; tries < 120 && pick < 0; tries++) {
                        int i = roll(n);
                        if (!near_any(station, xs[i], ys[i], spread)) pick = i;
                    }
                if (pick < 0) continue;
                cx = xs[pick]; cy = ys[pick];
            }
            in_pack++;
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

int foe_add_ambusher(FoeKind kind, int station, int x, int y) {
    // A fallen ambusher's slot is used again, so they never pile up.
    for (int i = 0; i < world.foe_count; i++) {
        Foe* f = &world.foes[i];
        if (f->group != FOE_GROUP_AMBUSH || f->alive) continue;
        memset(f, 0, sizeof(*f));
        f->kind = (unsigned char)kind;
        f->alive = 1;
        f->station = (signed char)station;
        f->group = FOE_GROUP_AMBUSH;
        f->x = f->home_x = (short)x;
        f->y = f->home_y = (short)y;
        f->facing = FACE_DOWN;
        return 1;
    }
    return foe_add(kind, station, x, y, FOE_GROUP_AMBUSH);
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
        if (f->group == FOE_GROUP_AMBUSH) { f->alive = 0; continue; }   // gone, one way or another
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
