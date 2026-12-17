#ifndef STATION_MAP_H
#define STATION_MAP_H

#include "geo.h"

/* The walkable stations: one tile grid per station, holding all of its
   districts and the passages between them. No graphics in here, so the same
   maps can drive movement, later grid combat, and a headless simulation.

   The maps are generated from a fixed seed, so they come out the same every
   run and never need saving. Coordinates are whole tiles, (0, 0) top left.
   Most queries read the current station, the one the player is on. */

typedef enum {
    TILE_VOID,       // outside the station; never walkable
    TILE_FLOOR,
    TILE_DOOR,       // a gap in a wall; walks like floor
    TILE_WALL,
    TILE_COUNTER,    // a service counter or terminal; face it to use it
    TILE_CRATE,      // furniture from here down: blocks movement
    TILE_TABLE,
    TILE_BED,
    TILE_PLANTER,
    TILE_BOARD       // a public noticeboard; face it to read it
} TileKind;

typedef enum {
    BUILDING_SHOP,       // a counter: one of the StationDest screens
    BUILDING_FOR_SALE,   // an empty home the player could buy
    BUILDING_RESIDENCE   // where people live
} BuildingKind;

#define BUILDING_MAX_BEDS   3
#define BUILDING_MAX_SEATS  8

typedef struct {
    BuildingKind kind;
    StationDest  dest;             // shops only, else DEST_NONE
    int district;
    int x0, y0, x1, y1;            // outer walls, inclusive
    int door_x, door_y;
    int door_dx, door_dy;          // which way the door faces, out of the building
    int arrive_x, arrive_y;        // in front of the counter; -1 if none
    int keeper_x, keeper_y;        // behind the counter; -1 if unstaffed
    int bed_count;
    int bed_x[BUILDING_MAX_BEDS], bed_y[BUILDING_MAX_BEDS];
    int seat_count;                // bar stools
    int seat_x[BUILDING_MAX_SEATS], seat_y[BUILDING_MAX_SEATS];
} Building;

void station_map_init(void);

void station_map_set_current(int station);
int  station_map_current(void);

/* ---- the current station ---- */

int station_map_width(void);
int station_map_height(void);

TileKind    station_map_kind(int x, int y);       // TILE_VOID outside the map
StationDest station_map_dest(int x, int y);       // DEST_NONE unless a counter
int         station_map_district_at(int x, int y);   // -1 in a passage or void
int         station_map_building_at(int x, int y);   // -1 outdoors

// The name of wherever (x, y) is: a district, or the passage between two.
const char* station_map_area_name(int x, int y);

// Floor or door, ignoring people.
int station_map_passable(int x, int y);

// Passable with nobody standing there.
int station_map_walkable(int x, int y);

int             station_map_building_count(void);
const Building* station_map_building(int b);

// Where you step off a hangar, tram or shuttle in `district`, facing away
// from it. Returns 0 if the district has no such counter.
int station_map_arrival(int district, StationDest via, int* x, int* y);

/* ---- any station, for generating people ---- */

int             station_map_building_count_in(int station);
const Building* station_map_building_in(int station, int b);
int             station_map_width_in(int station);
int             station_map_height_in(int station);
TileKind        station_map_kind_in(int station, int x, int y);
int             station_map_district_at_in(int station, int x, int y);
int             station_map_building_at_in(int station, int x, int y);
// Which passage (x, y) is in, counting from the hub: passage k joins the
// station's k-th and (k+1)-th districts in walking order. -1 elsewhere.
int             station_map_passage_at_in(int station, int x, int y);

// Plain floor with plain floor on all eight sides: somewhere a person can
// stand all day without ever closing off a path.
int station_map_open_floor_in(int station, int x, int y);

// The district's plaza, as an inclusive tile rectangle.
void station_map_plaza_in(int station, int district, int* x0, int* y0, int* x1, int* y1);

#endif // STATION_MAP_H
