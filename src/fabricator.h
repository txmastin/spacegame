#ifndef FABRICATOR_H
#define FABRICATOR_H

#include <SDL2/SDL.h>

// The ammo fabricator smelts iron out of the hold into cannon rounds while the
// ship is flying. Does nothing when no fabricator is fitted, the hold has no
// iron, or the magazine is already full.

void fabricator_reset(void);
void fabricator_update(Uint32 now);

#endif // FABRICATOR_H
