#ifndef STATION_MODE_H
#define STATION_MODE_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "input.h"

/* Split screen (station_mode.c): player 1 asked a second player in from a
   save slot (-1: no); player 2 asked to go home; who stopped the world
   for both from their pause menu (-1: nobody). */
int  station_take_join_request(void);
int  station_take_leave_request(void);
int  station_mode_pause_both(void);
void station_mode_clear_pause_both(void);
void station_mode_set_pause_both(int who);   // from the flight pause menu
/* Split screen: a time skip (sleep, wait) one player asked the other for:
   who asked (-1: nobody waiting on an answer), what to show, and the
   answer. Dropped when someone leaves. */
int  station_skip_asked_by(void);
const char* station_skip_question(void);
// Player `who`'s yes or no to it; it goes ahead once everyone else says yes.
void station_skip_answer_by(int who, int yes);
// 1 if `who` has yet to answer the question.
int  station_skip_waiting_on(int who);
// After someone leaves: if everyone left has said yes, it's yes.
void station_skip_recount(void);
void station_skip_drop(void);
/* Versus (the sim in a hangar bay): a challenge taken up, as who asked and
   who said yes, once; and whether this player's challenge is out. */
int  station_versus_take(int* a, int* b);
int  station_versus_asked(void);
/* Which of their ships each side takes in: picked as they challenge, and as
   they say yes (station_mode_versus_accept, in their session). A fleet slot,
   -1 if none was picked (the one they fly). Online the host hears the
   guest's with the challenge or the yes (station_versus_set_ship). */
int  station_versus_ship(int who);
void station_versus_set_ship(int who, int slot);
int  station_skip_is_versus(void);          // the question out is a challenge
void station_mode_versus_accept(void);      // a yes to it: which ship first
int  station_mode_versus_picking(int who);  // that player is choosing
// Every challenge's question has this in it (the online guest knows it by it).
#define VERSUS_QUESTION_MARK "challenges you: versus"
// Split screen: whom this player rides with when they launch (-1: nobody).
// Another player's ship boarded at its pad: theirs (a seat), once; -1 none.
int  station_take_board_request(void);
// Aboard someone's docked ship as it launches: now in flight.
void station_mode_now_in_flight(void);
void station_mode_board_other(void);   // aboard the other's ship, launching

/* Ship interiors (station_map.h). station_mode_make_ship makes your own
   ship's inside, in your slot (STATION_MAP_SHIP + your seat). Boarding
   `map`: docked, you come in by the airlock; in flight, you get up from
   the helm. station_mode_aboard: 0 not aboard, 1 your own ship docked, 2 a
   ship in flight. station_take_helm_request: in flight, someone sat at the
   helm (main.c: back to flying, or for a passenger back to their seat);
   docked, the helm is a launch (station_take_launch_request). */
void station_mode_make_ship(void);
/* Decorate mode (F2): a hull's inside to furnish as every new one starts,
   on STATION_MAP_DEV_SHIP, `ship_class` a ShipClass; -1 back to the station
   it was opened on, where you were. */
void station_mode_dev_ship(int ship_class);
void station_mode_board_ship(int map, int in_flight);
int  station_mode_aboard(void);
int  station_take_helm_request(void);
// Split screen: this update is the frame's first on foot (the world's turn).
void station_mode_set_world_turn(int first);
void update_station_mode(const InputState* input);
void draw_station_mode(SDL_Renderer* renderer, TTF_Font* font);
/* Split screen, the two players together on one view (main.c): the deck and
   player 1's things on it; then player 2's things on it (their aim, their
   fight); then each player's bars and menus on their own half. */
void draw_station_mode_world(SDL_Renderer* renderer, TTF_Font* font);
void draw_station_mode_overlay(SDL_Renderer* renderer, TTF_Font* font);
void draw_station_mode_ui(SDL_Renderer* renderer, TTF_Font* font);
/* Where this player stands, in tiles, if they can share a view: walking or
   in a fight or a menu on the deck; not talking, napping, in first person,
   decorating or fading out. Returns 0 if not. */
int  station_mode_merge_spot(float* x, float* y);
/* Online (online.c): player `who` as their own game has them, set here;
   and this player's own, to send (0 if not on a deck). */
void station_mode_puppet(int who, int map, float x, float y, int facing, int moving, int deck);
void station_mode_remote_step(float dt, int walking);
int  station_mode_free_to_fight(void);
void station_mode_notice(const char* text);
/* Online votes to sleep or wait. On the host, in a guest's session: their
   question put to everyone (kind 0: taken back), and its answer once there is
   one (1 yes, -1 no, 0 not yet; on a yes the clock has moved). On a guest:
   the host's answer to this player's. */
void station_mode_remote_ask(int kind, int minutes, const char* what);
int  station_mode_remote_vote(void);
void station_mode_vote_result(int answer);
int  station_mode_avatar(int* map, float* x, float* y, int* facing, int* moving);

// Non-zero while a counter screen is open over the room.
int station_board_is_open(void);

// Returns 1 once after the player uses the hangar to launch, then clears.
int station_take_launch_request(void);

// Returns 1 once after the player picks Exit Game from the pause menu.
int station_take_quit_request(void);

// Non-zero while the pause menu is up; the clock stops.
int station_mode_is_paused(void);

// Returns the station to how it looks on arrival: you stand in the hangar with
// nothing open. Called at startup and whenever the player docks or loses a ship.
// A new character: in their room, the starter quarters on this station.
void station_mode_start_at_home(void);
void station_mode_reset(void);

// Like station_mode_reset, but puts the player where the loaded world record
// says they were standing.
void station_mode_restore(void);

// Puts the player inside the cave cave_enter() has just made.
void station_mode_enter_cave(void);

// DEV: opens screen number `i` of a tour of them all, for test programs.
// Returns 0 past the last; `label` names it.
int station_mode_dev_tour(int i, char* label, int label_size);
// Dev: where the player stands now, and whether mid-step.
void station_mode_dev_where(int* x, int* y, int* moving);
// Down in the underways, looking about: the mouse turns you (player 1's).
int  station_mode_wants_mouse(void);
void station_mode_dev_look(float yaw);
void station_mode_dev_spot(float* x, float* y);
void station_mode_dev_put(int x, int y);

// Mending a panel aboard: where it is and how far along (0..1). 0 if not.
int station_mode_repairing(int* x, int* y, float* progress);

/* Out flying, player `who` sits in ship map `map`'s helm (chair -1) or its
   passenger seat `chair`; map -1, nowhere. Seen there by anyone walking
   about inside. */
void station_mode_set_seated(int who, int map, int chair);
int  station_mode_seated_of(int who, int* chair);   // the map they sit in (-1 none), and the chair (-1 the helm)

#endif
