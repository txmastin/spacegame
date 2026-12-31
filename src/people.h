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
    // Away from home, in another station's hostel: where to put them back.
    unsigned char away;
    signed char   from_station, from_district;
    short         from_home, from_work;
    short         from_day_x, from_day_y, from_night_x, from_night_y;
    int           away_day;      // when they arrived
} Person;

// Fills world.people. Needs station_map_init() first.
void people_generate(void);

/* Puts everyone the station layouts place by hand (decorate mode) where they
   say. people_generate does it; call it again after a save loads, so every
   game keeps to the one layout. */
void people_apply_layout(void);

int     people_count(void);
// Port Development's liaison in Kestrel Port's Hub, who offers its ore
// contracts in person; -1 if there is none (dead, or not in this world).
int     people_development_contact(void);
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
/* Split screen: arriving on the current station. Its people are put on
   their spots, unless the other player is walking about there now. */
void people_motion_arrive(void);
// Once a frame, before anyone's update: how people's motion counts frames.
void people_motion_frame(void);
// Online, a guest's game: people where the host's game has them (online.c).
void people_set_remote(int on);
void people_remote_spot(int index, float x, float y, int facing, int moving);
void people_remote_smooth(float dt);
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

/* ---- travellers ----

   Someone you are flying somewhere walks at your heels on every station
   you're on. Set -1 when nobody is. */
void people_set_follower(int index);

// Has them walk from (x, y) to their spot, as if just arrived there.
void people_walk_from(int index, int x, int y);

/* Moves someone to `station`'s hostel, remembering home; or, when it is
   their home station, puts them back where they live. Returns 0 if the
   hostel is full (they stay as they are). */
int people_travel_to(int index, int station);

/* Someone made for a story, standing at (x, y) day and night, belonging to
   no faction. Returns their index, -1 if there is no room. */
int people_add(int station, int district, const char* name, const char* title, int x, int y);
// Takes someone out of the world for good (a story's extra, done with).
// Their slot goes to the next people_add.
void people_remove(int index);

/* Someone come to stand at (x, y) on `station`, day and night, home
   remembered: people_travel_to(index, their own station) sends them back. A
   story's visitor, not a traveller: no bed needed. */
int people_visit(int index, int station, int x, int y);
// Where someone keeps to from now, day and night; they set off at once.
void people_set_spot(int index, int x, int y);

// How many more travellers `station`'s hostel has beds for.
int people_hostel_room(int station);

#endif // PEOPLE_H
