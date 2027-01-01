#include "session.h"
#include "arms.h"
#include "heat.h"
#include "cockpit.h"
#include "ship.h"
#include "vfx.h"
#include "sprite.h"
#include "camera.h"
#include "ui.h"
#include "ore.h"
#include "projectile.h"
#include "anim.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265f

/* ======================================================================
   The weapons. One row per hardpoint module: what it fires, from where it
   draws its ammunition, and its numbers by size (index 0 unused).
   ====================================================================== */

#define AMMO_NONE   -2   // energy: fires for nothing
#define AMMO_ROUNDS -1   // the cannon's magazine

typedef struct {
    int   shot;            // ShotKind; -1 for the instant ones (railgun, arc)
    int   ammo;            // AMMO_*, or ORDNANCE_*
    int   rounds;          // magazine rounds a shot takes
    int   damage[4];
    int   gap_ms[4];
    float speed;           // px a frame as it leaves
    int   life;            // frames before it gives out; 0 for none
    float spread;          // radians either side of the nose
    float splash[4];
    int   pierce[4];
    int   stun_ms[4];
    float reach[4];
} Weapon;

/* Every ballistic shot you aim yourself leaves at the one speed,
   BALLISTIC_SPEED, so one lead fits them all; how long each lasts keeps the
   reach it had. What steers itself (seekers, torpedoes) can afford to be
   slower, and a bomb is dropped to wait; the energy weapons keep their own. */
#define BALLISTIC_SPEED 8.0f
static const Weapon WEAPONS[MODULE_COUNT] = {
    [MODULE_CANNON]     = { SHOT_ROUND,   AMMO_ROUNDS, 1, {0,30,55,90},   {0,150,165,180},  BALLISTIC_SPEED,   0, 0.0f },
    [MODULE_AUTOCANNON] = { SHOT_TRACER,  AMMO_ROUNDS, 1, {0,12,17,24},   {0,75,75,80},     BALLISTIC_SPEED, 116, 0.06f },
    [MODULE_FLAK]       = { SHOT_FLAK,    AMMO_ROUNDS, 1, {0,9,12,16},    {0,600,620,650},  BALLISTIC_SPEED,  62, 0.32f },
    [MODULE_RAILGUN]    = { -1,           AMMO_ROUNDS, 2, {0,90,130,180}, {0,1300,1350,1400}, 0, 0, 0 },
    [MODULE_PLASMA]     = { SHOT_PLASMA,  AMMO_ROUNDS, 1, {0,45,65,90},   {0,420,440,460},  5.2f, 225, 0.0f,
                            {0,22,28,34} },
    [MODULE_SPINNER]    = { SHOT_SPINNER, AMMO_ROUNDS, 1, {0,22,30,42},   {0,190,200,210},  BALLISTIC_SPEED, 157, 0.02f,
                            {0}, {0,1,2,3} },
    [MODULE_WAVE]       = { SHOT_WAVE,    AMMO_NONE,   0, {0,30,42,60},   {0,1000,1050,1100}, 3.8f, 180, 0.0f,
                            {0}, {0,-1,-1,-1}, {0}, {0,10,16,22} },
    [MODULE_ION]        = { SHOT_ION,     AMMO_NONE,   0, {0,8,12,16},    {0,800,800,850},  4.8f, 180, 0.0f,
                            {0}, {0}, {0,1500,2200,3000}, {0,4,6,8} },
    [MODULE_ARC]        = { -1,           AMMO_NONE,   0, {0,30,40,55},   {0,900,900,950},  0, 0, 0 },
    [MODULE_ROCKET_POD] = { SHOT_ROCKET,  ORDNANCE_ROCKET, 0, {0,55,75,100}, {0,300,300,320}, BALLISTIC_SPEED, 69, 0.03f,
                            {0,36,42,48} },
    [MODULE_SEEKER]     = { SHOT_SEEKER,  ORDNANCE_ROCKET, 0, {0,50,70,95},  {0,800,800,850}, 3.2f, 220, 0.0f,
                            {0,32,36,40} },
    [MODULE_TORPEDO]    = { SHOT_TORPEDO, ORDNANCE_TORPEDO, 0, {0,170,240,330}, {0,1800,1900,2000}, 1.4f, 300, 0.0f,
                            {0,70,80,90} },
    [MODULE_BOMB_RACK]  = { SHOT_BOMB,    ORDNANCE_BOMB, 0, {0,140,200,280}, {0,1200,1200,1250}, 1.0f, 260, 0.0f,
                            {0,90,100,110} },
};

#define RAIL_RANGE     720.0f
#define ARC_RANGE      320.0f
#define ARC_JUMP       170.0f
#define HOMING_REACH   650.0f
#define BOMB_FUSE      60.0f    // px from a hull that sets a bomb off
#define HIT_RADIUS     ENEMY_HIT_RADIUS

/* What each shot looks like: a sheet from the hull packs (nose-up, like every
   round), or a looping effect from the effects pack. */
#define KLAED_FX    "assets/Foozle_2DS0012_Void_EnemyFleet_1/Kla'ed/Projectiles/PNGs/Kla'ed - "
#define NAIRAN_FX   "assets/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Weapon Effects - Projectiles/PNGs/Nairan - "
#define NAUTOLAN_FX "assets/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Weapon Effects - Projectiles/PNGs/Nautolan - "

typedef struct {
    SpriteSheet sheet;     // path NULL: drawn from `vfx` instead
    int   vfx;             // Vfx, -1 for none
    float scale;
    int   trail;           // a rocket's exhaust behind it
    float trail_scale;
    float spin;            // radians a second it turns as it flies (drawn only)
} ShotLook;

static const ShotLook LOOKS[SHOT_KIND_COUNT] = {
    [SHOT_TRACER]  = { { NULL },                                    VFX_TRACER,      1.0f },
    [SHOT_FLAK]    = { { NAUTOLAN_FX "Bullet.png",          9, 12, 8, 55 }, -1, 1.6f },
    [SHOT_PLASMA]  = { { NULL },                                    VFX_PLASMA_BOLT, 1.0f },
    [SHOT_SPINNER] = { { NAUTOLAN_FX "Spinning Bullet.png", 8,  8, 8, 40 }, -1, 2.0f, 0, 0, 0 },
    [SHOT_WAVE]    = { { KLAED_FX "Wave.png",              64, 64, 6, 60 }, -1, 1.4f },
    [SHOT_ION]     = { { NAUTOLAN_FX "Wave.png",           64, 64, 6, 60 }, -1, 1.2f },
    [SHOT_ROCKET]  = { { NAIRAN_FX "Rocket.png",            9, 16, 4, 60 }, -1, 2.0f, 1, 0.32f },
    [SHOT_SEEKER]  = { { NAUTOLAN_FX "Rocket.png",         16, 32, 6, 60 }, -1, 1.6f, 1, 0.36f },
    [SHOT_TORPEDO] = { { NAIRAN_FX "Torpedo.png",           9, 24, 3, 70 }, -1, 2.4f, 1, 0.55f },
    [SHOT_BOMB]    = { { NAUTOLAN_FX "Bomb.png",           16, 16, 16, 50 }, -1, 2.0f },
};

/* ======================================================================
   The abilities, by size. Cooldowns run from the moment of use.
   ====================================================================== */

static const Uint32 COOLDOWN_MS[AUX_COUNT][4] = {
    [AUX_EMP]       = { 0, 18000, 16000, 14000 },
    [AUX_CLOAK]     = { 0, 22000, 20000, 18000 },
    [AUX_BLINK]     = { 0,  9000,  7500,  6000 },
    [AUX_DECOY]     = { 0, 20000, 18000, 16000 },
    [AUX_CHAFF]     = { 0, 16000, 15000, 14000 },
    [AUX_OVERDRIVE] = { 0, 24000, 22000, 20000 },
    [AUX_BARRIER]   = { 0, 20000, 18000, 16000 },
};
static const Uint32 LASTS_MS[AUX_COUNT][4] = {
    [AUX_EMP]       = { 0, 2500, 3200, 4000 },   // how long they stay stalled
    [AUX_CLOAK]     = { 0, 4000, 6000, 8000 },
    [AUX_DECOY]     = { 0, 5000, 7000, 9000 },
    [AUX_CHAFF]     = { 0, 4000, 5000, 6000 },
    [AUX_OVERDRIVE] = { 0, 4000, 5500, 7000 },
    [AUX_BARRIER]   = { 0, 1500, 2200, 3000 },
};
static const float EMP_RADIUS[4]    = { 0, 220, 300, 380 };
static const float BLINK_DIST[4]    = { 0, 260, 360, 460 };
static const float SENSOR_RANGE[4]  = { 0, 1400, 2000, 2800 };   // hostiles shown this far out
static const Uint32 PD_GAP_MS[4]    = { 0, 700, 500, 350 };
static const float PD_RANGE[4]      = { 0, 130, 170, 210 };
#define OVERDRIVE_RATE 0.6f      // gaps between shots shrink to this
#define CHAFF_SPREAD   0.55f

#define ABILITY_KEYS 4

/* ---------- state ---------- */

static Uint32 last_shot[HARDPOINT_MAX];
static Uint32 ready_at[AUX_SLOT_MAX];
static const Ship* armed_ship = NULL;
static Uint32 last_fire;
static Uint32 cloak_until, decoy_until, chaff_until, overdrive_until, barrier_until;
static float  decoy_x, decoy_y, decoy_z, decoy_angle;
static Uint32 pd_next, smoke_next;
static Uint32 turret_last[TURRET_MAX];   // each remote turret's last shot

static ArmsStrike strikes[32];
static int strike_count = 0;

void arms_reset(void) {
    memset(last_shot, 0, sizeof(last_shot));
    memset(ready_at, 0, sizeof(ready_at));
    last_fire = 0;
    cloak_until = decoy_until = chaff_until = overdrive_until = barrier_until = 0;
    strike_count = 0;
    armed_ship = ship_get();
}

static int active(Uint32 until) { return until && SDL_GetTicks() < until; }

Uint32 arms_last_fire(void) { return last_fire; }
void   arms_fired(void)      { last_fire = SDL_GetTicks(); cloak_until = 0; }
int    arms_cloaked(void)   { return active(cloak_until); }

static void strike(int target, int damage, Uint32 stun_ms, int energy) {
    if (strike_count >= (int)(sizeof(strikes) / sizeof(strikes[0]))) return;
    strikes[strike_count++] = (ArmsStrike){ target, damage, stun_ms, energy };
}

int arms_take_strike(ArmsStrike* out) {
    if (strike_count <= 0) return 0;
    *out = strikes[--strike_count];
    return 1;
}

static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rand() % 1000) / 999.0f; }

/* ---------- firing ---------- */

// The nearest live enemy ahead of `from` along `dir`, within `reach` and `cone`.
static int nearest_ahead(const Enemy enemies[], int ecount, Vec3 from, Vec3 dir,
                         float reach, float cone, const int* skip, int nskip) {
    int best = -1;
    float best_d = reach;
    float cos_cone = cosf(cone);
    for (int j = 0; j < ecount; j++) {
        if (!enemies[j].alive) continue;
        int skipped = 0;
        for (int k = 0; k < nskip; k++) if (skip[k] == j) skipped = 1;
        if (skipped) continue;
        Vec3 d = v3sub(v3(enemies[j].x, enemies[j].y, enemies[j].z), from);
        float dist = v3len(d);
        if (dist >= best_d) continue;
        if (cone < PI && dist > 0.01f && v3dot(d, dir) / dist < cos_cone) continue;
        best = j;
        best_d = dist;
    }
    return best;
}

// How far a point is down a line from `o` along unit `u`, and how far off it.
static void along_line(Vec3 o, Vec3 u, float x, float y, float z, float* t, float* off) {
    Vec3 l = v3sub(v3(x, y, z), o);
    *t = v3dot(l, u);
    *off = v3len(v3sub(l, v3scale(u, *t)));
}

static void fire_railgun(Vec3 m, Vec3 u, int size,
                         Enemy enemies[], int ecount, NpcMiner miners[], int ncount) {
    float angle = atan2f(u.y, u.x);
    // The streak, laid end to end out to its full reach.
    for (float along = 150.0f; along < RAIL_RANGE; along += 300.0f) {   // from clear of the canopy
        vfx_height(m.z + u.z * along, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_RAILGUN, m.x + u.x * along, m.y + u.y * along, angle, 0.95f, 0);
    }
    // Through everything in line.
    for (int j = 0; j < ecount; j++) {
        if (!enemies[j].alive) continue;
        float t, off;
        along_line(m, u, enemies[j].x, enemies[j].y, enemies[j].z, &t, &off);
        if (t < 0 || t > RAIL_RANGE || off > HIT_RADIUS + 4) continue;
        strike(j, WEAPONS[MODULE_RAILGUN].damage[size], 0, 0);
        vfx_height(enemies[j].z, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_SHOCKWAVE, enemies[j].x, enemies[j].y, 0.0f, 0.7f, 0);
    }
    for (int j = 0; j < ncount; j++) {
        if (!miners[j].alive) continue;
        float t, off;
        along_line(m, u, miners[j].x, miners[j].y, miners[j].z, &t, &off);
        if (t < 0 || t > RAIL_RANGE || off > HIT_RADIUS + 4) continue;
        strike(-(j + 1), WEAPONS[MODULE_RAILGUN].damage[size], 0, 0);
        vfx_height(miners[j].z, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_SHOCKWAVE, miners[j].x, miners[j].y, 0.0f, 0.7f, 0);
    }
}

// Lightning from a to b: the art reaches 340px at full size.
static void bolt(Vec3 a, Vec3 b) {
    Vec3 d = v3sub(b, a);
    float k = v3len(d) / 340.0f;
    if (k < 0.3f) k = 0.3f;
    vfx_height(a.z, 0.0f);
    vfx_spawn(VFX_SPACE, VFX_CHAIN_LIGHTNING, a.x, a.y, atan2f(d.y, d.x), k, 0);
}

static void fire_arc(Vec3 m, Vec3 u, int size, Enemy enemies[], int ecount) {
    int hit[4], n = 0, links = size + 1;
    Vec3 at = m;
    int first = nearest_ahead(enemies, ecount, m, u, ARC_RANGE, 0.5f, NULL, 0);
    if (first < 0) {   // nothing there: it crackles out into the dark
        bolt(m, v3add(m, v3scale(u, 150.0f)));
        return;
    }
    int j = first;
    while (j >= 0 && n < links && n < 4) {
        Vec3 e = v3(enemies[j].x, enemies[j].y, enemies[j].z);
        bolt(at, e);
        vfx_height(e.z, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_LIGHTNING_HIT, e.x, e.y, 0.0f, 0.6f, 0);
        strike(j, WEAPONS[MODULE_ARC].damage[size], 0, 1);
        hit[n++] = j;
        at = e;
        j = nearest_ahead(enemies, ecount, at, u, ARC_JUMP, PI, hit, n);
    }
    vfx_height(at.z, 0.0f);
    vfx_spawn(VFX_SPACE, VFX_LIGHTNING_BLAST, at.x, at.y, 0.0f, 0.45f, 0);
}

static int pay_for(const Weapon* w) {
    if (w->ammo == AMMO_NONE) return 1;
    if (w->ammo == AMMO_ROUNDS) {
        if (ship_ammo() < w->rounds) return 0;
        for (int i = 0; i < w->rounds; i++) ship_use_ammo();
        return 1;
    }
    return ship_use_ordnance(w->ammo);
}

static float rand01(void) { return (float)(rand() % 10000) / 10000.0f; }

// Plasma, ion and waves are energy; rounds, rockets and bombs ballistic.
static int shot_is_energy(int shot) {
    return shot == SHOT_PLASMA || shot == SHOT_ION || shot == SHOT_WAVE;
}

// How much one shot of an energy weapon heats the bar (0: a ballistic one).
static float shot_heat(int module) {
    switch (module) {
        case MODULE_PLASMA: return HEAT_PLASMA_SHOT;
        case MODULE_ION:    return HEAT_ION_SHOT;
        case MODULE_WAVE:   return HEAT_WAVE_SHOT;
        case MODULE_ARC:    return HEAT_ARC_SHOT;
        default:            return 0.0f;
    }
}

static void launch(const Weapon* w, int size, Vec3 m, Vec3 aim, const PlayerShip* player,
                   Projectile projectiles[], int pcount, Enemy enemies[], int ecount) {
    // Down `aim`: the nose for the hardpoints, anywhere for the turret.
    Vec3 fwd = aim, right = v3cross(player->up, aim);
    right = v3len(right) > 1e-3f ? v3norm(right) : player_right(player);
    float angle = atan2f(fwd.y, fwd.x);
    int pellets = w->shot == SHOT_FLAK ? 4 + size : 1;
    for (int k = 0; k < pellets; k++) {
        Vec3 dir;
        if (pellets > 1) {   // a fan across the hull's beam, a little ragged
            float o = w->spread * (2.0f * k / (pellets - 1) - 1.0f) * frand(0.8f, 1.0f);
            dir = v3add(v3scale(fwd, cosf(o)), v3scale(right, sinf(o)));
            dir = v3scatter(dir, w->spread * 0.2f, rand01(), rand01());
        } else {
            dir = w->spread > 0.0f ? v3scatter(fwd, w->spread, rand01(), rand01()) : fwd;
        }
        Projectile* p = spawn_projectile(projectiles, m.x, m.y, m.z, dir,
                                         player->vx, player->vy, player->vz, 0, 0);
        if (!p) return;
        (void)pcount;
        float speed = w->speed * (pellets > 1 ? frand(0.85f, 1.1f) : 1.0f);
        p->vx = player->vx + dir.x * speed;
        p->vy = player->vy + dir.y * speed;
        p->vz = player->vz + dir.z * speed;
        p->kind = w->shot;
        p->size = size;
        p->art = size;
        p->damage = w->damage[size];
        p->life = w->life;
        p->splash = w->splash[size];
        p->pierce = w->pierce[size];
        p->stun_ms = w->stun_ms[size];
        p->reach = w->reach[size];
        p->energy = shot_is_energy(w->shot);
        if (w->shot == SHOT_SEEKER || w->shot == SHOT_TORPEDO)
            p->target = nearest_ahead(enemies, ecount, m, dir, HOMING_REACH, 1.0f, NULL, 0);
    }
    // Smoke off the heavy launchers; the flak and the cannon kick it out too.
    vfx_height(m.z, 0.0f);
    if (w->shot == SHOT_TORPEDO || w->shot == SHOT_BOMB)
        vfx_spawn(VFX_SPACE, VFX_SOOT_BURST, m.x, m.y, angle + PI, 0.5f, 0);
    else if (w->shot == SHOT_FLAK)
        vfx_spawn(VFX_SPACE, VFX_GUN_SMOKE, m.x, m.y, angle, 0.6f, 0);
    else if (w->shot == SHOT_ION)
        vfx_spawn(VFX_SPACE, VFX_BALL_LIGHTNING, m.x, m.y, angle, 0.5f, 0);
    else
        vfx_height(0.0f, 0.0f);
}

/* ---------- abilities ---------- */

// The aux slot behind ability key k (0..3), or -1: abilities in slot order.
static int ability_slot(const Ship* ship, int key) {
    int seen = 0;
    for (int i = 0; i < ship->aux_slot_count; i++) {
        if (!aux_is_ability((AuxType)ship->aux[i].type)) continue;
        if (seen++ == key) return i;
    }
    return -1;
}

static Vec3 hull_middle(const PlayerShip* player) {
    return v3(player->x + player->width / 2.0f, player->y + player->height / 2.0f, player->z);
}

static void use_ability(int slot, PlayerShip* player, Projectile projectiles[], int pcount,
                        Enemy enemies[], int ecount) {
    const Ship* ship = ship_get();
    const Fitted* f = &ship->aux[slot];
    Uint32 now = SDL_GetTicks();
    if (!f->on || now < ready_at[slot]) return;
    int z = f->size & 3;
    Vec3 c = hull_middle(player);
    float cx = c.x, cy = c.y;
    Uint32 lasts = LASTS_MS[f->type][z];

    switch (f->type) {
        case AUX_EMP: {
            vfx_height(c.z, 0.0f);
            vfx_spawn(VFX_SPACE, VFX_EMP_PULSE, cx, cy, 0.0f, EMP_RADIUS[z] / 120.0f, 0);
            float r2 = EMP_RADIUS[z] * EMP_RADIUS[z];
            for (int j = 0; j < ecount; j++) {
                if (!enemies[j].alive) continue;
                if (dist2_3(enemies[j].x, enemies[j].y, enemies[j].z, c.x, c.y, c.z) > r2) continue;
                enemies[j].stun_until = now + lasts;
                vfx_height(enemies[j].z, 0.0f);
                vfx_spawn(VFX_SPACE, VFX_EMP_RING, enemies[j].x, enemies[j].y, 0.0f, 0.7f, 120);
            }
            for (int i = 0; i < pcount; i++) {   // and their rounds in the air die
                if (!projectiles[i].alive || projectiles[i].owner == 0) continue;
                if (dist2_3(projectiles[i].x, projectiles[i].y, projectiles[i].z, c.x, c.y, c.z) < r2)
                    projectiles[i].alive = 0;
            }
            break;
        }
        case AUX_CLOAK:
            cloak_until = now + lasts;
            vfx_height(c.z, 0.0f);
            vfx_spawn(VFX_SPACE, VFX_TELEPORT, cx, cy, 0.0f, 0.8f, 0);
            break;
        case AUX_BLINK: {
            float d = BLINK_DIST[z];
            Vec3 n = v3add(c, v3scale(player->fwd, d));   // straight down the nose
            vfx_height(c.z, 0.0f);
            vfx_spawn(VFX_SPACE, VFX_TELEPORT, cx, cy, 0.0f, 1.0f, 0);
            player->x += n.x - c.x;
            player->y += n.y - c.y;
            player->z += n.z - c.z;
            vfx_height(n.z, 0.0f);
            vfx_spawn(VFX_SPACE, VFX_TELEPORT, n.x, n.y, 0.0f, 1.0f, 60);
            vfx_height(n.z, 0.0f);
            vfx_spawn(VFX_SPACE, VFX_SHOCKWAVE, n.x, n.y, 0.0f, 0.9f, 120);
            break;
        }
        case AUX_DECOY:
            decoy_until = now + lasts;
            decoy_x = cx; decoy_y = cy; decoy_z = c.z; decoy_angle = player->angle;
            vfx_height(c.z, 0.0f);
            vfx_spawn(VFX_SPACE, VFX_TELEPORT, cx, cy, 0.0f, 0.8f, 0);
            break;
        case AUX_CHAFF:
            chaff_until = now + lasts;
            for (int k = 0; k < 3; k++) {   // a trail of it, back along the way you came
                Vec3 at = v3sub(c, v3scale(player->fwd, 30.0f * k));
                vfx_height(at.z, 0.0f);
                vfx_spawn(VFX_SPACE, VFX_SMOKE_SCREEN, at.x, at.y, 0.0f, 0.9f, (Uint32)k * 500);
            }
            break;
        case AUX_OVERDRIVE:
            overdrive_until = now + lasts;
            break;
        case AUX_BARRIER:
            barrier_until = now + lasts;
            break;
        default:
            return;
    }
    ready_at[slot] = now + COOLDOWN_MS[f->type][z];
}

void arms_fire(PlayerShip* player, const InputState* input, Projectile projectiles[], int pcount,
               Enemy enemies[], int ecount, NpcMiner miners[], int ncount, int abilities_blocked) {
    const Ship* ship = ship_get();
    if (ship != armed_ship) arms_reset();   // a different hull: nothing carries over
    if (!ship_is_owned() || player->destroyed) return;
    Uint32 now = SDL_GetTicks();
    Vec3 c = hull_middle(player);
    float rate = active(overdrive_until) ? OVERDRIVE_RATE : 1.0f;

    for (int i = 0; i < ship->hardpoint_count; i++) {
        const Fitted* f = &ship->hardpoint[i];
        if (!f->on || !input->hardpoint[i] || f->type >= MODULE_COUNT) continue;
        const Weapon* w = &WEAPONS[f->type];
        if (!w->damage[1]) continue;   // the lasers, which space_mode runs
        int size = f->size & 3;
        if (!size) size = 1;
        if (now - last_shot[i] < (Uint32)(w->gap_ms[size] * rate)) continue;
        float hot = shot_heat(f->type);
        if (hot > 0.0f && heat_locked()) continue;   // the energy weapons are venting
        if (!pay_for(w)) continue;
        heat_add(hot);
        last_shot[i] = now;
        last_fire = now;
        cloak_until = 0;   // firing gives you away

        Vec3 u = player->fwd;
        Vec3 m = v3add(c, v3scale(u, (float)player->width));   // the muzzle, out past the nose
        if (f->type == MODULE_RAILGUN) {
            fire_railgun(m, u, size, enemies, ecount, miners, ncount);
        } else if (f->type == MODULE_ARC) {
            fire_arc(m, u, size, enemies, ecount);
        } else {
            launch(w, size, m, u, player, projectiles, pcount, enemies, ecount);
        }
    }

    for (int k = 0; k < ABILITY_KEYS; k++) {
        if (!input->ability[k] || (k == 0 && abilities_blocked)) continue;
        int slot = ability_slot(ship, k);
        if (slot >= 0) use_ability(slot, player, projectiles, pcount, enemies, ecount);
    }
}

/* ---------- the remote turret ---------- */

static ArmsGunner gunner[TURRET_MAX];
static int gunner_here[TURRET_MAX];
void arms_set_gunner(int k, const ArmsGunner* g) {
    if (k < 0 || k >= TURRET_MAX) return;
    gunner_here[k] = g != NULL;
    if (g) gunner[k] = *g;
}

#define TURRET_AUTO_GAP_MS 1000      // on its own: a shot a second
#define TURRET_AUTO_RANGE  1600.0f
#define TURRET_BEAM_RANGE  650.0f
#define TURRET_BEAM_GAP_MS 220
static const int TURRET_BEAM_DAMAGE[4] = { 0, 7, 10, 14 };   // a pulse of the beam laser, by size

// How far a weapon's shot carries, for the turret picking a target in reach.
static float reach_of(int type) {
    const Weapon* w = &WEAPONS[type];
    float r = type == MODULE_RAILGUN ? RAIL_RANGE : type == MODULE_ARC ? ARC_RANGE
            : type == MODULE_BEAM_LASER ? TURRET_BEAM_RANGE
            : w->life > 0 ? w->speed * (float)w->life : TURRET_AUTO_RANGE;
    return r < TURRET_AUTO_RANGE ? r : TURRET_AUTO_RANGE;
}

// The beam laser on the turret: a pulse down the line, into the first hostile on it.
static void turret_beam(Vec3 m, Vec3 u, int size, Enemy enemies[], int ecount) {
    int best = -1;
    float best_t = TURRET_BEAM_RANGE;
    for (int j = 0; j < ecount; j++) {
        if (!enemies[j].alive) continue;
        float t, off;
        along_line(m, u, enemies[j].x, enemies[j].y, enemies[j].z, &t, &off);
        if (t < 0 || t > best_t || off > HIT_RADIUS + 4) continue;
        best = j;
        best_t = t;
    }
    vfx_height(m.z, 0.0f);
    vfx_spawn_for(VFX_SPACE, VFX_LASER_BEAM, m.x, m.y, atan2f(u.y, u.x), best_t / 232.0f, 140);
    if (best >= 0) {
        strike(best, TURRET_BEAM_DAMAGE[size & 3], 0, 1);
        vfx_height(enemies[best].z, 0.0f);
        vfx_spawn(VFX_SPACE, VFX_HIT_SPARK, enemies[best].x, enemies[best].y, 0.0f, 0.6f, 0);
    }
}

static void turret_k(int k, PlayerShip* player, Projectile projectiles[], int pcount,
                     Enemy enemies[], int ecount, NpcMiner miners[], int ncount);
void arms_turret(PlayerShip* player, Projectile projectiles[], int pcount,
                 Enemy enemies[], int ecount, NpcMiner miners[], int ncount) {
    for (int k = 0; k < TURRET_MAX; k++) turret_k(k, player, projectiles, pcount, enemies, ecount, miners, ncount);
}

static void turret_k(int k, PlayerShip* player, Projectile projectiles[], int pcount,
                     Enemy enemies[], int ecount, NpcMiner miners[], int ncount) {
    const Fitted* g = ship_turret_gun(k);
    if (!g || player->destroyed || g->type == MODULE_MINING_LASER) return;   // a laser there mines (collision.c)
    const Weapon* w = &WEAPONS[g->type];
    int size = g->size & 3;
    if (!size) size = 1;
    Uint32 now = SDL_GetTicks();
    Vec3 c = hull_middle(player);
    // Up on the spine; a second one further aft.
    Vec3 m = v3add(c, v3add(v3scale(player->up, player->height * 0.35f), v3scale(player->fwd, k ? -player->height * 0.3f : 0.0f)));
    Vec3 u;
    Uint32 gap;
    if (gunner_here[k] && gunner[k].manned) {
        if (!gunner[k].firing) return;
        u = v3norm(gunner[k].dir);
        float rate = active(overdrive_until) ? OVERDRIVE_RATE : 1.0f;
        gap = (Uint32)((g->type == MODULE_BEAM_LASER ? TURRET_BEAM_GAP_MS : w->gap_ms[size]) * rate);
    } else {
        // Nobody at it: the nearest hostile in reach, led a little.
        float reach = reach_of(g->type), best_d = reach;
        int best = -1;
        for (int j = 0; j < ecount; j++) {
            if (!enemies[j].alive) continue;
            float d = dist3(enemies[j].x, enemies[j].y, enemies[j].z, m.x, m.y, m.z);
            if (d < best_d) { best_d = d; best = j; }
        }
        if (best < 0) return;
        const Enemy* e = &enemies[best];
        Vec3 at = v3(e->x, e->y, e->z);
        int instant = g->type == MODULE_RAILGUN || g->type == MODULE_ARC || g->type == MODULE_BEAM_LASER;
        if (!instant && w->speed > 0.0f) {
            float t = best_d / w->speed;   // frames to get there (the shot carries your own speed too)
            at = v3add(at, v3scale(v3(e->vx - player->vx, e->vy - player->vy, e->vz - player->vz), t));
        }
        Vec3 d = v3sub(at, m);
        if (v3len(d) < 1e-3f) return;
        u = v3norm(d);
        gap = TURRET_AUTO_GAP_MS;
    }
    if (now - turret_last[k] < gap) return;
    float hot = g->type == MODULE_BEAM_LASER ? 0.0f : shot_heat(g->type);
    if (hot > 0.0f && heat_locked()) return;
    if (g->type != MODULE_BEAM_LASER && !pay_for(w)) return;
    heat_add(hot);
    turret_last[k] = now;
    last_fire = now;
    cloak_until = 0;   // firing gives you away
    if (g->type == MODULE_RAILGUN)         fire_railgun(m, u, size, enemies, ecount, miners, ncount);
    else if (g->type == MODULE_ARC)        fire_arc(m, u, size, enemies, ecount);
    else if (g->type == MODULE_BEAM_LASER) turret_beam(m, u, size, enemies, ecount);
    else                                   launch(w, size, m, u, player, projectiles, pcount, enemies, ecount);
}

/* ---------- shots in flight ---------- */

// Turns unit `d` toward unit `want` by at most `step` radians.
static Vec3 steer(Vec3 d, Vec3 want, float step) {
    float c = v3dot(d, want);
    if (c > cosf(step)) return want;
    Vec3 side = v3sub(want, v3scale(d, c));
    if (v3len(side) < 1e-4f) side = v3perp(d);   // dead astern: any way round
    side = v3norm(side);
    return v3norm(v3add(v3scale(d, cosf(step)), v3scale(side, sinf(step))));
}

void arms_update(PlayerShip* player, Projectile projectiles[], int pcount, Enemy enemies[], int ecount) {
    Uint32 now = SDL_GetTicks();
    for (int i = 0; i < pcount; i++) {
        Projectile* p = &projectiles[i];
        if (!p->alive || p->owner != 0 || p->kind == SHOT_ROUND) continue;
        Vec3 vel = v3(p->vx, p->vy, p->vz);
        float speed = v3len(vel);
        Vec3 dir = speed > 0.001f ? v3scale(vel, 1.0f / speed) : heading_dir(p->angle, 0.0f);
        Vec3 at = v3(p->x, p->y, p->z);

        switch (p->kind) {
            case SHOT_ROCKET:      // at the ballistic speed from the rail
                break;
            case SHOT_TORPEDO:   // works up to its speed, steering all the way
                if (speed < 3.6f) speed += 0.05f;
                /* fall through */
            case SHOT_SEEKER: {
                if (p->target < 0 || p->target >= ecount || !enemies[p->target].alive)
                    p->target = nearest_ahead(enemies, ecount, at, dir, HOMING_REACH, 1.2f, NULL, 0);
                if (p->target >= 0) {
                    const Enemy* e = &enemies[p->target];
                    Vec3 want = v3norm(v3sub(v3(e->x, e->y, e->z), at));
                    dir = steer(dir, want, p->kind == SHOT_SEEKER ? 0.07f : 0.025f);
                }
                break;
            }
            case SHOT_BOMB:        // coasts to a stop, and waits
                speed *= 0.985f;
                for (int j = 0; j < ecount; j++) {
                    if (!enemies[j].alive) continue;
                    if (dist2_3(enemies[j].x, enemies[j].y, enemies[j].z, p->x, p->y, p->z) <
                        BOMB_FUSE * BOMB_FUSE) p->detonate = 1;
                }
                break;
            default:
                break;
        }
        if (p->kind == SHOT_ROCKET || p->kind == SHOT_TORPEDO || p->kind == SHOT_SEEKER || p->kind == SHOT_BOMB) {
            p->vx = dir.x * speed;
            p->vy = dir.y * speed;
            p->vz = dir.z * speed;
            if (p->kind != SHOT_BOMB) p->angle = atan2f(dir.y, dir.x);
        }

        if (p->life > 0 && --p->life == 0) {
            if (p->splash > 0.0f) p->detonate = 1;   // goes off where it gives out
            else { arms_shot_burst(p, p->x, p->y); p->alive = 0; }
        }
    }

    Vec3 c = hull_middle(player);
    float cx = c.x, cy = c.y;

    /* Point defence: one round picked out of the air at a time. */
    int pd = ship_aux_level(AUX_POINT_DEFENSE);
    if (pd > 0 && !player->destroyed && now >= pd_next) {
        int best = -1;
        float best_d = PD_RANGE[pd];
        for (int i = 0; i < pcount; i++) {
            if (!projectiles[i].alive || projectiles[i].owner == 0) continue;
            float d = dist3(projectiles[i].x, projectiles[i].y, projectiles[i].z, c.x, c.y, c.z);
            if (d < best_d) { best = i; best_d = d; }
        }
        if (best >= 0) {
            Projectile* p = &projectiles[best];
            float a = atan2f(p->y - cy, p->x - cx);
            vfx_height(c.z, 0.0f);
            vfx_spawn_for(VFX_SPACE, VFX_LASER_BEAM, cx, cy, a, best_d / 232.0f, 140);
            vfx_height(p->z, 0.0f);
            vfx_spawn(VFX_SPACE, VFX_HIT_SPARK, p->x, p->y, a, 0.6f, 0);
            p->alive = 0;
            pd_next = now + PD_GAP_MS[pd];
        }
    }

    /* Smoke off a hull that has taken a beating: yours, and any hostile gone
       out of control. Each puff hangs where it was let out, so a moving ship
       leaves a trail of them; worse damage, thicker and more often. Your own
       is let out behind you, where it does not fill the canopy. */
    if (now >= smoke_next) {
        smoke_next = now + 110;
        if (!player->destroyed && ship_max_hull() > 0) {
            float h = (float)ship_hull() / ship_max_hull();
            int odds = h < 0.25f ? 1 : h < 0.5f ? 3 : 0;   // every tick, or one in three
            if (odds && rand() % odds == 0) {
                Vec3 at = v3sub(c, v3scale(player->fwd, 40.0f));
                vfx_height(at.z + frand(-8, 8), 0.0f);
                vfx_spawn(VFX_SPACE, VFX_DAMAGE_SMOKE, at.x + frand(-8, 8), at.y + frand(-8, 8), 0.0f,
                          h < 0.25f ? frand(0.4f, 0.55f) : frand(0.3f, 0.4f), 0);
            }
        }
        for (int j = 0; j < ecount; j++) {
            if (!enemies[j].alive || enemies[j].type != ENEMY_CRIPPLED || rand() % 2) continue;
            vfx_height(enemies[j].z + frand(-6, 6), 0.0f);
            vfx_spawn(VFX_SPACE, VFX_DAMAGE_SMOKE, enemies[j].x + frand(-6, 6), enemies[j].y + frand(-6, 6),
                      0.0f, frand(0.3f, 0.45f), 0);
        }
    }
}

void arms_shot_burst(const Projectile* p, float x, float y) {
    float a = p->angle;
    vfx_height(p->z, 0.0f);
    switch (p->kind) {
        case SHOT_TRACER:  vfx_spawn(VFX_SPACE, VFX_BULLET_HIT, x, y, a, 0.6f, 0); break;
        case SHOT_FLAK:    vfx_spawn(VFX_SPACE, VFX_SHRAPNEL, x, y, 0.0f, 0.22f, 0); break;
        case SHOT_PLASMA:  vfx_spawn(VFX_SPACE, VFX_PLASMA_HIT, x, y, a, 0.9f, 0); break;
        case SHOT_SPINNER: vfx_spawn(VFX_SPACE, VFX_METAL_CLANG, x, y, a, 0.6f, 0); break;
        case SHOT_WAVE:    vfx_spawn(VFX_SPACE, VFX_SHOCKWAVE, x, y, 0.0f, 0.6f, 0); break;
        case SHOT_ION:     vfx_spawn(VFX_SPACE, VFX_EMP_RING, x, y, 0.0f, 0.6f, 0); break;
        case SHOT_ROCKET:  vfx_spawn(VFX_SPACE, VFX_SHRAPNEL, x, y, 0.0f, 0.6f, 0); break;
        case SHOT_SEEKER:  vfx_spawn(VFX_SPACE, VFX_BARREL_BLAST, x, y, 0.0f, 0.5f, 0); break;
        case SHOT_TORPEDO:
            vfx_spawn(VFX_SPACE, VFX_IMPLOSION, x, y, 0.0f, 1.0f, 0);
            vfx_height(p->z, 0.0f);
            vfx_blast(VFX_SPACE, x, y, 0.0f, 0.0f, 0.8f);
            break;
        case SHOT_BOMB:    vfx_spawn(VFX_SPACE, VFX_CLUSTER_BOMB, x, y, 0.0f, 0.7f, 0); break;
        default:           vfx_spawn(VFX_SPACE, VFX_LASER_HIT, x, y, a, 1.0f, 0); break;
    }
}

/* ---------- what the hostiles see ---------- */

int arms_enemy_target(const PlayerShip* player, float* x, float* y, float* z) {
    if (active(cloak_until)) return 0;
    if (active(decoy_until)) { *x = decoy_x; *y = decoy_y; *z = decoy_z; return 1; }
    *x = player->x + player->width / 2.0f;
    *y = player->y + player->height / 2.0f;
    *z = player->z;
    return 1;
}

float arms_enemy_spread(void) { return active(chaff_until) ? CHAFF_SPREAD : 0.0f; }

int arms_absorb(int damage, float x, float y, float from_angle) {
    if (!active(barrier_until)) return damage;
    vfx_spawn(VFX_SPACE, VFX_SHIELD_HIT, x, y, from_angle, 1.0f, 0);
    return 0;
}

/* ---------- drawing ---------- */

static SDL_Texture* look_texture(SDL_Renderer* r, const ShotLook* look) {
    return look->sheet.path ? sprite_load(r, look->sheet.path) : NULL;
}

static void draw_shot_at(SDL_Renderer* r, int kind, float sx, float sy, float angle,
                         Uint32 age, float scale) {
    if (kind <= SHOT_ROUND || kind >= SHOT_KIND_COUNT) return;
    const ShotLook* look = &LOOKS[kind];
    SDL_Color white = { 255, 255, 255, 255 };
    if (look->trail) {   // the exhaust, its anchor at the tail
        float tail = look->sheet.frame_h * look->scale * scale * 0.5f;
        vfx_draw_at(r, VFX_ROCKET_EXHAUST, sx - cosf(angle) * tail, sy - sinf(angle) * tail,
                    angle, look->trail_scale * scale, age, white);
    }
    if (look->vfx >= 0) {
        vfx_draw_at(r, (Vfx)look->vfx, sx, sy, angle, look->scale * scale, age, white);
        return;
    }
    SDL_Texture* t = look_texture(r, look);
    if (!t) return;
    int frame = (int)(age / (Uint32)look->sheet.frame_ms) % look->sheet.frames;
    float a = angle + (kind == SHOT_SPINNER || kind == SHOT_BOMB ? age / 1000.0f * 6.0f : 0.0f);
    sprite_draw_frame(r, t, look->sheet.frame_w, look->sheet.frame_h, frame, sx, sy,
                      look->scale * scale, a, white);
}

int arms_draw_shot(SDL_Renderer* r, const Projectile* p, float sx, float sy, Uint32 now) {
    if (p->kind <= SHOT_ROUND || p->kind >= SHOT_KIND_COUNT) return 0;
    float scale = 1.0f + 0.15f * (p->size - 1);
    draw_shot_at(r, p->kind, sx, sy, p->angle, now - p->spawn_time, scale);
    return 1;
}

void arms_draw_world(SDL_Renderer* r, const PlayerShip* player, const Enemy enemies[], int ecount,
                     int boosting) {
    for (int j = 0; j < ecount; j++) arms_draw_enemy_fx(r, &enemies[j], j);
    arms_draw_decoy(r);
    arms_draw_player_fx(r, player, boosting);
}

// Stalled hostiles crackle; ones out of control throw sparks.
void arms_draw_enemy_fx(SDL_Renderer* r, const Enemy* e, int j) {
    if (!e->alive) return;
    Uint32 now = SDL_GetTicks();
    SDL_Color white = { 255, 255, 255, 255 };
    float ex = e->x - camera_x(), ey = e->y - camera_y();
    if (e->stun_until && now < e->stun_until)
        vfx_draw_at(r, VFX_STORM_FIELD, ex, ey, 0.0f, 0.35f, now + (Uint32)j * 97, white);
    if (e->type == ENEMY_CRIPPLED)
        vfx_draw_at(r, VFX_WIRE_SPARKS, ex, ey, 0.0f, 0.7f, now + (Uint32)j * 131, white);
}

int arms_decoy_at(float* x, float* y, float* z) {
    if (!active(decoy_until)) return 0;
    *x = decoy_x;
    *y = decoy_y;
    *z = decoy_z;
    return 1;
}

void arms_draw_decoy(SDL_Renderer* r) {
    Uint32 now = SDL_GetTicks();
    float ox = camera_x(), oy = camera_y();
    SDL_Color white = { 255, 255, 255, 255 };
    // The decoy: your own hull, flickering, wrapped in the hologram.
    if (active(decoy_until)) {
        const SpriteSheet* hull = ship_look_hull(ship_look_of(ship_get()));
        SDL_Texture* t = hull ? sprite_load(r, hull->path) : NULL;
        Uint8 alpha = (Uint8)(120 + rand() % 80);
        if (t) sprite_draw_frame(r, t, hull->frame_w, hull->frame_h, 0, decoy_x - ox, decoy_y - oy,
                                 PIXEL_SCALE, decoy_angle, (SDL_Color){ 140, 220, 255, alpha });
        vfx_draw_at(r, VFX_HOLOGRAM, decoy_x - ox, decoy_y - oy, 0.0f, 1.0f, now, white);
    }
}

// What is wrapped round your own hull: speed lines, cloak, overcharge, barrier.
void arms_draw_player_fx(SDL_Renderer* r, const PlayerShip* player, int boosting) {
    Uint32 now = SDL_GetTicks();
    float cx = player->x + player->width / 2.0f - camera_x(), cy = player->y + player->height / 2.0f - camera_y();
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    if (player->destroyed) return;

    if (boosting && player->vx * player->vx + player->vy * player->vy > 4.0f)
        vfx_draw_at(r, VFX_SPEED_LINES, cx, cy, atan2f(player->vy, player->vx), 1.2f, now,
                    (SDL_Color){ 255, 255, 255, 150 });
    if (active(cloak_until))
        vfx_draw_at(r, VFX_CLOAK, cx, cy, 0.0f, 1.0f, now, (SDL_Color){ 255, 255, 255, 200 });
    if (active(overdrive_until))
        vfx_draw_at(r, VFX_OVERCHARGE, cx, cy, 0.0f, 1.0f, now, white);
    if (active(barrier_until))
        vfx_draw_at(r, VFX_ENERGY_SHIELD, cx, cy, 0.0f, 1.0f, now, white);
}

/* The ability bar: one box a key, along the bottom of the screen. */
/* The fitted abilities, as keys on the dash's lip: two under each readout.
   A key's cap glows when it is ready; charging, a bar creeps along its foot. */
static TTF_Font* key_font(void) {
    static TTF_Font* f = NULL;
    static int tried = 0;
    if (!tried) { tried = 1; f = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", 15); }
    return f;
}

static void key_fill(SDL_Renderer* r, int x, int y, int w, int h, Uint8 R, Uint8 G, Uint8 B, Uint8 A) {
    SDL_SetRenderDrawColor(r, R, G, B, A);
    SDL_Rect q = { x, y, w, h };
    SDL_RenderFillRect(r, &q);
}

void arms_draw_bar(SDL_Renderer* r, TTF_Font* font) {
    (void)font;
    if (!ship_is_owned()) return;
    const Ship* ship = ship_get();
    int slots[ABILITY_KEYS];
    for (int k = 0; k < ABILITY_KEYS; k++) slots[k] = ability_slot(ship, k);

    static const char* const PAD[ABILITY_KEYS] = { "A", "B", "X", "Y" };
    static const char* const KEYS[ABILITY_KEYS] = { "1", "2", "3", "4" };
    // Under the readouts (cockpit.c: 320 wide at x 500, and mirrored).
    const int w = 152, h = 30, y = VIEW_HEIGHT - 40;
    const int xs[ABILITY_KEYS] = { 500, 500 + 168, VIEW_WIDTH - 500 - 320, VIEW_WIDTH - 500 - 152 };
    TTF_Font* f = key_font();
    Uint32 now = SDL_GetTicks();
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    for (int k = 0; k < ABILITY_KEYS; k++) {
        if (slots[k] < 0) continue;
        const Fitted* fd = &ship->aux[slots[k]];
        int z = fd->size & 3;
        Uint32 cd = COOLDOWN_MS[fd->type][z];
        float charge = (now >= ready_at[slots[k]] || !cd) ? 1.0f
                     : 1.0f - (float)(ready_at[slots[k]] - now) / (float)cd;
        int ready = charge >= 1.0f && fd->on;
        int x = xs[k];

        // The key: its well, its cap, lit or dark.
        key_fill(r, x - 3, y - 3, w + 6, h + 6, 8, 6, 8, 255);
        if (ready) key_fill(r, x, y, w, h, 24, 92, 100, 255);
        else       key_fill(r, x, y, w, h, 22, 28, 34, 255);
        key_fill(r, x, y, w, 3, ready ? 120 : 52, ready ? 230 : 64, ready ? 230 : 72, 255);   // its lit top edge
        key_fill(r, x, y + h - 4, (int)(w * charge), 4, ready ? 140 : 70, ready ? 240 : 110, ready ? 255 : 140, 255);
        if (!f) continue;

        // The key it answers to in a little cap of its own, then what it is.
        const char* key = input_controller_connected() ? PAD[k] : KEYS[k];
        key_fill(r, x + 4, y + 5, 20, h - 12, 6, 10, 12, 255);
        int tw = 0, th = 0;
        TTF_SizeText(f, key, &tw, &th);
        SDL_Color kc = ready ? (SDL_Color){ 200, 255, 250, 255 } : (SDL_Color){ 110, 130, 140, 255 };
        draw_text(r, f, key, x + 14 - tw / 2, y + (h - th) / 2 - 1, kc, 0);
        PartSpec part = { SLOT_AUX, fd->type, fd->size };
        char name[32];
        snprintf(name, sizeof(name), "%s", part_base_name(part));
        while (strlen(name) > 1 && ui_text_width(f, name) > w - 34) name[strlen(name) - 1] = 0;
        SDL_Color c = ready ? (SDL_Color){ 225, 250, 250, 255 } : (SDL_Color){ 120, 135, 150, 255 };
        draw_text(r, f, name, x + 30, y + (h - th) / 2 - 1, c, 0);
    }
}

/* ---------- the outfitter's preview ---------- */

int arms_draw_preview(SDL_Renderer* r, SDL_Rect box, int slot_class, int type, int size,
                      float cx, float cy, float nose, float fx, Uint32 now) {
    SDL_Color white = { 255, 255, 255, 255 };
    const float up = -PI / 2;
    float top = box.y + box.h * 0.10f;
    if (size < 1) size = 1;

    if (slot_class == SLOT_HARDPOINT && type < MODULE_COUNT) {
        const Weapon* w = &WEAPONS[type];
        if (type == MODULE_RAILGUN) {
            Uint32 cycle = (Uint32)w->gap_ms[size];
            vfx_draw_at(r, VFX_RAILGUN, cx, nose, up, (nose - top) / 300.0f, now % cycle, white);
            return 1;
        }
        if (type == MODULE_ARC) {
            Uint32 cycle = (Uint32)w->gap_ms[size];
            float k = (nose - top) / 340.0f;
            vfx_draw_at(r, VFX_CHAIN_LIGHTNING, cx, nose, up, k, now % cycle, white);
            if (now % cycle < 500) vfx_draw_at(r, VFX_LIGHTNING_HIT, cx, top, 0.0f, 0.6f * fx, now % cycle, white);
            return 1;
        }
        if (w->shot <= SHOT_ROUND) return 0;
        // A stream of them up out of the nose, each at its own age.
        Uint32 every = (Uint32)w->gap_ms[size];
        if (every < 120) every = 120;
        float speed = (w->shot == SHOT_BOMB ? 1.5f : w->speed) * 0.06f * fx;   // px a ms, on the preview
        int pellets = w->shot == SHOT_FLAK ? 4 + size : 1;
        for (int i = 0; i < 12; i++) {
            Uint32 age = now % every + (Uint32)i * every;
            float dist = age * speed;
            if (w->life && dist > w->life * w->speed * fx) continue;   // given out by now
            for (int k = 0; k < pellets; k++) {
                float a = up + (pellets > 1 ? w->spread * (2.0f * k / (pellets - 1) - 1.0f) : 0.0f);
                float y = nose + sinf(a) * dist, x = cx + cosf(a) * dist;
                if (y < box.y - 20) continue;
                draw_shot_at(r, w->shot, x, y, a, age, fx * 0.5f * (1.0f + 0.15f * (size - 1)));
            }
        }
        return 1;
    }

    if (slot_class == SLOT_AUX) {
        Uint32 t = now % 3000;
        switch (type) {
            case AUX_POINT_DEFENSE: {   // a round coming in, zapped
                float a = -2.2f + (now / 700 % 3) * 0.6f;
                float d = 90 * fx;
                vfx_draw_at(r, VFX_LASER_BEAM, cx, cy, a, d / 232.0f, now % 700, white);
                return 1;
            }
            case AUX_EMP:       vfx_draw_at(r, VFX_EMP_PULSE, cx, cy, 0, 0.6f * fx, t, white); return 1;
            case AUX_CLOAK:     vfx_draw_at(r, VFX_CLOAK, cx, cy, 0, 0.65f * fx, now, white); return 1;
            case AUX_BLINK:     vfx_draw_at(r, VFX_TELEPORT, cx, cy, 0, 0.7f * fx, now % 1500, white); return 1;
            case AUX_SCANNER:   vfx_draw_at(r, VFX_SCANNER, cx, cy, 0, 0.6f * fx, now, white); return 1;
            case AUX_DECOY:     vfx_draw_at(r, VFX_HOLOGRAM, cx + 55 * fx, cy, 0, 0.6f * fx, now, white); return 1;
            case AUX_CHAFF:     vfx_draw_at(r, VFX_SMOKE_SCREEN, cx, cy + 30 * fx, 0, 0.45f * fx, t, white); return 1;
            case AUX_OVERDRIVE: vfx_draw_at(r, VFX_OVERCHARGE, cx, cy, 0, 0.8f * fx, now, white); return 1;
            case AUX_BARRIER:   vfx_draw_at(r, VFX_ENERGY_SHIELD, cx, cy, 0, 0.6f * fx, now, white); return 1;
            default: return 0;
        }
    }
    return 0;
}

/* ---------- the sensor's contacts ---------- */

float arms_sensor_range(void) {
    int z = ship_aux_level(AUX_SCANNER);
    return z > 0 ? SENSOR_RANGE[z & 3] : 0.0f;
}

/* Every hostile in the sensor's reach, on the HUD: brackets and a hull bar on
   the ones in view, an arrow at the edge of the screen for the rest, bigger the
   closer they are. Pirates red, police blue, a prospector fighting back amber.
   Named pirates are left to their own markers. */
/* Every hostile in space, marked red the way a port is gold: a bracket on it
   in the view, or off it an arrow on the edge with its range. A Sensor adds
   each one's hull bar. */
#define DASH_TOP 790.0f   // where the cockpit's dashboard starts, down the view

void arms_draw_sensors(SDL_Renderer* r, TTF_Font* font, const PlayerShip* player,
                       const Enemy enemies[], int ecount) {
    if (player->destroyed) return;
    int z = ship_aux_level(AUX_SCANNER);
    float px = player->x + player->width / 2.0f, py = player->y + player->height / 2.0f, pz = player->z;
    const float edge = 60.0f, cx = VIEW_WIDTH / 2.0f, cy = VIEW_HEIGHT / 2.0f;
    const float floor_y = DASH_TOP - 30.0f;   // the dashboard covers what is below
    const SDL_Color c = { 255, 70, 60, 235 };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    for (int j = 0; j < ecount; j++) {
        const Enemy* e = &enemies[j];
        if (!e->alive || e->bounty_id) continue;   // a named pirate has its contract's marker
        float d = dist3(e->x, e->y, e->z, px, py, pz);
        float sx, sy;
        camera_world_to_screen(e->x, e->y, e->z, &sx, &sy);
        if (sx > edge && sx < VIEW_WIDTH - edge && sy > edge && sy < floor_y) {
            // In sight: just what it is, in red over it. The lock has its own box.
            const char* name = e->faction == FACTION_POLICE   ? "Port Authority"
                             : e->faction == FACTION_CIVILIAN ? "Prospector" : "Pirate";
            if (font) {
                int tw = 0, th = 0;
                TTF_SizeText(font, name, &tw, &th);
                draw_text(r, font, name, (int)sx - tw / 2 + 2, (int)sy - 34 - th + 2, (SDL_Color){ 0, 0, 0, 150 }, 0);
                draw_text(r, font, name, (int)sx - tw / 2, (int)sy - 34 - th, c, 0);
            }
            if (e->shield_seen && e->max_shield > 0) {   // its shield, once you have found it out
                float sf = (float)e->shield / e->max_shield;
                SDL_FRect bg = { sx - 20, sy - 25, 40, 3 }, fg = bg;
                fg.w *= sf < 0 ? 0 : sf;
                SDL_SetRenderDrawColor(r, 30, 30, 30, 200);
                SDL_RenderFillRectF(r, &bg);
                SDL_SetRenderDrawColor(r, 110, 190, 255, 230);
                SDL_RenderFillRectF(r, &fg);
            }
            if (z > 0 && d <= SENSOR_RANGE[z & 3]) {   // a Sensor reads its hull, under the name
                float frac = e->max_health > 0 ? (float)e->health / e->max_health : 0;
                SDL_FRect bg = { sx - 20, sy - 30, 40, 3 }, fg = bg;
                fg.w *= frac < 0 ? 0 : frac;
                SDL_SetRenderDrawColor(r, 30, 30, 30, 200);
                SDL_RenderFillRectF(r, &bg);
                SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 230);
                SDL_RenderFillRectF(r, &fg);
            }
            continue;
        }
        // Off screen: an arrow on the border pointing at it, its range beside.
        float a = atan2f(sy - cy, sx - cx);
        float ax = cx + cosf(a) * (cx - edge), ay = cy + sinf(a) * (cy - edge);
        if (ax < edge) ax = edge;
        if (ax > VIEW_WIDTH - edge) ax = VIEW_WIDTH - edge;
        if (ay < edge) ay = edge;
        if (ay > floor_y) ay = floor_y;
        const float size = 14.0f;
        SDL_Vertex v[3];
        float ang[3] = { 0.0f, 2.5f, -2.5f };
        for (int k = 0; k < 3; k++) {
            v[k].position.x = ax + cosf(a + ang[k]) * size;
            v[k].position.y = ay + sinf(a + ang[k]) * size;
            v[k].color = c;
            v[k].tex_coord.x = v[k].tex_coord.y = 0;
        }
        SDL_RenderGeometry(r, NULL, v, 3, NULL, 0);
        if (font) {
            char label[32];
            snprintf(label, sizeof(label), "%s", ui_distance(d));
            int tw = 0, th = 0;
            TTF_SizeText(font, label, &tw, &th);
            int lx = (int)ax - tw / 2, ly = ay > cy ? (int)ay - 20 - th : (int)ay + 18;
            if (lx < 8) lx = 8;
            if (lx > VIEW_WIDTH - 8 - tw) lx = VIEW_WIDTH - 8 - tw;
            draw_text(r, font, label, lx, ly, (SDL_Color){ 255, 140, 130, 230 }, 0);
        }
    }
}

int arms_lead_gun(float* speed, float* range) {
    const Ship* ship = ship_get();
    if (!ship_is_owned()) return 0;
    /* The gun the lead is worked out for: one on the triggers' bank first,
       then any; a round that flies straight, not a seeker, beam or rail. */
    int bank = input_trigger_bank();
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < ship->hardpoint_count; i++) {
            if (pass == 0 && i / 2 != bank) continue;
            const Fitted* f = &ship->hardpoint[i];
            if (!f->on || f->type >= MODULE_COUNT) continue;
            const Weapon* w = &WEAPONS[f->type];
            if (!w->damage[1] || w->speed <= 0.0f) continue;
            if (w->shot == SHOT_SEEKER || w->shot == SHOT_TORPEDO || w->shot == SHOT_BOMB) continue;
            *speed = w->speed;
            *range = w->life ? w->speed * (float)w->life : 2400.0f;
            return 1;
        }
    }
    return 0;
}

/* Split screen: one player's guns and modules: the hull they are on (each player's own: shared, two hulls would wipe each other's timers every frame and the guns would never wait), when each last fired, what is running (cloak, decoy, chaff...), their strikes on the way (session.h). */
SESSION_STATE(arms,
    SESSION_VAR(last_shot) SESSION_VAR(ready_at) SESSION_VAR(armed_ship) SESSION_VAR(last_fire) SESSION_VAR(cloak_until)
    SESSION_VAR(decoy_until) SESSION_VAR(chaff_until) SESSION_VAR(overdrive_until)
    SESSION_VAR(barrier_until) SESSION_VAR(decoy_x) SESSION_VAR(decoy_y) SESSION_VAR(decoy_z)
    SESSION_VAR(decoy_angle) SESSION_VAR(pd_next) SESSION_VAR(smoke_next) SESSION_VAR(turret_last) SESSION_VAR(strikes)
    SESSION_VAR(strike_count))
