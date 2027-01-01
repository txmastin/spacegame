#include "bay.h"
#include "fleetart.h"
#include "station_map.h"
#include "clock.h"
#include "session.h"
#include "world.h"
#include "online.h"

#include <stdio.h>
#include <string.h>

/* Other people's ships: any class, in any shipwright's style. A visitor is
   a look (SHIP_LOOK, ship.h), so it is drawn from the same art as yours. */
static const char* visitor_label(int look) {
    static char label[48];
    const char* cls = ship_class_def(SHIP_LOOK_CLASS(look))->name;
    const char* style = ship_style_name(SHIP_LOOK_STYLE(look));
    snprintf(label, sizeof(label), "A %s %s", style, cls);
    for (char* c = label + 2 + strlen(style) + 1; *c; c++)   // "A Nairan scout"
        if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
    return label;
}

// The same answer all day for a station and pad; a new one tomorrow.
static unsigned mix(unsigned a, unsigned b, unsigned c) {
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

static int big(const SpriteSheet* art) { return art->frame_w >= 128; }

/* Where a ship can go: a big one on a free large pad; a small one on a free
   small pad, or (if `spill`) a large pad when the small ones are full. */
static int find_room(const int taken[], int is_big, int spill) {
    for (int b = 0; b < BERTH_MAX; b++)
        if (!taken[b] && station_map_berth_is_large(b) == is_big) return b;
    if (!is_big && spill)
        for (int b = 0; b < BERTH_MAX; b++)
            if (!taken[b] && station_map_berth_is_large(b)) return b;
    return -1;
}

static void place(BerthShip ships[], int taken[], int b, const BerthShip* ship) {
    ships[b] = *ship;
    ships[b].first = b;
    taken[b] = 1;
}

static int out_now[SESSION_PLAYERS];
void bay_set_out(int who, int out) { if (who >= 0 && who < SESSION_PLAYERS) out_now[who] = out; }

/* The whole bay, worked out afresh: cheap, and never out of date. */
static void lay_out(BerthShip ships[BERTH_MAX]) {
    int taken[BERTH_MAX] = { 0 };
    int pads = station_map_berth_count();
    for (int b = 0; b < BERTH_MAX; b++) {
        memset(&ships[b], 0, sizeof(ships[b]));
        ships[b].kind = BERTH_EMPTY;
        ships[b].first = b;
        ships[b].span = 1;
        if (b >= pads) taken[b] = 1;
    }

    /* The players' first, seat by seat, each in fleet order: the same pads in
       everyone's view. Someone else's only if they are at this station, and
       not the one they are out flying. Online, seat by seat as the host has them. */
    int me = session_current(), station = station_map_current();
    for (int h = 0; h < SESSION_PLAYERS; h++) {
        int w = online_local_of_seat(h);
        if (w != me && (!session_present(w) ||
                        *(const int*)session_var_for(w, &world.player.station) != station)) continue;
        const FleetRecord* fr = session_var_for(w, &world.ships);
        for (int slot = 0, f = 0; slot < FLEET_MAX; slot++) {
            const Ship* s = &fr->fleet[slot];
            if (s->owned != SHIP_FLYABLE) continue;
            BerthShip ship;
            memset(&ship, 0, sizeof(ship));
            ship.kind = w == me ? BERTH_YOURS : BERTH_CREW;
            ship.owner = w;
            ship.fleet = f++;
            ship.active = slot == fr->active;
            if (w != me && ship.active && out_now[w]) continue;   // away: out there with them
            ship.art = *ship_look_hull(ship_look_of(s));
            ship.span = 1;
            char name[40];
            snprintf(name, sizeof(name), "%s %s", ship_style_name(s->style), ship_class_def(s->ship_class)->name);
            if (w == me) snprintf(ship.label, sizeof(ship.label), "Your %.40s", name);
            else         snprintf(ship.label, sizeof(ship.label), "Player %d's %.26s", online_player_number(w), name);
            int is_big = big(&ship.art);
            int b = find_room(taken, is_big, 1);
            if (b < 0 && is_big) b = find_room(taken, 0, 0);   // both large pads taken: squeezed in
            if (b >= 0) place(ships, taken, b, &ship);
        }
    }

    // Then visitors, on a little under half of what is left.
    for (int b = 0; b < BERTH_MAX; b++) {
        if (taken[b]) continue;
        unsigned h = mix((unsigned)station_map_current(), (unsigned)clock_day(), (unsigned)b);
        if (h % 100 >= 45) continue;
        // A large pad gets one of the big ships, a small pad one of the rest.
        int want_big = station_map_berth_is_large(b), fitting = 0;
        for (int k = 0; k < SHIP_LOOK_COUNT; k++) fitting += big(ship_look_hull(k)) == want_big;
        if (!fitting) continue;
        int pick = (int)((h >> 8) % (unsigned)fitting), v = 0;
        for (int k = 0; k < SHIP_LOOK_COUNT; k++)
            if (big(ship_look_hull(k)) == want_big && pick-- == 0) { v = k; break; }
        BerthShip ship;
        memset(&ship, 0, sizeof(ship));
        ship.kind = BERTH_VISITOR;
        ship.art = *ship_look_hull(v);
        ship.flashy = (h >> 20) % FLASHY_ODDS == 0;   // the odd show-off
        ship.span = 1;
        // Visitors keep to their own size of pad.
        if (big(&ship.art) != station_map_berth_is_large(b)) continue;
        snprintf(ship.label, sizeof(ship.label), "%s", visitor_label(v));
        place(ships, taken, b, &ship);
    }
}

void bay_berth(int berth, BerthShip* out) {
    BerthShip ships[BERTH_MAX];
    lay_out(ships);
    if (berth < 0 || berth >= BERTH_MAX) { memset(out, 0, sizeof(*out)); out->first = -1; return; }
    *out = ships[berth];
}

int bay_berth_of_fleet(int fleet) {
    BerthShip ships[BERTH_MAX];
    lay_out(ships);
    for (int b = 0; b < BERTH_MAX; b++)
        if (ships[b].kind == BERTH_YOURS && ships[b].fleet == fleet) return ships[b].first;
    return -1;
}

int bay_berth_of_player(int who) {
    BerthShip ships[BERTH_MAX];
    lay_out(ships);
    for (int b = 0; b < BERTH_MAX; b++)
        if ((ships[b].kind == BERTH_YOURS || ships[b].kind == BERTH_CREW) && ships[b].owner == who && ships[b].active)
            return ships[b].first;
    return -1;
}

int bay_berth_at(int x, int y) {
    int b = station_map_berth_at(x, y);
    if (b < 0) return -1;
    BerthShip ship;
    bay_berth(b, &ship);
    return ship.kind == BERTH_EMPTY ? -1 : ship.first;
}
