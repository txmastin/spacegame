#include "session.h"
#include "travel.h"
#include "credits.h"
#include "clock.h"
#include "world.h"

#include <stdio.h>

int travel_options(StationDest via, int district, TravelOption out[], int max) {
    int links[GEO_MAX_LINKS];
    int n = 0;

    if (via == DEST_TRAM) {
        int count = geo_tram_links(district, links, GEO_MAX_LINKS);
        for (int i = 0; i < count && n < max; i++) {
            TravelOption* o = &out[n++];
            o->via = DEST_TRAM;
            o->district = links[i];
            o->station = geo_district(links[i])->station;
            o->fare = TRAM_FARE;
            o->minutes = TRAM_MINUTES;
            snprintf(o->label, sizeof(o->label), "%-16s %4d cr   %d min",
                     geo_district(links[i])->name, o->fare, o->minutes);
        }
    }
    return n;
}

int travel_take(const TravelOption* o) {
    if (!credits_spend(o->fare)) return 0;
    // Split screen: the other plays on, so the ride is over at once.
    if (session_players() < 2) clock_advance(o->minutes);
    world.player.station = o->station;
    world.player.visited |= 1u << o->station;   // you have been there now
    return 1;
}
