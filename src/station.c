#include "station.h"

#include "ore.h"

#include <math.h>

static int hull = STATION_MAX_HULL;

void station_init(void) {
    hull = STATION_MAX_HULL;
}

int station_is_alive(void) { return hull > 0; }
int station_hull(void)     { return hull; }

int station_take_damage(int amount, Fragment fragments[], int fcount, Uint32 now) {
    if (hull <= 0 || amount <= 0) return 0;

    hull -= amount;
    if (hull > 0) return 0;

    hull = 0;

    // Everything the port was holding, thrown into the void at once. Weighted
    // toward the good stuff: this is its treasury, not a rubble pile.
    static const int TREASURY[ORE_COUNT] = { 5, 10, 15, 25, 25, 20 };
    fragments_burst(fragments, fcount, STATION_X, STATION_Y, 0.0f, 0.0f,
                    TREASURY, 4000, now);
    return 1;
}

float station_distance(const PlayerShip* player) {
    float px = player->x + player->width / 2.0f;
    float py = player->y + player->height / 2.0f;
    float dx = px - STATION_X;
    float dy = py - STATION_Y;
    return sqrtf(dx * dx + dy * dy);
}

int station_in_dock_range(const PlayerShip* player) {
    if (!station_is_alive()) return 0;   // nothing left to dock with
    return station_distance(player) <= STATION_DOCK_RANGE;
}
