#include "geo.h"

#include <string.h>

#define SHOP(d) (1u << (d))

static const StationDef STATIONS[GEO_STATION_COUNT] = {
    // Some 43 km apart (2.5 times what they were): a long way across the belt.
    { "Kestrel Port",       0.0f,      0.0f },
    { "Meridian",       40000.0f, -15000.0f },
    { "Halcyon",       -22500.0f,  37500.0f },
};

/* Listed per station in walking order: the hub first, outposts at the far end.
   The first district of each station is its port. */
static const DistrictDef DISTRICTS[GEO_DISTRICT_COUNT] = {
    { "The Hub", 0, DSIZE_LARGE, FACTION_PORT_AUTHORITY,
      "ship work", "psionic teaching", "Crowded docks and petty theft",
      SHOP(DEST_MISSIONS) | SHOP(DEST_SHIPYARD) | SHOP(DEST_OUTFITTER) |
      SHOP(DEST_TRADER) | SHOP(DEST_LOUNGE) | SHOP(DEST_ARMORY) | SHOP(DEST_AUTHORITY) },

    { "Foundry Row", 0, DSIZE_MEDIUM, FACTION_PORT_DEVELOPMENT,
      "refining", "a hangar", "A strike brewing at the smelters",
      SHOP(DEST_TRADER) | SHOP(DEST_OUTFITTER) | SHOP(DEST_LOUNGE) | SHOP(DEST_ORDER) },

    { "Far Reach", 0, DSIZE_OUTPOST, FACTION_BLACK_MARKET,
      "no questions asked", "almost everything", "A sealed deck nobody talks about",
      SHOP(DEST_LOUNGE) | SHOP(DEST_BACKROOM) },

    { "Exchange", 1, DSIZE_MEDIUM, FACTION_HELION,
      "trade goods", "a shipyard", "Helion buying out the old shops",
      SHOP(DEST_MISSIONS) | SHOP(DEST_OUTFITTER) | SHOP(DEST_TRADER) |
      SHOP(DEST_LOUNGE) | SHOP(DEST_HELION) },

    { "Old Spire", 1, DSIZE_MEDIUM, FACTION_PSIONIC_ORDER,
      "psionic teaching", "an ore trader", "Visions troubling the novices",
      SHOP(DEST_MISSIONS) | SHOP(DEST_LOUNGE) | SHOP(DEST_ORDER) },

    { "Lantern Deck", 1, DSIZE_MEDIUM, FACTION_MERCENARY_GUILD,
      "weapons and armor", "a shuttle", "A gang war spilling into the passages",
      SHOP(DEST_OUTFITTER) | SHOP(DEST_LOUNGE) | SHOP(DEST_ARMORY) |
      SHOP(DEST_AUTHORITY) | SHOP(DEST_ORDER) },

    { "Gate Ward", 2, DSIZE_MEDIUM, FACTION_GOVERNOR,
      "law and records", "cheap goods", "The Governor's failing health",
      SHOP(DEST_MISSIONS) | SHOP(DEST_SHIPYARD) | SHOP(DEST_TRADER) |
      SHOP(DEST_LOUNGE) | SHOP(DEST_AUTHORITY) | SHOP(DEST_HELION) },

    { "Drift End", 2, DSIZE_OUTPOST, FACTION_PIRATES,
      "salvage", "the law", "Pirates using it as a fence",
      SHOP(DEST_TRADER) | SHOP(DEST_LOUNGE) },
};

/* Routes, as in the design doc's example layout: trams A-B, D-E, E-F; ships
   A-D, D-G. Outposts are on no network, so the far corners take a walk. */
static const int TRAM_LINKS[][2]    = { { 0, 1 }, { 3, 4 }, { 4, 5 }, { 3, 5 } };   // every stop on a station to every other
static const int SHUTTLE_LINKS[][2] = { { 0, 1 }, { 1, 2 } };   // stations

#define TRAM_LINK_COUNT    ((int)(sizeof(TRAM_LINKS) / sizeof(TRAM_LINKS[0])))
#define SHUTTLE_LINK_COUNT ((int)(sizeof(SHUTTLE_LINKS) / sizeof(SHUTTLE_LINKS[0])))

const StationDef* geo_station(int station) {
    if (station < 0 || station >= GEO_STATION_COUNT) return &STATIONS[0];
    return &STATIONS[station];
}

const DistrictDef* geo_district(int district) {
    if (district < 0 || district >= GEO_DISTRICT_COUNT) return &DISTRICTS[0];
    return &DISTRICTS[district];
}

int geo_station_districts(int station, int out[], int max) {
    int n = 0;
    for (int d = 0; d < GEO_DISTRICT_COUNT && n < max; d++)
        if (DISTRICTS[d].station == station) out[n++] = d;
    return n;
}

int geo_port_district(int station) {
    int first[1];
    return geo_station_districts(station, first, 1) ? first[0] : 0;
}

static int linked(const int links[][2], int count, int node, int out[], int max) {
    int n = 0;
    for (int i = 0; i < count && n < max; i++) {
        if (links[i][0] == node) out[n++] = links[i][1];
        else if (links[i][1] == node) out[n++] = links[i][0];
    }
    return n;
}

int geo_tram_links(int district, int out[], int max) {
    return linked(TRAM_LINKS, TRAM_LINK_COUNT, district, out, max);
}

int geo_shuttle_links(int station, int out[], int max) {
    return linked(SHUTTLE_LINKS, SHUTTLE_LINK_COUNT, station, out, max);
}

int geo_district_has(int district, StationDest dest) {
    if (district < 0 || district >= GEO_DISTRICT_COUNT || dest < 0) return 0;
    int links[GEO_MAX_LINKS];
    int is_port = geo_port_district(DISTRICTS[district].station) == district;

    switch (dest) {
        case DEST_TRAM:    return geo_tram_links(district, links, GEO_MAX_LINKS) > 0;
        case DEST_HANGAR:
        case DEST_POST:
        case DEST_ASCENSION:
        case DEST_BROKER:  return is_port && geo_port_service(DISTRICTS[district].station) == dest;
        default:           return (DISTRICTS[district].shops & SHOP(dest)) != 0;
    }
}

// Places with names of their own, by district.
static const struct { const char* district; StationDest dest; const char* name; } NAMED_PLACES[] = {
    { "Old Spire", DEST_LOUNGE, "The Third Eye" },
    { "Drift End", DEST_LOUNGE, "The Carcinization Club" },
};

static const char* own_name(int district, StationDest dest) {
    if (district < 0 || district >= GEO_DISTRICT_COUNT) return NULL;
    for (size_t i = 0; i < sizeof(NAMED_PLACES) / sizeof(NAMED_PLACES[0]); i++)
        if (NAMED_PLACES[i].dest == dest && !strcmp(NAMED_PLACES[i].district, DISTRICTS[district].name))
            return NAMED_PLACES[i].name;
    return NULL;
}

StationDest geo_port_service(int station) {
    static const StationDest BY_STATION[GEO_STATION_COUNT] = { DEST_POST, DEST_ASCENSION, DEST_BROKER };
    return station >= 0 && station < GEO_STATION_COUNT ? BY_STATION[station] : DEST_NONE;
}

const char* geo_place_name(int district, StationDest dest) {
    const char* own = own_name(district, dest);
    return own ? own : station_dest_name(dest);
}

int geo_place_is_named(int district, StationDest dest) { return own_name(district, dest) != NULL; }

const char* station_dest_name(StationDest dest) {
    static const char* const NAMES[DEST_COUNT] = {
        "Contract Board", "Shipyard", "Ship Outfitter", "Ore Exchange",
        "Bar", "Hangar", "Tram Stop", "Post Office", "Armory",
        "Port Authority", "Helion Technologies", "Back Room", "Order Hall",
        "The Center of Ascension and Declination", "Commodity Broker"
    };
    if (dest < 0 || dest >= DEST_COUNT) return "";
    return NAMES[dest];
}
