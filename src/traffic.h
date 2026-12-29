#ifndef TRAFFIC_H
#define TRAFFIC_H

#include <SDL2/SDL.h>
#include "entity.h"

/* Ships going about their own business: freighters and shuttles flying the
   lanes between the ports, and short runs out into the belt and back. They
   leave from a port's docking ring and slow to dock at the far one, blinking
   in and out there with a warp flash. To your guns they are civilians, as
   the prospectors are: hit one and it fights back (and that is a crime);
   destroy it and it is gone from the lanes, till another ship takes its
   place. The radar leaves them out. */

#define TRAFFIC_MAX 16

typedef struct {
    int   shown;            // out in space now, not inside a port
    float x, y, z;
    float angle, pitch;     // heading, for the hull's nose
    float vx, vy, vz;       // units a frame, as it moves now
    const char* what;       // "Freighter", "Shuttle": its kind, for a lock
    int   fleet, art, flashy;
    SDL_Color color;
    float jet[3];           // forward, side, turn: its thrusters
} TrafficShip;

// Everyone set going, each partway along a trip. Done once; safe to repeat.
void traffic_init(void);
/* Moves everyone on by `dt` seconds. The flash of a ship docking or leaving
   is shown only if it is within `reach` of (fx, fy, fz): where you are. */
void traffic_update(float dt, float fx, float fy, float fz, float reach);

int                traffic_count(void);
const TrafficShip* traffic_get(int i);

/* As civilian hulls for the rest of space mode -- shots, beams, rams, the
   lock, drawing -- in `out[0 .. traffic_count())`: those out in space alive,
   with their health and shields; the rest not alive. And back again after
   the shooting: whatever was hurt keeps its wounds, and any no longer alive
   (destroyed, or turned on you) is taken off the lanes. */
void traffic_put_hulls(NpcMiner out[]);
void traffic_take_hulls(const NpcMiner in[]);

#endif // TRAFFIC_H
