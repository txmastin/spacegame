#include "ship_wear.h"
#include "online.h"
#include "ship.h"
#include "world.h"
#include "session.h"
#include "station_map.h"

#include <stdlib.h>

#define SPOTS_MAX SHIP_WEAR_SPOTS

static const char* const NAMES[SYS_COUNT] = { "sensors", "hardpoints", "shields", "engines" };
const char* ship_wear_system_name(ShipSystem s) { return s >= 0 && s < SYS_COUNT ? NAMES[s] : "systems"; }

// How many panels a hull has, by its size.
static int spots_of(const Ship* sh) {
    if (!sh || sh->owned != SHIP_FLYABLE) return 0;
    int hit = ship_class_def(sh->ship_class)->hit_size;
    return hit <= 19 ? 5 : hit <= 24 ? 6 : hit <= 40 ? 8 : 10;
}

/* Panel i of n, bow to stern: the sensors forward, the engines aft. */
static ShipSystem system_of(int i, int n) {
    int k = n > 0 ? (i * SYS_COUNT + SYS_COUNT - 1) / n : 0;
    if (n < SYS_COUNT) k = i + SYS_COUNT - n;
    return (ShipSystem)(k < 0 ? 0 : k >= SYS_COUNT ? SYS_COUNT - 1 : k);
}

static int count_bits(unsigned m) { int c = 0; while (m) { c += m & 1; m >>= 1; } return c; }

// Seat `seat`'s flown ship and its broken panels.
static Ship* ship_of(int seat, unsigned short** mask) {
    if (seat < 0 || seat >= SESSION_PLAYERS) return NULL;   // nobody's: decorate mode's ship
    FleetRecord* f = session_var_for(seat, &world.ships);
    ShipDecorRecord* d = session_var_for(seat, &world.ship_decor);
    if (!f || !d || f->active < 0 || f->active >= FLEET_MAX) return NULL;
    *mask = &d->broken[f->active];
    return &f->fleet[f->active];
}

int ship_wear_sync(ShipSystem* sys) {
    unsigned short* mask = NULL;
    Ship* sh = ship_of(session_current(), &mask);
    if (!sh) return 0;
    // Online, a guest out flying: the host says which are broken (with the hull).
    if (online_guest_flying()) {
        static unsigned short seen = 0;
        int gave = 0;
        for (int i = 0; i < SHIP_WEAR_SPOTS; i++)
            if ((*mask & (1u << i)) && !(seen & (1u << i))) {
                if (!gave && sys) *sys = system_of(i, spots_of(sh));
                gave++;
            }
        seen = *mask;
        return gave;
    }
    int n = spots_of(sh);
    if (!n || sh->max_hull <= 0) return 0;
    *mask &= (unsigned short)((1u << n) - 1);
    if (sh->hull >= sh->max_hull) { *mask = 0; return 0; }
    // One panel for every n-th of her hull gone.
    int want = (sh->max_hull - sh->hull) * n / sh->max_hull;
    if (want > n) want = n;
    int gave = 0;
    while (count_bits(*mask) < want) {
        int pick = rand() % n;
        while (*mask & (1u << pick)) pick = (pick + 1) % n;
        *mask |= (unsigned short)(1u << pick);
        if (!gave && sys) *sys = system_of(pick, n);
        gave++;
    }
    return gave;
}

int ship_wear_online(ShipSystem s) {
    unsigned short* mask;
    Ship* sh = ship_of(session_current(), &mask);
    int n = spots_of(sh);
    for (int i = 0; i < n; i++)
        if ((*mask & (1u << i)) && system_of(i, n) == s) return 0;
    return 1;
}

int ship_wear_broken(void) {
    unsigned short* mask;
    Ship* sh = ship_of(session_current(), &mask);
    return spots_of(sh) ? count_bits(*mask & ((1u << spots_of(sh)) - 1)) : 0;
}

int ship_wear_spots(int seat, int* xs, int* ys, int* broken, ShipSystem* sys, int max) {
    unsigned short* mask;
    Ship* sh = ship_of(seat, &mask);
    int n = spots_of(sh);
    if (!n) return 0;
    int px[SPOTS_MAX], py[SPOTS_MAX];
    int got = station_map_ship_spots(STATION_MAP_SHIP + seat, px, py, n);
    if (got > max) got = max;
    for (int i = 0; i < got; i++) {
        xs[i] = px[i]; ys[i] = py[i];
        if (broken) broken[i] = (*mask >> i) & 1;
        if (sys) sys[i] = system_of(i, n);
    }
    return got;
}

int ship_wear_spot_at(int seat, int x, int y) {
    int xs[SPOTS_MAX], ys[SPOTS_MAX], broken[SPOTS_MAX];
    int n = ship_wear_spots(seat, xs, ys, broken, NULL, SPOTS_MAX);
    for (int i = 0; i < n; i++)
        if (broken[i] && xs[i] == x && ys[i] == y) return i;
    return -1;
}

int ship_wear_repair(int seat, int spot) {
    unsigned short* mask;
    Ship* sh = ship_of(seat, &mask);
    int n = spots_of(sh);
    if (!n || spot < 0 || spot >= n || !(*mask & (1u << spot))) return 0;
    *mask &= (unsigned short)~(1u << spot);
    // Panels past the ones her deck has room for cannot be reached: they go with the last.
    int xs[SPOTS_MAX], ys[SPOTS_MAX];
    int reachable = station_map_ship_spots(STATION_MAP_SHIP + seat, xs, ys, n);
    if (reachable > 0 && !(*mask & ((1u << reachable) - 1))) *mask = 0;   // (none: her inside not made here, so not known)
    // Her hull back to what the panels still down allow.
    int b = count_bits(*mask);
    int floor_hull = sh->max_hull - (b * sh->max_hull + n - 1) / n;
    if (b == 0) floor_hull = sh->max_hull;
    if (sh->hull < floor_hull) sh->hull = floor_hull;
    return 1;
}

int ship_wear_dark(int seat) {
    unsigned short* mask;
    Ship* sh = ship_of(seat, &mask);
    return sh && sh->owned == SHIP_FLYABLE && sh->max_hull > 0 && sh->hull * 4 < sh->max_hull;
}
