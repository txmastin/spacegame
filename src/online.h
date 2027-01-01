#ifndef ONLINE_H
#define ONLINE_H

#include "world.h"
#include "input.h"
#include "entity.h"

/* Online play (docs/online-plan.md). The host's game owns the world; a
   guest's game runs their own character with no wait, and the two keep
   each other told:

   - a guest's game sends where they are about 30 times a second;
   - the host's sends everyone's whereabouts, and the clock, 20 times a
     second;
   - each draws the others a tenth of a second behind, smoothed between
     what came in, so they move evenly whatever the line does.

   On the host, online guests take the online seats (2 and 3); on a guest's
   game everyone else is shown in the sessions after its own. */

/* ---- hosting ---- */

// Opens to guests on `port`, who must give `code`. 0 if the port won't open.
int  online_host_open(int port, const char* code);
void online_host_close(void);
int  online_hosting(void);
int  online_host_port(void);
const char* online_host_code(void);
int  online_host_guests(void);

// Once a frame: new connections, their hellos, and what guests sent.
void online_host_frame(void);

// Someone asking in, with their character: main gives them a seat or refuses.
typedef struct {
    int          id;        // which connection
    PlayerRecord player;
    FleetRecord  ships;
    QuickRecord  quick;
} OnlineJoin;
int  online_host_take_join(OnlineJoin* out);
/* Seats them: they get the world (as player 1's game has it now) and their
   seat; `ride`, the seat whose ship they come aboard (joined while it flies), or -1. */
void online_host_seat(int id, int seat, int ride);
void online_host_refuse(int id, const char* why);
// A seated guest gone (hung up, or left): their seat, or -1 if nobody.
int  online_host_take_leave(void);
// Whether `seat` is an online guest's.
int  online_host_seat_remote(int seat);
// Whether an online guest is free for a foe to set on (walking about, nothing open).
int  online_host_seat_free(int seat);

// After updating: each guest's walker set as they last sent it (smoothed),
// and everyone's whereabouts sent out (about 20 times a second).
void online_host_apply(void);
void online_host_send(void);
// Whether an online guest is flying (1), on foot (0), or not heard from yet (-1).
int  online_host_seat_flying(int seat);
/* Their flight, for a frame of their ship here: what they hold and pressed
   (into `in`), and, as each of their words comes, their ship put where their
   game has it; between words it flies on here as they steer it. 0 if
   nothing has come. */
int  online_host_flight(int seat, InputState* in, PlayerShip* ship);
/* Where a guest is in a ship, as their game says: whose (`pilot`, a seat
   here; -1 none, or their own), walking about inside, at its helm (and
   their hands on it), in their own passenger seat; at a turret, its aim and
   trigger. 0 if nothing has come. */
typedef struct {
    int pilot, aboard, driving, own_seat;
    InputState hands;
    Vec3 turret_dir;
    int turret_fire;
} OnlineRide;
int  online_host_ride(int seat, OnlineRide* out);
int  online_host_avatar_map(int seat);   // the map their walker is on (-1 not heard)
/* Each frame, for a guest out there: the ship they see from (theirs or the
   one they ride; NULL none), the passenger chair they're in (-1), and
   someone else's hands on their own ship's helm (NULL nobody). */
void online_host_crew(int seat, const PlayerShip* view, int chair, const InputState* drive);
void online_host_ship_pose(int seat, PlayerShip* ship);
/* Versus: there and back to a guest, ms (0 for anyone playing here): how far
   behind the ships they shoot at are, as they see them (main.c rewinds). */
int  online_host_view_lag(int seat);
// Something said to a guest (their notice line).
void online_host_tell(int seat, const char* text);
// A guest in a match giving it up, once.
int  online_host_take_forfeit(int seat);
/* The match, told to every guest (called each frame; only a change is sent),
   and where a guest in it starts a round: till their game says it has them
   there, their ship stays where the host put it. */
void online_host_versus(int on, const int who[2], const int score[2], int winner);
void online_host_versus_place(int seat, float x, float y, float angle);
// Every ship flying this frame, and whose: for the guests out there to see.
void online_host_set_ships(PlayerShip* const ships[], const int who[], int n);

/* ---- joining ---- */

enum { ONLINE_OFF, ONLINE_CONNECTING, ONLINE_WAITING, ONLINE_READY, ONLINE_PLAYING, ONLINE_FAILED };

// Starts joining `host` (port) with the code, bringing the character in save slot `slot`.
int  online_join(const char* host, int port, const char* code, int slot);
int  online_join_state(void);
const char* online_join_error(void);
// READY: the host's world, the seat given, and the character brought.
const World* online_join_world(int* seat);
void online_join_character(PlayerRecord* player, FleetRecord* ships, QuickRecord* quick);
void online_join_playing(void);   // the world is loaded: play
int  online_guest(void);          // playing as someone's guest
int  online_guest_slot(void);

// Once a frame on a guest's game: what came in, and this player's whereabouts out.
void online_guest_frame(void);
// The others' walkers, smoothed, for drawing.
void online_guest_apply(void);
// After updating: what this player did and changed, to the host.
void online_guest_send(void);
/* Flying as a guest: your ship (NULL on foot), each frame; and the field's
   frame, the host's moved on till its next word, in place of running it. */
// `controls`: what she flies on when nobody is at her helm (walking about inside), else NULL for your own.
void online_guest_set_ship(PlayerShip* ship, const InputState* controls);
/* Where you are in a ship, each frame: whose (`pilot`, a session here; -1
   none or your own), walking about inside, at its helm and your hands on
   it, in your own passenger seat; a turret's aim and trigger. */
typedef struct {
    int pilot, aboard, driving, own_seat;
    InputState hands;
    Vec3 turret_dir;
    int turret_fire;
} OnlineCrewSelf;
void online_guest_set_crew(const OnlineCrewSelf* c);
// A player's number as everyone sees it (the host 1, then the rest in seat order, no gaps).
int  online_player_number(int who);
int  online_local_of_seat(int seat);         // the host's seat as a session here (as it is, hosting or alone)
int  online_guest_chair(void);                 // your passenger chair out there, as the host counts (-1)
int  online_guest_driven(InputState* hands);   // someone else at your ship's helm: their hands
int  online_guest_take_joined_ride(void);      // joined while the host flew: aboard whose (a session), once; else -1
/* Someone else (a session here): out in their ship, and where it is (last
   word, drifted on) and how it looks; wrecked; the map they walk; where they sit. */
int  online_guest_other_flying(int who, PlayerShip* ship, int* look);
int  online_guest_other_wrecked(int who);
int  online_guest_other_map(int who);
int  online_guest_other_seated(int who, int* chair);
void online_guest_space(PlayerShip* mine, int riding);   // riding: the session whose ship `mine` is (-1 your own)
// A question of sleeping or waiting put to you (NULL if none); your answer; and yours to put.
const char* online_guest_vote_question(void);
void online_guest_vote_answer(int yes);
// A yes to a challenge, with the ship (fleet slot) you take in; whether the question is a challenge.
void online_guest_vote_answer_ship(int slot);
int  online_guest_vote_is_versus(void);
void online_guest_vote_start(int kind, int minutes, const char* what);
void online_guest_leave(void);   // a goodbye, then the line closed

void online_shutdown(void);

#endif // ONLINE_H
/* Versus, as a guest: the match as the host says (scores yours first;
   winner 0 you, 1 them, 2 someone else's match, -1 none yet), and what to
   do about it -- out to the arena, a round's start, or home. */
typedef struct { int on, mine, me_score, them_score, winner, winner_seat, foe; } OnlineVersus;   // foe: who you fight, as seen here
enum { VERSUS_EVENT_NONE, VERSUS_EVENT_START, VERSUS_EVENT_PLACE, VERSUS_EVENT_END };
int  online_guest_versus(OnlineVersus* out);
int  online_guest_versus_event(float* x, float* y, float* angle);
// A panel mended in a ship while it is out (the host's to keep, then): `whose`, a session here (0 yours).
void online_guest_repair(int whose, int spot);
void online_guest_forfeit(void);
int  online_guest_flying(void);

