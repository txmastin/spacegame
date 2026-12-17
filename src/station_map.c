#include "station_map.h"
#include "people.h"
#include "foe.h"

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

#define MAP_MAX_W      256
#define MAP_MAX_H       48
#define MAX_BUILDINGS   64
#define MAX_DISTRICTS    4
#define MAX_LEAVES      40
#define TUNNEL_GAP      14     // columns between neighbouring districts
#define MIN_BLOCK        7     // smallest block side, walls included
#define MAX_BLOCK       11     // blocks wider than this are divided again
#define LANE_MIN_DEPTH   9     // a block this deep may give its back to a lane
#define WORLD_SEED  0x5eed5u

typedef struct {
    unsigned char kind;       // TileKind
    signed char   dest;       // StationDest
    signed char   district;   // -1 in passages and void
    signed char   passage;    // -1 outside passages
    short         building;   // -1 outdoors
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
    int w, h;
    Tile tiles[MAP_MAX_H][MAP_MAX_W];
    unsigned char street[MAP_MAX_H][MAP_MAX_W];   // streets and alleys
    Building buildings[MAX_BUILDINGS];
    int building_count;
    DistrictLayout layout[MAX_DISTRICTS];
    int district_count;
    int passage_count;
} StationMap;

static StationMap maps[GEO_STATION_COUNT];
static int current = 0;

static const char* const PASSAGE_NAMES[] = {
    "Service Tunnel", "Cargo Crawlway", "Maintenance Deck"
};

/* Heights by size; widths come from how many buildings a district needs. */
static const int HEIGHTS[] = {
    [DSIZE_OUTPOST] = 19,
    [DSIZE_MEDIUM]  = 21,
    [DSIZE_LARGE]   = 23,
};
static const int FOR_SALE[] = { [DSIZE_OUTPOST] = 1, [DSIZE_MEDIUM] = 1, [DSIZE_LARGE] = 1 };
static const int HOMES[]    = { [DSIZE_OUTPOST] = 2, [DSIZE_MEDIUM] = 4, [DSIZE_LARGE] = 5 };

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
        outside = (Tile){ TILE_VOID, DEST_NONE, -1, -1, -1 };
        return &outside;
    }
    return &m->tiles[y][x];
}

static const Tile* tile_in(int station, int x, int y) {
    if (station < 0 || station >= GEO_STATION_COUNT) station = 0;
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
    Room r = { m, b, b->x0 + 1, b->y0 + 1, b->x1 - 1, b->y1 - 1, 0, 0 };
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
        int cw = 3;
        int cy = r.y0 + (h - cw) / 2 + roll(3) - 1;
        carve_street(m, r.x0, cy, r.x1, cy + cw - 1);
        L->street_y0 = cy;
        L->street_y1 = cy + cw - 1;
        divide(m, L, (Rect){ r.x0, r.y0, r.x1, cy - 1 }, 1);
        divide(m, L, (Rect){ r.x0, cy + cw, r.x1, r.y1 }, 1);
        return;
    }

    const int cw = 2;
    int can_v = w >= 2 * MIN_BLOCK + cw, can_h = h >= 2 * MIN_BLOCK + cw;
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
        int cy = r.y0 + MIN_BLOCK + roll(h - 2 * MIN_BLOCK - cw + 1);
        carve_street(m, r.x0, cy, r.x1, cy + cw - 1);
        divide(m, L, (Rect){ r.x0, r.y0, r.x1, cy - 1 }, depth + 1);
        divide(m, L, (Rect){ r.x0, cy + cw, r.x1, r.y1 }, depth + 1);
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
    int iw = r->x1 - r->x0 - 1, ih = r->y1 - r->y0 - 1;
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
        if (d != DEST_TRAM && d != DEST_MISSIONS && geo_district_has(district, (StationDest)d)) needed++;
    needed += FOR_SALE[def->size] + HOMES[def->size];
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
            carve_street(m, r->x0, r->y0, r->x1, r->y0 + 1);
            r->y0 += 2;
        } else if (door_dy[i] < 0 && r->y1 >= L->y1 - 1) {   // door above, back below
            carve_street(m, r->x0, r->y1 - 1, r->x1, r->y1);
            r->y1 -= 2;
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
        if (d != DEST_TRAM && d != DEST_MISSIONS && d != DEST_LOUNGE &&
            geo_district_has(district, (StationDest)d))
            shops[shop_count++] = (StationDest)d;

    int want = shop_count + FOR_SALE[def->size] + HOMES[def->size];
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
        if (used[i]) continue;
        if (touches_edge(L, &leaves[i]) && roll(3) == 0) continue;   // stays wall
        wall_block(m, &leaves[i], -1, district);
        int x, y;
        put_door(m, &leaves[i], door_dx[i], door_dy[i], &x, &y, -1);
        tile_at(m, x, y)->building = -1;
        used[i] = 4;
    }

    // The square's furniture: the tram stop and the contract board along
    // the side away from the street, a planter or two.
    L->tram_x = L->tram_y = -1;
    L->board_x = L->board_y = -1;
    if (square >= 0) {
        int above = L->py1 + 1 == L->street_y0;     // the square sits above the street
        int back = above ? L->py0 : L->py1;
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
    int ax = mid, ay = L->street_y0 + 1;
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
    int ya = a->street_y0 + 1, yb = b->street_y0 + 1;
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
    int ymid = 2 + roll(m->h - 6);

    carve_tunnel(m, sx, ya, bend1 + 1, ya + 1, passage);
    carve_tunnel(m, bend1, ya, bend1 + 1, ymid, passage);
    carve_tunnel(m, bend1, ymid, bend2 + 1, ymid + 1, passage);
    carve_tunnel(m, bend2, ymid, bend2 + 1, yb, passage);
    carve_tunnel(m, bend2, yb, ex, yb + 1, passage);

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

static void generate_station(int station) {
    StationMap* m = &maps[station];
    memset(m, 0, sizeof(*m));

    int districts[MAX_DISTRICTS];
    m->district_count = geo_station_districts(station, districts, MAX_DISTRICTS);
    m->h = MAP_MAX_H - 4;

    // Side by side, each at its own height, so the tunnels have to climb.
    int x = 1;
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
            m->tiles[y][xx] = (Tile){ TILE_VOID, DEST_NONE, -1, -1, -1 };

    for (int i = 0; i < m->district_count; i++) build_district(m, &m->layout[i]);

    for (int i = 1; i < m->district_count; i++) {
        build_tunnel(m, &m->layout[i - 1], &m->layout[i], m->passage_count);
        m->passage_count++;
    }
    finish_walls(m);

    // Cargo left in the tunnels, never closing one off.
    const DistrictLayout* hub = &m->layout[0];
    int ax = (hub->x0 + hub->x1) / 2, ay = hub->street_y0 + 1;
    for (int y = 0; y < m->h; y++)
        for (int xx = 0; xx < m->w; xx++)
            if (m->tiles[y][xx].passage >= 0 && m->tiles[y][xx].kind == TILE_FLOOR && roll(8) == 0)
                place_furniture(m, xx, y, TILE_CRATE, ax, ay, -2);
}

void station_map_init(void) {
    rng = WORLD_SEED;
    for (int s = 0; s < GEO_STATION_COUNT; s++) generate_station(s);
    current = 0;
}

void station_map_set_current(int station) {
    if (station >= 0 && station < GEO_STATION_COUNT) current = station;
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

const char* station_map_area_name(int x, int y) {
    const Tile* t = tile_in(current, x, y);
    if (t->district >= 0) return geo_district(t->district)->name;
    if (t->passage >= 0) {
        int n = (int)(sizeof(PASSAGE_NAMES) / sizeof(PASSAGE_NAMES[0]));
        return PASSAGE_NAMES[(current + t->passage) % n];
    }
    return "";
}

int station_map_passable(int x, int y) {
    return passable_kind(station_map_kind(x, y));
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
