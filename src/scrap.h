#ifndef SCRAP_H
#define SCRAP_H

/* Salvage left in the crates, barrels and toolboxes of the service passages
   and the caves: some of the containers already standing there (decor) hold
   parts worth selling (gear.h). Each one's tier is from how rough the place
   is. Once searched it is empty until it fills again a few days later (more
   gets dumped, more breaks); a cave's stays empty, and goes with the cave.
   Districts' containers are someone's, and stay shut. No graphics here. */

#define SCRAP_MAX         96
#define SCRAP_REFILL_DAYS  4

typedef struct {
    signed char   station;       // a station's map, or STATION_MAP_CAVE
    unsigned char tier;          // 1..5: what it holds
    unsigned char spare;
    unsigned char used;          // a slot in use
    short         x, y;          // the container's anchor tile
    int           searched_day;  // when it was last searched; -1 never
} ScrapPile;

typedef struct {
    ScrapPile piles[SCRAP_MAX];
    int       count;
} ScrapRecord;

/* Picks the stations' stocked containers from what stands in their passages
   now, keeping when each was last searched. On a new game, and on every load
   (decorating can move the containers about). */
void scrap_generate(void);
void scrap_remove_station(int station);
// A cave's: the cave's map must be the one generated.
void scrap_place_cave(unsigned seed, int threat, int hideout);
// An underway floor's (deep.h), in the containers about its rooms.
void scrap_place_deep(int map, unsigned seed, int tier);
// After a load: none left in the tunnels that were shut.
void scrap_remove_outside_districts(void);

int  scrap_count(void);
const ScrapPile* scrap_get(int i);
// The stocked container covering (x, y) of the current map, or -1.
int  scrap_at_tile(int x, int y);
// What it is, for a prompt: "crate", "barrel", "toolbox"...
const char* scrap_noun(int i);
// Something in it today?
int  scrap_full(int i, int today);

/* Goes through it: puts what it held in the bag, writes what was found into
   `out`, and leaves it empty. Returns the number of pieces (0: empty, or the
   pack had no room). */
int  scrap_search(int i, int today, char* out, int size);

#endif // SCRAP_H
