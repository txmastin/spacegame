#ifndef COMBAT_H
#define COMBAT_H

#include "walker.h"
#include "gear.h"

/* Fights on foot: real-time tactics on the tiles you were just walking on.

   Everyone has a timer that fills in real time. A full timer is a turn: one
   move and one attack, in either order. Choosing an attack on someone out of
   reach walks you into reach first, and that uses the move. The turn ends
   when both are used or you end it; a turn without an attack, or without a
   move, refills sooner, so holding back is never wasted.

   While you are choosing, time stops for everyone. It runs again once your
   orders are playing out.

   Movement is up, down, left and right, a few tiles a turn, around whatever
   is in the way. Crates, counters and walls block both feet and shots.

   No graphics here: the station draws what this reports. */

#define COMBATANT_MAX   12
#define COMBAT_PATH_MAX 16

typedef enum {
    FIGHTER_FILLING,    // timer running
    FIGHTER_READY,      // timer full, waiting for orders
    FIGHTER_MOVING,
    FIGHTER_ATTACKING
} FighterState;

typedef enum { DOWN_NOT, DOWN_DEAD, DOWN_OUT } DownState;

typedef struct {
    int    foe;                 // index into the foes, -1 for you
    int    x, y;                // the tile they hold (or are stepping onto)
    int    from_x, from_y;
    float  step;                // 0..1 through a step, for drawing
    int    path_x[COMBAT_PATH_MAX], path_y[COMBAT_PATH_MAX];
    int    path_len, path_at;
    Facing facing;

    int    health, health_max;
    float  timer;               // 0..1
    float  turn_seconds;
    FighterState state;
    float  busy;                // seconds left of an attack playing out
    DownState down;
    int    moved, attacked;     // this turn
    int    queued;              // attack this fighter once the walk ends; -1 none

    Weapon weapon;
    int    skill;
    int    protection;
    int    move;
} Fighter;

typedef enum {
    COMBAT_NONE,
    COMBAT_ONGOING,
    COMBAT_WON,
    COMBAT_LOST,
    COMBAT_FLED
} CombatResult;

/* Things for the screen to show for a moment: a shot, a slash, a number. */
typedef enum { FX_SHOT, FX_SLASH, FX_TEXT } EffectKind;

typedef struct {
    EffectKind kind;
    float x0, y0, x1, y1;       // tiles
    char  text[16];
    unsigned char r, g, b;
    float age, life;
} Effect;

#define EFFECT_MAX 24

// Checks whether a foe on this station has noticed you at (x, y). If so a
// fight starts with you and every foe in that group. Returns 1 if it did.
int combat_try_start(int x, int y, Facing facing);

int          combat_active(void);
void         combat_update(float dt);
CombatResult combat_result(void);         // ONGOING while a fight runs
int          combat_credits_won(void);    // after COMBAT_WON
// What each kill pays, in percent of the foe's own range: 100 unless somewhere
// says otherwise (deeper caves pay more; cave.h).
void combat_set_pay_percent(int percent);
void         combat_end(void);            // after the result has been handled

int            combat_fighter_count(void);
const Fighter* combat_fighter(int i);     // 0 is always you
int            combat_fighter_of_foe(int foe);   // -1 if not in this fight

int combat_player_ready(void);

// Every tile you could move to this turn, and the path to one of them.
int combat_can_reach(int x, int y);
int combat_path_to(int x, int y, int out_x[], int out_y[], int max);

int combat_player_moved(void);      // this turn
int combat_player_attacked(void);

/* Fighters you can attack this turn: in reach now, or in reach from
   somewhere you can still walk to. */
int combat_targets(int out[], int max);
/* The walk an attack on this fighter would take first: 0 if none is needed,
   -1 if it cannot be done. */
int combat_attack_path(int fighter, int out_x[], int out_y[], int max);
// The tiles a sweep would cover, for showing before you commit.
int combat_in_reach(int x, int y);

void combat_player_move(int x, int y);
void combat_player_attack(int fighter);   // walks first if it must; a sweep hits all in reach
void combat_player_wait(void);            // ends the turn
void combat_player_switch_weapon(void);   // free: does not use the turn

int           combat_effect_count(void);
const Effect* combat_effect(int i);

// Is there a clear line between two tiles? Walls and furniture block it.
int combat_line_of_sight(int x0, int y0, int x1, int y1);

#endif // COMBAT_H
