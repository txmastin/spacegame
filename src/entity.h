#ifndef ENTITY_H
#define ENTITY_H

#include <SDL2/SDL.h>
#include "ore.h"
#include "pixel.h"


/****** Stars ******/
typedef struct {
    float x, y;
} Star;

typedef struct {
    float x, y;
    float speed;
    float length;
} StreakStar;

/****** Player Ship ******/
typedef struct {
    float x, y;
    float vx, vy;
    float ax, ay;
    int width, height;
    float thrust;
    float damping;
    float angle;
    float spin;             // angular velocity, rad/frame (Newtonian model only)
    int pirates_eliminated;
    int destroyed;          // set the moment the hull gives out
    int mining_manual;      // hardpoint laser trigger held this frame
    int mining_auto;        // auto-miner fitted and cutting on its own
    float mining_range;     // 0 when no mining laser is fitted
} PlayerShip;

/****** Asteroid ******/

#define ASTEROID_MAX_VERTICES 16

typedef struct {
    float x, y;
    float vx, vy;
    float radius;
    int hits_required;
    int hits_taken;
    int alive;
    int vertex_count;
    SDL_FPoint outline[ASTEROID_MAX_VERTICES];
    int being_mined;

    /* Which of its mineral's shapes it wears, and the slow tumble it wears it
       with. Rock does not sit still out here. */
    int   art;
    float angle;
    float spin;

    // Percentages summing to 100. The largest share colours the rock and sets
    // how hard it is to cut; the rest come out as trace veins when it breaks.
    int composition[ORE_COUNT];
    OreType dominant_ore;
} Asteroid;

/****** Ore Fragment ******/

// Debris thrown off a shattered asteroid. Carries the material the rock used to
// hand over directly, and must be flown into (or limpeted in) to be collected.
typedef struct {
    float x, y;
    float vx, vy;
    float radius;
    OreType ore;         // what this shard is made of, and what colours it
    int   amount;        // units of that ore
    int   alive;
    Uint32 spawn_time;   // used to expire debris that is never collected
} Fragment;

/****** Civilian Miner ******/

// Neutral NPC prospectors that work the safe space around the port. They drift
// between rocks with their lasers running. Purely ambient: they take no damage,
// collide with nothing, and never consume the ore they appear to be cutting.
typedef struct {
    float x, y;
    float vx, vy;
    float angle;
    SDL_Color color;      // random livery, so each is recognisable
    int art;              // which hull of the local line it flies
    int health;
    int max_health;
    int alive;
    int target;           // asteroid it is working, or -1
    Uint32 retarget_at;   // when it gets bored and picks another
} NpcMiner;

/****** Projectile ******/
typedef struct {
    float x, y;
    float vx, vy;
    float angle;
    int alive;
    int owner;
    int fleet;           // whose line fired it, and so what it looks like
    Uint32 spawn_time;   // so each shot runs its own animation, not the fleet's
} Projectile;


/****** Enemy ******/

// Radius used for shots and mining beams striking an enemy: 16 art pixels,
// about a light hull's body, at the shared pixel scale.
#define ENEMY_HIT_RADIUS (16.0f * PIXEL_SCALE)

/* Combat balance. The cannon is the weapon; the mining laser can finish a
   pirate but takes long enough that it is a last resort, not a flyby. */
#define ENEMY_BASIC_HEALTH    100
#define ENEMY_HEAVY_HEALTH    170   // the bigger hull soaks more
/* Shot down to this share of its hull, a ship loses control: it tumbles and
   sprays fire wherever its nose happens to point. A cannon hit is a fixed
   CANNON_DAMAGE, so this has to sit above one hit's worth (34 of 100) or a
   light hull would go straight from fine to destroyed. */
#define ENEMY_CRIPPLE_FRACTION 0.35f
#define CANNON_DAMAGE          34   // three shots, ~0.45s of sustained fire
#define MINING_BEAM_DAMAGE      5
#define MINING_BEAM_TICK_MS   200   // so ~4s of held beam on a basic pirate
#define ENEMY_SHOT_DAMAGE      14   // pirate rounds against your hull
#define NPC_MINER_HEALTH       70   // civilian hulls are not built for this

/* Ramming. Damage scales with how fast you were closing on the rock, above a
   threshold that lets you nudge and drift against one without harm. */
#define RAM_DAMAGE_THRESHOLD  2.0f  // closing speed, px/frame, below which it is a bump
#define RAM_DAMAGE_PER_SPEED  3.0f  // hull damage per px/frame above the threshold

typedef enum {
    ENEMY_BASIC,      // flying: closing in, weaving, dodging, aiming
    ENEMY_CRIPPLED    // out of control: tumbling and firing at random
} EnemyType;

// Who a hostile ship belongs to. They all fly the same AI; the faction decides
// what it looks like and what killing it costs you.
typedef enum {
    FACTION_PIRATE,      // out for you from the start
    FACTION_CIVILIAN,    // a prospector you shot at, now defending itself
    FACTION_POLICE       // sent from the port to collect on your bounty
} ShipFaction;

typedef struct {
    float x, y;
    float vx, vy;
    float angle;
    float speed;
    Uint32 last_shot_time;
    int alive;
    float jitter_angle;
    EnemyType type;
    int health;
    int max_health;
    ShipFaction faction;
    SDL_Color color;
    int art;             // which hull of its faction's line it flies
    float spin;          // radians a frame, once crippled
    unsigned bounty_id;  // a named pirate's contract (Mission.id); 0 for anyone else
} Enemy;

#endif

