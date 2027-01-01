#ifndef STATION_MAP_H
#define STATION_MAP_H

// The biggest a station's map can be, in tiles.
#define STATION_MAP_MAX_W 448
#define STATION_MAP_MAX_H  64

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
    BUILDING_RESIDENCE,  // where people live
    BUILDING_HOSTEL,     // beds for rent: travellers, and you (one per station, by the port)
    BUILDING_HOME        // the quarters a new player starts with, in Kestrel Port's hub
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
    int refines;                   // an ore trader with a refiner
    int refiner_x, refiner_y;      // where its refiner goes if it has none; -1 if not a refiner shop
    int refiner_use_x, refiner_use_y;   // where you stand to use one there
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
#define BERTHS_PER_ROW 4           // along each long wall: three small pads, then a large one
int  station_map_berth_count(void);
int  station_map_berth_is_large(int berth);   // a large pad, for a big ship (battlecruisers and up)
int  station_map_berth_at(int x, int y);            // the pad under (x, y), or -1
void station_map_berth_rect(int berth, int* x0, int* y0, int* x1, int* y1);
// Where to stand to use a pad, and which way the pad is from there (+1 below, -1 above).
void station_map_berth_front(int berth, int* x, int* y, int* toward_dy);

void station_map_set_current(int station);
int  station_map_current(void);
// Split screen: player `who`'s (session.h).
int station_map_current_for(int who);
void station_map_set_current_for(int who, int station);   // online: where someone else's game says they are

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
   DECOR_PROP an id of 0 is a plain crate, or the dice's own table, bed or
   planter. Places and removals act on the current station. A standing piece
   goes anywhere on the deck but the walls; what it gets in the way of
   (a doorway, a spot someone stands on, the way anywhere) is only noted, in
   station_map_decor_warning(). */
enum { DECOR_PROP, DECOR_WALL, DECOR_DECAL, DECOR_TOP, DECOR_LAYERS };
/* How a piece is turned, its `orient`: mirrored left to right, and then for
   flat things (marks on the deck, pieces on a wall) a number of quarter turns
   clockwise. Standing things only mirror. */
#define ORIENT_MIRROR    1
#define ORIENT_TURNS(o)  (((o) >> 1) & 3)
/* A piece can sit off its tile by quarters of a tile: from half a tile back
   to a quarter on, across and down. Packed in a byte as NUDGE_PACK. */
#define NUDGE_X(n)       (((((n) & 3) ^ 2)) - 2)
#define NUDGE_Y(n)       NUDGE_X((n) >> 2)
#define NUDGE_PACK(x, y) (((x) & 3) | (((y) & 3) << 2))
// Swaps the piece anchored at (x, y) for another, turned or not, keeping
// whatever sits on it. Returns 0, changing nothing, if the new one will not go.
int    station_map_decor_swap(int layer, int x, int y, int id, int orient);
// The piece of `layer` covering (x, y): its id, and its anchor in (ax, ay); -1 if none.
int    station_map_decor_at(int x, int y, int layer, int* ax, int* ay);
int    station_map_decor_orient(int x, int y, int layer);   // at an anchor
int    station_map_decor_nudge(int x, int y, int layer);    // at an anchor
/* Puts a piece down; 1 if it went. On DECOR_PROP `kind` is what it is to
   people: TILE_CRATE, TILE_TABLE, TILE_BED or TILE_PLANTER. */
int    station_map_decor_put(int layer, int id, int orient, int nudge, int kind, int x, int y);
// 0 if it cannot go there, 1 if it can, 2 if it can but is in the way of something.
int    station_map_decor_fits(int layer, int id, int orient, int nudge, int kind, int x, int y);
// Whether a standing piece put at (x, y) as given would cover tile (tx, ty):
// its own tiles, and those behind it it is nudged half onto.
int    station_map_piece_covers(int id, int kind, int nudge, int x, int y, int tx, int ty);
// A tile with no piece of its own that a piece beside or below it lies or
// leans over (a bed's head end): that piece's anchor, and 1; else 0.
int    station_map_piece_over(int x, int y, int* ax, int* ay);
// Rows of deck the piece anchored at (x, y) lies over: 2 for a bed, else 1.
int    station_map_piece_rows(int x, int y);
void   station_map_decor_remove(int layer, int x, int y);    // by its anchor
// What the last piece put down is in the way of, or "".
const char* station_map_decor_warning(void);
/* Where someone keeps to, set by hand: by their name, for the day (phase 0)
   or the night (1). Saved with the layout; people.c applies it. */
#define PERSON_SPOTS_MAX 128
typedef struct { char name[24]; signed char phase; short x, y; } PersonSpot;
int    station_map_person_spot(int station, const char* name, int phase, int* x, int* y);
int    station_map_set_person_spot(const char* name, int phase, int x, int y);   // current station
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
int station_map_passable_in(int station, int x, int y);

// Passable with nobody standing there.
int station_map_walkable(int x, int y);
// Somewhere nobody should stand about: by a door, a seat, a bed, a counter's
// keeper, a tram stop or a board.
int station_map_keep_clear(int x, int y);

/* The ore refiner on this tile of the current map, as its building; -1 if
   there is none. A refiner is the "refiner" piece standing in an ore
   trader's shop, wherever it has been put, so decorate mode moves it like
   anything else. A shop with none is given one on its usual spot. */
int station_map_refiner_at(int x, int y);

// A versus sim (a weapons console in a hangar bay) on this tile of the current map.
int station_map_versus_at(int x, int y);

// The station's hostel, as its building; -1 if it has none.
int station_map_hostel(int station);

/* ---- property: the homes a player can own (home.h) ----
   The starter quarters and every empty home for sale. Their insides are
   kept as the map was made, so a save's own furniture can be laid over
   them and taken off again; the layout files only ever hold the former. */
#define PROPERTY_MAX 8           // on one station
int  station_map_property_count(int station);
int  station_map_property_building(int station, int i);
// Inside a property: its walls' insides, the front of its north wall included.
int  station_map_property_inside(int station, int building, int x, int y);
// Puts its inside back the way the map was made.
void station_map_property_reset(int station, int building);

/* A piece of decor as a save keeps it: by name ("-" for the dice's own
   crate, table, bed or planter), off the building's corner. */
typedef struct {
    char          name[24];
    unsigned char layer, kind, orient, nudge;
    signed char   x, y;
} HomePiece;
// What is inside it now, at most `max`; the count.
int  station_map_property_read(int station, int building, HomePiece* out, int max);
// Clears its inside and lays down these instead. Returns how many went.
int  station_map_property_write(int station, int building, const HomePiece* in, int n);
/* Whether a piece put down on the current station at (x, y) would lie wholly
   inside the property: its every tile, or on a wall its whole width. */
int  station_map_piece_inside(int building, int layer, int id, int orient, int x, int y);

/* A quiet spot on `station`: open floor out in a service passage, away from
   doors, for a drop. `pick` chooses among them. Returns 0 if there is none. */
int station_map_quiet_spot(int station, unsigned pick, int* x, int* y);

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

/* The underways (deep.h): what lies behind the closed doors between
   districts, a floor to a map slot after the cave's. Floor 1 runs from one
   district's door to the next's; hatches go down a floor at a time. */
#define DEEP_FLOORS       8
#define STATION_MAP_DEEP  (GEO_STATION_COUNT + 1)            // floor 1's slot; floor n's is + n - 1
/* Ship interiors: each player's own ship, walked about inside, in a slot
   of its own after the underways' (that player's seat, 0..3). */
#define STATION_MAP_SHIP  (STATION_MAP_DEEP + DEEP_FLOORS)
#define STATION_MAP_SHIPS 4
// Decorate mode's (F2) own ship, for a hull's default furniture: nobody's.
#define STATION_MAP_DEV_SHIP (STATION_MAP_SHIP + STATION_MAP_SHIPS)
#define STATION_MAP_COUNT (STATION_MAP_DEV_SHIP + 1)

typedef enum {
    PORTAL_GATE,       // a station's closed door into the underway between two districts
    PORTAL_EXIT,       // floor 1's door back out to a district
    PORTAL_UP,         // a deeper floor's way back up
    PORTAL_HATCH,      // down a floor
    PORTAL_TELEPORT,   // a deep floor's pad straight back to floor 1
    PORTAL_HELM,       // a ship's pilot's chair: sit in it to fly
    PORTAL_AIRLOCK,    // a ship's way in and out, docked
    PORTAL_SEAT        // a passenger's chair by the helm: sit in it to ride, looking out ahead
} PortalKind;

typedef struct {
    PortalKind kind;
    int x, y, w, h;          // its tiles: face any of them to use it
    int passage;             // a gate's: which passage it opens on
    int side;                // gates and exits: 0 the passage's west end, 1 its east end
    int front_x, front_y;    // where you stand to use it, and come out by it
    int face;                // ...facing it (a Facing, walker.h)
} StationPortal;

int  station_map_portal_count_in(int map);
const StationPortal* station_map_portal_in(int map, int i);
// The current map's portal covering (x, y), or -1.
int  station_map_portal_at(int x, int y);
// The first of a kind (and, for gates and exits, side; else pass -1) on `map`.
const StationPortal* station_map_find_portal(int map, PortalKind kind, int passage, int side);

int  station_map_passage_count_in(int station);
const char* station_map_passage_name_in(int station, int passage);
// The districts at the passage's two ends (geo.h indices): west, east.
void station_map_passage_ends_in(int station, int passage, int* west, int* east);

/* An underway floor, `floor` 1..DEEP_FLOORS, made in its slot from `seed`:
   halls and big open spaces, laid out and dressed after `style` (one of the
   five underways, station_map_deep_style_of). Floor 1 has a door at each end; deeper ones a
   way up at the west end. `hatch`: a way down; `teleport`: a pad to floor 1. */
#define DEEP_STYLE_COUNT 5
void station_map_generate_deep(int floor, unsigned seed, int style, int hatch, int teleport);
// Which of the five underways is under a station's passage; its name.
int  station_map_deep_style_of(int station, int passage);
const char* station_map_deep_style_name(int style);
int  station_map_deep_style(void);    // the current floor's, or -1
int  station_map_is_deep(void);       // the current map is an underway floor
// Counts up each time map slot `map` is made afresh (underway floors), for what is built from it.
unsigned station_map_made_serial(int map);
int  station_map_deep_floor(void);    // ...which, 1.., or 0
int  station_map_is_away(void);       // a cave's, an underway's or a ship's: no people, shops or homes
/* A ship's inside, made in slot `map` (STATION_MAP_SHIP + seat) for a hull
   `hit_size` big (ship.h: a Scout 17, a Dreadnought 69), from `seed`: a
   one-room cabin for the smallest, up to a bridge, crew quarters for four,
   a galley, a medbay and an engine room for the biggest. Its pilot's chair
   is a PORTAL_HELM, its way out a PORTAL_AIRLOCK. */
void station_map_generate_ship(int map, int hit_size, unsigned seed);
int  station_map_is_ship(void);        // the current map is a ship's inside
int  station_map_ship_made(int map);   // that slot has been made
// Its furniture, all but the pilot's chair, as a save keeps it (x, y off the map's corner).
int  station_map_ship_read(int map, HomePiece* out, int max);
// ...and laid back over it, in place of whatever stands there now. How many went in.
int  station_map_ship_write(int map, const HomePiece* in, int n);
/* A hull's default furniture (decorate mode, F2): assets/layouts/ship_<class>.txt,
   the class's name in lower case, spaces as underscores. Save writes what is
   on `map` now; load lays the file over it: 1 if there was one that fits. */
void station_map_ship_layout_path(const char* class_name, char* out, size_t size);
int  station_map_ship_layout_save(int map, const char* class_name);
int  station_map_ship_layout_load(int map, const char* class_name);
/* A fitted module that shows inside (the Ore Refiner's machine): piece `name`
   put down on ship map `map`, against a wall, aft first, out of everyone's
   way. 1 if it is there now (or was already). */
int  station_map_ship_add_piece(int map, const char* name);
// ...and taken away again, the module gone (kept in a customized interior, it would stay).
void station_map_ship_remove_piece(int map, const char* name);
// On the current ship's map: a piece standing at (x, y), `tw` wide, would block the helm or the airlock.
// Where the ship on map `map` can break: up to `max` wall panels (x, y), bow first. How many.
int  station_map_ship_spots(int map, int* xs, int* ys, int max);
int  station_map_ship_keep_clear(int x, int y, int tw);
int  station_map_room_count_in(int map);
void station_map_room_in(int map, int i, int* x0, int* y0, int* x1, int* y1);

#endif // STATION_MAP_H
