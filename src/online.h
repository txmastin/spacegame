#ifndef ONLINE_H
#define ONLINE_H

#include "world.h"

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
// Seats them: they get the world (as player 1's game has it now) and their seat.
void online_host_seat(int id, int seat);
void online_host_refuse(int id, const char* why);
// A seated guest gone (hung up, or left): their seat, or -1 if nobody.
int  online_host_take_leave(void);
// Whether `seat` is an online guest's.
int  online_host_seat_remote(int seat);

// After updating: each guest's walker set as they last sent it (smoothed),
// and everyone's whereabouts sent out (about 20 times a second).
void online_host_apply(void);
void online_host_send(void);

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
void online_guest_leave(void);   // a goodbye, then the line closed

void online_shutdown(void);

#endif // ONLINE_H
