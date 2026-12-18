#include "station_map.h"
#include "people.h"
#include "foe.h"
#include "decor.h"

#include <stdio.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif
#include <stdlib.h>
#include <string.h>

/* How the stations are generated.

   Each station is a row of districts joined by winding maintenance tunnels.
   A district is cut up the way a city grows: a main street runs end to end,
   then each side is divided again and again by narrower alleys until what is
   left are blocks of about a building each (recursive division). Every block
   becomes something: a shop, a home, a storeroom, solid hull, or -- for one
   block on the main street -- the district's little square, where the tram
   stops and the contract board hangs.

   Hull blocks at the edge, and walls that face nothing, are cut away, so a
   district's outline follows its buildings instead of a rectangle. The
   tunnels between districts bend and branch, with dead ends to get lost in.

   Everything comes from a fixed seed, so the same stations appear every run. */

#define MAP_MAX_W      320
#define MAP_MAX_H       48
#define MAX_BUILDINGS   64
#define MAX_DISTRICTS    4
#define MAX_LEAVES      40
#define TUNNEL_GAP      14     // columns between neighbouring districts
#define MIN_BLOCK        7     // smallest block side, walls included
#define MAX_BLOCK       11     // blocks wider than this are divided again
#define LANE_MIN_DEPTH  11     // a block this deep may give its back to a lane
#define FACE_ROWS        2     // a wall's front, under it, where floor is below
#define STREET_ROWS      5     // the main street: its facade, then three to walk
#define ALLEY_ROWS       4     // a lane running east-west: facade, then two
#define WORLD_SEED  0x5eed5u
#define BAY_W           36     // the hangar bay, walls included
#define BAY_H           21
#define PAD_W            5     // a landing pad
#define PAD_D            6
#define BAY_GAP          2     // corridor from the bay to the port's main street

typedef struct {
    unsigned char kind;       // TileKind
    signed char   dest;       // StationDest
    signed char   district;   // -1 in passages and void
    signed char   passage;    // -1 outside passages
    short         building;   // -1 outdoors
    unsigned char face;       // 0, or which row of a wall's front: 1 upper, 2 lower
    // Decor (decor.h): what stands, hangs, lies or sits here, and the room's theme.
    unsigned short prop;      // standing here (TILE_CRATE, or a table, bed or planter's art;
                              // 0 for the dice's), or PROP_COVERED by one to the left
    unsigned short wall;      // hung on a wall's front: on its upper row
    unsigned short decal;     // marked on the deck, or hovering over it
    unsigned short top;       // on the table or counter here
    unsigned char theme;      // Theme of the room; THEME_NONE outdoors
    unsigned char region;     // a floor marking: REGION_MAT or REGION_HAZARD
    unsigned char flip;       // mirrored, by layer: bit DECOR_PROP, DECOR_WALL, ...
    unsigned char nudge[4];   // by layer (DECOR_*): off its tile by quarters, NUDGE_PACK
    unsigned char under;      // what the floor was before something stood on it; 0 floor
} Tile;

typedef struct { int x0, y0, x1, y1; } Rect;

typedef struct {
    int district;
    int x0, y0, x1, y1;       // the district's bounds
    int px0, py0, px1, py1;   // the square
    int street_y0, street_y1; // the main street's rows
    int tram_x, tram_y;       // where you step off the tram; -1 if none
    int board_x, board_y;     // where you stand to read the board; -1 if none
} DistrictLayout;

typedef struct {
    int x0, y0, x1, y1;       // the pad
    int front_x, front_y;     // where you stand to use it
    int toward_dy;            // from there to the pad
} Berth;

// A block left over once the shops and homes have theirs: a back room.
typedef struct {
    Rect r;
    int door_x, door_y, door_dx, door_dy;
} Store;

#define MAX_STORES 48

typedef struct {
    int w, h;
    Tile tiles[MAP_MAX_H][MAP_MAX_W];
    Store stores[MAX_STORES];
    int store_count;
    Berth berths[BERTH_MAX];
    int berth_count;
    unsigned char street[MAP_MAX_H][MAP_MAX_W];   // streets and alleys
    Building buildings[MAX_BUILDINGS];
    int building_count;
    DistrictLayout layout[MAX_DISTRICTS];
    int district_count;
    int passage_count;
    int is_cave;                    // a cave's map (STATION_MAP_CAVE)
    int cursed;                     // ...grown over by something alien
    int cave_exit_x, cave_exit_y;   // its way out: an arch's left column, upper front row
    PersonSpot spots[PERSON_SPOTS_MAX];   // where people keep to, from the layout
    int spot_count;
} StationMap;

static StationMap maps[GEO_STATION_COUNT + 1];   // and a cave's, last
static int current = 0;

static const char* const PASSAGE_NAMES[] = {
    "Service Tunnel", "Cargo Crawlway", "Maintenance Deck"
};

/* Heights by size; widths come from how many buildings a district needs. */
static const int HEIGHTS[] = {
    [DSIZE_OUTPOST] = 25,
    [DSIZE_MEDIUM]  = 27,
    [DSIZE_LARGE]   = 29,
};
static const int FOR_SALE[] = { [DSIZE_OUTPOST] = 1, [DSIZE_MEDIUM] = 1, [DSIZE_LARGE] = 1 };
static const int HOMES[]    = { [DSIZE_OUTPOST] = 2, [DSIZE_MEDIUM] = 4, [DSIZE_LARGE] = 5 };
// Back rooms: storerooms, plant rooms, engine rooms and the like (see decor).
static const int BACKS[]    = { [DSIZE_OUTPOST] = 1, [DSIZE_MEDIUM] = 3, [DSIZE_LARGE] = 4 };

/* ---- a tiny deterministic RNG, so generation never touches rand() ---- */

static unsigned rng;

static int roll(int n) {
    rng = rng * 1103515245u + 12345u;
    return n > 0 ? (int)((rng >> 16) % (unsigned)n) : 0;
}

/* ---- tile access ---- */

static int in_map(const StationMap* m, int x, int y) {
    return x >= 0 && y >= 0 && x < m->w && y < m->h;
}

static Tile* tile_at(StationMap* m, int x, int y) {
    static Tile outside;
    if (!in_map(m, x, y)) {
        outside = (Tile){ .kind = TILE_VOID, .dest = DEST_NONE, .district = -1, .passage = -1, .building = -1 };
        return &outside;
    }
    return &m->tiles[y][x];
}

static const Tile* tile_in(int station, int x, int y) {
    if (station < 0 || station > STATION_MAP_CAVE) station = 0;
    return tile_at(&maps[station], x, y);
}

static void set_kind(StationMap* m, int x, int y, TileKind kind) {
    if (in_map(m, x, y)) m->tiles[y][x].kind = (unsigned char)kind;
}

static int passable_kind(TileKind k) {
    return k == TILE_FLOOR || k == TILE_DOOR;
}

/* Counts the passable tiles reachable from (sx, sy) against all passable
   tiles in scope -- one district, or the whole map if `district` is -2 -- to
   check that a piece of furniture has not walled anything off. */
static int fully_connected(const StationMap* m, int sx, int sy, int district) {
    static unsigned char seen[MAP_MAX_H][MAP_MAX_W];
    static short qx[MAP_MAX_W * MAP_MAX_H], qy[MAP_MAX_W * MAP_MAX_H];
    memset(seen, 0, sizeof(seen));

#define IN_SCOPE(x, y) (district == -2 || m->tiles[y][x].district == district)
    int total = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            if (passable_kind((TileKind)m->tiles[y][x].kind) && IN_SCOPE(x, y)) total++;

    int head = 0, tail = 0;
    qx[tail] = (short)sx; qy[tail] = (short)sy; tail++;
    seen[sy][sx] = 1;
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };

    while (head < tail) {
        int x = qx[head], y = qy[head]; head++;
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (!in_map(m, nx, ny) || seen[ny][nx] || !IN_SCOPE(nx, ny)) continue;
            if (!passable_kind((TileKind)m->tiles[ny][nx].kind)) continue;
            seen[ny][nx] = 1;
            qx[tail] = (short)nx; qy[tail] = (short)ny; tail++;
        }
    }
#undef IN_SCOPE
    return tail == total;
}

// Places a piece of furniture only if everything in scope stays reachable.
static int place_furniture(StationMap* m, int x, int y, TileKind kind,
                           int ax, int ay, int district) {
    if (!in_map(m, x, y) || m->tiles[y][x].kind != TILE_FLOOR) return 0;
    if (x == ax && y == ay) return 0;
    m->tiles[y][x].kind = (unsigned char)kind;
    if (fully_connected(m, ax, ay, district)) return 1;
    m->tiles[y][x].kind = TILE_FLOOR;
    return 0;
}

/* ---- building interiors ----

   Laid out in the building's own frame: u runs across the room, v from the
   back wall (0) toward the door (depth - 1), so one layout serves a door in
   any wall. */

typedef struct {
    StationMap* m;
    Building*   b;
    int ix0, iy0, ix1, iy1;   // interior
    int width, depth;         // along u and v
} Room;

static void room_xy(const Room* r, int u, int v, int* x, int* y) {
    const Building* b = r->b;
    if (b->door_dy > 0)      { *x = r->ix0 + u; *y = r->iy0 + v; }
    else if (b->door_dy < 0) { *x = r->ix0 + u; *y = r->iy1 - v; }
    else if (b->door_dx > 0) { *x = r->ix0 + v; *y = r->iy0 + u; }
    else                     { *x = r->ix1 - v; *y = r->iy0 + u; }
}

static void room_set(const Room* r, int u, int v, TileKind kind) {
    int x, y;
    room_xy(r, u, v, &x, &y);
    set_kind(r->m, x, y, kind);
}

static void room_counter(const Room* r, int u0, int u1, int v) {
    for (int u = u0; u <= u1; u++) {
        int x, y;
        room_xy(r, u, v, &x, &y);
        Tile* t = tile_at(r->m, x, y);
        t->kind = TILE_COUNTER;
        t->dest = (signed char)r->b->dest;
    }
}

static void room_spot(const Room* r, int u, int v, int* x, int* y) { room_xy(r, u, v, x, y); }

// The door's position across the room.
static int room_door_u(const Room* r) {
    const Building* b = r->b;
    return b->door_dy ? b->door_x - r->ix0 : b->door_y - r->iy0;
}

static void furnish(StationMap* m, Building* b, int ax, int ay) {
    // The top rows are the back wall's front, so the room starts below them.
    Room r = { m, b, b->x0 + 1, b->y0 + 1 + FACE_ROWS, b->x1 - 1, b->y1 - 1, 0, 0 };
    int iw = r.ix1 - r.ix0 + 1, ih = r.iy1 - r.iy0 + 1;
    r.width = b->door_dy ? iw : ih;
    r.depth = b->door_dy ? ih : iw;
    int uc = room_door_u(&r);
    int W = r.width, D = r.depth;

    b->keeper_x = b->keeper_y = -1;
    b->arrive_x = b->arrive_y = -1;
    b->bed_count = b->seat_count = 0;

    switch (b->kind) {
        case BUILDING_SHOP:
            if (b->dest == DEST_LOUNGE) {
                // A long bar with a gap at each end, stools, and two tables.
                room_counter(&r, 1, W - 2, 1);
                room_spot(&r, uc, 0, &b->keeper_x, &b->keeper_y);
                room_spot(&r, uc, 2, &b->arrive_x, &b->arrive_y);
                if (uc - 2 >= 0) { room_spot(&r, uc - 2, 2, &b->seat_x[b->seat_count], &b->seat_y[b->seat_count]); b->seat_count++; }
                if (uc + 2 < W)  { room_spot(&r, uc + 2, 2, &b->seat_x[b->seat_count], &b->seat_y[b->seat_count]); b->seat_count++; }
                if (D >= 6) {
                    int tables[2] = { 1, W - 2 };
                    for (int i = 0; i < 2; i++) {
                        room_set(&r, tables[i], 4, TILE_TABLE);
                        int side[2] = { tables[i] - 1, tables[i] + 1 };
                        for (int k = 0; k < 2; k++) {
                            if (side[k] < 0 || side[k] >= W || side[k] == uc) continue;
                            room_spot(&r, side[k], 4, &b->seat_x[b->seat_count], &b->seat_y[b->seat_count]);
                            b->seat_count++;
                        }
                    }
                }
            } else if (b->dest == DEST_HANGAR) {
                // An unstaffed terminal; the bay doors are off to the side.
                room_counter(&r, uc - 1, uc + 1, 1);
                room_spot(&r, uc, 2, &b->arrive_x, &b->arrive_y);
                room_set(&r, 0, 0, TILE_CRATE);
                room_set(&r, W - 1, 0, TILE_CRATE);
                room_set(&r, 0, 1, TILE_CRATE);
            } else {
                int half = (W >= 9) ? 2 : 1;
                room_counter(&r, uc - half, uc + half, 1);
                room_spot(&r, uc, 0, &b->keeper_x, &b->keeper_y);
                room_spot(&r, uc, 2, &b->arrive_x, &b->arrive_y);
                if (D >= 5 && uc != 0)     room_set(&r, 0, D - 1, TILE_PLANTER);
                if (D >= 5 && uc != W - 1) room_set(&r, W - 1, D - 1, TILE_PLANTER);
            }
            break;

        case BUILDING_RESIDENCE: {
            int beds = 2 + roll(2);
            int bed_u[BUILDING_MAX_BEDS] = { 0, W - 1, 2 };
            for (int i = 0; i < beds && i < BUILDING_MAX_BEDS; i++) {
                if (bed_u[i] == uc && D < 3) continue;
                int x, y;
                room_xy(&r, bed_u[i], 0, &x, &y);
                if (!place_furniture(m, x, y, TILE_BED, ax, ay, b->district)) continue;
                b->bed_x[b->bed_count] = x;
                b->bed_y[b->bed_count++] = y;
            }
            int x, y;
            room_xy(&r, W - 1, 2, &x, &y);
            place_furniture(m, x, y, TILE_CRATE, ax, ay, b->district);   // a locker
            if (D >= 5) {
                room_xy(&r, W / 2, 3, &x, &y);
                place_furniture(m, x, y, TILE_TABLE, ax, ay, b->district);
            }
            break;
        }

        case BUILDING_FOR_SALE: {
            int x, y;
            room_xy(&r, W - 1, 0, &x, &y);
            set_kind(m, x, y, TILE_CRATE);   // left behind by the last owner
            break;
        }
    }
}

/* ---- districts ---- */

static Rect leaves[MAX_LEAVES];
static int  leaf_count;

static void carve_street(StationMap* m, int x0, int y0, int x1, int y1) {
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            set_kind(m, x, y, TILE_FLOOR);
            m->street[y][x] = 1;
        }
}

/* Recursive division: split along the longer side with an alley, until the
   pieces are a block each. The first cut is always the main street. */
static void divide(StationMap* m, DistrictLayout* L, Rect r, int depth) {
    int w = r.x1 - r.x0 + 1, h = r.y1 - r.y0 + 1;

    if (depth == 0) {
        int cw = STREET_ROWS;
        int cy = r.y0 + (h - cw) / 2 + roll(3) - 1;
        carve_street(m, r.x0, cy, r.x1, cy + cw - 1);
        L->street_y0 = cy;
        L->street_y1 = cy + cw - 1;
        divide(m, L, (Rect){ r.x0, r.y0, r.x1, cy - 1 }, 1);
        divide(m, L, (Rect){ r.x0, cy + cw, r.x1, r.y1 }, 1);
        return;
    }

    const int cw = 2, ch = ALLEY_ROWS;
    int can_v = w >= 2 * MIN_BLOCK + cw, can_h = h >= 2 * MIN_BLOCK + ch;
    int big = w > MAX_BLOCK || h > MAX_BLOCK;
    if ((!can_v && !can_h) || !big || leaf_count >= MAX_LEAVES - 1) {
        leaves[leaf_count++] = r;
        return;
    }

    int vertical = can_v && (!can_h || w > h || (w == h && roll(2)));
    if (vertical) {
        int cx = r.x0 + MIN_BLOCK + roll(w - 2 * MIN_BLOCK - cw + 1);
        carve_street(m, cx, r.y0, cx + cw - 1, r.y1);
        divide(m, L, (Rect){ r.x0, r.y0, cx - 1, r.y1 }, depth + 1);
        divide(m, L, (Rect){ cx + cw, r.y0, r.x1, r.y1 }, depth + 1);
    } else {
        int cy = r.y0 + MIN_BLOCK + roll(h - 2 * MIN_BLOCK - ch + 1);
        carve_street(m, r.x0, cy, r.x1, cy + ch - 1);
        divide(m, L, (Rect){ r.x0, r.y0, r.x1, cy - 1 }, depth + 1);
        divide(m, L, (Rect){ r.x0, cy + ch, r.x1, r.y1 }, depth + 1);
    }
}

static int is_street(const StationMap* m, int x, int y) {
    return in_map(m, x, y) && m->street[y][x];
}

/* The door: the middle of a side that faces a street, the main street if it
   can, top or bottom before the ends. Returns 0 if the block faces nothing. */
static int pick_door(const StationMap* m, const DistrictLayout* L, const Rect* b,
                     int* dx, int* dy) {
    int mx = (b->x0 + b->x1) / 2, my = (b->y0 + b->y1) / 2;
    struct { int dx, dy, ox, oy; } sides[4] = {
        { 0,  1, mx, b->y1 + 1 }, { 0, -1, mx, b->y0 - 1 },
        { 1,  0, b->x1 + 1, my }, { -1, 0, b->x0 - 1, my },
    };
    int best = -1, best_score = -1;
    for (int i = 0; i < 4; i++) {
        if (!is_street(m, sides[i].ox, sides[i].oy)) continue;
        int main_street = sides[i].oy >= L->street_y0 && sides[i].oy <= L->street_y1;
        int score = main_street * 4 + (sides[i].dy != 0) * 2 + roll(2);
        if (score > best_score) { best_score = score; best = i; }
    }
    if (best < 0) return 0;
    *dx = sides[best].dx;
    *dy = sides[best].dy;
    return 1;
}

static int touches_main_street(const DistrictLayout* L, const Rect* r) {
    return r->y1 + 1 == L->street_y0 || r->y0 - 1 == L->street_y1;
}

static int touches_edge(const DistrictLayout* L, const Rect* r) {
    return r->x0 <= L->x0 + 1 || r->x1 >= L->x1 - 1 || r->y0 <= L->y0 + 1 || r->y1 >= L->y1 - 1;
}

// Room inside, across the door wall and from back to front.
static void inner_size(const Rect* r, int dx, int dy, int* across, int* deep) {
    (void)dx;
    int iw = r->x1 - r->x0 - 1, ih = r->y1 - r->y0 - 1 - FACE_ROWS;
    *across = dy ? iw : ih;
    *deep   = dy ? ih : iw;
}

static int fits(StationDest dest, BuildingKind kind, int across, int deep) {
    if (kind == BUILDING_SHOP && dest == DEST_LOUNGE) return across >= 7 && deep >= 5;
    if (kind == BUILDING_SHOP) return across >= 5 && deep >= 4;
    return across >= 4 && deep >= 3;
}

static void wall_block(StationMap* m, const Rect* r, short building, int district) {
    for (int y = r->y0; y <= r->y1; y++)
        for (int x = r->x0; x <= r->x1; x++) {
            Tile* t = tile_at(m, x, y);
            int edge = (x == r->x0 || x == r->x1 || y == r->y0 || y == r->y1);
            t->kind = edge ? TILE_WALL : TILE_FLOOR;
            t->building = edge ? -1 : building;
            t->district = (signed char)district;
        }
}

static void put_door(StationMap* m, const Rect* r, int dx, int dy, int* x, int* y, short building) {
    *x = dy ? (r->x0 + r->x1) / 2 : (dx > 0 ? r->x1 : r->x0);
    *y = dy ? (dy > 0 ? r->y1 : r->y0) : (r->y0 + r->y1) / 2;
    Tile* t = tile_at(m, *x, *y);
    t->kind = TILE_DOOR;
    t->building = building;
}

static int district_width(int district) {
    const DistrictDef* def = geo_district(district);
    int needed = 1;   // the square
    for (int d = 0; d < DEST_COUNT; d++)
        if (d != DEST_TRAM && d != DEST_MISSIONS && d != DEST_HANGAR &&
            geo_district_has(district, (StationDest)d)) needed++;
    needed += FOR_SALE[def->size] + HOMES[def->size] + BACKS[def->size];
    int per_side = (needed + 1) / 2;
    return per_side * (MAX_BLOCK - 1) + 2;
}

/* The square: the free block on the main street nearest the middle, opened
   up into the street. Returns its block, or -1. */
static int make_square(StationMap* m, DistrictLayout* L, int used[]) {
    int square = -1, mid = (L->x0 + L->x1) / 2, best = 1 << 30;
    for (int i = 0; i < leaf_count; i++) {
        if (used[i] || !touches_main_street(L, &leaves[i])) continue;
        int cx = (leaves[i].x0 + leaves[i].x1) / 2;
        int d = (cx - mid) * (cx - mid);
        if (d < best) { best = d; square = i; }
    }
    if (square < 0) return -1;
    used[square] = 2;
    const Rect* s = &leaves[square];
    for (int y = s->y0; y <= s->y1; y++)
        for (int x = s->x0; x <= s->x1; x++) {
            set_kind(m, x, y, TILE_FLOOR);
            m->street[y][x] = 1;
        }
    L->px0 = s->x0; L->py0 = s->y0; L->px1 = s->x1; L->py1 = s->y1;
    return square;
}

static void build_district(StationMap* m, DistrictLayout* L) {
    int district = L->district;
    const DistrictDef* def = geo_district(district);

    // Solid wall first; the streets are carved out of it.
    for (int y = L->y0; y <= L->y1; y++)
        for (int x = L->x0; x <= L->x1; x++) {
            Tile* t = tile_at(m, x, y);
            t->kind = TILE_WALL;
            t->district = (signed char)district;
        }

    leaf_count = 0;
    divide(m, L, (Rect){ L->x0 + 1, L->y0 + 1, L->x1 - 1, L->y1 - 1 }, 0);

    // Every block gets a door side; ones facing no street can only be hull.
    int door_dx[MAX_LEAVES], door_dy[MAX_LEAVES], used[MAX_LEAVES];
    for (int i = 0; i < leaf_count; i++) {
        used[i] = 0;
        if (!pick_door(m, L, &leaves[i], &door_dx[i], &door_dy[i])) used[i] = 3;
    }

    /* Back lanes: a deep block may give up its back two rows to a lane, so
       the alleys either side join up behind it. Only blocks whose back is the
       district's edge, so a lane never cuts a neighbour in half. */
    for (int i = 0; i < leaf_count; i++) {
        if (used[i] || door_dy[i] == 0 || roll(3) == 0) continue;
        Rect* r = &leaves[i];
        int h = r->y1 - r->y0 + 1;
        if (h < LANE_MIN_DEPTH) continue;
        if (door_dy[i] > 0 && r->y0 <= L->y0 + 1) {          // door below, back on top
            carve_street(m, r->x0, r->y0, r->x1, r->y0 + ALLEY_ROWS - 1);
            r->y0 += ALLEY_ROWS;
        } else if (door_dy[i] < 0 && r->y1 >= L->y1 - 1) {   // door above, back below
            carve_street(m, r->x0, r->y1 - ALLEY_ROWS + 1, r->x1, r->y1);
            r->y1 -= ALLEY_ROWS;
        }
    }

    // The square comes first where the tram and the board need it; an
    // outpost has neither, so its shops get the pick of the blocks.
    int mid = (L->x0 + L->x1) / 2;
    int square = -1;
    int needs_square = geo_district_has(district, DEST_TRAM) || geo_district_has(district, DEST_MISSIONS);
    if (needs_square) square = make_square(m, L, used);

    // What has to fit: shops, biggest needs first, then homes.
    StationDest shops[DEST_COUNT];
    int shop_count = 0;
    if (geo_district_has(district, DEST_LOUNGE)) shops[shop_count++] = DEST_LOUNGE;
    for (int d = 0; d < DEST_COUNT; d++)
        if (d != DEST_TRAM && d != DEST_MISSIONS && d != DEST_LOUNGE && d != DEST_HANGAR &&
            geo_district_has(district, (StationDest)d))
            shops[shop_count++] = (StationDest)d;

    int want = shop_count + FOR_SALE[def->size] + HOMES[def->size];
    int backs = 0;
    for (int n = 0; n < want + 8 && m->building_count < MAX_BUILDINGS; n++) {
        BuildingKind kind = n < shop_count ? BUILDING_SHOP
                          : n < shop_count + FOR_SALE[def->size] ? BUILDING_FOR_SALE
                          : BUILDING_RESIDENCE;
        StationDest dest = n < shop_count ? shops[n] : DEST_NONE;

        // The roomiest free block that fits; shops prefer the main street.
        int pick = -1, pick_score = -1;
        for (int i = 0; i < leaf_count; i++) {
            if (used[i]) continue;
            int across, deep;
            inner_size(&leaves[i], door_dx[i], door_dy[i], &across, &deep);
            if (!fits(dest, kind, across, deep)) continue;
            int score = across * deep + (kind == BUILDING_SHOP && touches_main_street(L, &leaves[i])) * 200;
            if (score > pick_score) { pick_score = score; pick = i; }
        }
        if (pick < 0) break;
        // Past what is needed, a spare block at the edge stays solid hull now
        // and then, so the district's outline is not a plain rectangle.
        // The first spare blocks are back rooms; any after that, more homes.
        if (n >= want && backs < BACKS[def->size]) {
            used[pick] = 5;
            backs++;
            continue;
        }
        if (n >= want && touches_edge(L, &leaves[pick]) && roll(2) == 0) {
            used[pick] = 3;
            continue;
        }
        used[pick] = 1;

        short index = (short)m->building_count;
        Building* b = &m->buildings[m->building_count++];
        memset(b, 0, sizeof(*b));
        b->kind = kind;
        b->dest = dest;
        b->district = district;
        b->x0 = leaves[pick].x0; b->y0 = leaves[pick].y0;
        b->x1 = leaves[pick].x1; b->y1 = leaves[pick].y1;
        b->door_dx = door_dx[pick];
        b->door_dy = door_dy[pick];
        wall_block(m, &leaves[pick], index, district);
        put_door(m, &leaves[pick], b->door_dx, b->door_dy, &b->door_x, &b->door_y, index);
    }

    if (!needs_square) square = make_square(m, L, used);

    // Leftovers: storerooms with a door and some crates, or solid hull.
    for (int i = 0; i < leaf_count; i++) {
        if (used[i] && used[i] != 5) continue;
        if (!used[i] && touches_edge(L, &leaves[i]) && roll(3) == 0) continue;   // stays wall
        wall_block(m, &leaves[i], -1, district);
        int x, y;
        put_door(m, &leaves[i], door_dx[i], door_dy[i], &x, &y, -1);
        tile_at(m, x, y)->building = -1;
        used[i] = 4;
        if (m->store_count < MAX_STORES)
            m->stores[m->store_count++] = (Store){ leaves[i], x, y, door_dx[i], door_dy[i] };
    }

    // The square's furniture: the tram stop and the contract board along
    // the side away from the street, a planter or two.
    L->tram_x = L->tram_y = -1;
    L->board_x = L->board_y = -1;
    if (square >= 0) {
        int above = L->py1 + 1 == L->street_y0;     // the square sits above the street
        int back = above ? L->py0 + FACE_ROWS : L->py1;   // below the wall's front
        int toward = above ? 1 : -1;
        int has_tram = geo_district_has(district, DEST_TRAM);
        int has_board = geo_district_has(district, DEST_MISSIONS);

        if (has_tram) {
            int x = has_board ? L->px0 + 1 : (L->px0 + L->px1) / 2;
            for (int k = 0; k < 2; k++) {
                Tile* t = tile_at(m, x + k, back);
                t->kind = TILE_COUNTER;
                t->dest = DEST_TRAM;
            }
            L->tram_x = x;
            L->tram_y = back + toward;
        }
        if (has_board) {
            int x = has_tram ? L->px1 - 2 : (L->px0 + L->px1) / 2;
            for (int k = 0; k < 2; k++) {
                Tile* t = tile_at(m, x + k, back);
                t->kind = TILE_BOARD;
                t->dest = DEST_MISSIONS;
            }
            L->board_x = x;
            L->board_y = back + toward;
        }
    }

    // Furnish now the walls are up. Rooms are checked against the district,
    // from a point on the main street.
    int ax = mid, ay = L->street_y0 + FACE_ROWS + 1;
    for (int b = 0; b < m->building_count; b++)
        if (m->buildings[b].district == district) furnish(m, &m->buildings[b], ax, ay);

    // Storerooms get crates; the square gets planters in its corners.
    for (int i = 0; i < leaf_count; i++) {
        if (used[i] != 4) continue;
        const Rect* r = &leaves[i];
        for (int n = 0; n < 4; n++) {
            int x = r->x0 + 1 + roll(r->x1 - r->x0 - 1);
            int y = r->y0 + 1 + roll(r->y1 - r->y0 - 1);
            place_furniture(m, x, y, TILE_CRATE, ax, ay, district);
        }
    }
    if (square >= 0) {
        int corners[4][2] = { { L->px0, L->py0 }, { L->px1, L->py0 }, { L->px0, L->py1 }, { L->px1, L->py1 } };
        for (int k = 0; k < 4; k++)
            if (!is_street(m, corners[k][0] + (corners[k][0] == L->px0 ? -1 : 1), corners[k][1]) || roll(2))
                place_furniture(m, corners[k][0], corners[k][1], TILE_PLANTER, ax, ay, district);
    }
}

/* ---- the hangar bay ---- */

/* A big room west of the port district, opening onto its main street: pads
   along the top and bottom walls, an aisle down the middle, and the dock
   terminal by the way in. */
static void build_bay(StationMap* m, const DistrictLayout* L) {
    int street = L->street_y0 + FACE_ROWS + 1;   // the middle row you walk on
    int y0 = street - BAY_H / 2;
    if (y0 < 1) y0 = 1;
    if (y0 + BAY_H - 1 > m->h - 2) y0 = m->h - 1 - BAY_H;
    Rect bay = { 1, y0, BAY_W, y0 + BAY_H - 1 };

    short index = (short)m->building_count++;
    Building* b = &m->buildings[index];
    memset(b, 0, sizeof(*b));
    b->kind = BUILDING_SHOP;
    b->dest = DEST_HANGAR;
    b->district = L->district;
    b->x0 = bay.x0; b->y0 = bay.y0; b->x1 = bay.x1; b->y1 = bay.y1;
    b->keeper_x = b->keeper_y = -1;
    wall_block(m, &bay, index, L->district);

    // The way in: three wide, straight off the main street.
    for (int y = L->street_y0; y <= L->street_y1; y++) {
        for (int x = bay.x1; x <= L->x0; x++) {
            Tile* t = tile_at(m, x, y);
            // The street's facade rows stay wall in the bay's own wall.
            int doorway = x == bay.x1 && y >= L->street_y0 + FACE_ROWS;
            if (x == bay.x1 && !doorway) continue;
            t->kind = doorway ? TILE_DOOR : TILE_FLOOR;
            t->district = (signed char)L->district;
            t->building = doorway ? index : -1;
            m->street[y][x] = !doorway;
        }
    }
    b->door_x = bay.x1; b->door_y = street; b->door_dx = 1; b->door_dy = 0;

    // Pads along both long walls, the aisle between them.
    int ix0 = bay.x0 + 1, iy0 = bay.y0 + 1, iy1 = bay.y1 - 1;
    m->berth_count = 0;
    for (int side = 0; side < 2; side++)
        for (int i = 0; i < BERTH_MAX / 2; i++) {
            Berth* p = &m->berths[m->berth_count++];
            p->x0 = ix0 + 1 + i * (PAD_W + 1);
            p->x1 = p->x0 + PAD_W - 1;
            p->y0 = side == 0 ? iy0 + FACE_ROWS : iy1 - PAD_D + 1;
            p->y1 = p->y0 + PAD_D - 1;
            p->front_x = (p->x0 + p->x1) / 2;
            p->front_y = side == 0 ? p->y1 + 1 : p->y0 - 1;
            p->toward_dy = side == 0 ? -1 : 1;
            // The pad, and the plating between it and the next one, so a
            // big ship can sit across two.
            int xend = (i < BERTH_MAX / 2 - 1) ? p->x1 + 1 : p->x1;
            for (int y = p->y0; y <= p->y1; y++)
                for (int x = p->x0; x <= xend; x++) set_kind(m, x, y, TILE_PAD);
        }

    // The dock terminal, against the top wall near the way in.
    int tx = bay.x1 - 3, ty = iy0 + FACE_ROWS;
    for (int x = tx; x <= tx + 1; x++) {
        Tile* t = tile_at(m, x, ty);
        t->kind = TILE_COUNTER;
        t->dest = DEST_HANGAR;
    }
    b->arrive_x = tx; b->arrive_y = ty + 1;
    set_kind(m, bay.x1 - 1, iy1, TILE_CRATE);
    set_kind(m, bay.x1 - 2, iy1, TILE_CRATE);
    set_kind(m, bay.x1 - 1, iy1 - 1, TILE_CRATE);
}

int station_map_berth_count(void) { return maps[current].berth_count; }

int station_map_berth_at(int x, int y) {
    const StationMap* m = &maps[current];
    for (int i = 0; i < m->berth_count; i++) {
        const Berth* p = &m->berths[i];
        if (x >= p->x0 && x <= p->x1 && y >= p->y0 && y <= p->y1) return i;
    }
    return -1;
}

void station_map_berth_rect(int berth, int* x0, int* y0, int* x1, int* y1) {
    const Berth* p = &maps[current].berths[berth];
    *x0 = p->x0; *y0 = p->y0; *x1 = p->x1; *y1 = p->y1;
}

void station_map_berth_front(int berth, int* x, int* y, int* toward_dy) {
    const Berth* p = &maps[current].berths[berth];
    *x = p->front_x; *y = p->front_y; *toward_dy = p->toward_dy;
}

/* ---- tunnels ---- */

static void carve_tunnel(StationMap* m, int x0, int y0, int x1, int y1, int passage) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Tile* t = tile_at(m, x, y);
            if (t->kind != TILE_VOID && t->passage < 0) continue;   // never into a district
            t->kind = TILE_FLOOR;
            t->passage = (signed char)passage;
        }
}

static int void_box(const StationMap* m, int x0, int y0, int x1, int y1) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    for (int y = y0 - 1; y <= y1 + 1; y++)
        for (int x = x0 - 1; x <= x1 + 1; x++)
            if (!in_map(m, x, y) || m->tiles[y][x].kind != TILE_VOID) return 0;
    return 1;
}

/* A two-wide tunnel from one district's east exit to the next one's west
   exit: out, up or down, across, back to the far exit's row, and in. Then a
   dead-end spur or two off the sides. */
static void build_tunnel(StationMap* m, const DistrictLayout* a, const DistrictLayout* b, int passage) {
    // Out along the two rows below the street's facade.
    int ya = a->street_y0 + FACE_ROWS, yb = b->street_y0 + FACE_ROWS;
    int sx = a->x1 + 1, ex = b->x0 - 1;

    // Open both exits.
    for (int k = 0; k < 2; k++) {
        set_kind(m, a->x1, ya + k, TILE_DOOR);
        set_kind(m, b->x0, yb + k, TILE_DOOR);
    }

    int gap = ex - sx + 1;
    int bend1 = sx + 2 + roll(gap / 3);
    int bend2 = ex - 3 - roll(gap / 3);
    if (bend2 < bend1 + 3) bend2 = bend1 + 3;
    int ymid = 2 + FACE_ROWS + roll(m->h - 6 - FACE_ROWS);

    // Each run east-west is carved two rows taller, for its wall's front.
    carve_tunnel(m, sx, ya - FACE_ROWS, bend1 + 1, ya + 1, passage);
    carve_tunnel(m, bend1, ya, bend1 + 1, ymid, passage);
    carve_tunnel(m, bend1, ymid - FACE_ROWS, bend2 + 1, ymid + 1, passage);
    carve_tunnel(m, bend2, ymid, bend2 + 1, yb, passage);
    carve_tunnel(m, bend2, yb - FACE_ROWS, ex, yb + 1, passage);

    // Dead ends: short spurs off the tunnel into empty space.
    for (int n = 0; n < 6; n++) {
        int x = sx + roll(gap), y = 1 + roll(m->h - 2);
        if (!in_map(m, x, y) || m->tiles[y][x].passage != passage) continue;
        static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
        int k = roll(4), len = 3 + roll(4);
        int x0 = x + DX[k] * 2, y0 = y + DY[k] * 2;
        int x1 = x + DX[k] * (len + 1) + (DY[k] ? 1 : 0);
        int y1 = y + DY[k] * (len + 1) + (DX[k] ? 1 : 0);
        if (!void_box(m, x0, y0, x1, y1)) continue;
        carve_tunnel(m, x + DX[k], y + DY[k], x1, y1, passage);
    }
}

/* The fronts of walls: the two rows under any wall with floor below it.
   A door in such a wall leads through them as a doorway. Done once the walls
   are final; the layout leaves room for them everywhere you need to walk. */
static int content_kind(TileKind k) {
    return k != TILE_VOID && k != TILE_WALL && k != TILE_FACE;
}

static void add_faces(StationMap* m) {
    for (int y = 0; y + 1 < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            TileKind k = (TileKind)m->tiles[y][x].kind;
            if (!content_kind((TileKind)m->tiles[y + 1][x].kind)) continue;
            int doorway;
            if (k == TILE_WALL) doorway = 0;
            else if (k == TILE_DOOR &&
                     (m->tiles[y][x - 1].kind == TILE_WALL || m->tiles[y][x + 1].kind == TILE_WALL) &&
                     !(m->tiles[y][x - 1].kind == TILE_DOOR || m->tiles[y][x + 1].kind == TILE_DOOR))
                doorway = 1;   // a door in an east-west wall
            else continue;
            for (int r = 1; r <= FACE_ROWS && y + r < m->h; r++) {
                Tile* t = &m->tiles[y + r][x];
                TileKind under = (TileKind)t->kind;
                if (under == TILE_WALL || under == TILE_VOID || under == TILE_FACE) break;
                if (under == TILE_COUNTER || under == TILE_BOARD || under == TILE_PAD) break;
                if (doorway || under == TILE_DOOR) {
                    t->kind = TILE_DOOR;   // walk through the wall's front
                } else {
                    t->kind = TILE_FACE;
                    t->dest = DEST_NONE;
                }
                t->face = (unsigned char)r;
            }
        }
}

int station_map_prop(int x, int y)      { return tile_in(current, x, y)->prop; }
int station_map_wall_prop(int x, int y) { return tile_in(current, x, y)->wall; }
int station_map_decal(int x, int y)     { return tile_in(current, x, y)->decal; }
int station_map_top(int x, int y)       { return tile_in(current, x, y)->top; }
int station_map_theme(int x, int y)     { return tile_in(current, x, y)->theme; }
int station_map_region(int x, int y)    { return tile_in(current, x, y)->region; }

int station_map_face_row(int x, int y) {
    const Tile* t = tile_in(current, x, y);
    return t->face;
}

/* Walls only where they face something; solid hull that faces nothing is
   cut away, and every floor gets a wall round it. */
static void finish_walls(StationMap* m) {
    static unsigned char content[MAP_MAX_H][MAP_MAX_W];
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            TileKind k = (TileKind)m->tiles[y][x].kind;
            content[y][x] = (k != TILE_VOID && k != TILE_WALL);
        }
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            Tile* t = &m->tiles[y][x];
            if (t->kind != TILE_WALL && t->kind != TILE_VOID) continue;
            int near = 0;
            for (int dy = -1; dy <= 1 && !near; dy++)
                for (int dx = -1; dx <= 1 && !near; dx++)
                    if (in_map(m, x + dx, y + dy) && content[y + dy][x + dx]) near = 1;
            t->kind = near ? TILE_WALL : TILE_VOID;
            if (!near) t->building = -1;
        }
}

/* ---- decor ----

   Once the walls are final, every room is filled from its theme (decor.h):
   pieces along the walls, something standing free where there is space,
   things hung on the walls, marks on the deck and odds and ends on the
   tables. Nothing goes where someone has to stand or walk through, and no
   piece is kept if it would cut anything off. */

static unsigned char reserved[MAP_MAX_H][MAP_MAX_W];
static int back_rooms_made;   // across the stations, so every kind turns up

static void reserve(const StationMap* m, int x, int y) {
    if (in_map(m, x, y)) reserved[y][x] = 1;
}

static void reserve_around(const StationMap* m, int x, int y) {
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) reserve(m, x + dx, y + dy);
}

// Every doorway with room either side, every counter's customer and keeper,
// every seat, every pad's front, the tram stops and the boards.
static void find_reserved(const StationMap* m) {
    memset(reserved, 0, sizeof(reserved));
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            TileKind k = (TileKind)m->tiles[y][x].kind;
            if (k == TILE_DOOR) {
                reserve_around(m, x, y);
                // Two more steps straight out, either way, through any wall front.
                for (int d = -3; d <= 3; d++) reserve(m, x, y + d);
            }
            // Round the counters and boards: the way behind a counter is
            // only open at its ends, and its keeper stands in it.
            if (k == TILE_COUNTER || k == TILE_BOARD) reserve_around(m, x, y);
        }
    for (int b = 0; b < m->building_count; b++) {
        const Building* bd = &m->buildings[b];
        if (bd->arrive_x >= 0) reserve_around(m, bd->arrive_x, bd->arrive_y);
        if (bd->keeper_x >= 0) reserve_around(m, bd->keeper_x, bd->keeper_y);
        for (int i = 0; i < bd->seat_count; i++) reserve_around(m, bd->seat_x[i], bd->seat_y[i]);
        for (int i = 0; i < bd->bed_count; i++) reserve_around(m, bd->bed_x[i], bd->bed_y[i]);
        // In and out of the door, a few steps each way.
        for (int k = -3; k <= 3; k++) reserve(m, bd->door_x + bd->door_dx * k, bd->door_y + bd->door_dy * k);
    }
    for (int i = 0; i < m->berth_count; i++) reserve_around(m, m->berths[i].front_x, m->berths[i].front_y);
    for (int i = 0; i < m->district_count; i++) {
        const DistrictLayout* L = &m->layout[i];
        if (L->tram_x >= 0)  reserve_around(m, L->tram_x, L->tram_y);
        if (L->board_x >= 0) reserve_around(m, L->board_x, L->board_y);
    }
}

typedef struct { int x0, y0, x1, y1; } Area;   // floor, inclusive

static int in_area(const Area* a, int x, int y) {
    return x >= a->x0 && x <= a->x1 && y >= a->y0 && y <= a->y1;
}

static int free_floor(const StationMap* m, int x, int y) {
    return in_map(m, x, y) && m->tiles[y][x].kind == TILE_FLOOR && !reserved[y][x] &&
           !m->tiles[y][x].prop;
}

static int against_wall(const StationMap* m, int x, int y) {
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    for (int k = 0; k < 4; k++) {
        TileKind n = (TileKind)tile_at((StationMap*)m, x + DX[k], y + DY[k])->kind;
        if (n == TILE_WALL || n == TILE_FACE || n == TILE_VOID) return 1;
    }
    return 0;
}

/* Stands prop `id` with its left end at (x, y), if the deck is free under all
   of it and everything in scope stays reachable from (ax, ay). */
static int place_prop(StationMap* m, int id, int x, int y, const Area* within,
                      int ax, int ay, int scope) {
    int tw = decor_tiles_wide(id);
    for (int k = 0; k < tw; k++)
        if ((within && !in_area(within, x + k, y)) || !free_floor(m, x + k, y)) return 0;
    for (int k = 0; k < tw; k++) {
        Tile* t = &m->tiles[y][x + k];
        t->kind = TILE_CRATE;
        t->prop = (unsigned short)(k ? PROP_COVERED : id);
    }
    if (fully_connected(m, ax, ay, scope)) return 1;
    for (int k = 0; k < tw; k++) {
        Tile* t = &m->tiles[y][x + k];
        t->kind = TILE_FLOOR;
        t->prop = 0;
    }
    return 0;
}

/* How a piece is turned, kept in the tile's `flip` byte: a mirror bit for
   each layer, and quarter turns for marks on the deck (bits 4-5) and for
   pieces on the walls (bits 6-7). Things that stand up only mirror. */
static int get_orient(const Tile* t, int layer) {
    int o = (t->flip >> layer) & 1;
    if (layer == DECOR_DECAL) o |= ((t->flip >> 4) & 3) << 1;
    if (layer == DECOR_WALL)  o |= ((t->flip >> 6) & 3) << 1;
    return o;
}

static void set_orient(Tile* t, int layer, int o) {
    unsigned f = (t->flip & ~(1u << layer)) | ((unsigned)(o & 1) << layer);
    if (layer == DECOR_DECAL) f = (f & ~0x30u) | ((unsigned)ORIENT_TURNS(o) << 4);
    if (layer == DECOR_WALL)  f = (f & ~0xC0u) | ((unsigned)ORIENT_TURNS(o) << 6);
    t->flip = (unsigned char)f;
}

// A wall piece wider than a tile, as it is turned, needs its neighbours too.
static int wall_reach(int id, int orient) {
    const PropDef* p = decor_prop(id);
    if (!p) return 0;
    int w = (ORIENT_TURNS(orient) & 1) ? p->h : p->w;
    return w > 18 ? 1 : 0;
}

// Hangs prop `id`, turned to `orient`, on the wall front whose upper row is at (x, y).
static int hang_turned(StationMap* m, int id, int orient, int x, int y) {
    const PropDef* p = decor_prop(id);
    if (!p) return 0;
    int reach = wall_reach(id, orient);   // a wide piece needs its neighbours clear too
    for (int dx = -reach; dx <= reach; dx++) {
        if (!in_map(m, x + dx, y + 1)) return 0;
        const Tile* up = &m->tiles[y][x + dx];
        const Tile* low = &m->tiles[y + 1][x + dx];
        if (up->kind != TILE_FACE || up->face != 1 || low->kind != TILE_FACE || up->wall) return 0;
    }
    // Clear of doorways, whose sides carry their door and placard.
    for (int dx = -1 - reach; dx <= 1 + reach; dx++)
        if (tile_at(m, x + dx, y)->kind == TILE_DOOR || tile_at(m, x + dx, y + 1)->kind == TILE_DOOR) return 0;
    m->tiles[y][x].wall = (unsigned short)id;
    for (int dx = -reach; dx <= reach; dx++)
        if (dx) m->tiles[y][x + dx].wall = PROP_COVERED;
    return 1;
}

static int hang(StationMap* m, int id, int x, int y) { return hang_turned(m, id, 0, x, y); }

// The next wall piece in the deal that fits at (x, y), if any of a few does.
static int deal(Theme theme, ThemeList list);
static int hang_dealt(StationMap* m, Theme theme, int x, int y) {
    for (int k = 0; k < 4; k++)
        if (hang(m, deal(theme, LIST_WALL), x, y)) return 1;
    return 0;
}

static void shuffle(int* xs, int* ys, int n) {
    for (int i = n - 1; i > 0; i--) {
        int j = roll(i + 1);
        int tx = xs[i], ty = ys[i];
        xs[i] = xs[j]; ys[i] = ys[j];
        xs[j] = tx; ys[j] = ty;
    }
}

/* Pieces are dealt from each theme's lists in turn, round every room of
   that theme on the station, so a station shows the whole list before it
   repeats anything. */
static int dealt[THEME_COUNT][LIST_KINDS];

static int deal(Theme theme, ThemeList list) {
    int n = decor_theme_list_size(theme, list);
    if (!n) return 0;
    return decor_theme_pick(theme, list, (unsigned)(dealt[theme][list]++ % n));
}

#define SPOTS_MAX 2048
static int spot_x[SPOTS_MAX], spot_y[SPOTS_MAX];

/* Fills one room (or a stretch of street, or tunnel) from its theme. `spots`
   is where edge pieces may go; anything in `area` may be marked. */
static void furnish_theme(StationMap* m, Theme theme, const Area* area, int n, int ax, int ay, int scope) {
    shuffle(spot_x, spot_y, n);
    int want = n * decor_theme_density(theme) / 100;
    if (want < 1 && n > 0 && decor_theme_density(theme) >= 40) want = 1;
    // Piece by piece: the next in the deal goes to the first spot it fits,
    // so a long console gets a long stretch of wall.
    int choices = decor_theme_list_size(theme, LIST_EDGE);
    int misses = 0;
    for (int placed = 0; placed < want && misses < choices; ) {
        int id = deal(theme, LIST_EDGE);
        int done = 0;
        for (int i = 0; i < n && !done; i++)
            done = id && place_prop(m, id, spot_x[i], spot_y[i], area, ax, ay, scope);
        if (done) { placed++; misses = 0; } else misses++;
    }

    if (!area) return;
    int w = area->x1 - area->x0 + 1, h = area->y1 - area->y0 + 1;

    // A centrepiece or two, where the room is big enough to walk round one:
    // the first spot from the middle out with clear deck all round.
    if (decor_theme_list_size(theme, LIST_MIDDLE) && w >= 5 && h >= 4) {
        int tries = (w * h >= 40) ? 2 : 1;
        for (int t = 0; t < tries; t++) {
            int id = deal(theme, LIST_MIDDLE);
            int tw = decor_tiles_wide(id), done = 0;
            int cx = (area->x0 + area->x1 - tw + 1) / 2, cy = (area->y0 + area->y1) / 2;
            for (int r = 0; r <= w + h && !done; r++)
                for (int y = cy - r; y <= cy + r && !done; y++)
                    for (int x = cx - r; x <= cx + r && !done; x++) {
                        if (abs(x - cx) != r && abs(y - cy) != r) continue;   // the ring only
                        int open = 1;
                        for (int dy = -1; dy <= 1 && open; dy++)
                            for (int dx = -1; dx <= tw && open; dx++) {
                                const Tile* n = tile_at(m, x + dx, y + dy);
                                if (n->kind != TILE_FLOOR || n->prop) open = 0;
                            }
                        if (open) done = place_prop(m, id, x, y, area, ax, ay, scope);
                    }
            // No floor to stand it out on: against a wall, then.
            for (int i = 0; i < n && !done; i++)
                done = place_prop(m, id, spot_x[i], spot_y[i], area, ax, ay, scope);
        }
    }

    // Marks on the deck.
    int decals = decor_theme_list_size(theme, LIST_DECAL) ? 1 + w * h / 24 : 0;
    for (int i = 0; i < decals; i++) {
        int x = area->x0 + roll(w), y = area->y0 + roll(h);
        Tile* t = tile_at(m, x, y);
        if (t->kind != TILE_FLOOR || t->decal) continue;
        t->decal = (unsigned short)deal(theme, LIST_DECAL);
    }

    // Odds and ends on the tables, counters and benches.
    for (int y = area->y0; y <= area->y1; y++)
        for (int x = area->x0; x <= area->x1; x++) {
            Tile* t = tile_at(m, x, y);
            int surface = t->kind == TILE_TABLE ||
                          (t->kind == TILE_COUNTER && t->dest != DEST_HANGAR && t->dest != DEST_TRAM);
            const PropDef* p = decor_prop(t->prop);
            if (p && (!strcmp(p->name, "lab_bench") || !strcmp(p->name, "tool_bench") ||
                      !strcmp(p->name, "kitchen_counter") || !strcmp(p->name, "table_mess_empty") ||
                      !strcmp(p->name, "coffee_table") || !strcmp(p->name, "desk_small")))
                surface = 1;
            if (surface && roll(2) == 0)
                t->top = (unsigned short)deal(theme, LIST_TOP);
        }
}

// The wall fronts along the top of an area, for hanging things on.
static void hang_theme(StationMap* m, Theme theme, int x0, int x1, int y, int percent) {
    if (!decor_theme_list_size(theme, LIST_WALL)) return;
    for (int x = x0; x <= x1; x++) {
        if (roll(100) >= percent) continue;
        hang_dealt(m, theme, x, y);
    }
}

/* Every room dressed, so a last pass can find a home for anything the dice
   left out. */
typedef struct { Theme theme; Area a; int wall_y, ax, ay, scope; } Dressed;
#define DRESSED_MAX 160
static Dressed dressed[DRESSED_MAX];
static int dressed_count;

static void remember_room(Theme theme, const Area* a, int wall_y, int ax, int ay, int scope) {
    if (dressed_count < DRESSED_MAX)
        dressed[dressed_count++] = (Dressed){ theme, *a, wall_y, ax, ay, scope };
}

static int placed_anywhere(const StationMap* m, int id) {
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            const Tile* t = &m->tiles[y][x];
            if (t->prop == id || t->wall == id || t->decal == id || t->top == id) return 1;
        }
    return 0;
}

// One of `id` somewhere in a room of `theme`, the way its list says it goes.
static int top_up(StationMap* m, Theme theme, ThemeList list, int id) {
    for (int r = 0; r < dressed_count; r++) {
        const Dressed* d = &dressed[r];
        if (d->theme != theme) continue;
        const Area* a = &d->a;
        if (list == LIST_WALL) {
            if (d->wall_y < 0) continue;
            for (int x = a->x0; x <= a->x1; x++) if (hang(m, id, x, d->wall_y)) return 1;
            continue;
        }
        for (int y = a->y0; y <= a->y1; y++)
            for (int x = a->x0; x <= a->x1; x++) {
                Tile* t = tile_at(m, x, y);
                switch (list) {
                    case LIST_EDGE:
                    case LIST_MIDDLE:
                        if (place_prop(m, id, x, y, a, d->ax, d->ay, d->scope)) return 1;
                        break;
                    case LIST_DECAL:
                        if (t->kind == TILE_FLOOR && !t->decal) { t->decal = (unsigned short)id; return 1; }
                        break;
                    case LIST_TOP:
                        if ((t->kind == TILE_TABLE || t->kind == TILE_COUNTER || t->prop) && !t->top &&
                            t->dest != DEST_HANGAR && t->dest != DEST_TRAM && t->prop != PROP_COVERED) {
                            t->top = (unsigned short)id;
                            return 1;
                        }
                        break;
                    default: break;
                }
            }
    }
    return 0;
}

static int count_placed(const StationMap* m, int id) {
    int n = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            const Tile* t = &m->tiles[y][x];
            n += (t->prop == id) + (t->wall == id);
        }
    return n;
}

/* No room left: swap out a piece the room has more than one of, the same
   width, so nothing about the way through changes. */
static int swap_in(StationMap* m, Theme theme, ThemeList list, int id) {
    int wide = decor_tiles_wide(id);
    const PropDef* p = decor_prop(id);
    for (int r = 0; r < dressed_count; r++) {
        const Dressed* d = &dressed[r];
        if (d->theme != theme) continue;
        for (int y = d->a.y0 - FACE_ROWS - 1; y <= d->a.y1; y++)
            for (int x = d->a.x0; x <= d->a.x1; x++) {
                Tile* t = tile_at(m, x, y);
                if ((list == LIST_EDGE || list == LIST_MIDDLE) && t->prop && t->prop != PROP_COVERED &&
                    decor_tiles_wide(t->prop) == wide && count_placed(m, t->prop) > 1) {
                    t->prop = (unsigned short)id;
                    return 1;
                }
                // Two narrow pieces side by side make way for one twice as wide.
                Tile* right = tile_at(m, x + 1, y);
                if ((list == LIST_EDGE || list == LIST_MIDDLE) && wide == 2 &&
                    t->prop && t->prop != PROP_COVERED && decor_tiles_wide(t->prop) == 1 &&
                    right->prop && right->prop != PROP_COVERED && decor_tiles_wide(right->prop) == 1 &&
                    count_placed(m, t->prop) > 1 + (t->prop == right->prop) && count_placed(m, right->prop) > 1) {
                    t->prop = (unsigned short)id;
                    right->prop = PROP_COVERED;
                    return 1;
                }
                if (list == LIST_WALL && t->wall && t->wall != PROP_COVERED && count_placed(m, t->wall) > 1 &&
                    (decor_prop(t->wall)->w > 18) == (p->w > 18)) {
                    t->wall = (unsigned short)id;
                    return 1;
                }
            }
    }
    return 0;
}

static void top_up_all(StationMap* m) {
    for (int t = 1; t < THEME_COUNT; t++)
        for (int l = 0; l < LIST_KINDS; l++)
            for (int i = 0; i < decor_theme_list_size((Theme)t, (ThemeList)l); i++) {
                int id = decor_theme_pick((Theme)t, (ThemeList)l, (unsigned)i);
                if (!placed_anywhere(m, id) && !top_up(m, (Theme)t, (ThemeList)l, id))
                    swap_in(m, (Theme)t, (ThemeList)l, id);
            }
}

static Theme building_theme(const Building* b) {
    if (b->kind == BUILDING_RESIDENCE) return THEME_HOME;
    if (b->kind == BUILDING_FOR_SALE)  return THEME_FOR_SALE;
    switch (b->dest) {
        case DEST_LOUNGE:    return THEME_BAR;
        case DEST_SHIPYARD:  return THEME_SHIPYARD;
        case DEST_OUTFITTER: return THEME_OUTFITTER;
        case DEST_TRADER:    return THEME_EXCHANGE;
        case DEST_AUTHORITY: return THEME_AUTHORITY;
        case DEST_HELION:    return THEME_HELION;
        case DEST_ARMORY:    return THEME_ARMORY;
        case DEST_BACKROOM:  return THEME_BACKROOM;
        case DEST_ORDER:     return THEME_LAB;     // quiet, clean, full of instruments
        case DEST_HANGAR:    return THEME_BAY;
        default:             return THEME_STORAGE;
    }
}

// A room inside walls x0..x1, y0..y1: its floor, edge spots and wall fronts.
static void decorate_room(StationMap* m, Theme theme, int x0, int y0, int x1, int y1,
                          int ax, int ay, int scope) {
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) tile_at(m, x, y)->theme = (unsigned char)theme;
    Area a = { x0 + 1, y0 + 1 + FACE_ROWS, x1 - 1, y1 - 1 };
    int n = 0;
    for (int y = a.y0; y <= a.y1; y++)
        for (int x = a.x0; x <= a.x1 && n < SPOTS_MAX; x++)
            if (free_floor(m, x, y) && against_wall(m, x, y)) { spot_x[n] = x; spot_y[n] = y; n++; }
    furnish_theme(m, theme, &a, n, ax, ay, scope);
    hang_theme(m, theme, a.x0, a.x1, y0 + 1, 45);
    remember_room(theme, &a, y0 + 1, ax, ay, scope);
}

// Mats before the counters, hazard paint round the engines and the bay doors.
static void paint_region(StationMap* m, int x0, int y0, int x1, int y1, int region) {
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Tile* t = tile_at(m, x, y);
            if (t->kind == TILE_FLOOR || t->kind == TILE_DOOR || t->kind == TILE_CRATE) t->region = (unsigned char)region;
        }
}

static FaceStyle face_style_of(const StationMap* m, int x, int y) {
    const Tile* t = tile_at((StationMap*)m, x, y);
    if (t->passage >= 0) return FACE_ENGINE;
    switch (t->theme) {
        case THEME_STORAGE: return FACE_CARGO;
        case THEME_HYDRO:   return FACE_HYDRO;
        case THEME_ENGINE:  return FACE_ENGINE;
        case THEME_SERVERS: return FACE_ENGINE;
        case THEME_MEDBAY:
        case THEME_LAB:     return FACE_CLEAN;
        case THEME_GALLEY:  return FACE_QUARTERS;
        default: break;
    }
    if (t->building < 0) return FACE_BULKHEAD;
    const Building* b = &m->buildings[t->building];
    if (b->kind != BUILDING_SHOP) return FACE_QUARTERS;
    switch (b->dest) {
        case DEST_LOUNGE:    return FACE_QUARTERS;
        case DEST_HANGAR:    return FACE_CARGO;
        case DEST_ARMORY:    return FACE_BULKHEAD;
        case DEST_AUTHORITY: return FACE_BULKHEAD;
        case DEST_BACKROOM:  return FACE_ENGINE;
        default:             return FACE_CLEAN;
    }
}

FaceStyle station_map_face_style(int x, int y) { return face_style_of(&maps[current], x, y); }

static int front_run(const StationMap* m, int x, int y, int row) {
    const Tile* t = tile_at((StationMap*)m, x, y);
    return t->face == row && (t->kind == TILE_FACE || t->kind == TILE_DOOR);
}

/* Now and then something built into a wall's front: a window, a screen, a
   vent, an airlock, by what the wall is. Away from the ends of the wall and
   from anything hung on it. */
static void built_into_walls(StationMap* m) {
    for (int y = 0; y + 1 < m->h; y++)
        for (int x = 1; x + 1 < m->w; x++) {
            int plain = 1;
            for (int k = 0; k < 2 && plain; k++)
                if (m->tiles[y + k][x].kind != TILE_FACE || m->tiles[y + k][x].face != k + 1 ||
                    !front_run(m, x - 1, y + k, k + 1) || !front_run(m, x + 1, y + k, k + 1)) plain = 0;
            if (!plain) continue;
            for (int dx = -1; dx <= 1; dx++) if (m->tiles[y][x + dx].wall) plain = 0;
            if (!plain || roll(7) != 0) continue;
            const char* name = NULL;
            int pick = roll(12);
            switch (face_style_of(m, x, y)) {
                case FACE_ENGINE:   name = pick % 3 ? "vent_wall" : "airlock"; break;
                case FACE_QUARTERS: name = pick % 2 ? "viewport" : "viewport_planet"; break;
                case FACE_CLEAN:    name = pick % 3 == 0 ? "screen_text" : pick % 3 == 1 ? "screen_map" : "screen_graph"; break;
                case FACE_CARGO:    name = pick % 2 ? "vent_wall" : "airlock"; break;
                case FACE_HYDRO:    break;   // the grow window is the wall
                default: {
                    static const char* const STREET[4] = { "viewport", "viewport_planet", "viewport_earth", "vent_wall" };
                    name = STREET[pick % 4];
                    break;
                }
            }
            if (name) hang(m, decor_find(name), x, y);
        }
}

// Odds and ends along a bar's counter.
static void bar_clutter(StationMap* m) {
    static const char* const ODDS[3] = { "coffee_machine", "plate_stack", "mug" };
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            Tile* t = &m->tiles[y][x];
            if (t->kind == TILE_COUNTER && t->dest == DEST_LOUNGE && !t->top && roll(3) == 0)
                t->top = (unsigned short)decor_find(ODDS[roll(3)]);
        }
}

/* The plain crates the rooms were laid out with become pieces from the
   catalogue: a locker or a fridge at home, cargo anywhere else. Every piece
   then is what it is, wherever it is moved to. */
static void name_crates(StationMap* m) {
    static const char* const HOME[4]  = { "locker_grey", "nightstand", "locker_blue", "fridge" };
    static const char* const STORE[8] = { "crate_small", "crate_red", "ration_crate", "barrel_grey",
                                          "barrel_blue", "crate_med", "barrel_fuel", "toolbox" };
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            Tile* t = &m->tiles[y][x];
            if (t->kind != TILE_CRATE || t->prop) continue;
            int home = t->building >= 0 && m->buildings[t->building].kind == BUILDING_RESIDENCE;
            t->prop = (unsigned short)decor_find(home ? HOME[roll(4)] : STORE[roll(8)]);
        }
}

static void decorate(StationMap* m) {
    find_reserved(m);
    dressed_count = 0;
    for (int t = 0; t < THEME_COUNT; t++)
        for (int l = 0; l < LIST_KINDS; l++) dealt[t][l] = roll(64);

    for (int b = 0; b < m->building_count; b++) {
        Building* bd = &m->buildings[b];
        const DistrictLayout* L = NULL;
        for (int i = 0; i < m->district_count; i++) if (m->layout[i].district == bd->district) L = &m->layout[i];
        if (!L) continue;
        int ax = (L->x0 + L->x1) / 2, ay = L->street_y0 + FACE_ROWS + 1;
        Theme theme = building_theme(bd);
        if (bd->kind == BUILDING_SHOP && bd->arrive_x >= 0 && bd->dest != DEST_HANGAR)
            paint_region(m, bd->arrive_x - 1, bd->arrive_y, bd->arrive_x + 1, bd->arrive_y + 1, REGION_MAT);
        if (bd->dest == DEST_HANGAR) {
            for (int y = bd->y0; y <= bd->y1; y++)
                for (int x = bd->x0; x <= bd->x1; x++) tile_at(m, x, y)->theme = THEME_BAY;
            paint_region(m, bd->x1 - 3, bd->door_y - 2, bd->x1 - 1, bd->door_y + 1, REGION_HAZARD);
            Area a = { bd->x0 + 1, bd->y0 + 1 + FACE_ROWS, bd->x1 - 1, bd->y1 - 1 };
            int n = 0;
            for (int y = a.y0; y <= a.y1; y++)
                for (int x = a.x0; x <= a.x1 && n < SPOTS_MAX; x++)
                    if (free_floor(m, x, y) && against_wall(m, x, y)) { spot_x[n] = x; spot_y[n] = y; n++; }
            furnish_theme(m, THEME_BAY, &a, n, ax, ay, bd->district);
            hang_theme(m, THEME_BAY, a.x0, a.x1, bd->y0 + 1, 25);
            remember_room(THEME_BAY, &a, bd->y0 + 1, ax, ay, bd->district);
            continue;
        }
        decorate_room(m, theme, bd->x0, bd->y0, bd->x1, bd->y1, ax, ay, bd->district);
    }

    // The back rooms: one of each kind before any kind comes round again,
    // counting on from the last station.
    for (int i = 0; i < m->store_count; i++) {
        const Store* st = &m->stores[i];
        Theme theme = (Theme)(THEME_FIRST_BACK_ROOM + back_rooms_made++ % THEME_BACK_ROOMS);
        int district = tile_at(m, st->r.x0 + 1, st->r.y1 - 1)->district;
        const DistrictLayout* L = NULL;
        for (int k = 0; k < m->district_count; k++) if (m->layout[k].district == district) L = &m->layout[k];
        if (!L) continue;
        int ax = (L->x0 + L->x1) / 2, ay = L->street_y0 + FACE_ROWS + 1;
        // The old crates go; the room is furnished for what it is now.
        for (int y = st->r.y0; y <= st->r.y1; y++)
            for (int x = st->r.x0; x <= st->r.x1; x++)
                if (tile_at(m, x, y)->kind == TILE_CRATE) set_kind(m, x, y, TILE_FLOOR);
        if (theme == THEME_ENGINE || theme == THEME_MEDBAY)
            paint_region(m, st->r.x0 + 2, st->r.y0 + 1 + FACE_ROWS + 1, st->r.x1 - 2, st->r.y1 - 2,
                         theme == THEME_ENGINE ? REGION_HAZARD : REGION_MAT);
        decorate_room(m, theme, st->r.x0, st->r.y0, st->r.x1, st->r.y1, ax, ay, district);
    }

    // The streets: things along the fronts of the buildings, posters on them,
    // and something to see in each square.
    for (int i = 0; i < m->district_count; i++) {
        DistrictLayout* L = &m->layout[i];
        int ax = (L->x0 + L->x1) / 2, ay = L->street_y0 + FACE_ROWS + 1;
        Area plaza = { L->px0, L->py0, L->px1, L->py1 };
        int n = 0;
        for (int y = L->y0; y <= L->y1; y++)
            for (int x = L->x0; x <= L->x1 && n < SPOTS_MAX; x++) {
                if (!m->street[y][x] || in_area(&plaza, x, y) || !free_floor(m, x, y)) continue;
                const Tile* above = tile_at(m, x, y - 1);
                if (above->kind == TILE_FACE && above->face == 2) { spot_x[n] = x; spot_y[n] = y; n++; }
            }
        furnish_theme(m, THEME_STREET, NULL, n, ax, ay, L->district);
        for (int y = L->y0; y <= L->y1; y++)
            for (int x = L->x0; x <= L->x1; x++) {
                Tile* t = tile_at(m, x, y);
                if (t->kind == TILE_FACE && t->face == 1 && tile_at(m, x, y + 2)->kind != TILE_WALL &&
                    m->street[y + 2 < m->h ? y + 2 : y][x] && roll(100) < 14)
                    hang_dealt(m, THEME_STREET, x, y);
                if (m->street[y][x] && t->kind == TILE_FLOOR && !t->decal && !in_area(&plaza, x, y) && roll(100) < 2)
                    t->decal = (unsigned short)deal(THEME_STREET, LIST_DECAL);
            }
        if (L->px0 >= 0) {
            Area pa = { L->px0 + 1, L->py0 + FACE_ROWS, L->px1 - 1, L->py1 - 1 };
            int k = 0;
            for (int y = pa.y0; y <= pa.y1; y++)
                for (int x = pa.x0; x <= pa.x1 && k < SPOTS_MAX; x++)
                    if (free_floor(m, x, y) && (x == pa.x0 || x == pa.x1)) { spot_x[k] = x; spot_y[k] = y; k++; }
            furnish_theme(m, THEME_PLAZA, &pa, k, ax, ay, L->district);
            remember_room(THEME_PLAZA, &pa, -1, ax, ay, L->district);
        }
    }

    // The tunnels: pipes on the walls, leaks and junk along them.
    const DistrictLayout* hub = &m->layout[0];
    int ax = (hub->x0 + hub->x1) / 2, ay = hub->street_y0 + FACE_ROWS + 1;
    int n = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w && n < SPOTS_MAX; x++) {
            Tile* t = &m->tiles[y][x];
            if (t->passage < 0) continue;
            t->theme = THEME_TUNNEL;
            if (t->kind == TILE_FACE && t->face == 1 && roll(100) < 60)
                hang_dealt(m, THEME_TUNNEL, x, y);
            if (t->kind == TILE_FLOOR && roll(100) < 12)
                t->decal = (unsigned short)deal(THEME_TUNNEL, LIST_DECAL);
            if (free_floor(m, x, y) && against_wall(m, x, y)) { spot_x[n] = x; spot_y[n] = y; n++; }
        }
    furnish_theme(m, THEME_TUNNEL, NULL, n, ax, ay, -2);

    top_up_all(m);

    built_into_walls(m);
    bar_clutter(m);
    name_crates(m);
}

/* ---- caves: the inside of a hollow asteroid ----

   A handful of rooms in solid rock, joined by tunnels, the way out an arch in
   the first room's back wall. Made again from its seed whenever it is needed;
   it lives in the map slot after the stations', STATION_MAP_CAVE. */

#define CAVE_W        76
#define CAVE_H        44
#define CAVE_ROOM_MAX 9

static void carve(StationMap* m, int x0, int y0, int x1, int y1, int family) {
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (x < 1 || y < 1 || x >= m->w - 1 || y >= m->h - 1) continue;
            Tile* t = &m->tiles[y][x];
            if (t->kind != TILE_FLOOR) t->theme = (unsigned char)family;
            t->kind = TILE_FLOOR;
        }
}

static int rects_near(const Rect* a, const Rect* b, int gap_x, int gap_y) {
    return a->x0 - gap_x <= b->x1 && b->x0 - gap_x <= a->x1 &&
           a->y0 - gap_y <= b->y1 && b->y0 - gap_y <= a->y1;
}

/* Things lying about: a few standing pieces along the walls, a few marks on
   the floor. Nothing that cuts any of it off from the way out. */
static void clutter_cave(StationMap* m, const Rect* room, int ax, int ay) {
    static const char* const STANDING[] = {
        "cave_boulder", "cave_boulder_2", "cave_stalagmite", "cave_stalagmite", "cave_pillar",
        "cave_cage", "cave_cage_2", "cave_rock_block", "cave_slab", "crate_small", "barrel_grey", "toolbox",
    };
    static const char* const LYING[] = {
        "cave_pebbles", "cave_pebbles_2", "cave_pebbles", "cave_skull", "cave_ribs", "cave_bones",
        "cave_bones_2", "cave_grate", "cave_flagstone", "cave_flagstone_2", "oil_stain",
    };
    static const char* const GROWING[] = {   // a cursed cave's
        "cursed_rock", "cursed_rock", "cursed_rock_big", "cursed_rock_eyes", "cursed_eye_plant",
        "cursed_eye_plant", "cursed_many_eyes", "cursed_tubes", "cursed_tubes", "cursed_spike_plant",
        "cursed_meat_flower", "cursed_tentacles", "cursed_pustules", "cursed_pustules",
    };
    static const char* const STREWN[] = { "cursed_bones", "cave_bones", "cave_skull", "cave_ribs" };
    const char* const* standing = m->cursed ? GROWING : STANDING;
    const char* const* lying = m->cursed ? STREWN : LYING;
    const int n_standing = m->cursed ? (int)(sizeof(GROWING) / sizeof(GROWING[0]))
                                     : (int)(sizeof(STANDING) / sizeof(STANDING[0]));
    const int n_lying = m->cursed ? (int)(sizeof(STREWN) / sizeof(STREWN[0]))
                                  : (int)(sizeof(LYING) / sizeof(LYING[0]));
    int area = (room->x1 - room->x0 + 1) * (room->y1 - room->y0 + 1);
    int stand = 1 + area / 22 + roll(2), lie = 2 + area / 14 + roll(3);
    for (int tries = 0; tries < 80 && stand > 0; tries++) {
        int x = room->x0 + roll(room->x1 - room->x0 + 1), y = room->y0 + roll(room->y1 - room->y0 + 1);
        if (!against_wall(m, x, y) && roll(3)) continue;   // mostly along the walls
        if (place_prop(m, decor_find(standing[roll(n_standing)]), x, y, NULL, ax, ay, -2)) stand--;
    }
    for (int tries = 0; tries < 60 && lie > 0; tries++) {
        int x = room->x0 + roll(room->x1 - room->x0 + 1), y = room->y0 + roll(room->y1 - room->y0 + 1);
        Tile* t = &m->tiles[y][x];
        if (t->kind != TILE_FLOOR || t->decal || reserved[y][x]) continue;
        if (m->cursed && roll(2)) continue;   // the ground has its own marks (deck_art)
        t->decal = (unsigned short)decor_find(lying[roll(n_lying)]);
        lie--;
    }
}

/* A cursed cave's pools: a hole two wide and two or three deep, with two
   clear rows round it (the art's shore spills a tile past the hole), and
   never in the room you come in by. Their tiles are TILE_VOID: not walked. */
static void pools(StationMap* m, int rooms) {
    for (int i = 1; i < rooms; i++) {
        const Rect* r = &m->stores[i].r;
        int h = 2 + roll(2);
        int fx = r->x1 - r->x0 + 1 - 2 - 4, fy = r->y1 - r->y0 + 1 - h - 3;   // room to spare
        if (fx < 0 || fy < 0 || roll(3) == 0) continue;
        int px = r->x0 + 2 + roll(fx + 1), py = r->y0 + 1 + roll(fy + 1);
        for (int y = py; y < py + h; y++)
            for (int x = px; x < px + 2; x++) m->tiles[y][x].kind = TILE_VOID;
    }
}

void station_map_generate_cave(unsigned seed, int cursed) {
    StationMap* m = &maps[STATION_MAP_CAVE];
    unsigned saved = rng;
    rng = seed * 2654435761u + 0x5EEDu;

    memset(m, 0, sizeof(*m));
    m->w = CAVE_W;
    m->h = CAVE_H;
    m->is_cave = 1;
    m->cursed = cursed;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            m->tiles[y][x] = (Tile){ .kind = TILE_WALL, .dest = DEST_NONE, .district = -1, .passage = -1, .building = -1 };

    /* Rooms, kept well apart: the top two rows of each become the wall's
       front once the faces go in, so the walls between need room too. */
    Rect rooms[CAVE_ROOM_MAX];
    int count = 0, want = 5 + roll(4);
    for (int tries = 0; tries < 400 && count < want; tries++) {
        int w = 6 + roll(8), h = 6 + roll(4);
        Rect r = { 2 + roll(m->w - w - 4), 2 + roll(m->h - h - 4), 0, 0 };
        r.x1 = r.x0 + w - 1;
        r.y1 = r.y0 + h - 1;
        int clear = 1;
        for (int i = 0; i < count && clear; i++)
            if (rects_near(&r, &rooms[i], 4, 5)) clear = 0;
        if (clear) rooms[count++] = r;
    }
    // West to east, so the way in is at one end.
    for (int i = 1; i < count; i++)
        for (int j = i; j > 0 && rooms[j].x0 < rooms[j - 1].x0; j--) {
            Rect t = rooms[j]; rooms[j] = rooms[j - 1]; rooms[j - 1] = t;
        }

    for (int i = 0; i < count; i++) {
        const Rect* r = &rooms[i];
        int family = 1 + roll(3);
        carve(m, r->x0, r->y0, r->x1, r->y1, family);
        // Ragged edges: bites out of the rock at the sides and the bottom.
        for (int k = roll(4); k > 0; k--) {
            int side = roll(3), len = 2 + roll(3), depth = 1 + roll(2);
            if (side == 0) {        // west
                int y = r->y0 + 2 + roll(r->y1 - r->y0 - 1);
                carve(m, r->x0 - depth, y, r->x0 - 1, y + len - 1 > r->y1 ? r->y1 : y + len - 1, family);
            } else if (side == 1) { // east
                int y = r->y0 + 2 + roll(r->y1 - r->y0 - 1);
                carve(m, r->x1 + 1, y, r->x1 + depth, y + len - 1 > r->y1 ? r->y1 : y + len - 1, family);
            } else {                // south
                int x = r->x0 + roll(r->x1 - r->x0);
                carve(m, x, r->y1 + 1, x + len - 1 > r->x1 ? r->x1 : x + len - 1, r->y1 + depth, family);
            }
        }
    }

    /* Tunnels: each room to the nearest one before it, across then up or
       down. Across runs four rows tall, since a wall's front takes the top
       two of them. */
    for (int i = 1; i < count; i++) {
        int best = 0, best_d = 1 << 30;
        int cx = (rooms[i].x0 + rooms[i].x1) / 2, cy = (rooms[i].y0 + rooms[i].y1) / 2 + 1;
        for (int j = 0; j < i; j++) {
            int jx = (rooms[j].x0 + rooms[j].x1) / 2, jy = (rooms[j].y0 + rooms[j].y1) / 2 + 1;
            int d = (cx - jx) * (cx - jx) + (cy - jy) * (cy - jy);
            if (d < best_d) { best_d = d; best = j; }
        }
        int jx = (rooms[best].x0 + rooms[best].x1) / 2, jy = (rooms[best].y0 + rooms[best].y1) / 2 + 1;
        int xa = cx < jx ? cx : jx, xb = cx < jx ? jx : cx;
        carve(m, xa, cy - 2, xb + 1, cy + 1, 1);
        int ya = cy < jy ? cy : jy, yb = cy < jy ? jy : cy;
        carve(m, jx, ya - 2, jx + 1, yb + 1, 1);
    }

    add_faces(m);

    // The rooms' open floor, below their own wall's front.
    for (int i = 0; i < count; i++) {
        m->stores[i].r = rooms[i];
        m->stores[i].r.y0 += FACE_ROWS;
    }
    m->store_count = count;
    if (cursed) pools(m, count);

    /* The way out: an arch in the first room's back wall, wherever both rows
       of the front are whole for two columns. */
    const Rect* first = &rooms[0];
    m->cave_exit_x = -1;
    int mid = (first->x0 + first->x1) / 2;
    for (int d = 0; d <= first->x1 - first->x0 && m->cave_exit_x < 0; d++)
        for (int s = 0; s < 2 && m->cave_exit_x < 0; s++) {
            int x = mid + (s ? -d : d);
            int ok = 1;
            for (int k = 0; k < 2 && ok; k++)
                if (tile_at(m, x + k, first->y0)->face != 1 || tile_at(m, x + k, first->y0 + 1)->face != 2 ||
                    tile_at(m, x + k, first->y0 + 2)->kind != TILE_FLOOR)
                    ok = 0;
            if (ok) { m->cave_exit_x = x; m->cave_exit_y = first->y0; }
        }
    int ax = m->cave_exit_x >= 0 ? m->cave_exit_x : mid, ay = first->y0 + FACE_ROWS;

    // Clear of the way out, and of the tunnels' mouths.
    memset(reserved, 0, sizeof(reserved));
    for (int dy = 0; dy <= 2; dy++)
        for (int dx = -1; dx <= 2; dx++) reserve(m, ax + dx, ay + dy);
    for (int i = 0; i < count; i++) clutter_cave(m, &m->stores[i].r, ax, ay);

    rng = saved;
}

int station_map_is_cave(void) { return maps[current].is_cave; }
int station_map_cave_cursed(void) { return maps[current].is_cave && maps[current].cursed; }

int station_map_cave_exit(int* x, int* y) {
    const StationMap* m = &maps[current];
    if (!m->is_cave || m->cave_exit_x < 0) return 0;
    *x = m->cave_exit_x;
    *y = m->cave_exit_y;
    return 1;
}

int station_map_cave_room_count(void) { return maps[STATION_MAP_CAVE].store_count; }

void station_map_cave_room(int i, int* x0, int* y0, int* x1, int* y1) {
    const Rect* r = &maps[STATION_MAP_CAVE].stores[i].r;
    *x0 = r->x0; *y0 = r->y0; *x1 = r->x1; *y1 = r->y1;
}

/* ---- arranging by hand (decorate mode) ----

   The decorate mode moves pieces about the live map, through these. Every
   change keeps the station whole: nothing stands where someone must stand,
   in a doorway's mouth, or where it would wall any part of the deck off. */

// The street tile everything must stay reachable from.
static void anchor_of(const StationMap* m, int* ax, int* ay) {
    const DistrictLayout* hub = &m->layout[0];
    *ax = (hub->x0 + hub->x1) / 2;
    *ay = hub->street_y0 + FACE_ROWS + 1;
}

// Where someone has to be able to stand, or step through.
static int must_stay_clear(const StationMap* m, int x, int y) {
    static const int DX[5] = { 0, 1, -1, 0, 0 }, DY[5] = { 0, 0, 0, 1, -1 };
    for (int k = 0; k < 5; k++)
        if (tile_at((StationMap*)m, x + DX[k], y + DY[k])->kind == TILE_DOOR) return 1;
    for (int b = 0; b < m->building_count; b++) {
        const Building* bd = &m->buildings[b];
        if ((bd->arrive_x == x && bd->arrive_y == y) || (bd->keeper_x == x && bd->keeper_y == y)) return 1;
        for (int i = 0; i < bd->seat_count; i++) if (bd->seat_x[i] == x && bd->seat_y[i] == y) return 1;
        for (int i = 0; i < bd->bed_count; i++)  if (bd->bed_x[i] == x && bd->bed_y[i] == y) return 1;
    }
    for (int i = 0; i < m->berth_count; i++)
        if (m->berths[i].front_x == x && m->berths[i].front_y == y) return 1;
    for (int i = 0; i < m->district_count; i++) {
        const DistrictLayout* L = &m->layout[i];
        if ((L->tram_x == x && L->tram_y == y) || (L->board_x == x && L->board_y == y)) return 1;
    }
    int ax, ay;
    anchor_of(m, &ax, &ay);
    return x == ax && y == ay;
}

static unsigned short* layer_field(Tile* t, int layer) {
    switch (layer) {
        case DECOR_WALL:  return &t->wall;
        case DECOR_DECAL: return &t->decal;
        case DECOR_TOP:   return &t->top;
        default:          return &t->prop;
    }
}

static int floor_width(int id) { return id ? decor_tiles_wide(id) : 1; }   // 0: a plain crate

// Things that stand on the deck and block it: crates and props, and the
// furniture people use.
static int standing_kind(int kind) {
    return kind == TILE_CRATE || kind == TILE_TABLE || kind == TILE_BED || kind == TILE_PLANTER;
}

// Deck, in the widest sense: anything but the walls, their fronts and the void.
static int is_deck(const Tile* t) {
    switch (t->kind) {
        case TILE_VOID: case TILE_WALL: case TILE_FACE: return 0;
        case TILE_DOOR: return !t->face;   // a doorway through a wall's front is wall
        default:        return 1;
    }
}

// Where a standing piece may go: open floor, a doorway, a landing pad; not
// the deck in front of a tram stop's doors.
static int can_stand_on(const StationMap* m, int x, int y) {
    const Tile* t = &m->tiles[y][x];
    if (y > 0 && m->tiles[y - 1][x].dest == DEST_TRAM) return 0;
    return (t->kind == TILE_FLOOR || t->kind == TILE_PAD || (t->kind == TILE_DOOR && !t->face)) && !t->prop;
}

// Something to set a thing on: anywhere on the deck but a wide piece's far end.
static int has_surface(const Tile* t) {
    return is_deck(t) && !(standing_kind(t->kind) && t->prop == PROP_COVERED);
}

/* What the last piece put down by hand is in the way of, or "". Hands may put
   a piece anywhere but on a wall; this says what it costs. */
static char warning[96];

static void check_way(StationMap* m, int x, int y, int tw) {
    for (int k = 0; k < tw; k++)
        if (must_stay_clear(m, x + k, y)) {
            snprintf(warning, sizeof(warning), "In the way: a doorway, a counter, a seat or a stop needs that spot");
            return;
        }
    int ax, ay;
    anchor_of(m, &ax, &ay);
    if (!passable_kind((TileKind)m->tiles[ay][ax].kind) || !fully_connected(m, ax, ay, -2))
        snprintf(warning, sizeof(warning), "In the way: part of the deck can't be reached now");
}

/* Puts a piece down with its anchor at (x, y), or does nothing and returns 0.
   On the floor layer id 0 is a plain crate (or the dice's own table, bed or
   planter, by `kind`). `strict` is for hands: it notes what the piece is in
   the way of, in `warning`. */
static int editor_place(StationMap* m, int layer, int id, int orient, int nudge, int kind, int x, int y, int strict) {
    if (!in_map(m, x, y)) return 0;
    if (layer != DECOR_PROP && !decor_prop(id)) return 0;
    if (!standing_kind(kind)) kind = TILE_CRATE;
    if (strict) warning[0] = '\0';
    switch (layer) {
        case DECOR_PROP: {
            int tw = floor_width(id);
            for (int k = 0; k < tw; k++)
                if (!in_map(m, x + k, y) || !can_stand_on(m, x + k, y)) return 0;
            for (int k = 0; k < tw; k++) {
                Tile* t = &m->tiles[y][x + k];
                t->under = t->kind == TILE_FLOOR ? 0 : t->kind;
                t->kind = (unsigned char)kind;
                t->prop = (unsigned short)(k ? PROP_COVERED : id);
            }
            if (strict) check_way(m, x, y, tw);
            break;
        }
        case DECOR_WALL:
            if (m->tiles[y][x].dest == DEST_TRAM) return 0;   // the tram's doors
            if (strict) {
                if (!hang_turned(m, id, orient, x, y)) return 0;
            } else {
                // As it was saved: on a front's upper row, and over its neighbours if wide.
                const Tile* t = &m->tiles[y][x];
                if (t->kind != TILE_FACE && t->kind != TILE_DOOR) return 0;
                if (t->wall) return 0;
                int reach = wall_reach(id, orient);
                m->tiles[y][x].wall = (unsigned short)id;
                for (int dx = -reach; dx <= reach; dx++)
                    if (dx && in_map(m, x + dx, y) && !m->tiles[y][x + dx].wall) m->tiles[y][x + dx].wall = PROP_COVERED;
            }
            break;
        case DECOR_DECAL: {
            Tile* t = &m->tiles[y][x];
            if ((strict && !is_deck(t)) || t->decal) return 0;
            t->decal = (unsigned short)id;
            break;
        }
        case DECOR_TOP: {
            Tile* t = &m->tiles[y][x];
            if (!has_surface(t) || t->top) return 0;
            t->top = (unsigned short)id;
            break;
        }
        default: return 0;
    }
    Tile* t = &m->tiles[y][x];
    set_orient(t, layer, layer == DECOR_DECAL || layer == DECOR_WALL ? orient : orient & ORIENT_MIRROR);
    t->nudge[layer] = (unsigned char)(nudge & 15);
    return 1;
}

static void editor_remove(StationMap* m, int layer, int x, int y) {
    if (!in_map(m, x, y)) return;
    Tile* t = &m->tiles[y][x];
    switch (layer) {
        case DECOR_PROP: {
            if (!standing_kind(t->kind) || t->prop == PROP_COVERED) return;
            int tw = floor_width(t->prop);
            for (int k = 0; k < tw && in_map(m, x + k, y); k++) {
                Tile* u = &m->tiles[y][x + k];
                if (k && u->prop != PROP_COVERED) break;
                u->kind = u->under ? u->under : TILE_FLOOR;
                u->under = 0;
                u->prop = 0;
                u->top = 0;   // whatever was on it goes too
                u->nudge[DECOR_TOP] = 0;
            }
            break;
        }
        case DECOR_WALL: {
            int id = t->wall;
            if (!decor_prop(id)) return;
            int reach = wall_reach(id, get_orient(t, DECOR_WALL));
            for (int dx = -reach; dx <= reach; dx++)
                if (in_map(m, x + dx, y)) m->tiles[y][x + dx].wall = 0;
            break;
        }
        default:
            *layer_field(t, layer) = 0;
            break;
    }
    set_orient(t, layer, 0);
    t->nudge[layer] = 0;
}

/* Each home's beds, as the map now has them: whoever lives there sleeps in
   them, in this order. Kept in step with the furniture as it is moved. */
static void rebuild_beds(StationMap* m) {
    for (int b = 0; b < m->building_count; b++) {
        Building* bd = &m->buildings[b];
        bd->bed_count = 0;
        for (int y = bd->y0 + 1; y < bd->y1; y++)
            for (int x = bd->x0 + 1; x < bd->x1; x++)
                if (m->tiles[y][x].kind == TILE_BED && bd->bed_count < BUILDING_MAX_BEDS) {
                    bd->bed_x[bd->bed_count] = x;
                    bd->bed_y[bd->bed_count] = y;
                    bd->bed_count++;
                }
    }
}

int station_map_decor_at(int x, int y, int layer, int* ax, int* ay) {
    StationMap* m = &maps[current];
    if (!in_map(m, x, y)) return -1;
    switch (layer) {
        case DECOR_PROP:
            // Walk left off the covered tiles to the piece's end.
            while (in_map(m, x, y) && standing_kind(m->tiles[y][x].kind) && m->tiles[y][x].prop == PROP_COVERED) x--;
            if (!in_map(m, x, y) || !standing_kind(m->tiles[y][x].kind)) return -1;
            *ax = x; *ay = y;
            return m->tiles[y][x].prop;
        case DECOR_WALL:
            // Hung on the upper row; it covers the lower one too.
            if (m->tiles[y][x].face == 2) y--;
            if (!in_map(m, x, y)) return -1;
            if (m->tiles[y][x].wall == PROP_COVERED) {
                if (in_map(m, x - 1, y) && decor_prop(m->tiles[y][x - 1].wall)) x--;
                else if (in_map(m, x + 1, y) && decor_prop(m->tiles[y][x + 1].wall)) x++;
                else return -1;
            }
            if (!decor_prop(m->tiles[y][x].wall)) return -1;
            *ax = x; *ay = y;
            return m->tiles[y][x].wall;
        case DECOR_DECAL:
        case DECOR_TOP: {
            int id = *layer_field(&m->tiles[y][x], layer);
            if (!decor_prop(id)) return -1;
            *ax = x; *ay = y;
            return id;
        }
    }
    return -1;
}

int station_map_decor_orient(int x, int y, int layer) {
    return get_orient(tile_in(current, x, y), layer);
}

int station_map_decor_nudge(int x, int y, int layer) {
    if (layer < 0 || layer >= DECOR_LAYERS) return 0;
    return tile_in(current, x, y)->nudge[layer];
}

int station_map_decor_put(int layer, int id, int orient, int nudge, int kind, int x, int y) {
    StationMap* m = &maps[current];
    if (!editor_place(m, layer, id, orient, nudge, kind, x, y, 1)) return 0;
    if (layer == DECOR_PROP) rebuild_beds(m);
    return 1;
}

void station_map_decor_remove(int layer, int x, int y) {
    editor_remove(&maps[current], layer, x, y);
    if (layer == DECOR_PROP) rebuild_beds(&maps[current]);
}

const char* station_map_decor_warning(void) { return warning; }

// How much room a piece takes, for telling whether another can take its place as it is.
static int footprint(int layer, int id, int orient) {
    if (layer == DECOR_PROP) return floor_width(id);
    if (layer == DECOR_WALL) return wall_reach(id, orient) ? 3 : 1;
    return 1;
}

int station_map_decor_swap(int layer, int x, int y, int id, int orient) {
    StationMap* m = &maps[current];
    int ax, ay, old = station_map_decor_at(x, y, layer, &ax, &ay);
    if (old < 0 || ax != x || ay != y || (layer != DECOR_PROP && !decor_prop(id))) return 0;
    Tile* t = &m->tiles[y][x];
    int old_orient = get_orient(t, layer), nudge = t->nudge[layer], kind = t->kind;
    if (footprint(layer, old, old_orient) == footprint(layer, id, orient)) {
        // The same room: it goes where the old one was, whatever the rules
        // for putting new things down would say about the spot.
        *layer_field(t, layer) = (unsigned short)id;
    } else {
        int top = t->top, top_orient = get_orient(t, DECOR_TOP), top_nudge = t->nudge[DECOR_TOP];
        editor_remove(m, layer, x, y);
        if (!editor_place(m, layer, id, orient, nudge, kind, x, y, 1)) {
            editor_place(m, layer, old, old_orient, nudge, kind, x, y, 0);
            if (layer == DECOR_PROP && top) editor_place(m, DECOR_TOP, top, top_orient, top_nudge, 0, x, y, 0);
            return 0;
        }
        if (layer == DECOR_PROP && top) editor_place(m, DECOR_TOP, top, top_orient, top_nudge, 0, x, y, 0);
    }
    set_orient(t, layer, layer == DECOR_DECAL || layer == DECOR_WALL ? orient : orient & ORIENT_MIRROR);
    return 1;
}

int station_map_decor_fits(int layer, int id, int orient, int nudge, int kind, int x, int y) {
    // Tried for real and taken back: the one test there is.
    static Tile saved[MAP_MAX_H][MAP_MAX_W];
    StationMap* m = &maps[current];
    memcpy(saved, m->tiles, sizeof(saved));
    int ok = editor_place(m, layer, id, orient, nudge, kind, x, y, 1);
    memcpy(m->tiles, saved, sizeof(saved));
    return ok ? (warning[0] ? 2 : 1) : 0;
}

/* ---- where people keep to ----

   Decorate mode can put anyone somewhere else: by name, for the day or the
   night. people.c asks after building everyone, and after a save loads. */

static PersonSpot* find_spot_for(StationMap* m, const char* name, int phase) {
    for (int i = 0; i < m->spot_count; i++)
        if (m->spots[i].phase == phase && !strcmp(m->spots[i].name, name)) return &m->spots[i];
    return NULL;
}

int station_map_person_spot(int station, const char* name, int phase, int* x, int* y) {
    if (station < 0 || station >= GEO_STATION_COUNT) return 0;
    const PersonSpot* s = find_spot_for(&maps[station], name, phase);
    if (!s) return 0;
    *x = s->x;
    *y = s->y;
    return 1;
}

int station_map_set_person_spot(const char* name, int phase, int x, int y) {
    StationMap* m = &maps[current];
    PersonSpot* s = find_spot_for(m, name, phase);
    if (!s) {
        if (m->spot_count >= PERSON_SPOTS_MAX) return 0;
        s = &m->spots[m->spot_count++];
        snprintf(s->name, sizeof(s->name), "%s", name);
        s->phase = (signed char)phase;
    }
    s->x = (short)x;
    s->y = (short)y;
    return 1;
}

/* ---- undo ---- */

typedef struct {
    Tile       tiles[MAP_MAX_H][MAP_MAX_W];
    Building   buildings[MAX_BUILDINGS];
    PersonSpot spots[PERSON_SPOTS_MAX];
    int        spot_count;
} EditState;

size_t station_map_decor_state_size(void) { return sizeof(EditState); }

void station_map_decor_state_get(void* out) {
    EditState* s = out;
    const StationMap* m = &maps[current];
    memcpy(s->tiles, m->tiles, sizeof(s->tiles));
    memcpy(s->buildings, m->buildings, sizeof(s->buildings));
    memcpy(s->spots, m->spots, sizeof(s->spots));
    s->spot_count = m->spot_count;
}

void station_map_decor_state_set(const void* in) {
    const EditState* s = in;
    StationMap* m = &maps[current];
    memcpy(m->tiles, s->tiles, sizeof(s->tiles));
    memcpy(m->buildings, s->buildings, sizeof(s->buildings));
    memcpy(m->spots, s->spots, sizeof(s->spots));
    m->spot_count = s->spot_count;
}

/* ---- layouts on disk ----

   One text file per station, every piece on a line:

       prop   x y name orient nudge kind   standing, by its left end ("-" for
                                           a crate, or the dice's own table,
                                           bed or planter); kind is crate,
                                           table, bed or planter
       wall   x y name orient nudge        on a wall front's upper row
       decal  x y name orient nudge
       top    x y name orient nudge
       person day|night x y Name           where someone keeps to

   orient is ORIENT_MIRROR (1) plus quarter turns clockwise times two; nudge
   is NUDGE_PACK. Older files leave nudge and kind off: 0 and crate. A file
   with a "furniture" line holds the tables, beds and planters too; without
   one, the dice's stay where they are.

   The map's own shape still comes from the dice; a layout only says what is
   in it. A line that no longer fits the map is passed over. */

static const char* const LAYER_WORDS[DECOR_LAYERS] = { "prop", "wall", "decal", "top" };
static const char* const KIND_WORDS[] = { "crate", "table", "bed", "planter" };
static const TileKind KIND_OF_WORD[] = { TILE_CRATE, TILE_TABLE, TILE_BED, TILE_PLANTER };

static const char* kind_word(int kind) {
    for (int i = 0; i < 4; i++) if ((int)KIND_OF_WORD[i] == kind) return KIND_WORDS[i];
    return "crate";
}

static int word_kind(const char* word) {
    for (int i = 0; i < 4; i++) if (!strcmp(word, KIND_WORDS[i])) return KIND_OF_WORD[i];
    return TILE_CRATE;
}

void station_map_layout_path(int station, char* out, size_t size) {
    snprintf(out, size, "assets/layouts/station_%d.txt", station);
}

int station_map_layout_save(int station) {
    char path[96];
    station_map_layout_path(station, path, sizeof(path));
#ifdef _WIN32
    _mkdir("assets/layouts");
#else
    mkdir("assets/layouts", 0755);   // already there is fine
#endif
    FILE* f = fopen(path, "w");
    if (!f) return 0;
    const StationMap* m = &maps[station];
    fprintf(f, "# Decor for station %d, from decorate mode (F2 in a station).\n", station);
    fprintf(f, "size %d %d\n", m->w, m->h);
    fprintf(f, "furniture\n");
    for (int layer = 0; layer < DECOR_LAYERS; layer++)
        for (int y = 0; y < m->h; y++)
            for (int x = 0; x < m->w; x++) {
                const Tile* t = &m->tiles[y][x];
                int flip = get_orient(t, layer), nudge = t->nudge[layer];
                if (layer == DECOR_PROP) {
                    if (!standing_kind(t->kind) || t->prop == PROP_COVERED) continue;
                    const PropDef* p = decor_prop(t->prop);
                    fprintf(f, "prop %d %d %s %d %d %s\n", x, y, p ? p->name : "-", flip, nudge, kind_word(t->kind));
                } else {
                    int id = *layer_field((Tile*)t, layer);
                    if (!decor_prop(id)) continue;
                    fprintf(f, "%s %d %d %s %d %d\n", LAYER_WORDS[layer], x, y, decor_prop(id)->name, flip, nudge);
                }
            }
    for (int i = 0; i < m->spot_count; i++)
        fprintf(f, "person %s %d %d %s\n", m->spots[i].phase ? "night" : "day", m->spots[i].x, m->spots[i].y,
                m->spots[i].name);
    int ok = !ferror(f);
    fclose(f);
    return ok;
}

static void load_layout(StationMap* m, int station) {
    char path[96];
    station_map_layout_path(station, path, sizeof(path));
    FILE* f = fopen(path, "r");
    if (!f) return;

    char line[160];
    int w = -1, h = -1, furniture = 0;
    while (fgets(line, sizeof(line), f)) {
        if (w < 0 && sscanf(line, "size %d %d", &w, &h) != 2) w = -1;
        if (!strncmp(line, "furniture", 9)) furniture = 1;
    }
    if (w != m->w || h != m->h) {
        fprintf(stderr, "%s: made for a %dx%d map, this one is %dx%d; not used\n", path, w, h, m->w, m->h);
        fclose(f);
        return;
    }

    // Clear what the dice put down. Their beds, tables and planters stay
    // unless the file has its own.
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            Tile* t = &m->tiles[y][x];
            if (t->kind == TILE_CRATE || (furniture && standing_kind(t->kind))) t->kind = TILE_FLOOR;
            t->prop = t->wall = t->decal = t->top = 0;
            t->flip = 0;
            memset(t->nudge, 0, sizeof(t->nudge));
        }

    // Floor pieces first, so the tops have something to sit on.
    int skipped = 0;
    for (int layer = 0; layer < DECOR_LAYERS; layer++) {
        rewind(f);
        while (fgets(line, sizeof(line), f)) {
            char word[16], name[64], kind[16] = "crate";
            int x, y, flip = 0, nudge = 0;
            if (sscanf(line, "%15s %d %d %63s %d %d %15s", word, &x, &y, name, &flip, &nudge, kind) < 4) continue;
            if (strcmp(word, LAYER_WORDS[layer])) continue;
            int crate = !strcmp(name, "-");
            int id = crate ? 0 : decor_find(name);
            if ((crate ? layer != DECOR_PROP : !id) ||
                !editor_place(m, layer, id, flip, nudge, word_kind(kind), x, y, 0)) {
                if (!skipped++) fprintf(stderr, "%s: left out, no longer fitting:\n", path);
                fprintf(stderr, "    %s", line);
            }
        }
    }

    // Where people keep to.
    rewind(f);
    while (fgets(line, sizeof(line), f)) {
        char phase[8];
        int x, y, at = 0;
        if (sscanf(line, "person %7s %d %d %n", phase, &x, &y, &at) < 3 || !at) continue;
        if (m->spot_count >= PERSON_SPOTS_MAX) break;
        PersonSpot* s = &m->spots[m->spot_count++];
        snprintf(s->name, sizeof(s->name), "%s", line + at);
        s->name[strcspn(s->name, "\r\n")] = '\0';
        s->phase = (signed char)!strcmp(phase, "night");
        s->x = (short)x;
        s->y = (short)y;
    }
    fclose(f);
    if (furniture) rebuild_beds(m);
    if (skipped) fprintf(stderr, "%s: %d pieces no longer fit and were left out\n", path, skipped);
}

/* ---- tram stops ----

   A bank of lift doors set into the station's hull, with arrows on the deck
   leading in: the trams run outside, so the wall behind the doors must go
   straight out to the void, never into a building. The nearest such stretch
   of wall front to the square, on a street, a lane or the square itself,
   three doors wide, with a plain panel either side if it can. Where there is
   none, a lane two wide that ends at the hull is made three wide: the block
   beside it gives up a column, its wall moving back one. Placed last, over
   the dice's counter in the square, so nothing else on the station moves
   for it. The doors are tiles of the wall's front with dest DEST_TRAM:
   deck_art draws them. */

#define TRAM_DOORS 3

static void clear_pieces(Tile* t) {
    if (standing_kind(t->kind)) t->kind = t->under ? t->under : TILE_FLOOR;
    t->prop = t->top = t->decal = t->wall = 0;
    t->flip = 0;
    t->under = 0;
    memset(t->nudge, 0, sizeof(t->nudge));
}

// A plain stretch of wall front: both rows, no doorway, nothing else's.
static int plain_front(StationMap* m, int x, int y) {
    const Tile* u = tile_at(m, x, y);
    const Tile* l = tile_at(m, x, y + 1);
    return u->kind == TILE_FACE && u->face == 1 && u->dest == DEST_NONE &&
           l->kind == TILE_FACE && l->face == 2 && l->dest == DEST_NONE;
}

// Nothing behind this front but wall, out to the void: the hull.
static int hull_behind(StationMap* m, int x, int y) {
    for (int yy = y - 1; yy >= 0; yy--) {
        int k = m->tiles[yy][x].kind;
        if (k == TILE_VOID) return 1;
        if (k != TILE_WALL) return 0;
    }
    return 1;
}

// The deck in front of a door: open, outdoors, in the district, and nobody else's spot.
static int stop_deck(StationMap* m, int x, int y, int district) {
    if (!in_map(m, x, y) || !m->street[y][x]) return 0;   // out on a street or the square, not in a back room
    const Tile* t = &m->tiles[y][x];
    if (t->district != district || t->building >= 0 || t->dest != DEST_NONE) return 0;
    if (!(t->kind == TILE_FLOOR || t->kind == TILE_CRATE || t->kind == TILE_PLANTER)) return 0;
    return !must_stay_clear(m, x, y);
}

/* The block beside a lane two wide (columns x and x + 1, its end's upper
   front row y), on `side` (-1 left, 1 right), that could give the lane a
   column: its wall there moves back one. -1 if there is none, or it would
   cost the block its door, its counter or room to live in. */
static int lane_neighbour(StationMap* m, int x, int y, int side) {
    int c = side < 0 ? x - 1 : x + 2, n = c + side;
    for (int b = 0; b < m->building_count; b++) {
        const Building* bd = &m->buildings[b];
        if ((side < 0 ? bd->x1 : bd->x0) != c || bd->y0 > y + FACE_ROWS || bd->y1 < y + FACE_ROWS) continue;
        if (bd->y0 < y || bd->x1 - bd->x0 < 5) return -1;
        if (bd->door_x == c || bd->door_x == n) return -1;
        if (bd->keeper_x == n || bd->arrive_x == n || bd->arrive_x == c) return -1;
        for (int i = 0; i < bd->seat_count; i++) if (bd->seat_x[i] == n) return -1;
        // The lane's end is the hull behind the new column too.
        if (!hull_behind(m, c, y)) return -1;
        return b;
    }
    return -1;
}

static void widen_lane(StationMap* m, int x, int y, int side, int b) {
    Building* bd = &m->buildings[b];
    int c = side < 0 ? x - 1 : x + 2, n = c + side, lane = side < 0 ? x : x + 1;
    for (int row = y; row <= bd->y1 + FACE_ROWS && row < m->h; row++) {
        Tile* tc = &m->tiles[row][c];
        Tile* tn = &m->tiles[row][n];
        if (row <= bd->y1) {   // the block's wall, a column further in
            *tn = *tc;
            clear_pieces(tn);
        }
        *tc = m->tiles[row][lane];
        clear_pieces(tc);
        m->street[row][c] = m->street[row][lane];
    }
    // The hull rises over the lane's end; it rises over the moved wall too.
    for (int row = y - 1; row >= 0 && m->tiles[row][c].kind == TILE_WALL; row--)
        if (m->tiles[row][n].kind == TILE_VOID) m->tiles[row][n] = m->tiles[row][c];
    if (side < 0) bd->x1 = n; else bd->x0 = n;
    rebuild_beds(m);
}

static void build_tram_stop(StationMap* m, DistrictLayout* L) {
    if (L->tram_x < 0) return;
    int above = L->py1 + 1 == L->street_y0;
    int back = above ? L->py0 + FACE_ROWS : L->py1;
    int cx = L->tram_x, old_x = L->tram_x, old_y = L->tram_y;

    // The dice's counter goes, and its spot with it.
    Tile counter[2];
    for (int k = 0; k < 2; k++) {
        Tile* t = tile_at(m, cx + k, back);
        counter[k] = *t;
        if (t->kind == TILE_COUNTER && t->dest == DEST_TRAM) { t->kind = TILE_FLOOR; t->dest = DEST_NONE; }
    }
    L->tram_x = L->tram_y = -1;

    // The nearest stretch of hull to the square's middle, three doors wide:
    // with panels both sides beats without. Failing any, the nearest lane
    // end two wide that can be made three.
    int mx = (L->px0 + L->px1) / 2, my = (L->py0 + L->py1) / 2;
    int best_x = -1, best_y = -1, best = 1 << 30, best_side = 0, best_block = -1;
    for (int pass = 0; pass < 2 && best_x < 0; pass++) {
        int doors = pass ? TRAM_DOORS - 1 : TRAM_DOORS;
        for (int y = L->y0; y <= L->y1; y++)
            for (int x = L->x0; x + doors - 1 <= L->x1; x++) {
                int ok = 1;
                for (int k = 0; k < doors && ok; k++)
                    ok = plain_front(m, x + k, y) && hull_behind(m, x + k, y) &&
                         stop_deck(m, x + k, y + FACE_ROWS, L->district);
                if (!ok) continue;
                int side = 0, block = -1, panels = 0;
                if (pass) {
                    // A lane's end: walls both sides, a block beside one that can give way.
                    if (tile_at(m, x - 1, y + FACE_ROWS)->kind != TILE_WALL ||
                        tile_at(m, x + 2, y + FACE_ROWS)->kind != TILE_WALL) continue;
                    for (int s = -1; s <= 1 && block < 0; s += 2)
                        if ((block = lane_neighbour(m, x, y, s)) >= 0) side = s;
                    if (block < 0) continue;
                } else {
                    panels = plain_front(m, x - 1, y) && plain_front(m, x + doors, y);
                }
                int dx = x + doors / 2 - mx, dy = y + FACE_ROWS - my;
                int score = dx * dx + dy * dy + (panels ? 0 : 400);
                if (score < best) { best = score; best_x = x; best_y = y; best_side = side; best_block = block; }
            }
    }
    if (best_block >= 0) {
        widen_lane(m, best_x, best_y, best_side, best_block);
        if (best_side < 0) best_x--;
    }
    int best_doors = TRAM_DOORS;

    if (best_x < 0) {
        // Nowhere: the counter it was.
        for (int k = 0; k < 2; k++) *tile_at(m, cx + k, back) = counter[k];
        L->tram_x = old_x;
        L->tram_y = old_y;
        fprintf(stderr, "station map: no wall for a tram stop in district %d; a counter it is\n", L->district);
        return;
    }

    for (int k = 0; k < best_doors; k++) {
        for (int r = 0; r < FACE_ROWS; r++) tile_at(m, best_x + k, best_y + r)->dest = DEST_TRAM;
        clear_pieces(tile_at(m, best_x + k, best_y + FACE_ROWS));   // the arrows' deck
    }
    // Nothing hung over the doors.
    for (int x = best_x - 2; x <= best_x + best_doors + 1; x++) {
        const Tile* t = tile_at(m, x, best_y);
        if (!decor_prop(t->wall)) continue;
        int reach = wall_reach(t->wall, get_orient(t, DECOR_WALL));
        if (x + reach >= best_x && x - reach < best_x + best_doors) editor_remove(m, DECOR_WALL, x, best_y);
    }
    L->tram_x = best_x + best_doors / 2;
    L->tram_y = best_y + FACE_ROWS;
}

static void generate_station(int station) {
    StationMap* m = &maps[station];
    memset(m, 0, sizeof(*m));

    int districts[MAX_DISTRICTS];
    m->district_count = geo_station_districts(station, districts, MAX_DISTRICTS);
    m->h = MAP_MAX_H - 4;

    // Side by side, each at its own height, so the tunnels have to climb.
    // The port has its hangar bay off its west end.
    int x = 1 + BAY_W + BAY_GAP;
    for (int i = 0; i < m->district_count; i++) {
        DistrictLayout* L = &m->layout[i];
        int h = HEIGHTS[geo_district(districts[i])->size];
        L->district = districts[i];
        L->x0 = x;
        L->x1 = x + district_width(districts[i]) - 1;
        L->y0 = 1 + roll(m->h - h - 2);
        L->y1 = L->y0 + h - 1;
        x = L->x1 + 1 + TUNNEL_GAP;
    }
    m->w = m->layout[m->district_count - 1].x1 + 2;

    for (int y = 0; y < MAP_MAX_H; y++)
        for (int xx = 0; xx < MAP_MAX_W; xx++)
            m->tiles[y][xx] = (Tile){ .kind = TILE_VOID, .dest = DEST_NONE, .district = -1, .passage = -1, .building = -1 };

    for (int i = 0; i < m->district_count; i++) build_district(m, &m->layout[i]);
    build_bay(m, &m->layout[0]);

    for (int i = 1; i < m->district_count; i++) {
        build_tunnel(m, &m->layout[i - 1], &m->layout[i], m->passage_count);
        m->passage_count++;
    }
    finish_walls(m);
    add_faces(m);

    // Cargo left in the tunnels, never closing one off.
    const DistrictLayout* hub = &m->layout[0];
    int ax = (hub->x0 + hub->x1) / 2, ay = hub->street_y0 + FACE_ROWS + 1;
    for (int y = 0; y < m->h; y++)
        for (int xx = 0; xx < m->w; xx++)
            if (m->tiles[y][xx].passage >= 0 && m->tiles[y][xx].kind == TILE_FLOOR && roll(8) == 0)
                place_furniture(m, xx, y, TILE_CRATE, ax, ay, -2);

    // Its own dice, so dressing one station never reshapes the next.
    unsigned saved = rng;
    rng = WORLD_SEED ^ (0x9E3779B1u * (unsigned)(station + 1));
    decorate(m);
    rng = saved;
    for (int i = 0; i < m->district_count; i++) build_tram_stop(m, &m->layout[i]);
    // A layout someone arranged by hand, if there is one, over the dice's.
    load_layout(m, station);
}

void station_map_init(void) {
    rng = WORLD_SEED;
    back_rooms_made = 0;
    for (int s = 0; s < GEO_STATION_COUNT; s++) generate_station(s);
    current = 0;
}

void station_map_set_current(int station) {
    if (station >= 0 && station <= STATION_MAP_CAVE) current = station;
}

int station_map_current(void) { return current; }

/* ---- queries ---- */

int station_map_width_in(int station)  { return maps[station].w; }
int station_map_height_in(int station) { return maps[station].h; }
int station_map_width(void)  { return maps[current].w; }
int station_map_height(void) { return maps[current].h; }

TileKind station_map_kind_in(int station, int x, int y) {
    return (TileKind)tile_in(station, x, y)->kind;
}

TileKind station_map_kind(int x, int y) {
    return station_map_kind_in(current, x, y);
}

StationDest station_map_dest(int x, int y) {
    return (StationDest)tile_in(current, x, y)->dest;
}

int station_map_district_at_in(int station, int x, int y) {
    return tile_in(station, x, y)->district;
}

int station_map_passage_at_in(int station, int x, int y) {
    return tile_in(station, x, y)->passage;
}

int station_map_building_at_in(int station, int x, int y) {
    return tile_in(station, x, y)->building;
}

int station_map_district_at(int x, int y) { return station_map_district_at_in(current, x, y); }
int station_map_building_at(int x, int y) { return station_map_building_at_in(current, x, y); }

const char* station_map_area_name_in(int station, int x, int y) {
    const Tile* t = tile_in(station, x, y);
    if (t->district >= 0) return geo_district(t->district)->name;
    if (t->passage >= 0) {
        int n = (int)(sizeof(PASSAGE_NAMES) / sizeof(PASSAGE_NAMES[0]));
        return PASSAGE_NAMES[(station + t->passage) % n];
    }
    return "";
}

const char* station_map_area_name(int x, int y) {
    return station_map_area_name_in(current, x, y);
}

int station_map_passable(int x, int y) {
    return passable_kind(station_map_kind(x, y));
}

int station_map_keep_clear(int x, int y) {
    if (x < 0 || y < 0 || x >= maps[current].w || y >= maps[current].h) return 1;
    return must_stay_clear(&maps[current], x, y);
}

int station_map_walkable(int x, int y) {
    return station_map_passable(x, y) && people_at(current, x, y) < 0 &&
           foe_at(current, x, y) < 0;
}

int station_map_building_count_in(int station) {
    return maps[station].building_count;
}

const Building* station_map_building_in(int station, int b) {
    if (b < 0 || b >= maps[station].building_count) return NULL;
    return &maps[station].buildings[b];
}

int station_map_building_count(void) { return station_map_building_count_in(current); }
const Building* station_map_building(int b) { return station_map_building_in(current, b); }

int station_map_open_floor_in(int station, int x, int y) {
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (station_map_kind_in(station, x + dx, y + dy) != TILE_FLOOR) return 0;
    return 1;
}

void station_map_plaza_in(int station, int district, int* x0, int* y0, int* x1, int* y1) {
    const StationMap* m = &maps[station];
    for (int i = 0; i < m->district_count; i++) {
        if (m->layout[i].district != district) continue;
        *x0 = m->layout[i].px0; *y0 = m->layout[i].py0;
        *x1 = m->layout[i].px1; *y1 = m->layout[i].py1;
        return;
    }
    *x0 = *y0 = *x1 = *y1 = -1;
}

int station_map_arrival(int district, StationDest via, int* x, int* y) {
    const StationMap* m = &maps[current];

    if (via == DEST_MISSIONS) {
        for (int i = 0; i < m->district_count; i++) {
            if (m->layout[i].district != district || m->layout[i].board_x < 0) continue;
            *x = m->layout[i].board_x;
            *y = m->layout[i].board_y;
            return 1;
        }
        return 0;
    }

    if (via == DEST_TRAM) {
        for (int i = 0; i < m->district_count; i++) {
            if (m->layout[i].district != district || m->layout[i].tram_x < 0) continue;
            *x = m->layout[i].tram_x;
            *y = m->layout[i].tram_y;
            return 1;
        }
        return 0;
    }

    // In front of the building's counter.
    for (int b = 0; b < m->building_count; b++) {
        const Building* bd = &m->buildings[b];
        if (bd->district != district || bd->kind != BUILDING_SHOP || bd->dest != via) continue;
        if (bd->arrive_x < 0) continue;
        *x = bd->arrive_x;
        *y = bd->arrive_y;
        return 1;
    }
    return 0;
}
