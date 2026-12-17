#ifndef SAVE_H
#define SAVE_H

/* Save slots, one per character. Saved automatically when you dock, when you
   lose a ship, when you step away from a counter, and when you quit while
   docked. Quitting mid-flight keeps the last save, so a run in progress is
   only banked by bringing it home.

   save_load and save_write work on the slot chosen with save_use_slot. */

#define SAVE_SLOTS 8

// What the start menu shows without loading the whole world.
typedef struct {
    int  used;          // a save is there
    int  compatible;    // written by this version of the game
    char name[24];
    int  day;
    int  station;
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
int save_write(void);

// Where the chosen slot lives, for log messages.
const char* save_path(void);

#endif // SAVE_H
