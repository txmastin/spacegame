#ifndef DOCKING_H
#define DOCKING_H

#include <SDL.h>
#include "entity.h"

/* Docking, by hand. Each port sits in a shield. Ask it for a berth (the
   interact control, within DOCKING_REQUEST_RANGE) and it opens a way in: an
   opening in the shield on its launch lane, the lane lit out from it by a
   line of wide blue gates. Through the opening under the port's speed limit
   is docking; too fast, and the shield turns you away like anywhere else on
   it. The gates only show the way. */
#define DOCKING_REQUEST_RANGE 2400.0f
#define DOCKING_GATES 10

typedef enum { DOCKING_FLYING, DOCKING_DONE, DOCKING_OFF } DockingStep;

void docking_reset(void);
int  docking_active(void);        // a lane is laid out
int  docking_port(void);          // the port it is for, or -1
int  docking_port_done(void);     // the port just docked at, after DOCKING_DONE
// The port in reach to ask, or -1.
int  docking_can_request(const PlayerShip* player);
// Ask that port for a berth: 1 if a lane is laid out.
int  docking_request(const PlayerShip* player);
// Each frame: DOCKING_DONE the frame you pass through the opening.
DockingStep docking_update(const PlayerShip* player);
// The gates and field in the view, after the world and before the cockpit.
void docking_draw(SDL_Renderer* r);
/* The ports' shields: hit one and you bounce off it -- except through the
   field of a lane you have been given. After the hull has moved. */
void docking_shield(PlayerShip* player);
// What the port is telling you just now, or NULL.
const char* docking_message(SDL_Color* color);

#endif // DOCKING_H
