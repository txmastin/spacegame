#ifndef FIELD_H
#define FIELD_H

/* Split screen: the field in space is everyone's -- one set of rocks, ships
   and shots -- and up to two players fly in it. Each frame the field is
   updated once, in a pass for each ship out there, each in its player's
   session (session.h): that ship's spawning, the enemies nearest it, its
   collisions. The first pass also moves everything that moves on its own.

   With one ship this is the game as it always was. */

#define FIELD_SHIPS 4   // everyone: the couch pair and the online guests (session.h)

// Every ship out there this frame: where (its middle), and whose.
void field_set_ships(const float pos[][3], const int who[], int n);
int  field_ship_count(void);
// The ship nearest a point, as an index into what field_set_ships was given.
int  field_nearest(float x, float y, float z);
int  field_ship_who(int i);

// The pass under way: ship i's, and whether it is the frame's first.
void field_set_pass(int i);
int  field_pass(void);         // which ship's
int  field_pass_first(void);

/* Beyond `radius` of every ship out there; with one, of the given point
   (as anim.c's out_of_range has it). */
int  field_far(float x, float y, float z, float fx, float fy, float fz, float radius);

#endif
