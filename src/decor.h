#ifndef DECOR_H
#define DECOR_H

/* The clutter that makes a deck look lived in: every prop and animation in the
   Starship Interiors pack, and which kinds of room use which. No graphics in
   here; the station maps choose and place, and deck_art draws. */

typedef enum {
    PLACE_FLOOR,   // stands on the deck and blocks it
    PLACE_WALL,    // hangs on the front of a wall
    PLACE_DECAL,   // marks on the deck: walked over
    PLACE_TOP,     // small things on a table or counter
    PLACE_AIR      // hovers, over everything, and blocks nothing
} Placement;

typedef enum { GLOW_NONE, GLOW_SCREEN, GLOW_AMBER, GLOW_ALERT, GLOW_GROW, GLOW_KINDS } Glow;

typedef struct {
    const char*    name;     // props/<name>.png, or animated/<name>_strip.png
    unsigned char  w, h;     // one frame, in art pixels
    unsigned char  frames;   // 0 for a still prop
    unsigned short ms;       // per frame
    unsigned char  place;    // Placement
    unsigned char  glow;     // Glow
} PropDef;

#define PROP_NONE     0
#define PROP_COVERED  0xFFFF // part of a wider prop whose anchor is to the left

int            decor_count(void);          // ids run 1 .. decor_count()
const PropDef* decor_prop(int id);         // NULL for none or covered
int            decor_find(const char* name);   // 0 if unknown; old names of renamed pieces work
// The art's file name (props/<file>.png), which for a renamed piece isn't its name.
const char*    decor_art_file(const PropDef* p);
int            decor_tiles_wide(int id);   // how many tiles it takes up
// One of the wall pieces drawn from the tileset rather than props/ or animated/.
int            decor_is_wall_tile(int id);
// A cave piece, cut from assets/Cave_Classic.png: where on the sheet (its
// size is the PropDef's). 0 for anything else.
int            decor_cave_rect(int id, int* x, int* y);
// A cursed cave's piece: its file in assets/cursed_land/PNG/Objects_separetely/,
// and where in it the art starts (its size is the PropDef's). 0 for anything else.
int            decor_cursed_source(int id, const char** file, int* x, int* y);

/* What a room is, for what goes in it and what it is built of. */
typedef enum {
    THEME_NONE,
    THEME_BAR, THEME_SHIPYARD, THEME_OUTFITTER, THEME_EXCHANGE, THEME_AUTHORITY,
    THEME_HELION, THEME_ARMORY, THEME_BACKROOM, THEME_HOME, THEME_FOR_SALE,
    // The blocks nobody lives in.
    THEME_STORAGE, THEME_HYDRO, THEME_ENGINE, THEME_MEDBAY, THEME_LAB, THEME_GALLEY, THEME_SERVERS,
    // Outdoors.
    THEME_STREET, THEME_PLAZA, THEME_TUNNEL, THEME_BAY,
    // Aboard a ship: its bridge (the rest of a ship is dressed as the rooms above).
    THEME_BRIDGE,
    THEME_COUNT
} Theme;

#define THEME_FIRST_BACK_ROOM THEME_STORAGE
#define THEME_BACK_ROOMS      (THEME_SERVERS - THEME_STORAGE + 1)

typedef enum { LIST_EDGE, LIST_MIDDLE, LIST_WALL, LIST_DECAL, LIST_TOP, LIST_KINDS } ThemeList;

// A random entry from one of a theme's lists, by `pick`; 0 if the list is empty.
int decor_theme_pick(Theme theme, ThemeList list, unsigned pick);
int decor_theme_list_size(Theme theme, ThemeList list);

// How full a room of this theme gets: percent of the free spots along its walls.
int decor_theme_density(Theme theme);

#endif // DECOR_H
