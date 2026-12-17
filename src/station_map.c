#include "station_map.h"
#include "people.h"

#include <string.h>

/* How the stations are generated.

   Each station is a row of districts joined by short passages, hub first and
   outposts at the far end. A district is a walled rectangle: a row of
   buildings along its top wall, another along its bottom wall, and an open
   plaza between them. Every building's door opens onto the plaza, and the
   passages to the neighboring districts leave from the middle of each side.

   Everything comes from a fixed seed, so the same stations appear every run.
   This is a first pass: sparse, placeholder furniture, ready to be replaced by
   handmade maps one district at a time. */

#define MAP_MAX_W      256
#define MAP_MAX_H       48
#define MAX_BUILDINGS   48
#define MAX_DISTRICTS    4
#define PASSAGE_LEN     16
#define WORLD_SEED  0x5eed5u

typedef struct {
    unsigned char kind;       // TileKind
    signed char   dest;       // StationDest
    signed char   district;   // -1 in passages and void
    signed char   passage;    // -1 outside passages
    short         building;   // -1 outdoors
} Tile;

typedef struct {
    int district;
    int x0, y0, x1, y1;       // outer walls
    int px0, py0, px1, py1;   // the plaza
    int tram_x, tram_y;       // where you step off the tram; -1 if none
} DistrictLayout;

typedef struct {
    int w, h;
    Tile tiles[MAP_MAX_H][MAP_MAX_W];
    Building buildings[MAX_BUILDINGS];
    int building_count;
    DistrictLayout layout[MAX_DISTRICTS];
    int district_count;
    int passage_count;
} StationMap;

static StationMap maps[GEO_STATION_COUNT];
static int current = 0;

static const char* const PASSAGE_NAMES[] = {
    "Concourse", "Cargo Tunnel", "Maintenance Deck"
};

/* District proportions by size: outer width and height, buildings per row,
   and the depth of a building row. */
static const struct { int w, h, per_row, depth, for_sale; } SIZES[] = {
    [DSIZE_OUTPOST] = { 30, 24, 2, 8, 1 },
    [DSIZE_MEDIUM]  = { 52, 34, 5, 9, 1 },
    [DSIZE_LARGE]   = { 66, 40, 6, 9, 2 },
};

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

/* Counts the passable tiles reachable from (sx, sy), and all passable tiles,
   to check that a piece of furniture has not walled anything off. */
static int fully_connected(const StationMap* m, int sx, int sy) {
    static unsigned char seen[MAP_MAX_H][MAP_MAX_W];
    static short qx[MAP_MAX_W * MAP_MAX_H], qy[MAP_MAX_W * MAP_MAX_H];
    memset(seen, 0, sizeof(seen));

    int total = 0;
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            if (passable_kind((TileKind)m->tiles[y][x].kind)) total++;

    int head = 0, tail = 0;
    qx[tail] = (short)sx; qy[tail] = (short)sy; tail++;
    seen[sy][sx] = 1;
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };

    while (head < tail) {
        int x = qx[head], y = qy[head]; head++;
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (!in_map(m, nx, ny) || seen[ny][nx]) continue;
            if (!passable_kind((TileKind)m->tiles[ny][nx].kind)) continue;
            seen[ny][nx] = 1;
            qx[tail] = (short)nx; qy[tail] = (short)ny; tail++;
        }
    }
    return tail == total;
}

// Places a piece of furniture only if everything stays reachable.
static int place_furniture(StationMap* m, int x, int y, TileKind kind, int ax, int ay) {
    if (!in_map(m, x, y) || m->tiles[y][x].kind != TILE_FLOOR) return 0;
    m->tiles[y][x].kind = (unsigned char)kind;
    if (fully_connected(m, ax, ay)) return 1;
    m->tiles[y][x].kind = TILE_FLOOR;
    return 0;
}

/* ---- building interiors ---- */

static void put_counter(StationMap* m, Building* b, int x0, int x1, int row) {
    for (int x = x0; x <= x1; x++) {
        Tile* t = tile_at(m, x, row);
        t->kind = TILE_COUNTER;
        t->dest = (signed char)b->dest;
    }
}

static void furnish(StationMap* m, Building* b) {
    int ix0 = b->x0 + 1, ix1 = b->x1 - 1;
    int iy0 = b->y0 + 1, iy1 = b->y1 - 1;
    int d = b->door_dir;                      // steps from the back toward the door
    int back = (d > 0) ? iy0 : iy1;
    int front = (d > 0) ? iy1 : iy0;          // the row just inside the door
    int cx = b->door_x;
    int width = ix1 - ix0 + 1;

    b->keeper_x = b->keeper_y = -1;
    b->bed_count = b->seat_count = 0;

    switch (b->kind) {
        case BUILDING_SHOP: {
            int row = back + d;

            if (b->dest == DEST_LOUNGE) {
                // A long bar with a gap at each end, two tables, and stools.
                put_counter(m, b, ix0 + 1, ix1 - 1, row);
                b->keeper_x = cx;
                b->keeper_y = back;

                // Two rows clear of the stools, so nobody sits elbow to elbow.
                int table_row = back + 4 * d;
                int tables[2] = { ix0 + 2, ix1 - 2 };
                for (int i = 0; i < 2; i++) {
                    set_kind(m, tables[i], table_row, TILE_TABLE);
                    b->seat_x[b->seat_count] = tables[i] - 1;
                    b->seat_y[b->seat_count++] = table_row;
                    b->seat_x[b->seat_count] = tables[i] + 1;
                    b->seat_y[b->seat_count++] = table_row;
                }
                b->seat_x[b->seat_count] = cx - 2; b->seat_y[b->seat_count++] = row + d;
                b->seat_x[b->seat_count] = cx + 2; b->seat_y[b->seat_count++] = row + d;
            } else if (b->dest == DEST_HANGAR) {
                // An unstaffed terminal; the bay doors are off to the side.
                put_counter(m, b, cx - 1, cx + 1, row);
                set_kind(m, ix0, back, TILE_CRATE);
                set_kind(m, ix1, back, TILE_CRATE);
                set_kind(m, ix0, back + d, TILE_CRATE);
            } else {
                int half = (width >= 9) ? 2 : 1;
                put_counter(m, b, cx - half, cx + half, row);
                b->keeper_x = cx;
                b->keeper_y = back;
                set_kind(m, ix0, front, TILE_PLANTER);
                set_kind(m, ix1, front, TILE_PLANTER);
            }
            break;
        }

        case BUILDING_RESIDENCE: {
            int beds = 2 + roll(2);
            int bed_cols[BUILDING_MAX_BEDS] = { ix0, ix1, ix0 + 2 };
            for (int i = 0; i < beds && i < BUILDING_MAX_BEDS; i++) {
                set_kind(m, bed_cols[i], back, TILE_BED);
                b->bed_x[b->bed_count] = bed_cols[i];
                b->bed_y[b->bed_count++] = back;
            }
            set_kind(m, ix1, back + 2 * d, TILE_CRATE);   // a locker
            set_kind(m, cx, back + 3 * d, TILE_TABLE);
            break;
        }

        case BUILDING_FOR_SALE:
            set_kind(m, ix1, back, TILE_CRATE);   // left behind by the last owner
            break;
    }
}

/* ---- districts ---- */

static void shuffle(int* a, int n) {
    for (int i = n - 1; i > 0; i--) {
        int j = roll(i + 1);
        int t = a[i]; a[i] = a[j]; a[j] = t;
    }
}

static void build_district(StationMap* m, DistrictLayout* L) {
    int district = L->district;
    const DistrictDef* def = geo_district(district);
    int per_row = SIZES[def->size].per_row;
    int depth = SIZES[def->size].depth;
    int w = L->x1 - L->x0 + 1;

    // The shell: walls round the outside, floor within, all tagged.
    for (int y = L->y0; y <= L->y1; y++) {
        for (int x = L->x0; x <= L->x1; x++) {
            Tile* t = tile_at(m, x, y);
            int edge = (x == L->x0 || x == L->x1 || y == L->y0 || y == L->y1);
            t->kind = edge ? TILE_WALL : TILE_FLOOR;
            t->district = (signed char)district;
        }
    }

    L->px0 = L->x0 + 1;
    L->px1 = L->x1 - 1;
    L->py0 = L->y0 + depth;
    L->py1 = L->y1 - depth;

    // Lots: per_row along each wall, sharing their side walls.
    int lot_count = per_row * 2;
    int lot_order[16];
    for (int i = 0; i < lot_count; i++) lot_order[i] = i;
    shuffle(lot_order, lot_count);

    // What goes where: shops first, then homes for sale, then residences.
    StationDest shops[DEST_COUNT];
    int shop_count = 0;
    for (int dest = 0; dest < DEST_COUNT; dest++)
        if (dest != DEST_TRAM && geo_district_has(district, (StationDest)dest))
            shops[shop_count++] = (StationDest)dest;
    int for_sale = SIZES[def->size].for_sale;

    for (int n = 0; n < lot_count && m->building_count < MAX_BUILDINGS; n++) {
        int lot = lot_order[n];
        int top = lot < per_row;
        int i = lot % per_row;

        Building* b = &m->buildings[m->building_count];
        memset(b, 0, sizeof(*b));
        b->district = district;
        b->x0 = L->x0 + (i * (w - 1)) / per_row;
        b->x1 = L->x0 + ((i + 1) * (w - 1)) / per_row;
        b->y0 = top ? L->y0 : L->y1 - depth + 1;
        b->y1 = top ? L->y0 + depth - 1 : L->y1;
        b->door_dir = top ? 1 : -1;
        b->door_x = (b->x0 + b->x1) / 2;
        b->door_y = top ? b->y1 : b->y0;

        if (n < shop_count) {
            b->kind = BUILDING_SHOP;
            b->dest = shops[n];
        } else if (n < shop_count + for_sale) {
            b->kind = BUILDING_FOR_SALE;
            b->dest = DEST_NONE;
        } else {
            b->kind = BUILDING_RESIDENCE;
            b->dest = DEST_NONE;
        }

        // Walls, then the inside tagged as this building, then the door.
        short index = (short)m->building_count;
        for (int y = b->y0; y <= b->y1; y++) {
            for (int x = b->x0; x <= b->x1; x++) {
                Tile* t = tile_at(m, x, y);
                int edge = (x == b->x0 || x == b->x1 || y == b->y0 || y == b->y1);
                if (edge) t->kind = TILE_WALL;
                else      t->building = index;
            }
        }
        Tile* door = tile_at(m, b->door_x, b->door_y);
        door->kind = TILE_DOOR;
        door->building = index;

        furnish(m, b);
        m->building_count++;
    }

    // A tram stop in the plaza, above the line the passages run along.
    L->tram_x = L->tram_y = -1;
    if (geo_district_has(district, DEST_TRAM)) {
        int cx = (L->px0 + L->px1) / 2;
        int cy = (L->py0 + L->py1) / 2;
        for (int x = cx; x <= cx + 1; x++) {
            Tile* t = tile_at(m, x, cy - 4);
            t->kind = TILE_COUNTER;
            t->dest = DEST_TRAM;
        }
        L->tram_x = cx;
        L->tram_y = cy - 3;
    }
}

// Opens the two districts' facing walls and runs a corridor between them.
static void build_passage(StationMap* m, const DistrictLayout* a, const DistrictLayout* b,
                          int cy, int passage) {
    for (int x = a->x1; x <= b->x0; x++) {
        int edge = (x == a->x1 || x == b->x0);
        for (int y = cy - 2; y <= cy + 2; y++) {
            Tile* t = tile_at(m, x, y);
            int wall_row = (y == cy - 2 || y == cy + 2);
            if (edge) {
                if (!wall_row) t->kind = TILE_DOOR;
                continue;
            }
            t->kind = wall_row ? TILE_WALL : TILE_FLOOR;
            t->passage = (signed char)passage;
        }
    }
}

static void plaza_center(const DistrictLayout* L, int* x, int* y) {
    *x = (L->px0 + L->px1) / 2;
    *y = (L->py0 + L->py1) / 2;
}

static void decorate(StationMap* m) {
    int ax, ay;
    plaza_center(&m->layout[0], &ax, &ay);

    for (int i = 0; i < m->district_count; i++) {
        const DistrictLayout* L = &m->layout[i];
        int cx, cy;
        plaza_center(L, &cx, &cy);

        // Planters scattered in the plaza, clear of door fronts, the passage
        // line, and the tram stop.
        int area = (L->px1 - L->px0) * (L->py1 - L->py0);
        for (int n = 0; n < area / 70; n++) {
            int x = L->px0 + 2 + roll(L->px1 - L->px0 - 3);
            int y = L->py0 + 2 + roll(L->py1 - L->py0 - 3);
            if (y >= cy - 2 && y <= cy + 2) continue;
            if (L->tram_x >= 0 && x >= L->tram_x - 2 && x <= L->tram_x + 3 &&
                y >= L->tram_y - 3 && y <= L->tram_y + 1) continue;
            place_furniture(m, x, y, TILE_PLANTER, ax, ay);
        }
    }

    // Cargo left along the passage walls.
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
            if (m->tiles[y][x].passage >= 0 && m->tiles[y][x].kind == TILE_FLOOR &&
                y != ay && roll(9) == 0)
                place_furniture(m, x, y, TILE_CRATE, ax, ay);
}

static void generate_station(int station) {
    StationMap* m = &maps[station];
    memset(m, 0, sizeof(*m));

    int districts[MAX_DISTRICTS];
    m->district_count = geo_station_districts(station, districts, MAX_DISTRICTS);

    // Line every plaza's middle row up on one spine, so passages run straight.
    int above_max = 0, below_max = 0;
    for (int i = 0; i < m->district_count; i++) {
        DistrictSize size = geo_district(districts[i])->size;
        int plaza_h = SIZES[size].h - 2 * SIZES[size].depth;
        int above = SIZES[size].depth + plaza_h / 2;
        int below = SIZES[size].h - above;
        if (above > above_max) above_max = above;
        if (below > below_max) below_max = below;
    }
    int spine = above_max;
    m->h = above_max + below_max;

    int x = 0;
    for (int i = 0; i < m->district_count; i++) {
        DistrictSize size = geo_district(districts[i])->size;
        int plaza_h = SIZES[size].h - 2 * SIZES[size].depth;
        DistrictLayout* L = &m->layout[i];
        L->district = districts[i];
        L->x0 = x;
        L->x1 = x + SIZES[size].w - 1;
        L->y0 = spine - (SIZES[size].depth + plaza_h / 2);
        L->y1 = L->y0 + SIZES[size].h - 1;
        x = L->x1 + 1 + PASSAGE_LEN;
    }
    m->w = m->layout[m->district_count - 1].x1 + 1;

    for (int y = 0; y < MAP_MAX_H; y++)
        for (int xx = 0; xx < MAP_MAX_W; xx++)
            m->tiles[y][xx] = (Tile){ TILE_VOID, DEST_NONE, -1, -1, -1 };

    for (int i = 0; i < m->district_count; i++) build_district(m, &m->layout[i]);

    for (int i = 1; i < m->district_count; i++) {
        build_passage(m, &m->layout[i - 1], &m->layout[i], spine, m->passage_count);
        m->passage_count++;
    }

    decorate(m);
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
    return station_map_passable(x, y) && people_at(current, x, y) < 0;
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

    if (via == DEST_TRAM) {
        for (int i = 0; i < m->district_count; i++) {
            if (m->layout[i].district != district || m->layout[i].tram_x < 0) continue;
            *x = m->layout[i].tram_x;
            *y = m->layout[i].tram_y;
            return 1;
        }
        return 0;
    }

    // In front of the building's counter, which always sits one row in from
    // the back wall and centered on the door.
    for (int b = 0; b < m->building_count; b++) {
        const Building* bd = &m->buildings[b];
        if (bd->district != district || bd->kind != BUILDING_SHOP || bd->dest != via) continue;
        int back = (bd->door_dir > 0) ? bd->y0 + 1 : bd->y1 - 1;
        *x = bd->door_x;
        *y = back + 2 * bd->door_dir;
        return 1;
    }
    return 0;
}
