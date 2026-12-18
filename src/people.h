#ifndef PEOPLE_H
#define PEOPLE_H

/* Everyone who lives on the stations. Each person has a home, a spot they
   keep during the day and one at night, and an opinion of you. That is
   enough to make a district feel lived in without a schedule system.

   People are generated once, for a new game, into the world record, so their
   opinions and fates are saved. No graphics here. */

#include "walker.h"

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

/* Puts everyone the station layouts place by hand (decorate mode) where they
   say. people_generate does it; call it again after a save loads, so every
   game keeps to the one layout. */
void people_apply_layout(void);

int     people_count(void);
Person* people_get(int index);

/* ---- the day: who is where, and on the move ----

   Everyone keeps their own hours: up between five and nine, to bed between
   eight and midnight (counter keepers keep the lights-up hours more
   closely), so the station doesn't empty and fill all at once. Out of sight
   they are simply wherever their hours put them. On the station you're on
   they walk between the two, and now and then take a few steps about their
   spot and come back. None of the walking is saved: a reload has everyone
   on their spot. */

// Whether this person keeps to their night spot just now.
int  people_is_night(int index);
// Runs the walking on the current station. (px, py): your tile, which nobody
// steps onto; `still`: someone who stays put (who you're talking to), or -1.
void people_motion_update(float dt, int px, int py, int still);
// Everyone straight to their spot, for a station change or a reload.
void people_motion_reset(void);
// While set, everyone stands on the spot for the station's day or night as
// a whole and nobody moves: decorate mode edits those spots.
void people_set_editing(int editing);
// Where to draw them, in fractional tiles, which way they face and whether
// mid-step. Returns 0 if they're nowhere (dead).
int  people_draw_spot(int index, float* x, float* y, Facing* facing, int* moving);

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
