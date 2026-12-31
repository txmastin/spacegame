#ifndef LOCK_H
#define LOCK_H

#include "entity.h"

/* A target lock: a rock, a ship or a port picked out near the gunsight (R3 on
   a pad, T on the keys, by default), bracketed in the view with its range, and
   marked on the scope. Pressing again on the same thing, or on empty space,
   lets it go. A port takes a lock at any range: locked, it calls out the
   distance left to its docking ring, and your speed coming in. */
typedef enum { LOCK_NONE, LOCK_ENEMY, LOCK_ROCK, LOCK_STATION, LOCK_CIVILIAN, LOCK_PLAYER } LockKind;

#define LOCK_RANGE 3000.0f   // the furthest a lock takes

void lock_clear(void);
// Locked onto player `who`'s ship (session.h numbering): versus, each round.
void lock_set_player(int who);
/* Split screen: the other players' ships out there, and whose each is (their
   session), for this player to lock; hostile in versus. Set each frame,
   before lock_pick and lock_where. */
void lock_set_others(const PlayerShip* const ships[], const int who[], int count, int hostile);
// The player locked: whose ship (their session), or -1. Hostile: in versus.
int lock_player(void);
int lock_player_hostile(void);
/* The civilian ships a lock can take besides: space mode's list of them,
   the prospectors and then the traffic on the lanes (traffic.h). Set once. */
void lock_set_prospectors(const NpcMiner* miners, int count);
// The civilian locked: what it is ("Prospector", "Freighter"); NULL if the lock is not one.
const char* lock_civilian(void);
void lock_pick(const PlayerShip* player, const Asteroid rocks[], int rock_count,
               const Enemy enemies[], int enemy_count);
/* Where the lock is now, and how big: 0 if there is none, or it has been lost
   (destroyed, gone out of range, its slot taken by something else). */
int lock_where(const Asteroid rocks[], int rock_count, const Enemy enemies[], int enemy_count,
               Vec3* at, float* radius, LockKind* kind);
// And which way, and how fast, it is going (units a frame).
Vec3 lock_velocity(const Asteroid rocks[], const Enemy enemies[]);
// The ship locked, or NULL when it is a rock or nothing.
const Enemy* lock_enemy(const Enemy enemies[], int enemy_count);
// The port locked, or -1.
int lock_station(void);

#endif
