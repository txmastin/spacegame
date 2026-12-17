#ifndef INFLUENCE_H
#define INFLUENCE_H

#include "faction.h"

/* How much pull each faction has. The total is fixed, so helping one costs
   its rivals: the Mercenary Guild and the Psionic Order compete, Helion and
   Port Development compete, and the Port Authority, the black market and the
   pirates compete. The Governor sits above all of it and is not moved.

   Nobody sees these numbers. They show up in the world instead: how far a
   faction's news travels, which Order halls stay open, who a bartender says
   really runs the district. No graphics here. */

#define INFLUENCE_START 100
#define INFLUENCE_FLOOR  40   // no faction is ever wiped out

void influence_init(void);
int  influence_get(Faction f);

// Moves `amount` toward `f`, taken evenly from its rivals (never below the
// floor). Returns how much actually moved.
int influence_help(Faction f, int amount);

// The faction behind a contract desk, for paying out influence.
Faction influence_desk_faction(int mission_faction);

// Who really has the most pull in a district: its home faction, unless a
// rival in the same group has grown half again as strong.
Faction influence_district_leader(int district);

#endif // INFLUENCE_H
