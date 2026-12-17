#ifndef STATION_H
#define STATION_H

#include "entity.h"
#include "fragment.h"

// The ports of the stations in geo.h, at fixed points in open space. Runs
// begin just outside the one you launched from and end by docking at any of
// them. Threat is measured from the nearest.
#define STATION_RADIUS      90.0f
#define STATION_DOCK_RANGE 190.0f   // how close the hull must be to dock

// Where a launched ship is placed: clear of the docking ring so it does not
// immediately re-dock, but close enough that the port is still on screen.
#define STATION_LAUNCH_OFFSET 300.0f

// The port is built to take a beating, but it is not invulnerable. Bringing it
// down ends the game: there is nowhere left to dock, sell, refit or take work.
#define STATION_MAX_HULL 20000

void  station_init(void);   // every port at full hull

int         station_count(void);
float       station_x(int s);
float       station_y(int s);
const char* station_name(int s);
int         station_is_alive(int s);
int         station_any_alive(void);
int         station_hull(int s);

// Returns 1 if this blow destroyed the port, scattering its stores as ore.
int  station_take_damage(int s, int amount, Fragment fragments[], int fcount, Uint32 now);

// The nearest living port to a point, or -1 if none is left.
int   station_nearest(float x, float y);

// Range from a point to the nearest port, living or dead: how far from
// civilization it is, which is what sets the threat there.
float station_range_from(float x, float y);

// Range from the ship to the nearest living port.
float station_distance(const PlayerShip* player);

// The port the ship is close enough to dock at, or -1.
int   station_dock_target(const PlayerShip* player);
int   station_in_dock_range(const PlayerShip* player);

#endif // STATION_H
