#ifndef DEEP_H
#define DEEP_H

/* The underways: behind the closed door between two districts, a floor
   made afresh, foes in it, and a door out at the far end to the next
   district. Hatches go down to harder floors with better pickings, a floor at
   a time; you climb back the way you came to get out. The floors stay as you
   left them while anyone is down there; once everyone is out in a district
   again (or the game is loaded), they are forgotten, and the next time
   through is a new place. Not saved: a save made down there puts you back at
   the door you went in by.

   Split screen: one set of floors at a time, everyone's; each player is on
   whichever floor they are on. No graphics here. */

#include "station_map.h"

// The current player's floor, 1..DEEP_FLOORS, or 0 if not down there.
int  deep_floor(void);
int  deep_anyone_inside(void);
// The map slot of floor n.
int  deep_map_of(int floor);
// The station a map belongs to: an underway floor's is the station above it.
int  deep_station_of_map(int map);
// The passage the floors are under (with deep_station_of_map), or -1.
int  deep_passage(void);

/* Moving about. Each returns 1 with where to stand on the map it has made
   current (station_map_set_current), or 0 with a reason in `why`. */
int  deep_enter(int station, int passage, int side, int* x, int* y, int* face, char* why, int size);
int  deep_down(int* x, int* y, int* face, char* why, int size);
int  deep_up(int* x, int* y, int* face);
int  deep_teleport(int* x, int* y, int* face);
// Out of floor 1 by the door at `side`: onto the station, at that district's door.
int  deep_leave(int side, int* x, int* y, int* face);
/* Off the floors however it happened (docking, a reload): nothing to place.
   Forgets them if nobody is left down there. */
void deep_drop(void);

// Where a save made down there puts you: in front of the door you came in by.
int  deep_entry_spot(int* x, int* y, int* face);

// "Service Tunnel, level 2"
void deep_describe(char* out, int size);

/* After a load: no floors, and nothing left of the old tunnels (their foes
   and loot); old cull jobs now count the floors under their passage. */
void deep_after_load(void);

// Cull jobs (job.c): the group a passage's floors count as, and back.
#define DEEP_GROUP_BASE 40
int  deep_group_of_passage(int passage);
int  deep_passage_of_group(int group);   // -1 if not one
// What lives under a passage, on floor 1: `kinds` (FoeKind), how many.
int  deep_passage_kinds(int station, int passage, int* kinds, int max);

/* Online (online.c): a guest's game takes the host's floors (deep_set_mirror,
   deep_mirror_take) and asks for what it needs (deep_take_ask: 1 open
   station a's passage b, 2 make floors down to a); the host does it. */
#include <stddef.h>
void   deep_set_mirror(int on);
size_t deep_state_size(void);
void   deep_state_get(void* out);
void   deep_mirror_take(const void* in);
int    deep_take_ask(int* a, int* b);
int    deep_asking(void);
int    deep_host_open(int station, int passage);
void   deep_host_make(int upto);
void   deep_set_floor_for(int who, int map);

#endif // DEEP_H
