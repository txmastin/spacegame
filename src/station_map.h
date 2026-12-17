#ifndef STATION_MAP_H
#define STATION_MAP_H

#include <stddef.h>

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
    TILE_BOARD,      // a public noticeboard; face it to read it
    TILE_PAD,        // a landing pad in the hangar bay; a ship may sit on it
    TILE_FACE        // the front of the wall above, seen from the south: two
                     // rows under every wall with floor below it. Not walkable.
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

/* ---- the hangar bay ----
   Each station's port has one big bay off the west end of its main street,
   with landing pads along both long walls. Pads are numbered; the station
   does not know what is parked on them (see bay.h). */
#define BERTH_MAX 10
#define BERTHS_PER_ROW 5           // pads 0-4 along the top wall, 5-9 along the bottom
int  station_map_berth_count(void);
int  station_map_berth_at(int x, int y);            // the pad under (x, y), or -1
void station_map_berth_rect(int berth, int* x0, int* y0, int* x1, int* y1);
// Where to stand to use a pad, and which way the pad is from there (+1 below, -1 above).
void station_map_berth_front(int berth, int* x, int* y, int* toward_dy);

void station_map_set_current(int station);
int  station_map_current(void);

/* ---- the current station ---- */

int station_map_width(void);
int station_map_height(void);

TileKind    station_map_kind(int x, int y);       // TILE_VOID outside the map
/* Which row of a wall's front this tile shows: 0 none, 1 the upper row (just
   under the wall top), 2 the lower (at the floor). Doorways through a wall's
   front are TILE_DOOR with a row too. */
int         station_map_face_row(int x, int y);

/* Decor (decor.h), placed when the map is made. A prop stands on a blocked
   tile, its anchor at its left end and PROP_COVERED under the rest; a wall
   prop hangs on a wall front's upper row; a decal is walked over. */
enum { REGION_NONE, REGION_MAT, REGION_HAZARD };
int         station_map_prop(int x, int y);
int         station_map_wall_prop(int x, int y);
int         station_map_decal(int x, int y);
int         station_map_top(int x, int y);
int         station_map_theme(int x, int y);    // Theme; THEME_NONE outdoors
int         station_map_region(int x, int y);   // REGION_*
// What a wall's front at (x, y) is built as, by the room behind it.
typedef enum { FACE_BULKHEAD, FACE_CLEAN, FACE_QUARTERS, FACE_ENGINE, FACE_CARGO, FACE_HYDRO, FACE_STYLES } FaceStyle;
FaceStyle   station_map_face_style(int x, int y);

/* Decorate mode: arranging the decor by hand. A layer is one of DECOR_*; on
   DECOR_PROP an id of 0 is a plain crate. Places and removals act on the
   current station and refuse anything that would block a doorway, a spot
   someone stands on, or the way anywhere. */
enum { DECOR_PROP, DECOR_WALL, DECOR_DECAL, DECOR_TOP, DECOR_LAYERS };
/* How a piece is turned, its `orient`: mirrored left to right, and then for
   flat things (marks on the deck, pieces on a wall) a number of quarter turns
   clockwise. Standing things only mirror. */
#define ORIENT_MIRROR    1
#define ORIENT_TURNS(o)  (((o) >> 1) & 3)
// Swaps the piece anchored at (x, y) for another, turned or not, keeping
// whatever sits on it. Returns 0, changing nothing, if the new one will not go.
int    station_map_decor_swap(int layer, int x, int y, int id, int orient);
// The piece of `layer` covering (x, y): its id, and its anchor in (ax, ay); -1 if none.
int    station_map_decor_at(int x, int y, int layer, int* ax, int* ay);
int    station_map_decor_orient(int x, int y, int layer);   // at an anchor
int    station_map_decor_place(int layer, int id, int orient, int x, int y);   // 1 if it went down
int    station_map_decor_fits(int layer, int id, int orient, int x, int y);
void   station_map_decor_remove(int layer, int x, int y);    // by its anchor
// The current station's whole map, for undoing.
size_t station_map_decor_state_size(void);
void   station_map_decor_state_get(void* out);
void   station_map_decor_state_set(const void* in);
/* The layout file a station's decor is read from when it is made, if it
   exists, in place of the dice's; saving writes the station's decor there. */
void   station_map_layout_path(int station, char* out, size_t size);
int    station_map_layout_save(int station);
StationDest station_map_dest(int x, int y);       // DEST_NONE unless a counter
int         station_map_district_at(int x, int y);   // -1 in a passage or void
int         station_map_building_at(int x, int y);   // -1 outdoors

// The name of wherever (x, y) is: a district, or the passage between two.
const char* station_map_area_name(int x, int y);
const char* station_map_area_name_in(int station, int x, int y);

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

/* Caves (cave.h): the inside of a hollow asteroid, in the map slot after
   the stations'. Set it current like any station's to walk about in it. */
#define STATION_MAP_CAVE GEO_STATION_COUNT
// `cursed`: grown over by something alien (assets/cursed_land), with pools.
void station_map_generate_cave(unsigned seed, int cursed);
int  station_map_cave_cursed(void);             // the current map is a cursed cave's
int  station_map_is_cave(void);                 // the current map is a cave's
// The way out of the current cave: the arch's left column and its upper row.
int  station_map_cave_exit(int* x, int* y);
// The cave's rooms (whether current or not), their open floor.
int  station_map_cave_room_count(void);
void station_map_cave_room(int i, int* x0, int* y0, int* x1, int* y1);

#endif // STATION_MAP_H
