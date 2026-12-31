#ifndef CAVE_H
#define CAVE_H

/* Hollow asteroids. Flying through the field, now and then one turns up
   (world.cave): a marker points to it, and you can land on it and go in. The
   rooms are made from its seed, with foes by how far out it is, and the way
   out leads back to your ship. Once you have been inside it is spent: it
   drifts out of mind when you leave it behind, and another can turn up.
   No graphics here. */

#define CAVE_RADIUS         52.0f   // the rock, in space: half again an ordinary one (20..49, about 35)
#define CAVE_LAND_RANGE    160.0f   // how close the hull must be to land
#define CAVE_CURSED_THREAT 9        // this far out they are alien inside (world.cave.cursed)

/* Each frame in space: may turn one up near the ship, or forget one left far
   behind. Returns 1 on the frame one appears. `now` in milliseconds. */
int  cave_space_update(float ship_x, float ship_y, float ship_vx, float ship_vy, unsigned now);

// The one out there, if any, and whether you can still land on it.
int  cave_site(float* x, float* y, int* landable);
int  cave_can_land(float ship_x, float ship_y);

/* Pirates with a price on them sometimes hole up in one (mission.h
   holed_up): the contract's spot is the rock, and there is no ship to
   shoot down; you land, go in and put them down yourself. */

// Whether the ship could land here, and on what: 0, or one of these.
enum { CAVE_LANDING_FOUND = 1, CAVE_LANDING_HIDEOUT };
int  cave_landing_here(float ship_x, float ship_y);
// Down onto whatever cave_landing_here() found, and in.
void cave_land(float ship_x, float ship_y);

// Down onto it and in: makes the rooms and who is in them.
void cave_enter(void);
// After a reload inside: the rooms again (who is in them was saved).
void cave_restore(void);
// Online: whether someone else's game has them in the cave (their rooms made here if need be).
void cave_puppet(int who, int in);
// Out again, by the arch or otherwise: it is spent, its foes gone.
void cave_leave(void);
int  cave_is_inside(void);
// Split screen: either player (cave_is_inside is the current one).
int  cave_anyone_inside(void);

/* After a fight in a hideout: if its boss is down now, the contract is done.
   Returns 1 then (once), with the boss's name in `name`. */
int  cave_boss_down(char* name, int size);

#endif // CAVE_H
