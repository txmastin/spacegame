#ifndef PEOPLE_H
#define PEOPLE_H

/* Everyone who lives on the stations. Each person has a home, a spot they
   keep during the day and one at night, and an opinion of you. That is
   enough to make a district feel lived in without a schedule system.

   People are generated once, for a new game, into the world record, so their
   opinions and fates are saved. No graphics here. */

#define PEOPLE_MAX 128

typedef struct {
    char          name[24];
    char          title[24];     // what they do, as anyone would put it
    signed char   station;
    signed char   district;
    signed char   faction;       // Faction, or FACTION_NONE
    unsigned char liking;        // 0..100: how much they like you
    unsigned char alive;
    short         home;          // building in their station, -1 if none
    short         work;          // building they keep a counter in, -1 if none
    short         day_x, day_y;
    short         night_x, night_y;
} Person;

// Fills world.people. Needs station_map_init() first.
void people_generate(void);

int     people_count(void);
Person* people_get(int index);

// A name in the station style, for suggesting one to the player.
void people_random_name(char* out, int size);

// Where they are right now, which depends on the time of day.
void people_tile(int index, int* x, int* y);

// Who is standing on (x, y) right now, or -1.
int people_at(int station, int x, int y);

// Who is inside `building` right now. Returns how many were written.
int people_in_building(int station, int building, int out[], int max);

// Someone who lives in `building`, or -1.
int people_resident_of(int station, int building);

#endif // PEOPLE_H
