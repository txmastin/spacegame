#include "people.h"
#include "world.h"
#include "station_map.h"
#include "geo.h"
#include "clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
        case DEST_SHIPYARD:  return "Shipwright";
        case DEST_OUTFITTER: return "Outfitter";
        case DEST_TRADER:    return "Ore broker";
        case DEST_LOUNGE:    return "Bartender";
        case DEST_SHUTTLE:   return "Shuttle clerk";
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
        default:             return home;
    }
}

static const char* faction_title(Faction f) {
    static const char* const UNALIGNED[] = {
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
        default:                       return UNALIGNED[roll(COUNT(UNALIGNED))];
    }
}

/* ---- spots: nobody stands next to anybody else at the same time of day,
   so a crowd can never close off a path ---- */

#define SPOT_W 256
#define SPOT_H 48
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

void people_generate(void) {
    rng = PEOPLE_SEED;
    memset(taken, 0, sizeof(taken));
    world.people_count = 0;

    for (int s = 0; s < GEO_STATION_COUNT; s++) {
        int districts[GEO_DISTRICT_COUNT];
        int n = geo_station_districts(s, districts, GEO_DISTRICT_COUNT);
        for (int i = 0; i < n; i++) generate_district(s, districts[i]);
    }
}

/* ---- queries ---- */

int people_count(void) { return world.people_count; }

Person* people_get(int index) {
    if (index < 0 || index >= world.people_count) return NULL;
    return &world.people[index];
}

void people_tile(int index, int* x, int* y) {
    const Person* p = people_get(index);
    if (!p || !p->alive) { *x = *y = -1; return; }
    if (clock_is_night()) { *x = p->night_x; *y = p->night_y; }
    else                  { *x = p->day_x;   *y = p->day_y;   }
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
