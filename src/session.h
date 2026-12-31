#ifndef SESSION_H
#define SESSION_H

#include <stddef.h>

/* Split screen: what is each player's own -- the screen they have open,
   their cursors, where they stand, their camera, their fades -- kept apart
   while the world they share stays one.

   A module's per-player state stays in its own statics, read and written as
   ever. The module lists them once (SESSION_STATE below); switching players
   (session_use) puts the one player's values away and brings the other's
   in. Only the current player's values are ever in the statics, so the code
   that uses them needs no change, and with one player nothing is ever
   switched at all.

   Pointers kept in such state are fine so long as they point into shared
   things, or into the same module's own per-player state.

   Listing a module's state:

       SESSION_STATE(station_mode,
           SESSION_VAR(screen)
           SESSION_VAR(player)
           SESSION_VAR(cursor))

   at file scope, after the statics it names. Each starts, for every player,
   at the value it has when the program starts. */

/* Up to four: 0 and 1 at the screen (player 1 and the couch's player 2),
   2 and 3 online guests (docs/online-plan.md). A seat can be empty while a
   higher one is taken: whoever is playing is session_present. */
#define SESSION_PLAYERS 4

// Which player's state is in the statics now (0 or 1).
int session_current(void);

// Puts the current player's state away and brings player `who`'s in.
void session_use(int who);

// Player `who` starts over: every listed static at its starting value, for
// when someone joins. Not the current player.
void session_reset(int who);

// Player `to` takes on a copy of the current player's state: for a player
// joining where the other already is. Not the current player.
void session_copy_current(int to);

// Who is playing: set by main as players join and leave. Player 1 always is.
void session_set_present(int who, int on);
int  session_present(int who);
// How many are playing.
int  session_players(void);
// Players 1 to n present, the rest not (for test harnesses, and versus).
void session_set_players(int n);

// Player `who`'s copy of a listed static (or of a part of one): `var`
// itself for the current player, or for anything shared.
void* session_var_for(int who, void* var);

// `size` bytes from `base` into `out`, as player `who` has them: every listed
// static inside the range comes from their copy. For saving player 1's
// world while player 2 is current, say.
void session_gather(int who, const void* base, size_t size, void* out);

// For SESSION_STATE: listed before main() runs, from each module.
void session_register(void* var, size_t size, const char* name);

#define SESSION_VAR(v) session_register(&(v), sizeof(v), #v);
#define SESSION_STATE(module, ...) \
    __attribute__((constructor)) static void session_state_##module(void) { __VA_ARGS__ }

#endif // SESSION_H
