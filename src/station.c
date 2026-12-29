#include "station.h"
#include "world.h"
#include "geo.h"
#include "ore.h"

#include <math.h>

void station_init(void) {
    for (int s = 0; s < GEO_STATION_COUNT; s++) world.port.hull[s] = STATION_MAX_HULL;
}

static int valid(int s) { return s >= 0 && s < GEO_STATION_COUNT; }

int         station_count(void)  { return GEO_STATION_COUNT; }
float       station_x(int s)     { return geo_station(s)->space_x; }
float       station_y(int s)     { return geo_station(s)->space_y; }
const char* station_name(int s)  { return geo_station(s)->name; }
int         station_is_alive(int s) { return valid(s) && world.port.hull[s] > 0; }
int         station_hull(int s)     { return valid(s) ? world.port.hull[s] : 0; }

int station_any_alive(void) {
    for (int s = 0; s < GEO_STATION_COUNT; s++)
        if (station_is_alive(s)) return 1;
    return 0;
}

int station_take_damage(int s, int amount, Fragment fragments[], int fcount, Uint32 now) {
    if (!station_is_alive(s) || amount <= 0) return 0;

    world.port.hull[s] -= amount;
    if (world.port.hull[s] > 0) return 0;
    world.port.hull[s] = 0;

    // Everything the port was holding, thrown into the void at once. Weighted
    // toward the good stuff: this is its treasury, not a rubble pile.
    static const int TREASURY[ORE_COUNT] = { 5, 10, 15, 25, 25, 20 };
    fragments_burst(fragments, fcount, station_x(s), station_y(s), 0.0f, 0.0f, 0.0f, 0.0f,
                    TREASURY, 4000, now);
    return 1;
}

static float range(int s, float x, float y) {
    float dx = x - station_x(s);
    float dy = y - station_y(s);
    return sqrtf(dx * dx + dy * dy);
}

int station_nearest(float x, float y) {
    int best = -1;
    for (int s = 0; s < GEO_STATION_COUNT; s++) {
        if (!station_is_alive(s)) continue;
        if (best < 0 || range(s, x, y) < range(best, x, y)) best = s;
    }
    return best;
}

float station_range_from(float x, float y) {
    float best = range(0, x, y);
    for (int s = 1; s < GEO_STATION_COUNT; s++) {
        float r = range(s, x, y);
        if (r < best) best = r;
    }
    return best;
}

static void ship_center(const PlayerShip* player, float* x, float* y) {
    *x = player->x + player->width / 2.0f;
    *y = player->y + player->height / 2.0f;
}

float station_distance(const PlayerShip* player) {
    float x, y;
    ship_center(player, &x, &y);
    int s = station_nearest(x, y);
    return (s < 0) ? station_range_from(x, y) : range(s, x, y);
}

// The nearest port and how far it is in all three axes (the ports hang at height 0).
static int nearest_3d(const PlayerShip* player, float* dist) {
    float x, y;
    ship_center(player, &x, &y);
    int s = station_nearest(x, y);
    if (s < 0) return -1;
    float flat = range(s, x, y);
    *dist = sqrtf(flat * flat + player->z * player->z);
    return s;
}

int station_dock_target(const PlayerShip* player) {
    float d;
    int s = nearest_3d(player, &d);
    return (s >= 0 && d <= STATION_DOCK_RANGE) ? s : -1;
}

float station_dock_remaining(const PlayerShip* player, int s) {
    float x, y;
    ship_center(player, &x, &y);
    float dx = station_x(s) - x, dy = station_y(s) - y;
    float d = sqrtf(dx * dx + dy * dy + player->z * player->z) - STATION_DOCK_RANGE;
    return d > 0.0f ? d : 0.0f;
}

int station_in_dock_range(const PlayerShip* player) {
    return station_dock_target(player) >= 0;
}

float station_dock_speed(const PlayerShip* player) {
    return sqrtf(player->vx * player->vx + player->vy * player->vy + player->vz * player->vz) * 60.0f;
}

int station_dock_too_fast(const PlayerShip* player) {
    return station_dock_speed(player) >= STATION_DOCK_SPEED;
}
