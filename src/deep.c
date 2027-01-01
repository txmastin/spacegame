#include "session.h"
#include "deep.h"
#include "station_map.h"
#include "walker.h"
#include "foe.h"
#include "combat.h"
#include "scrap.h"
#include "job.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

/* The floors under one passage, everyone's: which passage, the seed they
   are made from, and how far down they have been made so far. */
static struct {
    int active;
    int station, passage, style;
    unsigned seed;
    int made;                    // floors 1..made exist
} stack;

static int floor_now = 0;        // this player's floor, 0 if not down here
static int came_side = 0;        // ...and the end of floor 1 they came in by
static unsigned uses = 0;        // every time down is a new place
/* Online, a guest's game: the floors are the host's. Its `stack` comes from
   the host (deep_mirror_take); the maps are made here from the same seed, up
   to as far as the host has made them, and whoever lives there comes from
   the host's list of foes. What it needs made, it asks for. */
static int mirror = 0;
static int made_here = 0;
static int ask_kind = 0, ask_a = 0, ask_b = 0;

SESSION_STATE(deep, SESSION_VAR(floor_now) SESSION_VAR(came_side))

#define GONE_STATION (-2)        // foes forgotten while someone was fighting: removed later

int deep_floor(void) { return floor_now; }

static int others_inside(void) {
    int me = session_current();
    for (int who = 0; who < SESSION_PLAYERS; who++)
        if (who != me && *(int*)session_var_for(who, &floor_now) > 0) return 1;
    return 0;
}

int deep_anyone_inside(void) { return floor_now > 0 || others_inside(); }
int deep_map_of(int floor) { return STATION_MAP_DEEP + floor - 1; }

static int floor_of_map(int map) {
    int f = map - STATION_MAP_DEEP + 1;
    return f >= 1 && f <= DEEP_FLOORS ? f : 0;
}

int deep_station_of_map(int map) { return floor_of_map(map) && stack.active ? stack.station : map; }
int deep_passage(void) { return stack.active ? stack.passage : -1; }

int deep_group_of_passage(int passage) { return DEEP_GROUP_BASE + passage; }
int deep_passage_of_group(int group) {
    return group >= DEEP_GROUP_BASE && group < DEEP_GROUP_BASE + 16 ? group - DEEP_GROUP_BASE : -1;
}

/* ---- who lives down there ----

   A ladder of company by how bad it gets, and each underway's own: where it
   starts on the ladder, and the kinds it has more of. A floor down is a rung
   down. */

#define LEVELS 6
static const FoeKind LADDER[LEVELS][4] = {
    { FOE_VERMIN, FOE_VERMIN, FOE_SWEEPER, FOE_VERMIN },
    { FOE_THUG,   FOE_VERMIN, FOE_DRONE,   FOE_SWEEPER },
    { FOE_THUG,   FOE_BUTLER, FOE_DRONE,   FOE_PIRATE },
    { FOE_PIRATE, FOE_PIRATE, FOE_DRONE,   FOE_TURRET },
    { FOE_PIRATE, FOE_TURRET, FOE_PIRATE_CAPTAIN, FOE_DRONE },
    { FOE_PIRATE, FOE_PIRATE_CAPTAIN, FOE_LOADER, FOE_TURRET },
};

typedef struct {
    int base;                 // the rung floor 1 is on
    FoeKind own[3];           // more of these than the ladder says
    int own_count;
    FoeKind boss;             // in the room with the hatch, from the third floor down
} Residents;

static const Residents RESIDENTS[DEEP_STYLE_COUNT] = {
    { 0, { FOE_VERMIN, FOE_SWEEPER },             2, FOE_THUG },            // Service Tunnels
    { 1, { FOE_DRONE, FOE_THUG, FOE_TURRET },     3, FOE_LOADER },          // Foundry Underworks
    { 0, { FOE_SWEEPER, FOE_DRONE, FOE_LOADER },  2, FOE_LOADER },          // Freight Vaults
    { 1, { FOE_VERMIN, FOE_BUTLER },              2, FOE_BUTLER },          // Overgrown Hydroponics
    { 2, { FOE_TURRET, FOE_PIRATE },              2, FOE_PIRATE_CAPTAIN },  // Sealed Annex
};

static int level_of(int style, int floor) {
    int L = RESIDENTS[style].base + floor - 1;
    return L >= LEVELS ? LEVELS - 1 : L;
}

int deep_passage_kinds(int station, int passage, int* kinds, int max) {
    int style = station_map_deep_style_of(station, passage), n = 0;
    const Residents* R = &RESIDENTS[style];
    int L = level_of(style, 1);
    for (int k = 0; k < 4 && n < max; k++) {
        int seen = 0;
        for (int j = 0; j < n; j++) if (kinds[j] == (int)LADDER[L][k]) seen = 1;
        if (!seen) kinds[n++] = LADDER[L][k];
    }
    for (int k = 0; k < R->own_count && n < max; k++) {
        if (foe_def(R->own[k])->tier > L + 2) continue;
        int seen = 0;
        for (int j = 0; j < n; j++) if (kinds[j] == (int)R->own[k]) seen = 1;
        if (!seen) kinds[n++] = R->own[k];
    }
    return n;
}

static unsigned dice;
static int roll(int n) {
    dice = dice * 1103515245u + 12345u;
    return n > 0 ? (int)((dice >> 16) % (unsigned)n) : 0;
}

// Within `reach` of a way in or out: nobody waits right at the door.
static int near_way_in(int map, int x, int y, int reach) {
    for (int i = 0; i < station_map_portal_count_in(map); i++) {
        const StationPortal* p = station_map_portal_in(map, i);
        if (p->kind != PORTAL_EXIT && p->kind != PORTAL_UP) continue;
        if (x >= p->front_x - reach && x <= p->front_x + reach &&
            y >= p->front_y - reach && y <= p->front_y + reach) return 1;
    }
    return 0;
}

static int put_foe(FoeKind kind, int map, int room, int group) {
    int x0, y0, x1, y1;
    station_map_room_in(map, room, &x0, &y0, &x1, &y1);
    for (int tries = 0; tries < 50; tries++) {
        int x = x0 + roll(x1 - x0 + 1), y = y0 + roll(y1 - y0 + 1);
        if (!station_map_walkable(x, y) || foe_at(map, x, y) >= 0) continue;
        if (station_map_portal_at(x, y) >= 0 || near_way_in(map, x, y, 8)) continue;
        return foe_add(kind, map, x, y, group);
    }
    return 0;
}

static void populate(int floor) {
    int map = deep_map_of(floor), style = stack.style;
    const Residents* R = &RESIDENTS[style];
    int L = level_of(style, floor);
    dice = stack.seed ^ (0xF0E5u * (unsigned)floor);
    int was = station_map_current();
    station_map_set_current(map);

    const StationPortal* hatch = station_map_find_portal(map, PORTAL_HATCH, -1, -1);
    // The list of foes is everyone's, the stations' and a cave's too: a floor
    // takes its share, and leaves room for the next ones down.
    int rooms = station_map_room_count_in(map), placed = 0, cap = 22 + floor * 2;
    if (cap > 32) cap = 32;
    int room_left = FOE_MAX - foe_count() - 12;   // room kept for a cave, an ambush
    if (cap > room_left) cap = room_left < 4 ? 4 : room_left;
    for (int i = 1; i < rooms && placed < cap; i++) {
        int x0, y0, x1, y1;
        station_map_room_in(map, i, &x0, &y0, &x1, &y1);
        int area = (x1 - x0 + 1) * (y1 - y0 + 1);
        int count = 2 + roll(3) + area / 120 + floor / 3;
        int hatch_room = hatch && hatch->x >= x0 && hatch->x <= x1 && hatch->y >= y0 && hatch->y <= y1;
        if (hatch_room && floor >= 3 && foe_def(R->boss)->tier <= L + 2 && put_foe(R->boss, map, i, 1 + i))
            placed++;
        for (int k = 0; k < count && placed < cap; k++) {
            FoeKind kind = LADDER[L][roll(4)];
            if (R->own_count && roll(3) == 0) {
                FoeKind own = R->own[roll(R->own_count)];
                if (foe_def(own)->tier <= L + 2) kind = own;
            }
            if (put_foe(kind, map, i, 1 + i)) placed++;   // a room fights as one
        }
    }
    // A few out on the service ways between, alone or in twos.
    int w = station_map_width(), h = station_map_height();
    for (int tries = 0, more = 3 + floor; tries < 400 && more > 0 && placed < cap; tries++) {
        int x = 3 + roll(w - 6), y = 2 + roll(h - 4);
        if (!station_map_walkable(x, y) || foe_at(map, x, y) >= 0 || near_way_in(map, x, y, 8)) continue;
        int in_room = 0;
        for (int i = 0; i < rooms && !in_room; i++) {
            int x0, y0, x1, y1;
            station_map_room_in(map, i, &x0, &y0, &x1, &y1);
            in_room = x >= x0 - 1 && x <= x1 + 1 && y >= y0 - 3 && y <= y1 + 1;
        }
        if (in_room) continue;
        if (foe_add(LADDER[L][roll(4)], map, x, y, 30 + more)) { placed++; more--; }
    }
    station_map_set_current(was);
}

/* ---- making and forgetting the floors ---- */

static void set_pace(void) {
    if (floor_now <= 0) {
        combat_set_pay_percent(100);
        combat_set_foe_health_percent(100);
        combat_set_foe_damage_percent(100);
        return;
    }
    // Deeper, every foe takes more putting down, and pays more for it.
    combat_set_pay_percent(100 + 30 * (floor_now - 1) + 15 * RESIDENTS[stack.style].base);
    combat_set_foe_health_percent(100 + 20 * (floor_now - 1));
    combat_set_foe_damage_percent(100 + 15 * (floor_now - 1) + 10 * RESIDENTS[stack.style].base);
}

/* Room on the list: the forgotten, and anyone down there already put down
   (they don't get up again down here). */
static void tidy_foes(void) {
    if (combat_anyone_fighting()) return;   // indices must hold still
    foes_remove_station(GONE_STATION);
    for (int i = 0; i < foe_count(); ) {
        const Foe* f = foe_get(i);
        if (!f->alive && f->station >= STATION_MAP_DEEP) foe_remove(i);
        else i++;
    }
}

static void make_floors(int upto) {
    if (mirror) {
        while (made_here < upto && made_here < stack.made) {
            int f = ++made_here;
            unsigned h = stack.seed ^ (unsigned)f * 0x9E3779B1u;
            h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16;
            int teleport = f >= 4 && (h & 0x100u);
            station_map_generate_deep(f, stack.seed, stack.style, f < DEEP_FLOORS, teleport);
        }
        return;
    }
    tidy_foes();
    while (stack.made < upto && stack.made < DEEP_FLOORS) {
        int f = ++stack.made;
        unsigned h = stack.seed ^ (unsigned)f * 0x9E3779B1u;
        h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16;
        int teleport = f >= 4 && (h & 0x100u);   // deeper than the third: one chance in two
        station_map_generate_deep(f, stack.seed, stack.style, f < DEEP_FLOORS, teleport);
        populate(f);
        int tier = 1 + level_of(stack.style, f) * 4 / (LEVELS - 1);
        scrap_place_deep(deep_map_of(f), stack.seed ^ (unsigned)f * 0x51u, tier);
    }
}

static void forget(void) {
    if (mirror) return;   // the host's to forget
    int fighting = combat_anyone_fighting();
    for (int f = 1; f <= DEEP_FLOORS; f++) {
        int map = deep_map_of(f);
        scrap_remove_station(map);
        if (!fighting) { foes_remove_station(map); continue; }
        for (int i = 0; i < foe_count(); i++) {
            Foe* foe = foe_get(i);
            if (foe && foe->station == map) { foe->alive = 0; foe->station = GONE_STATION; }
        }
    }
    stack.active = 0;
    stack.made = 0;
}

static Facing away_from(int face) {
    switch (face) {
        case FACE_LEFT:  return FACE_RIGHT;
        case FACE_RIGHT: return FACE_LEFT;
        case FACE_UP:    return FACE_DOWN;
        default:         return FACE_UP;
    }
}

static int place_by(int map, PortalKind kind, int side, int* x, int* y, int* face) {
    const StationPortal* p = station_map_find_portal(map, kind, -1, side);
    if (!p) return 0;
    *x = p->front_x;
    *y = p->front_y;
    *face = away_from(p->face);
    station_map_set_current(map);
    return 1;
}

int deep_enter(int station, int passage, int side, int* x, int* y, int* face, char* why, int size) {
    if (mirror) {
        why[0] = 0;
        if (!stack.active || stack.station != station || stack.passage != passage || stack.made < 1) {
            ask_kind = 1; ask_a = station; ask_b = passage;   // the host opens it, and says
            return 0;
        }
        make_floors(1);
        if (!place_by(deep_map_of(1), PORTAL_EXIT, side, x, y, face)) return 0;
        floor_now = 1;
        came_side = side;
        set_pace();
        return 1;
    }
    if (stack.active && (stack.station != station || stack.passage != passage)) {
        if (others_inside()) {
            snprintf(why, (size_t)size, "Sealed from the other side. Someone's down another way.");
            return 0;
        }
        forget();
    }
    if (!stack.active) {
        tidy_foes();
        stack.active = 1;
        stack.station = station;
        stack.passage = passage;
        stack.style = station_map_deep_style_of(station, passage);
        stack.seed = (unsigned)world.time.minutes * 2654435761u ^ (++uses * 0x85EBCA6Bu) ^
                     (unsigned)(station << 8 ^ passage) * 0xC2B2AE35u;
        stack.made = 0;
    }
    make_floors(1);
    if (!place_by(deep_map_of(1), PORTAL_EXIT, side, x, y, face)) return 0;
    floor_now = 1;
    came_side = side;
    set_pace();
    return 1;
}

int deep_down(int* x, int* y, int* face, char* why, int size) {
    if (floor_now <= 0) return 0;
    if (floor_now >= DEEP_FLOORS) { snprintf(why, (size_t)size, "It goes no deeper."); return 0; }
    if (mirror && stack.made < floor_now + 1) {
        why[0] = 0;
        ask_kind = 2; ask_a = floor_now + 1; ask_b = 0;
        return 0;
    }
    make_floors(floor_now + 1);
    if (!place_by(deep_map_of(floor_now + 1), PORTAL_UP, -1, x, y, face)) return 0;
    floor_now++;
    set_pace();
    return 1;
}

int deep_up(int* x, int* y, int* face) {
    if (floor_now <= 1) return 0;
    if (!place_by(deep_map_of(floor_now - 1), PORTAL_HATCH, -1, x, y, face)) return 0;
    floor_now--;
    set_pace();
    return 1;
}

int deep_teleport(int* x, int* y, int* face) {
    if (floor_now <= 1) return 0;
    if (!place_by(deep_map_of(1), PORTAL_HATCH, -1, x, y, face)) return 0;
    floor_now = 1;
    set_pace();
    return 1;
}

int deep_leave(int side, int* x, int* y, int* face) {
    if (floor_now != 1 || !stack.active) return 0;
    int station = stack.station;
    const StationPortal* p = station_map_find_portal(station, PORTAL_GATE, stack.passage, side);
    if (!p) return 0;
    *x = p->front_x;
    *y = p->front_y;
    *face = away_from(p->face);
    station_map_set_current(station);
    floor_now = 0;
    set_pace();
    if (!others_inside()) forget();
    return 1;
}

void deep_drop(void) {
    if (floor_now <= 0) return;
    floor_now = 0;
    set_pace();
    if (!others_inside()) forget();
}

int deep_entry_spot(int* x, int* y, int* face) {
    if (floor_now <= 0 || !stack.active) return 0;
    const StationPortal* p = station_map_find_portal(stack.station, PORTAL_GATE, stack.passage, came_side);
    if (!p) return 0;
    *x = p->front_x;
    *y = p->front_y;
    *face = away_from(p->face);
    return 1;
}

void deep_describe(char* out, int size) {
    if (floor_now <= 0) { snprintf(out, (size_t)size, "%s", ""); return; }
    snprintf(out, (size_t)size, "%s, level %d", station_map_deep_style_name(stack.style), floor_now);
}

void deep_after_load(void) {
    for (int who = 0; who < SESSION_PLAYERS; who++) *(int*)session_var_for(who, &floor_now) = 0;
    stack.active = 0;
    stack.made = 0;
    // Nothing left of the floors, nor of the old tunnels: anyone and
    // anything that was out between the districts.
    for (int i = 0; i < foe_count(); ) {
        const Foe* f = foe_get(i);
        int st = f->station;
        int stale = st >= STATION_MAP_DEEP || st == GONE_STATION ||
                    (st >= 0 && st < GEO_STATION_COUNT && station_map_district_at_in(st, f->x, f->y) < 0);
        if (stale) foe_remove(i);
        else i++;
    }
    for (int f = 1; f <= DEEP_FLOORS; f++) scrap_remove_station(deep_map_of(f));
    scrap_remove_outside_districts();
    job_tunnels_closed();
}

/* ---- online (online.c) ---- */

typedef struct { int active, station, passage, style; unsigned seed; int made; } DeepState;

void deep_set_mirror(int on) { mirror = on; made_here = 0; ask_kind = 0; }

size_t deep_state_size(void) { return sizeof(DeepState); }
void deep_state_get(void* out) {
    DeepState d = { stack.active, stack.station, stack.passage, stack.style, stack.seed, stack.made };
    memcpy(out, &d, sizeof(d));
}

void deep_mirror_take(const void* in) {
    DeepState d;
    memcpy(&d, in, sizeof(d));
    if (d.made < 0 || d.made > DEEP_FLOORS) return;
    if (d.active != stack.active || d.seed != stack.seed || d.station != stack.station || d.passage != stack.passage)
        made_here = 0;   // somewhere new: its maps made afresh
    stack.active = d.active;
    stack.station = d.station;
    stack.passage = d.passage;
    stack.style = d.style;
    stack.seed = d.seed;
    stack.made = d.made;
    if (floor_now > 0) make_floors(floor_now);   // where you stand, at least
}

// What a guest's game wants the host to do: 1 open (station, passage), 2 make floors to (a).
int deep_take_ask(int* a, int* b) {
    int k = ask_kind;
    *a = ask_a; *b = ask_b;
    ask_kind = 0;
    return k;
}
int deep_asking(void) { return ask_kind != 0; }

// The host, for a guest: open the way down under (station, passage). 0 if someone's down another.
int deep_host_open(int station, int passage) {
    if (stack.active && (stack.station != station || stack.passage != passage)) {
        if (others_inside()) return 0;
        forget();
    }
    if (!stack.active) {
        tidy_foes();
        stack.active = 1;
        stack.station = station;
        stack.passage = passage;
        stack.style = station_map_deep_style_of(station, passage);
        stack.seed = (unsigned)world.time.minutes * 2654435761u ^ (++uses * 0x85EBCA6Bu) ^
                     (unsigned)(station << 8 ^ passage) * 0xC2B2AE35u;
        stack.made = 0;
    }
    make_floors(1);
    return 1;
}

void deep_host_make(int upto) {
    if (stack.active && upto >= 1 && upto <= DEEP_FLOORS) make_floors(upto);
}

// Whoever stands on `map`: their floor, for who is down there (both ends, for the others).
void deep_set_floor_for(int who, int map) {
    *(int*)session_var_for(who, &floor_now) = floor_of_map(map);
}
