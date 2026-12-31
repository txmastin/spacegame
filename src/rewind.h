#ifndef REWIND_H
#define REWIND_H

#include <SDL2/SDL.h>

/* Where each player's ship was, these last moments: for the host to judge a
   shot by an online guest against the ship where the guest saw it, not where
   it has got to since (lag compensation). One pose a frame, per seat. */
void rewind_record(int who, Uint32 at, float x, float y, float z);
void rewind_forget(int who);
// Seat `who`'s ship's middle at time `at`, between the two poses about it. 0 if none that old.
int  rewind_pose(int who, Uint32 at, float* x, float* y, float* z);

#endif
