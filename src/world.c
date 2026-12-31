#include "world.h"
#include "session.h"

World world;

/* Split screen: each player's character -- the record and their ships -- and
   whether they are in the cave, swapped in with their session (session.h).
   The rest of the world is everyone's. Player 1's go in the save;
   player 2's go home to their own slot (save.h). */
SESSION_STATE(world,
    SESSION_VAR(world.player) SESSION_VAR(world.ships) SESSION_VAR(world.cave.inside) SESSION_VAR(world.quick) SESSION_VAR(world.ship_decor))
