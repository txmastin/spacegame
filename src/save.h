#ifndef SAVE_H
#define SAVE_H

/* One save slot holding the world record. Saved automatically when you dock,
   when you lose a ship, when you step away from a counter, and when you quit
   while docked. Quitting mid-flight keeps the last save, so a run in progress
   is only banked by bringing it home. */

// Loads the saved world into `world`. Returns 1 if a save was found and was
// written by this version of the game; otherwise leaves `world` untouched.
int save_load(void);

// Writes `world` out. Returns 1 on success.
int save_write(void);

// Where the save lives, for log messages.
const char* save_path(void);

#endif // SAVE_H
