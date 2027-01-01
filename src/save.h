#ifndef SAVE_H
#define SAVE_H

/* Save slots, one per character. Saved automatically when you dock, when you
   lose a ship, when you step away from a counter, and when you quit while
   docked. Quitting mid-flight keeps the last save, so a run in progress is
   only banked by bringing it home.

   save_load and save_write work on the slot chosen with save_use_slot. */

#include "world.h"

#define SAVE_SLOTS 8

// What the start menu shows without loading the whole world.
// Where a save was made, when it was not at a station.
#define SAVE_AT_ASTEROID (-1)
#define SAVE_AT_HIDEOUT  (-2)

typedef struct {
    int  used;          // a save is there
    int  compatible;    // written by this version of the game
    char name[24];
    int  day;
    int  station;          // or SAVE_AT_ASTEROID / SAVE_AT_HIDEOUT
    int  credits;
} SaveInfo;

// Fills one entry per slot.
void save_list(SaveInfo out[SAVE_SLOTS]);

// The first empty slot, or -1 if all are taken.
int save_free_slot(void);

void save_use_slot(int slot);
int  save_current_slot(void);
int  save_delete(int slot);

// Loads the chosen slot into `world`. Returns 1 if it held a save written by
// this version of the game; otherwise leaves `world` untouched.
int save_load(void);

// Writes `world` to the chosen slot. Returns 1 on success.
// Off: save_write and save_write_guest write nothing (versus).
void save_set_writing(int on);
/* Whether player 1's save can be written now: not mid-match (versus), not
   while out flying (walking about inside a ship in flight: a run in flight
   is not banked). */
enum { SAVE_OK_NOW, SAVE_BLOCKED_MATCH, SAVE_BLOCKED_FLYING };
int save_blocked(void);
int save_write(void);
/* Player `who` is out flying but walking about inside their ship (main.c):
   nothing of a flight is banked, so saves leave them be till they are back
   at a port. Player 1's world is theirs, so it isn't written either. */
void save_hold(int who, int on);

/* Split screen: player 2 (or another visitor, `who` 1 to 3) visits from a
   slot of their own. Their character (the record and the ships) is read
   into session `who`, and written back on every save_write, and
   save_write_guest; the rest of their world is left alone. Not the chosen
   slot itself, nor another visitor's. 0 if it would not load. */
int  save_load_guest(int slot, int who);
int  save_write_guest(void);          // every visitor's
int  save_write_guest_for(int who);
void save_end_guest(int who);         // they have gone: no more writing back
int  save_guest_slot(int who);        // -1 with no one visiting there
int  save_slot_visiting(int slot);    // 1 if a visitor is playing out of `slot` now

/* Online. A guest's character out of their own slot, to bring along: the
   version it was saved at, or 0 if it would not read. */
int  save_read_character(int slot, PlayerRecord* player, FleetRecord* ships, QuickRecord* quick);
// Slot `slot`'s ships' furniture (world.h), for bringing your own into someone else's world. 1 if read.
int  save_read_ship_decor(int slot, ShipDecorRecord* out);
// The guest's game: from now on save_write writes only the character, into `slot` (-1: off).
void save_set_online_guest(int slot);
// The host's world, as it came, in place of `world` (as save_load does from a file).
int  save_load_world_from(const World* w);

// Where the chosen slot lives, for log messages.
const char* save_path(void);

#endif // SAVE_H
