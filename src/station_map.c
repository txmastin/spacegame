#include "session.h"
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
#include <ctype.h>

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

#define MAP_MAX_W      STATION_MAP_MAX_W
#define MAP_MAX_H      STATION_MAP_MAX_H
#define MAX_BUILDINGS   96
#define MAX_DISTRICTS    4
#define MAX_LEAVES      64
#define TUNNEL_GAP      44     // columns between neighbouring districts: the back ways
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
    unsigned char shoved;     // standing pieces nudged half onto this tile from beside it: it is blocked
} Tile;

typedef struct { int x0, y0, x1, y1; } Rect;

typedef struct {
    int district;
    int x0, y0, x1, y1;       // the district's bounds
    int px0, py0, px1, py1;   // the square
    int street_y0, street_y1; // the main street's rows at its west end
    int east_y0;              // ...and its first row at the east end
    int ax, ay;               // a spot on the main street everything must be reachable from
    int style;                // TownStyle
    int square_above;         // the square sits above the main street (else below)
    int tram_x, tram_y;       // where you step off the tram; -1 if none
    int board_x, board_y;     // where you stand to read the board; -1 if none
} DistrictLayout;

typedef struct {
    int x0, y0, x1, y1;       // the pad
    int front_x, front_y;     // where you stand to use it
    int toward_dy;            // from there to the pad
    int large;                // a big ship's pad
} Berth;

// A block left over once the shops and homes have theirs: a back room.
typedef struct {
    Rect r;
    int door_x, door_y, door_dx, door_dy;
} Store;

#define MAX_STORES 64

/* A home a player can own, and its inside as the map made it (station_map.h). */
#define PROPERTY_TILES 16
typedef struct {
    int building;
    Tile base[PROPERTY_TILES][PROPERTY_TILES];   // from the building's corner
} Property;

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
    int deep_floor;                 // an underway floor's map: which, 1..; else 0
    int deep_style;                 // ...and which of the five underways it is
    StationPortal portals[MAX_DISTRICTS * 2];   // gates on a station; doors, hatches on a floor
    int portal_count;
    int cursed;                     // ...grown over by something alien
    int cave_exit_x, cave_exit_y;   // its way out: an arch's left column, upper front row
    PersonSpot spots[PERSON_SPOTS_MAX];   // where people keep to, from the layout
    int spot_count;
    Property properties[PROPERTY_MAX];
    int property_count;
} StationMap;

static StationMap maps[STATION_MAP_COUNT];   // the stations', a cave's, then the underway floors
static int current = 0;

static const char* const PASSAGE_NAMES[] = {
    "Service Tunnel", "Cargo Crawlway", "Maintenance Deck"
};

/* Heights by size; widths come from how many buildings a district needs. */
static const int HEIGHTS[] = {
    [DSIZE_OUTPOST] = 33,
    [DSIZE_MEDIUM]  = 41,
    [DSIZE_LARGE]   = 47,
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
    if (station < 0 || station >= STATION_MAP_COUNT) station = 0;
    return tile_at(&maps[station], x, y);
}

static void set_kind(StationMap* m, int x, int y, TileKind kind) {
    if (in_map(m, x, y)) m->tiles[y][x].kind = (unsigned char)kind;
}

static int passable_kind(TileKind k) {
    return k == TILE_FLOOR || k == TILE_DOOR;
}

// Open to walk on: its kind, and nothing nudged half onto it.
static int tile_open(const Tile* t) {
    return passable_kind((TileKind)t->kind) && !t->shoved;
}

/* Counts the passable tiles reachable from (sx, sy) against all passable
   tiles in scope -- one district, or the whole map if `district` is -2 -- to
   check that a piece of furniture has not walled anything off: how many
   can't be reached. */
static int cut_off(const StationMap* m, int sx, int sy, int district) {
    static unsigned char seen[MAP_MAX_H][MAP_MAX_W];
    static short qx[MAP_MAX_W * MAP_MAX_H], qy[MAP_MAX_W * MAP_MAX_H];
    memset(seen, 0, sizeof(seen));

#define IN_SCOPE(x, y) (district == -2 || m->tiles[y][x].district == district)
    int total = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            if (tile_open(&m->tiles[y][x]) && IN_SCOPE(x, y)) total++;

    int head = 0, tail = 0;
    qx[tail] = (short)sx; qy[tail] = (short)sy; tail++;
    seen[sy][sx] = 1;
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };

    while (head < tail) {
        int x = qx[head], y = qy[head]; head++;
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (!in_map(m, nx, ny) || seen[ny][nx] || !IN_SCOPE(nx, ny)) continue;
            if (!tile_open(&m->tiles[ny][nx])) continue;
            seen[ny][nx] = 1;
            qx[tail] = (short)nx; qy[tail] = (short)ny; tail++;
        }
    }
#undef IN_SCOPE
    return total - tail;
}

/* After tiles x0..x1 on row y were filled: whether everything in scope still
   joins up. It does if the open tiles round them meet again close by, for
   then any way through the filled tiles can go round them instead. If they
   only meet far off, or not at all, the answer is no: a piece is left out
   now and then that could have gone in, but nothing is ever cut off, and no
   walk over the whole station is needed. */
#define NEAR_REACH 12
static int meet_within(const StationMap* m, int scope, int x0, int x1, int y, int reach) {
    enum { WW = 2 * NEAR_REACH + 8, WH = 2 * NEAR_REACH + 1 };
    int wx0 = x0 - reach, wx1 = x1 + reach, wy0 = y - reach, wy1 = y + reach;
    if (wx1 - wx0 + 1 > WW) return 0;
    static unsigned char seen[WH][WW];
    for (int r = 0; r <= wy1 - wy0; r++) memset(seen[r], 0, (size_t)(wx1 - wx0 + 1));
#define OPEN(xx, yy) (in_map(m, xx, yy) && tile_open(&m->tiles[yy][xx]) && \
                      (scope == -2 || m->tiles[yy][xx].district == scope))
    // The open tiles next to the filled ones, four ways.
    int nx[2 * WW + 4], ny[2 * WW + 4], n = 0;
    for (int x = x0 - 1; x <= x1 + 1; x++)
        for (int dy = -1; dy <= 1; dy++) {
            int side = (x == x0 - 1 || x == x1 + 1);
            if (side ? dy != 0 : dy == 0) continue;
            if (OPEN(x, y + dy)) { nx[n] = x; ny[n] = y + dy; n++; }
        }
    if (n <= 1) return 1;   // a dead end's last tile, or shut in already
    static int qx[WW * WH], qy[WW * WH];
    int head = 0, tail = 0;
    qx[tail] = nx[0]; qy[tail++] = ny[0];
    seen[ny[0] - wy0][nx[0] - wx0] = 1;
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    while (head < tail) {
        int x = qx[head], yy = qy[head++];
        for (int k = 0; k < 4; k++) {
            int ex = x + DX[k], ey = yy + DY[k];
            if (ex < wx0 || ex > wx1 || ey < wy0 || ey > wy1 || seen[ey - wy0][ex - wx0]) continue;
            if (!OPEN(ex, ey)) continue;
            seen[ey - wy0][ex - wx0] = 1;
            qx[tail] = ex; qy[tail++] = ey;
        }
    }
#undef OPEN
    for (int i = 1; i < n; i++)
        if (!seen[ny[i] - wy0][nx[i] - wx0]) return 0;
    return 1;
}

static int still_connected(const StationMap* m, int ax, int ay, int scope, int x0, int x1, int y) {
    (void)ax; (void)ay;
    return meet_within(m, scope, x0, x1, y, 3) || meet_within(m, scope, x0, x1, y, NEAR_REACH);
}

// Places a piece of furniture only if everything in scope stays reachable.
static int place_furniture(StationMap* m, int x, int y, TileKind kind,
                           int ax, int ay, int district) {
    if (!in_map(m, x, y) || m->tiles[y][x].kind != TILE_FLOOR) return 0;
    if (x == ax && y == ay) return 0;
    m->tiles[y][x].kind = (unsigned char)kind;
    if (still_connected(m, ax, ay, district, x, x, y)) return 1;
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
    b->refiner_x = b->refiner_y = b->refiner_use_x = b->refiner_use_y = -1;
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
                // An ore trader's refiner: on your side of the counter, against
                // the side wall away from the door. Set down once the room is
                // dressed (place_refiners), so nothing ends up on it.
                if (b->dest == DEST_TRADER && W >= 4 && D >= 4) {
                    int u = uc < W / 2 ? W - 1 : 0, in = u ? u - 1 : 1;
                    room_xy(&r, u, 2, &b->refiner_x, &b->refiner_y);
                    room_xy(&r, in, 2, &b->refiner_use_x, &b->refiner_use_y);
                }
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

        case BUILDING_HOSTEL:   // made from empty quarters later (place_hostel)
        case BUILDING_HOME:     // built and furnished last (build_starter_home)
            break;
    }
}

/* ---- districts ---- */

static Rect leaves[MAX_LEAVES];
static int  leaf_count;

/* ---- town plans ----

   A district is a small town: a main street from its west gate to its east
   one, cross streets, back alleys, blocks of buildings between. How it is
   laid out depends on its style:

     avenue   a straight main street; cross streets at uneven spacing, many
              of them only on one side of it (T-junctions), so the blocks
              behind them run together and are cut up their own way;
     winding  the main street steps up or down at every cross street, the
              blocks are cut up any which way, and some alleys are walled
              off into dead ends;
     old      a few long stretches, one bend in the main street, irregular
              blocks, T-junctions, the odd dead end.

   The ground is cut into slabs, column runs between the cross streets; each
   slab has the main street across it at its own rows, and the space above
   and below is divided into blocks. street[][] marks open ground: 1 for
   streets and alleys, 2 for the main street (including where it turns
   through a cross street). */

enum { STYLE_GRID, STYLE_WINDING, STYLE_OLD, STYLE_COUNT };
static int town_style;   // the district being laid out

static void carve_street(StationMap* m, int x0, int y0, int x1, int y1) {
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            set_kind(m, x, y, TILE_FLOOR);
            if (m->street[y][x] != 2) m->street[y][x] = 1;
        }
}

static void carve_main(StationMap* m, int x0, int y0, int x1, int y1) {
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            set_kind(m, x, y, TILE_FLOOR);
            m->street[y][x] = 2;
        }
}

/* Recursive division: split along the longer side with an alley, anywhere
   along it, and now and then against the grain, until the pieces are a
   block each. */
static void divide(StationMap* m, Rect r) {
    int w = r.x1 - r.x0 + 1, h = r.y1 - r.y0 + 1;
    const int cw = 2, ch = ALLEY_ROWS;
    int max_block = town_style == STYLE_WINDING ? MAX_BLOCK + 2 : MAX_BLOCK;
    int can_v = w >= 2 * MIN_BLOCK + cw, can_h = h >= 2 * MIN_BLOCK + ch;
    int big = w > max_block || h > max_block;
    // A middling piece is now and then left whole: one deep block, so the
    // rows of blocks don't all line up.
    int middling = w <= 16 && h <= 21;
    if ((!can_v && !can_h) || !big || leaf_count >= MAX_LEAVES - 1 || (middling && roll(3) == 0)) {
        leaves[leaf_count++] = r;
        return;
    }

    int vertical = can_v && (!can_h || w > h || (w == h && roll(2)));
    if (can_v && can_h && roll(4) == 0) vertical = !vertical;
    if (vertical) {
        int span = w - 2 * MIN_BLOCK - cw + 1;
        int cx = r.x0 + MIN_BLOCK + roll(span);
        carve_street(m, cx, r.y0, cx + cw - 1, r.y1);
        divide(m, (Rect){ r.x0, r.y0, cx - 1, r.y1 });
        divide(m, (Rect){ cx + cw, r.y0, r.x1, r.y1 });
    } else {
        int span = h - 2 * MIN_BLOCK - ch + 1;
        int cy = r.y0 + MIN_BLOCK + roll(span);
        carve_street(m, r.x0, cy, r.x1, cy + ch - 1);
        divide(m, (Rect){ r.x0, r.y0, r.x1, cy - 1 });
        divide(m, (Rect){ r.x0, cy + ch, r.x1, r.y1 });
    }
}

#define SLAB_MAX 16

static void lay_streets(StationMap* m, DistrictLayout* L) {
    Rect R = { L->x0 + 1, L->y0 + 1, L->x1 - 1, L->y1 - 1 };
    int H = R.y1 - R.y0 + 1;
    int sx0[SLAB_MAX], sx1[SLAB_MAX], ms[SLAB_MAX], n = 0;
    int sw = town_style == STYLE_OLD ? 2 + roll(2) : 3;   // cross street width

    {
        static const int LO[STYLE_COUNT] = { [STYLE_GRID] = 10, [STYLE_WINDING] = 13, [STYLE_OLD] = 18 };
        static const int HI[STYLE_COUNT] = { [STYLE_GRID] = 17, [STYLE_WINDING] = 22, [STYLE_OLD] = 30 };
        int lo = LO[town_style], hi = HI[town_style];
        int x = R.x0;
        while (n < SLAB_MAX) {
            int bw = lo + roll(hi - lo + 1);
            if (R.x1 - x + 1 - (bw + sw) < lo || n == SLAB_MAX - 1) {
                sx0[n] = x; sx1[n] = R.x1; n++;
                break;
            }
            sx0[n] = x; sx1[n] = x + bw - 1; n++;
            x += bw + sw;
        }
    }

    // The main street's rows in each slab.
    int lo_y = R.y0 + MIN_BLOCK, hi_y = R.y1 - MIN_BLOCK - STREET_ROWS + 1;
    int mid = R.y0 + (H - STREET_ROWS) / 2;
    int kink = n > 1 ? 1 + roll(n - 1) : n;   // the old town's bend
    for (int i = 0; i < n; i++) {
        int y;
        if (town_style == STYLE_GRID) y = i ? ms[0] : mid + roll(9) - 4;
        else if (i == 0) y = mid + roll(7) - 3;
        else if (town_style == STYLE_OLD) y = i == kink ? ms[i - 1] + (roll(2) ? 1 : -1) * (4 + roll(4)) : ms[i - 1];
        else {
            int dir = roll(2) ? 1 : -1, step = 3 + roll(5);
            y = ms[i - 1] + dir * step;
            if (y < lo_y || y > hi_y) y = ms[i - 1] - dir * step;   // the other way, then
        }
        if (y < lo_y) y = lo_y;
        if (y > hi_y) y = hi_y;
        ms[i] = y;
    }

    /* Each cross street runs both ways from the main street, or only up,
       or only down. Where the main street steps, it runs both ways: it is
       the way through. */
    int up[SLAB_MAX], down[SLAB_MAX];
    for (int i = 0; i + 1 < n; i++) {
        int k = town_style == STYLE_WINDING || ms[i] != ms[i + 1] ? 0 : roll(5);
        up[i] = k != 3 && k != 4 ? 1 : k == 3;
        down[i] = k != 3 && k != 4 ? 1 : k == 4;
        if (k == 2 && town_style == STYLE_OLD) up[i] = 0;   // the old town: more T-junctions
    }
    for (int i = 0; i < n; i++) carve_main(m, sx0[i], ms[i], sx1[i], ms[i] + STREET_ROWS - 1);
    for (int i = 0; i + 1 < n; i++) {
        int cx = sx1[i] + 1;
        int lo_row = ms[i] < ms[i + 1] ? ms[i] : ms[i + 1];
        int hi_row = (ms[i] > ms[i + 1] ? ms[i] : ms[i + 1]) + STREET_ROWS - 1;
        carve_street(m, cx, up[i] ? R.y0 : lo_row, cx + sw - 1, down[i] ? R.y1 : hi_row);
        // Where the main street turns through it.
        int y0 = ms[i] < ms[i + 1] ? ms[i] : ms[i + 1];
        int y1 = (ms[i] > ms[i + 1] ? ms[i] : ms[i + 1]) + STREET_ROWS - 1;
        carve_main(m, cx, y0, cx + sw - 1, y1);
    }
    // The ground either side, slabs with no cross street between them run
    // together (their rows of main street are the same there).
    for (int side = 0; side < 2; side++)
        for (int i = 0, start = 0; i < n; i++) {
            int open = i + 1 < n && !(side == 0 ? up[i] : down[i]);
            if (open) continue;
            if (side == 0) divide(m, (Rect){ sx0[start], R.y0, sx1[i], ms[i] - 1 });
            else           divide(m, (Rect){ sx0[start], ms[i] + STREET_ROWS, sx1[i], R.y1 });
            start = i + 1;
        }

    L->street_y0 = ms[0];
    L->street_y1 = ms[0] + STREET_ROWS - 1;
    L->east_y0 = ms[n - 1];
    L->ax = R.x0 + 1;
    L->ay = ms[0] + FACE_ROWS + 1;
}

/* Every bit of open ground in the district still joins up with the rest. */
static int streets_joined(StationMap* m, const DistrictLayout* L) {
    static unsigned char seen[MAP_MAX_H][MAP_MAX_W];
    static short qx[MAP_MAX_W * MAP_MAX_H], qy[MAP_MAX_W * MAP_MAX_H];
    int total = 0;
    for (int y = L->y0; y <= L->y1; y++)
        for (int x = L->x0; x <= L->x1; x++) {
            seen[y][x] = 0;
            total += m->street[y][x] != 0;
        }
    int head = 0, tail = 0, reached = 1;
    qx[tail] = (short)L->ax; qy[tail++] = (short)L->ay;
    seen[L->ay][L->ax] = 1;
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    while (head < tail) {
        int x = qx[head], y = qy[head++];
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (nx < L->x0 || nx > L->x1 || ny < L->y0 || ny > L->y1) continue;
            if (seen[ny][nx] || !m->street[ny][nx]) continue;
            seen[ny][nx] = 1;
            reached++;
            qx[tail] = (short)nx; qy[tail++] = (short)ny;
        }
    }
    return reached == total;
}

/* Dead ends: a stretch of alley walled across, where that cuts nothing off.
   North-south ones are walled three rows deep, and lose two more to the new
   wall's front; east-west ones three columns. */
static void plug_alleys(StationMap* m, const DistrictLayout* L, int want) {
    int W = L->x1 - L->x0 - 1, H = L->y1 - L->y0 - 1;
    for (int tries = 0; tries < 300 && want > 0; tries++) {
        int x = L->x0 + 1 + roll(W), y = L->y0 + 1 + roll(H);
        if (m->street[y][x] != 1) continue;
        int hx0 = x, hx1 = x, vy0 = y, vy1 = y;
        while (m->street[y][hx0 - 1] == 1) hx0--;
        while (m->street[y][hx1 + 1] == 1) hx1++;
        while (m->street[vy0 - 1][x] == 1) vy0--;
        while (m->street[vy1 + 1][x] == 1) vy1++;
        int hw = hx1 - hx0 + 1, vh = vy1 - vy0 + 1;

        int bx0, by0, bx1, by1, wall_rows;
        if (hw <= 3 && vh >= 10) {            // running north-south
            bx0 = hx0; bx1 = hx1; by0 = y; by1 = y + 2 + FACE_ROWS; wall_rows = 3;
        } else if (vh <= ALLEY_ROWS && hw >= 8) {   // running east-west
            bx0 = x; bx1 = x + 2; by0 = vy0; by1 = vy1; wall_rows = vh;
        } else continue;

        // Only plain alley: no junction in it, walls along both sides.
        int ok = 1;
        for (int yy = by0; yy <= by1 && ok; yy++)
            for (int xx = bx0 - 1; xx <= bx1 + 1 && ok; xx++) {
                int inside = xx >= bx0 && xx <= bx1;
                if (inside ? m->street[yy][xx] != 1 : m->street[yy][xx] != 0) ok = 0;
            }
        for (int xx = bx0; xx <= bx1 && ok; xx++)
            if (hw > 3 && (m->street[by0 - 1][xx] || m->street[by1 + 1][xx])) ok = 0;
        if (!ok) continue;

        for (int yy = by0; yy <= by1; yy++)
            for (int xx = bx0; xx <= bx1; xx++) m->street[yy][xx] = 0;
        if (!streets_joined(m, L)) {
            for (int yy = by0; yy <= by1; yy++)
                for (int xx = bx0; xx <= bx1; xx++) m->street[yy][xx] = 1;
            continue;
        }
        for (int yy = by0; yy < by0 + wall_rows; yy++)
            for (int xx = bx0; xx <= bx1; xx++) set_kind(m, xx, yy, TILE_WALL);
        want--;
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
        (void)L;
        int main_street = m->street[sides[i].oy][sides[i].ox] == 2;
        int score = main_street * 4 + (sides[i].dy != 0) * 2 + roll(2);
        if (score > best_score) { best_score = score; best = i; }
    }
    if (best < 0) return 0;
    *dx = sides[best].dx;
    *dy = sides[best].dy;
    return 1;
}

// Its top or bottom side is on the main street.
static int touches_main_street(const StationMap* m, const Rect* r) {
    int mx = (r->x0 + r->x1) / 2;
    return m->street[r->y1 + 1][mx] == 2 || m->street[r->y0 - 1][mx] == 2;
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

static int district_width(int district, int height) {
    const DistrictDef* def = geo_district(district);
    int needed = 1;   // the square
    for (int d = 0; d < DEST_COUNT; d++)
        if (d != DEST_TRAM && d != DEST_MISSIONS && d != DEST_HANGAR &&
            geo_district_has(district, (StationDest)d)) needed++;
    needed += FOR_SALE[def->size] + HOMES[def->size] + BACKS[def->size];
    // Rows of blocks the height holds; a spare block in three, for the odd
    // back room and the hull's ragged edge.
    int rows = (height - 7) / 10;
    if (rows < 2) rows = 2;
    int cols = (needed * 4 / 3 + rows - 1) / rows;
    int w = cols * 12 + 2;
    return w < 40 ? 40 : w;
}

/* The square: the free block on the main street nearest the middle, opened
   up into the street. Returns its block, or -1. */
static int make_square(StationMap* m, DistrictLayout* L, int used[]) {
    int square = -1, mid = (L->x0 + L->x1) / 2, best = 1 << 30;
    for (int i = 0; i < leaf_count; i++) {
        if (used[i] || !touches_main_street(m, &leaves[i])) continue;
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
    L->square_above = m->street[s->y1 + 1][(s->x0 + s->x1) / 2] == 2;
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
    town_style = L->style;
    lay_streets(m, L);
    static const int PLUGS[STYLE_COUNT][2] = { [STYLE_GRID] = { 0, 2 }, [STYLE_WINDING] = { 3, 3 }, [STYLE_OLD] = { 1, 2 } };
    plug_alleys(m, L, PLUGS[L->style][0] + roll(PLUGS[L->style][1]));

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
        int ly0;
        if (door_dy[i] > 0 && r->y0 <= L->y0 + 1) ly0 = r->y0;                        // door below, back on top
        else if (door_dy[i] < 0 && r->y1 >= L->y1 - 1) ly0 = r->y1 - ALLEY_ROWS + 1;  // door above, back below
        else continue;
        carve_street(m, r->x0, ly0, r->x1, ly0 + ALLEY_ROWS - 1);
        // Not into a walled-off dead end, where it would lead nowhere.
        if (!streets_joined(m, L)) {
            for (int y = ly0; y < ly0 + ALLEY_ROWS; y++)
                for (int x = r->x0; x <= r->x1; x++) {
                    set_kind(m, x, y, TILE_WALL);
                    m->street[y][x] = 0;
                }
            continue;
        }
        if (ly0 == r->y0) r->y0 += ALLEY_ROWS; else r->y1 -= ALLEY_ROWS;
    }

    // The square comes first where the tram and the board need it; an
    // outpost has neither, so its shops get the pick of the blocks.
    int square = -1;
    int needs_square = geo_district_has(district, DEST_TRAM) || geo_district_has(district, DEST_MISSIONS);
    if (needs_square) square = make_square(m, L, used);

    // What has to fit: shops, biggest needs first, then homes.
    StationDest shops[DEST_COUNT];
    int shop_count = 0;
    if (geo_district_has(district, DEST_LOUNGE)) shops[shop_count++] = DEST_LOUNGE;
    for (int d = 0; d < DEST_COUNT; d++) {
        if (d == DEST_ASCENSION || d == DEST_BROKER) continue;   // in the port's slot, below
        if (d == DEST_POST) {
            // The port's own place goes where the shuttle terminal did.
            StationDest own = geo_port_service(def->station);
            if (geo_district_has(district, own)) shops[shop_count++] = own;
            continue;
        }
        if (d != DEST_TRAM && d != DEST_MISSIONS && d != DEST_LOUNGE && d != DEST_HANGAR &&
            geo_district_has(district, (StationDest)d))
            shops[shop_count++] = (StationDest)d;
    }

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
            int score = across * deep + (kind == BUILDING_SHOP && touches_main_street(m, &leaves[i])) * 200;
            if (score > pick_score) { pick_score = score; pick = i; }
        }
        if (pick < 0 && kind == BUILDING_SHOP) {
            // Nowhere roomy enough: the roomiest there is, so the shop is somewhere.
            for (int i = 0; i < leaf_count; i++) {
                if (used[i]) continue;
                int across, deep;
                inner_size(&leaves[i], door_dx[i], door_dy[i], &across, &deep);
                if (!fits(DEST_NONE, BUILDING_RESIDENCE, across, deep)) continue;
                int score = across * deep;
                if (score > pick_score) { pick_score = score; pick = i; }
            }
        }
        if (pick < 0) {
            if (n < want) continue;   // the next one may fit where this didn't
            break;
        }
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

    // Leftovers: now and then an open yard off the street; else storerooms
    // with a door and some crates, or solid hull.
    for (int i = 0; i < leaf_count; i++) {
        if (!used[i] && roll(3) == 0) {
            const Rect* r = &leaves[i];
            carve_street(m, r->x0, r->y0, r->x1, r->y1);
            used[i] = 6;
            continue;
        }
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
        int above = L->square_above;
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
    int ax = L->ax, ay = L->ay;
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
    b->refiner_x = b->refiner_y = b->refiner_use_x = b->refiner_use_y = -1;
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

    /* Pads along both long walls, the aisle between them: on each, three
       small and then a large one (two small ones' width, and the plating
       between), nearest the way in. */
    int ix0 = bay.x0 + 1, iy0 = bay.y0 + 1, iy1 = bay.y1 - 1;
    m->berth_count = 0;
    for (int side = 0; side < 2; side++)
        for (int i = 0; i < BERTHS_PER_ROW; i++) {
            Berth* p = &m->berths[m->berth_count++];
            p->large = i == BERTHS_PER_ROW - 1;
            p->x0 = ix0 + 1 + i * (PAD_W + 1);
            p->x1 = p->x0 + (p->large ? PAD_W * 2 : PAD_W - 1);
            p->y0 = side == 0 ? iy0 + FACE_ROWS : iy1 - PAD_D + 1;
            p->y1 = p->y0 + PAD_D - 1;
            p->front_x = (p->x0 + p->x1) / 2;
            p->front_y = side == 0 ? p->y1 + 1 : p->y0 - 1;
            p->toward_dy = side == 0 ? -1 : 1;
            for (int y = p->y0; y <= p->y1; y++)
                for (int x = p->x0; x <= p->x1; x++) set_kind(m, x, y, TILE_PAD);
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

int station_map_berth_is_large(int berth) {
    const StationMap* m = &maps[current];
    return berth >= 0 && berth < m->berth_count && m->berths[berth].large;
}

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

/* The back ways between two towns: service tunnels two wide, with open
   halls along them. The way across runs out of one town's east gate, climbs
   or drops, crosses through a hall, and comes back to the next town's west
   gate. Often a second way round splits off it, further up or down; another
   hall or two hangs off the side, and short dead ends branch off anywhere.
   A run east-west is walked on its rows y and y + 1, and carved two rows
   taller for its wall's front. */

static void hrun(StationMap* m, int xa, int xb, int y, int passage) {
    carve_tunnel(m, xa, y - FACE_ROWS, xb, y + 1, passage);
}

static void vrun(StationMap* m, int x, int ya, int yb, int passage) {
    carve_tunnel(m, x, ya, x + 1, yb, passage);
}

/* An open hall about (cx, y), taking in rows y and y + 1 to walk across:
   one room or two run together, with a pillar in it if it is big enough.
   Returns 0 if there is no room for it there. */
static int hall(StationMap* m, int cx, int y, int passage, int pillar_rows_free) {
    int w = 9 + roll(7), h = 9 + roll(4);
    int x0 = cx - w / 2, y0 = y - FACE_ROWS - 1 - roll(h - 5);
    if (y0 < 1) y0 = 1;
    if (y0 + h - 1 > m->h - 2) y0 = m->h - 1 - h;
    int x1 = x0 + w - 1, y1 = y0 + h - 1;
    if (y < y0 + FACE_ROWS || y + 1 > y1) return 0;
    if (!void_box(m, x0, y0, x1, y1)) return 0;
    carve_tunnel(m, x0, y0, x1, y1, passage);
    // A wing off one corner, for a shape that isn't a box.
    if (roll(2)) {
        int ww = 4 + roll(3), wh = 4 + roll(3);
        int wx0 = roll(2) ? x0 - ww + 2 : x1 - 1, wy0 = roll(2) ? y0 - wh + 3 : y1 - 2;
        // Over empty space or this hall, a tile clear of anything else.
        int ok = wy0 >= 2 && wy0 + wh - 1 <= m->h - 3;
        for (int yy = wy0 - 1; yy <= wy0 + wh && ok; yy++)
            for (int xx = wx0 - 1; xx <= wx0 + ww && ok; xx++) {
                if (!in_map(m, xx, yy)) { ok = 0; break; }
                const Tile* t = &m->tiles[yy][xx];
                if (t->kind != TILE_VOID && t->passage != passage) ok = 0;
            }
        if (ok) carve_tunnel(m, wx0, wy0, wx0 + ww - 1, wy0 + wh - 1, passage);
    }
    // A pillar to put your back to, clear of the way across.
    if (w >= 10 && h >= 9) {
        int px = x0 + 3 + roll(w - 7), py = y0 + FACE_ROWS + 1 + roll(h - FACE_ROWS - 5);
        int clear = !pillar_rows_free || py + FACE_ROWS < y || py > y + 1;
        if (clear) {
            set_kind(m, px, py, TILE_WALL);
            set_kind(m, px + 1, py, TILE_WALL);
        }
    }
    return 1;
}

// The passage's open floor nearest (x, y), on rows it can be walked.
static int nearest_way(const StationMap* m, int passage, int x, int y, int* fx, int* fy) {
    int best = -1;
    for (int yy = 1; yy < m->h - 1; yy++)
        for (int xx = 0; xx < m->w; xx++) {
            const Tile* t = &m->tiles[yy][xx];
            if (t->passage != passage || t->kind != TILE_FLOOR) continue;
            int d = abs(xx - x) + abs(yy - y);
            if (best < 0 || d < best) { best = d; *fx = xx; *fy = yy; }
        }
    return best >= 0;
}

static void build_tunnel(StationMap* m, const DistrictLayout* a, const DistrictLayout* b, int passage) {
    // Out along the two rows below the street's facade.
    int ya = a->east_y0 + FACE_ROWS, yb = b->street_y0 + FACE_ROWS;
    int sx = a->x1 + 1, ex = b->x0 - 1;

    // Open both gates.
    for (int k = 0; k < 2; k++) {
        set_kind(m, a->x1, ya + k, TILE_DOOR);
        set_kind(m, b->x0, yb + k, TILE_DOOR);
    }

    int gap = ex - sx + 1;
    int lo_y = 2 + FACE_ROWS, span_y = m->h - 5 - FACE_ROWS;
    int bend1 = sx + 2 + roll(gap / 5);
    int bend2 = ex - 3 - roll(gap / 5);
    int ymid = lo_y + roll(span_y);

    // The hall on the way across, then the way itself.
    int cx = (bend1 + bend2) / 2 + roll(5) - 2;
    hall(m, cx, ymid, passage, 1);
    hrun(m, sx, bend1 + 1, ya, passage);
    vrun(m, bend1, ya, ymid, passage);
    hrun(m, bend1, bend2 + 1, ymid, passage);
    vrun(m, bend2, ymid, yb, passage);
    hrun(m, bend2, ex, yb, passage);

    // A second way round, well above or below the first.
    if (roll(5) < 4) {
        int y2 = -1;
        for (int t = 0; t < 12 && y2 < 0; t++) {
            int y = lo_y + roll(span_y);
            if (abs(y - ymid) >= 12) y2 = y;
        }
        int b1 = bend1 + 5 + roll(3), b2 = bend2 - 5 - roll(3);
        if (y2 >= 0 && b2 > b1 + 4) {
            hall(m, (b1 + b2) / 2, y2, passage, 1);
            hrun(m, bend1, b1 + 1, ya, passage);
            vrun(m, b1, ya, y2, passage);
            hrun(m, b1, b2 + 1, y2, passage);
            vrun(m, b2, y2, yb, passage);
            hrun(m, b2 - 1, bend2 + 1, yb, passage);
        }
    }

    // A hall or two off to the side, down a passage of its own.
    for (int n = 0, made = 0, want = 1 + roll(3); n < 20 && made < want; n++) {
        int hx = sx + 6 + roll(gap - 12 > 1 ? gap - 12 : 1), hy = lo_y + roll(span_y);
        int fx = 0, fy = 0;
        if (!nearest_way(m, passage, hx, hy, &fx, &fy)) break;
        if (abs(fy - hy) < 8) continue;   // not right on top of the way
        if (!hall(m, hx, hy, passage, 1)) continue;
        // Up or down to the way's row, then along to it.
        int ry = fy;
        vrun(m, hx, hy, ry, passage);
        if (fx != hx) hrun(m, hx < fx ? hx : fx, hx < fx ? fx + 1 : hx + 1, ry, passage);
        made++;
    }

    // Dead ends: short spurs off the tunnels into empty space, now and then
    // opening into a little room.
    for (int n = 0; n < 10; n++) {
        int x = sx + roll(gap), y = 1 + roll(m->h - 2);
        if (!in_map(m, x, y) || m->tiles[y][x].passage != passage) continue;
        static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
        int k = roll(4), len = 3 + roll(5);
        int x0 = x + DX[k] * 2, y0 = y + DY[k] * 2;
        int x1 = x + DX[k] * (len + 1) + (DY[k] ? 1 : 0);
        int y1 = y + DY[k] * (len + 1) + (DX[k] ? 1 : 0);
        if (!void_box(m, x0, y0, x1, y1)) continue;
        carve_tunnel(m, x + DX[k], y + DY[k], x1, y1, passage);
        if (roll(2)) {
            int rx0 = x1 - 2 + DX[k] * 2, ry0 = y1 - 3 + DY[k] * 3;
            if (void_box(m, rx0, ry0, rx0 + 4, ry0 + 5)) carve_tunnel(m, rx0, ry0, rx0 + 4, ry0 + 5, passage);
        }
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

    // Empty space shut inside the walls (a walled-off alley's middle, a
    // block left solid) is wall too: only the outside is space.
    static unsigned char outside[MAP_MAX_H][MAP_MAX_W];
    static short qx[MAP_MAX_W * MAP_MAX_H], qy[MAP_MAX_W * MAP_MAX_H];
    memset(outside, 0, sizeof(outside));
    int head = 0, tail = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            if ((x == 0 || y == 0 || x == m->w - 1 || y == m->h - 1) && m->tiles[y][x].kind == TILE_VOID) {
                outside[y][x] = 1;
                qx[tail] = (short)x; qy[tail++] = (short)y;
            }
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    while (head < tail) {
        int x = qx[head], y = qy[head++];
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (!in_map(m, nx, ny) || outside[ny][nx] || m->tiles[ny][nx].kind != TILE_VOID) continue;
            outside[ny][nx] = 1;
            qx[tail] = (short)nx; qy[tail++] = (short)ny;
        }
    }
    /* What is left is shut in. A small pocket is filled; a big one (inside
       a loop of tunnels) stays open space, as the tunnels' sides are. */
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            if (m->tiles[y][x].kind != TILE_VOID || outside[y][x]) continue;
            head = tail = 0;
            outside[y][x] = 2;
            qx[tail] = (short)x; qy[tail++] = (short)y;
            while (head < tail) {
                int cx = qx[head], cy = qy[head++];
                for (int k = 0; k < 4; k++) {
                    int nx = cx + DX[k], ny = cy + DY[k];
                    if (!in_map(m, nx, ny) || outside[ny][nx] || m->tiles[ny][nx].kind != TILE_VOID) continue;
                    outside[ny][nx] = 2;
                    qx[tail] = (short)nx; qy[tail++] = (short)ny;
                }
            }
            if (tail <= 40)
                for (int i = 0; i < tail; i++) m->tiles[qy[i]][qx[i]].kind = TILE_WALL;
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
    if (still_connected(m, ax, ay, scope, x, x + tw - 1, y)) return 1;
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
    for (int t = 1; t < THEME_BRIDGE; t++)   // the stations' themes (a ship's bridge is never on one)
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

/* The five underways, each its own place: what it is called, how it is laid
   out, what its walls and junk are. (Its deck and palette are deck_art's,
   by the same index; who lives there is deep.c's.) */
typedef struct {
    const char* name;
    int spine;               // rooms along the way across
    int big;                 // of those, the big open spaces
    int big_w, big_h;        // a big space's least size (up to half again)
    int hall_w, hall_h;      // a hall's
    int sides, sides_extra;  // side rooms off the way: at least, and up to this many more
    int side_big;            // in 4, that a side room is a big space
    int spurs;               // tries at dead ends
    int pillars;             // in 4, a pillar at each spot of a big space's grid
    int crate_area;          // a crate for cover for every this many tiles of a room (0: none)
    int edge_percent;        // of the wall's foot, what may be furnished
    int narrow;              // in 10, that a service way is only two wide (the rest three or four)
    Theme dressing;          // what furnishes it
    FaceStyle face;          // its walls
} DeepStyle;

static const DeepStyle DEEP_STYLES[DEEP_STYLE_COUNT] = {
    // The Hub to Foundry Row: the plain old service ways, halls on a long run.
    { "Service Tunnels",  4, 1, 20, 15, 10,  9, 2, 2, 1, 14, 3, 90,  8, 2, THEME_TUNNEL,  FACE_ENGINE },
    // Foundry Row to Far Reach: the foundry's guts, cramped, twisting, full of dead ends.
    { "Foundry Underworks", 5, 1, 16, 13,  8,  8, 3, 3, 0, 30, 2, 120, 10, 4, THEME_ENGINE,  FACE_ENGINE },
    // Exchange to Old Spire: freight vaults, big open floors stacked with cargo.
    { "Freight Vaults",   3, 3, 24, 17, 12, 10, 1, 2, 3,  6, 1, 60,  8, 1, THEME_STORAGE, FACE_CARGO },
    // Old Spire to Lantern Deck: the old grow decks, gone wild.
    { "Overgrown Hydroponics", 4, 2, 18, 15, 12, 11, 2, 2, 2, 10, 1, 0, 10, 2, THEME_HYDRO, FACE_HYDRO },
    // Gate Ward to Drift End: a sealed military annex, long halls of pillars.
    { "Sealed Annex",     5, 2, 22, 16,  9,  9, 2, 1, 1, 10, 4, 0,  6, 1, THEME_SERVERS, FACE_BULKHEAD },
};

static FaceStyle face_style_of(const StationMap* m, int x, int y) {
    const Tile* t = tile_at((StationMap*)m, x, y);
    if (m->deep_floor > 0) return DEEP_STYLES[m->deep_style].face;
    if (t->passage >= 0) return FACE_ENGINE;
    switch (t->theme) {
        case THEME_STORAGE: return FACE_CARGO;
        case THEME_HYDRO:   return FACE_HYDRO;
        case THEME_ENGINE:  return FACE_ENGINE;
        case THEME_SERVERS: return FACE_ENGINE;
        case THEME_MEDBAY:
        case THEME_LAB:     return FACE_CLEAN;
        case THEME_GALLEY:  return FACE_QUARTERS;
        case THEME_HOME:    return FACE_QUARTERS;   // only a ship's quarters: a station's homes are buildings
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
    for (int t = 0; t < THEME_BRIDGE; t++)
        for (int l = 0; l < LIST_KINDS; l++) dealt[t][l] = roll(64);

    for (int b = 0; b < m->building_count; b++) {
        Building* bd = &m->buildings[b];
        const DistrictLayout* L = NULL;
        for (int i = 0; i < m->district_count; i++) if (m->layout[i].district == bd->district) L = &m->layout[i];
        if (!L) continue;
        int ax = L->ax, ay = L->ay;
        Theme theme = building_theme(bd);
        if (bd->kind == BUILDING_SHOP && bd->arrive_x >= 0 && bd->dest != DEST_HANGAR)
            paint_region(m, bd->arrive_x - 1, bd->arrive_y, bd->arrive_x + 1, bd->arrive_y + 1, REGION_MAT);
        if (bd->dest == DEST_HANGAR) {
            for (int y = bd->y0; y <= bd->y1; y++)
                for (int x = bd->x0; x <= bd->x1; x++) tile_at(m, x, y)->theme = THEME_BAY;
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
        int ax = L->ax, ay = L->ay;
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
        int ax = L->ax, ay = L->ay;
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
    int ax = hub->ax, ay = hub->ay;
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

static unsigned made_serial[STATION_MAP_COUNT];
static unsigned edit_serial;   // any deck's decor or furniture changed: what was drawn of it is stale
unsigned station_map_made_serial(int map) {
    return (map >= 0 && map < STATION_MAP_COUNT ? made_serial[map] : 0u) + edit_serial * 7919u;
}

void station_map_generate_cave(unsigned seed, int cursed) {
    StationMap* m = &maps[STATION_MAP_CAVE];
    made_serial[STATION_MAP_CAVE]++;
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
    *ax = hub->ax;
    *ay = hub->ay;
}

// Where someone has to be able to stand, or step through.
static int must_stay_clear(const StationMap* m, int x, int y) {
    static const int DX[5] = { 0, 1, -1, 0, 0 }, DY[5] = { 0, 0, 0, 1, -1 };
    for (int k = 0; k < 5; k++)
        if (tile_at((StationMap*)m, x + DX[k], y + DY[k])->kind == TILE_DOOR) return 1;
    for (int b = 0; b < m->building_count; b++) {
        const Building* bd = &m->buildings[b];
        if ((bd->arrive_x == x && bd->arrive_y == y) || (bd->keeper_x == x && bd->keeper_y == y)) return 1;
        if ((bd->refiner_x == x && bd->refiner_y == y) || (bd->refiner_use_x == x && bd->refiner_use_y == y)) return 1;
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

/* Rows of deck a standing piece lies over: 2 for those drawn lengthwise up
   the floor (beds, the medical bed, the stretcher), 1 for everything else,
   whose tall art is height and can be walked behind. */
static int floor_rows(int id, int kind) {
    if (!id) return kind == TILE_BED ? 2 : 1;   // the dice's: a bed is one of those beds
    const PropDef* p = decor_prop(id);
    if (!p) return 1;
    if (!strncmp(p->name, "bed_", 4) || !strcmp(p->name, "med_bed") || !strcmp(p->name, "stretcher")) return 2;
    return 1;
}

/* A standing piece blocks every tile it covers at least half of: its own
   tiles, the rows behind them it lies over, and -- nudged half a tile back
   (NUDGE_X/Y go from half a tile back to a quarter on) -- half of the column
   to its left, the row above, or both and the corner. All but its own tiles
   are its extra tiles, (x, y) pairs into out; returns how many. */
#define SHOVE_MAX 24
static int shove_tiles(int id, int kind, int nudge, int x, int y, int out[][2]) {
    int tw = floor_width(id), n = 0;
    int left = NUDGE_X(nudge) <= -2, up = NUDGE_Y(nudge) <= -2;
    int rows = floor_rows(id, kind) + up;
    for (int r = 0; r < rows; r++)
        for (int k = left ? -1 : 0; k < tw && n < SHOVE_MAX; k++) {
            if (r == 0 && k >= 0) continue;   // its own
            out[n][0] = x + k; out[n][1] = y - r; n++;
        }
    return n;
}

// Counts a piece's extra tiles in (+1) or out (-1).
static void shove(StationMap* m, int id, int kind, int nudge, int x, int y, int dir) {
    int extra[SHOVE_MAX][2], n = shove_tiles(id, kind, nudge, x, y, extra);
    for (int i = 0; i < n; i++) {
        if (!in_map(m, extra[i][0], extra[i][1])) continue;
        Tile* t = &m->tiles[extra[i][1]][extra[i][0]];
        if (dir > 0) t->shoved++;
        else if (t->shoved) t->shoved--;
    }
}

// Every count from scratch, from the pieces standing on the map now.
static void recount_shoves(StationMap* m) {
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) m->tiles[y][x].shoved = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            const Tile* t = &m->tiles[y][x];
            if (standing_kind(t->kind) && t->prop != PROP_COVERED)
                shove(m, t->prop, t->kind, t->nudge[DECOR_PROP], x, y, +1);
        }
}

// Floor cut off before a piece goes down, to judge the piece by what it adds.
static int cut_before = 0;

static void check_way(StationMap* m, int x, int y, int tw) {
    const Tile* at = &m->tiles[y][x];
    int extra[SHOVE_MAX][2], n = shove_tiles(at->prop, at->kind, at->nudge[DECOR_PROP], x, y, extra);
    for (int i = 0; i < n; i++)
        if (must_stay_clear(m, extra[i][0], extra[i][1])) {
            snprintf(warning, sizeof(warning), "In the way: a doorway, a counter, a seat or a stop needs that spot");
            return;
        }
    for (int k = 0; k < tw; k++)
        if (must_stay_clear(m, x + k, y)) {
            snprintf(warning, sizeof(warning), "In the way: a doorway, a counter, a seat or a stop needs that spot");
            return;
        }
    int ax, ay;
    anchor_of(m, &ax, &ay);
    // Only what this piece cuts off: a corner already shut away by
    // something else is no reason to refuse everything after it.
    if (!tile_open(&m->tiles[ay][ax]) || cut_off(m, ax, ay, -2) > cut_before)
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
            // By hand, not where another piece is already half over.
            for (int k = 0; k < tw && strict; k++)
                if (m->tiles[y][x + k].shoved) return 0;
            if (strict) {
                int ax, ay;
                anchor_of(m, &ax, &ay);
                cut_before = tile_open(&m->tiles[ay][ax]) ? cut_off(m, ax, ay, -2) : 0;
            }
            // Half over a tile behind it: that has to be open deck, and no doorway.
            int extra[SHOVE_MAX][2], n = shove_tiles(id, kind, nudge, x, y, extra);
            for (int i = 0; i < n && strict; i++) {
                if (!in_map(m, extra[i][0], extra[i][1])) return 0;
                const Tile* e = &m->tiles[extra[i][1]][extra[i][0]];
                if (!is_deck(e) || e->kind == TILE_DOOR || !tile_open(e)) return 0;   // nor half over another piece
            }
            for (int k = 0; k < tw; k++) {
                Tile* t = &m->tiles[y][x + k];
                t->under = t->kind == TILE_FLOOR ? 0 : t->kind;
                t->kind = (unsigned char)kind;
                t->prop = (unsigned short)(k ? PROP_COVERED : id);
            }
            m->tiles[y][x].nudge[DECOR_PROP] = (unsigned char)(nudge & 15);
            shove(m, id, kind, nudge, x, y, +1);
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
            shove(m, t->prop, t->kind, t->nudge[DECOR_PROP], x, y, -1);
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
    edit_serial++;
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
    edit_serial++;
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

int station_map_piece_covers(int id, int kind, int nudge, int x, int y, int tx, int ty) {
    if (ty == y && tx >= x && tx < x + floor_width(id)) return 1;
    int extra[SHOVE_MAX][2], n = shove_tiles(id, kind, nudge, x, y, extra);
    for (int i = 0; i < n; i++) if (extra[i][0] == tx && extra[i][1] == ty) return 1;
    return 0;
}

int station_map_piece_over(int x, int y, int* ax, int* ay) {
    const StationMap* m = &maps[current];
    if (!in_map(m, x, y) || !m->tiles[y][x].shoved) return 0;
    // Its anchor is on this row or up to two below, from a little left to one right.
    for (int dy = 0; dy <= 2; dy++)
        for (int dx = -4; dx <= 1; dx++) {
            int px = x + dx, py = y + dy;
            if (!in_map(m, px, py)) continue;
            const Tile* t = &m->tiles[py][px];
            if (!standing_kind(t->kind) || t->prop == PROP_COVERED) continue;
            if (station_map_piece_covers(t->prop, t->kind, t->nudge[DECOR_PROP], px, py, x, y)) {
                *ax = px;
                *ay = py;
                return 1;
            }
        }
    return 0;
}

int station_map_piece_rows(int x, int y) {
    const StationMap* m = &maps[current];
    if (!in_map(m, x, y)) return 1;
    const Tile* t = &m->tiles[y][x];
    return standing_kind(t->kind) && t->prop != PROP_COVERED ? floor_rows(t->prop, t->kind) : 1;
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
    edit_serial++;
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

static const Property* property_of(const StationMap* m, int building) {
    for (int i = 0; i < m->property_count; i++)
        if (m->properties[i].building == building) return &m->properties[i];
    return NULL;
}

static int inside_building(const Building* b, int x, int y) {
    return x > b->x0 && x < b->x1 && y > b->y0 && y < b->y1;
}

/* What a layout file holds of (x, y): a property's inside as it was made,
   whatever a save has put there since; nothing of the starter quarters,
   which are built after the file is read: they have "home" lines of their
   own (write_home_lines, load_home_lines). NULL to leave out. */
static const Tile* layout_tile(const StationMap* m, int x, int y) {
    const Tile* t = &m->tiles[y][x];
    int b = t->building;
    if (b < 0) return t;
    const Building* bd = &m->buildings[b];
    if (!inside_building(bd, x, y)) return t;
    if (bd->kind == BUILDING_HOME) return NULL;
    const Property* p = property_of(m, b);
    return p ? &p->base[y - bd->y0][x - bd->x0] : t;
}

/* The starter quarters' furniture, as "home <layer> <x> <y> ..." with x, y
   from the room's corner: the room is made after the rest of the file is
   read, wherever it fits, so it's furnished from these then (load_home_lines). */
static void write_home_lines(FILE* f, const StationMap* m) {
    for (int b = 0; b < m->building_count; b++) {
        const Building* bd = &m->buildings[b];
        if (bd->kind != BUILDING_HOME) continue;
        for (int layer = 0; layer < DECOR_LAYERS; layer++)
            for (int y = bd->y0 + 1; y < bd->y1; y++)
                for (int x = bd->x0 + 1; x < bd->x1; x++) {
                    const Tile* t = &m->tiles[y][x];
                    int flip = get_orient(t, layer), nudge = t->nudge[layer];
                    if (layer == DECOR_PROP) {
                        if (!standing_kind(t->kind) || t->prop == PROP_COVERED) continue;
                        const PropDef* p = decor_prop(t->prop);
                        fprintf(f, "home prop %d %d %s %d %d %s\n", x - bd->x0, y - bd->y0, p ? p->name : "-", flip, nudge, kind_word(t->kind));
                    } else {
                        int id = *layer_field((Tile*)t, layer);
                        if (!decor_prop(id)) continue;
                        fprintf(f, "home %s %d %d %s %d %d\n", LAYER_WORDS[layer], x - bd->x0, y - bd->y0, decor_prop(id)->name, flip, nudge);
                    }
                }
        return;   // there is only the one
    }
}

// The starter quarters furnished from the layout's "home" lines: how many pieces went in.
static int load_home_lines(StationMap* m, int station, const Building* bd) {
    char path[96];
    station_map_layout_path(station, path, sizeof(path));
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    char line[160];
    int placed = 0, any = 0;
    for (int layer = 0; layer < DECOR_LAYERS; layer++) {
        rewind(f);
        while (fgets(line, sizeof(line), f)) {
            char word[16], name[64], kind[16] = "crate";
            int x, y, flip = 0, nudge = 0;
            if (strncmp(line, "home ", 5)) continue;
            if (sscanf(line + 5, "%15s %d %d %63s %d %d %15s", word, &x, &y, name, &flip, &nudge, kind) < 4) continue;
            any = 1;
            if (strcmp(word, LAYER_WORDS[layer])) continue;
            int crate = !strcmp(name, "-");
            int id = crate ? 0 : decor_find(name);
            if (crate ? layer != DECOR_PROP : !id) continue;
            if (!inside_building(bd, bd->x0 + x, bd->y0 + y)) continue;
            if (editor_place(m, layer, id, flip, nudge, word_kind(kind), bd->x0 + x, bd->y0 + y, 0)) placed++;
        }
    }
    fclose(f);
    return any ? (placed ? placed : -1) : 0;   // -1: there were lines, none fit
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
                const Tile* t = layout_tile(m, x, y);
                if (!t) continue;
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
    write_home_lines(f, m);
    for (int i = 0; i < m->spot_count; i++)
        fprintf(f, "person %s %d %d %s\n", m->spots[i].phase ? "night" : "day", m->spots[i].x, m->spots[i].y,
                m->spots[i].name);
    int ok = !ferror(f);
    fclose(f);
    return ok;
}

static int load_layout(StationMap* m, int station) {
    char path[96];
    station_map_layout_path(station, path, sizeof(path));
    FILE* f = fopen(path, "r");
    if (!f) return 0;

    char line[160];
    int w = -1, h = -1, furniture = 0;
    while (fgets(line, sizeof(line), f)) {
        if (w < 0 && sscanf(line, "size %d %d", &w, &h) != 2) w = -1;
        if (!strncmp(line, "furniture", 9)) furniture = 1;
    }
    if (w != m->w || h != m->h) {
        fprintf(stderr, "%s: made for a %dx%d map, this one is %dx%d; not used\n", path, w, h, m->w, m->h);
        fclose(f);
        return 0;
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
    return 1;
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
    int above = L->square_above;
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

/* ---- ore refiners: the "refiner" piece, in an ore trader's shop ---- */

static int refiner_art(int id) {
    static int refiner = -1;
    if (refiner < 0) refiner = decor_find("refiner");
    return id && id != PROP_COVERED && id == refiner;
}

static int shop_has_refiner(StationMap* m, int b) {
    const Building* bd = &m->buildings[b];
    for (int y = bd->y0; y <= bd->y1; y++)
        for (int x = bd->x0; x <= bd->x1; x++) {
            const Tile* t = tile_at(m, x, y);
            if (t->building == b && refiner_art(t->prop)) return 1;
        }
    return 0;
}

/* Every refiner shop the dice or a layout left without a refiner gets
   one: on its usual spot if that is free (an old layout's crate there, saved
   when the refiner was a fixed crate, makes way), else the free spot in the
   shop nearest it. Nothing anyone put down is moved. */
static void place_refiners(StationMap* m) {
    int id = decor_find("refiner");
    if (!id) return;
    for (int b = 0; b < m->building_count; b++) {
        Building* bd = &m->buildings[b];
        bd->refines = bd->refiner_x >= 0;
        if (!bd->refines || shop_has_refiner(m, b)) continue;
        Tile* t = tile_at(m, bd->refiner_x, bd->refiner_y);
        if (t->kind == TILE_CRATE && !t->prop && !t->top) t->kind = TILE_FLOOR;
        if (editor_place(m, DECOR_PROP, id, 0, 0, TILE_CRATE, bd->refiner_x, bd->refiner_y, 0)) continue;
        int best = -1, bx = 0, by = 0;
        for (int y = bd->y0; y <= bd->y1; y++)
            for (int x = bd->x0; x <= bd->x1; x++) {
                if (tile_at(m, x, y)->building != b || !can_stand_on(m, x, y) || must_stay_clear(m, x, y)) continue;
                int d = abs(x - bd->refiner_x) + abs(y - bd->refiner_y);
                if (best < 0 || d < best) { best = d; bx = x; by = y; }
            }
        if (best >= 0) editor_place(m, DECOR_PROP, id, 0, 0, TILE_CRATE, bx, by, 0);
    }
}

/* ---- the versus sim: a weapons console in each hangar bay ----

   Any "console_weapons_on" standing in a hangar bay is one: face it to
   challenge whoever is playing with you (station_mode.c). A bay the dice or
   a layout left without one is given one in its corner by the way in. */

static int versus_art(int id) {
    static int art = -1;
    if (art < 0) art = decor_find("console_weapons_on");
    return id && id != PROP_COVERED && id == art;
}

static void place_versus(StationMap* m) {
    int id = decor_find("console_weapons_on");
    if (!id) return;
    for (int b = 0; b < m->building_count; b++) {
        const Building* bd = &m->buildings[b];
        if (bd->kind != BUILDING_SHOP || bd->dest != DEST_HANGAR) continue;
        int have = 0;
        for (int y = bd->y0; y <= bd->y1 && !have; y++)
            for (int x = bd->x0; x <= bd->x1 && !have; x++)
                if (tile_at(m, x, y)->building == b && versus_art(tile_at(m, x, y)->prop)) have = 1;
        if (have) continue;
        // Against the bottom wall, by the crates at the way in; else the nearest free spot.
        int ux = bd->x1 - 4, uy = bd->y1 - 1, tw = floor_width(id);
        int best = -1, bx = 0, by = 0;
        for (int y = bd->y0; y <= bd->y1; y++)
            for (int x = bd->x0; x <= bd->x1; x++) {
                int ok = 1;
                for (int k = 0; k < tw && ok; k++) {
                    const Tile* t = tile_at(m, x + k, y);
                    ok = t->building == b && t->kind == TILE_FLOOR && !t->prop && !t->top &&
                         can_stand_on(m, x + k, y) && !must_stay_clear(m, x + k, y) &&
                         can_stand_on(m, x + k, y - 1);   // and room to stand at it
                }
                if (!ok) continue;
                int d = abs(x - ux) + abs(y - uy);
                if (best < 0 || d < best) { best = d; bx = x; by = y; }
            }
        if (best >= 0) editor_place(m, DECOR_PROP, id, 0, 0, TILE_CRATE, bx, by, 0);
    }
}

int station_map_versus_at(int x, int y) {
    StationMap* m = &maps[current];
    if (!in_map(m, x, y)) return 0;
    while (x > 0 && tile_at(m, x, y)->prop == PROP_COVERED) x--;
    const Tile* t = tile_at(m, x, y);
    if (!versus_art(t->prop) || t->building < 0 || t->building >= m->building_count) return 0;
    const Building* bd = &m->buildings[t->building];
    return bd->kind == BUILDING_SHOP && bd->dest == DEST_HANGAR;
}

/* ---- the hostel ----

   The empty quarters by each station's port become its hostel once the map
   is built (so nothing about the station's shape changes, and hand-made
   layouts still fit). Beds go along its back wall if it has none. */

static void place_hostel(StationMap* m, int station) {
    int port = geo_port_district(station), b = -1;
    for (int i = 0; i < m->building_count && b < 0; i++)
        if (m->buildings[i].kind == BUILDING_FOR_SALE && m->buildings[i].district == port) b = i;
    for (int i = 0; i < m->building_count && b < 0; i++)
        if (m->buildings[i].kind == BUILDING_FOR_SALE) b = i;
    if (b < 0) return;
    Building* bd = &m->buildings[b];
    bd->kind = BUILDING_HOSTEL;
    rebuild_beds(m);
    if (bd->bed_count > 0) return;
    for (int y = bd->y0 + 1; y < bd->y1 && bd->bed_count < BUILDING_MAX_BEDS; y++)
        for (int x = bd->x0 + 1; x < bd->x1 && bd->bed_count < BUILDING_MAX_BEDS; x++) {
            Tile* t = tile_at(m, x, y);
            if (t->building != b || t->kind != TILE_FLOOR || t->prop || t->top) continue;
            TileKind above = (TileKind)tile_at(m, x, y - 1)->kind;
            if (above != TILE_WALL && above != TILE_FACE) continue;
            if (must_stay_clear(m, x, y) || abs(x - bd->door_x) <= 1) continue;
            // A bed's width apart, so each can be reached.
            int close = 0;
            for (int k = 0; k < bd->bed_count; k++) if (abs(bd->bed_x[k] - x) < 2 && bd->bed_y[k] == y) close = 1;
            if (close || !can_stand_on(m, x, y + 1)) continue;
            t->kind = TILE_BED;
            if (!still_connected(m, 0, 0, -2, x, x, y)) { t->kind = TILE_FLOOR; continue; }
            bd->bed_x[bd->bed_count] = x;
            bd->bed_y[bd->bed_count] = y;
            bd->bed_count++;
        }
}

int station_map_hostel(int station) {
    if (station < 0 || station >= GEO_STATION_COUNT) return -1;
    const StationMap* m = &maps[station];
    for (int b = 0; b < m->building_count; b++) if (m->buildings[b].kind == BUILDING_HOSTEL) return b;
    return -1;
}

int station_map_quiet_spot(int station, unsigned pick, int* x, int* y) {
    if (station < 0 || station >= GEO_STATION_COUNT) return 0;
    StationMap* m = &maps[station];
    int n = 0;
    for (int pass = 0; pass < 2; pass++) {
        int k = 0;
        for (int ty = 0; ty < m->h; ty++)
            for (int tx = 0; tx < m->w; tx++) {
                const Tile* t = tile_at(m, tx, ty);
                // Out of doors in a district, off the main street (the tunnels are shut).
                if (t->district < 0 || t->building >= 0 || t->kind != TILE_FLOOR || t->prop ||
                    m->street[ty][tx] != 1 || must_stay_clear(m, tx, ty)) continue;
                // Floor on at least two sides: on the way through, not in a corner.
                int open = 0;
                for (int d = 0; d < 4; d++) {
                    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
                    open += tile_at(m, tx + DX[d], ty + DY[d])->kind == TILE_FLOOR;
                }
                if (open < 2) continue;
                if (pass == 1 && k++ == (int)(pick % (unsigned)n)) { *x = tx; *y = ty; return 1; }
                if (pass == 0) n++;
            }
        if (n == 0) return 0;
    }
    return 0;
}

int station_map_refiner_at(int x, int y) {
    StationMap* m = &maps[current];
    if (!in_map(m, x, y)) return -1;
    // A wide piece is known by its left end.
    while (x > 0 && tile_at(m, x, y)->prop == PROP_COVERED) x--;
    const Tile* t = tile_at(m, x, y);
    if (!refiner_art(t->prop) || t->building < 0 || t->building >= m->building_count) return -1;
    return m->buildings[t->building].refines ? t->building : -1;
}


/* ---- the starter quarters ----

   A new player's first home: one small room off the port's main street, its
   back to the station's north hull, so its window looks out on the stars.
   Built into the empty hull once everything else is laid out, so no other
   building, and no layout file, moves an inch. */

#define STARTER_INSIDE 6        // six tiles by six inside the walls
#define STARTER_SPAN   (STARTER_INSIDE + 1)

static void build_starter_home(StationMap* m) {
    const DistrictLayout* L = &m->layout[0];
    int hangar = -1;
    for (int b = 0; b < m->building_count; b++)
        if (m->buildings[b].kind == BUILDING_SHOP && m->buildings[b].dest == DEST_HANGAR) hangar = b;
    int best = -1, bx = 0, by = 0, bdoor = 0;
    for (int y0 = 1; y0 + STARTER_SPAN < m->h - 1; y0++)
        for (int x0 = 1; x0 + STARTER_SPAN < m->w - 1; x0++) {
            int x1 = x0 + STARTER_SPAN, y1 = y0 + STARTER_SPAN, ok = 1;
            // Open hull for it and a tile round it; its east wall may be one already there.
            for (int y = y0 - 1; y <= y1 + 1 && ok; y++)
                for (int x = x0 - 1; x < x1 && ok; x++)
                    if (m->tiles[y][x].kind != TILE_VOID) ok = 0;
            for (int y = y0; y <= y1 && ok; y++) {
                const Tile* t = &m->tiles[y][x1];
                if (t->kind != TILE_VOID && t->kind != TILE_WALL) ok = 0;
            }
            // Nothing but space to the north.
            for (int y = 0; y < y0 && ok; y++)
                for (int x = x0; x <= x1 && ok; x++)
                    if (m->tiles[y][x].kind != TILE_VOID) ok = 0;
            if (!ok) continue;
            // A door in the east wall, onto the main street's deck.
            for (int dy = y0 + 1 + FACE_ROWS; dy < y1; dy++) {
                const Tile* out = &m->tiles[dy][x1 + 1];
                if (out->kind != TILE_FLOOR || out->district != L->district || out->building >= 0 || out->passage >= 0) continue;
                if (!m->street[dy][x1 + 1]) continue;
                int score = hangar >= 0 ? abs(x1 - m->buildings[hangar].door_x) + abs(dy - m->buildings[hangar].door_y) : 0;
                if (best < 0 || score < best) { best = score; bx = x0; by = y0; bdoor = dy; }
            }
        }
    if (best < 0 || m->building_count >= MAX_BUILDINGS) return;

    short index = (short)m->building_count++;
    Building* b = &m->buildings[index];
    memset(b, 0, sizeof(*b));
    b->kind = BUILDING_HOME;
    b->dest = DEST_NONE;
    b->district = L->district;
    b->x0 = bx; b->y0 = by; b->x1 = bx + STARTER_SPAN; b->y1 = by + STARTER_SPAN;
    b->keeper_x = b->keeper_y = b->arrive_x = b->arrive_y = -1;
    b->refiner_x = b->refiner_y = b->refiner_use_x = b->refiner_use_y = -1;
    for (int y = b->y0; y <= b->y1; y++)
        for (int x = b->x0; x <= b->x1; x++) {
            Tile* t = &m->tiles[y][x];
            int edge = x == b->x0 || x == b->x1 || y == b->y0 || y == b->y1;
            if (edge) {
                if (t->kind == TILE_VOID) {
                    t->kind = TILE_WALL;
                    t->building = -1;
                    t->district = (signed char)L->district;
                }
                continue;
            }
            int row = y - b->y0;   // the north wall's front, then the deck
            *t = (Tile){ .kind = row <= FACE_ROWS ? TILE_FACE : TILE_FLOOR, .dest = DEST_NONE,
                         .district = (signed char)L->district, .passage = -1, .building = index,
                         .face = (unsigned char)(row <= FACE_ROWS ? row : 0), .theme = THEME_HOME };
        }
    Tile* door = &m->tiles[bdoor][b->x1];
    door->kind = TILE_DOOR;
    door->building = index;
    door->theme = THEME_HOME;
    b->door_x = b->x1; b->door_y = bdoor; b->door_dx = 1; b->door_dy = 0;

    // Its furniture as decorate mode left it (the layout's "home" lines), if
    // it did; else a bed and a chest, a table with the catalog on it, a rug,
    // a poster, and the window.
    if (load_home_lines(m, 0, b) > 0) { rebuild_beds(m); return; }
    int ix = b->x0 + 1, wall = b->y0 + 1, deck = b->y0 + 1 + FACE_ROWS;
    editor_place(m, DECOR_WALL,  decor_find("viewport_stars"), 0, 0, 0, ix + 2, wall, 0);
    editor_place(m, DECOR_WALL,  decor_find("poster_planet"), 0, 0, 0, ix + 4, wall, 0);
    editor_place(m, DECOR_PROP,  decor_find("bed_blue"), 0, 0, TILE_BED, ix, deck, 0);
    editor_place(m, DECOR_PROP,  decor_find("crate_small"), 0, 0, TILE_CRATE, ix + 1, deck, 0);
    editor_place(m, DECOR_PROP,  decor_find("table_round_small"), 0, 0, TILE_TABLE, ix + 4, deck, 0);
    editor_place(m, DECOR_TOP,   decor_find("datapad"), 0, 0, 0, ix + 4, deck, 0);
    editor_place(m, DECOR_DECAL, decor_find("rug_round"), 0, 0, 0, ix + 2, deck + 2, 0);
    rebuild_beds(m);
}

// Every home a player could own, its inside kept as it is now.
static void register_properties(StationMap* m) {
    m->property_count = 0;
    for (int b = 0; b < m->building_count && m->property_count < PROPERTY_MAX; b++) {
        const Building* bd = &m->buildings[b];
        if (bd->kind != BUILDING_FOR_SALE && bd->kind != BUILDING_HOME) continue;
        if (bd->x1 - bd->x0 + 1 > PROPERTY_TILES || bd->y1 - bd->y0 + 1 > PROPERTY_TILES) continue;
        Property* p = &m->properties[m->property_count++];
        p->building = b;
        for (int y = bd->y0; y <= bd->y1; y++)
            for (int x = bd->x0; x <= bd->x1; x++) p->base[y - bd->y0][x - bd->x0] = m->tiles[y][x];
    }
}

int station_map_property_count(int station) {
    return station >= 0 && station < GEO_STATION_COUNT ? maps[station].property_count : 0;
}

int station_map_property_building(int station, int i) {
    if (i < 0 || i >= station_map_property_count(station)) return -1;
    return maps[station].properties[i].building;
}

int station_map_property_inside(int station, int building, int x, int y) {
    if (station < 0 || station >= GEO_STATION_COUNT) return 0;
    const StationMap* m = &maps[station];
    if (!property_of(m, building)) return 0;
    return inside_building(&m->buildings[building], x, y);
}

void station_map_property_reset(int station, int building) {
    edit_serial++;
    if (station < 0 || station >= GEO_STATION_COUNT) return;
    StationMap* m = &maps[station];
    const Property* p = property_of(m, building);
    if (!p) return;
    const Building* bd = &m->buildings[building];
    for (int y = bd->y0 + 1; y < bd->y1; y++)
        for (int x = bd->x0 + 1; x < bd->x1; x++) m->tiles[y][x] = p->base[y - bd->y0][x - bd->x0];
    recount_shoves(m);
    rebuild_beds(m);
}

int station_map_property_read(int station, int building, HomePiece* out, int max) {
    if (station < 0 || station >= GEO_STATION_COUNT) return 0;
    StationMap* m = &maps[station];
    if (!property_of(m, building)) return 0;
    const Building* bd = &m->buildings[building];
    int n = 0;
    for (int layer = 0; layer < DECOR_LAYERS; layer++)
        for (int y = bd->y0 + 1; y < bd->y1; y++)
            for (int x = bd->x0 + 1; x < bd->x1 && n < max; x++) {
                Tile* t = &m->tiles[y][x];
                const PropDef* p;
                if (layer == DECOR_PROP) {
                    if (!standing_kind(t->kind) || t->prop == PROP_COVERED) continue;
                    p = decor_prop(t->prop);
                } else {
                    p = decor_prop(*layer_field(t, layer));
                    if (!p) continue;
                }
                HomePiece* h = &out[n++];
                memset(h, 0, sizeof(*h));
                snprintf(h->name, sizeof(h->name), "%s", p ? p->name : "-");
                h->layer = (unsigned char)layer;
                h->kind = (unsigned char)(layer == DECOR_PROP ? t->kind : 0);
                h->orient = (unsigned char)get_orient(t, layer);
                h->nudge = t->nudge[layer];
                h->x = (signed char)(x - bd->x0);
                h->y = (signed char)(y - bd->y0);
            }
    return n;
}

int station_map_property_write(int station, int building, const HomePiece* in, int n) {
    edit_serial++;
    if (station < 0 || station >= GEO_STATION_COUNT) return 0;
    StationMap* m = &maps[station];
    if (!property_of(m, building)) return 0;
    const Building* bd = &m->buildings[building];
    for (int y = bd->y0 + 1; y < bd->y1; y++)
        for (int x = bd->x0 + 1; x < bd->x1; x++) {
            Tile* t = &m->tiles[y][x];
            if (standing_kind(t->kind)) t->kind = t->under ? t->under : TILE_FLOOR;
            t->under = 0;
            t->prop = t->wall = t->decal = t->top = 0;
            t->flip = 0;
            memset(t->nudge, 0, sizeof(t->nudge));
        }
    int placed = 0;
    for (int layer = 0; layer < DECOR_LAYERS; layer++)   // standing things first: the tops sit on them
        for (int i = 0; i < n; i++) {
            const HomePiece* h = &in[i];
            if (h->layer != layer) continue;
            int x = bd->x0 + h->x, y = bd->y0 + h->y;
            if (!inside_building(bd, x, y)) continue;
            int id = strcmp(h->name, "-") ? decor_find(h->name) : 0;
            if (layer != DECOR_PROP && !id) continue;
            if (layer == DECOR_PROP && !id && strcmp(h->name, "-")) continue;   // art gone from the game
            if (editor_place(m, layer, id, h->orient, h->nudge, h->kind, x, y, 0)) placed++;
        }
    recount_shoves(m);
    rebuild_beds(m);
    return placed;
}

int station_map_piece_inside(int building, int layer, int id, int orient, int x, int y) {
    const StationMap* m = &maps[current];
    if (!property_of(m, building)) return 0;
    const Building* bd = &m->buildings[building];
    int from = x, to = x;
    if (layer == DECOR_PROP) to = x + floor_width(id) - 1;
    if (layer == DECOR_WALL) { int reach = wall_reach(id, orient); from = x - reach; to = x + reach; }
    return inside_building(bd, from, y) && inside_building(bd, to, y);
}


/* ---- the underways ----

   The back ways between districts are shut off now: a closed door in each
   district's wall where its tunnel met it, and behind it, rather than one
   fixed tunnel, a floor made afresh each time you go through (deep.h). The
   tunnels are still laid out above, so the dice run as they always have and
   every station (and every hand layout) comes out as before; here they are
   cleared away. */

static void add_portal(StationMap* m, PortalKind kind, int x, int y, int w, int h,
                       int passage, int side, int fx, int fy, Facing face) {
    if (m->portal_count >= (int)(sizeof(m->portals) / sizeof(m->portals[0]))) return;
    StationPortal* p = &m->portals[m->portal_count++];
    *p = (StationPortal){ kind, x, y, w, h, passage, side, fx, fy, (int)face };
}

static void close_passages(StationMap* m) {
    m->portal_count = 0;
    for (int k = 0; k + 1 < m->district_count; k++) {
        const DistrictLayout* a = &m->layout[k];
        const DistrictLayout* b = &m->layout[k + 1];
        for (int y = 0; y < m->h; y++)
            for (int x = a->x1 + 1; x <= b->x0 - 1; x++)
                m->tiles[y][x] = (Tile){ .kind = TILE_VOID, .dest = DEST_NONE, .district = -1,
                                         .passage = -1, .building = -1 };
        int ya = a->east_y0 + FACE_ROWS, yb = b->street_y0 + FACE_ROWS;
        for (int r = 0; r < 2; r++) {
            Tile* t = &m->tiles[ya + r][a->x1];
            t->kind = TILE_WALL; t->face = 0;
            t = &m->tiles[yb + r][b->x0];
            t->kind = TILE_WALL; t->face = 0;
        }
        add_portal(m, PORTAL_GATE, a->x1, ya, 1, 2, k, 0, a->x1 - 1, ya, FACE_RIGHT);
        add_portal(m, PORTAL_GATE, b->x0, yb, 1, 2, k, 1, b->x0 + 1, yb, FACE_LEFT);
    }
}

int station_map_portal_count_in(int map) {
    return map >= 0 && map < STATION_MAP_COUNT ? maps[map].portal_count : 0;
}

const StationPortal* station_map_portal_in(int map, int i) {
    if (i < 0 || i >= station_map_portal_count_in(map)) return NULL;
    return &maps[map].portals[i];
}

int station_map_portal_at(int x, int y) {
    const StationMap* m = &maps[current];
    for (int i = 0; i < m->portal_count; i++) {
        const StationPortal* p = &m->portals[i];
        if (x >= p->x && x < p->x + p->w && y >= p->y && y < p->y + p->h) return i;
    }
    return -1;
}

const StationPortal* station_map_find_portal(int map, PortalKind kind, int passage, int side) {
    for (int i = 0; i < station_map_portal_count_in(map); i++) {
        const StationPortal* p = &maps[map].portals[i];
        if (p->kind != kind) continue;
        if (passage >= 0 && p->passage != passage) continue;
        if (side >= 0 && p->side != side) continue;
        return p;
    }
    return NULL;
}

int station_map_passage_count_in(int station) {
    return station >= 0 && station < GEO_STATION_COUNT ? maps[station].passage_count : 0;
}

int station_map_deep_style_of(int station, int passage) {
    int k = passage < 0 ? 0 : passage;
    for (int s = 0; s < station && s < GEO_STATION_COUNT; s++) k += maps[s].passage_count;
    return k % DEEP_STYLE_COUNT;
}

const char* station_map_deep_style_name(int style) {
    return DEEP_STYLES[(style % DEEP_STYLE_COUNT + DEEP_STYLE_COUNT) % DEEP_STYLE_COUNT].name;
}

const char* station_map_passage_name_in(int station, int passage) {
    return station_map_deep_style_name(station_map_deep_style_of(station, passage));
}

void station_map_passage_ends_in(int station, int passage, int* west, int* east) {
    *west = *east = -1;
    if (station < 0 || station >= GEO_STATION_COUNT) return;
    const StationMap* m = &maps[station];
    if (passage < 0 || passage + 1 >= m->district_count) return;
    *west = m->layout[passage].district;
    *east = m->layout[passage + 1].district;
}

#define DEEP_W     124
#define DEEP_H      60
#define DEEP_SPINE_MAX 6


static void deep_room(StationMap* m, Rect* r, int cx, int cy, int w, int h) {
    r->x0 = cx - w / 2; r->x1 = r->x0 + w - 1;
    r->y0 = cy - h / 2; r->y1 = r->y0 + h - 1;
    if (r->x0 < 3) { r->x1 += 3 - r->x0; r->x0 = 3; }
    if (r->x1 > m->w - 4) { r->x0 -= r->x1 - (m->w - 4); r->x1 = m->w - 4; }
    if (r->y0 < 2) { r->y1 += 2 - r->y0; r->y0 = 2; }
    if (r->y1 > m->h - 3) { r->y0 -= r->y1 - (m->h - 3); r->y1 = m->h - 3; }
    carve_tunnel(m, r->x0, r->y0, r->x1, r->y1, 0);
}

/* Pillars through a big room, in a loose grid: something to fight round.
   Each is two wide, and its front takes the two rows under it. */
static void pillars(StationMap* m, const Rect* r, int odds) {
    for (int py = r->y0 + FACE_ROWS + 3; py + FACE_ROWS + 3 <= r->y1; py += 6)
        for (int px = r->x0 + 4; px + 5 <= r->x1; px += 6 + roll(2))
            if (roll(4) < odds) {
                set_kind(m, px, py, TILE_WALL);
                set_kind(m, px + 1, py, TILE_WALL);
            }
}

/* Service ways down here: two wide now and then, mostly three or four. An
   east-west run is walked on rows y .. y + w - 1, its wall's front above. */
static int way_width(const DeepStyle* S) {
    if (roll(10) < S->narrow) return 2;
    return roll(5) < 3 ? 3 : 4;
}

static void wide_hrun(StationMap* m, int xa, int xb, int y, int w) {
    carve_tunnel(m, xa, y - FACE_ROWS, xb + w - 2, y + w - 1, 0);
}

static void wide_vrun(StationMap* m, int x, int ya, int yb, int w) {
    carve_tunnel(m, x, ya, x + w - 1, yb + w - 2, 0);
}

// A tile's distance from the west door, along the floor; -1 cut off.
static int walk_distance(const StationMap* m, int sx, int sy, int tx, int ty) {
    static short dist[MAP_MAX_H][MAP_MAX_W];
    static short qx[MAP_MAX_W * MAP_MAX_H], qy[MAP_MAX_W * MAP_MAX_H];
    for (int y = 0; y < m->h; y++) for (int x = 0; x < m->w; x++) dist[y][x] = -1;
    int head = 0, tail = 0;
    dist[sy][sx] = 0; qx[tail] = (short)sx; qy[tail++] = (short)sy;
    while (head < tail) {
        int x = qx[head], y = qy[head++];
        if (x == tx && y == ty) return dist[y][x];
        static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (!in_map(m, nx, ny) || dist[ny][nx] >= 0 || !tile_open(&m->tiles[ny][nx])) continue;
            dist[ny][nx] = (short)(dist[y][x] + 1);
            qx[tail] = (short)nx; qy[tail++] = (short)ny;
        }
    }
    return -1;
}

// A 2 x 2 patch of bare floor in the room, nearest its middle, or 0.
static int clear_patch(const StationMap* m, const Rect* r, int* hx, int* hy) {
    int cx = (r->x0 + r->x1) / 2, cy = (r->y0 + r->y1) / 2, best = -1;
    for (int y = r->y0 + 1; y < r->y1; y++)
        for (int x = r->x0 + 1; x < r->x1; x++) {
            int ok = 1;
            for (int dy = -1; dy <= 2 && ok; dy++)
                for (int dx = -1; dx <= 2 && ok; dx++) {
                    const Tile* t = tile_at((StationMap*)m, x + dx, y + dy);
                    if (t->kind != TILE_FLOOR || t->prop || reserved[y + dy][x + dx]) ok = 0;
                }
            if (!ok) continue;
            int d = abs(x - cx) + abs(y - cy);
            if (best < 0 || d < best) { best = d; *hx = x; *hy = y; }
        }
    return best >= 0;
}

void station_map_generate_deep(int floor, unsigned seed, int style, int hatch, int teleport) {
    if (floor < 1 || floor > DEEP_FLOORS) return;
    made_serial[STATION_MAP_DEEP + floor - 1]++;
    style = (style % DEEP_STYLE_COUNT + DEEP_STYLE_COUNT) % DEEP_STYLE_COUNT;
    const DeepStyle* S = &DEEP_STYLES[style];
    StationMap* m = &maps[STATION_MAP_DEEP + floor - 1];
    unsigned saved = rng;
    rng = seed * 2654435761u + 0xD0u + (unsigned)floor * 0x9E3779B1u;

    memset(m, 0, sizeof(*m));
    m->w = DEEP_W;
    m->h = DEEP_H;
    m->deep_floor = floor;
    m->deep_style = style;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            m->tiles[y][x] = (Tile){ .kind = TILE_VOID, .dest = DEST_NONE, .district = -1, .passage = -1, .building = -1 };

    /* The way across: rooms one after another west to east, a big open
       space or two among them (the rest halls), joined by service ways two
       wide that climb and drop between them. */
    Rect rooms[MAX_STORES];
    int count = 0;
    const int SPINE = S->spine < 2 ? 2 : S->spine > DEEP_SPINE_MAX ? DEEP_SPINE_MAX : S->spine;
    int is_big[DEEP_SPINE_MAX] = { 0 };
    for (int made = 0, tries = 0; made < S->big && made < SPINE && tries < 50; tries++) {
        int i = roll(SPINE);
        if (!is_big[i]) { is_big[i] = 1; made++; }
    }
    int ys[DEEP_SPINE_MAX];
    int span = (m->w - 32) / (SPINE - 1);
    for (int i = 0; i < SPINE; i++) {
        int cx = 16 + i * span;
        int big = is_big[i];
        int w = big ? S->big_w + roll(S->big_w / 2 + 1) : S->hall_w + roll(S->hall_w / 2 + 1);
        int h = big ? S->big_h + roll(S->big_h / 3 + 1) : S->hall_h + roll(S->hall_h / 3 + 1);
        if (w > span - 5) w = span - 5;   // never into the next
        ys[i] = 12 + roll(m->h - 24);
        deep_room(m, &rooms[count], cx, ys[i], w, h);
        ys[i] = (rooms[count].y0 + rooms[count].y1) / 2 + 1;   // walked across here
        if (big) pillars(m, &rooms[count], S->pillars);
        count++;
    }
    for (int i = 0; i + 1 < SPINE; i++) {
        const Rect* a = &rooms[i];
        const Rect* b = &rooms[i + 1];
        int xa = (a->x0 + a->x1) / 2, xb = (b->x0 + b->x1) / 2;
        int lo = a->x1 + 2, hi = b->x0 - 3;
        int bend = hi > lo ? lo + roll(hi - lo + 1) : (a->x1 + b->x0) / 2;
        int w = way_width(S);
        wide_hrun(m, xa, bend + 1, ys[i], w);
        wide_vrun(m, bend, ys[i] < ys[i + 1] ? ys[i] : ys[i + 1], ys[i] > ys[i + 1] ? ys[i] : ys[i + 1], w);
        wide_hrun(m, bend, xb, ys[i + 1], w);
    }
    // In at the west end; out at the east, on floor 1.
    int yw = ys[0], ye = ys[SPINE - 1];
    // The doors are two tall: the way up to them is three, its foot at the door's.
    carve_tunnel(m, 2, yw - FACE_ROWS, rooms[0].x0, yw + 2, 0);
    if (floor == 1) carve_tunnel(m, rooms[SPINE - 1].x1, ye - FACE_ROWS, m->w - 3, ye + 2, 0);

    // Side rooms off the way, down service ways of their own: halls, and now
    // and then one more big space.
    int side_first = count;
    for (int n = 0, made = 0, want = S->sides + roll(S->sides_extra + 1); n < 60 && made < want && count < MAX_STORES; n++) {
        int big = roll(4) < S->side_big;
        int w = big ? S->big_w - 4 + roll(5) : S->hall_w - 2 + roll(5), h = big ? S->big_h - 2 + roll(3) : S->hall_h - 1 + roll(3);
        int x0 = 3 + roll(m->w - w - 6), y0 = 2 + roll(m->h - h - 4);
        if (!void_box(m, x0 - 2, y0 - 2, x0 + w + 1, y0 + h + 1)) continue;
        int hx = x0 + w / 2, hy = y0 + h / 2 + 1, fx = 0, fy = 0;
        if (!nearest_way(m, 0, hx, hy, &fx, &fy)) break;
        Rect* r = &rooms[count];
        *r = (Rect){ x0, y0, x0 + w - 1, y0 + h - 1 };
        carve_tunnel(m, r->x0, r->y0, r->x1, r->y1, 0);
        if (big) pillars(m, r, S->pillars);
        int ry = fy < r->y0 + FACE_ROWS ? fy : fy > r->y1 ? fy : hy, ww = way_width(S);
        if (fy < r->y0 + FACE_ROWS || fy > r->y1) {
            wide_vrun(m, hx, hy < fy ? hy : fy, hy > fy ? hy : fy, ww);
            ry = fy;
        }
        if (fx != hx) wide_hrun(m, hx < fx ? hx : fx, hx < fx ? fx + 1 : hx + 1, ry, ww);
        count++;
        made++;
    }

    // Dead ends: short spurs off the ways, now and then into a little room.
    for (int n = 0; n < S->spurs; n++) {
        int x = 4 + roll(m->w - 8), y = 2 + roll(m->h - 4);
        if (m->tiles[y][x].passage != 0) continue;
        static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
        int k = roll(4), len = 3 + roll(5), sw = way_width(S) - 1;   // across: 1..3 more
        int x0 = x + DX[k] * 2, y0 = y + DY[k] * 2;
        int x1 = x + DX[k] * (len + 1) + (DY[k] ? sw : 0);
        int y1 = y + DY[k] * (len + 1) + (DX[k] ? sw : 0);
        if (!void_box(m, x0, y0, x1, y1)) continue;
        carve_tunnel(m, x + DX[k], y + DY[k], x1, y1, 0);
        if (roll(2)) {
            int rx0 = x1 - 2 + DX[k] * 2, ry0 = y1 - 3 + DY[k] * 3;
            if (void_box(m, rx0, ry0, rx0 + 4, ry0 + 5)) carve_tunnel(m, rx0, ry0, rx0 + 4, ry0 + 5, 0);
        }
    }

    finish_walls(m);
    add_faces(m);
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            if (m->tiles[y][x].kind != TILE_VOID) {
                m->tiles[y][x].passage = 0;
                m->tiles[y][x].theme = (unsigned char)S->dressing;
            }

    // The ways in and out: doors in the end walls, the rows of the way.
    memset(reserved, 0, sizeof(reserved));
    add_portal(m, floor == 1 ? PORTAL_EXIT : PORTAL_UP, 1, yw, 1, 2, -1, 0, 2, yw, FACE_LEFT);
    for (int dy = -1; dy <= 2; dy++) for (int dx = 2; dx <= 4; dx++) reserve(m, dx, yw + dy);
    if (floor == 1) {
        set_kind(m, m->w - 2, ye, TILE_WALL);
        set_kind(m, m->w - 2, ye + 1, TILE_WALL);
        add_portal(m, PORTAL_EXIT, m->w - 2, ye, 1, 2, -1, 1, m->w - 3, ye, FACE_RIGHT);
        for (int dy = -1; dy <= 2; dy++) for (int dx = 3; dx <= 5; dx++) reserve(m, m->w - dx, ye + dy);
    }
    set_kind(m, 1, yw, TILE_WALL);
    set_kind(m, 1, yw + 1, TILE_WALL);

    // The rooms' open floor, below their own wall's front, for who and what is in them.
    for (int i = 0; i < count; i++) {
        m->stores[i].r = rooms[i];
        m->stores[i].r.y0 += FACE_ROWS;
    }
    m->store_count = count;

    /* The hatch down: in whichever room is the longest walk from the way
       in, a side room if it has one; the teleporter, on deep floors that have
       one, in another. Both stand clear of everything. */
    int far = -1, far_d = -1, second = -1, second_d = -1;
    for (int i = 1; i < count; i++) {
        int hx, hy;
        if (!clear_patch(m, &m->stores[i].r, &hx, &hy)) continue;
        int d = walk_distance(m, 2, yw, hx, hy);
        if (d < 0) continue;
        if (i >= side_first) d += 40;   // tucked away rather than on the way
        if (d > far_d) { second = far; second_d = far_d; far = i; far_d = d; }
        else if (d > second_d) { second = i; second_d = d; }
    }
    int ax = 3, ay = yw;
    if (hatch && far >= 0) {
        int hx, hy;
        clear_patch(m, &m->stores[far].r, &hx, &hy);
        add_portal(m, PORTAL_HATCH, hx, hy, 2, 2, -1, -1, hx, hy + 2, FACE_UP);
        for (int dy = -1; dy <= 3; dy++) for (int dx = -1; dx <= 2; dx++) reserve(m, hx + dx, hy + dy);
    }
    int pad_room = hatch ? second : far;
    if (teleport && pad_room >= 0) {
        int hx, hy, id = decor_find("teleporter_pad");
        if (id > 0 && clear_patch(m, &m->stores[pad_room].r, &hx, &hy) &&
            place_prop(m, id, hx, hy, NULL, ax, ay, -2)) {
            int tw = decor_tiles_wide(id);
            add_portal(m, PORTAL_TELEPORT, hx, hy, tw, 1, -1, -1, hx, hy + 1, FACE_UP);
            for (int dy = -1; dy <= 2; dy++) for (int dx = -1; dx <= tw; dx++) reserve(m, hx + dx, hy + dy);
        }
    }

    // Dressed as the old tunnels were: pipes on the walls, junk along them,
    // and crates to duck behind out in the big spaces.
    Theme dress = S->dressing;
    int decals = decor_theme_list_size(dress, LIST_DECAL) > 0;
    int n = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w && n < SPOTS_MAX; x++) {
            Tile* t = &m->tiles[y][x];
            if (t->kind == TILE_FACE && t->face == 1 && roll(100) < 22)
                hang_dealt(m, roll(3) ? dress : THEME_TUNNEL, x, y);
            if (t->kind == TILE_FLOOR && !reserved[y][x] && roll(100) < 2)
                t->decal = (unsigned short)deal(decals && roll(2) ? dress : THEME_TUNNEL, LIST_DECAL);
            if (free_floor(m, x, y) && against_wall(m, x, y) && roll(100) < S->edge_percent) {
                spot_x[n] = x; spot_y[n] = y; n++;
            }
        }
    furnish_theme(m, dress, NULL, n, ax, ay, -2);
    // A centrepiece in a big space, if the kind of place has one.
    if (decor_theme_list_size(dress, LIST_MIDDLE) > 0)
        for (int i = 0; i < count; i++) {
            const Rect* r = &m->stores[i].r;
            if ((r->x1 - r->x0) < 16 || roll(3)) continue;
            int hx, hy;
            if (clear_patch(m, r, &hx, &hy)) place_prop(m, deal(dress, LIST_MIDDLE), hx, hy, NULL, ax, ay, -2);
        }
    for (int i = 0; i < count && S->crate_area > 0; i++) {
        const Rect* r = &m->stores[i].r;
        int area = (r->x1 - r->x0 + 1) * (r->y1 - r->y0 + 1);
        for (int k = area / S->crate_area, tries = 0; k > 0 && tries < 80; tries++) {
            int x = r->x0 + 1 + roll(r->x1 - r->x0 - 1), y = r->y0 + 1 + roll(r->y1 - r->y0 - 1);
            if (!free_floor(m, x, y)) continue;
            if (place_furniture(m, x, y, TILE_CRATE, ax, ay, -2)) k--;
        }
    }
    name_crates(m);

    rng = saved;
}

int station_map_is_deep(void)    { return maps[current].deep_floor > 0; }
int station_map_deep_style(void) { return maps[current].deep_floor > 0 ? maps[current].deep_style : -1; }
int station_map_deep_floor(void) { return maps[current].deep_floor; }
int station_map_is_away(void)    { return maps[current].is_cave || maps[current].deep_floor > 0 || current >= STATION_MAP_SHIP; }

/* ---- ship interiors ----

   A ship's inside, nose up: the helm at the top, the engines at the
   bottom. The smallest hulls are one cabin round the pilot's chair, with a
   bunk; a little bigger, a cockpit, a cabin and an engine bay one behind
   the other; bigger still, a bridge, a corridor down the middle with rooms
   either side, and an engine room across the stern. */

enum { SHIP_ROOM_CABIN, SHIP_ROOM_COCKPIT, SHIP_ROOM_BRIDGE, SHIP_ROOM_QUARTERS, SHIP_ROOM_CREW,
       SHIP_ROOM_CAPTAIN, SHIP_ROOM_GALLEY, SHIP_ROOM_MEDBAY, SHIP_ROOM_LAB, SHIP_ROOM_ARMORY,
       SHIP_ROOM_HOLD, SHIP_ROOM_SERVERS, SHIP_ROOM_ENGINE, SHIP_ROOM_SPINE };

typedef struct {
    Rect r;      // its floor, the wall's front rows along the top included
    int  kind;
    int  taper;  // the nose: its top rows cut in at both ends, a tile in every two rows, for this many rows
} ShipRoom;

// How far in from each side row y of the room starts: the nose's cut corners.
static int ship_inset(const ShipRoom* room, int y) {
    int r = y - room->r.y0;
    return r < room->taper ? (room->taper - r + 1) / 2 : 0;
}

static Theme ship_room_theme(int kind) {
    switch (kind) {
        case SHIP_ROOM_CABIN:
        case SHIP_ROOM_COCKPIT:
        case SHIP_ROOM_BRIDGE:   return THEME_BRIDGE;
        case SHIP_ROOM_QUARTERS:
        case SHIP_ROOM_CREW:
        case SHIP_ROOM_CAPTAIN:  return THEME_HOME;
        case SHIP_ROOM_GALLEY:   return THEME_GALLEY;
        case SHIP_ROOM_MEDBAY:   return THEME_MEDBAY;
        case SHIP_ROOM_LAB:      return THEME_LAB;
        case SHIP_ROOM_ARMORY:   return THEME_ARMORY;
        case SHIP_ROOM_HOLD:     return THEME_STORAGE;
        case SHIP_ROOM_SERVERS:  return THEME_SERVERS;
        case SHIP_ROOM_ENGINE:   return THEME_ENGINE;
        default:                 return THEME_TUNNEL;
    }
}

static void ship_floor(StationMap* m, const ShipRoom* room) {
    const Rect* r = &room->r;
    for (int y = r->y0; y <= r->y1; y++)
        for (int x = r->x0 + ship_inset(room, y); x <= r->x1 - ship_inset(room, y); x++) {
            if (!in_map(m, x, y)) continue;
            Tile* t = &m->tiles[y][x];
            t->kind = TILE_FLOOR;
            t->theme = (unsigned char)ship_room_theme(room->kind);
        }
}

// A piece by name, its left end at (x, y), if it fits and cuts nothing off.
static int ship_put(StationMap* m, const char* name, int x, int y, int ax, int ay) {
    int id = decor_find(name);
    return id > 0 && place_prop(m, id, x, y, NULL, ax, ay, -2);
}

// Pieces along the back wall (the first row under its front), from x0 every `step`.
static void ship_back_row(StationMap* m, const Rect* r, const char* const* names, int n, int x0, int step,
                          int ax, int ay) {
    for (int i = 0, x = x0; i < n && x <= r->x1; i++, x += step) ship_put(m, names[i], x, r->y0 + FACE_ROWS, ax, ay);
}

// The room's own pieces, by what it is: the furniture that makes it that room.
static void ship_room_pieces(StationMap* m, const ShipRoom* room, int cx, int ax, int ay) {
    const Rect* r = &room->r;
    int top = r->y0 + FACE_ROWS, w = r->x1 - r->x0 + 1;
    switch (room->kind) {
        case SHIP_ROOM_CABIN:
            ship_put(m, "console_small", r->x0, top, ax, ay);
            ship_put(m, "bed_blue", r->x1, r->y1, ax, ay);
            ship_put(m, "nightstand", r->x1 - 1, r->y1, ax, ay);
            ship_put(m, "suit_locker", r->x0, top + 6, ax, ay);   // by the wall, not in front of the windows
            // Along the walls amidships: something to eat and drink, somewhere to keep things.
            ship_put(m, "coffee_machine", r->x0, top + 4, ax, ay);
            ship_put(m, "food_dispenser", r->x1, top + 4, ax, ay);
            if (r->y1 - top >= 10) ship_put(m, "locker_grey", r->x1, top + 6, ax, ay);
            ship_put(m, "crate_small", r->x0, r->y1, ax, ay);
            break;
        case SHIP_ROOM_COCKPIT:
            ship_put(m, "console_small", r->x0, top, ax, ay);
            ship_put(m, "console_small", r->x1, top, ax, ay);
            break;
        case SHIP_ROOM_BRIDGE: {
            // Stations either side of the helm, each with its chair; the
            // captain's behind, with the star map, on a big enough bridge.
            int big = w >= 19;
            if (ship_put(m, "console_comms_on", cx - 5, top, ax, ay)) ship_put(m, "chair_crew_up", cx - 4, top + 1, ax, ay);
            if (ship_put(m, "console_weapons_on", cx + 4, top, ax, ay)) ship_put(m, "chair_crew_up", cx + 4, top + 1, ax, ay);
            if (big) {
                if (ship_put(m, "console_science_on", r->x0 + 1, top, ax, ay)) ship_put(m, "chair_crew_up", r->x0 + 2, top + 1, ax, ay);
                ship_put(m, "console_wide_on", r->x1 - 3, top, ax, ay);
                ship_put(m, "chair_captain_up", cx, top + 4, ax, ay);
                ship_put(m, "star_map_table", r->x0 + 2, top + 4, ax, ay);
                ship_put(m, "holo_ship", r->x1 - 4, top + 4, ax, ay);
            } else {
                ship_put(m, "chair_captain_up", cx, top + 4, ax, ay);
            }
            ship_put(m, "locker_row", r->x0, r->y1, ax, ay);
            break;
        }
        case SHIP_ROOM_QUARTERS: {
            // Two bunks: yours, and one for whoever comes along.
            // (Against the side walls: the middle of the back wall is the way in.)
            ship_put(m, "bed_blue", r->x0, top, ax, ay);
            ship_put(m, "nightstand", r->x0 + 1, top, ax, ay);
            ship_put(m, "bed_amber", r->x1, top, ax, ay);
            ship_put(m, "nightstand", r->x1 - 1, top, ax, ay);
            ship_put(m, "wardrobe", r->x1 - 1, r->y1, ax, ay);
            ship_put(m, "locker_grey", r->x0, r->y1, ax, ay);
            break;
        }
        case SHIP_ROOM_CREW: {
            // Bunks for a crew of four, a locker each.
            static const char* const BUNKS[] = { "bunk_stack", "bunk_stack", "bunk_stack", "bunk_stack" };
            ship_back_row(m, r, BUNKS, 4, r->x0, 2, ax, ay);
            for (int i = 0; i < 4; i++) ship_put(m, "locker_grey", r->x0 + i * 2, r->y1, ax, ay);
            break;
        }
        case SHIP_ROOM_CAPTAIN:
            ship_put(m, "bed_double", r->x0, top, ax, ay);
            ship_put(m, "nightstand", r->x0 + 2, top, ax, ay);
            ship_put(m, "desk_small", r->x1 - 1, top, ax, ay);
            ship_put(m, "chair_amber", r->x1 - 1, top + 1, ax, ay);
            ship_put(m, "bookshelf", r->x0, r->y1, ax, ay);
            ship_put(m, "plant_pot", r->x1, r->y1, ax, ay);
            break;
        case SHIP_ROOM_GALLEY: {
            static const char* const KITCHEN[] = { "fridge", "stove_cooking", "kitchen_counter", "kitchen_sink" };
            ship_back_row(m, r, KITCHEN, 4, r->x0, 1, ax, ay);
            ship_put(m, "coffee_brew", r->x1, top, ax, ay);
            if (r->y1 - top >= 4) ship_put(m, "table_mess", (r->x0 + r->x1) / 2 - 1, top + 3, ax, ay);
            break;
        }
        case SHIP_ROOM_MEDBAY: {
            static const char* const MED[] = { "med_bed", "iv_stand", "med_bed", "med_cabinet" };
            ship_back_row(m, r, MED, 4, r->x0, 1, ax, ay);
            ship_put(m, "sink_clean", r->x1, top, ax, ay);
            break;
        }
        case SHIP_ROOM_LAB: {
            static const char* const LAB[] = { "lab_bench", "centrifuge_spin", "console_science" };
            ship_back_row(m, r, LAB, 3, r->x0, 2, ax, ay);
            break;
        }
        case SHIP_ROOM_ARMORY: {
            static const char* const ARMS[] = { "weapon_rack", "suit_locker", "eva_suit", "locker_red" };
            ship_back_row(m, r, ARMS, 4, r->x0, 2, ax, ay);
            break;
        }
        case SHIP_ROOM_ENGINE:
            // A big engine room gets its reactor as its centrepiece (THEME_ENGINE's middle).
            if (w < 15) ship_put(m, "generator_on", cx - 1, top, ax, ay);
            break;
        default:
            break;
    }
}

/* Windows on the stars all along the wall ahead of the helm, wherever it is
   bare (the stars go by in flight: deck_art.c); not on the nose's cut
   corners, lower down. The red alarm goes on a corner: put there (`alarm`),
   or moved there off the windows' wall. `y0` is the top of the nose room,
   its wall's front included. */
static void nose_windows(StationMap* m, int x0, int x1, int y0, int alarm) {
    enum { MOST = 64 };
    int front[MOST], top = 1 << 20;
    if (x1 - x0 + 1 > MOST) x1 = x0 + MOST - 1;
    for (int x = x0; x <= x1; x++) {   // each column's wall front
        front[x - x0] = -1;
        for (int y = y0; y <= y0 + 8 && in_map(m, x, y + 1); y++) {
            const Tile* t = &m->tiles[y][x];
            if (t->kind == TILE_FACE && t->face == 1) { front[x - x0] = y; break; }
            if (t->kind == TILE_FLOOR) break;
        }
        if (front[x - x0] >= 0 && front[x - x0] < top) top = front[x - x0];
    }
    int corner = -1;   // the right-hand one, else the left
    for (int x = x0; x <= x1; x++) if (front[x - x0] > top) corner = x;
    int window = decor_find("viewport"), beacon = decor_find("alarm_beacon");
    for (int x = x0; x <= x1; x++) {
        if (front[x - x0] != top) continue;
        Tile* t = &m->tiles[top][x];
        if (corner >= 0 && beacon > 0 && t->wall == beacon) { t->wall = 0; alarm = 1; }
        hang(m, window, x, top);
    }
    if (alarm && corner >= 0 && beacon > 0) hang(m, beacon, corner, front[corner - x0]);
}

void station_map_generate_ship(int map, int hit, unsigned seed) {
    if (map < STATION_MAP_SHIP || map >= STATION_MAP_COUNT) return;
    made_serial[map]++;
    StationMap* m = &maps[map];
    unsigned saved = rng;
    rng = seed * 2654435761u + 0x5A1Bu;

    /* The rooms, by how big the hull is: long and narrow, nose up, the
       nose cut in at the corners (ShipRoom's taper). */
    enum { MARGIN = 3 };
    ShipRoom rooms[16];
    int n = 0, cx, doors_x[4], doors_y[4], doors = 0;
    int gaps_x[12], gaps_y[12], gaps = 0;   // ways from a side room into the corridor: their lowest row
    int lock_room = 0;                      // the room with the airlock in its west wall
    if (hit <= 19) {
        // Scout, Fighter: one long cabin, the helm in its nose and a bunk aft.
        int W = hit <= 17 ? 5 : 6, H = hit <= 17 ? 12 : 14;
        cx = MARGIN + W / 2;
        rooms[n++] = (ShipRoom){ { MARGIN, MARGIN, MARGIN + W - 1, MARGIN + H - 1 }, SHIP_ROOM_CABIN, W >= 6 ? 2 : 0 };
    } else if (hit <= 24) {
        // Support ship, Bomber: cockpit, cabin, engine bay, one behind the other.
        int W = hit <= 21 ? 7 : 8, Wc = W - 2;
        cx = MARGIN + W / 2;
        int x0c = cx - Wc / 2, y = MARGIN;
        rooms[n++] = (ShipRoom){ { x0c, y, x0c + Wc - 1, y + 6 }, SHIP_ROOM_COCKPIT, 2 };
        y += 8;
        rooms[n++] = (ShipRoom){ { MARGIN, y, MARGIN + W - 1, y + 9 }, SHIP_ROOM_QUARTERS, 0 };
        y += 11;
        rooms[n++] = (ShipRoom){ { x0c, y, x0c + Wc - 1, y + 5 }, SHIP_ROOM_ENGINE, 0 };
        for (int i = 0; i + 1 < n; i++) { doors_x[doors] = cx; doors_y[doors++] = rooms[i].r.y1 + 1; }
        lock_room = 1;
    } else {
        // Torpedo ship and up: a bridge, rooms either side of a corridor, the engine room.
        int large = hit > 40;
        int side = large ? 7 : hit >= 28 ? 6 : 5, W = 2 * side + 5;
        int Hb = large ? 10 : 8, Hp = large ? 8 : 7, He = large ? 8 : 7;
        static const int PAIRS_MID[3][2] = {
            { SHIP_ROOM_QUARTERS, SHIP_ROOM_GALLEY }, { SHIP_ROOM_HOLD, SHIP_ROOM_MEDBAY },
            { SHIP_ROOM_ARMORY, SHIP_ROOM_SERVERS } };
        static const int PAIRS_LARGE[4][2] = {
            { SHIP_ROOM_CREW, SHIP_ROOM_CAPTAIN }, { SHIP_ROOM_GALLEY, SHIP_ROOM_MEDBAY },
            { SHIP_ROOM_LAB, SHIP_ROOM_ARMORY }, { SHIP_ROOM_HOLD, SHIP_ROOM_SERVERS } };
        int pairs = large ? (hit >= 66 ? 4 : 3) : (hit >= 28 ? 3 : 2);
        cx = MARGIN + side + 2;
        int y = MARGIN;
        rooms[n++] = (ShipRoom){ { MARGIN, y, MARGIN + W - 1, y + Hb - 1 }, SHIP_ROOM_BRIDGE, large ? 6 : 4 };
        y += Hb + 1;
        int spine_y0 = y;
        for (int p = 0; p < pairs; p++) {
            const int* kinds = large ? PAIRS_LARGE[p] : PAIRS_MID[p];
            rooms[n++] = (ShipRoom){ { MARGIN, y, MARGIN + side - 1, y + Hp - 1 }, kinds[0], 0 };
            gaps_x[gaps] = MARGIN + side;         gaps_y[gaps++] = y + Hp - 1;
            rooms[n++] = (ShipRoom){ { MARGIN + side + 5, y, MARGIN + 2 * side + 4, y + Hp - 1 }, kinds[1], 0 };
            gaps_x[gaps] = MARGIN + side + 4;     gaps_y[gaps++] = y + Hp - 1;
            y += Hp + 1;
        }
        rooms[n++] = (ShipRoom){ { MARGIN + side + 1, spine_y0, MARGIN + side + 3, y - 2 }, SHIP_ROOM_SPINE, 0 };
        doors_x[doors] = cx; doors_y[doors++] = spine_y0 - 1;
        rooms[n++] = (ShipRoom){ { MARGIN, y, MARGIN + W - 1, y + He - 1 }, SHIP_ROOM_ENGINE, 0 };
        doors_x[doors] = cx; doors_y[doors++] = y - 1;
        lock_room = 0;
    }

    int w = 0, h = 0;
    for (int i = 0; i < n; i++) {
        if (rooms[i].r.x1 + 1 + MARGIN > w) w = rooms[i].r.x1 + 1 + MARGIN;
        if (rooms[i].r.y1 + 1 + MARGIN > h) h = rooms[i].r.y1 + 1 + MARGIN;
    }
    memset(m, 0, sizeof(*m));
    m->w = w < MAP_MAX_W ? w : MAP_MAX_W;
    m->h = h < MAP_MAX_H ? h : MAP_MAX_H;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            m->tiles[y][x] = (Tile){ .kind = TILE_VOID, .dest = DEST_NONE, .district = -1, .passage = -1, .building = -1 };

    for (int i = 0; i < n; i++) ship_floor(m, &rooms[i]);
    // Doors fore and aft (in the walls across the hull); open ways, four rows
    // tall (two of them the wall's front), from the side rooms to the corridor.
    for (int i = 0; i < doors; i++) {
        Tile* t = tile_at(m, doors_x[i], doors_y[i]);
        t->kind = TILE_DOOR;
        t->theme = THEME_TUNNEL;
    }
    for (int i = 0; i < gaps; i++)
        for (int k = 0; k < 4; k++) {
            Tile* t = tile_at(m, gaps_x[i], gaps_y[i] - k);
            t->kind = TILE_FLOOR;
            t->theme = THEME_TUNNEL;
        }
    finish_walls(m);
    add_faces(m);
    // The walls take after the room they face.
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            Tile* t = &m->tiles[y][x];
            if (t->kind != TILE_WALL || t->theme) continue;
            for (int dy = -1; dy <= 1 && !t->theme; dy++)
                for (int dx = -1; dx <= 1 && !t->theme; dx++) {
                    const Tile* o = tile_at(m, x + dx, y + dy);
                    if (o->kind != TILE_WALL && o->kind != TILE_VOID) t->theme = o->theme;
                }
        }

    // The pilot's chair, at the console under the nose.
    const Rect* fore = &rooms[0].r;
    int top = fore->y0 + FACE_ROWS;
    memset(reserved, 0, sizeof(reserved));
    find_reserved(m);
    int hx = cx, hy = top + 1;
    reserve_around(m, hx, hy + 1);
    int lock_y = rooms[lock_room].r.y1 - 1;
    int lx = rooms[lock_room].r.x0;
    for (int dy = -1; dy <= 1; dy++) for (int dx = 0; dx <= 1; dx++) reserve(m, lx + dx, lock_y + dy);
    for (int i = 0; i < gaps; i++)
        for (int k = 0; k < 2; k++)
            for (int dx = -1; dx <= 1; dx++) reserve(m, gaps_x[i] + dx, gaps_y[i] - k);
    int ax = hx, ay = hy + 1;
    // Where the deck is judged from (reachable from here, for furniture put down by hand).
    m->layout[0].ax = ax;
    m->layout[0].ay = ay;
    int beside = 0;   // the side of the helm a passenger's chair is on, in the same row (+1, -1, or 0 for none or both)
    // Never anything but the chair here: nothing is tried there first.
    reserved[hy][hx] = 0;
    place_prop(m, decor_find("chair_pilot_up"), hx, hy, NULL, ax, ay, -2);
    reserved[hy][hx] = 1;
    add_portal(m, PORTAL_HELM, hx, hy, 1, 1, -1, -1, hx, hy + 1, FACE_UP);
    /* The passengers' chairs, beside the helm and facing ahead with it: one
       in every ship, two in the big ones. If there is no room beside it, a
       row back. */
    {
        int want = hit > 40 ? 2 : 1, got = 0;
        static const int DX[4] = { 1, -1, 1, -1 }, DY[4] = { 0, 0, 2, 2 };
        for (int k = 0; k < 4 && got < want; k++) {
            int sx = hx + DX[k], sy = hy + DY[k];
            if (!in_map(m, sx, sy + 1) || m->tiles[sy][sx].kind != TILE_FLOOR || m->tiles[sy + 1][sx].kind != TILE_FLOOR) continue;
            if (k >= 2 && got && DX[k] == DX[k - 2]) continue;   // that side has one already
            reserved[sy][sx] = 0;
            int ok = place_prop(m, decor_find("chair_crew_up"), sx, sy, NULL, ax, ay, -2);
            reserved[sy][sx] = 1;
            if (!ok) continue;
            reserve(m, sx, sy + 1);
            add_portal(m, PORTAL_SEAT, sx, sy, 1, 1, -1, -1, sx, sy + 1, FACE_UP);
            if (k < 2) beside = got ? 0 : DX[k];
            got++;
        }
    }
    // The console across the front of the helm and the chair beside it.
    ship_put(m, "console_nav_on", beside > 0 ? hx : hx - 1, top, ax, ay);
    // The airlock, in the west wall.
    set_kind(m, lx - 1, lock_y, TILE_WALL);
    set_kind(m, lx - 1, lock_y + 1, TILE_WALL);
    add_portal(m, PORTAL_AIRLOCK, lx - 1, lock_y, 1, 2, -1, -1, lx, lock_y, FACE_LEFT);

    nose_windows(m, fore->x0, fore->x1, fore->y0, 1);

    // Each room's own furniture, then odds and ends of its kind along the walls.
    for (int i = 0; i < n; i++) {
        const ShipRoom* room = &rooms[i];
        ship_room_pieces(m, room, cx, ax, ay);
        if (room->kind == SHIP_ROOM_SPINE) continue;
        Theme theme = ship_room_theme(room->kind);
        Area a = { room->r.x0, room->r.y0 + FACE_ROWS, room->r.x1, room->r.y1 };
        hang_theme(m, theme, a.x0, a.x1, room->r.y0, room->kind == SHIP_ROOM_ENGINE ? 45 : 30);
        if (room->kind == SHIP_ROOM_CABIN || room->kind == SHIP_ROOM_COCKPIT) continue;   // no room for more
        int k = 0;
        for (int y = a.y0; y <= a.y1 && k < SPOTS_MAX; y++)
            for (int x = a.x0; x <= a.x1 && k < SPOTS_MAX; x++)
                if (free_floor(m, x, y) && against_wall(m, x, y)) { spot_x[k] = x; spot_y[k] = y; k++; }
        shuffle(spot_x, spot_y, k);
        int cap = (a.x1 - a.x0 + a.y1 - a.y0) / 4;
        furnish_theme(m, theme, room->kind == SHIP_ROOM_BRIDGE ? NULL : &a, k < cap ? k : cap, ax, ay, -2);
    }
    name_crates(m);

    for (int i = 0; i < n && i < MAX_STORES; i++) {
        m->stores[i].r = rooms[i].r;
        m->stores[i].r.y0 += FACE_ROWS;
    }
    m->store_count = n < MAX_STORES ? n : MAX_STORES;
    rng = saved;
}

/* A ship's furniture as a save keeps it (world.h's ShipDecor), off the map's
   corner: everything but the pilot's chair, which stays where the helm is. */
static int is_helm_tile(const StationMap* m, int x, int y) {
    for (int i = 0; i < m->portal_count; i++) {
        const StationPortal* p = &m->portals[i];
        if ((p->kind == PORTAL_HELM || p->kind == PORTAL_SEAT) && x == p->x && y == p->y) return 1;
    }
    return 0;
}

static int reading_all = 0;   // a hull's default furniture going out: the helm's and the seats' chairs too
int station_map_ship_read(int map, HomePiece* out, int max) {
    if (!station_map_ship_made(map)) return 0;
    StationMap* m = &maps[map];
    int n = 0;
    for (int layer = 0; layer < DECOR_LAYERS; layer++)
        for (int y = 0; y < m->h; y++)
            for (int x = 0; x < m->w && n < max; x++) {
                Tile* t = &m->tiles[y][x];
                const PropDef* p;
                if (layer == DECOR_PROP) {
                    if (!standing_kind(t->kind) || t->prop == PROP_COVERED || (is_helm_tile(m, x, y) && !reading_all)) continue;
                    p = decor_prop(t->prop);
                } else {
                    p = decor_prop(*layer_field(t, layer));
                    if (!p) continue;
                }
                HomePiece* h = &out[n++];
                memset(h, 0, sizeof(*h));
                snprintf(h->name, sizeof(h->name), "%s", p ? p->name : "-");
                h->layer = (unsigned char)layer;
                h->kind = (unsigned char)(layer == DECOR_PROP ? t->kind : 0);
                h->orient = (unsigned char)get_orient(t, layer);
                h->nudge = t->nudge[layer];
                h->x = (signed char)x;
                h->y = (signed char)y;
            }
    return n;
}

static int writing_default = 0;   // a hull's default furniture going in: just as it is, windows or none

/* A hull's default furniture puts the pilot's chair where it likes: the helm
   goes with it, and the passengers' seats are the crew chairs facing ahead in
   the nose room. */
static void reseat_helm(StationMap* m) {
    int k = 0;
    for (int i = 0; i < m->portal_count; i++)
        if (m->portals[i].kind != PORTAL_HELM && m->portals[i].kind != PORTAL_SEAT) m->portals[k++] = m->portals[i];
    m->portal_count = k;
    int hx = -1, hy = -1;
    for (int y = 0; y < m->h && hx < 0; y++)
        for (int x = 0; x < m->w && hx < 0; x++) {
            const PropDef* p = decor_prop(m->tiles[y][x].prop);
            if (standing_kind(m->tiles[y][x].kind) && p && !strncmp(p->name, "chair_pilot", 11)) { hx = x; hy = y; }
        }
    if (hx < 0) return;
    add_portal(m, PORTAL_HELM, hx, hy, 1, 1, -1, -1, hx, hy + 1, FACE_UP);
    m->layout[0].ax = hx;
    m->layout[0].ay = hy + 1;
    if (m->store_count <= 0) return;
    const Rect* fore = &m->stores[0].r;
    for (int y = fore->y0 - FACE_ROWS; y <= fore->y1; y++)
        for (int x = fore->x0; x <= fore->x1; x++) {
            const PropDef* p = decor_prop(m->tiles[y][x].prop);
            if (standing_kind(m->tiles[y][x].kind) && p && !strcmp(p->name, "chair_crew_up") && in_map(m, x, y + 1))
                add_portal(m, PORTAL_SEAT, x, y, 1, 1, -1, -1, x, y + 1, FACE_UP);
        }
}

int station_map_ship_write(int map, const HomePiece* in, int n) {
    edit_serial++;
    if (!station_map_ship_made(map)) return 0;
    StationMap* m = &maps[map];
    /* A hull's default: its chairs are the file's, the passengers' wherever it
       has them (none on their old tiles). Its pilot's chair too, if it has
       one; if not (saved before the chairs were), the helm's stays. */
    int moving_helm = writing_default, file_pilot = 0, old_hx = -1, old_hy = -1, old_chair = 0, old_orient = 0, old_kind = 0;
    if (writing_default) {
        for (int i = 0; i < n; i++) if (in[i].layer == DECOR_PROP && !strncmp(in[i].name, "chair_pilot", 11)) file_pilot = 1;
        for (int i = 0; i < m->portal_count; i++)
            if (m->portals[i].kind == PORTAL_HELM) { old_hx = m->portals[i].x; old_hy = m->portals[i].y; }
        if (old_hx >= 0) {
            old_chair = m->tiles[old_hy][old_hx].prop;
            old_orient = get_orient(&m->tiles[old_hy][old_hx], DECOR_PROP);
            old_kind = m->tiles[old_hy][old_hx].kind;
        }
    }
#define KEPT(x, y) (!moving_helm && is_helm_tile(m, x, y))
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            Tile* t = &m->tiles[y][x];
            if (KEPT(x, y)) continue;
            if (standing_kind(t->kind)) t->kind = t->under ? t->under : TILE_FLOOR;
            t->under = 0;
            t->prop = t->wall = t->decal = t->top = 0;
            t->flip = 0;
            t->shoved = 0;
            memset(t->nudge, 0, sizeof(t->nudge));
        }
    int placed = 0;
    for (int layer = 0; layer < DECOR_LAYERS; layer++)   // standing things first: the tops sit on them
        for (int i = 0; i < n; i++) {
            const HomePiece* h = &in[i];
            if (h->layer != layer || !in_map(m, h->x, h->y) || KEPT(h->x, h->y)) continue;
            int id = strcmp(h->name, "-") ? decor_find(h->name) : 0;
            if (layer != DECOR_PROP && !id) continue;
            if (layer == DECOR_PROP && !id && strcmp(h->name, "-")) continue;   // art gone from the game
            if (editor_place(m, layer, id, h->orient, h->nudge, h->kind, h->x, h->y, 0)) placed++;
        }
#undef KEPT
    if (moving_helm && !file_pilot && old_hx >= 0 && decor_prop(old_chair))
        editor_place(m, DECOR_PROP, old_chair, old_orient, 0, old_kind, old_hx, old_hy, 0);
    recount_shoves(m);
    rebuild_beds(m);
    if (moving_helm) reseat_helm(m);
    /* Kept from before every ship had its row of windows: given them now,
       where the wall ahead of the helm is bare. */
    int windows = 0;
    for (int i = 0; i < n; i++) if (in[i].layer == DECOR_WALL && !strcmp(in[i].name, "viewport")) windows = 1;
    if (!windows && m->store_count > 0 && !writing_default)
        nose_windows(m, m->stores[0].r.x0, m->stores[0].r.x1, m->stores[0].r.y0 - FACE_ROWS, 0);
    return placed;
}

void station_map_ship_layout_path(const char* class_name, char* out, size_t size) {
    char name[48];
    size_t k = 0;
    for (const char* c = class_name; *c && k + 1 < sizeof(name); c++)
        name[k++] = *c == ' ' ? '_' : (char)tolower((unsigned char)*c);
    name[k] = '\0';
    snprintf(out, size, "assets/layouts/ship_%s.txt", name);
}

int station_map_ship_layout_save(int map, const char* class_name) {
    if (!station_map_ship_made(map)) return 0;
    static HomePiece pieces[1024];
    reading_all = 1;
    int n = station_map_ship_read(map, pieces, 1024);
    reading_all = 0;
    char path[96];
    station_map_ship_layout_path(class_name, path, sizeof(path));
#ifdef _WIN32
    _mkdir("assets/layouts");
#else
    mkdir("assets/layouts", 0755);   // already there is fine
#endif
    FILE* f = fopen(path, "w");
    if (!f) return 0;
    const StationMap* m = &maps[map];
    fprintf(f, "# A %s's furniture, from decorate mode (F2, Page Up/Down to the ship). Every new one starts with it.\n", class_name);
    fprintf(f, "size %d %d\n", m->w, m->h);
    for (int i = 0; i < n; i++) {
        const HomePiece* h = &pieces[i];
        if (h->layer == DECOR_PROP)
            fprintf(f, "prop %d %d %s %d %d %s\n", h->x, h->y, h->name, h->orient, h->nudge, kind_word(h->kind));
        else
            fprintf(f, "%s %d %d %s %d %d\n", LAYER_WORDS[h->layer], h->x, h->y, h->name, h->orient, h->nudge);
    }
    int ok = !ferror(f);
    fclose(f);
    return ok;
}

int station_map_ship_layout_load(int map, const char* class_name) {
    if (!station_map_ship_made(map)) return 0;
    char path[96];
    station_map_ship_layout_path(class_name, path, sizeof(path));
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    static HomePiece pieces[1024];
    char line[160];
    int w = -1, h = -1, n = 0;
    while (fgets(line, sizeof(line), f) && n < 1024) {
        if (w < 0 && sscanf(line, "size %d %d", &w, &h) == 2) continue;
        char word[16], name[64], kind[16] = "crate";
        int x, y, flip = 0, nudge = 0;
        if (sscanf(line, "%15s %d %d %63s %d %d %15s", word, &x, &y, name, &flip, &nudge, kind) < 4) continue;
        int layer = -1;
        for (int l = 0; l < DECOR_LAYERS; l++) if (!strcmp(word, LAYER_WORDS[l])) layer = l;
        if (layer < 0) continue;
        HomePiece* p = &pieces[n++];
        memset(p, 0, sizeof(*p));
        snprintf(p->name, sizeof(p->name), "%.23s", name);
        p->layer = (unsigned char)layer;
        p->kind = (unsigned char)(layer == DECOR_PROP ? word_kind(kind) : 0);
        p->orient = (unsigned char)flip;
        p->nudge = (unsigned char)nudge;
        p->x = (signed char)x;
        p->y = (signed char)y;
    }
    fclose(f);
    const StationMap* m = &maps[map];
    if (w != m->w || h != m->h) {
        fprintf(stderr, "%s: made for a %dx%d ship, this one is %dx%d; not used\n", path, w, h, m->w, m->h);
        return 0;
    }
    writing_default = 1;
    station_map_ship_write(map, pieces, n);
    writing_default = 0;
    return 1;
}

// Whether a piece standing at (x, y), `tw` tiles wide, would be in the helm's or the airlock's way.
int station_map_ship_keep_clear(int x, int y, int tw) {
    const StationMap* m = &maps[current];
    if (current < STATION_MAP_SHIP) return 0;
    for (int i = 0; i < m->portal_count; i++) {
        const StationPortal* p = &m->portals[i];
        if (p->kind != PORTAL_HELM && p->kind != PORTAL_AIRLOCK && p->kind != PORTAL_SEAT) continue;
        for (int k = 0; k < tw; k++) {
            if (x + k == p->front_x && y == p->front_y) return 1;
            if ((p->kind == PORTAL_HELM || p->kind == PORTAL_SEAT) && x + k == p->x && y == p->y) return 1;
        }
    }
    return 0;
}

/* Where a ship can break (ship_wear.h): panels in the walls' lowest front
   row, each over a clear spot of deck to stand on and mend it from, spread
   out from bow to stern. Nothing in the way of the helm or the airlock. */
int station_map_ship_spots(int map, int* xs, int* ys, int max) {
    if (!station_map_ship_made(map) || max <= 0) return 0;
    StationMap* m = &maps[map];
    enum { MOST = 256 };
    int cx[MOST], cy[MOST], n = 0;
    for (int y = 1; y + 1 < m->h; y++)
        for (int x = 1; x + 1 < m->w && n < MOST; x++) {
            const Tile* t = &m->tiles[y][x];
            // Stood at from below (a front wall), or from the side (a side wall, lower half of it).
            int fx = x, fy = y + 1;
            if (t->kind == TILE_FACE && m->tiles[y + 1][x].kind == TILE_FLOOR) {
            } else if (t->kind == TILE_WALL && m->tiles[y - 1][x].kind == TILE_WALL && m->tiles[y][x + 1].kind == TILE_FLOOR &&
                       m->tiles[y - 1][x + 1].kind == TILE_FLOOR) {
                fx = x + 1; fy = y;
            } else if (t->kind == TILE_WALL && m->tiles[y - 1][x].kind == TILE_WALL && m->tiles[y][x - 1].kind == TILE_FLOOR &&
                       m->tiles[y - 1][x - 1].kind == TILE_FLOOR) {
                fx = x - 1; fy = y;
            } else continue;
            if (m->tiles[fy][fx].prop) continue;
            int in_way = 0;
            for (int i = 0; i < m->portal_count; i++) {
                const StationPortal* p = &m->portals[i];
                if ((p->front_x == fx && p->front_y == fy) || (p->x == fx && p->y == fy) ||
                    (abs(p->x - x) <= 1 && abs(p->y - y) <= 2)) in_way = 1;
            }
            if (in_way) continue;
            int near = 0;   // not two side by side, nor one over another
            for (int k = 0; k < n; k++) if (abs(cx[k] - x) <= 1 && abs(cy[k] - y) <= 1) near = 1;
            if (near) continue;
            cx[n] = x; cy[n] = y; n++;
        }
    if (n <= max) {
        for (int i = 0; i < n; i++) { xs[i] = cx[i]; ys[i] = cy[i]; }
        return n;
    }
    // Evenly through them, bow to stern (they were found row by row).
    for (int i = 0; i < max; i++) {
        int k = (int)(((long)i * 2 + 1) * n / (2L * max));
        xs[i] = cx[k]; ys[i] = cy[k];
    }
    return max;
}

int station_map_is_ship(void) { return current >= STATION_MAP_SHIP; }
int station_map_ship_add_piece(int map, const char* name) {
    if (map < STATION_MAP_SHIP || map >= STATION_MAP_COUNT || !maps[map].w) return 0;
    StationMap* m = &maps[map];
    int id = decor_find(name);
    if (id <= 0) return 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) if (m->tiles[y][x].prop == id) return 1;   // a layout has one already
    find_reserved(m);
    for (int i = 0; i < m->portal_count; i++) {   // the helm, the airlock, and the way to them
        const StationPortal* p = &m->portals[i];
        reserve_around(m, p->x, p->y);
        reserve_around(m, p->front_x, p->front_y);
    }
    int ax = m->layout[0].ax, ay = m->layout[0].ay;
    int ok = 0;
    for (int y = m->h - 1; y >= 0 && !ok; y--)
        for (int x = 0; x < m->w && !ok; x++)
            if (free_floor(m, x, y) && against_wall(m, x, y)) ok = place_prop(m, id, x, y, NULL, ax, ay, -2);
    memset(reserved, 0, sizeof(reserved));
    return ok;
}

void station_map_ship_remove_piece(int map, const char* name) {
    if (map < STATION_MAP_SHIP || map >= STATION_MAP_COUNT || !maps[map].w) return;
    StationMap* m = &maps[map];
    int id = decor_find(name);
    if (id <= 0) return;
    int tw = decor_tiles_wide(id);
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            if (m->tiles[y][x].prop != id) continue;
            for (int k = 0; k < tw && x + k < m->w; k++) {
                Tile* t = &m->tiles[y][x + k];
                t->prop = 0;
                if (t->kind == TILE_CRATE) t->kind = TILE_FLOOR;
            }
        }
}

int station_map_ship_made(int map) { return map >= STATION_MAP_SHIP && map < STATION_MAP_COUNT && maps[map].w > 0; }

int station_map_room_count_in(int map) {
    return map >= 0 && map < STATION_MAP_COUNT ? maps[map].store_count : 0;
}

void station_map_room_in(int map, int i, int* x0, int* y0, int* x1, int* y1) {
    const Rect* r = &maps[map].stores[i].r;
    *x0 = r->x0; *y0 = r->y0; *x1 = r->x1; *y1 = r->y1;
}

static void generate_station(int station) {
    StationMap* m = &maps[station];
    memset(m, 0, sizeof(*m));

    int districts[MAX_DISTRICTS];
    m->district_count = geo_station_districts(station, districts, MAX_DISTRICTS);
    m->h = MAP_MAX_H - 4;

    /* The towns' styles: shuffled, so a station has a mix and stations
       differ, the port's town any of them. */
    int styles[MAX_DISTRICTS];
    for (int i = 0; i < MAX_DISTRICTS; i++) styles[i] = i % STYLE_COUNT;
    for (int i = MAX_DISTRICTS - 1; i > 0; i--) {
        int j = roll(i + 1), t = styles[i];
        styles[i] = styles[j]; styles[j] = t;
    }

    // Side by side, each at its own height, so the tunnels have to climb.
    // The port has its hangar bay off its west end.
    int x = 1 + BAY_W + BAY_GAP;
    for (int i = 0; i < m->district_count; i++) {
        DistrictLayout* L = &m->layout[i];
        int h = HEIGHTS[geo_district(districts[i])->size] + roll(4);
        L->district = districts[i];
        L->style = styles[i];
        L->x0 = x;
        L->x1 = x + district_width(districts[i], h) - 1;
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
    int ax = hub->ax, ay = hub->ay;
    for (int y = 0; y < m->h; y++)
        for (int xx = 0; xx < m->w; xx++)
            if (m->tiles[y][xx].passage >= 0 && m->tiles[y][xx].kind == TILE_FLOOR && roll(28) == 0)
                place_furniture(m, xx, y, TILE_CRATE, ax, ay, -2);

    // Its own dice, so dressing one station never reshapes the next.
    unsigned saved = rng;
    rng = WORLD_SEED ^ (0x9E3779B1u * (unsigned)(station + 1));
    decorate(m);
    rng = saved;
    for (int i = 0; i < m->district_count; i++) build_tram_stop(m, &m->layout[i]);
    // A layout someone arranged by hand, if there is one, over the dice's.
    load_layout(m, station);
    place_refiners(m);
    place_versus(m);
    place_hostel(m, station);
    if (station == 0) build_starter_home(m);   // Kestrel Port: where everyone starts
    recount_shoves(m);   // pieces the layout nudged half onto their neighbours
    register_properties(m);
    close_passages(m);
}

void station_map_init(void) {
    rng = WORLD_SEED;
    back_rooms_made = 0;
    for (int s = 0; s < GEO_STATION_COUNT; s++) generate_station(s);
    current = 0;
}

void station_map_set_current(int station) {
    if (station >= 0 && station < STATION_MAP_COUNT) current = station;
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
    if (x < 0 || y < 0 || x >= maps[current].w || y >= maps[current].h) return 0;
    return tile_open(&maps[current].tiles[y][x]);
}

int station_map_passable_in(int station, int x, int y) {
    if (station < 0 || station >= GEO_STATION_COUNT) return 0;
    const StationMap* m = &maps[station];
    if (x < 0 || y < 0 || x >= m->w || y >= m->h) return 0;
    return tile_open(&m->tiles[y][x]);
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

int station_map_current_for(int who) { return *(int*)session_var_for(who, &current); }
void station_map_set_current_for(int who, int station) {
    if (station >= 0 && station < STATION_MAP_COUNT) *(int*)session_var_for(who, &current) = station;
}

/* Split screen: which station each player is on (session.h). The maps
   themselves are everyone's. */
SESSION_STATE(station_map,
    SESSION_VAR(current))
