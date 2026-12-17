#ifndef STATION_H
#define STATION_H

#include "entity.h"
#include "fragment.h"

// The spaceport sits at the world origin. Runs begin just outside it and end by
// flying back and docking, so it is the one fixed landmark in open space.
#define STATION_X            0.0f
#define STATION_Y            0.0f
#define STATION_RADIUS      90.0f
#define STATION_DOCK_RANGE 190.0f   // how close the hull must be to dock

// Where a launched ship is placed: clear of the docking ring so it does not
// immediately re-dock, but close enough that the port is still on screen.
#define STATION_LAUNCH_OFFSET 300.0f

// The port is built to take a beating, but it is not invulnerable. Bringing it
// down ends the game: there is nowhere left to dock, sell, refit or take work.
#define STATION_MAX_HULL 20000

void station_init(void);
int  station_is_alive(void);
int  station_hull(void);

// Returns 1 if this blow destroyed the port, scattering its stores as ore.
int  station_take_damage(int amount, Fragment fragments[], int fcount, Uint32 now);

float station_distance(const PlayerShip* player);
int   station_in_dock_range(const PlayerShip* player);

#endif // STATION_H
