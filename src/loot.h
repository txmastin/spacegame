#ifndef LOOT_H
#define LOOT_H

#include "gear.h"

/* What the fallen leave behind, where they fell.
   - Credits spill out on the floor, gold: walk over them to take them.
   - Everything else stays on the body: face it and search it, the way you
     search a crate or a can, and you take all your pack has room for.
   - Something you drop from your pack lies on the floor; walk back over it to
     pick it up again (not while you are still standing where you dropped it).
   All of it stays on whichever map it is on till someone takes it, and a body
   goes once it is empty or its owner is back on its feet. Not kept in the save. */

#define LOOT_MAX   64   // things on the floor
#define BODY_MAX   32   // the fallen, with something still on them
#define BODY_ITEMS 4

#define LOOT_FOOD 16    // a floor drop's kind past the bag's: a Food (type), dropped by you

// A fight begins: what goes down in it is this fight's (loot_take_back).
void loot_fight_begins(void);
// The foe (foe.h index) went down with `credits` in its pockets: its body, and the coins round it.
void loot_from_foe(int foe, int credits);
/* They got up again with their things (a story's opponent): this fight's drops
   and bodies go. Returns the credits that were lying about, for them to pay. */
int  loot_take_back(void);

/* Picks up whatever lies under (x, y) on the current map (tiles): credits and
   things dropped. Says what into `said` (empty if nothing worth saying);
   returns how many it took. */
int  loot_pick_up(float x, float y, char* said, int size);
/* Out of your pack onto the floor at (x, y): kind is a BagKind or LOOT_FOOD.
   Returns 0 if there was none to drop. */
int  loot_put_down(int kind, int type, Grade g, int n, float x, float y);

// The drops on the current map, for drawing: how many slots, and slot i's spot and item (0 if empty or elsewhere).
// Credits are an item of kind BAG_EMPTY, the amount in `credits` (if given).
int  loot_slots(void);
int  loot_drop(int i, float* x, float* y, BagItem* item);
int  loot_drop_credits(int i);

/* The fallen. A body on tile (x, y) of the current map with something on it,
   or -1; which foe it was; and searching it. */
int  loot_body_at(int x, int y);
int  loot_body_of_foe(int foe);       // its body here, or -1
int  loot_body_foe(int body);
// Takes what fits; says what into `said`. Returns how many things it took.
int  loot_search_body(int body, char* said, int size);

// Online (online.c): the drops and bodies as tables, and keeping what is a player's own.
#include <stddef.h>
void* loot_drop_table(size_t* elem, int* count);
void* loot_body_table(size_t* elem, int* count);
void  loot_keep_own(const void* was_drops);
void  loot_clear_own(int i);

#endif // LOOT_H
