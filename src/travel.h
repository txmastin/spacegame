#ifndef TRAVEL_H
#define TRAVEL_H

#include "geo.h"

/* Paid travel: trams between districts of one station, shuttles between
   stations. Both cost money and take in-game time. No graphics here. */

typedef struct {
    StationDest via;       // DEST_TRAM (between stations, you fly yourself)
    int  station;          // where you end up
    int  district;
    int  fare;
    int  minutes;
    char label[64];
} TravelOption;

#define TRAVEL_MAX_OPTIONS GEO_MAX_LINKS

// The routes from the counter of kind `via` in `district`.
int travel_options(StationDest via, int district, TravelOption out[], int max);

// Pays the fare and moves the clock and the player's station. Returns 0 if
// the fare is unaffordable, and then changes nothing.
int travel_take(const TravelOption* option);

#endif // TRAVEL_H
