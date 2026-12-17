#ifndef BOUNTY_H
#define BOUNTY_H

#include <SDL2/SDL.h>

// Crimes against civilian traffic accumulate a bounty. The station answers it
// by sending patrols after you, and will clear it for a price.

#define BOUNTY_ASSAULT        250   // turning a peaceful prospector hostile
#define BOUNTY_CIVILIAN_KILL  900   // total for destroying one, however it went
#define BOUNTY_POLICE_KILL   1600

// Standing lost with the Port Authority per credit of bounty earned. They are
// the ones who post the warrant, so their opinion is what suffers.
#define BOUNTY_REPUTATION_DIVISOR 5

// Finishing one you had already wounded: the assault is on your record, so only
// the balance is added. Killing a prospector always totals BOUNTY_CIVILIAN_KILL.
#define BOUNTY_CIVILIAN_FINISH (BOUNTY_CIVILIAN_KILL - BOUNTY_ASSAULT)

void bounty_init(void);
int  bounty_get(void);
void bounty_add(int amount);

int  bounty_pay_cost(void);   // credits to clear it, 0 if you are clean
int  bounty_pay(void);        // pays and clears; returns the amount settled

// How hard the law is currently looking for you. Interval 0 means not at all.
Uint32 bounty_police_interval_ms(void);
int    bounty_police_cap(void);

#endif // BOUNTY_H
