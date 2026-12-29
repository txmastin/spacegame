#ifndef COMBAT_H
#define COMBAT_H

#include "walker.h"
#include "gear.h"
#include "psionics.h"
#include "technique.h"
#include "food.h"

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
    int    foe;                 // index into the foes; -1 player 1, -2 player 2 (split screen)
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
    int    grade;               // of that weapon (Grade): scales its damage
    int    skill;
    int    protection;
    int    move;

    int    psi, psi_max;        // yours: full at the start of every fight
    int    fatigue, fatigue_max;   // yours, for special attacks: the same
    int    afraid;              // turns left running from you (Fear)
    int    gone;                // split screen: a player who left a fight the other is still in
} Fighter;

typedef enum {
    COMBAT_NONE,
    COMBAT_ONGOING,
    COMBAT_WON,
    COMBAT_LOST,
    COMBAT_FLED
} CombatResult;

/* Things for the screen to show for a moment: a shot, a slash, a number.
   The rest are things that happened, for the screen to play something for
   once (by serial): at x0, y0, from whoever was at x1, y1. */
typedef enum {
    FX_SHOT, FX_SLASH, FX_TEXT,
    FX_HIT,      // a blow or a round landed, with `weapon`
    FX_MISS,     // it went wide
    FX_FALL,     // they went down; `ko` if only out cold
    FX_HOLD,     // they would have gone down and held on
    FX_NOTICE,   // a foe has seen you
    FX_CAST,     // `ability` used on x0, y0 by whoever was at x1, y1
    FX_FIZZLE,   // it came to nothing, at x0, y0
    FX_SLAM      // shoved into something solid
} EffectKind;

typedef struct {
    EffectKind kind;
    float x0, y0, x1, y1;       // tiles
    char  text[16];
    unsigned char r, g, b;
    float age, life;
    int   serial;               // counts up for good, across fights
    int   weapon;               // FX_HIT, FX_MISS: what was used; -1 otherwise
    int   ability;              // FX_CAST: which; -1 otherwise
    unsigned char landed;       // FX_CAST: it took (hit, scared, moved)
    unsigned char robot;        // the one at x0, y0 is a machine
    unsigned char ko;
} Effect;

#define EFFECT_MAX 24

// Checks whether a foe on this station has noticed you at (x, y). If so a
// fight starts with you and every foe in that group. Returns 1 if it did.
int combat_try_start(int x, int y, Facing facing);

int          combat_active(void);
void         combat_update(float dt);
// Split screen: once a frame, before anyone's update, so a fight two players
// are in moves on once.
void         combat_frame(void);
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
void combat_player_wait(void);            // spends the turn doing nothing
/* Running off: only with every foe at least RUN_DISTANCE tiles away, and
   none with a gun that has you in its sights. */
#define RUN_DISTANCE 4
int  combat_player_can_run(void);
// Why not: 0 nothing stops you, 1 someone too close, 2 someone with a clear shot.
int  combat_player_run_blocker(void);
void combat_player_run(void);             // the fight ends, you got away
void combat_player_switch_weapon(void);   // free: does not use the turn

/* Psionics. A cast is your attack for the turn, and never walks you first:
   the target has to be in range and in sight from where you stand. */
typedef enum {
    CAST_OK,
    CAST_UNKNOWN,      // you never learned it
    CAST_USED,         // you have already attacked or cast this turn
    CAST_NO_PSI,
    CAST_NO_TARGET,    // nobody in range and in sight
    CAST_UNHURT        // a heal, with nothing to heal
} CastCheck;

CastCheck combat_can_cast(Ability a);
// Who it could go to: yourself (0) for AIM_SELF, else foes in range.
int  combat_cast_targets(Ability a, int out[], int max);
int  combat_in_cast_range(Ability a, int x, int y);   // a tile, for showing range
void combat_player_cast(Ability a, int target);
int  combat_player_psi(void);
int  combat_player_psi_max(void);

/* Special attacks (technique.h). Like a cast: the turn's one thing, from
   where you stand, paid in fatigue. */
typedef enum {
    TECH_OK,
    TECH_UNKNOWN,
    TECH_NOT_NOW,      // not your turn
    TECH_TIRED,        // not enough fatigue
    TECH_NO_GUN,       // it needs a gun in hand
    TECH_NO_TARGET     // nobody it could reach
} TechCheck;

TechCheck combat_can_use(Technique t);
// Who it could go to; for TECH_AIM_AROUND, everyone it would hit.
int  combat_tech_targets(Technique t, int out[], int max);
int  combat_in_tech_reach(Technique t, int x, int y);   // a tile, for showing reach
void combat_player_technique(Technique t, int target);   // target ignored for TECH_AIM_AROUND
int  combat_player_fatigue(void);
int  combat_player_fatigue_max(void);

/* Eating or drinking something you carry (food.h): the turn's one thing.
   0 if it would do nothing (everything it restores is already full). */
int  combat_food_helps(Food f);
void combat_player_eat(Food f);

int           combat_effect_count(void);
const Effect* combat_effect(int i);

// Is there a clear line between two tiles? Walls and furniture block it.
int combat_line_of_sight(int x0, int y0, int x1, int y1);

#endif // COMBAT_H
