#include "arms.h"
#include "ship.h"
#include "vfx.h"
#include "sprite.h"
#include "camera.h"
#include "ui.h"
#include "ore.h"
#include "projectile.h"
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

static const Weapon WEAPONS[MODULE_COUNT] = {
    [MODULE_CANNON]     = { SHOT_ROUND,   AMMO_ROUNDS, 1, {0,34,50,75},   {0,150,175,210},  3.0f,   0, 0.0f },
    [MODULE_AUTOCANNON] = { SHOT_TRACER,  AMMO_ROUNDS, 1, {0,12,17,24},   {0,75,75,80},     4.4f,  70, 0.06f },
    [MODULE_FLAK]       = { SHOT_FLAK,    AMMO_ROUNDS, 1, {0,9,12,16},    {0,600,620,650},  3.6f,  46, 0.32f },
    [MODULE_RAILGUN]    = { -1,           AMMO_ROUNDS, 2, {0,90,130,180}, {0,1300,1350,1400}, 0, 0, 0 },
    [MODULE_PLASMA]     = { SHOT_PLASMA,  AMMO_ROUNDS, 1, {0,45,65,90},   {0,420,440,460},  2.6f, 150, 0.0f,
                            {0,22,28,34} },
    [MODULE_SPINNER]    = { SHOT_SPINNER, AMMO_ROUNDS, 1, {0,22,30,42},   {0,190,200,210},  3.8f, 110, 0.02f,
                            {0}, {0,1,2,3} },
    [MODULE_WAVE]       = { SHOT_WAVE,    AMMO_NONE,   0, {0,30,42,60},   {0,1000,1050,1100}, 1.9f, 120, 0.0f,
                            {0}, {0,-1,-1,-1}, {0}, {0,10,16,22} },
    [MODULE_ION]        = { SHOT_ION,     AMMO_NONE,   0, {0,8,12,16},    {0,800,800,850},  2.4f, 120, 0.0f,
                            {0}, {0}, {0,1500,2200,3000}, {0,4,6,8} },
    [MODULE_ARC]        = { -1,           AMMO_NONE,   0, {0,30,40,55},   {0,900,900,950},  0, 0, 0 },
    [MODULE_ROCKET_POD] = { SHOT_ROCKET,  ORDNANCE_ROCKET, 0, {0,55,75,100}, {0,300,300,320}, 2.0f, 110, 0.03f,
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
#define HIT_RADIUS     (16.0f * PIXEL_SCALE)   // ENEMY_HIT_RADIUS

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
#define SENSOR_PING_MS 7000   // the sweep it shows now and then, to say it is running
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
static Uint32 ping_next;
static float  decoy_x, decoy_y, decoy_angle;
static Uint32 pd_next, smoke_next;

static ArmsStrike strikes[32];
static int strike_count = 0;

void arms_reset(void) {
    memset(last_shot, 0, sizeof(last_shot));
    memset(ready_at, 0, sizeof(ready_at));
    last_fire = 0;
    cloak_until = decoy_until = chaff_until = overdrive_until = barrier_until = 0;
    ping_next = 0;
    strike_count = 0;
    armed_ship = ship_get();
}

static int active(Uint32 until) { return until && SDL_GetTicks() < until; }

Uint32 arms_last_fire(void) { return last_fire; }
void   arms_fired(void)      { last_fire = SDL_GetTicks(); cloak_until = 0; }
int    arms_cloaked(void)   { return active(cloak_until); }

static void strike(int target, int damage, Uint32 stun_ms) {
    if (strike_count >= (int)(sizeof(strikes) / sizeof(strikes[0]))) return;
    strikes[strike_count++] = (ArmsStrike){ target, damage, stun_ms };
}

int arms_take_strike(ArmsStrike* out) {
    if (strike_count <= 0) return 0;
    *out = strikes[--strike_count];
    return 1;
}

static float wrap_angle(float a) {
    while (a > PI) a -= 2 * PI;
    while (a < -PI) a += 2 * PI;
    return a;
}

static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rand() % 1000) / 999.0f; }

/* ---------- firing ---------- */

// The nearest live enemy ahead of (x, y) along `angle`, within `reach` and `cone`.
static int nearest_ahead(const Enemy enemies[], int ecount, float x, float y, float angle,
                         float reach, float cone, const int* skip, int nskip) {
    int best = -1;
    float best_d = reach;
    for (int j = 0; j < ecount; j++) {
        if (!enemies[j].alive) continue;
        int skipped = 0;
        for (int k = 0; k < nskip; k++) if (skip[k] == j) skipped = 1;
        if (skipped) continue;
        float dx = enemies[j].x - x, dy = enemies[j].y - y;
        float d = sqrtf(dx * dx + dy * dy);
        if (d >= best_d) continue;
        if (cone < PI && fabsf(wrap_angle(atan2f(dy, dx) - angle)) > cone) continue;
        best = j;
        best_d = d;
    }
    return best;
}

static void fire_railgun(float mx, float my, float angle, int size,
                         Enemy enemies[], int ecount, NpcMiner miners[], int ncount) {
    float ux = cosf(angle), uy = sinf(angle);
    // The streak, laid end to end out to its full reach.
    for (float along = 0.0f; along < RAIL_RANGE; along += 300.0f)
        vfx_spawn(VFX_SPACE, VFX_RAILGUN, mx + ux * along, my + uy * along, angle, 0.95f, 0);
    // Through everything in line.
    for (int j = 0; j < ecount; j++) {
        if (!enemies[j].alive) continue;
        float lx = enemies[j].x - mx, ly = enemies[j].y - my;
        float t = lx * ux + ly * uy, off = fabsf(lx * -uy + ly * ux);
        if (t < 0 || t > RAIL_RANGE || off > HIT_RADIUS + 4) continue;
        strike(j, WEAPONS[MODULE_RAILGUN].damage[size], 0);
        vfx_spawn(VFX_SPACE, VFX_SHOCKWAVE, enemies[j].x, enemies[j].y, 0.0f, 0.7f, 0);
    }
    for (int j = 0; j < ncount; j++) {
        if (!miners[j].alive) continue;
        float lx = miners[j].x - mx, ly = miners[j].y - my;
        float t = lx * ux + ly * uy, off = fabsf(lx * -uy + ly * ux);
        if (t < 0 || t > RAIL_RANGE || off > HIT_RADIUS + 4) continue;
        strike(-(j + 1), WEAPONS[MODULE_RAILGUN].damage[size], 0);
        vfx_spawn(VFX_SPACE, VFX_SHOCKWAVE, miners[j].x, miners[j].y, 0.0f, 0.7f, 0);
    }
}

// Lightning from (x0, y0) to (x1, y1): the art reaches 340px at full size.
static void bolt(float x0, float y0, float x1, float y1) {
    float dx = x1 - x0, dy = y1 - y0, d = sqrtf(dx * dx + dy * dy);
    float k = d / 340.0f;
    if (k < 0.3f) k = 0.3f;
    vfx_spawn(VFX_SPACE, VFX_CHAIN_LIGHTNING, x0, y0, atan2f(dy, dx), k, 0);
}

static void fire_arc(float mx, float my, float angle, int size, Enemy enemies[], int ecount) {
    int hit[4], n = 0, links = size + 1;
    float x = mx, y = my;
    int first = nearest_ahead(enemies, ecount, mx, my, angle, ARC_RANGE, 0.5f, NULL, 0);
    if (first < 0) {   // nothing there: it crackles out into the dark
        bolt(mx, my, mx + cosf(angle) * 150.0f, my + sinf(angle) * 150.0f);
        return;
    }
    int j = first;
    while (j >= 0 && n < links && n < 4) {
        bolt(x, y, enemies[j].x, enemies[j].y);
        vfx_spawn(VFX_SPACE, VFX_LIGHTNING_HIT, enemies[j].x, enemies[j].y, 0.0f, 0.6f, 0);
        strike(j, WEAPONS[MODULE_ARC].damage[size], 0);
        hit[n++] = j;
        x = enemies[j].x; y = enemies[j].y;
        j = nearest_ahead(enemies, ecount, x, y, 0.0f, ARC_JUMP, PI, hit, n);
    }
    vfx_spawn(VFX_SPACE, VFX_LIGHTNING_BLAST, x, y, 0.0f, 0.45f, 0);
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

static void launch(const Weapon* w, int size, float mx, float my, float angle,
                   const PlayerShip* player, Projectile projectiles[], int pcount,
                   Enemy enemies[], int ecount) {
    int pellets = w->shot == SHOT_FLAK ? 4 + size : 1;
    for (int k = 0; k < pellets; k++) {
        float a = angle + (pellets > 1 ? w->spread * (2.0f * k / (pellets - 1) - 1.0f) * frand(0.8f, 1.0f)
                                       : frand(-w->spread, w->spread));
        Projectile* p = spawn_projectile(projectiles, mx, my, a, player->vx, player->vy, 0, 0);
        if (!p) return;
        (void)pcount;
        float speed = w->speed * (pellets > 1 ? frand(0.85f, 1.1f) : 1.0f);
        p->vx = player->vx + cosf(a) * speed;
        p->vy = player->vy + sinf(a) * speed;
        p->kind = w->shot;
        p->size = size;
        p->art = size;
        p->damage = w->damage[size];
        p->life = w->life;
        p->splash = w->splash[size];
        p->pierce = w->pierce[size];
        p->stun_ms = w->stun_ms[size];
        p->reach = w->reach[size];
        if (w->shot == SHOT_SEEKER || w->shot == SHOT_TORPEDO)
            p->target = nearest_ahead(enemies, ecount, mx, my, a, HOMING_REACH, 1.0f, NULL, 0);
    }
    // Smoke off the heavy launchers; the flak and the cannon kick it out too.
    if (w->shot == SHOT_TORPEDO || w->shot == SHOT_BOMB)
        vfx_spawn(VFX_SPACE, VFX_SOOT_BURST, mx, my, angle + PI, 0.5f, 0);
    else if (w->shot == SHOT_FLAK)
        vfx_spawn(VFX_SPACE, VFX_GUN_SMOKE, mx, my, angle, 0.6f, 0);
    else if (w->shot == SHOT_ION)
        vfx_spawn(VFX_SPACE, VFX_BALL_LIGHTNING, mx, my, angle, 0.5f, 0);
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

static void use_ability(int slot, PlayerShip* player, Projectile projectiles[], int pcount,
                        Enemy enemies[], int ecount) {
    const Ship* ship = ship_get();
    const Fitted* f = &ship->aux[slot];
    Uint32 now = SDL_GetTicks();
    if (!f->on || now < ready_at[slot]) return;
    int z = f->size & 3;
    float cx = player->x + player->width / 2.0f, cy = player->y + player->height / 2.0f;
    Uint32 lasts = LASTS_MS[f->type][z];

    switch (f->type) {
        case AUX_EMP: {
            vfx_spawn(VFX_SPACE, VFX_EMP_PULSE, cx, cy, 0.0f, EMP_RADIUS[z] / 120.0f, 0);
            float r2 = EMP_RADIUS[z] * EMP_RADIUS[z];
            for (int j = 0; j < ecount; j++) {
                if (!enemies[j].alive) continue;
                float dx = enemies[j].x - cx, dy = enemies[j].y - cy;
                if (dx * dx + dy * dy > r2) continue;
                enemies[j].stun_until = now + lasts;
                vfx_spawn(VFX_SPACE, VFX_EMP_RING, enemies[j].x, enemies[j].y, 0.0f, 0.7f, 120);
            }
            for (int i = 0; i < pcount; i++) {   // and their rounds in the air die
                if (!projectiles[i].alive || projectiles[i].owner == 0) continue;
                float dx = projectiles[i].x - cx, dy = projectiles[i].y - cy;
                if (dx * dx + dy * dy < r2) projectiles[i].alive = 0;
            }
            break;
        }
        case AUX_CLOAK:
            cloak_until = now + lasts;
            vfx_spawn(VFX_SPACE, VFX_TELEPORT, cx, cy, 0.0f, 0.8f, 0);
            break;
        case AUX_BLINK: {
            float d = BLINK_DIST[z];
            vfx_spawn(VFX_SPACE, VFX_TELEPORT, cx, cy, 0.0f, 1.0f, 0);
            player->x += cosf(player->angle) * d;
            player->y += sinf(player->angle) * d;
            float nx = cx + cosf(player->angle) * d, ny = cy + sinf(player->angle) * d;
            vfx_spawn(VFX_SPACE, VFX_TELEPORT, nx, ny, 0.0f, 1.0f, 60);
            vfx_spawn(VFX_SPACE, VFX_SHOCKWAVE, nx, ny, 0.0f, 0.9f, 120);
            break;
        }
        case AUX_DECOY:
            decoy_until = now + lasts;
            decoy_x = cx; decoy_y = cy; decoy_angle = player->angle;
            vfx_spawn(VFX_SPACE, VFX_TELEPORT, cx, cy, 0.0f, 0.8f, 0);
            break;
        case AUX_CHAFF:
            chaff_until = now + lasts;
            for (int k = 0; k < 3; k++)
                vfx_spawn(VFX_SPACE, VFX_SMOKE_SCREEN, cx - cosf(player->angle) * 30 * k,
                          cy - sinf(player->angle) * 30 * k, 0.0f, 0.9f, (Uint32)k * 500);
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
    float cx = player->x + player->width / 2.0f, cy = player->y + player->height / 2.0f;
    float rate = active(overdrive_until) ? OVERDRIVE_RATE : 1.0f;

    for (int i = 0; i < ship->hardpoint_count; i++) {
        const Fitted* f = &ship->hardpoint[i];
        if (!f->on || !input->hardpoint[i] || f->type >= MODULE_COUNT) continue;
        const Weapon* w = &WEAPONS[f->type];
        if (!w->damage[1]) continue;   // the lasers, which space_mode runs
        int size = f->size & 3;
        if (!size) size = 1;
        if (now - last_shot[i] < (Uint32)(w->gap_ms[size] * rate)) continue;
        if (!pay_for(w)) continue;
        last_shot[i] = now;
        last_fire = now;
        cloak_until = 0;   // firing gives you away

        float a = player->angle;
        float mx = cx + cosf(a) * player->width, my = cy + sinf(a) * player->width;
        if (f->type == MODULE_RAILGUN) {
            fire_railgun(mx, my, a, size, enemies, ecount, miners, ncount);
            vfx_spawn(VFX_SPACE, VFX_MUZZLE, mx, my, a, 1.0f, 0);
        } else if (f->type == MODULE_ARC) {
            fire_arc(mx, my, a, size, enemies, ecount);
        } else {
            launch(w, size, mx, my, a, player, projectiles, pcount, enemies, ecount);
        }
    }

    for (int k = 0; k < ABILITY_KEYS; k++) {
        if (!input->ability[k] || (k == 0 && abilities_blocked)) continue;
        int slot = ability_slot(ship, k);
        if (slot >= 0) use_ability(slot, player, projectiles, pcount, enemies, ecount);
    }
}

/* ---------- shots in flight ---------- */

void arms_update(PlayerShip* player, Projectile projectiles[], int pcount, Enemy enemies[], int ecount) {
    Uint32 now = SDL_GetTicks();
    for (int i = 0; i < pcount; i++) {
        Projectile* p = &projectiles[i];
        if (!p->alive || p->owner != 0 || p->kind == SHOT_ROUND) continue;
        float speed = sqrtf(p->vx * p->vx + p->vy * p->vy);

        switch (p->kind) {
            case SHOT_ROCKET:      // burns harder as it goes
                if (speed < 5.5f) speed += 0.12f;
                break;
            case SHOT_TORPEDO:
                if (speed < 3.6f) speed += 0.05f;
                /* fall through */
            case SHOT_SEEKER: {
                if (p->target < 0 || p->target >= ecount || !enemies[p->target].alive)
                    p->target = nearest_ahead(enemies, ecount, p->x, p->y, p->angle, HOMING_REACH, 1.2f, NULL, 0);
                if (p->target >= 0) {
                    float want = atan2f(enemies[p->target].y - p->y, enemies[p->target].x - p->x);
                    float turn = p->kind == SHOT_SEEKER ? 0.07f : 0.025f;
                    float d = wrap_angle(want - p->angle);
                    p->angle += d > turn ? turn : d < -turn ? -turn : d;
                }
                break;
            }
            case SHOT_BOMB:        // coasts to a stop, and waits
                speed *= 0.985f;
                for (int j = 0; j < ecount; j++) {
                    if (!enemies[j].alive) continue;
                    float dx = enemies[j].x - p->x, dy = enemies[j].y - p->y;
                    if (dx * dx + dy * dy < BOMB_FUSE * BOMB_FUSE) p->detonate = 1;
                }
                break;
            default:
                break;
        }
        if (p->kind == SHOT_ROCKET || p->kind == SHOT_TORPEDO || p->kind == SHOT_SEEKER || p->kind == SHOT_BOMB) {
            if (p->kind != SHOT_BOMB) {
                p->vx = cosf(p->angle) * speed;
                p->vy = sinf(p->angle) * speed;
            } else {
                float s = sqrtf(p->vx * p->vx + p->vy * p->vy);
                if (s > 0.001f) { p->vx *= speed / s; p->vy *= speed / s; }
            }
        }

        if (p->life > 0 && --p->life == 0) {
            if (p->splash > 0.0f) p->detonate = 1;   // goes off where it gives out
            else { arms_shot_burst(p, p->x, p->y); p->alive = 0; }
        }
    }

    /* The sensor's sweep, faint, every few seconds while it runs. */
    if (ship_aux_level(AUX_SCANNER) > 0 && !player->destroyed && now >= ping_next) {
        ping_next = now + SENSOR_PING_MS;
        vfx_spawn_tinted(VFX_SPACE, VFX_SCANNER, player->x + player->width / 2.0f,
                         player->y + player->height / 2.0f, 0.0f, 1.3f, 0, (SDL_Color){ 255, 255, 255, 90 });
    }

    /* Point defence: one round picked out of the air at a time. */
    int pd = ship_aux_level(AUX_POINT_DEFENSE);
    float cx = player->x + player->width / 2.0f, cy = player->y + player->height / 2.0f;
    if (pd > 0 && !player->destroyed && now >= pd_next) {
        int best = -1;
        float best_d = PD_RANGE[pd];
        for (int i = 0; i < pcount; i++) {
            if (!projectiles[i].alive || projectiles[i].owner == 0) continue;
            float dx = projectiles[i].x - cx, dy = projectiles[i].y - cy, d = sqrtf(dx * dx + dy * dy);
            if (d < best_d) { best = i; best_d = d; }
        }
        if (best >= 0) {
            Projectile* p = &projectiles[best];
            float a = atan2f(p->y - cy, p->x - cx);
            vfx_spawn_for(VFX_SPACE, VFX_LASER_BEAM, cx, cy, a, best_d / 232.0f, 140);
            vfx_spawn(VFX_SPACE, VFX_HIT_SPARK, p->x, p->y, a, 0.6f, 0);
            p->alive = 0;
            pd_next = now + PD_GAP_MS[pd];
        }
    }

    /* Smoke off a hull that has taken a beating: yours, and any hostile gone
       out of control. Each puff hangs where it was let out, so a moving ship
       leaves a trail of them; worse damage, thicker and more often. */
    if (now >= smoke_next) {
        smoke_next = now + 110;
        if (!player->destroyed && ship_max_hull() > 0) {
            float h = (float)ship_hull() / ship_max_hull();
            int odds = h < 0.25f ? 1 : h < 0.5f ? 3 : 0;   // every tick, or one in three
            if (odds && rand() % odds == 0)
                vfx_spawn(VFX_SPACE, VFX_DAMAGE_SMOKE, cx + frand(-8, 8), cy + frand(-8, 8), 0.0f,
                          h < 0.25f ? frand(0.4f, 0.55f) : frand(0.3f, 0.4f), 0);
        }
        for (int j = 0; j < ecount; j++) {
            if (!enemies[j].alive || enemies[j].type != ENEMY_CRIPPLED || rand() % 2) continue;
            vfx_spawn(VFX_SPACE, VFX_DAMAGE_SMOKE, enemies[j].x + frand(-6, 6), enemies[j].y + frand(-6, 6),
                      0.0f, frand(0.3f, 0.45f), 0);
        }
    }
}

void arms_shot_burst(const Projectile* p, float x, float y) {
    float a = p->angle;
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
            vfx_blast(VFX_SPACE, x, y, 0.0f, 0.0f, 0.8f);
            break;
        case SHOT_BOMB:    vfx_spawn(VFX_SPACE, VFX_CLUSTER_BOMB, x, y, 0.0f, 0.7f, 0); break;
        default:           vfx_spawn(VFX_SPACE, VFX_LASER_HIT, x, y, a, 1.0f, 0); break;
    }
}

/* ---------- what the hostiles see ---------- */

int arms_enemy_target(const PlayerShip* player, float* x, float* y) {
    if (active(cloak_until)) return 0;
    if (active(decoy_until)) { *x = decoy_x; *y = decoy_y; return 1; }
    *x = player->x + player->width / 2.0f;
    *y = player->y + player->height / 2.0f;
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

static void bracket(SDL_Renderer* r, float x, float y, float half, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    float l = half * 0.45f;
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sy = -1; sy <= 1; sy += 2) {
            float cx = x + sx * half, cy = y + sy * half;
            SDL_RenderDrawLineF(r, cx, cy, cx - sx * l, cy);
            SDL_RenderDrawLineF(r, cx, cy, cx, cy - sy * l);
        }
}

void arms_draw_world(SDL_Renderer* r, const PlayerShip* player, const Enemy enemies[], int ecount,
                     int boosting) {
    Uint32 now = SDL_GetTicks();
    float ox = camera_x(), oy = camera_y();
    float cx = player->x + player->width / 2.0f - ox, cy = player->y + player->height / 2.0f - oy;
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    // Stalled hostiles crackle; ones out of control throw sparks.
    for (int j = 0; j < ecount; j++) {
        if (!enemies[j].alive) continue;
        float ex = enemies[j].x - ox, ey = enemies[j].y - oy;
        if (enemies[j].stun_until && now < enemies[j].stun_until)
            vfx_draw_at(r, VFX_STORM_FIELD, ex, ey, 0.0f, 0.35f, now + (Uint32)j * 97, white);
        if (enemies[j].type == ENEMY_CRIPPLED)
            vfx_draw_at(r, VFX_WIRE_SPARKS, ex, ey, 0.0f, 0.7f, now + (Uint32)j * 131, white);
    }

    // The decoy: your own hull, flickering, wrapped in the hologram.
    if (active(decoy_until)) {
        const SpriteSheet* hull = ship_look_hull(ship_look_of(ship_get()));
        SDL_Texture* t = hull ? sprite_load(r, hull->path) : NULL;
        Uint8 alpha = (Uint8)(120 + rand() % 80);
        if (t) sprite_draw_frame(r, t, hull->frame_w, hull->frame_h, 0, decoy_x - ox, decoy_y - oy,
                                 PIXEL_SCALE, decoy_angle, (SDL_Color){ 140, 220, 255, alpha });
        vfx_draw_at(r, VFX_HOLOGRAM, decoy_x - ox, decoy_y - oy, 0.0f, 1.0f, now, white);
    }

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
void arms_draw_bar(SDL_Renderer* r, TTF_Font* font) {
    if (!ship_is_owned()) return;
    const Ship* ship = ship_get();
    int n = 0, slots[ABILITY_KEYS];
    for (int k = 0; k < ABILITY_KEYS; k++) if ((slots[k] = ability_slot(ship, k)) >= 0) n = k + 1;
    if (!n) return;

    static const char* const PAD[ABILITY_KEYS] = { "A", "B", "X", "Y" };
    static const char* const KEYS[ABILITY_KEYS] = { "1", "2", "3", "4" };
    const int w = 230, h = 44, gap = 10;
    int x = VIEW_WIDTH / 2 - (n * w + (n - 1) * gap) / 2, y = VIEW_HEIGHT - h - 18;
    Uint32 now = SDL_GetTicks();
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    for (int k = 0; k < n; k++, x += w + gap) {
        if (slots[k] < 0) continue;
        const Fitted* f = &ship->aux[slots[k]];
        int z = f->size & 3;
        Uint32 cd = COOLDOWN_MS[f->type][z];
        float charge = (now >= ready_at[slots[k]] || !cd) ? 1.0f
                     : 1.0f - (float)(ready_at[slots[k]] - now) / (float)cd;
        int ready = charge >= 1.0f && f->on;

        SDL_Rect box = { x, y, w, h };
        SDL_SetRenderDrawColor(r, 10, 14, 22, 200);
        SDL_RenderFillRect(r, &box);
        SDL_Rect fill = { x, y + h - 5, (int)(w * charge), 5 };
        SDL_SetRenderDrawColor(r, ready ? 120 : 80, ready ? 220 : 120, ready ? 255 : 160, 230);
        SDL_RenderFillRect(r, &fill);
        SDL_SetRenderDrawColor(r, ready ? 150 : 70, ready ? 210 : 90, ready ? 240 : 110, 255);
        SDL_RenderDrawRect(r, &box);

        char label[48];
        PartSpec part = { SLOT_AUX, f->type, f->size };
        snprintf(label, sizeof(label), "[%s] %s", input_controller_connected() ? PAD[k] : KEYS[k],
                 part_base_name(part));
        SDL_Color c = ready ? (SDL_Color){ 235, 245, 255, 255 } : (SDL_Color){ 140, 150, 165, 255 };
        draw_text(r, font, label, x + 10, y + 6, c, 0);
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

/* Every hostile in the sensor's reach, on the HUD: brackets and a hull bar on
   the ones in view, an arrow at the edge of the screen for the rest, bigger the
   closer they are. Pirates red, police blue, a prospector fighting back amber.
   Named pirates are left to their own markers. */
void arms_draw_sensors(SDL_Renderer* r, TTF_Font* font, const PlayerShip* player,
                       const Enemy enemies[], int ecount) {
    int z = ship_aux_level(AUX_SCANNER);
    if (z <= 0 || player->destroyed) return;
    float reach = SENSOR_RANGE[z & 3];
    float px = player->x + player->width / 2.0f, py = player->y + player->height / 2.0f;
    const float edge = 46.0f, cx = VIEW_WIDTH / 2.0f, cy = VIEW_HEIGHT / 2.0f;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    int shown = 0;
    float nearest = reach + 1.0f, near_x = 0, near_y = 0;

    for (int j = 0; j < ecount; j++) {
        const Enemy* e = &enemies[j];
        if (!e->alive || e->bounty_id) continue;
        float dx = e->x - px, dy = e->y - py, d = sqrtf(dx * dx + dy * dy);
        if (d > reach) continue;
        SDL_Color c = e->faction == FACTION_POLICE   ? (SDL_Color){ 110, 160, 255, 230 }
                    : e->faction == FACTION_CIVILIAN ? (SDL_Color){ 240, 180, 70, 230 }
                    :                                  (SDL_Color){ 255, 85, 75, 230 };
        float sx, sy;
        camera_world_to_screen(player->angle, e->x, e->y, &sx, &sy);
        if (sx > edge && sx < VIEW_WIDTH - edge && sy > edge && sy < VIEW_HEIGHT - edge) {
            bracket(r, sx, sy, 24, c);
            float frac = e->max_health > 0 ? (float)e->health / e->max_health : 0;
            SDL_FRect bg = { sx - 20, sy + 28, 40, 3 }, fg = bg;
            fg.w *= frac < 0 ? 0 : frac;
            SDL_SetRenderDrawColor(r, 30, 30, 30, 200);
            SDL_RenderFillRectF(r, &bg);
            SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 230);
            SDL_RenderFillRectF(r, &fg);
            continue;
        }
        // Off screen: a filled arrow on the border, pointing at it.
        float a = atan2f(sy - cy, sx - cx);
        float ax = cx + cosf(a) * (cx - edge), ay = cy + sinf(a) * (cy - edge);
        if (ax < edge) ax = edge;
        if (ax > VIEW_WIDTH - edge) ax = VIEW_WIDTH - edge;
        if (ay < edge) ay = edge;
        if (ay > VIEW_HEIGHT - edge) ay = VIEW_HEIGHT - edge;
        float size = 7.0f + 7.0f * (1.0f - d / reach);
        SDL_Vertex v[3];
        float ang[3] = { 0.0f, 2.5f, -2.5f };
        for (int k = 0; k < 3; k++) {
            v[k].position.x = ax + cosf(a + ang[k]) * size;
            v[k].position.y = ay + sinf(a + ang[k]) * size;
            v[k].color = c;
            v[k].tex_coord.x = v[k].tex_coord.y = 0;
        }
        SDL_RenderGeometry(r, NULL, v, 3, NULL, 0);
        shown++;
        if (d < nearest) { nearest = d; near_x = ax; near_y = ay; }
    }
    // The range to the nearest of those out of sight.
    if (shown > 0 && font) {
        char label[32];
        snprintf(label, sizeof(label), "%dm", (int)nearest);
        int tw = 0, th = 0;
        TTF_SizeText(font, label, &tw, &th);
        int lx = (int)near_x - tw / 2, ly = near_y > cy ? (int)near_y - 22 - th : (int)near_y + 20;
        if (lx < 8) lx = 8;
        if (lx > VIEW_WIDTH - 8 - tw) lx = VIEW_WIDTH - 8 - tw;
        draw_text(r, font, label, lx, ly, (SDL_Color){ 255, 140, 130, 230 }, 0);
    }
}
