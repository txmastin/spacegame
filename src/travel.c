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
    } else if (via == DEST_SHUTTLE) {
        int from = geo_district(district)->station;
        int count = geo_shuttle_links(from, links, GEO_MAX_LINKS);
        for (int i = 0; i < count && n < max; i++) {
            TravelOption* o = &out[n++];
            o->via = DEST_SHUTTLE;
            o->station = links[i];
            o->district = geo_port_district(links[i]);
            o->fare = SHUTTLE_FARE;
            o->minutes = SHUTTLE_MINUTES;
            snprintf(o->label, sizeof(o->label), "%-16s %4d cr   %d h",
                     geo_station(links[i])->name, o->fare, o->minutes / 60);
        }
    }
    return n;
}

int travel_take(const TravelOption* o) {
    if (!credits_spend(o->fare)) return 0;
    clock_advance(o->minutes);
    world.player.station = o->station;
    world.player.visited |= 1u << o->station;   // you have been there now
    return 1;
}
