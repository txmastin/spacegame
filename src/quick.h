#ifndef QUICK_H
#define QUICK_H

#include "icons.h"

/* Quick slots: ten spells and special attacks to hand, used straight off
   with the number keys 1 to 0, or on a pad off a dial (LB held, the right
   stick picking, LB let go). Each player's own (world.quick). Anything newly
   learned goes in the first empty slot; the inventory moves things about. */

#define QUICK_TECH 64    // a slot's value from here up is a Technique
#define QUICK_FOOD 128   // and from here, a Food
enum { QUICK_EMPTY, QUICK_SPELL, QUICK_SPECIAL, QUICK_EAT };   // what quick_get says a slot holds

// Puts anything learned since last time into empty slots. Once a frame is plenty.
void quick_sync(void);
// What slot s (0-9) holds (QUICK_...), and *index the Ability, Technique or Food.
int  quick_get(int s, int* index);
// Puts a QUICK_SPELL, _SPECIAL or _EAT in slot s, taking it out of any other slot.
void quick_set(int s, int kind, int index);
void quick_clear(int s);
// The slot something is in, or -1.
int  quick_slot_of(int kind, int index);
const char* quick_name(int s);   // "" for an empty slot
Icon quick_icon(int s);          // ICON_NONE for an empty slot

#endif
