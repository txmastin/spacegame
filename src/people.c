#include "session.h"
#include "people.h"
#include "world.h"
#include "station_map.h"
#include "geo.h"
#include "clock.h"
#include "food.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define PEOPLE_SEED 0xC0FFEEu

static unsigned rng;

static int roll(int n) {
    rng = rng * 1103515245u + 12345u;
    return n > 0 ? (int)((rng >> 16) % (unsigned)n) : 0;
}

static const char* const FIRST[] = {
    "Ada", "Bram", "Cass", "Dov", "Edda", "Fenn", "Gil", "Hale", "Ines", "Jory",
    "Kit", "Lark", "Mara", "Nils", "Oona", "Pell", "Quin", "Rhea", "Sol", "Tamsin",
    "Ulla", "Vesk", "Wren", "Yara", "Zev", "Arlo", "Bex", "Coll", "Dara", "Emrys",
    "Faye", "Gus", "Hollis", "Idris", "Juno", "Kael", "Lio", "Mott", "Nessa", "Orrin"
};

static const char* const LAST[] = {
    "Abara", "Brisk", "Coyle", "Dunmore", "Ekko", "Farrow", "Grell", "Halloran",
    "Ives", "Jessup", "Kade", "Lusk", "Marr", "Novak", "Ostrander", "Pike",
    "Quell", "Rook", "Sarno", "Tull", "Urquhart", "Vance", "Wick", "Yost",
    "Zeller", "Ashgrove", "Blackwood", "Crane", "Drummond", "Emberly"
};

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* The five lounge regulars from before the stations were walkable, kept by
   name in the Hub's bar. */
static const struct { const char* name; const char* title; Faction faction; } REGULARS[] = {
    { "Vale Ordonez",    "Freight broker",   FACTION_PORT_DEVELOPMENT },
    { "Sgt. Imre Koss",  "Port Authority",   FACTION_PORT_AUTHORITY   },
    { "Nine of Cups",    "Prospector",       FACTION_NONE             },
    { "Tam Bellweather", "Salvage rat",      FACTION_BLACK_MARKET     },
    { "Dr. Ferrous",     "Refinery chemist", FACTION_HELION           },
};

static const char* keeper_title(StationDest dest) {
    switch (dest) {
        case DEST_MISSIONS:  return "Contract clerk";
        case DEST_AUTHORITY: return "Desk sergeant";
        case DEST_HELION:    return "Helion buyer";
        case DEST_BACKROOM:  return "Doorman";
        case DEST_ORDER:     return "Order teacher";
        case DEST_SHIPYARD:  return "Shipwright";
        case DEST_OUTFITTER: return "Outfitter";
        case DEST_TRADER:    return "Ore broker";
        case DEST_LOUNGE:    return "Bartender";
        case DEST_POST:      return "Postal clerk";
        case DEST_ASCENSION: return "Acolyte";
        case DEST_BROKER:    return "Broker";
        case DEST_ARMORY:    return "Armorer";
        default:             return "Clerk";
    }
}

// An office is staffed by its own people, wherever it is; any other counter
// by whoever runs the district.
static Faction keeper_faction(StationDest dest, Faction home) {
    switch (dest) {
        case DEST_TRADER:    return FACTION_PORT_DEVELOPMENT;
        case DEST_AUTHORITY: return FACTION_PORT_AUTHORITY;
        case DEST_HELION:    return FACTION_HELION;
        case DEST_BACKROOM:  return FACTION_BLACK_MARKET;
        case DEST_ORDER:     return FACTION_PSIONIC_ORDER;
        default:             return home;
    }
}

static const char* faction_title(Faction f) {
    static const char* const ODD_JOBS[] = {
        "Miner", "Mechanic", "Cook", "Trader", "Pilot", "Drifter", "Medic", "Tinker"
    };
    switch (f) {
        case FACTION_MERCENARY_GUILD:  return "Mercenary";
        case FACTION_PSIONIC_ORDER:    return "Order novice";
        case FACTION_BLACK_MARKET:     return "Fixer";
        case FACTION_HELION:           return "Helion engineer";
        case FACTION_PORT_DEVELOPMENT: return "Dock worker";
        case FACTION_PORT_AUTHORITY:   return "Port officer";
        case FACTION_PIRATES:          return "Salvager";
        case FACTION_GOVERNOR:         return "Records clerk";
        default:                       return ODD_JOBS[roll(COUNT(ODD_JOBS))];
    }
}

/* ---- spots: nobody stands next to anybody else at the same time of day,
   so a crowd can never close off a path ---- */

#define SPOT_W STATION_MAP_MAX_W
#define SPOT_H STATION_MAP_MAX_H
static unsigned char taken[GEO_STATION_COUNT][2][SPOT_H][SPOT_W];   // [day, night]

static int spot_clear(int station, int phase, int x, int y) {
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || nx >= SPOT_W || ny >= SPOT_H) continue;
            if (taken[station][phase][ny][nx]) return 0;
        }
    return 1;
}

static void take_spot(int station, int phase, int x, int y) {
    if (x >= 0 && y >= 0 && x < SPOT_W && y < SPOT_H) taken[station][phase][y][x] = 1;
}

// A random open-floor spot inside the rectangle, or 0 if none turned up.
static int find_spot(int station, int phase, int x0, int y0, int x1, int y1,
                     int skip_row_lo, int skip_row_hi, int* ox, int* oy) {
    for (int tries = 0; tries < 200; tries++) {
        int x = x0 + roll(x1 - x0 + 1);
        int y = y0 + roll(y1 - y0 + 1);
        if (y >= skip_row_lo && y <= skip_row_hi) continue;
        if (!station_map_open_floor_in(station, x, y)) continue;
        if (!spot_clear(station, phase, x, y)) continue;
        *ox = x; *oy = y;
        return 1;
    }
    return 0;
}

static int find_plaza_spot(int station, int district, int phase, int* x, int* y) {
    int px0, py0, px1, py1;
    station_map_plaza_in(station, district, &px0, &py0, &px1, &py1);
    int mid = (py0 + py1) / 2;   // keep the passage line clear
    return find_spot(station, phase, px0, py0, px1, py1, mid - 1, mid + 1, x, y);
}

static int find_home_spot(int station, const Building* b, int phase, int* x, int* y) {
    return find_spot(station, phase, b->x0 + 1, b->y0 + 1, b->x1 - 1, b->y1 - 1,
                     -1, -1, x, y);
}

// A free bar stool in the district, or 0.
static int find_bar_seat(int station, int district, int phase, int* x, int* y) {
    for (int b = 0; b < station_map_building_count_in(station); b++) {
        const Building* bd = station_map_building_in(station, b);
        if (bd->district != district || bd->dest != DEST_LOUNGE) continue;
        for (int s = 0; s < bd->seat_count; s++) {
            if (!spot_clear(station, phase, bd->seat_x[s], bd->seat_y[s])) continue;
            *x = bd->seat_x[s];
            *y = bd->seat_y[s];
            return 1;
        }
    }
    return 0;
}

/* ---- generation ---- */

void people_random_name(char* out, int size) {
    snprintf(out, (size_t)size, "%s %s", FIRST[rand() % COUNT(FIRST)], LAST[rand() % COUNT(LAST)]);
}

static int name_taken(const char* name) {
    for (int i = 0; i < world.people_count; i++)
        if (strcmp(world.people[i].name, name) == 0) return 1;
    return 0;
}

static Person* new_person(int station, int district) {
    if (world.people_count >= PEOPLE_MAX) return NULL;
    Person* p = &world.people[world.people_count];
    memset(p, 0, sizeof(*p));

    // Named before being counted, so it is only checked against the others.
    // 1200 combinations for at most PEOPLE_MAX people, so this always ends.
    do {
        snprintf(p->name, sizeof(p->name), "%s %s",
                 FIRST[roll(COUNT(FIRST))], LAST[roll(COUNT(LAST))]);
    } while (name_taken(p->name));
    world.people_count++;

    p->station = (signed char)station;
    p->district = (signed char)district;
    p->alive = 1;
    p->home = p->work = -1;
    p->day_x = p->day_y = p->night_x = p->night_y = -1;

    // Half belong to the district's home faction; the rest are a mix.
    int r = roll(10);
    if (r < 5)      p->faction = (signed char)geo_district(district)->home_faction;
    else if (r < 7) p->faction = (signed char)roll(FACTION_COUNT);
    else            p->faction = FACTION_NONE;

    // Most start lukewarm; a few are naturally trusting or wary.
    int liking = 30 + roll(21);
    if (roll(8) == 0) liking += 15;
    if (roll(8) == 0) liking -= 15;
    p->liking = (unsigned char)liking;
    return p;
}

static void generate_district(int station, int district) {
    int first = world.people_count;
    int regulars_left = (district == 0) ? COUNT(REGULARS) : 0;

    // Residents: one to a bed.
    for (int b = 0; b < station_map_building_count_in(station); b++) {
        const Building* bd = station_map_building_in(station, b);
        if (bd->district != district || bd->kind != BUILDING_RESIDENCE) continue;
        for (int i = 0; i < bd->bed_count; i++) {
            Person* p = new_person(station, district);
            if (!p) return;
            p->home = (short)b;
            p->night_x = (short)bd->bed_x[i];
            p->night_y = (short)bd->bed_y[i];
            take_spot(station, 1, p->night_x, p->night_y);

            if (regulars_left > 0) {
                int r = COUNT(REGULARS) - regulars_left--;
                snprintf(p->name, sizeof(p->name), "%s", REGULARS[r].name);
                snprintf(p->title, sizeof(p->title), "%s", REGULARS[r].title);
                p->faction = (signed char)REGULARS[r].faction;
            }
        }
    }

    // Keepers: a resident minds each staffed counter, or a lodger who sleeps
    // behind it if the district has run out of people.
    for (int b = 0; b < station_map_building_count_in(station); b++) {
        const Building* bd = station_map_building_in(station, b);
        if (bd->district != district || bd->kind != BUILDING_SHOP || bd->keeper_x < 0) continue;

        Person* keeper = NULL;
        for (int tries = 0; tries < 20 && world.people_count > first; tries++) {
            Person* p = &world.people[first + roll(world.people_count - first)];
            if (p->work < 0 && p->title[0] == '\0') { keeper = p; break; }
        }
        if (!keeper) {
            keeper = new_person(station, district);
            if (!keeper) return;
            keeper->night_x = (short)bd->keeper_x;
            keeper->night_y = (short)bd->keeper_y;
            take_spot(station, 1, keeper->night_x, keeper->night_y);
        }
        keeper->work = (short)b;
        keeper->faction = (signed char)keeper_faction(bd->dest, geo_district(district)->home_faction);
        keeper->day_x = (short)bd->keeper_x;
        keeper->day_y = (short)bd->keeper_y;
        snprintf(keeper->title, sizeof(keeper->title), "%s", keeper_title(bd->dest));
        take_spot(station, 0, keeper->day_x, keeper->day_y);
    }

    // Everyone else spends the day at home, at the bar, or out in the plaza.
    // The regulars, whose titles are already set, always take the bar.
    for (int i = first; i < world.people_count; i++) {
        Person* p = &world.people[i];
        if (p->title[0] == '\0') snprintf(p->title, sizeof(p->title), "%s",
                                          faction_title((Faction)p->faction));
        if (p->work >= 0) continue;

        int is_regular = (district == 0 && i - first < COUNT(REGULARS));
        int choice = is_regular ? 1 : roll(10);
        int x = -1, y = -1, placed = 0;

        if (choice == 1 || (choice >= 2 && choice < 4))
            placed = find_bar_seat(station, district, 0, &x, &y);
        if (!placed && choice >= 4 && choice < 7 && p->home >= 0)
            placed = find_home_spot(station, station_map_building_in(station, p->home), 0, &x, &y);
        if (!placed)
            placed = find_plaza_spot(station, district, 0, &x, &y);

        if (placed) {
            p->day_x = (short)x;
            p->day_y = (short)y;
            take_spot(station, 0, x, y);
        } else {
            p->day_x = p->night_x;   // nowhere to be; stays in bed
            p->day_y = p->night_y;
        }
    }
}

/* Port Development's liaison, who hands out its ore contracts in person:
   one of the Hub's own, who keeps their day spot by the contracts board. */
#define DEVELOPMENT_CONTACT "Sol Dunmore"
static int development_contact = -1;
int people_development_contact(void) {
    return development_contact >= 0 && world.people[development_contact].alive ? development_contact : -1;
}

void people_apply_layout(void) {
    development_contact = -1;
    for (int i = 0; i < world.people_count; i++) {
        Person* p = &world.people[i];
        if (p->station == 0 && strcmp(p->name, DEVELOPMENT_CONTACT) == 0) {
            development_contact = i;
            snprintf(p->title, sizeof(p->title), "Development liaison");
            p->faction = FACTION_PORT_DEVELOPMENT;
        }
    }
    for (int i = 0; i < world.people_count; i++) {
        Person* p = &world.people[i];
        int x, y;
        if (p->away) continue;   // in a hostel elsewhere: their own station's layout isn't where they are
        if (station_map_person_spot(p->station, p->name, 0, &x, &y)) { p->day_x = (short)x;   p->day_y = (short)y; }
        if (station_map_person_spot(p->station, p->name, 1, &x, &y)) { p->night_x = (short)x; p->night_y = (short)y; }
    }
}

void people_generate(void) {
    rng = PEOPLE_SEED;
    memset(taken, 0, sizeof(taken));
    world.people_count = 0;

    for (int s = 0; s < GEO_STATION_COUNT; s++) {
        int districts[GEO_DISTRICT_COUNT];
        int n = geo_station_districts(s, districts, GEO_DISTRICT_COUNT);
        for (int i = 0; i < n; i++) generate_district(s, districts[i]);
    }
    people_apply_layout();
}

/* ---- queries ---- */

int people_count(void) { return world.people_count; }

Person* people_get(int index) {
    if (index < 0 || index >= world.people_count) return NULL;
    return &world.people[index];
}

/* ---- the day ---- */

static int editing = 0;

// The same hours every day, from who they are: no need to save them.
static unsigned hours_hash(unsigned n) {
    unsigned h = n * 2654435761u + 0x9E3779B9u;
    h ^= h >> 16; h *= 0x85EBCA6Bu;
    h ^= h >> 13; h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return h;
}

int people_is_night(int index) {
    const Person* p = people_get(index);
    if (!p) return clock_is_night();
    if (editing) return clock_is_night();
    // A bar that never closes keeps its keeper behind it all night.
    if (p->work >= 0) {
        const Building* b = station_map_building_in(p->station, p->work);
        if (b && b->dest == DEST_LOUNGE && food_bar_all_night(b->district)) return 0;
    }
    unsigned up = hours_hash((unsigned)index * 2u), down = hours_hash((unsigned)index * 2u + 1u);
    // Minutes past midnight. Keepers open up by six and stay till ten.
    int keeper = p->work >= 0;
    int wake = keeper ? 5 * 60 + (int)(up % 60) : 5 * 60 + (int)(up % 240);
    int bed  = keeper ? 22 * 60 + (int)(down % 120) : 20 * 60 + (int)(down % 240);
    int now = clock_hour() * 60 + clock_minute();
    return now >= bed || now < wake;
}

static void anchor_of(int i, int* x, int* y) {
    const Person* p = &world.people[i];
    if (people_is_night(i)) { *x = p->night_x; *y = p->night_y; }
    else                    { *x = p->day_x;   *y = p->day_y;   }
}

/* On the current station each person is a walker with somewhere to be. */
#define ROUTE_MAX 360
#define STROLL_REACH 3          // tiles from their spot
#define STROLL_STEP  0.40f      // seconds a tile, ambling
#define COMMUTE_STEP 0.26f      // seconds a tile, going somewhere
#define GIVE_WAY     2.5f       // blocked this long, they find another way
#define GIVE_UP      30.0f      // and this long, they're simply there

typedef struct {
    int    live;                // set up for the station you're on
    int    night;               // the spot they're settled on, or heading to
    Walker w;
    float  wait;                // before the next stroll
    float  blocked;
    float  stuck;               // blocked, all told, on this walk
    int    away;                // off their spot on a stroll
    short  rx[ROUTE_MAX], ry[ROUTE_MAX];
    int    route_len, route_at;
    float  step_seconds;
} Motion;

static Motion motion[PEOPLE_MAX];
/* Split screen: the stations whose people are walking about, a bit each, and
   when each was last moved (by whom, which frame), so two players on one
   station move its people once a frame, and a station nobody is on any
   more is let go. */
static unsigned motion_live = 0;
static unsigned motion_frame = 0, ticked_frame[32], ticked_by[32];
#define MOTION_STALE_FRAMES 90u   // about a second and a half
#define LIVE(st) ((st) >= 0 && (st) < 32 && ((motion_live >> (st)) & 1u))

void people_set_editing(int on) {
    editing = on;
    people_motion_reset();
}

void people_motion_reset(void) {
    for (int i = 0; i < PEOPLE_MAX; i++) motion[i].live = 0;
    motion_live = 0;
}

static void reset_station(int station) {
    for (int i = 0; i < world.people_count && i < PEOPLE_MAX; i++)
        if (world.people[i].station == station) motion[i].live = 0;
    if (station >= 0 && station < 32) motion_live &= ~(1u << station);
}

void people_motion_arrive(void) {
    int station = station_map_current();
    // Someone else is walking about here: everyone stays as they are.
    if (LIVE(station) && motion_frame - ticked_frame[station] < 3u) return;
    reset_station(station);
}

void people_motion_frame(void) { motion_frame++; }

static float frand01(void) { return (float)rand() / (float)RAND_MAX; }

// Somebody else standing there, or about to be.
static int someone_at(int self, int x, int y) {
    int station = station_map_current();
    for (int i = 0; i < world.people_count; i++) {
        if (i == self || world.people[i].station != station || !world.people[i].alive) continue;
        int px, py;
        people_tile(i, &px, &py);
        if (px == x && py == y) return 1;
    }
    return 0;
}

static int someone_near(int self, int x, int y) {
    int station = station_map_current();
    for (int i = 0; i < world.people_count; i++) {
        if (i == self || world.people[i].station != station || !world.people[i].alive) continue;
        int px, py, ax, ay;
        people_tile(i, &px, &py);
        anchor_of(i, &ax, &ay);
        if (abs(px - x) + abs(py - y) <= 1 || (ax == x && ay == y)) return 1;
    }
    return 0;
}

/* The way from (sx, sy) to (tx, ty) on the current station, breadth first.
   `building`: stay inside it (-2 for anywhere). The end may be a bed.
   `self` >= 0: around everyone else standing about, for a way past. */
static int someone_at(int self, int x, int y);
static int route_around(Motion* m, int sx, int sy, int tx, int ty, int building, int limit, int self) {
    static short from[STATION_MAP_MAX_H][STATION_MAP_MAX_W];
    static short qx[STATION_MAP_MAX_H * STATION_MAP_MAX_W], qy[STATION_MAP_MAX_H * STATION_MAP_MAX_W];
    int w = station_map_width(), h = station_map_height();
    if (w > STATION_MAP_MAX_W || h > STATION_MAP_MAX_H) return 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) from[y][x] = -1;
    int head = 0, tail = 0;
    qx[tail] = (short)sx; qy[tail++] = (short)sy;
    from[sy][sx] = (short)(sy * w + sx);
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    int found = 0;
    while (head < tail && !found) {
        int x = qx[head], y = qy[head++];
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (nx < 0 || ny < 0 || nx >= w || ny >= h || from[ny][nx] >= 0) continue;
            int end = nx == tx && ny == ty;
            if (!end && !station_map_passable(nx, ny)) continue;
            if (!end && self >= 0 && someone_at(self, nx, ny)) continue;
            if (building != -2 && station_map_building_at(nx, ny) != building) continue;
            from[ny][nx] = (short)(y * w + x);
            if (end) { found = 1; break; }
            qx[tail] = (short)nx; qy[tail++] = (short)ny;
        }
    }
    if (!found) return 0;
    int n = 0, x = tx, y = ty;
    while (!(x == sx && y == sy)) {
        if (n >= limit || n >= ROUTE_MAX) return 0;
        m->rx[n] = (short)x; m->ry[n] = (short)y; n++;
        int f = from[y][x];
        x = f % w; y = f / w;
    }
    // Backwards: turn it round.
    for (int i = 0; i < n / 2; i++) {
        short t = m->rx[i]; m->rx[i] = m->rx[n - 1 - i]; m->rx[n - 1 - i] = t;
        t = m->ry[i]; m->ry[i] = m->ry[n - 1 - i]; m->ry[n - 1 - i] = t;
    }
    m->route_len = n;
    m->route_at = 0;
    return 1;
}

static int route(Motion* m, int sx, int sy, int tx, int ty, int building, int limit) {
    return route_around(m, sx, sy, tx, ty, building, limit, -1);
}

// Somewhere to stand for a moment, near their spot: open floor, out of
// doorways and off seats, not on top of anyone.
static int stroll_target(int i, int ax, int ay, int* tx, int* ty) {
    int building = station_map_building_at(ax, ay);
    int cx[64], cy[64], n = 0;
    for (int y = ay - STROLL_REACH; y <= ay + STROLL_REACH; y++)
        for (int x = ax - STROLL_REACH; x <= ax + STROLL_REACH; x++) {
            int d = abs(x - ax) + abs(y - ay);
            if (d < 1 || d > STROLL_REACH || n >= 64) continue;
            if (station_map_kind(x, y) != TILE_FLOOR || !station_map_passable(x, y) || station_map_keep_clear(x, y)) continue;
            if (station_map_building_at(x, y) != building) continue;
            // Open floor all round, so nobody is ever in the way for long.
            int open = 0;
            for (int oy = -1; oy <= 1; oy++)
                for (int ox = -1; ox <= 1; ox++) open += station_map_passable(x + ox, y + oy);
            if (open < 8) continue;
            if (someone_near(i, x, y)) continue;
            cx[n] = x; cy[n++] = y;
        }
    if (!n) return 0;
    int k = rand() % n;
    *tx = cx[k]; *ty = cy[k];
    return 1;
}

// Spot-bound: behind a counter, or asleep.
static int stays_put(int i, int ax, int ay) {
    if (station_map_kind(ax, ay) == TILE_BED) return 1;
    for (int b = 0; b < station_map_building_count(); b++) {
        const Building* bd = station_map_building(b);
        if (bd->keeper_x == ax && bd->keeper_y == ay) return 1;
    }
    (void)i;
    return 0;
}

// How they stand on their spot: to their counter, if they're behind one.
static Facing rest_facing(int x, int y, Facing otherwise) {
    static const int DX[4] = { 0, 0, -1, 1 }, DY[4] = { -1, 1, 0, 0 };
    static const Facing TO[4] = { FACE_UP, FACE_DOWN, FACE_LEFT, FACE_RIGHT };
    for (int k = 0; k < 4; k++)
        if (station_map_kind(x + DX[k], y + DY[k]) == TILE_COUNTER) return TO[k];
    return otherwise;
}

static void set_up(int i) {
    Motion* m = &motion[i];
    int ax, ay;
    anchor_of(i, &ax, &ay);
    walker_place(&m->w, ax, ay, rest_facing(ax, ay, FACE_DOWN));
    m->live = 1;
    m->night = people_is_night(i);
    m->wait = 4.0f + frand01() * 20.0f;
    m->blocked = 0.0f;
    m->away = 0;
    m->route_len = m->route_at = 0;
}

static void go(Motion* m, float step_seconds) {
    m->step_seconds = step_seconds;
    m->blocked = m->stuck = 0.0f;
}

static void move_one(int i, float dt, int px, int py) {
    Motion* m = &motion[i];
    Walker* w = &m->w;
    if (w->moving) {
        w->progress += dt / m->step_seconds;
        if (w->progress < 1.0f) return;
        w->moving = 0;
        w->progress = 0.0f;
        w->from_x = w->x; w->from_y = w->y;
    }
    if (m->route_at < m->route_len) {
        int nx = m->rx[m->route_at], ny = m->ry[m->route_at];
        // Their own spot may be a stool or a bed: that last step is always theirs.
        int ax, ay;
        anchor_of(i, &ax, &ay);
        int own = nx == ax && ny == ay;
        int clear = !(nx == px && ny == py) && !someone_at(i, nx, ny) &&
                    (own || station_map_walkable(nx, ny));
        if (!clear) {
            m->blocked += dt;
            m->stuck += dt;
            int tx = m->rx[m->route_len - 1], ty = m->ry[m->route_len - 1];
            if (m->stuck >= GIVE_UP && !someone_at(i, tx, ty) && !(tx == px && ty == py)) {
                // Wedged for good: they get there all the same.
                walker_place(w, tx, ty, rest_facing(tx, ty, w->facing));
                m->route_len = m->route_at = 0;
                m->stuck = m->blocked = 0.0f;
                return;
            }
            if (m->blocked < GIVE_WAY) return;
            // Round them, if there's a way; else wait on.
            m->blocked = 0.0f;
            int was_at = m->route_at, was_len = m->route_len;
            if (!route_around(m, w->x, w->y, tx, ty, -2, ROUTE_MAX, i)) { m->route_at = was_at; m->route_len = was_len; }
            return;
        }
        m->blocked = 0.0f;
        int dx = nx - w->x, dy = ny - w->y;
        w->facing = dx < 0 ? FACE_LEFT : dx > 0 ? FACE_RIGHT : dy < 0 ? FACE_UP : FACE_DOWN;
        w->from_x = w->x; w->from_y = w->y;
        w->x = nx; w->y = ny;
        w->moving = 1;
        m->route_at++;
        return;
    }
    m->route_len = m->route_at = 0;
    // Back on their spot: turned to their counter again.
    int ax, ay;
    anchor_of(i, &ax, &ay);
    if (w->x == ax && w->y == ay) w->facing = rest_facing(ax, ay, w->facing);
}

static int follower = -1;
static int trail_x = -1, trail_y = -1, last_px = -1, last_py = -1;

void people_set_follower(int index) {
    if (index == follower) return;
    if (follower >= 0) motion[follower].live = 0;   // back to their own spot from wherever they were
    follower = index;
}

// A free floor tile next to (x, y) for someone to stand on, else (x, y)'s own.
static void beside(int self, int x, int y, int* ox, int* oy) {
    static const int DX[8] = { 0, -1, 1, 0, -1, 1, -1, 1 }, DY[8] = { 1, 0, 0, -1, 1, 1, -1, -1 };
    for (int k = 0; k < 8; k++) {
        int nx = x + DX[k], ny = y + DY[k];
        if (station_map_walkable(nx, ny) && !someone_at(self, nx, ny)) { *ox = nx; *oy = ny; return; }
    }
    *ox = x; *oy = y;
}

/* At your heels: arriving beside you on a new station, and walking to where
   you just were whenever you get more than a step or two ahead. */
// Split screen: at the other player's heels (their `follower`, session.h).
static int is_followed_by_other(int i) {
    int me = session_current();
    for (int who = 0; who < SESSION_PLAYERS; who++)
        if (who != me && *(int*)session_var_for(who, &follower) == i) return 1;
    return 0;
}

static void follow(int i, float dt, int px, int py) {
    Motion* m = &motion[i];
    if (!m->live) {
        int x, y;
        beside(i, px, py, &x, &y);
        walker_place(&m->w, x, y, FACE_DOWN);
        m->live = 1;
        m->route_len = m->route_at = 0;
    }
    if (px != last_px || py != last_py) {
        if (last_px >= 0) { trail_x = last_px; trail_y = last_py; }
        last_px = px; last_py = py;
    }
    if (m->w.moving || m->route_at < m->route_len) { move_one(i, dt, px, py); return; }
    int far = abs(m->w.x - px) + abs(m->w.y - py);
    if (far <= 1 || trail_x < 0) {
        // Close enough: just look your way.
        int dx = px - m->w.x, dy = py - m->w.y;
        if (dx || dy) m->w.facing = abs(dx) > abs(dy) ? (dx < 0 ? FACE_LEFT : FACE_RIGHT) : (dy < 0 ? FACE_UP : FACE_DOWN);
        return;
    }
    if (far > 14) {   // lost you (a tram, a door): catch up at once
        int x, y;
        beside(i, px, py, &x, &y);
        walker_place(&m->w, x, y, m->w.facing);
        return;
    }
    if (route_around(m, m->w.x, m->w.y, trail_x, trail_y, -2, 40, i)) go(m, COMMUTE_STEP * 0.8f);
}

int people_add(int station, int district, const char* name, const char* title, int x, int y) {
    // A slot someone was taken out of, else a new one.
    int index = -1;
    for (int i = 0; i < world.people_count && index < 0; i++)
        if (!world.people[i].alive && world.people[i].station < 0) index = i;
    if (index < 0) {
        if (world.people_count >= PEOPLE_MAX) return -1;
        index = world.people_count++;
    }
    Person* p = &world.people[index];
    memset(p, 0, sizeof(*p));
    snprintf(p->name, sizeof(p->name), "%s", name);
    snprintf(p->title, sizeof(p->title), "%s", title);
    p->station = (signed char)station;
    p->district = (signed char)district;
    p->faction = FACTION_NONE;
    p->liking = 40;
    p->alive = 1;
    p->home = p->work = -1;
    p->day_x = p->night_x = (short)x;
    p->day_y = p->night_y = (short)y;
    if (index < PEOPLE_MAX) {
        motion[index].live = 0;   // placed fresh when next seen
    }
    return index;
}

void people_remove(int index) {
    Person* p = people_get(index);
    if (!p) return;
    p->alive = 0;
    p->station = -1;   // nowhere: no station's loops find them
    p->name[0] = '\0';
    if (follower == index) people_set_follower(-1);
}

int people_visit(int index, int station, int x, int y) {
    Person* p = people_get(index);
    if (!p || station < 0 || station >= GEO_STATION_COUNT) return 0;
    if (!p->away) {
        p->from_station = p->station;
        p->from_district = p->district;
        p->from_home = p->home;
        p->from_work = p->work;
        p->from_day_x = p->day_x; p->from_day_y = p->day_y;
        p->from_night_x = p->night_x; p->from_night_y = p->night_y;
    }
    p->away = 1;
    p->away_day = clock_day();
    p->station = (signed char)station;
    int d = station_map_district_at_in(station, x, y);
    if (d >= 0) p->district = (signed char)d;
    p->home = -1;
    p->work = -1;
    p->day_x = p->night_x = (short)x;
    p->day_y = p->night_y = (short)y;
    return 1;
}

void people_set_spot(int index, int x, int y) {
    Person* p = people_get(index);
    if (!p) return;
    p->day_x = p->night_x = (short)x;
    p->day_y = p->night_y = (short)y;
    // Off there now, not whenever they next think of it.
    motion[index].wait = 0.0f;
    motion[index].away = 0;
}

void people_walk_from(int index, int x, int y) {
    if (index < 0 || index >= PEOPLE_MAX) return;
    Motion* m = &motion[index];
    walker_place(&m->w, x, y, FACE_DOWN);
    m->live = 1;
    m->night = !people_is_night(index);   // so their next step is the walk to their spot
    m->route_len = m->route_at = 0;
    m->away = 0;
}

/* Online, a guest's game: people go where the host's game has them
   (online.c), eased toward each spot as it comes in. */
static int remote = 0;
static float remote_x[PEOPLE_MAX], remote_y[PEOPLE_MAX];

void people_set_remote(int on) {
    remote = on;
    people_motion_reset();
}

void people_remote_spot(int i, float x, float y, int facing, int moving) {
    if (!remote || i < 0 || i >= PEOPLE_MAX || i >= world.people_count) return;
    Motion* m = &motion[i];
    int st = world.people[i].station;
    if (st < 0 || st >= 32) return;
    if (!m->live || !LIVE(st) || hypotf(x - remote_x[i], y - remote_y[i]) > 2.5f) {
        memset(m, 0, sizeof(*m));
        m->live = 1;
        walker_set_free(&m->w, x, y);
    }
    motion_live |= 1u << st;
    remote_x[i] = x; remote_y[i] = y;
    m->w.facing = (Facing)facing;
    m->w.moving = moving;
}

void people_remote_smooth(float dt) {
    if (!remote) return;
    float k = dt * 12.0f;
    if (k > 1.0f) k = 1.0f;
    for (int i = 0; i < world.people_count && i < PEOPLE_MAX; i++) {
        if (!motion[i].live) continue;
        float x, y;
        walker_position(&motion[i].w, &x, &y);
        walker_set_free(&motion[i].w, x + (remote_x[i] - x) * k, y + (remote_y[i] - y) * k);
    }
}

void people_motion_update(float dt, int px, int py, int still) {
    if (editing || remote) return;
    int station = station_map_current();
    if (station < 0 || station >= 32) return;
    // Moved already this frame, by the other player on this station.
    unsigned me = (unsigned)session_current();
    if (LIVE(station) && motion_frame && ticked_frame[station] == motion_frame && ticked_by[station] != me) {
        if (follower >= 0) follow(follower, dt, px, py);   // yours keeps up with you all the same
        return;
    }
    // Back after a while away: everyone where their hours have put them.
    if (LIVE(station) && motion_frame - ticked_frame[station] >= MOTION_STALE_FRAMES) reset_station(station);
    if (!LIVE(station)) {
        reset_station(station);
        motion_live |= 1u << station;
        trail_x = trail_y = last_px = last_py = -1;
    }
    ticked_frame[station] = motion_frame;
    ticked_by[station] = me;

    for (int i = 0; i < world.people_count; i++) {
        const Person* p = &world.people[i];
        if (p->station != station || !p->alive) continue;
        Motion* m = &motion[i];
        if (i == follower) { follow(i, dt, px, py); continue; }
        if (is_followed_by_other(i)) continue;   // at the other player's heels: theirs moves them
        if (!m->live) set_up(i);
        if (i == still) {
            // Finish the step they're on, then turn to you.
            if (m->w.moving) { m->route_len = m->route_at = 0; move_one(i, dt, px, py); continue; }
            int dx = px - m->w.x, dy = py - m->w.y;
            if (dx || dy)
                m->w.facing = abs(dx) > abs(dy) ? (dx < 0 ? FACE_LEFT : FACE_RIGHT)
                                                : (dy < 0 ? FACE_UP : FACE_DOWN);
            continue;
        }

        int ax, ay;
        anchor_of(i, &ax, &ay);
        int night = people_is_night(i);

        // Their hour: off to the other spot, the whole way on foot.
        if (night != m->night) {
            m->night = night;
            m->away = 0;
            if (!route(m, m->w.x, m->w.y, ax, ay, -2, ROUTE_MAX)) {
                // No way there: they turn up later all the same.
                if (!m->w.moving) walker_place(&m->w, ax, ay, rest_facing(ax, ay, FACE_DOWN));
                m->route_len = m->route_at = 0;
            }
            go(m, COMMUTE_STEP);
        }

        int busy = m->w.moving || m->route_at < m->route_len;
        if (busy) { move_one(i, dt, px, py); continue; }

        // Not quite home after a walk that ended short: try again shortly.
        int home = m->w.x == ax && m->w.y == ay;
        m->wait -= dt;
        if (m->wait > 0.0f) continue;
        m->wait = 12.0f + frand01() * 36.0f;

        if (!home && !m->away) {
            if (route(m, m->w.x, m->w.y, ax, ay, -2, ROUTE_MAX)) go(m, COMMUTE_STEP);
            continue;
        }
        if (m->away) {
            // Back to their spot, mostly; now and then a little further about.
            int tx = ax, ty = ay;
            if (frand01() < 0.15f) stroll_target(i, ax, ay, &tx, &ty);
            else m->away = 0;
            if (route(m, m->w.x, m->w.y, tx, ty, station_map_building_at(ax, ay), 12)) go(m, STROLL_STEP);
            else m->away = 1;
            m->wait = 3.0f + frand01() * 6.0f;
            continue;
        }
        if (stays_put(i, ax, ay)) continue;
        // On their spot: a few steps about, now and then.
        if (frand01() < 0.45f) {
            int tx, ty;
            if (stroll_target(i, ax, ay, &tx, &ty) &&
                route(m, m->w.x, m->w.y, tx, ty, station_map_building_at(ax, ay), 8)) {
                go(m, STROLL_STEP);
                m->away = 1;
                m->wait = 3.0f + frand01() * 7.0f;
            }
        }
    }
}

void people_tile(int index, int* x, int* y) {
    const Person* p = people_get(index);
    if (!p || !p->alive) { *x = *y = -1; return; }
    if (!editing && LIVE(p->station) && motion[index].live) {
        *x = motion[index].w.x; *y = motion[index].w.y;
        return;
    }
    anchor_of(index, x, y);
}

int people_draw_spot(int index, float* x, float* y, Facing* facing, int* moving) {
    const Person* p = people_get(index);
    if (!p || !p->alive) return 0;
    if (!editing && LIVE(p->station) && motion[index].live) {
        walker_position(&motion[index].w, x, y);
        *facing = motion[index].w.facing;
        *moving = motion[index].w.moving;
        return 1;
    }
    int tx, ty;
    anchor_of(index, &tx, &ty);
    *x = (float)tx; *y = (float)ty;
    *facing = p->station == station_map_current() ? rest_facing(tx, ty, FACE_DOWN) : FACE_DOWN;
    *moving = 0;
    return 1;
}

int people_at(int station, int x, int y) {
    for (int i = 0; i < world.people_count; i++) {
        if (world.people[i].station != station) continue;
        int px, py;
        people_tile(i, &px, &py);
        if (px == x && py == y) return i;
    }
    return -1;
}

int people_in_building(int station, int building, int out[], int max) {
    int n = 0;
    for (int i = 0; i < world.people_count && n < max; i++) {
        if (world.people[i].station != station) continue;
        int px, py;
        people_tile(i, &px, &py);
        if (px >= 0 && station_map_building_at_in(station, px, py) == building) out[n++] = i;
    }
    return n;
}

int people_resident_of(int station, int building) {
    for (int i = 0; i < world.people_count; i++)
        if (world.people[i].station == station && world.people[i].home == building &&
            world.people[i].alive)
            return i;
    return -1;
}

/* ---- travellers ---- */

static int is_traveller_spot(int station, int self, int x, int y) {
    for (int i = 0; i < world.people_count; i++) {
        const Person* p = &world.people[i];
        if (i == self || !p->away || p->station != station) continue;
        if ((p->day_x == x && p->day_y == y) || (p->night_x == x && p->night_y == y)) return 1;
    }
    return 0;
}

int people_hostel_room(int station) {
    int b = station_map_hostel(station);
    const Building* bd = b >= 0 ? station_map_building_in(station, b) : NULL;
    if (!bd) return 0;
    int used = 0;
    for (int i = 0; i < world.people_count; i++)
        if (world.people[i].away && world.people[i].station == station && world.people[i].alive) used++;
    return bd->bed_count - used;
}

int people_travel_to(int index, int station) {
    Person* p = people_get(index);
    if (!p || station < 0 || station >= GEO_STATION_COUNT) return 0;
    if (p->away && station == p->from_station) {
        // Home again.
        p->station = p->from_station;
        p->district = p->from_district;
        p->home = p->from_home;
        p->work = p->from_work;
        p->day_x = p->from_day_x; p->day_y = p->from_day_y;
        p->night_x = p->from_night_x; p->night_y = p->from_night_y;
        p->away = 0;
        return 1;
    }
    if (people_hostel_room(station) <= 0) return 0;
    int b = station_map_hostel(station);
    const Building* bd = station_map_building_in(station, b);
    // A free bed for the night; somewhere in the room by day.
    int nx = -1, ny = -1, dx = -1, dy = -1;
    for (int k = 0; k < bd->bed_count && nx < 0; k++)
        if (!is_traveller_spot(station, index, bd->bed_x[k], bd->bed_y[k])) { nx = bd->bed_x[k]; ny = bd->bed_y[k]; }
    for (int y = bd->y0 + 1; y < bd->y1 && dx < 0; y++)
        for (int x = bd->x0 + 1; x < bd->x1 && dx < 0; x++)
            if (station_map_building_at_in(station, x, y) == b && station_map_kind_in(station, x, y) == TILE_FLOOR && station_map_passable_in(station, x, y) &&
                abs(x - bd->door_x) + abs(y - bd->door_y) > 2 && !is_traveller_spot(station, index, x, y) &&
                (x + y) % 2 == 0) { dx = x; dy = y; }   // every other tile, so they never stand shoulder to shoulder
    if (nx < 0 || dx < 0) return 0;
    if (!p->away) {
        p->from_station = p->station;
        p->from_district = p->district;
        p->from_home = p->home;
        p->from_work = p->work;
        p->from_day_x = p->day_x; p->from_day_y = p->day_y;
        p->from_night_x = p->night_x; p->from_night_y = p->night_y;
    }
    p->away = 1;
    p->away_day = clock_day();
    p->station = (signed char)station;
    p->district = (signed char)bd->district;
    p->home = (short)b;
    p->work = -1;
    p->day_x = (short)dx; p->day_y = (short)dy;
    p->night_x = (short)nx; p->night_y = (short)ny;
    return 1;
}

/* Split screen: whoever is following one player, and the trail they follow
   (session.h). Everyone's places and walks are the world's. */
SESSION_STATE(people,
    SESSION_VAR(follower) SESSION_VAR(trail_x) SESSION_VAR(trail_y) SESSION_VAR(last_px) SESSION_VAR(last_py))
