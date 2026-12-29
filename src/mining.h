#ifndef MINING_H
#define MINING_H

#include "entity.h"

// What the beam landed on.
typedef enum {
    BEAM_HIT_NONE,
    BEAM_HIT_ASTEROID,
    BEAM_HIT_ENEMY,
    BEAM_HIT_NPC,
    BEAM_HIT_STATION
} BeamHitKind;

// Where a mining beam ends and what, if anything, it landed on. Either beam
// works one target at a time.
typedef struct {
    int         hit;        // something blocks the beam
    BeamHitKind kind;
    int         index;      // into asteroids[], enemies[], or the ports, per `kind`
    float       end_x, end_y, end_z;  // impact point, or the far end of the beam's reach
} MiningBeam;

// The hand-aimed beam: a ray along the ship's facing that cuts rock and pirates
// alike, and always reaches its full range whether or not it strikes anything.
MiningBeam mining_trace_aimed(const PlayerShip* player,
                              const Asteroid asteroids[], int acount,
                              const Enemy enemies[], int ecount,
                              const NpcMiner miners[], int ncount);

// The auto-miner's beam: swings onto the closest rock in any direction. It is a
// mining tool only and will not fire on enemies.
MiningBeam mining_trace_auto(const PlayerShip* player,
                             const Asteroid asteroids[], int acount);

#endif // MINING_H
