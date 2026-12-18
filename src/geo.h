#ifndef GEO_H
#define GEO_H

#include "faction.h"

/* The shape of the world: stations, their districts, and the routes between
   them. Pure data, no graphics. Names are placeholders. */

#define GEO_STATION_COUNT  3
#define GEO_DISTRICT_COUNT 8
#define GEO_MAX_LINKS      4

/* What a counter does. Shops are the screens the station always had; the rest
   are ways of getting around. */
typedef enum {
    DEST_NONE = -1,
    DEST_MISSIONS,   // the public contract board: local odd jobs
    DEST_SHIPYARD,
    DEST_OUTFITTER,
    DEST_TRADER,
    DEST_LOUNGE,     // a bar
    DEST_HANGAR,
    DEST_TRAM,
    DEST_SHUTTLE,
    DEST_ARMORY,     // weapons and armor for on foot
    DEST_AUTHORITY,  // the Port Authority's office: bounties and kill work
    DEST_HELION,     // Helion Technologies' office: precious metals
    DEST_BACKROOM,   // the black market's door; not open to you yet
    DEST_ORDER,      // a Psionic Order hall: its teachers sell abilities
    DEST_COUNT
} StationDest;

typedef enum {
    DSIZE_OUTPOST,
    DSIZE_MEDIUM,
    DSIZE_LARGE
} DistrictSize;

typedef struct {
    const char* name;
    float space_x, space_y;   // where its port sits in open space
} StationDef;

typedef struct {
    const char*  name;
    int          station;
    DistrictSize size;
    Faction      home_faction;   // strongest here
    const char*  specialty;      // what it does better than anywhere
    const char*  gap;            // what you have to travel for
    const char*  problem;        // what quests can change; a sentence fragment
    unsigned     shops;          // bit (1 << dest) per shop it has
} DistrictDef;

const StationDef*  geo_station(int station);
const DistrictDef* geo_district(int district);

// A station's districts in walking order, hub first and outposts last.
int geo_station_districts(int station, int out[], int max);

// The district with the station's hangar and shuttle terminal.
int geo_port_district(int station);

// Does the district have this counter? Shops come from the table; trams,
// hangars and shuttles from the routes.
int geo_district_has(int district, StationDest dest);

// Tram routes from a district (always within one station).
int geo_tram_links(int district, int out[], int max);

// Shuttle routes from a station to other stations.
int geo_shuttle_links(int station, int out[], int max);

// Fares and journey times, in credits and in-game minutes.
#define TRAM_FARE         10
#define TRAM_MINUTES      20
#define SHUTTLE_FARE      60
#define SHUTTLE_MINUTES  360

const char* station_dest_name(StationDest dest);

#endif // GEO_H
