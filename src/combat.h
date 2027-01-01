#ifndef COMBAT_H
#define COMBAT_H

#include "walker.h"
#include "gear.h"
#include "psionics.h"
#include "technique.h"
#include "food.h"

/* Fights on foot, in real time, on the tiles you were just walking on.

   You walk a tile at a time and aim apart from that, twin-stick fashion: a
   stick or the mouse, else the way you face. A blade takes the tile you aim
   at, a sweep the tiles round that way, a gun and a spell go down the line.
   Every blow costs a little fatigue, a special attack more, and a spell psi;
   both come back by themselves, fatigue faster with more of it, psi faster
   with psionic skill. You stand still while a spell comes together.

   Foes come at you on their own clocks: a moment's wind-up before each blow
   or shot, which a step out of reach (or out of their line) dodges.

   Getting far enough from every foe is getting away. Crates, counters and
   walls block both feet and shots.

   No graphics here: the station draws what this reports. */

#define COMBATANT_MAX   12

typedef enum {
    FIGHTER_IDLE,       // free to walk or act
    FIGHTER_CHOOSING,   // a player with a list open (Items): time stands still
    FIGHTER_MOVING,     // a step under way
    FIGHTER_WINDUP,     // a foe about to strike: the moment to get out of the way
    FIGHTER_ATTACKING,  // a blow, or something eaten, playing out
    FIGHTER_CASTING     // a player standing still, casting
} FighterState;

typedef enum { DOWN_NOT, DOWN_DEAD, DOWN_OUT } DownState;

typedef struct {
    int    foe;                 // index into the foes; -1 player 1, -2 player 2 (split screen)
    int    x, y;                // the tile they are on (a foe: the one it is walking to)
    float  px, py;              // where they are exactly, in tiles: they move freely
    float  speed;               // tiles a second, walking
    Facing facing;

    int    health, health_max;
    FighterState state;
    float  busy;                // seconds left of a wind-up, a blow or a cast
    float  busy_full;           // what it started at, for drawing
    float  cooldown;            // seconds until they can attack again
    float  attack_seconds;      // between one attack and the next
    float  stun;                // seconds staggered: no stepping, no striking
    DownState down;
    int    target;              // who a wind-up is aimed at; -1 none
    int    ability;             // a cast's (Ability)

    Weapon weapon;
    int    grade;               // of that weapon (Grade): scales its damage
    int    skill;
    int    protection;
    int    move;

    int    psi, psi_max;        // a player's: carried in from walking about
    int    fatigue, fatigue_max;
    float  psi_part, fatigue_part, psi_rate, fatigue_rate;   // coming back, a second
    float  afraid;              // seconds left running from you (Fear)
    // What spells and special attacks leave on someone, in seconds left
    // (ward: points of damage it will still turn aside).
    float  slowed;              // half speed, and slower to strike again (Frost lance, suppressed)
    float  bleeding, burning;   // a point of damage every so often (Open a vein; Fire nova)
    float  hurt_part;           //   toward the next point
    int    hurt_by;             //   whose doing (a fighter), for who it counts for
    float  regen, regen_part;   // healing a point every so often (Regenerate)
    int    regen_left;          //   points still to come
    int    ward;                // damage still to turn aside (Ward)
    float  calm;                // won't fight till hurt (Pacify)
    float  enraged;             // goes for whoever is nearest, its own included (Enrage)
    float  rooted;              // can't move, can still strike (Vine snare, Frost nova)
    float  held;                // in a bubble: can't move or strike (Water prison)
    int    gone;                // split screen: a player who left a fight the other is still in

    float  aim;                 // a player's aim, radians (0 right, +y down), while aiming
    int    aiming;              // 0: they aim the way they face
    // A player's held way (a stick's tilt, up to 1 long), and running.
    float  mx, my;
    int    run;                 // held down: faster, for fatigue
    int    walking, running;    // this frame
    float  run_part;            // fatigue running has spent, short of a point
    float  walked;              // tiles walked, toward the next "under fire" step
    int    sliding;             // a foe shoved: sliding to its tile, not walking
    // A foe's way of going: how it moves now, where it heads, when it thinks again.
    float  vx, vy;
    float  goal_x, goal_y;
    float  replan;
    int    strafe;              // which way it circles you, keeping its distance (+1, -1)
    int    queued;              // an attack pressed a moment early: it goes when it can
    int    steps;               // walked under fire, toward athletics
    float  said_tired;          // seconds since "tired" was last said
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
    FX_SLAM,     // shoved into something solid
    FX_CHARGE,   // a spell, `ability`, coming together in the hands of whoever is at x0, y0
    FX_TECH,     // special attack `ability` (a Technique) on x0, y0 by whoever was at x1, y1; `landed`: with the right weapon
    FX_WARDED,   // a blow on x0, y0 turned aside by a ward
    FX_BLINK     // whoever was at x1, y1 is at x0, y0 now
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
    unsigned char special;      // FX_HIT, FX_SHOT: part of a special attack (FX_TECH draws it)
} Effect;

#define EFFECT_MAX 24

/* Fatigue and psi, walking about: what you have now and the most you can.
   They come back over time, in a fight or out of one (combat_tick). */
int  combat_player_fatigue(void);
int  combat_player_fatigue_max(void);
int  combat_player_psi(void);
int  combat_player_psi_max(void);
// Out of a fight, once a frame: what has come back since.
void combat_tick(float dt);
// Out of a fight: spends it if you have it. Returns 1 if you did.
int  combat_spend_fatigue(int amount);
/* Running walking about costs fatigue as it does in a fight: whether you
   have the breath, and the ground covered at `speed` (tiles a second). */
int  combat_can_run(void);
void combat_tick_at(unsigned now_ms);   // fatigue and psi coming back, wherever you are (not paused): SDL_GetTicks()
void combat_ran(float went, float speed);
int  combat_spend_psi(int amount);
/* Shots and bolts fly till they hit something: a wall, or whoever is first
   in the way. (A foe still waits till you are in its weapon's range to fire.) */
#define COMBAT_FLY_RANGE 40
#define ATTACK_FATIGUE 2   // a plain blow
#define SPRINT_FATIGUE 6.0f   // a second of running, in a fight (it doesn't come back meanwhile)

// Checks whether a foe on this station has noticed you at (x, y). If so a
// fight starts with you and every foe in that group. Returns 1 if it did.
int combat_try_start(float x, float y, Facing facing);
/* You went for foe `foe` first (struck at it, cast at it): a fight with it
   and everyone near it. Returns 1 if one started (or you joined one). */
int combat_start_with(int foe, float x, float y, Facing facing);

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
// Foes in fights from here on have this much of their health (100 normal).
void combat_set_foe_health_percent(int percent);
void combat_set_foe_damage_percent(int percent);   // deeper floors hit harder (deep.c)
// Split screen: anyone at all in a fight (foe indices must hold still).
int  combat_anyone_fighting(void);
void         combat_end(void);            // after the result has been handled

int            combat_fighter_count(void);
const Fighter* combat_fighter(int i);     // 0 is always you
// A poison cloud hanging over the fight: where (1), or 0 for none.
int combat_cloud(float* x, float* y);
int            combat_fighter_of_foe(int foe);   // -1 if not in this fight

/* Your controls, a frame at a time: the way you hold (a stick's tilt, up to
   1 long), and whether you run. You go any way at once; running costs
   fatigue, and outruns most foes. */
void combat_player_steer(float mx, float my, int run);
// Free to act: not mid-blow, mid-cast or staggered.
int  combat_player_free(void);
/* Where you aim: on, at `angle` (radians, 0 to the right, positive down the
   screen); off, the way you face. You face the way you aim. */
void combat_player_aim(int on, float angle);
// The angle you aim at now (facing's own when not aiming).
float combat_player_aim_angle(void);
float combat_facing_angle(Facing f);
Facing combat_facing_of_angle(float angle);
// A blow the way you aim.
void combat_player_attack(void);
/* Held till charged and let go: the weapon's most damage, for twice the
   breath. 0 if it has to wait a moment (still recovering from the last). */
int  combat_player_heavy(void);
/* Positions are in tiles, exact (a tile's own is its whole number). */
// Whether a blow from (fx, fy) aimed at `angle` with weapon w reaches (x, y):
// the same reach a fight uses.
int  combat_reaches_aim(Weapon w, float fx, float fy, float angle, float x, float y);
// Out of a fight: the foe a blow from (x, y) at `angle` would land on, or -1.
int  combat_foe_in_reach(Weapon w, float x, float y, float angle);
// The first foe down the line from (x, y) at `angle`, within `range`, or -1.
int  combat_foe_in_line(int range, float x, float y, float angle);
// The nearest foe within `within` tiles of (x, y) and in sight, or -1.
int  combat_foe_near(float x, float y, float within);
// Out of a fight: fatigue back, up to the most you can have. Returns how much.
int  combat_gain_fatigue(int amount);
// Where that line meets a wall, within `range`: where a miss ends.
void combat_line_end(float x, float y, float angle, int range, float* ex, float* ey);

/* Psionics: the spell you have ready (psionics.h), on yourself, or down the
   line you aim at the first foe in it (at nobody, it still goes). You stand
   still while it comes. */
typedef enum {
    CAST_OK,
    CAST_UNKNOWN,      // you never learned it
    CAST_USED,         // busy: mid-blow, mid-cast, or too soon after one
    CAST_NO_PSI,
    CAST_UNHURT,       // a heal, with nothing to heal
    CAST_UNSKILLED     // its tier is past your skill (psionics.h)
} CastCheck;

CastCheck combat_can_cast(Ability a);
/* A spell begun: it comes together in your hands for CAST_SECONDS, walking
   or not, and goes the way you face when it is ready. _now: at once (a
   spell begun walking about, gone off as the fight starts). */
// Split screen: 1 if this player is in player `who`'s fight.
int  combat_same_fight(int who);
void combat_player_cast(Ability a);
void combat_player_cast_now(Ability a);
#define COMBAT_CAST_SECONDS 0.60f

/* Special attacks (technique.h): like a blow, the way you aim, paid in
   fatigue. */
typedef enum {
    TECH_OK,
    TECH_UNKNOWN,
    TECH_NOT_NOW,      // busy, or too soon after the last
    TECH_TIRED,        // not enough fatigue
    TECH_NO_GUN,       // it needs a gun in hand
    TECH_NO_TARGET     // nobody where you aim that it would reach
} TechCheck;

TechCheck combat_can_use(Technique t);
void combat_player_technique(Technique t);

/* Eating or drinking something you carry (food.h), with Items open: time
   stands still while the list is up. 0 if it would do nothing. */
void combat_player_choose(int open);
int  combat_food_helps(Food f);
/* Out of a fight: eats or drinks it there and then. Says what it did into
   `said`; returns 0 (saying nothing) if it wouldn't help or you have none. */
int  combat_eat_walking(Food f, char* said, int size);
void combat_player_eat(Food f);

int           combat_effect_count(void);
const Effect* combat_effect(int i);

// Is there a clear line between two tiles? Walls and furniture block it.
int combat_line_of_sight(int x0, int y0, int x1, int y1);

/* ---- online (online.c, docs/online-plan.md) ----

   A guest's game mirrors the host's fights (combat_set_mirror): it walks its
   own fighter, and asks the host for the rest. The host carries the asking
   out in the guest's session, with `serving` set. */
enum { COMBAT_ASK_ATTACK = 1, COMBAT_ASK_TECH, COMBAT_ASK_CAST, COMBAT_ASK_CAST_NOW, COMBAT_ASK_EAT,
       COMBAT_ASK_CHOOSE, COMBAT_ASK_START };
typedef struct {
    int   kind, arg, foe;     // arg: the Technique, Ability, Food, or open; foe: who to start on
    int   arg2;               // starting: what it opens with is arg (a kind), and this its arg
    float x, y, aim;          // where they stood, and aimed
    int   aiming, facing;
} CombatRequest;

void combat_set_mirror(int on);
int  combat_mirror(void);
int  combat_take_request(CombatRequest* out);
void combat_mirror_smooth(float dt);
size_t combat_fight_size(void);
int  combat_fight_get(int k, void* out);        // 0 if fight k isn't on
int  combat_fight_map(int k);
int  combat_fight_of(int who);                  // player who's fight, or -1
void combat_outcome_of(int who, int* result, int* credits);
void combat_mirror_take(int k, const void* blob, const int* session_of, int mine, int result, int credits);
void combat_mirror_drop(int k);
int  combat_blob_holds(const void* blob, int seat);
void combat_place_me(float x, float y, int facing);
void combat_serving(int on);
const Fighter* combat_fighter_of_foe_any(int foe);
void combat_get_pools(float* fatigue, float* psi);
void combat_set_pools(float fatigue, float psi);
void combat_ask_start(int foe, float x, float y, int facing, int then, int then_arg);

#endif // COMBAT_H
