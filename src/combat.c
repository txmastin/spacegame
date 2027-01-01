#include "session.h"
#include "combat.h"
#include "rest.h"
#include "loot.h"
#include "foe.h"
#include "skills.h"
#include "station_map.h"
#include "people.h"
#include "clock.h"
#include "world.h"
#include "job.h"
#include "walker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define FOE_SPEED       2.80f   // tiles a second at a move of 3: you outwalk them, slowly; running gets away
#define FOE_ACCEL       6.0f    // how quickly a foe gets up to speed or turns, a second
#define FOE_REPLAN      0.45f   // seconds between a foe's looks for its way to you
#define KEEP_OFF        2.6f    // a gunman backs off from anyone closer than this
#define SLIDE_SPEED    10.0f    // shoved
#define JAB_REACH       1.30f   // how far a blade or a fist reaches, middle to middle
#define BODY_GAP        0.70f   // how close two people come
#define ATTACK_SECONDS  0.25f   // a blow playing out: no walking meanwhile
#define WINDUP_SECONDS  0.40f   // a foe's warning before a blow or a shot
#define CAST_SECONDS    COMBAT_CAST_SECONDS   // while a spell comes together (you can walk)
#define EAT_SECONDS     0.50f
#define LINE_WIDTH      0.70f   // how far off the line a shot or a bolt still finds someone, tiles...
#define LINE_WIDEN      0.04f   // ...and a little more each tile out (a body is a body, not a point)
#define JAB_SPREAD      0.75f   // radians either side of your aim a blade still finds them
#define SWEEP_SPREAD    1.20f   // and a sweep
#define STAGGER_SECONDS 1.0f
#define FEAR_SECONDS_PER 2.0f   // Fear's power is in these
#define END_DELAY       0.6f    // let the last blow land before it is over
#define FOE_HIT_BASE      0.45f   // what a foe's blow does, of its weapon's, at skill 0
#define FOE_HIT_PER_SKILL 0.003f  // and more with skill: 72% at 90
#define PLAYER_ATTACK_SECONDS 0.60f   // a new character's; athletics shortens it
#define FOE_TURN_SCALE      0.52f  // every foe's attack interval: this much of its turn (foe.h)
#define FLEE_DISTANCE   12      // tiles from every foe and you got away
#define JOIN_RADIUS     5       // tiles round you or the one who saw you: who else joins in
#define AI_SEARCH       30      // how far a foe looks for a way to you
#define STEPS_FOR_ATHLETICS 6   // tiles walked under fire, for a use

#define GRID_W STATION_MAP_MAX_W
#define GRID_H STATION_MAP_MAX_H

/* A fight: who is in it and how it stands. Split screen: two can run at once,
   one for each player, and both players can be in one (session.h). Each
   player's `my_fight` says which is theirs; F is the current player's. */
typedef struct {
    Fighter fighters[COMBATANT_MAX];
    int     fighter_count;
    int     active;
    int     map;                 // the station map it is on
    CombatResult result, pending;
    float   end_delay;
    Effect  effects[EFFECT_MAX];
    int     effect_count;
    unsigned updated_frame, updated_by;   // moved on once a frame (combat_frame)
    // Poison cloud: one at a time, hanging where it was cast.
    float   cloud_x, cloud_y, cloud_left, cloud_tick;
    int     cloud_by, cloud_power;
    int     serial;              // which fight this is, for good (a mirror's: not taken twice)
} Fight;

#define FIGHTS SESSION_PLAYERS   // one each at most
static Fight fights[FIGHTS];
static Fight no_fight;          // what F is with none: nothing active in it
static int   my_fight = -1;     // the current player's, or -1
static int   foe_health_percent = 100;   // deeper underway floors: tougher (deep.c)
static int   foe_damage_percent = 100;   // ...and harder hitting
static CombatResult my_result = COMBAT_NONE;   // theirs alone: got away from a fight the other is still in
static int   credits_won = 0;   // theirs: what their kills paid, this fight
static int   pay_percent = 100;   // what a kill pays here, against a foe's own range
static int   effect_serial = 0;
static unsigned combat_frame_count = 0;
/* Online (online.c). A guest's game mirrors the host's fights: what it does
   in one is asked of the host (requests), and only its own walking is its
   own. On the host, `serving` is set while a guest's request is carried out. */
static int mirror = 0, serving = 0;
static CombatRequest requests[16];
static int request_count = 0;
static int fight_serials = 0, finished_serial = -1;
static float smooth_x[FIGHTS][COMBATANT_MAX], smooth_y[FIGHTS][COMBATANT_MAX];   // where the others are drawn
// Theirs, walking about: what fatigue and psi they have now; -1 full.
static float pool_fatigue = -1.0f, pool_psi = -1.0f;
static float pool_run_part = 0.0f;   // fatigue running has spent walking about, short of a point
static int pool_ran = 0;
static unsigned pool_tick_at = 0;      // when they last came back             // ran since the last tick: fatigue holds off coming back

#define F (my_fight >= 0 ? &fights[my_fight] : &no_fight)

/* The current player's own fighter in F: theirs is the one with their foe
   number, -1 for player 1 and -2 for player 2 (combat.h). */
static int me_index(void) {
    int want = -1 - session_current();
    for (int i = 0; i < F->fighter_count; i++) if (F->fighters[i].foe == want) return i;
    return 0;
}
#define ME (me_index())
/* Outside, fighter 0 is always "you": the public numbers swap 0 and the
   current player's own (the same swap both ways). */
static int pub(int i) { int me = ME; return i == 0 ? me : i == me ? 0 : i; }

/* ---- small helpers ---- */

static float frand(void) { return rand() / (RAND_MAX + 1.0f); }
static int   irand(int lo, int hi) { return hi <= lo ? lo : lo + rand() % (hi - lo + 1); }

static void effect(EffectKind kind, float x0, float y0, float x1, float y1,
                   const char* text, unsigned char r, unsigned char g, unsigned char b) {
    if (F->effect_count >= EFFECT_MAX) {
        memmove(&F->effects[0], &F->effects[1], sizeof(Effect) * (EFFECT_MAX - 1));
        F->effect_count--;
    }
    Effect* e = &F->effects[F->effect_count++];
    e->kind = kind;
    e->x0 = x0; e->y0 = y0; e->x1 = x1; e->y1 = y1;
    snprintf(e->text, sizeof(e->text), "%s", text ? text : "");
    e->r = r; e->g = g; e->b = b;
    e->age = 0.0f;
    e->life = kind == FX_TEXT ? 1.1f : kind <= FX_TEXT ? 0.3f : 0.05f;
    e->serial = ++effect_serial;
    e->weapon = -1;
    e->ability = -1;
    e->landed = 0;
    e->robot = e->ko = 0;
    e->special = 0;
}

/* The last effect was made with weapon w (a shot, a swing), for the screen
   to draw that weapon's own; `landed`, a shot: someone was in its way. */
static void with_weapon(Weapon w, int landed) {
    if (F->effect_count <= 0) return;
    F->effects[F->effect_count - 1].weapon = w;
    F->effects[F->effect_count - 1].landed = (unsigned char)landed;
}
static int tech_blow = 0;   // 1 while a special attack's blows land: drawn by its FX_TECH

static int is_robot(const Fighter* f) {
    return f->foe >= 0 && foe_is_robot((FoeKind)foe_get(f->foe)->kind);
}

// Something that happened to `t`, at the hands of `a` if anyone's.
static void event(EffectKind kind, const Fighter* t, const Fighter* a, int weapon) {
    effect(kind, t->px, t->py, a ? a->px : t->px, a ? a->py : t->py, NULL, 0, 0, 0);
    Effect* e = &F->effects[F->effect_count - 1];
    e->weapon = weapon;
    e->robot = (unsigned char)is_robot(t);
    e->ko = (unsigned char)(t->down == DOWN_OUT);
}

static void say(const Fighter* f, const char* text, unsigned char r, unsigned char g, unsigned char b) {
    effect(FX_TEXT, f->px, f->py, 0, 0, text, r, g, b);
}

static int up(const Fighter* f) { return f->down == DOWN_NOT && !f->gone; }

// A guest's game: something done in a fight, for the host to carry out.
static void ask(int kind, int arg, int foe) {
    if (request_count >= (int)(sizeof(requests) / sizeof(requests[0]))) return;
    CombatRequest* q = &requests[request_count++];
    memset(q, 0, sizeof(*q));
    q->kind = kind;
    q->arg = arg;
    q->foe = foe;
    if (F->active) {
        const Fighter* me = &F->fighters[me_index()];
        q->x = me->px; q->y = me->py;
        q->aim = me->aim; q->aiming = me->aiming;
        q->facing = me->facing;
    }
}

static int tile_of(float v) { return (int)floorf(v + 0.5f); }
static float dist_f(float ax, float ay, float bx, float by) { return hypotf(bx - ax, by - ay); }
static float apart(const Fighter* a, const Fighter* b) { return dist_f(a->px, a->py, b->px, b->py); }

// Nothing solid on the straight line between two people's middles.
static int los_f(float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay;
    int n = (int)(hypotf(dx, dy) / 0.2f);
    int sx = tile_of(ax), sy = tile_of(ay), ex = tile_of(bx), ey = tile_of(by);
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n;
        int tx = (int)floorf(ax + 0.5f + dx * t), ty = (int)floorf(ay + 0.5f + dy * t);
        if ((tx == sx && ty == sy) || (tx == ex && ty == ey)) continue;
        if (!station_map_passable(tx, ty)) return 0;
    }
    return 1;
}

int combat_line_of_sight(int x0, int y0, int x1, int y1) {
    return los_f((float)x0, (float)y0, (float)x1, (float)y1);
}

// Could a foe with this weapon at (x, y) hit someone at (tx, ty), turning to?
static int can_hit_from(Weapon w, float x, float y, float tx, float ty) {
    const WeaponDef* d = weapon_def(w);
    float dd = dist_f(x, y, tx, ty);
    switch (d->shape) {
        case ATTACK_JAB:   return dd <= JAB_REACH && los_f(x, y, tx, ty);
        case ATTACK_SWEEP: return dd <= d->range + 0.5f && los_f(x, y, tx, ty);
        case ATTACK_SHOT:  return dd <= (float)d->range && los_f(x, y, tx, ty);
    }
    return 0;
}

float combat_facing_angle(Facing f) {
    switch (f) {
        case FACE_RIGHT: return 0.0f;
        case FACE_DOWN:  return (float)M_PI * 0.5f;
        case FACE_LEFT:  return (float)M_PI;
        default:         return (float)-M_PI * 0.5f;
    }
}

Facing combat_facing_of_angle(float a) {
    float c = cosf(a), s = sinf(a);
    if (fabsf(c) >= fabsf(s)) return c >= 0.0f ? FACE_RIGHT : FACE_LEFT;
    return s >= 0.0f ? FACE_DOWN : FACE_UP;
}

static Facing facing_toward_f(float x0, float y0, float x1, float y1) {
    return combat_facing_of_angle(atan2f(y1 - y0, x1 - x0));
}

static float angle_off(float a, float b) {
    float d = fmodf(a - b, 2.0f * (float)M_PI);
    if (d > (float)M_PI) d -= 2.0f * (float)M_PI;
    if (d < (float)-M_PI) d += 2.0f * (float)M_PI;
    return fabsf(d);
}

// How far along the line from (fx, fy) at `angle` the point (x, y) is, and how far off it.
static void along(float fx, float fy, float angle, float x, float y, float* ahead, float* off) {
    float c = cosf(angle), s = sinf(angle), dx = x - fx, dy = y - fy;
    *ahead = dx * c + dy * s;
    *off = fabsf(dx * s - dy * c);
}

// Down the line within range, with nothing in between?
static int in_line(int range, float fx, float fy, float angle, float x, float y) {
    float ahead, off;
    along(fx, fy, angle, x, y, &ahead, &off);
    return ahead > 0.0f && off <= LINE_WIDTH + LINE_WIDEN * ahead && dist_f(fx, fy, x, y) <= (float)range && los_f(fx, fy, x, y);
}

/* Aimed at `angle` from (fx, fy), would weapon w reach (x, y)? A blade
   whoever is close that way; a sweep those close round that way; a gun
   down the line. */
int combat_reaches_aim(Weapon w, float fx, float fy, float angle, float x, float y) {
    const WeaponDef* d = weapon_def(w);
    float dd = dist_f(fx, fy, x, y);
    if (dd < 0.05f) return 0;
    float toward = atan2f(y - fy, x - fx);
    switch (d->shape) {
        case ATTACK_JAB:
            return dd <= JAB_REACH && (angle_off(toward, angle) <= JAB_SPREAD || dd < 0.6f) && los_f(fx, fy, x, y);
        case ATTACK_SWEEP:
            return dd <= d->range + 0.6f && angle_off(toward, angle) <= SWEEP_SPREAD && los_f(fx, fy, x, y);
        case ATTACK_SHOT:
            return in_line(COMBAT_FLY_RANGE, fx, fy, angle, x, y);
    }
    return 0;
}

static int opposed(const Fighter* a, const Fighter* b) {
    return (a->foe < 0) != (b->foe < 0);
}

// Whom `a` will strike at: the other side, or anyone at all while enraged.
static int hostile(const Fighter* a, const Fighter* b) {
    return a != b && (opposed(a, b) || a->enraged > 0.0f);
}

// Of two, is the first the better one for a blow at `angle` to land on?
// Nearest down the line first, then the straightest.
static int better_mark(float fx, float fy, float angle, float x, float y, float bx, float by) {
    float a1, o1, a2, o2;
    along(fx, fy, angle, x, y, &a1, &o1);
    along(fx, fy, angle, bx, by, &a2, &o2);
    return a1 < a2 - 0.01f || (fabsf(a1 - a2) <= 0.01f && o1 < o2);
}

// A player's aim: their own, or the way they face.
static float aim_of(const Fighter* f) { return f->aiming ? f->aim : combat_facing_angle(f->facing); }

// The one a blow of weapon w aimed as `a` aims lands on, or -1.
static int mark_ahead(const Fighter* a, Weapon w) {
    float ang = aim_of(a);
    int best = -1;
    for (int i = 0; i < F->fighter_count; i++) {
        const Fighter* t = &F->fighters[i];
        if (!up(t) || !opposed(a, t) || !combat_reaches_aim(w, a->px, a->py, ang, t->px, t->py)) continue;
        if (best < 0 || better_mark(a->px, a->py, ang, t->px, t->py, F->fighters[best].px, F->fighters[best].py)) best = i;
    }
    return best;
}

// The first foe down a spell's line, or -1.
static int line_mark(const Fighter* a, int range, float ang) {
    int best = -1;
    for (int i = 0; i < F->fighter_count; i++) {
        const Fighter* t = &F->fighters[i];
        if (!up(t) || !opposed(a, t) || !in_line(range, a->px, a->py, ang, t->px, t->py)) continue;
        if (best < 0 || better_mark(a->px, a->py, ang, t->px, t->py, F->fighters[best].px, F->fighters[best].py)) best = i;
    }
    return best;
}

int combat_foe_in_reach(Weapon w, float x, float y, float angle) {
    int station = station_map_current(), best = -1;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station) continue;
        if (!combat_reaches_aim(w, x, y, angle, foe->x, foe->y)) continue;
        if (best < 0 || better_mark(x, y, angle, foe->x, foe->y, foe_get(best)->x, foe_get(best)->y)) best = i;
    }
    return best;
}

int combat_foe_in_line(int range, float x, float y, float angle) {
    int station = station_map_current(), best = -1;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station || !in_line(range, x, y, angle, foe->x, foe->y)) continue;
        if (best < 0 || better_mark(x, y, angle, foe->x, foe->y, foe_get(best)->x, foe_get(best)->y)) best = i;
    }
    return best;
}

int combat_foe_near(float x, float y, float within) {
    int station = station_map_current(), best = -1;
    float best_d = within;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station) continue;
        float d = dist_f(x, y, foe->x, foe->y);
        if (d <= best_d && los_f(x, y, foe->x, foe->y)) { best_d = d; best = i; }
    }
    return best;
}

void combat_line_end(float x, float y, float angle, int range, float* ex, float* ey) {
    float c = cosf(angle), s = sinf(angle);
    *ex = x; *ey = y;
    for (float t = 0.1f; t <= (float)range; t += 0.1f) {
        int tx = (int)floorf(x + 0.5f + c * t), ty = (int)floorf(y + 0.5f + s * t);
        if (!station_map_passable(tx, ty)) break;
        *ex = x + c * t; *ey = y + s * t;
    }
}

/* ---- where people can stand ---- */

// For a foe to walk to: open, nobody on it, and clear of the players.
static int free_tile(int x, int y) {
    int station = station_map_current();
    if (!station_map_passable(x, y)) return 0;
    if (people_at(station, x, y) >= 0 || foe_at(station, x, y) >= 0) return 0;
    for (int i = 0; i < F->fighter_count; i++)   // the players stand their ground
        if (F->fighters[i].foe < 0 && up(&F->fighters[i]) &&
            dist_f(F->fighters[i].px, F->fighters[i].py, (float)x, (float)y) < BODY_GAP) return 0;
    return 1;
}

// For a body to go through: the deck, and not where somebody stands.
static int body_open(int x, int y) {
    return station_map_passable(x, y) && people_at(station_map_current(), x, y) < 0;
}

typedef struct {
    short       dist[GRID_H][GRID_W];
    signed char came[GRID_H][GRID_W];   // direction stepped in by
} Flood;

static Flood ai_flood;       // scratch for the foes' thinking

static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };

// Distances from (sx, sy) over free tiles, out to `limit` steps.
static void flood(int sx, int sy, int limit, int (*open)(int x, int y)) {
    Flood* fl = &ai_flood;
    int x0 = sx - limit - 1, x1 = sx + limit + 1, y0 = sy - limit - 1, y1 = sy + limit + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= GRID_W) x1 = GRID_W - 1;
    if (y1 >= GRID_H) y1 = GRID_H - 1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) fl->dist[y][x] = -1;
    static int qx[GRID_W * GRID_H], qy[GRID_W * GRID_H];
    int head = 0, tail = 0;
    fl->dist[sy][sx] = 0;
    fl->came[sy][sx] = -1;
    qx[tail] = sx; qy[tail++] = sy;
    while (head < tail) {
        int x = qx[head], y = qy[head++];
        if (fl->dist[y][x] >= limit) continue;
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (nx < x0 || ny < y0 || nx > x1 || ny > y1) continue;
            if (fl->dist[ny][nx] >= 0 || !open(nx, ny)) continue;
            fl->dist[ny][nx] = (short)(fl->dist[y][x] + 1);
            fl->came[ny][nx] = (signed char)k;
            qx[tail] = nx; qy[tail++] = ny;
        }
    }
}

/* ---- fatigue and psi ---- */

static int best_psionic_skill(void) {
    int best = 0;
    for (int s = 0; s < SKILL_COUNT; s++)
        if (skill_group((Skill)s) == GROUP_PSIONICS && skill_level((Skill)s) > best) best = skill_level((Skill)s);
    return best;
}

// A second's worth coming back: more fatigue the more you have, psi with skill.
// Worn out from falling asleep on your feet, much slower (rest.h).
static float fatigue_rate(void) { return (1.0f + stat_fatigue_max() / 15.0f) * rest_regen_factor(); }
static float psi_rate(void)     { return (1.0f + best_psionic_skill() / 15.0f) * rest_regen_factor(); }

static void pools_settle(void) {
    float fm = (float)stat_fatigue_max(), pm = (float)stat_psi_max();
    if (pool_fatigue < 0.0f || pool_fatigue > fm) pool_fatigue = fm;
    if (pool_psi < 0.0f || pool_psi > pm) pool_psi = pm;
}

/* Fatigue and psi are the same pools in a fight and out of one, and come
   back by the same rules: at these rates, and fatigue not while you run. */
void combat_tick(float dt) {
    if (F->active) return;
    pools_settle();
    if (!pool_ran) pool_fatigue += fatigue_rate() * dt;
    pool_ran = 0;
    pool_psi += psi_rate() * dt;
    pools_settle();
}

// The same, timed by itself: on foot, aboard and flying alike (a long stall counts as a moment).
void combat_tick_at(unsigned now) {
    float dt = pool_tick_at ? (now - pool_tick_at) / 1000.0f : 0.0f;
    pool_tick_at = now;
    if (dt > 0.05f) dt = 0.05f;
    combat_tick(dt);
}

int combat_can_run(void) {
    pools_settle();
    return F->active ? F->fighters[ME].fatigue > 0 : pool_fatigue >= 1.0f;
}

// What running `went` tiles costs, walking about: as in a fight (player_move).
void combat_ran(float went, float speed) {
    if (F->active || went <= 0.0f || speed <= 0.0f) return;
    pools_settle();
    pool_ran = 1;
    pool_run_part += SPRINT_FATIGUE * went / speed;
    while (pool_run_part >= 1.0f && pool_fatigue >= 1.0f) { pool_run_part -= 1.0f; pool_fatigue -= 1.0f; }
}

int combat_spend_fatigue(int amount) {
    pools_settle();
    if (pool_fatigue < (float)amount) return 0;
    pool_fatigue -= (float)amount;
    return 1;
}

int combat_gain_fatigue(int amount) {
    pools_settle();
    float was = pool_fatigue, max = (float)stat_fatigue_max();
    pool_fatigue += (float)amount;
    if (pool_fatigue > max) pool_fatigue = max;
    return (int)(pool_fatigue - was);
}

int combat_spend_psi(int amount) {
    pools_settle();
    if (pool_psi < (float)amount) return 0;
    pool_psi -= (float)amount;
    return 1;
}

int combat_player_fatigue(void) {
    if (F->active) return F->fighters[ME].fatigue;
    pools_settle();
    return (int)pool_fatigue;
}
int combat_player_fatigue_max(void) { return F->active ? F->fighters[ME].fatigue_max : stat_fatigue_max(); }
int combat_player_psi(void) {
    if (F->active) return F->fighters[ME].psi;
    pools_settle();
    return (int)pool_psi;
}
int combat_player_psi_max(void) { return F->active ? F->fighters[ME].psi_max : stat_psi_max(); }

static void regen(Fighter* f, float dt) {
    if (f->foe >= 0) return;
    if (!f->running) f->fatigue_part += f->fatigue_rate * dt;   // running, it doesn't come back
    while (f->fatigue_part >= 1.0f) { f->fatigue_part -= 1.0f; if (f->fatigue < f->fatigue_max) f->fatigue++; }
    f->psi_part += f->psi_rate * dt;
    while (f->psi_part >= 1.0f) { f->psi_part -= 1.0f; if (f->psi < f->psi_max) f->psi++; }
    if (f->fatigue >= f->fatigue_max) f->fatigue_part = 0.0f;
    if (f->psi >= f->psi_max) f->psi_part = 0.0f;
}

/* ---- starting and ending ---- */

static float player_attack_seconds(void) {
    return PLAYER_ATTACK_SECONDS - skill_level(SKILL_ATHLETICS) * 0.002f;
}

static void add_player(float x, float y, Facing facing) {
    /* Back into a fight you got away from (the other player still in it):
       your old place in it, not a second one -- with two, you'd be the
       first, the one gone, and stand there frozen. */
    Fighter* f = NULL;
    for (int i = 0; i < F->fighter_count && !f; i++)
        if (F->fighters[i].foe == -1 - session_current()) f = &F->fighters[i];
    if (!f) f = &F->fighters[F->fighter_count++];
    memset(f, 0, sizeof(*f));
    f->foe = -1 - session_current();   // which player
    f->px = x; f->py = y;
    f->x = tile_of(x); f->y = tile_of(y);
    f->facing = facing;
    f->health_max = stat_health_max();
    f->health = world.player.health > 0 ? world.player.health : 1;
    if (f->health > f->health_max) f->health = f->health_max;
    f->weapon = gear_weapon();
    f->grade = gear_weapon_grade();
    f->skill = skill_level(weapon_def(f->weapon)->skill);
    f->protection = gear_protection();   // armor and jewelry
    f->move = gear_move_range();
    f->speed = WALKER_SPEED * (float)(f->move > 0 ? f->move : 1) / 3.0f;
    f->attack_seconds = player_attack_seconds();
    // What you had walking about comes in with you.
    pools_settle();
    f->psi_max = stat_psi_max();
    f->fatigue_max = stat_fatigue_max();
    f->psi = (int)pool_psi;
    f->fatigue = (int)pool_fatigue;
    f->psi_part = pool_psi - (float)f->psi;
    f->fatigue_part = pool_fatigue - (float)f->fatigue;
    f->psi_rate = psi_rate();
    f->fatigue_rate = fatigue_rate();
    f->state = FIGHTER_IDLE;
    f->target = -1;
    f->said_tired = 10.0f;
}

static void add_foe(int index, int caught_off_guard) {
    if (F->fighter_count >= COMBATANT_MAX) return;
    const Foe* foe = foe_get(index);
    const FoeDef* d = foe_def((FoeKind)foe->kind);
    Fighter* f = &F->fighters[F->fighter_count++];
    memset(f, 0, sizeof(*f));
    f->foe = index;
    f->x = foe->x; f->y = foe->y;
    f->px = foe->x; f->py = foe->y;
    // They saw you coming, and turn to you; gone for first, they face as they were.
    f->facing = caught_off_guard ? foe->facing : facing_toward_f(f->px, f->py, F->fighters[0].px, F->fighters[0].py);
    /* Real time fights go faster than the old turns did: foes take two
       (tier 1) to four times (tier 5) the beating their kind's table says. */
    f->health = f->health_max = (int)(d->health * (1.5f + 0.5f * (d->tier < 1 ? 1 : d->tier > 5 ? 5 : d->tier)) *
                                      foe_health_percent / 100.0f + 0.5f);
    // What it carries (foe.h): a person's own pick of their kind's gear.
    Weapon w; Grade wg; Armor ar; Grade ag;
    foe_gear(index, &w, &wg, &ar, &ag);
    f->weapon = w;
    f->grade = wg;
    f->skill = d->skill;
    // Its own toughness, plus whatever its armor adds over the kind's usual.
    f->protection = d->protection + (ar != ARMOR_NONE ? gear_armor_protection(ar, ag) / 2 : 0);
    f->move = d->move;
    f->speed = FOE_SPEED * (float)(d->move > 0 ? d->move : 1) / 3.0f;
    f->attack_seconds = d->turn_seconds * FOE_TURN_SCALE;
    f->cooldown = 0.4f + frand() * 0.6f;   // a moment to take it in
    f->strafe = frand() < 0.5f ? 1 : -1;
    f->goal_x = f->px; f->goal_y = f->py;
    f->state = FIGHTER_IDLE;
    f->target = -1;
}

// Split screen: whether foe `i` is in a fight already (either one).
static int foe_fighting(int i) {
    for (int k = 0; k < FIGHTS; k++) {
        if (!fights[k].active) continue;
        for (int j = 0; j < fights[k].fighter_count; j++)
            if (fights[k].fighters[j].foe == i && !fights[k].fighters[j].gone) return 1;
    }
    return 0;
}

/* Split screen: into the other player's fight, if it is on this map and you
   are within JOIN_RADIUS of anyone in it. Returns 1 if you joined. */
static int join_nearby(float x, float y, Facing facing) {
    int map = station_map_current();
    for (int k = 0; k < FIGHTS; k++) {
        Fight* g = &fights[k];
        if (!g->active || g->map != map || g->pending != COMBAT_NONE || g->fighter_count >= COMBATANT_MAX) continue;
        int near = 0;
        for (int j = 0; j < g->fighter_count && !near; j++) {
            const Fighter* f = &g->fighters[j];
            if (f->gone || f->down != DOWN_NOT) continue;
            near = dist_f(f->px, f->py, x, y) <= JOIN_RADIUS;
        }
        if (!near) continue;
        my_fight = k;
        my_result = COMBAT_NONE;
        credits_won = 0;
        add_player(x, y, facing);   // joining: what falls is still the fight's own (loot_take_back)
        return 1;
    }
    return 0;
}

// A fight of your own against `first` and whoever is near you or it.
static int begin(int first, float x, float y, Facing facing, int yours) {
    int station = station_map_current();
    int slot = -1;
    for (int k = 0; k < FIGHTS && slot < 0; k++) if (!fights[k].active) slot = k;
    if (slot < 0) return 0;
    my_fight = slot;
    my_result = COMBAT_NONE;
    memset(F, 0, sizeof(*F));
    F->map = station;
    F->serial = ++fight_serials;
    credits_won = 0;
    loot_fight_begins();
    add_player(x, y, facing);

    /* The first, and whoever is within a few tiles of you or of them: the
       rest of their group further off doesn't know yet. */
    const Foe* seer = foe_get(first);
    int sx = seer->x, sy = seer->y;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station || foe_fighting(i)) continue;
        int near = dist_f(foe->x, foe->y, x, y) <= JOIN_RADIUS ||
                   dist_f(foe->x, foe->y, (float)sx, (float)sy) <= JOIN_RADIUS;
        if (i != first && !near) continue;
        add_foe(i, yours);
        event(FX_NOTICE, &F->fighters[F->fighter_count - 1], NULL, -1);
    }

    F->active = 1;
    F->result = COMBAT_ONGOING;
    F->pending = COMBAT_NONE;
    return 1;
}

#define SIGHT_COS   0.34f   // a foe's view: about 70 degrees either side of its facing
#define SENSE_CLOSE 0.9f    // tiles: closer than this it knows you are there, whichever way

int combat_try_start(float x, float y, Facing facing) {
    if (F->active || mirror) return 0;
    int station = station_map_current();
    if (join_nearby(x, y, facing)) return 1;

    int noticed = -1;
    for (int i = 0; i < foe_count() && noticed < 0; i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station || foe_fighting(i)) continue;
        int sight = foe_def((FoeKind)foe->kind)->sight - (clock_is_night() ? 2 : 0);
        float d = dist_f(foe->x, foe->y, x, y);
        if (d > (float)sight) continue;
        if (!los_f(foe->x, foe->y, x, y)) continue;
        /* It sees what is ahead of it, about 70 degrees either side of the
           way it faces, and feels anyone right up against it. Behind it,
           you can strike first (combat_start_with: caught off guard). */
        if (d > SENSE_CLOSE) {
            float hx = foe->facing == FACE_RIGHT ? 1.0f : foe->facing == FACE_LEFT ? -1.0f : 0.0f;
            float hy = foe->facing == FACE_DOWN ? 1.0f : foe->facing == FACE_UP ? -1.0f : 0.0f;
            if ((hx * (x - foe->x) + hy * (y - foe->y)) / d < SIGHT_COS) continue;
        }
        noticed = i;
    }
    if (noticed < 0) return 0;
    return begin(noticed, x, y, facing, 0);
}

int combat_start_with(int foe, float x, float y, Facing facing) {
    if (mirror) return 0;   // the host starts it (combat_ask_start)
    if (F->active) return 0;
    if (join_nearby(x, y, facing)) return 1;
    if (foe < 0 || foe >= foe_count() || !foe_get(foe)->alive || foe_fighting(foe)) return 0;
    return begin(foe, x, y, facing, 1);
}

int combat_active(void) { return F->active; }
CombatResult combat_result(void) {
    if (!F->active) return COMBAT_NONE;
    return my_result != COMBAT_NONE ? my_result : F->result;
}

/* A player gets away (fighter p): the fight is over, unless the other
   player is still in it; then only for them, and it goes on. */
static void player_got_away(int p, float delay) {
    int others = 0;
    for (int i = 0; i < F->fighter_count; i++)
        if (i != p && F->fighters[i].foe < 0 && up(&F->fighters[i])) others++;
    if (!others) {
        F->pending = COMBAT_FLED;
        F->end_delay = delay;
        return;
    }
    int who = -1 - F->fighters[p].foe;
    F->fighters[p].gone = 1;   // off the board for the rest
    *(CombatResult*)session_var_for(who, &my_result) = COMBAT_FLED;
}
int combat_credits_won(void) { return credits_won; }
void combat_set_pay_percent(int percent) { pay_percent = percent > 0 ? percent : 100; }
void combat_set_foe_health_percent(int percent) { foe_health_percent = percent > 0 ? percent : 100; }
void combat_set_foe_damage_percent(int percent) { foe_damage_percent = percent > 0 ? percent : 100; }

int combat_anyone_fighting(void) {
    for (int who = 0; who < SESSION_PLAYERS; who++) {
        int k = *(int*)session_var_for(who, &my_fight);
        if (k >= 0 && fights[k].active) return 1;
    }
    return 0;
}

void combat_end(void) {
    if (!F->active) { my_fight = -1; my_result = COMBAT_NONE; return; }
    if (mirror) finished_serial = F->serial;   // done with: the host's last word on it isn't taken again
    Fighter* me = &F->fighters[ME];
    int health = me->health > 0 ? me->health : 0;
    // Down, but the other player won it: they get you on your feet.
    if (health == 0 && my_result == COMBAT_NONE && F->result == COMBAT_WON) {
        health = stat_health_max() / 4;
        if (health < 1) health = 1;
    }
    world.player.health = health;
    // What fatigue and psi you have left goes back out with you.
    pool_fatigue = (float)me->fatigue + me->fatigue_part;
    pool_psi = (float)me->psi + me->psi_part;
    // The other player still in it: only you leave.
    int others = 0;
    for (int i = 0; i < F->fighter_count; i++)
        if (&F->fighters[i] != me && F->fighters[i].foe < 0 && !F->fighters[i].gone) others++;
    if (others) {
        me->gone = 1;
    } else {
        F->active = 0;
        F->fighter_count = 0;
        F->effect_count = 0;
        F->result = COMBAT_NONE;
    }
    my_fight = -1;
    my_result = COMBAT_NONE;
}

int combat_fighter_count(void) { return F->active ? F->fighter_count : 0; }
static const Fighter* fighter_in(int i) {
    return (F->active && i >= 0 && i < F->fighter_count) ? &F->fighters[i] : NULL;
}

static int fighter_of_foe_in(int foe) {
    if (!F->active) return -1;
    for (int i = 0; i < F->fighter_count; i++) if (F->fighters[i].foe == foe) return i;
    return -1;
}

/* Split screen: whatever a player does is worked out as them, whoever's
   update happens to be moving the fight on: their skills, their gear, what
   they learn. Returns the session to go back to. */
static int as_player(const Fighter* p) {
    int was = session_current();
    if (p && p->foe < 0) session_use(-1 - p->foe);
    return was;
}

/* ---- blows ---- */

// Would a fight against this fighter teach you anything, at this skill?
static int threatening_for(const Fighter* foe, Skill skill) {
    if (foe->foe < 0) return 0;
    int tier = foe_def((FoeKind)foe_get(foe->foe)->kind)->tier;
    int might = 1 + skill_level(skill) / 25;
    return tier >= might;
}

static int threatening(const Fighter* foe) {
    return threatening_for(foe, weapon_def(gear_weapon())->skill);
}

// A skill check that leaves someone at 1 health instead of dead.
static int holds_on(const Fighter* f) {
    if (f->foe >= 0) return frand() < 0.1f;
    int best = skill_level(SKILL_ATHLETICS);
    int armor = skill_level(armor_def(gear_armor())->skill);
    if (gear_armor() != ARMOR_NONE && armor > best) best = armor;
    if (skill_level(SKILL_BLOCK) > best) best = skill_level(SKILL_BLOCK);
    return frand() < best / 250.0f;
}

static void fell(Fighter* t, int knocked_out) {
    t->health = 0;
    t->down = knocked_out ? DOWN_OUT : DOWN_DEAD;
    t->state = FIGHTER_IDLE;
    t->target = -1;
    if (t->foe < 0) return;

    Foe* foe = foe_get(t->foe);
    const FoeDef* d = foe_def((FoeKind)foe->kind);
    foe->alive = 0;
    foe->down_day = clock_day();
    job_foe_down(t->foe);
    // A machine's worth is its parts, on its body now; a person's, their pockets, spilled on the floor.
    int coins = foe_is_robot((FoeKind)foe->kind) ? 0 : irand(d->credits_min, d->credits_max) * pay_percent / 100;
    loot_from_foe(t->foe, coins);
}

// Damage landing on `t`, from `a`: the number, and going down or holding on.
static void harm(Fighter* a, Fighter* t, int damage, int knocks_out) {
    if (damage < 1) damage = 1;
    // A ward takes what it can of it first.
    if (t->ward > 0) {
        int took = damage < t->ward ? damage : t->ward;
        t->ward -= took;
        damage -= took;
        event(FX_WARDED, t, a, -1);
        if (t->ward == 0) say(t, "ward breaks", 255, 230, 140);
        if (damage <= 0) { say(t, "warded", 255, 230, 140); return; }
    }
    // Hurt, the calm is over.
    if (t->calm > 0.0f) { t->calm = 0.0f; say(t, "snaps out of it", 255, 170, 170); }
    if (damage >= t->health) {
        if (t->health > 1 && holds_on(t)) {
            t->health = 1;
            say(t, "holds on", 255, 220, 80);
            event(FX_HOLD, t, a, -1);
        } else {
            fell(t, knocks_out && t->foe >= 0);
            say(t, t->down == DOWN_OUT ? "KO" : "down", 255, 90, 80);
            event(FX_FALL, t, a, -1);
        }
        return;
    }
    t->health -= damage;
    char text[16];
    snprintf(text, sizeof(text), "-%d", damage);
    say(t, text, 255, 120, 100);
}

/* What a special attack does to an ordinary blow: surer, harder, through
   armor. A plain blow is { 0, 1, 0, 0 }. */
typedef struct {
    float hit;        // (was added to the chance to hit; blows that reach always land now)
    float times;      // damage multiplied
    int   plus;       // then added
    int   pierce;     // armor counts for nothing
} Blow;
static const Blow PLAIN = { 0.0f, 1.0f, 0, 0 };

static int strike_with_in(Fighter* a, Fighter* t, Blow b);
static int heavy_blow = 0;   // the blow being struck is a charged one: the weapon's most, every time
/* Returns 1 if it landed. Split screen: worked out as the player it
   involves (the one striking, or else the one struck), so their skills,
   their gear, what they learn and what a kill pays are theirs. */
static int strike_with(Fighter* a, Fighter* t, Blow b) {
    const Fighter* p = a->foe < 0 ? a : t->foe < 0 ? t : NULL;
    int was = as_player(p);
    int landed = strike_with_in(a, t, b);
    session_use(was);
    return landed;
}

static int strike_with_in(Fighter* a, Fighter* t, Blow b) {
    const WeaponDef* w = weapon_def(a->weapon);
    /* A blow that reaches lands: getting out of the way is the dodge. You
       fight to finish it: a share more than the weapon's own, and more with
       practice (a better weapon stays better however good you get). A foe's
       skill is in how hard it lands (about what it used to land on average,
       when it could miss), and deeper down they hit harder. Armor then cuts a
       share of it (armor_cut). */
    event(FX_HIT, t, a, a->weapon);
    F->effects[F->effect_count - 1].special = (unsigned char)tech_blow;
    int lo, hi;
    gear_damage(a->weapon, (Grade)a->grade, &lo, &hi);   // its grade scales it
    float damage = heavy_blow && a->foe < 0 ? (float)hi : (float)irand(lo, hi);
    if (a->foe < 0) damage *= 1.15f + a->skill / 100.0f;
    else            damage *= (FOE_HIT_BASE + a->skill * FOE_HIT_PER_SKILL) * foe_damage_percent / 100.0f;
    damage = damage * b.times + b.plus;
    if (!b.pierce) damage *= 1.0f - armor_cut(t->protection);
    damage += 0.5f;
    harm(a, t, (int)damage, w->knocks_out);

    // What you learn: hitting something dangerous, and wearing armor while
    // something dangerous hits you.
    if (a->foe < 0 && threatening(t)) {
        skill_use(w->skill);
        a->skill = skill_level(w->skill);
    }
    if (t->foe < 0 && gear_armor() != ARMOR_NONE && threatening(a))
        skill_use(armor_def(gear_armor())->skill);
    return 1;
}

static void strike(Fighter* a, Fighter* t) { strike_with(a, t, PLAIN); }

static void shot_color(Weapon w, unsigned char* r, unsigned char* g, unsigned char* b) {
    *r = w == WEAPON_PLASMA_RIFLE ? 140 : 255;
    *g = w == WEAPON_PLASMA_RIFLE ? 200 : 90;
    *b = w == WEAPON_PLASMA_RIFLE ? 255 : 90;
}

// Nothing there: the swing or the shot all the same.
static void whiff(Fighter* a) {
    const WeaponDef* w = weapon_def(a->weapon);
    float ang = a->foe < 0 ? aim_of(a) : combat_facing_angle(a->facing);
    if (w->shape == ATTACK_SHOT) {
        float ex, ey;
        unsigned char r, g, b;
        combat_line_end(a->px, a->py, ang, COMBAT_FLY_RANGE, &ex, &ey);
        shot_color(a->weapon, &r, &g, &b);
        effect(FX_SHOT, a->px, a->py, ex, ey, NULL, r, g, b);
        with_weapon(a->weapon, 0);
    } else if (w->shape == ATTACK_SWEEP) {
        effect(FX_SLASH, a->px, a->py, (float)w->range, ang, NULL, 230, 230, 255);
        with_weapon(a->weapon, 0);
    } else {
        effect(FX_MISS, a->px + cosf(ang), a->py + sinf(ang), a->px, a->py, NULL, 0, 0, 0);
        F->effects[F->effect_count - 1].weapon = a->weapon;
    }
}

// A foe's blow at the one it wound up at, if they are still there to take it.
static void foe_strike(int ai) {
    Fighter* a = &F->fighters[ai];
    a->state = FIGHTER_ATTACKING;
    a->busy = a->busy_full = ATTACK_SECONDS;
    a->cooldown = a->attack_seconds;
    int ti = a->target;
    a->target = -1;
    Fighter* t = ti >= 0 && ti < F->fighter_count ? &F->fighters[ti] : NULL;
    if (!t || !up(t) || !can_hit_from(a->weapon, a->px, a->py, t->px, t->py)) {
        whiff(a);   // they stepped out of it
        return;
    }
    const WeaponDef* w = weapon_def(a->weapon);
    a->facing = facing_toward_f(a->px, a->py, t->px, t->py);
    if (w->shape == ATTACK_SWEEP) {
        effect(FX_SLASH, a->px, a->py, (float)w->range, atan2f(t->py - a->py, t->px - a->px), NULL, 230, 230, 255);
        with_weapon(a->weapon, 1);
        for (int i = 0; i < F->fighter_count; i++)
            if (up(&F->fighters[i]) && hostile(a, &F->fighters[i]) &&
                can_hit_from(a->weapon, a->px, a->py, F->fighters[i].px, F->fighters[i].py))
                strike(a, &F->fighters[i]);
        return;
    }
    if (w->shape == ATTACK_SHOT) {
        unsigned char r, g, b;
        shot_color(a->weapon, &r, &g, &b);
        effect(FX_SHOT, a->px, a->py, t->px, t->py, NULL, r, g, b);
        with_weapon(a->weapon, 1);
    } else {
        effect(FX_SLASH, t->px, t->py, 0, 0, NULL, 255, 255, 255);
        with_weapon(a->weapon, 1);
    }
    strike(a, t);
}

// Tired: said now and then, not every press.
static void too_tired(Fighter* f) {
    if (f->said_tired < 1.0f) return;
    f->said_tired = 0.0f;
    say(f, "tired", 255, 210, 110);
}

static int busy(const Fighter* f) {
    return f->state == FIGHTER_ATTACKING || f->state == FIGHTER_CASTING || f->state == FIGHTER_WINDUP ||
           f->state == FIGHTER_CHOOSING || f->stun > 0.0f;
}

// A player's blow, whichever way they face.
static void player_strike(Fighter* a) {
    if (a->fatigue < ATTACK_FATIGUE) { too_tired(a); return; }
    // Walking or not: a player's blow never stops their feet.
    a->fatigue -= ATTACK_FATIGUE;
    a->cooldown = a->attack_seconds * weapon_pace(a->weapon);   // quick knives, slow mauls
    const WeaponDef* w = weapon_def(a->weapon);
    if (w->shape == ATTACK_SWEEP) {
        effect(FX_SLASH, a->px, a->py, (float)w->range, aim_of(a), NULL, 230, 230, 255);
        with_weapon(a->weapon, 1);
        for (int i = 0; i < F->fighter_count; i++) {
            Fighter* t = &F->fighters[i];
            if (up(t) && opposed(a, t) && combat_reaches_aim(a->weapon, a->px, a->py, aim_of(a), t->px, t->py))
                strike(a, t);
        }
        return;
    }
    int ti = mark_ahead(a, a->weapon);
    if (ti < 0) { whiff(a); return; }
    Fighter* t = &F->fighters[ti];
    if (w->shape == ATTACK_SHOT) {
        unsigned char r, g, b;
        shot_color(a->weapon, &r, &g, &b);
        effect(FX_SHOT, a->px, a->py, t->px, t->py, NULL, r, g, b);
        with_weapon(a->weapon, 1);
    } else {
        effect(FX_SLASH, t->px, t->py, 0, 0, NULL, 255, 255, 255);
        with_weapon(a->weapon, 1);
    }
    strike(a, t);
}

/* ---- psionics ---- */

static void cast_event(Ability ab, const Fighter* t, const Fighter* a, int landed) {
    event(FX_CAST, t, a, -1);
    Effect* e = &F->effects[F->effect_count - 1];
    e->ability = ab;
    e->landed = (unsigned char)landed;
}

/* Shoves `t` up to `tiles` straight away from `a`, along whichever axis is
   between them. Returns 1 if something stopped it short. */
static int shove_along(Fighter* t, int dx, int dy, int tiles);
static int shove(const Fighter* a, Fighter* t, int tiles) {
    return shove_along(t, t->x - a->x, t->y - a->y, tiles);
}

// The same, along whichever axis (dx, dy) mostly runs.
static int shove_along(Fighter* t, int dx, int dy, int tiles) {
    if (abs(dx) >= abs(dy)) { dx = dx > 0 ? 1 : -1; dy = 0; }
    else                    { dy = dy > 0 ? 1 : -1; dx = 0; }

    // From the tile it is mostly on (or walking to).
    t->x = tile_of(t->px); t->y = tile_of(t->py);
    int went = 0;
    while (went < tiles && free_tile(t->x + dx, t->y + dy)) {
        t->x += dx; t->y += dy;
        went++;
    }
    {
        // Slides there; whatever step it was on is over, and so is a wind-up.
        t->sliding = 1;
        t->vx = t->vy = 0.0f;
        if (t->state == FIGHTER_MOVING || t->state == FIGHTER_WINDUP) { t->state = FIGHTER_IDLE; t->target = -1; }
        if (t->foe >= 0) { Foe* foe = foe_get(t->foe); foe->x = (short)t->x; foe->y = (short)t->y; }
    }
    return went < tiles;
}

// Knocked off balance: whatever they were winding up is lost.
static void stagger(Fighter* t, const char* word) {
    if (!up(t)) return;
    if (t->state == FIGHTER_WINDUP) { t->state = FIGHTER_IDLE; t->target = -1; }
    t->stun = STAGGER_SECONDS;
    if (t->cooldown < STAGGER_SECONDS) t->cooldown = STAGGER_SECONDS;
    say(t, word, 255, 200, 90);
}

// The spell player fighter `ai` was casting comes together on `ti`.
#define CHAIN_JUMP 3.0f   // Chain lightning: as far as it jumps from one to the next
#define NOVA_REACH 2.2f   // Fire nova: as far round you as it burns

/* What a spell's roll does to `t`: made to count as a weapon's blow does,
   so magic keeps up with the blades -- three times over (a spell costs psi
   and time to come together), more with practice in its school, and armor
   cuts half what it would cut a blow (fire and current go round it), or
   nothing for one it won't help against. */
#define SPELL_DAMAGE_TIMES 3.0f
static int spell_hurt(const Fighter* t, int power, Skill school, int pierce) {
    float d = power * SPELL_DAMAGE_TIMES * (1.0f + skill_level(school) / 100.0f);
    if (!pierce) d *= 1.0f - armor_cut(t->protection) / 2.0f;
    int n = (int)(d + 0.5f);
    return n < 1 ? 1 : n;
}

static void cast_lands(int ai, int ti, Ability ab) {
    Fighter* a = &F->fighters[ai];
    Fighter* t = &F->fighters[ti];
    const AbilityDef* d = ability_def(ab);
    int cost = ability_cost(ab);
    // Only something that can still hurt you teaches you anything.
    int teaches = 0;
    if (d->aim != AIM_FOE) {
        for (int i = 0; i < F->fighter_count; i++)
            if (up(&F->fighters[i]) && threatening_for(&F->fighters[i], d->skill)) teaches = 1;
    } else {
        teaches = threatening_for(t, d->skill);
        a->facing = facing_toward_f(a->px, a->py, t->px, t->py);
    }

    a->psi -= cost;
    if (a->psi < 0) a->psi = 0;
    int power = ability_roll(ab);
    int landed = 1;

    switch (ab) {
        case ABILITY_SPARK:
        case ABILITY_FIREBOLT: {
            cast_event(ab, t, a, 1);   // it found them down the line: it lands
            // Fire and current go round armor more than through it.
            harm(a, t, spell_hurt(t, power, d->skill, 0), 0);
            break;
        }
        case ABILITY_MEND: {
            int heal = power;
            if (heal > a->health_max - a->health) heal = a->health_max - a->health;
            a->health += heal;
            cast_event(ab, a, a, 1);
            char text[16];
            snprintf(text, sizeof(text), "+%d", heal);
            say(a, text, 120, 240, 140);
            break;
        }
        case ABILITY_FEAR:
            landed = !is_robot(t);
            cast_event(ab, t, a, landed);
            if (landed) {
                t->afraid = power * FEAR_SECONDS_PER;
                if (t->state == FIGHTER_WINDUP) { t->state = FIGHTER_IDLE; t->target = -1; }
                say(t, "afraid", 200, 150, 255);
            } else {
                say(t, "unafraid", 170, 170, 180);
            }
            break;
        case ABILITY_PUSH: {
            cast_event(ab, t, a, 1);
            if (shove(a, t, 2)) {
                event(FX_SLAM, t, a, -1);
                harm(a, t, spell_hurt(t, power, d->skill, 0), 0);
            }
            break;
        }
        case ABILITY_FROST_LANCE:
            cast_event(ab, t, a, 1);
            harm(a, t, spell_hurt(t, power, d->skill, 0), 0);
            if (up(t)) { t->slowed = 4.0f + skill_level(d->skill) / 25.0f; say(t, "slowed", 170, 210, 255); }
            break;
        case ABILITY_CHAIN_LIGHTNING: {
            // The first takes it whole; it jumps on to the nearest not yet hit, twice, weaker each time.
            int hit[3] = { ti, -1, -1 };
            cast_event(ab, t, a, 1);
            harm(a, t, spell_hurt(t, power, d->skill, 0), 0);
            Fighter* from = t;
            for (int jump = 1; jump < 3; jump++) {
                int next = -1;
                float best = CHAIN_JUMP;
                for (int k = 0; k < F->fighter_count; k++) {
                    Fighter* o = &F->fighters[k];
                    if (!up(o) || !opposed(a, o) || k == hit[0] || k == hit[1]) continue;
                    float dd = apart(from, o);
                    if (dd < best && los_f(from->px, from->py, o->px, o->py)) { best = dd; next = k; }
                }
                if (next < 0) break;
                hit[jump] = next;
                Fighter* o = &F->fighters[next];
                cast_event(ab, o, from, 1);
                harm(a, o, spell_hurt(o, power * (4 - jump) / 4, d->skill, 0), 0);
                from = o;
            }
            break;
        }
        case ABILITY_FIRE_NOVA:
            cast_event(ab, a, a, 1);
            for (int k = 0; k < F->fighter_count; k++) {
                Fighter* o = &F->fighters[k];
                if (!up(o) || !opposed(a, o) || apart(a, o) > NOVA_REACH || !los_f(a->px, a->py, o->px, o->py)) continue;
                harm(a, o, spell_hurt(o, power, d->skill, 0), 0);
                if (up(o)) { o->burning = 3.0f; o->hurt_by = ai; }
            }
            break;
        case ABILITY_REGENERATE:
            a->regen_left += power;
            cast_event(ab, a, a, 1);
            say(a, "regenerating", 120, 240, 140);
            break;
        case ABILITY_WARD:
            if (power > a->ward) a->ward = power;
            cast_event(ab, a, a, 1);
            say(a, "warded", 255, 230, 140);
            break;
        case ABILITY_CLEANSE: {
            a->stun = 0.0f; a->slowed = 0.0f; a->bleeding = a->burning = 0.0f;
            int was = a->fatigue;
            a->fatigue += power;
            if (a->fatigue > a->fatigue_max) a->fatigue = a->fatigue_max;
            cast_event(ab, a, a, 1);
            char text[16];
            snprintf(text, sizeof(text), "+%d fatigue", a->fatigue - was);
            say(a, text, 255, 230, 140);
            break;
        }
        case ABILITY_RESTORE: {
            a->stun = 0.0f; a->slowed = 0.0f; a->bleeding = a->burning = 0.0f;
            int heal = power;
            if (heal > a->health_max - a->health) heal = a->health_max - a->health;
            a->health += heal;
            cast_event(ab, a, a, 1);
            char text[16];
            snprintf(text, sizeof(text), "+%d", heal);
            say(a, text, 120, 240, 140);
            break;
        }
        case ABILITY_PACIFY:
        case ABILITY_ENRAGE:
        case ABILITY_DAZE:
            // In the mind: machines have none to work on.
            landed = !is_robot(t);
            cast_event(ab, t, a, landed);
            if (!landed) { say(t, "unmoved", 170, 170, 180); break; }
            if (t->state == FIGHTER_WINDUP) { t->state = FIGHTER_IDLE; t->target = -1; }
            if (ab == ABILITY_PACIFY) {
                t->calm = power * 1.5f; t->enraged = 0.0f;
                say(t, "calm", 255, 180, 220);
            } else if (ab == ABILITY_ENRAGE) {
                t->enraged = power * 1.5f; t->calm = 0.0f;
                say(t, "enraged", 255, 120, 80);
            } else {
                t->stun = (float)power;
                if (t->cooldown < t->stun) t->cooldown = t->stun;
                say(t, "dazed", 200, 200, 255);
            }
            break;
        case ABILITY_TIDAL_WAVE:
        case ABILITY_GALE: {
            // Everyone ahead: the wave down a broad line, the gale in a cone; back they go.
            float ang = aim_of(a), reach = ab == ABILITY_GALE ? 3.5f : 4.5f;
            float ex = a->px + cosf(ang) * reach, ey = a->py + sinf(ang) * reach;
            effect(FX_CAST, ex, ey, a->px, a->py, NULL, 0, 0, 0);
            F->effects[F->effect_count - 1].ability = ab;
            F->effects[F->effect_count - 1].landed = 1;
            int sx = (int)lroundf(cosf(ang) * 10.0f), sy = (int)lroundf(sinf(ang) * 10.0f);
            for (int k = 0; k < F->fighter_count; k++) {
                Fighter* o = &F->fighters[k];
                if (!up(o) || !opposed(a, o) || !los_f(a->px, a->py, o->px, o->py)) continue;
                float ahead, off;
                along(a->px, a->py, ang, o->px, o->py, &ahead, &off);
                if (ahead <= 0.0f || ahead > reach) continue;
                if (ab == ABILITY_TIDAL_WAVE ? off > 1.1f : angle_off(atan2f(o->py - a->py, o->px - a->px), ang) > 0.65f) continue;
                int stopped = shove_along(o, sx, sy, ab == ABILITY_GALE ? power : 2);
                if (ab == ABILITY_TIDAL_WAVE) harm(a, o, spell_hurt(o, power, d->skill, 0), 0);
                else if (stopped) harm(a, o, power, 0);
                if (stopped) event(FX_SLAM, o, a, -1);
            }
            break;
        }
        case ABILITY_WATER_PRISON:
            // Nothing to do but float there: machines too.
            cast_event(ab, t, a, 1);
            if (t->state == FIGHTER_WINDUP) { t->state = FIGHTER_IDLE; t->target = -1; }
            t->held = t->stun = (float)power;
            if (t->cooldown < t->stun) t->cooldown = t->stun;
            say(t, "held", 150, 200, 255);
            break;
        case ABILITY_VINE_SNARE:
            cast_event(ab, t, a, 1);
            t->rooted = (float)power;
            t->bleeding = (float)power; t->hurt_by = ai;
            say(t, "snared", 150, 230, 120);
            break;
        case ABILITY_POISON_CLOUD:
            // On them, and it stays there whether they do or not.
            cast_event(ab, t, a, 1);
            F->cloud_x = t->px; F->cloud_y = t->py;
            F->cloud_left = (float)power; F->cloud_tick = 0.0f;
            F->cloud_by = ai; F->cloud_power = 1 + skill_level(d->skill) / 50;
            break;
        case ABILITY_SMITE:
            // Straight through armor.
            cast_event(ab, t, a, 1);
            harm(a, t, spell_hurt(t, power, d->skill, 1), 0);   // armor won't help
            break;
        case ABILITY_SOUL_DRAIN: {
            cast_event(ab, t, a, 1);
            int was = t->health;
            harm(a, t, spell_hurt(t, power, d->skill, 0), 0);
            int took = was - t->health;
            if (took > a->health_max - a->health) took = a->health_max - a->health;
            if (took > 0) {
                a->health += took;
                char text[16];
                snprintf(text, sizeof(text), "+%d", took);
                say(a, text, 120, 240, 140);
            }
            break;
        }
        case ABILITY_SHADOW_STEP: {
            // Round to their far side: from where they stand, on away from you.
            float dx = t->px - a->px, dy = t->py - a->py, dd = hypotf(dx, dy);
            if (dd < 1e-3f) { dx = 1.0f; dy = 0.0f; dd = 1.0f; }
            float ox = a->px, oy = a->py, nx = -1.0f, ny = -1.0f;
            for (float step = 1.0f; step >= 0.6f; step -= 0.1f) {
                float cx = t->px + dx / dd * step, cy = t->py + dy / dd * step;
                if (walker_fits(cx, cy, cx, cy, body_open)) { nx = cx; ny = cy; break; }
            }
            if (nx < 0.0f) { landed = 0; say(a, "no way round", 170, 170, 200); cast_event(ab, t, a, 0); break; }
            a->px = nx; a->py = ny;
            a->x = tile_of(a->px); a->y = tile_of(a->py);
            a->facing = facing_toward_f(a->px, a->py, t->px, t->py);
            effect(FX_BLINK, a->px, a->py, ox, oy, NULL, 0, 0, 0);
            F->effects[F->effect_count - 1].ability = ab;
            if (t->state == FIGHTER_WINDUP) { t->state = FIGHTER_IDLE; t->target = -1; }
            t->stun = 0.5f + power * 0.4f;
            say(t, "where?", 200, 180, 255);
            break;
        }
        case ABILITY_FROST_NOVA:
        case ABILITY_THUNDERCLAP:
            cast_event(ab, a, a, 1);
            for (int k = 0; k < F->fighter_count; k++) {
                Fighter* o = &F->fighters[k];
                if (!up(o) || !opposed(a, o) || apart(a, o) > NOVA_REACH || !los_f(a->px, a->py, o->px, o->py)) continue;
                if (ab == ABILITY_FROST_NOVA) {
                    harm(a, o, 2, 0);
                    if (!up(o)) continue;
                    o->rooted = 1.5f + power;
                    if (o->slowed < o->rooted) o->slowed = o->rooted;
                    say(o, "frozen", 170, 220, 255);
                } else {
                    harm(a, o, 3, 0);
                    if (!up(o)) continue;
                    if (o->state == FIGHTER_WINDUP) { o->state = FIGHTER_IDLE; o->target = -1; }
                    o->stun = 0.8f + power * 0.4f;
                    if (o->cooldown < o->stun) o->cooldown = o->stun;
                    say(o, "stunned", 255, 240, 140);
                }
            }
            break;
        case ABILITY_GRAVITY_WELL: {
            // Everyone near them dragged in toward them.
            cast_event(ab, t, a, 1);
            int cx = tile_of(t->px), cy = tile_of(t->py);
            for (int k = 0; k < F->fighter_count; k++) {
                Fighter* o = &F->fighters[k];
                if (o == t || !up(o) || !opposed(a, o) || dist_f(o->px, o->py, t->px, t->py) > 3.5f) continue;
                int ox = tile_of(o->px), oy = tile_of(o->py);
                int pull = abs(cx - ox) > abs(cy - oy) ? abs(cx - ox) - 1 : abs(cy - oy) - 1;
                if (pull > power) pull = power;
                if (pull > 0) shove_along(o, cx - ox, cy - oy, pull);
                o->stun = o->stun > 0.6f ? o->stun : 0.6f;
            }
            t->stun = t->stun > 0.6f ? t->stun : 0.6f;
            break;
        }
        case ABILITY_BLINK: {
            // Out along the way you face, as far as it goes before something solid.
            float ang = aim_of(a), ox = a->px, oy = a->py, go = 0.0f;
            while (go + 0.1f <= (float)power) {
                float nx = ox + cosf(ang) * (go + 0.1f), ny = oy + sinf(ang) * (go + 0.1f);
                if (!walker_fits(nx, ny, nx, ny, body_open)) break;
                go += 0.1f;
            }
            if (go < 0.5f) { landed = 0; say(a, "blocked", 170, 170, 200); cast_event(ab, a, a, 0); break; }
            a->px = ox + cosf(ang) * go; a->py = oy + sinf(ang) * go;
            a->x = tile_of(a->px); a->y = tile_of(a->py);
            effect(FX_BLINK, a->px, a->py, ox, oy, NULL, 0, 0, 0);
            break;
        }
        default: break;
    }
    // Practice in it: more than a blow's, the dearer it is (a cast is slower to come by).
    if (landed && teaches) for (int k = 1 + d->cost / 4; k > 0; k--) skill_use(d->skill);
}

// Nobody down the line: it goes all the same, to the wall or its range.
static void cast_at_nothing(Fighter* a, Ability ab, float ang) {
    float ex, ey;
    combat_line_end(a->px, a->py, ang, COMBAT_FLY_RANGE, &ex, &ey);
    int cost = ability_cost(ab);
    a->psi -= cost;
    if (a->psi < 0) a->psi = 0;
    effect(FX_CAST, ex, ey, a->px, a->py, NULL, 0, 0, 0);
    Effect* e = &F->effects[F->effect_count - 1];
    e->ability = ab;
    e->landed = 0;
}

static void finish_cast(int ai) {
    Fighter* a = &F->fighters[ai];
    Ability ab = (Ability)a->ability;
    float ang = aim_of(a);   // the way they face now it is ready, not when it began
    if (a->state == FIGHTER_CASTING) a->state = FIGHTER_IDLE;
    int was = as_player(a);
    if (ability_def(ab)->aim != AIM_FOE) cast_lands(ai, ai, ab);
    else {
        int ti = line_mark(a, COMBAT_FLY_RANGE, ang);
        if (ti >= 0) cast_lands(ai, ti, ab);
        else         cast_at_nothing(a, ab, ang);
    }
    session_use(was);
}

/* ---- special attacks ---- */

// Whether technique `tech`, used by `a` facing as they do, would reach `t`.
#define LUNGE_TILES 3   // Lunge: how far you go to them (a tile more with a long blade)
#define SUPPRESS_COS 0.80f   // Suppressing fire: the spread of it, about 37 degrees each side

// Specials a gun fires rather than swings: the ones aimed at whoever it reaches.
static int tech_shoots(Technique tech, const Fighter* a) {
    return weapon_def(a->weapon)->shape == ATTACK_SHOT && technique_def(tech)->aim == TECH_AIM_REACH;
}

// Whether technique `tech`, used by `a` facing as they do, would reach `t`.
static int tech_reaches(Technique tech, const Fighter* a, const Fighter* t) {
    if (t == a || !up(t) || !opposed(a, t)) return 0;
    switch (technique_def(tech)->aim) {
        case TECH_AIM_CLOSE:
            return combat_reaches_aim(WEAPON_FISTS, a->px, a->py, aim_of(a), t->px, t->py);
        case TECH_AIM_REACH:
            return combat_reaches_aim(a->weapon, a->px, a->py, aim_of(a), t->px, t->py);
        case TECH_AIM_AROUND:
            if (technique_synergy(tech))
                return apart(a, t) <= 2.2f && los_f(a->px, a->py, t->px, t->py);
            return apart(a, t) <= 1.5f && los_f(a->px, a->py, t->px, t->py);
        case TECH_AIM_LINE:
            return in_line(LUNGE_TILES + technique_synergy(tech), a->px, a->py, aim_of(a), t->px, t->py);
    }
    return 0;
}

static int tech_mark(Technique tech, const Fighter* a) {
    int best = -1;
    for (int i = 0; i < F->fighter_count; i++) {
        const Fighter* t = &F->fighters[i];
        if (!tech_reaches(tech, a, t)) continue;
        if (best < 0 || better_mark(a->px, a->py, aim_of(a), t->px, t->py, F->fighters[best].px, F->fighters[best].py)) best = i;
    }
    return best;
}

int combat_player_free(void) {
    return F->active && F->pending == COMBAT_NONE && up(&F->fighters[ME]) && !busy(&F->fighters[ME]);
}

TechCheck combat_can_use(Technique tech) {
    if (!technique_known(tech)) return TECH_UNKNOWN;
    if (!combat_player_free() || F->fighters[ME].cooldown > 0.0f) return TECH_NOT_NOW;
    if (technique_def(tech)->needs_synergy && !technique_synergy(tech)) return TECH_NO_GUN;
    if (F->fighters[ME].fatigue < technique_def(tech)->cost) return TECH_TIRED;
    if (tech_mark(tech, &F->fighters[ME]) < 0) return TECH_NO_TARGET;
    return TECH_OK;
}

static const Fighter* aimed_at;   // the one picked, for scatter shot and suppressing fire

// The special attack's own look, on t (or round a, for those that go all round).
static void tech_event(Technique tech, const Fighter* t, const Fighter* a, int with) {
    event(FX_TECH, t, a, a->weapon);
    Effect* e = &F->effects[F->effect_count - 1];
    e->ability = tech;
    e->landed = (unsigned char)with;
}

// Off their feet or off their swing: whatever they were winding up is gone.
static void daze_for(Fighter* t, float seconds, const char* word) {
    if (!up(t)) return;
    if (t->state == FIGHTER_WINDUP) { t->state = FIGHTER_IDLE; t->target = -1; }
    if (t->stun < seconds) t->stun = seconds;
    if (t->cooldown < seconds) t->cooldown = seconds;
    say(t, word, 200, 200, 255);
}

static void technique_on(Technique tech, Fighter* a, Fighter* t) {
    int with = technique_synergy(tech);
    if (tech_shoots(tech, a)) {
        unsigned char r, g, b;
        shot_color(a->weapon, &r, &g, &b);
        effect(FX_SHOT, a->px, a->py, t->px, t->py, NULL, r, g, b);
        with_weapon(a->weapon, 1);
    }
    if (technique_def(tech)->aim != TECH_AIM_AROUND) tech_event(tech, t, a, with);

    switch (tech) {
        case TECH_OVERHEAD_SLAM: {
            Blow b = with ? (Blow){ -0.05f, 2.0f, 0, 0 } : (Blow){ -0.10f, 1.5f, 0, 0 };
            if (strike_with(a, t, b) && with) stagger(t, "reels");
            break;
        }
        case TECH_SPINNING_SLASH:
            strike_with(a, t, with ? (Blow){ 0.0f, 1.25f, 0, 0 } : (Blow){ 0.0f, 0.75f, 0, 0 });
            break;
        case TECH_BACKSTAB: {
            // Behind them: they aren't looking your way.
            int behind = t->facing != facing_toward_f(t->px, t->py, a->px, a->py);
            Blow b = with ? (Blow){ 0.25f, behind ? 3.0f : 2.0f, 0, 0 }
                          : (Blow){ 0.05f, behind ? 1.75f : 1.1f, 0, 0 };
            if (behind) say(t, "from behind", 255, 200, 90);
            strike_with(a, t, b);
            break;
        }
        case TECH_PRECISE_SHOT:
            strike_with(a, t, with ? (Blow){ 0.40f, 1.25f, 0, 1 } : (Blow){ 0.25f, 1.0f, 2, 0 });
            break;
        case TECH_SCATTER_SHOT:
            // Whoever you aimed at takes it full; the rest, the edges.
            strike_with(a, t, t == aimed_at ? (Blow){ 0.10f, 1.0f, 0, 0 } : (Blow){ 0.0f, 0.7f, 0, 0 });
            break;
        case TECH_LEG_SWEEP: {
            Blow b = with ? (Blow){ 0.20f, 1.0f, 0, 0 } : (Blow){ 0.10f, 0.5f, 0, 0 };
            if (strike_with(a, t, b)) stagger(t, "floored");
            break;
        }
        case TECH_FLURRY:
            for (int k = 0; k < (with ? 4 : 3) && up(t); k++)
                strike_with(a, t, with ? (Blow){ 0.0f, 0.6f, 0, 0 } : (Blow){ 0.0f, 0.45f, 0, 0 });
            break;
        case TECH_OPEN_VEIN:
            if (strike_with(a, t, (Blow){ 0.0f, 0.6f, 0, 0 }) && up(t)) {
                if (is_robot(t)) { say(t, "no blood", 170, 170, 180); break; }
                t->bleeding = with ? 8.0f : 4.0f;
                t->hurt_by = (int)(a - F->fighters);
                say(t, "bleeding", 255, 90, 90);
            }
            break;
        case TECH_LUNGE:
            strike_with(a, t, with ? (Blow){ 0.0f, 1.4f, 0, 1 } : (Blow){ 0.0f, 1.15f, 0, 0 });
            break;
        case TECH_CROSS_CUT: {
            Blow b = with ? (Blow){ 0.0f, 1.0f, 0, 0 } : (Blow){ 0.0f, 0.7f, 0, 0 };
            if (strike_with(a, t, b) && up(t) && strike_with(a, t, b) && with) stagger(t, "reels");
            break;
        }
        case TECH_GROUND_POUND:
            if (strike_with(a, t, with ? (Blow){ 0.0f, 0.8f, 0, 0 } : (Blow){ 0.0f, 0.3f, 0, 0 })) stagger(t, "staggers");
            break;
        case TECH_SKULL_CRACK:
            if (strike_with(a, t, (Blow){ 0.0f, 0.5f, 0, 0 })) daze_for(t, with ? 4.0f : 2.0f, "sees stars");
            break;
        case TECH_UPPERCUT:
            if (strike_with(a, t, with ? (Blow){ 0.1f, 1.8f, 0, 0 } : (Blow){ 0.1f, 1.2f, 0, 0 }) && up(t)) {
                shove(a, t, 1);
                stagger(t, "rocked");
            }
            break;
        case TECH_PALM_STRIKE:
            if (strike_with(a, t, (Blow){ 0.0f, 0.6f, 0, 0 }) && up(t) && shove(a, t, with ? 3 : 2)) {
                event(FX_SLAM, t, a, -1);
                harm(a, t, irand(with ? 4 : 2, with ? 7 : 4), 0);
            }
            break;
        case TECH_DOUBLE_TAP:
            if (strike_with(a, t, (Blow){ 0.0f, 0.8f, 0, 0 }) && up(t)) {
                effect(FX_SHOT, a->px, a->py, t->px, t->py, NULL, 255, 200, 90);
                with_weapon(a->weapon, 1);
                F->effects[F->effect_count - 1].special = 1;   // the second: drawn a beat later
                strike_with(a, t, (Blow){ 0.0f, 0.8f, 0, 1 });
            }
            break;
        case TECH_SUPPRESS:
            if (strike_with(a, t, (Blow){ 0.0f, 0.4f, 0, 0 }) && up(t)) {
                if (t->slowed < 3.0f) t->slowed = 3.0f;
                if (t->state == FIGHTER_WINDUP) { t->state = FIGHTER_IDLE; t->target = -1; }
                t->cooldown += 1.0f;
                say(t, "pinned", 255, 210, 110);
            }
            break;
        default: break;
    }
}

void combat_player_technique(Technique tech) {
    if (combat_can_use(tech) != TECH_OK) return;
    if (mirror) { ask(COMBAT_ASK_TECH, tech, -1); F->fighters[ME].cooldown = F->fighters[ME].attack_seconds; return; }
    Fighter* a = &F->fighters[ME];
    const TechniqueDef* d = technique_def(tech);
    int hit[COMBATANT_MAX], n = 0;
    if (d->aim == TECH_AIM_AROUND) {
        for (int i = 0; i < F->fighter_count; i++) if (tech_reaches(tech, a, &F->fighters[i])) hit[n++] = i;
        effect(FX_SLASH, a->px, a->py, technique_synergy(tech) ? 2.0f : 1.0f, aim_of(a), NULL, 255, 230, 160);
        F->effects[F->effect_count - 1].special = 1;   // the tiles it reaches; FX_TECH draws the rest
        tech_event(tech, a, a, technique_synergy(tech));
    } else {
        int ti = tech_mark(tech, a);
        hit[n++] = ti;
        // The spray takes in whoever's beside them too; suppressing fire, everyone out in front.
        if (tech == TECH_SCATTER_SHOT)
            for (int i = 0; i < F->fighter_count && n < COMBATANT_MAX; i++)
                if (i != ti && up(&F->fighters[i]) && F->fighters[i].foe >= 0 &&
                    apart(&F->fighters[i], &F->fighters[ti]) <= 1.5f &&
                    los_f(a->px, a->py, F->fighters[i].px, F->fighters[i].py))
                    hit[n++] = i;
        if (tech == TECH_SUPPRESS) {
            float ax = cosf(aim_of(a)), ay = sinf(aim_of(a));
            for (int i = 0; i < F->fighter_count && n < COMBATANT_MAX; i++) {
                Fighter* o = &F->fighters[i];
                if (i == ti || !up(o) || !opposed(a, o)) continue;
                float dx = o->px - a->px, dy = o->py - a->py, dd = hypotf(dx, dy);
                if (dd < 0.1f || dd > (float)weapon_def(a->weapon)->range) continue;
                if ((dx * ax + dy * ay) / dd < SUPPRESS_COS || !los_f(a->px, a->py, o->px, o->py)) continue;
                hit[n++] = i;
            }
        }
        // A lunge: you go to them first, to a body's width short.
        if (tech == TECH_LUNGE) {
            Fighter* t = &F->fighters[ti];
            float dx = t->px - a->px, dy = t->py - a->py, dd = hypotf(dx, dy), go = 0.0f;
            while (dd > 0.01f && go + 0.1f <= dd - 0.9f) {
                float nx = a->px + dx / dd * (go + 0.1f), ny = a->py + dy / dd * (go + 0.1f);
                if (!walker_fits(nx, ny, nx, ny, body_open)) break;
                go += 0.1f;
            }
            if (dd > 0.01f) { a->px += dx / dd * go; a->py += dy / dd * go; }
            a->x = tile_of(a->px); a->y = tile_of(a->py);
        }
    }
    if (n == 0) return;
    a->fatigue -= d->cost;   // walking or not
    a->cooldown = a->attack_seconds;
    say(a, d->name, 255, 220, 120);
    aimed_at = &F->fighters[hit[0]];
    tech_blow = 1;
    for (int i = 0; i < n; i++) technique_on(tech, a, &F->fighters[hit[i]]);
    tech_blow = 0;
}

/* ---- eating ---- */

void combat_player_choose(int open) {
    if (!F->active) return;
    if (mirror) ask(COMBAT_ASK_CHOOSE, open, -1);
    Fighter* y = &F->fighters[ME];
    if (open && y->state == FIGHTER_IDLE && up(y)) { y->state = FIGHTER_CHOOSING; y->mx = y->my = 0.0f; y->run = 0; }
    else if (!open && y->state == FIGHTER_CHOOSING) y->state = FIGHTER_IDLE;
}

int combat_food_helps(Food f) {
    if (!F->active) {
        // Walking about: what you have now, against the most.
        const FoodDef* d = food_def(f);
        pools_settle();
        return (d->health  && world.player.health < stat_health_max()) ||
               (d->fatigue && pool_fatigue < (float)stat_fatigue_max()) ||
               (d->psi     && pool_psi < (float)stat_psi_max());
    }
    const Fighter* y = &F->fighters[ME];
    const FoodDef* d = food_def(f);
    return (d->health  && y->health  < y->health_max) ||
           (d->fatigue && y->fatigue < y->fatigue_max) ||
           (d->psi     && y->psi     < y->psi_max);
}

static int top_up(int* value, int max, int by) {
    int was = *value;
    *value += by;
    if (*value > max) *value = max;
    return *value - was;
}

int combat_eat_walking(Food f, char* said, int size) {
    said[0] = '\0';
    if (F->active || !combat_food_helps(f) || !food_take(f)) return 0;
    const FoodDef* d = food_def(f);
    int hp = d->health, max = stat_health_max();
    if (hp > max - world.player.health) hp = max - world.player.health;
    if (hp < 0) hp = 0;
    world.player.health += hp;
    int fat = d->fatigue ? combat_gain_fatigue(d->fatigue) : 0;
    pools_settle();
    float was = pool_psi;
    pool_psi += (float)d->psi;
    if (pool_psi > (float)stat_psi_max()) pool_psi = (float)stat_psi_max();
    int psi = (int)(pool_psi - was);
    int n = snprintf(said, (size_t)size, "%s:", d->name);
    if (hp  && n < size) n += snprintf(said + n, (size_t)(size - n), " +%d health", hp);
    if (fat && n < size) n += snprintf(said + n, (size_t)(size - n), " +%d fatigue", fat);
    if (psi && n < size) n += snprintf(said + n, (size_t)(size - n), " +%d psi", psi);
    return 1;
}

void combat_player_eat(Food f) {
    Fighter* y = &F->fighters[ME];
    // From the list (time stood still for it), or straight off a quick slot when free.
    if (!F->active || (y->state != FIGHTER_CHOOSING && !combat_player_free()) || !combat_food_helps(f)) return;
    if (mirror) { if (food_take(f)) ask(COMBAT_ASK_EAT, f, -1); return; }   // gone from your pack now; the rest is the host's
    if (!serving && !food_take(f)) return;   // a guest's: they took it from their own pack
    const FoodDef* d = food_def(f);
    int hp  = top_up(&y->health,  y->health_max,  d->health);
    int fat = top_up(&y->fatigue, y->fatigue_max, d->fatigue);
    int psi = top_up(&y->psi,     y->psi_max,     d->psi);
    char text[16];
    if (hp)  { snprintf(text, sizeof(text), "+%d", hp);         say(y, text, 120, 240, 140); }
    if (fat) { snprintf(text, sizeof(text), "+%d fatigue", fat); say(y, text, 255, 210, 110); }
    if (psi) { snprintf(text, sizeof(text), "+%d psi", psi);     say(y, text, 190, 150, 255); }
    y->state = FIGHTER_ATTACKING;   // the moment it takes
    y->busy = y->busy_full = EAT_SECONDS;
}

/* ---- moving ---- */

/* Toward its tile at `speed`; 1 when there. */
static int walk_to_tile(Fighter* f, float speed, float dt) {
    float dx = (float)f->x - f->px, dy = (float)f->y - f->py, d = hypotf(dx, dy), go = speed * dt;
    if (d <= go || d < 1e-4f) { f->px = (float)f->x; f->py = (float)f->y; return 1; }
    f->px += dx / d * go;
    f->py += dy / d * go;
    return 0;
}

// Player fighter p, far from every foe still up -- with some still up: beating them all is no getting away.
static int far_from_everyone(int p) {
    int standing = 0;
    for (int i = 0; i < F->fighter_count; i++) {
        if (F->fighters[i].foe < 0 || !up(&F->fighters[i])) continue;
        standing = 1;
        if (apart(&F->fighters[i], &F->fighters[p]) <= FLEE_DISTANCE) return 0;
    }
    return standing;
}

// The player fighter nearest fighter i, still up: who a foe goes after.
// Enraged: whoever is nearest, either side.
static int nearest_other(int i) {
    int best = -1;
    float best_d = 1e30f;
    for (int k = 0; k < F->fighter_count; k++) {
        const Fighter* p = &F->fighters[k];
        if (k == i || !up(p)) continue;
        float d = apart(p, &F->fighters[i]);
        if (d < best_d) { best_d = d; best = k; }
    }
    return best;
}

static int nearest_player(int i) {
    int best = -1;
    float best_d = 1e30f;
    for (int k = 0; k < F->fighter_count; k++) {
        const Fighter* p = &F->fighters[k];
        if (p->foe >= 0 || !up(p)) continue;
        float d = apart(p, &F->fighters[i]);
        if (d < best_d) { best_d = d; best = k; }
    }
    return best;
}

// Running about under fire is how athletics grows: a tile's worth walked.
static void walked_under_fire(Fighter* f) {
    for (int i = 0; i < F->fighter_count; i++)
        if (up(&F->fighters[i]) && opposed(f, &F->fighters[i])) {
            int was = as_player(f);
            if (threatening(&F->fighters[i]) && ++f->steps >= STEPS_FOR_ATHLETICS) {
                f->steps = 0;
                if (skill_use(SKILL_ATHLETICS)) f->attack_seconds = player_attack_seconds();
            }
            session_use(was);
            return;
        }
}

/* Nobody stands in anybody: a player too close to someone is eased out
   (a foe holds its path). */
static void keep_apart(Fighter* f) {
    for (int k = 0; k < F->fighter_count; k++) {
        Fighter* o = &F->fighters[k];
        if (o == f || !up(o) || o->gone) continue;
        float dx = f->px - o->px, dy = f->py - o->py, d = hypotf(dx, dy);
        if (d >= BODY_GAP) continue;
        if (d < 1e-3f) { dx = 1.0f; dy = 0.0f; d = 1.0f; }
        float push = (BODY_GAP - d) * (o->foe < 0 ? 0.5f : 1.0f);
        float nx = f->px + dx / d * push, ny = f->py + dy / d * push;
        if (walker_fits(nx, f->py, f->px, f->py, body_open)) f->px = nx;
        if (walker_fits(f->px, ny, f->px, f->py, body_open)) f->py = ny;
    }
}

// A player, free: goes the way they hold, running if they can.
static void player_move(int i, float dt) {
    Fighter* f = &F->fighters[i];
    f->walking = f->running = 0;
    // Walking on while a spell comes together; not mid-blow or staggered.
    if (f->stun > 0.0f || (f->state != FIGHTER_IDLE && f->state != FIGHTER_CASTING)) { keep_apart(f); return; }
    float mx = f->mx, my = f->my, len = hypotf(mx, my);
    if (len > 1.0f) { mx /= len; my /= len; len = 1.0f; }
    if (len >= 0.15f) {
        float speed = f->speed;
        int run = f->run && f->fatigue > 0;
        if (run) speed *= WALKER_SPRINT_SPEED / WALKER_SPEED;
        float was_x = f->px, was_y = f->py;
        walker_glide_point(&f->px, &f->py, mx * speed, my * speed, dt, body_open);
        float went = hypotf(f->px - was_x, f->py - was_y);
        f->walking = went > 1e-4f;
        // Running costs for the ground it covers: against a wall, nothing.
        if (run && f->walking) {
            f->running = 1;
            f->run_part += SPRINT_FATIGUE * went / (WALKER_SPRINT_SPEED * f->speed / WALKER_SPEED);
            while (f->run_part >= 1.0f && f->fatigue > 0) { f->run_part -= 1.0f; f->fatigue--; }
            if (f->fatigue <= 0) too_tired(f);
        }
        f->walked += went;
        while (f->walked >= 1.0f) { f->walked -= 1.0f; walked_under_fire(f); }
        if (!f->aiming) f->facing = combat_facing_of_angle(atan2f(my, mx));
    }
    keep_apart(f);
    if (f->aiming) f->facing = combat_facing_of_angle(f->aim);
    f->x = tile_of(f->px); f->y = tile_of(f->py);
    if (!mirror && f->walking && F->pending == COMBAT_NONE && far_from_everyone(i)) player_got_away(i, 0.2f);   // not once it is decided
}

/* ---- the foes ---- */

// Where a foe can go: the deck, and nobody of the station's in the way.
static int foe_open(int x, int y) {
    return station_map_passable(x, y) && people_at(station_map_current(), x, y) < 0;
}

// A body's width clear between two spots: the middle line and both its sides.
static int clear_wide(float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay, d = hypotf(dx, dy);
    if (d < 1e-3f) return 1;
    float ox = -dy / d * 0.3f, oy = dx / d * 0.3f;
    return los_f(ax, ay, bx, by) && los_f(ax + ox, ay + oy, bx + ox, by + oy) && los_f(ax - ox, ay - oy, bx - ox, by - oy);
}

/* Where foe f heads for, to get at (tx, ty): straight there if nothing is in
   the way, else along the way round, as far down it as it can see. */
static void plan_way(Fighter* f, float tx, float ty) {
    f->goal_x = tx; f->goal_y = ty;
    if (clear_wide(f->px, f->py, tx, ty)) return;
    int sx = tile_of(f->px), sy = tile_of(f->py), gx = tile_of(tx), gy = tile_of(ty);
    flood(sx, sy, AI_SEARCH, foe_open);
    if (gx < 0 || gy < 0 || gx >= GRID_W || gy >= GRID_H || ai_flood.dist[gy][gx] < 0) {
        // No way to them: as near as it can get.
        int best_x = sx, best_y = sy;
        float best = dist_f((float)sx, (float)sy, tx, ty);
        for (int y = sy - AI_SEARCH; y <= sy + AI_SEARCH; y++)
            for (int x = sx - AI_SEARCH; x <= sx + AI_SEARCH; x++) {
                if (x < 0 || y < 0 || x >= GRID_W || y >= GRID_H || ai_flood.dist[y][x] < 0) continue;
                float d = dist_f((float)x, (float)y, tx, ty);
                if (d < best) { best = d; best_x = x; best_y = y; }
            }
        gx = best_x; gy = best_y;
        if (ai_flood.dist[gy][gx] <= 0) { f->goal_x = f->px; f->goal_y = f->py; return; }
    }
    // The way, back from them to it; then the furthest of it in plain sight.
    static int wx[AI_SEARCH * 4 + 2], wy[AI_SEARCH * 4 + 2];
    int n = 0, x = gx, y = gy;
    while (ai_flood.dist[y][x] > 0 && n < AI_SEARCH * 4) {
        wx[n] = x; wy[n] = y; n++;
        int k = ai_flood.came[y][x];
        x -= DX[k]; y -= DY[k];
    }
    if (n == 0) return;
    int pick = n - 1;   // the first step
    for (int k = n - 1; k >= 0 && k >= n - 12; k--)
        if (clear_wide(f->px, f->py, (float)wx[k], (float)wy[k])) pick = k;
    f->goal_x = (float)wx[pick]; f->goal_y = (float)wy[pick];
}

/* Two foes don't stand in each other: eased apart, as a player is from
   them (keep_apart). */
static void foe_keep_apart(Fighter* f) {
    for (int k = 0; k < F->fighter_count; k++) {
        Fighter* o = &F->fighters[k];
        if (o == f || !up(o) || o->gone) continue;
        float dx = f->px - o->px, dy = f->py - o->py, d = hypotf(dx, dy);
        if (d >= BODY_GAP) continue;
        if (d < 1e-3f) { dx = (f - o) > 0 ? 1.0f : -1.0f; dy = 0.0f; d = 1.0f; }
        float push = (BODY_GAP - d) * 0.5f;
        float nx = f->px + dx / d * push, ny = f->py + dy / d * push;
        if (walker_fits(nx, f->py, f->px, f->py, foe_open)) f->px = nx;
        if (walker_fits(f->px, ny, f->px, f->py, foe_open)) f->py = ny;
    }
}

/* A foe, a frame: it thinks every so often, not every step, and goes
   smoothly whichever way it means to -- after you round the corners, in at
   you to strike, or (a gunman) keeping its distance and circling. */
static void foe_move(int i, float dt) {
    Fighter* f = &F->fighters[i];
    float want_x = 0.0f, want_y = 0.0f;   // the way it means to go, up to 1 long
    int yi = f->enraged > 0.0f ? nearest_other(i) : nearest_player(i);
    Fighter* you = yi >= 0 ? &F->fighters[yi] : NULL;
    int still = f->stun > 0.0f || f->calm > 0.0f || f->state == FIGHTER_WINDUP || f->state == FIGHTER_ATTACKING || !you;

    if (!still && f->afraid > 0.0f) {
        float dx = f->px - you->px, dy = f->py - you->py, d = hypotf(dx, dy);
        if (d > 1e-3f) { want_x = dx / d; want_y = dy / d; }
    } else if (!still) {
        float d = apart(f, you);
        int gun = weapon_def(f->weapon)->shape == ATTACK_SHOT;
        if (can_hit_from(f->weapon, f->px, f->py, you->px, you->py)) {
            f->facing = facing_toward_f(f->px, f->py, you->px, you->py);
            if (f->cooldown <= 0.0f) {
                f->state = FIGHTER_WINDUP;
                f->busy = f->busy_full = WINDUP_SECONDS;
                f->target = yi;
                still = 1;
            } else if (gun) {
                // Between shots: off a little if you are close, and round you.
                float dx = (you->px - f->px) / d, dy = (you->py - f->py) / d;
                float back = d < KEEP_OFF ? -1.0f : 0.0f;
                want_x = dx * back - dy * f->strafe * 0.55f;
                want_y = dy * back + dx * f->strafe * 0.55f;
            }
        } else {
            f->replan -= dt;
            float gd = dist_f(f->px, f->py, f->goal_x, f->goal_y);
            if (f->replan <= 0.0f || gd < 0.25f) {
                plan_way(f, you->px, you->py);
                f->replan = FOE_REPLAN + frand() * 0.25f;
                if (frand() < 0.3f) f->strafe = -f->strafe;
                gd = dist_f(f->px, f->py, f->goal_x, f->goal_y);
            }
            if (gd > 0.05f) { want_x = (f->goal_x - f->px) / gd; want_y = (f->goal_y - f->py) / gd; }
        }
    }

    // Up to speed, round a turn, or to a stop: never all at once.
    float k = FOE_ACCEL * dt;
    if (k > 1.0f) k = 1.0f;
    float sp = still || f->rooted > 0.0f ? 0.0f : f->speed * (f->slowed > 0.0f ? 0.5f : 1.0f);
    f->vx += (want_x * sp - f->vx) * k;
    f->vy += (want_y * sp - f->vy) * k;
    float was_x = f->px, was_y = f->py;
    walker_glide_point(&f->px, &f->py, f->vx, f->vy, dt, foe_open);
    foe_keep_apart(f);
    float went = hypotf(f->px - was_x, f->py - was_y);
    // Stopped short by a wall: its speed that way is gone.
    if (dt > 0.0f && went < hypotf(f->vx, f->vy) * dt * 0.3f) { f->vx *= 0.5f; f->vy *= 0.5f; }
    int walking = went > 0.4f * dt;
    if (walking && f->state != FIGHTER_WINDUP && f->afraid <= 0.0f && !(you && can_hit_from(f->weapon, f->px, f->py, you->px, you->py)))
        f->facing = combat_facing_of_angle(atan2f(f->vy, f->vx));
    else if (walking && f->afraid > 0.0f)
        f->facing = combat_facing_of_angle(atan2f(f->vy, f->vx));
    if (f->state == FIGHTER_IDLE || f->state == FIGHTER_MOVING) f->state = walking ? FIGHTER_MOVING : FIGHTER_IDLE;
    f->x = tile_of(f->px); f->y = tile_of(f->py);
    Foe* foe = foe_get(f->foe);
    foe->x = (short)f->x; foe->y = (short)f->y; foe->facing = f->facing;
}

/* ---- the clock ---- */

#define HURT_EVERY  0.8f   // a bleed or a burn: a point this often
#define REGEN_EVERY 0.5f   // Regenerate: a point this often

/* What spells and specials left on someone, wearing off; bleeding and
   burning hurting, Regenerate healing. */
static void statuses(int i, float dt) {
    Fighter* f = &F->fighters[i];
    if (f->slowed > 0.0f && (f->slowed -= dt) <= 0.0f) { f->slowed = 0.0f; say(f, "quick again", 170, 210, 255); }
    if (f->calm > 0.0f && (f->calm -= dt) <= 0.0f)     { f->calm = 0.0f; say(f, "stirs", 255, 170, 170); }
    if (f->enraged > 0.0f && (f->enraged -= dt) <= 0.0f) { f->enraged = 0.0f; say(f, "cools", 255, 170, 120); }
    if (f->rooted > 0.0f && (f->rooted -= dt) <= 0.0f)   { f->rooted = 0.0f; say(f, "free", 170, 220, 170); }
    if (f->held > 0.0f && (f->held -= dt) <= 0.0f)       f->held = 0.0f;
    if (f->bleeding > 0.0f || f->burning > 0.0f) {
        int both = f->bleeding > 0.0f && f->burning > 0.0f;
        if (f->bleeding > 0.0f) f->bleeding -= dt;
        if (f->burning > 0.0f)  f->burning -= dt;
        f->hurt_part += dt;
        if (f->hurt_part >= HURT_EVERY) {
            f->hurt_part -= HURT_EVERY;
            Fighter* by = f->hurt_by >= 0 && f->hurt_by < F->fighter_count ? &F->fighters[f->hurt_by] : f;
            int was = as_player(by->foe < 0 ? by : f->foe < 0 ? f : NULL);
            harm(by, f, both ? 2 : 1, 0);
            session_use(was);
        }
        if (f->bleeding <= 0.0f && f->burning <= 0.0f) f->bleeding = f->burning = f->hurt_part = 0.0f;
    }
    if (f->regen_left > 0 && up(f)) {
        f->regen_part += dt;
        while (f->regen_part >= REGEN_EVERY && f->regen_left > 0) {
            f->regen_part -= REGEN_EVERY;
            f->regen_left--;
            if (f->health < f->health_max) f->health++;
        }
    }
}

/* Poison cloud: everyone against whoever cast it, in it, hurt every so often
   till it thins out. */
#define CLOUD_REACH 1.4f
static void cloud(float dt) {
    if (F->cloud_left <= 0.0f) return;
    F->cloud_left -= dt;
    if ((F->cloud_tick += dt) < HURT_EVERY) return;
    F->cloud_tick -= HURT_EVERY;
    if (F->cloud_by < 0 || F->cloud_by >= F->fighter_count) return;
    Fighter* by = &F->fighters[F->cloud_by];
    for (int k = 0; k < F->fighter_count; k++) {
        Fighter* o = &F->fighters[k];
        if (!up(o) || !opposed(by, o) || dist_f(o->px, o->py, F->cloud_x, F->cloud_y) > CLOUD_REACH) continue;
        int was = as_player(by->foe < 0 ? by : NULL);
        harm(by, o, F->cloud_power, 0);
        session_use(was);
    }
}

int combat_cloud(float* x, float* y) {
    if (!F->active || F->cloud_left <= 0.0f) return 0;
    *x = F->cloud_x; *y = F->cloud_y;
    return 1;
}

/* Once a frame: a fight nobody playing is in any more (its player left, or
   dropped, or their part in it was never ended) is let go. Left, it holds
   its foes: drawn where the fight last had them, never noticing you (they
   are "in a fight"), and a blow at them starts nothing. A guest's fights are
   the host's to end (combat_mirror_drop). */
void combat_frame(void) {
    combat_frame_count++;
    if (mirror) return;
    for (int k = 0; k < FIGHTS; k++) {
        if (!fights[k].active) continue;
        int owned = 0;
        for (int who = 0; who < SESSION_PLAYERS && !owned; who++)
            owned = session_present(who) && *(int*)session_var_for(who, &my_fight) == k;
        if (!owned) { fights[k].active = 0; fights[k].fighter_count = 0; }
    }
}

static void mirror_update(float dt);
void combat_update(float dt) {
    if (!F->active) return;
    if (mirror) { mirror_update(dt); return; }
    // Split screen: a fight the two of you are in moves on once a frame.
    unsigned me = (unsigned)session_current();
    if (combat_frame_count && F->updated_frame == combat_frame_count && F->updated_by != me) return;
    F->updated_frame = combat_frame_count;
    F->updated_by = me;

    for (int i = 0; i < F->effect_count; ) {
        F->effects[i].age += dt;
        if (F->effects[i].age >= F->effects[i].life) {
            memmove(&F->effects[i], &F->effects[i + 1], sizeof(Effect) * (size_t)(F->effect_count - i - 1));
            F->effect_count--;
        } else i++;
    }

    if (F->pending != COMBAT_NONE) {
        F->end_delay -= dt;
        if (F->end_delay <= 0.0f) F->result = F->pending;
        return;
    }

    // Time stands still while either of you has a list open.
    for (int i = 0; i < F->fighter_count; i++)
        if (F->fighters[i].foe < 0 && F->fighters[i].state == FIGHTER_CHOOSING && up(&F->fighters[i])) return;

    cloud(dt);
    for (int i = 0; i < F->fighter_count && F->pending == COMBAT_NONE; i++) {
        Fighter* f = &F->fighters[i];
        // A shove slides someone along without them walking.
        if (f->sliding && walk_to_tile(f, SLIDE_SPEED, dt)) f->sliding = 0;
        if (!up(f)) continue;
        regen(f, dt);
        float pace = f->slowed > 0.0f ? 0.5f : 1.0f;   // slowed: everything takes twice as long
        if (f->cooldown > 0.0f) f->cooldown -= dt * pace;
        if (f->stun > 0.0f) f->stun -= dt;
        statuses(i, dt);
        if (!up(f)) continue;
        f->said_tired += dt;
        // A blow pressed a moment early goes as soon as it can, mid-step too.
        if (f->foe < 0 && f->queued && f->cooldown <= 0.0f && !busy(f)) {
            f->queued = 0;
            int was = as_player(f);
            player_strike(f);
            session_use(was);
        }
        if (f->afraid > 0.0f) {
            f->afraid -= dt;
            if (f->afraid <= 0.0f) { f->afraid = 0.0f; say(f, "steadies", 200, 150, 255); }
        }
        switch (f->state) {
            case FIGHTER_IDLE:
                if (f->foe >= 0) { if (!f->sliding) foe_move(i, dt); }
                else             player_move(i, dt);
                break;
            case FIGHTER_CHOOSING:
                break;
            case FIGHTER_MOVING:   // a foe, on its way
                if (!f->sliding) foe_move(i, dt);
                break;
            case FIGHTER_WINDUP:
                if (f->foe >= 0) foe_move(i, dt);   // planted: coming to a stop
                f->busy -= dt * pace;
                if (f->busy <= 0.0f) foe_strike(i);
                break;
            case FIGHTER_ATTACKING:
                f->busy -= dt;
                if (f->busy <= 0.0f) f->state = FIGHTER_IDLE;
                break;
            case FIGHTER_CASTING:
                if (f->foe < 0) player_move(i, dt);   // walking on while it comes together
                f->busy -= dt;
                if (f->busy <= 0.0f) {
                    if (up(f)) finish_cast(i);
                    else       f->state = FIGHTER_IDLE;
                }
                break;
        }
    }
    if (F->pending != COMBAT_NONE) return;

    // Lost with every player down; won with every foe.
    int players_up = 0;
    for (int i = 0; i < F->fighter_count; i++)
        if (F->fighters[i].foe < 0 && up(&F->fighters[i])) players_up++;
    if (players_up == 0) {
        F->pending = COMBAT_LOST;
        F->end_delay = END_DELAY;
        return;
    }
    for (int i = 0; i < F->fighter_count; i++) if (F->fighters[i].foe >= 0 && up(&F->fighters[i])) return;
    F->pending = COMBAT_WON;
    F->end_delay = END_DELAY;
}

/* ---- your controls ---- */

void combat_player_steer(float mx, float my, int run) {
    if (!F->active) return;
    Fighter* f = &F->fighters[ME];
    f->mx = mx; f->my = my;
    f->run = run;
}

/* A charged blow, let go: the weapon's most, for twice the breath. 1 if it
   went (or went to the host); 0 if it couldn't yet (still recovering). */
int combat_player_heavy(void) {
    if (!F->active || F->pending != COMBAT_NONE) return 1;
    Fighter* f = &F->fighters[ME];
    if (!up(f)) return 1;
    if (busy(f) || f->cooldown > 0.0f) return 0;
    if (f->fatigue < 2 * ATTACK_FATIGUE) { too_tired(f); return 1; }
    if (mirror) { ask(COMBAT_ASK_ATTACK, 1, -1); f->cooldown = f->attack_seconds * weapon_pace(f->weapon); return 1; }
    f->fatigue -= ATTACK_FATIGUE;   // the other half, player_strike's
    say(f, "heavy blow", 255, 200, 120);
    heavy_blow = 1;
    player_strike(f);
    heavy_blow = 0;
    return 1;
}

void combat_player_attack(void) {
    if (!F->active || F->pending != COMBAT_NONE) return;
    Fighter* f = &F->fighters[ME];
    if (!up(f)) return;
    // Just about ready: it goes as soon as it can. Walking doesn't matter.
    if (busy(f)) return;
    if (f->cooldown > 0.0f) { if (f->cooldown < 0.15f) f->queued = 1; return; }
    if (mirror) { ask(COMBAT_ASK_ATTACK, 0, -1); f->cooldown = f->attack_seconds * weapon_pace(f->weapon); return; }
    player_strike(f);
}

int combat_effect_count(void) { return F->active ? F->effect_count : 0; }
const Effect* combat_effect(int i) {
    return (i >= 0 && i < F->effect_count) ? &F->effects[i] : NULL;
}

/* ---- casting ---- */

int combat_same_fight(int who) {
    int theirs = *(int*)session_var_for(who, &my_fight);
    return my_fight >= 0 && theirs == my_fight;
}

CastCheck combat_can_cast(Ability a) {
    if (!ability_known(a)) return CAST_UNKNOWN;
    if (!ability_skilled(a)) return CAST_UNSKILLED;
    if (!combat_player_free() || F->fighters[ME].cooldown > 0.0f) return CAST_USED;
    if (F->fighters[ME].psi < ability_cost(a)) return CAST_NO_PSI;
    if ((a == ABILITY_MEND || a == ABILITY_RESTORE || a == ABILITY_REGENERATE) &&
        F->fighters[ME].health >= F->fighters[ME].health_max) return CAST_UNHURT;
    return CAST_OK;
}

// At once, the way you aim, walking or not.
void combat_player_cast(Ability a) {
    if (combat_can_cast(a) != CAST_OK) return;
    if (mirror) { ask(COMBAT_ASK_CAST, a, -1); F->fighters[ME].cooldown = F->fighters[ME].attack_seconds; return; }
    if (!ability_winds_up(a)) { combat_player_cast_now(a); return; }   // no wind-up: it goes now
    Fighter* me = &F->fighters[ME];
    me->cooldown = me->attack_seconds;
    me->ability = a;
    me->state = FIGHTER_CASTING;
    me->busy = me->busy_full = CAST_SECONDS;
    effect(FX_CHARGE, me->px, me->py, 0.0f, 0.0f, NULL, 0, 0, 0);
    F->effects[F->effect_count - 1].ability = a;
}

void combat_player_cast_now(Ability a) {
    if (combat_can_cast(a) != CAST_OK) return;
    if (mirror) { ask(COMBAT_ASK_CAST_NOW, a, -1); F->fighters[ME].cooldown = F->fighters[ME].attack_seconds; return; }
    int i = ME;
    Fighter* me = &F->fighters[i];
    me->cooldown = me->attack_seconds;
    float keep = me->aim;
    me->aim = aim_of(me);
    me->ability = a;
    finish_cast(i);
    if (me->aiming) me->aim = keep;
}

void combat_player_aim(int on, float angle) {
    if (!F->active) return;
    Fighter* f = &F->fighters[ME];
    f->aiming = on;   // a spell coming together turns with you too
    if (on) { f->aim = angle; f->facing = combat_facing_of_angle(angle); }
}

float combat_player_aim_angle(void) {
    if (!F->active) return 0.0f;
    const Fighter* f = &F->fighters[ME];
    return f->aiming ? f->aim : combat_facing_angle(f->facing);
}

/* ---- the outside's numbering: fighter 0 is you (pub, above) ---- */


const Fighter* combat_fighter(int i) { return fighter_in(i < 0 ? i : pub(i)); }
int combat_fighter_of_foe(int foe) { int i = fighter_of_foe_in(foe); return i < 0 ? i : pub(i); }

/* Split screen: each player's fight -- which, their own outcome, their
   pay -- and their fatigue and psi walking about (session.h). The fights
   are everyone's. */
SESSION_STATE(combat,
    SESSION_VAR(my_fight) SESSION_VAR(my_result) SESSION_VAR(credits_won) SESSION_VAR(pay_percent)
    SESSION_VAR(foe_health_percent) SESSION_VAR(foe_damage_percent)
    SESSION_VAR(pool_fatigue) SESSION_VAR(pool_psi) SESSION_VAR(pool_run_part) SESSION_VAR(pool_ran) SESSION_VAR(pool_tick_at))

/* ---- online (online.c) ---- */

void combat_set_mirror(int on) {
    mirror = on;
    request_count = 0;
    if (!on) return;
    memset(fights, 0, sizeof(fights));
}
int combat_mirror(void) { return mirror; }

int combat_take_request(CombatRequest* out) {
    if (request_count == 0) return 0;
    *out = requests[0];
    memmove(requests, requests + 1, sizeof(requests[0]) * (size_t)(--request_count));
    return 1;
}

// A mirror moves on: the effects age, you walk, and the others ease toward where the host has them.
static void mirror_update(float dt) {
    for (int i = 0; i < F->effect_count; ) {
        F->effects[i].age += dt;
        if (F->effects[i].age >= F->effects[i].life) {
            memmove(&F->effects[i], &F->effects[i + 1], sizeof(Effect) * (size_t)(F->effect_count - i - 1));
            F->effect_count--;
        } else i++;
    }
    int me = ME;
    if (F->pending == COMBAT_NONE && up(&F->fighters[me])) player_move(me, dt);
    if (F->fighters[me].cooldown > 0.0f) F->fighters[me].cooldown -= dt;
}

// Every mirrored fight's others, eased toward the host's latest (once a frame, from main's loop via online.c).
void combat_mirror_smooth(float dt) {
    if (!mirror) return;
    float k = dt * 18.0f;
    if (k > 1.0f) k = 1.0f;
    int mine = my_fight;
    for (int g = 0; g < FIGHTS; g++) {
        if (!fights[g].active) continue;
        for (int i = 0; i < fights[g].fighter_count; i++) {
            Fighter* f = &fights[g].fighters[i];
            if (g == mine && f->foe == -1) continue;   // yours: your own
            float tx = smooth_x[g][i], ty = smooth_y[g][i];
            if (hypotf(tx - f->px, ty - f->py) > 2.5f) { f->px = tx; f->py = ty; }   // a blink, a shove
            else { f->px += (tx - f->px) * k; f->py += (ty - f->py) * k; }
        }
    }
}

size_t combat_fight_size(void) { return sizeof(Fight); }

int combat_fight_get(int k, void* out) {
    if (k < 0 || k >= FIGHTS || !fights[k].active) return 0;
    memcpy(out, &fights[k], sizeof(Fight));
    return 1;
}

int combat_fight_map(int k) { return k >= 0 && k < FIGHTS && fights[k].active ? fights[k].map : -1; }

int combat_fight_of(int who) { return *(int*)session_var_for(who, &my_fight); }

void combat_outcome_of(int who, int* result, int* credits) {
    *result = *(CombatResult*)session_var_for(who, &my_result);
    *credits = *(int*)session_var_for(who, &credits_won);
}

/* A guest's game: fight k as the host has it now. `session_of[seat]` is each
   host seat's session here (the guest's own is 0). `mine`: this is theirs,
   with their own outcome and pay. Your own walking stays your own. */
void combat_mirror_take(int k, const void* blob, const int* session_of, int mine, int result, int credits) {
    if (k < 0 || k >= FIGHTS) return;
    Fight* g = &fights[k];
    Fight in;
    memcpy(&in, blob, sizeof(in));
    if (in.fighter_count < 0 || in.fighter_count > COMBATANT_MAX || in.effect_count < 0 || in.effect_count > EFFECT_MAX) return;
    for (int i = 0; i < in.fighter_count; i++) {
        Fighter* f = &in.fighters[i];
        if (f->foe < 0) {
            int seat = -1 - f->foe;
            f->foe = seat >= 0 && seat < SESSION_PLAYERS ? -1 - session_of[seat] : -99;
        }
    }
    // Where everyone is drawn now, held; what came in, eased toward.
    int was_active = g->active;
    for (int i = 0; i < in.fighter_count; i++) {
        smooth_x[k][i] = in.fighters[i].px;
        smooth_y[k][i] = in.fighters[i].py;
        if (was_active && i < g->fighter_count && g->fighters[i].foe == in.fighters[i].foe) {
            in.fighters[i].px = g->fighters[i].px;
            in.fighters[i].py = g->fighters[i].py;
        }
    }
    if (mine && in.serial == finished_serial) mine = 0;   // over for you here already
    /* Yours here, but not on the host's any more: you got away (or were let
       go) while the others fight on. The word that said so came in this same
       blob, where you are already out of it: take it, or you'd stand in a
       fight that no longer has you, unable to move. */
    if (!mine && my_fight == k && g->active && my_result == COMBAT_NONE) {
        CombatResult r = (CombatResult)result;
        my_result = r != COMBAT_NONE && r != COMBAT_ONGOING ? r : COMBAT_FLED;
    }
    if (mine) {
        int me = -1;
        for (int i = 0; i < in.fighter_count; i++) if (in.fighters[i].foe == -1) me = i;
        if (me >= 0 && was_active && my_fight == k) {
            const Fighter* o = NULL;
            for (int i = 0; i < g->fighter_count; i++) if (g->fighters[i].foe == -1) o = &g->fighters[i];
            if (o) {
                Fighter* f = &in.fighters[me];
                f->px = o->px; f->py = o->py; f->x = o->x; f->y = o->y;
                f->facing = o->facing;
                f->mx = o->mx; f->my = o->my; f->run = o->run;
                f->aim = o->aim; f->aiming = o->aiming;
                f->walking = o->walking; f->running = o->running;
                f->walked = o->walked; f->run_part = o->run_part;
                if (o->cooldown > f->cooldown) f->cooldown = o->cooldown;   // pressed here, not yet there
                if (o->state == FIGHTER_CHOOSING && f->state == FIGHTER_IDLE) f->state = FIGHTER_CHOOSING;
            }
        }
        my_fight = k;
        my_result = (CombatResult)result;
        credits_won = credits;
    }
    *g = in;
}

// Fight k is over on the host, or this player out of it: let it go.
void combat_mirror_drop(int k) {
    if (k < 0 || k >= FIGHTS) return;
    if (my_fight == k) return;   // yours ends through its result (combat_end)
    fights[k].active = 0;
}

// The host: a guest's own fighter where their game has them.
void combat_place_me(float x, float y, int facing) {
    if (!F->active) return;
    Fighter* f = &F->fighters[ME];
    if (!up(f)) return;
    if (f->sliding) return;   // being shoved: the host's
    float went = hypotf(x - f->px, y - f->py);
    f->px = x; f->py = y;
    f->x = tile_of(x); f->y = tile_of(y);
    if (!f->aiming) f->facing = (Facing)facing;
    f->mx = f->my = 0.0f;
    f->walking = went > 1e-3f;
    f->walked += went;
    while (f->walked >= 1.0f) { f->walked -= 1.0f; walked_under_fire(f); }
    if (f->walking && F->pending == COMBAT_NONE && far_from_everyone(ME)) player_got_away(ME, 0.2f);
}

void combat_serving(int on) { serving = on; }

/* Whoever of any fight on the current map is foe `foe`, for drawing a fight
   you aren't in. NULL if it is in none. */
const Fighter* combat_fighter_of_foe_any(int foe) {
    int map = station_map_current();
    if (my_fight >= 0 && fights[my_fight].active) {
        int i = fighter_of_foe_in(foe);
        if (i >= 0) return &F->fighters[i];
    }
    for (int g = 0; g < FIGHTS; g++) {
        if (!fights[g].active || fights[g].map != map) continue;
        for (int i = 0; i < fights[g].fighter_count; i++)
            if (fights[g].fighters[i].foe == foe && !fights[g].fighters[i].gone) return &fights[g].fighters[i];
    }
    return NULL;
}

// A guest's game: a fight to be started by the host on `foe`, opened with `then` (a COMBAT_ASK_ kind) and its arg.
void combat_ask_start(int foe, float x, float y, int facing, int then, int then_arg) {
    if (!mirror || F->active) return;
    ask(COMBAT_ASK_START, then, foe);
    CombatRequest* q = &requests[request_count - 1];
    q->arg2 = then_arg;
    q->x = x; q->y = y;
    q->facing = facing;
}

// Fatigue and psi walking about, as they are now (online.c: a guest's, for the host).
void combat_get_pools(float* fatigue, float* psi) {
    pools_settle();
    *fatigue = pool_fatigue;
    *psi = pool_psi;
}
void combat_set_pools(float fatigue, float psi) {
    if (F->active) return;   // a fight keeps its own
    pool_fatigue = fatigue;
    pool_psi = psi;
    pools_settle();
}

// Whether a fight as the host sent it has host seat `seat` in it, still fighting.
int combat_blob_holds(const void* blob, int seat) {
    Fight g;
    memcpy(&g, blob, sizeof(g));
    for (int i = 0; i < g.fighter_count && i < COMBATANT_MAX; i++)
        if (g.fighters[i].foe == -1 - seat && !g.fighters[i].gone) return 1;
    return 0;
}
