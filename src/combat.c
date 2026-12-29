#include "session.h"
#include "combat.h"
#include "loot.h"
#include "foe.h"
#include "skills.h"
#include "station_map.h"
#include "people.h"
#include "clock.h"
#include "world.h"
#include "job.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STEP_SECONDS    0.15f   // one tile of walking
#define ATTACK_SECONDS  0.35f   // an attack playing out
#define END_DELAY       0.6f    // let the last blow land before it is over
#define HIT_BASE_YOU 0.85f   // chance to hit at skill 0, before evasion: ~83% fresh vs a tier 3
#define HIT_BASE_FOE 0.45f   // enemies are a good deal less sure of themselves
#define HIT_PER_SKILL 0.003f  // +0.3% a skill level: 92% at 90
#define PLAYER_TURN_SECONDS 0.95f  // a new character's turn; athletics shortens it
#define FOE_TURN_SCALE      0.52f  // every foe's turn (foe.h) runs this much of its length
#define FLEE_DISTANCE   12      // tiles from every foe and you got away
#define JOIN_RADIUS     5       // tiles round you or the one who saw you: who else joins in
#define AI_SEARCH       30      // how far a foe looks for a way to you
// A turn is one thing: a walk, an attack, a cast or a wait. The next one
// starts this far along after a walk, and after a wait more.
#define HELD_ATTACK     0.30f   // no attack made
#define HELD_MOVE       0.20f   // no move made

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
    unsigned board_version;
    unsigned updated_frame, updated_by;   // moved on once a frame (combat_frame)
} Fight;

#define FIGHTS 2
static Fight fights[FIGHTS];
static Fight no_fight;          // what F is with none: nothing active in it
static int   my_fight = -1;     // the current player's, or -1
static CombatResult my_result = COMBAT_NONE;   // theirs alone: got away from a fight the other is still in
static int   credits_won = 0;   // theirs: what their kills paid, this fight
static int   pay_percent = 100;   // what a kill pays here, against a foe's own range
static int   effect_serial = 0;
static unsigned board_serial = 1;   // board versions, across fights, so a reach never matches another fight's
static unsigned combat_frame_count = 0;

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
}

static int is_robot(const Fighter* f) {
    return f->foe >= 0 && foe_is_robot((FoeKind)foe_get(f->foe)->kind);
}

// Something that happened to `t`, at the hands of `a` if anyone's.
static void event(EffectKind kind, const Fighter* t, const Fighter* a, int weapon) {
    effect(kind, (float)t->x, (float)t->y, a ? (float)a->x : (float)t->x,
           a ? (float)a->y : (float)t->y, NULL, 0, 0, 0);
    Effect* e = &F->effects[F->effect_count - 1];
    e->weapon = weapon;
    e->robot = (unsigned char)is_robot(t);
    e->ko = (unsigned char)(t->down == DOWN_OUT);
}

static void say(const Fighter* f, const char* text, unsigned char r, unsigned char g, unsigned char b) {
    effect(FX_TEXT, (float)f->x, (float)f->y, 0, 0, text, r, g, b);
}

static int up(const Fighter* f) { return f->down == DOWN_NOT && !f->gone; }

static int manhattan(int x0, int y0, int x1, int y1) {
    return abs(x1 - x0) + abs(y1 - y0);
}

static Facing facing_toward(int x0, int y0, int x1, int y1) {
    int dx = x1 - x0, dy = y1 - y0;
    if (abs(dx) > abs(dy)) return dx > 0 ? FACE_RIGHT : FACE_LEFT;
    return dy > 0 ? FACE_DOWN : FACE_UP;
}

int combat_line_of_sight(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, x = x0, y = y0;
    while (!(x == x1 && y == y1)) {
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
        if (x == x1 && y == y1) break;
        if (!station_map_passable(x, y)) return 0;
    }
    return 1;
}

// Could a fighter with this weapon at (x, y) hit someone at (tx, ty)?
static int can_hit_from(Weapon w, int x, int y, int tx, int ty) {
    const WeaponDef* d = weapon_def(w);
    if (x == tx && y == ty) return 0;
    switch (d->shape) {
        case ATTACK_JAB:
            return manhattan(x, y, tx, ty) == 1;
        case ATTACK_SWEEP:
            return manhattan(x, y, tx, ty) <= d->range && combat_line_of_sight(x, y, tx, ty);
        case ATTACK_SHOT: {
            int dx = tx - x, dy = ty - y;
            return dx * dx + dy * dy <= d->range * d->range && combat_line_of_sight(x, y, tx, ty);
        }
    }
    return 0;
}

static int opposed(int a, int b) {
    return (F->fighters[a].foe < 0) != (F->fighters[b].foe < 0);
}

/* ---- where people can stand ---- */

static int free_tile(int x, int y) {
    int station = station_map_current();
    if (!station_map_passable(x, y)) return 0;
    if (people_at(station, x, y) >= 0 || foe_at(station, x, y) >= 0) return 0;
    for (int i = 0; i < F->fighter_count; i++)   // the players stand their ground
        if (F->fighters[i].foe < 0 && F->fighters[i].x == x && F->fighters[i].y == y && up(&F->fighters[i])) return 0;
    return 1;
}

typedef struct {
    short       dist[GRID_H][GRID_W];
    signed char came[GRID_H][GRID_W];   // direction stepped in by
} Flood;

static Flood ai_flood;       // scratch for the foes' thinking
static Flood your_reach;     // where you can go this turn, kept until something moves
static unsigned reach_version = 0;

static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };


static void moved(void) { F->board_version = ++board_serial; }

// Distances from (sx, sy) over free tiles, out to `limit` steps.
static void flood_into(Flood* fl, int sx, int sy, int limit) {
    for (int y = 0; y < GRID_H; y++)
        for (int x = 0; x < GRID_W; x++) fl->dist[y][x] = -1;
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
            if (nx < 0 || ny < 0 || nx >= GRID_W || ny >= GRID_H) continue;
            if (fl->dist[ny][nx] >= 0 || !free_tile(nx, ny)) continue;
            fl->dist[ny][nx] = (short)(fl->dist[y][x] + 1);
            fl->came[ny][nx] = (signed char)k;
            qx[tail] = nx; qy[tail++] = ny;
        }
    }
}


static void flood(int sx, int sy, int limit) { flood_into(&ai_flood, sx, sy, limit); }

// The flooded path to (x, y), start excluded. Returns its length.
static int trace_in(const Flood* fl, int x, int y, int out_x[], int out_y[], int max) {
    if (x < 0 || y < 0 || x >= GRID_W || y >= GRID_H || fl->dist[y][x] < 0) return 0;
    int n = fl->dist[y][x];
    if (n > max) return 0;
    for (int i = n - 1; i >= 0; i--) {
        out_x[i] = x; out_y[i] = y;
        int k = fl->came[y][x];
        x -= DX[k]; y -= DY[k];
    }
    return n;
}

static int trace(int x, int y, int out_x[], int out_y[], int max) {
    return trace_in(&ai_flood, x, y, out_x, out_y, max);
}

static void refresh_reach(void) {
    if (reach_version == F->board_version) return;
    flood_into(&your_reach, F->fighters[ME].x, F->fighters[ME].y, F->fighters[ME].moved ? 0 : F->fighters[ME].move);
    reach_version = F->board_version;
}

/* ---- turns ---- */

static void end_turn(Fighter* f) {
    f->state = FIGHTER_FILLING;
    f->timer = (f->attacked ? 0.0f : HELD_ATTACK) + (f->moved ? 0.0f : HELD_MOVE);
    f->moved = f->attacked = 0;
    f->queued = -1;
    f->path_len = f->path_at = 0;
    if (f->foe < 0) moved();   // a player's reach is a new turn's
}

/* ---- starting and ending ---- */

static void add_player(int x, int y, Facing facing) {
    Fighter* f = &F->fighters[F->fighter_count++];
    memset(f, 0, sizeof(*f));
    f->foe = -1 - session_current();   // which player
    f->x = f->from_x = x;
    f->y = f->from_y = y;
    f->step = 1.0f;
    f->facing = facing;
    f->health_max = stat_health_max();
    f->health = world.player.health > 0 ? world.player.health : 1;
    if (f->health > f->health_max) f->health = f->health_max;
    f->weapon = gear_weapon();
    f->grade = gear_weapon_grade();
    f->skill = skill_level(weapon_def(f->weapon)->skill);
    f->protection = gear_protection();   // armor and jewelry
    f->move = gear_move_range();
    // Athletics: you recover sooner.
    f->turn_seconds = PLAYER_TURN_SECONDS - skill_level(SKILL_ATHLETICS) * 0.005f;
    f->psi = f->psi_max = stat_psi_max();   // it refilled when the last fight ended
    f->fatigue = f->fatigue_max = stat_fatigue_max();   // so did this
    f->timer = 0.5f;
    f->state = FIGHTER_FILLING;
    f->queued = -1;
}

static void add_foe(int index) {
    if (F->fighter_count >= COMBATANT_MAX) return;
    const Foe* foe = foe_get(index);
    const FoeDef* d = foe_def((FoeKind)foe->kind);
    Fighter* f = &F->fighters[F->fighter_count++];
    memset(f, 0, sizeof(*f));
    f->foe = index;
    f->x = f->from_x = foe->x;
    f->y = f->from_y = foe->y;
    f->step = 1.0f;
    f->facing = facing_toward(foe->x, foe->y, F->fighters[ME].x, F->fighters[ME].y);
    f->health = f->health_max = d->health;
    // What it carries (foe.h): a person's own pick of their kind's gear.
    Weapon w; Grade wg; Armor ar; Grade ag;
    foe_gear(index, &w, &wg, &ar, &ag);
    f->weapon = w;
    f->grade = wg;
    f->skill = d->skill;
    // Its own toughness, plus whatever its armor adds over the kind's usual.
    f->protection = d->protection + (ar != ARMOR_NONE ? gear_armor_protection(ar, ag) / 2 : 0);
    f->move = d->move;
    f->turn_seconds = d->turn_seconds * FOE_TURN_SCALE;
    f->timer = frand() * 0.4f;
    f->state = FIGHTER_FILLING;
    f->queued = -1;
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
static int join_nearby(int x, int y, Facing facing) {
    int map = station_map_current();
    for (int k = 0; k < FIGHTS; k++) {
        Fight* g = &fights[k];
        if (!g->active || g->map != map || g->pending != COMBAT_NONE || g->fighter_count >= COMBATANT_MAX) continue;
        int near = 0;
        for (int j = 0; j < g->fighter_count && !near; j++) {
            const Fighter* f = &g->fighters[j];
            if (f->gone || f->down != DOWN_NOT) continue;
            int dx = f->x - x, dy = f->y - y;
            near = dx * dx + dy * dy <= JOIN_RADIUS * JOIN_RADIUS;
        }
        if (!near) continue;
        my_fight = k;
        my_result = COMBAT_NONE;
        credits_won = 0;
        loot_clear();
        add_player(x, y, facing);
        moved();
        return 1;
    }
    return 0;
}

int combat_try_start(int x, int y, Facing facing) {
    if (F->active) return 0;
    int station = station_map_current();
    if (join_nearby(x, y, facing)) return 1;

    int noticed = -1;
    for (int i = 0; i < foe_count() && noticed < 0; i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station || foe_fighting(i)) continue;
        int sight = foe_def((FoeKind)foe->kind)->sight - (clock_is_night() ? 2 : 0);
        int dx = foe->x - x, dy = foe->y - y;
        if (dx * dx + dy * dy > sight * sight) continue;
        if (!combat_line_of_sight(foe->x, foe->y, x, y)) continue;
        noticed = i;
    }
    if (noticed < 0) return 0;

    // A fight of your own, in the first free place.
    int slot = -1;
    for (int k = 0; k < FIGHTS && slot < 0; k++) if (!fights[k].active) slot = k;
    if (slot < 0) return 0;
    my_fight = slot;
    my_result = COMBAT_NONE;
    memset(F, 0, sizeof(*F));
    F->map = station;
    F->fighter_count = 0;
    F->effect_count = 0;
    credits_won = 0;
    loot_clear();
    add_player(x, y, facing);

    /* The one who saw you, and whoever is within a few tiles of you or of
       them: the rest of their group further off doesn't know yet. */
    const Foe* seer = foe_get(noticed);
    int sx = seer->x, sy = seer->y;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station || foe_fighting(i)) continue;
        int dxp = foe->x - x, dyp = foe->y - y, dxs = foe->x - sx, dys = foe->y - sy;
        int near = dxp * dxp + dyp * dyp <= JOIN_RADIUS * JOIN_RADIUS ||
                   dxs * dxs + dys * dys <= JOIN_RADIUS * JOIN_RADIUS;
        if (i != noticed && !near) continue;
        add_foe(i);
        event(FX_NOTICE, &F->fighters[F->fighter_count - 1], NULL, -1);
    }

    F->active = 1;
    moved();
    F->result = COMBAT_ONGOING;
    F->pending = COMBAT_NONE;
    return 1;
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
    moved();
    *(CombatResult*)session_var_for(who, &my_result) = COMBAT_FLED;
}
int combat_credits_won(void) { return credits_won; }
void combat_set_pay_percent(int percent) { pay_percent = percent > 0 ? percent : 100; }

void combat_end(void) {
    if (!F->active) { my_fight = -1; my_result = COMBAT_NONE; return; }
    Fighter* me = &F->fighters[ME];
    int health = me->health > 0 ? me->health : 0;
    // Down, but the other player won it: they get you on your feet.
    if (health == 0 && my_result == COMBAT_NONE && F->result == COMBAT_WON) {
        health = stat_health_max() / 4;
        if (health < 1) health = 1;
    }
    world.player.health = health;
    // The other player still in it: only you leave.
    int others = 0;
    for (int i = 0; i < F->fighter_count; i++)
        if (&F->fighters[i] != me && F->fighters[i].foe < 0 && !F->fighters[i].gone) others++;
    if (others) {
        me->gone = 1;
        moved();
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

static float evasion(const Fighter* f) {
    if (f->foe < 0) return skill_level(SKILL_ATHLETICS) * 0.0015f;
    return 0.01f * foe_def((FoeKind)foe_get(f->foe)->kind)->tier;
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
    t->state = FIGHTER_FILLING;
    t->path_len = t->path_at = 0;
    moved();
    if (t->foe < 0) return;

    Foe* foe = foe_get(t->foe);
    const FoeDef* d = foe_def((FoeKind)foe->kind);
    foe->alive = 0;
    foe->down_day = clock_day();
    job_foe_down(t->foe);
    loot_from_foe(t->foe);   // what they leave: gear, or a machine's parts
    // A machine's worth is its parts, on the pile now; a person's, their pockets.
    if (!foe_is_robot((FoeKind)foe->kind))
        credits_won += irand(d->credits_min, d->credits_max) * pay_percent / 100;
}

// Damage landing on `t`, from `a`: the number, and going down or holding on.
static void harm(Fighter* a, Fighter* t, int damage, int knocks_out) {
    if (damage < 1) damage = 1;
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
    float hit;        // added to the chance
    float times;      // damage multiplied
    int   plus;       // then added
    int   pierce;     // armor counts for nothing
} Blow;
static const Blow PLAIN = { 0.0f, 1.0f, 0, 0 };

static int strike_with_in(Fighter* a, Fighter* t, Blow b);
/* Returns 1 if it landed. Split screen: worked out as the player it
   involves (the one striking, or else the one struck), so their skills,
   their gear, what they learn and what a kill pays are theirs. */
static int strike_with(Fighter* a, Fighter* t, Blow b) {
    const Fighter* p = a->foe < 0 ? a : t->foe < 0 ? t : NULL;
    int was = session_current();
    if (p) session_use(-1 - p->foe);
    int landed = strike_with_in(a, t, b);
    session_use(was);
    return landed;
}

static int strike_with_in(Fighter* a, Fighter* t, Blow b) {
    const WeaponDef* w = weapon_def(a->weapon);
    float chance = (a->foe < 0 ? HIT_BASE_YOU : HIT_BASE_FOE) + a->skill * HIT_PER_SKILL - evasion(t) + b.hit;
    if (chance < 0.10f) chance = 0.10f;
    if (chance > 0.95f) chance = 0.95f;

    if (frand() >= chance) {
        say(t, "miss", 170, 170, 180);
        event(FX_MISS, t, a, a->weapon);
        return 0;
    }
    event(FX_HIT, t, a, a->weapon);

    // You fight to finish it: a point more than the weapon's own, and a point
    // for every ten levels of practice. Foes' skill is in how often they land
    // it, not how hard.
    int lo, hi;
    gear_damage(a->weapon, (Grade)a->grade, &lo, &hi);   // its grade scales it
    int damage = irand(lo, hi) + (a->foe < 0 ? 1 + a->skill / 10 : 0);
    damage = (int)(damage * b.times + 0.5f) + b.plus - (b.pierce ? 0 : t->protection);
    harm(a, t, damage, w->knocks_out);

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

static void attack(int ai, int ti) {
    Fighter* a = &F->fighters[ai];
    Fighter* t = &F->fighters[ti];
    const WeaponDef* w = weapon_def(a->weapon);

    a->facing = facing_toward(a->x, a->y, t->x, t->y);
    a->state = FIGHTER_ATTACKING;
    a->busy = ATTACK_SECONDS;

    if (w->shape == ATTACK_SWEEP) {
        // Everything in reach, all at once.
        effect(FX_SLASH, (float)a->x, (float)a->y, (float)w->range, 0, NULL, 230, 230, 255);
        for (int i = 0; i < F->fighter_count; i++)
            if (up(&F->fighters[i]) && opposed(ai, i) &&
                can_hit_from(a->weapon, a->x, a->y, F->fighters[i].x, F->fighters[i].y))
                strike(a, &F->fighters[i]);
        return;
    }

    if (w->shape == ATTACK_SHOT)
        effect(FX_SHOT, (float)a->x, (float)a->y, (float)t->x, (float)t->y, NULL,
               a->weapon == WEAPON_PLASMA_RIFLE ? 140 : 255,
               a->weapon == WEAPON_PLASMA_RIFLE ? 200 : 90,
               a->weapon == WEAPON_PLASMA_RIFLE ? 255 : 90);
    else
        effect(FX_SLASH, (float)t->x, (float)t->y, 0, 0, NULL, 255, 255, 255);
    strike(a, t);
}

/* ---- psionics ---- */

static int cast_reaches(Ability ab, const Fighter* a, const Fighter* t) {
    const AbilityDef* d = ability_def(ab);
    if (d->aim == AIM_SELF) return t == a;
    if (t == a || !up(t)) return 0;
    int dx = t->x - a->x, dy = t->y - a->y;
    return dx * dx + dy * dy <= d->range * d->range && combat_line_of_sight(a->x, a->y, t->x, t->y);
}

static void cast_event(Ability ab, const Fighter* t, const Fighter* a, int landed) {
    event(FX_CAST, t, a, -1);
    Effect* e = &F->effects[F->effect_count - 1];
    e->ability = ab;
    e->landed = (unsigned char)landed;
}

/* Shoves `t` up to `tiles` straight away from `a`, along whichever axis is
   between them. Returns 1 if something stopped it short. */
static int shove(const Fighter* a, Fighter* t, int tiles) {
    int dx = t->x - a->x, dy = t->y - a->y;
    if (abs(dx) >= abs(dy)) { dx = dx > 0 ? 1 : -1; dy = 0; }
    else                    { dy = dy > 0 ? 1 : -1; dx = 0; }

    int sx = t->x, sy = t->y, went = 0;
    while (went < tiles && free_tile(t->x + dx, t->y + dy)) {
        t->x += dx; t->y += dy;
        went++;
    }
    if (went > 0) {
        // Slides there; whatever walk it was on is over.
        t->from_x = sx; t->from_y = sy;
        t->step = 0.0f;
        if (t->state == FIGHTER_MOVING) end_turn(t);
        t->path_len = t->path_at = 0;
        if (t->foe >= 0) { Foe* foe = foe_get(t->foe); foe->x = (short)t->x; foe->y = (short)t->y; }
        moved();
    }
    return went < tiles;
}

static void cast(int ti, Ability ab) {
    Fighter* a = &F->fighters[ME];
    Fighter* t = &F->fighters[ti];
    const AbilityDef* d = ability_def(ab);
    int cost = ability_cost(ab);
    // Only something that can still hurt you teaches you anything.
    int teaches = 0;
    if (d->aim == AIM_SELF) {
        for (int i = 0; i < F->fighter_count; i++)
            if (up(&F->fighters[i]) && threatening_for(&F->fighters[i], d->skill)) teaches = 1;
    } else {
        teaches = threatening_for(t, d->skill);
        a->facing = facing_toward(a->x, a->y, t->x, t->y);
    }
    a->state = FIGHTER_ATTACKING;
    a->busy = ATTACK_SECONDS;

    if (frand() < ability_fizzle_chance(ab)) {
        a->psi -= (cost + 1) / 2;
        say(a, "fizzle", 170, 170, 200);
        event(FX_FIZZLE, a, NULL, -1);
        return;
    }
    a->psi -= cost;
    int power = ability_roll(ab);
    int landed = 1;

    switch (ab) {
        case ABILITY_SPARK:
        case ABILITY_FIREBOLT: {
            float chance = 0.75f + skill_level(d->skill) * 0.002f - evasion(t);
            if (chance < 0.20f) chance = 0.20f;
            if (chance > 0.97f) chance = 0.97f;
            landed = frand() < chance;
            cast_event(ab, t, a, landed);
            // Fire and current go round armor more than through it.
            if (landed) harm(a, t, power - t->protection / 2, 0);
            else        say(t, "miss", 170, 170, 180);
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
                t->afraid = power;
                say(t, "afraid", 200, 150, 255);
            } else {
                say(t, "unafraid", 170, 170, 180);
            }
            break;
        case ABILITY_PUSH: {
            cast_event(ab, t, a, 1);
            if (shove(a, t, 2)) {
                event(FX_SLAM, t, a, -1);
                harm(a, t, power - t->protection / 2, 0);
            }
            break;
        }
        default: break;
    }
    if (landed && teaches) skill_use(d->skill);
}

/* ---- special attacks ---- */

// Whether technique `tech`, used by `a`, would reach `t`.
static int tech_reaches(Technique tech, const Fighter* a, const Fighter* t) {
    if (t == a || !up(t) || (t->foe < 0) == (a->foe < 0)) return 0;
    switch (technique_def(tech)->aim) {
        case TECH_AIM_CLOSE:
            return manhattan(a->x, a->y, t->x, t->y) == 1;
        case TECH_AIM_REACH:
            return can_hit_from(a->weapon, a->x, a->y, t->x, t->y);
        case TECH_AIM_AROUND:
            if (technique_synergy(tech))
                return manhattan(a->x, a->y, t->x, t->y) <= 2 && combat_line_of_sight(a->x, a->y, t->x, t->y);
            return abs(t->x - a->x) <= 1 && abs(t->y - a->y) <= 1;
    }
    return 0;
}

static int tech_targets_in(Technique tech, int out[], int max) {
    if (!F->active) return 0;
    int n = 0;
    for (int i = 0; i < F->fighter_count && n < max; i++)
        if (tech_reaches(tech, &F->fighters[ME], &F->fighters[i])) out[n++] = i;
    return n;
}

int combat_in_tech_reach(Technique tech, int x, int y) {
    if (!F->active) return 0;
    Fighter probe = F->fighters[ME];
    probe.foe = 0;   // anyone standing there would be a foe
    probe.x = x; probe.y = y;
    probe.down = DOWN_NOT;
    if (x == F->fighters[ME].x && y == F->fighters[ME].y) return 0;
    return tech_reaches(tech, &F->fighters[ME], &probe);
}

TechCheck combat_can_use(Technique tech) {
    if (!technique_known(tech)) return TECH_UNKNOWN;
    if (!combat_player_ready()) return TECH_NOT_NOW;
    if (technique_def(tech)->needs_synergy && !technique_synergy(tech)) return TECH_NO_GUN;
    if (F->fighters[ME].fatigue < technique_def(tech)->cost) return TECH_TIRED;
    int t[COMBATANT_MAX];
    if (tech_targets_in(tech, t, COMBATANT_MAX) == 0) return TECH_NO_TARGET;
    return TECH_OK;
}

// Knocked back to the start of their turn.
static void stagger(Fighter* t, const char* word) {
    if (!up(t)) return;
    if (t->state == FIGHTER_FILLING) t->timer = 0.0f;
    say(t, word, 255, 200, 90);
}

static const Fighter* aimed_at;   // the one picked, for scatter shot

static void technique_on(Technique tech, Fighter* a, Fighter* t) {
    int with = technique_synergy(tech);
    if (weapon_def(a->weapon)->shape == ATTACK_SHOT && tech != TECH_LEG_SWEEP && tech != TECH_OVERHEAD_SLAM &&
        tech != TECH_BACKSTAB)
        effect(FX_SHOT, (float)a->x, (float)a->y, (float)t->x, (float)t->y, NULL, 255, 200, 90);
    else
        effect(FX_SLASH, (float)t->x, (float)t->y, 0, 0, NULL, 255, 230, 160);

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
            int behind = t->facing != facing_toward(t->x, t->y, a->x, a->y);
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
        default: break;
    }
}

static void player_technique_in(Technique tech, int ti) {
    if (combat_can_use(tech) != TECH_OK) return;
    Fighter* a = &F->fighters[ME];
    const TechniqueDef* d = technique_def(tech);
    int hit[COMBATANT_MAX], n = 0;
    if (d->aim == TECH_AIM_AROUND) {
        n = tech_targets_in(tech, hit, COMBATANT_MAX);
        effect(FX_SLASH, (float)a->x, (float)a->y, technique_synergy(tech) ? 2.0f : 1.0f, 0, NULL, 255, 230, 160);
    } else {
        if (ti < 0 || ti >= F->fighter_count || !tech_reaches(tech, a, &F->fighters[ti])) return;
        hit[n++] = ti;
        a->facing = facing_toward(a->x, a->y, F->fighters[ti].x, F->fighters[ti].y);
        // The spray takes in whoever's beside them too.
        if (tech == TECH_SCATTER_SHOT)
            for (int i = 0; i < F->fighter_count && n < COMBATANT_MAX; i++)
                if (i != ti && up(&F->fighters[i]) && F->fighters[i].foe >= 0 &&
                    abs(F->fighters[i].x - F->fighters[ti].x) <= 1 && abs(F->fighters[i].y - F->fighters[ti].y) <= 1 &&
                    combat_line_of_sight(a->x, a->y, F->fighters[i].x, F->fighters[i].y))
                    hit[n++] = i;
    }
    a->fatigue -= d->cost;
    a->queued = -1;
    a->state = FIGHTER_ATTACKING;
    a->busy = ATTACK_SECONDS;
    say(a, d->name, 255, 220, 120);
    aimed_at = &F->fighters[hit[0]];
    for (int i = 0; i < n; i++) technique_on(tech, a, &F->fighters[hit[i]]);
}

int combat_food_helps(Food f) {
    if (!F->active) return 0;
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

void combat_player_eat(Food f) {
    if (!combat_player_ready() || !combat_food_helps(f) || !food_take(f)) return;
    Fighter* y = &F->fighters[ME];
    const FoodDef* d = food_def(f);
    int hp  = top_up(&y->health,  y->health_max,  d->health);
    int fat = top_up(&y->fatigue, y->fatigue_max, d->fatigue);
    int psi = top_up(&y->psi,     y->psi_max,     d->psi);
    char text[16];
    if (hp)  { snprintf(text, sizeof(text), "+%d", hp);         say(y, text, 120, 240, 140); }
    if (fat) { snprintf(text, sizeof(text), "+%d fatigue", fat); say(y, text, 255, 210, 110); }
    if (psi) { snprintf(text, sizeof(text), "+%d psi", psi);     say(y, text, 190, 150, 255); }
    y->queued = -1;
    y->state = FIGHTER_ATTACKING;   // the moment it takes; then the turn is over
    y->busy = ATTACK_SECONDS;
}

int combat_player_fatigue(void)     { return F->active ? F->fighters[ME].fatigue : stat_fatigue_max(); }
int combat_player_fatigue_max(void) { return F->active ? F->fighters[ME].fatigue_max : stat_fatigue_max(); }

/* ---- moving ---- */

static void begin_path(Fighter* f, const int px[], const int py[], int n) {
    if (n <= 0) { end_turn(f); return; }
    if (n > COMBAT_PATH_MAX) n = COMBAT_PATH_MAX;
    memcpy(f->path_x, px, sizeof(int) * (size_t)n);
    memcpy(f->path_y, py, sizeof(int) * (size_t)n);
    f->path_len = n;
    f->path_at = 0;
    f->step = 1.0f;          // the next update commits the first tile
    f->state = FIGHTER_MOVING;
}

// Steps onto the next tile of the path. Returns 0 when there is no next one.
static int next_step(Fighter* f) {
    if (f->path_at >= f->path_len) return 0;
    int nx = f->path_x[f->path_at], ny = f->path_y[f->path_at];
    if (!free_tile(nx, ny)) return 0;     // someone got there first
    f->from_x = f->x; f->from_y = f->y;
    f->facing = facing_toward(f->x, f->y, nx, ny);
    f->x = nx; f->y = ny;
    f->step = 0.0f;
    f->path_at++;
    moved();
    if (f->foe >= 0) {
        Foe* foe = foe_get(f->foe);
        foe->x = (short)nx; foe->y = (short)ny; foe->facing = f->facing;
    }
    return 1;
}

// Player fighter p, far from every foe still up.
static int far_from_everyone(int p) {
    for (int i = 0; i < F->fighter_count; i++)
        if (F->fighters[i].foe >= 0 && up(&F->fighters[i]) &&
            manhattan(F->fighters[i].x, F->fighters[i].y, F->fighters[p].x, F->fighters[p].y) <= FLEE_DISTANCE)
            return 0;
    return 1;
}

// The player fighter nearest fighter i, still up: who a foe goes after.
static int nearest_player(int i) {
    int best = -1, best_d = 1 << 30;
    for (int k = 0; k < F->fighter_count; k++) {
        const Fighter* p = &F->fighters[k];
        if (p->foe >= 0 || !up(p)) continue;
        int d = manhattan(p->x, p->y, F->fighters[i].x, F->fighters[i].y);
        if (d < best_d) { best_d = d; best = k; }
    }
    return best;
}

/* ---- the foes' turn ---- */

// Afraid: as far from you as this turn's move will go, and no attack.
static void player_got_away(int p, float delay);
static void run_away(int i) {
    Fighter* f = &F->fighters[i];
    int yi = nearest_player(i);
    const Fighter* you = &F->fighters[yi >= 0 ? yi : 0];
    f->afraid--;
    f->queued = -1;
    flood(f->x, f->y, f->move);
    int best_x = -1, best_y = -1, best_far = manhattan(f->x, f->y, you->x, you->y);
    for (int y = 0; y < GRID_H; y++)
        for (int x = 0; x < GRID_W; x++) {
            int d = ai_flood.dist[y][x];
            if (d <= 0 || d > f->move) continue;
            int far = manhattan(x, y, you->x, you->y);
            if (far > best_far) { best_far = far; best_x = x; best_y = y; }
        }
    int px[AI_SEARCH], py[AI_SEARCH], n = 0;
    if (best_x >= 0) n = trace(best_x, best_y, px, py, AI_SEARCH);
    if (n > f->move) n = f->move;
    if (f->afraid == 0) say(f, "steadies", 200, 150, 255);
    begin_path(f, px, py, n);   // cornered: it cowers where it is
}

static void think(int i) {
    Fighter* f = &F->fighters[i];
    int yi = nearest_player(i);
    if (yi < 0) { end_turn(f); return; }
    Fighter* you = &F->fighters[yi];

    if (f->afraid > 0) { run_away(i); return; }

    if (can_hit_from(f->weapon, f->x, f->y, you->x, you->y)) {
        attack(i, yi);
        return;
    }
    f->queued = -1;

    // Somewhere it could hit you from, as few steps away as possible.
    flood(f->x, f->y, AI_SEARCH);
    int best_x = -1, best_y = -1, best_d = 1 << 30, best_near = 1 << 30;
    int fallback_x = -1, fallback_y = -1, fallback_near = manhattan(f->x, f->y, you->x, you->y);
    for (int y = 0; y < GRID_H; y++)
        for (int x = 0; x < GRID_W; x++) {
            int d = ai_flood.dist[y][x];
            if (d <= 0) continue;
            int near = manhattan(x, y, you->x, you->y);
            if (can_hit_from(f->weapon, x, y, you->x, you->y)) {
                if (d < best_d || (d == best_d && near < best_near)) {
                    best_d = d; best_near = near; best_x = x; best_y = y;
                }
            } else if (d <= f->move && near < fallback_near) {
                fallback_near = near; fallback_x = x; fallback_y = y;
            }
        }

    int px[AI_SEARCH], py[AI_SEARCH], n = 0;
    if (best_x >= 0)          n = trace(best_x, best_y, px, py, AI_SEARCH);
    else if (fallback_x >= 0) n = trace(fallback_x, fallback_y, px, py, AI_SEARCH);
    if (n > f->move) n = f->move;
    begin_path(f, px, py, n);   // nothing to do is a wait
}

/* ---- the clock ---- */

// A walk or an attack is the whole turn.
static void after_walk(int i) {
    Fighter* f = &F->fighters[i];
    f->moved = 1;
    f->path_len = f->path_at = 0;
    end_turn(f);
}

static void after_attack(int i) {
    F->fighters[i].attacked = 1;
    end_turn(&F->fighters[i]);
}

void combat_frame(void) { combat_frame_count++; }

void combat_update(float dt) {
    if (!F->active) return;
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

    // Time stands still while you choose (either of you, in a fight together).
    for (int i = 0; i < F->fighter_count; i++)
        if (F->fighters[i].foe < 0 && F->fighters[i].state == FIGHTER_READY && up(&F->fighters[i])) return;

    for (int i = 0; i < F->fighter_count; i++) {
        Fighter* f = &F->fighters[i];
        // A shove slides someone along without them walking.
        if (f->state != FIGHTER_MOVING && f->step < 1.0f) {
            f->step += dt / STEP_SECONDS;
            if (f->step > 1.0f) f->step = 1.0f;
        }
        if (!up(f)) continue;
        switch (f->state) {
            case FIGHTER_FILLING:
                f->timer += dt / f->turn_seconds;
                if (f->timer >= 1.0f) {
                    f->timer = 1.0f;
                    f->state = FIGHTER_READY;
                    if (f->foe >= 0) think(i);
                }
                break;
            case FIGHTER_READY:
                break;   // you, deciding
            case FIGHTER_MOVING:
                f->step += dt / STEP_SECONDS;
                if (f->step >= 1.0f) {
                    f->step = 1.0f;
                    if (!next_step(f)) {
                        if (f->foe < 0 && far_from_everyone(i)) {
                            end_turn(f);
                            player_got_away(i, 0.2f);
                        } else {
                            after_walk(i);
                        }
                    }
                }
                break;
            case FIGHTER_ATTACKING:
                f->busy -= dt;
                if (f->busy <= 0.0f) after_attack(i);
                break;
        }
    }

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

/* ---- your orders ---- */

int combat_player_ready(void) {
    return F->active && F->pending == COMBAT_NONE && F->fighters[ME].state == FIGHTER_READY;
}

int combat_can_reach(int x, int y) {
    if (!F->active) return 0;
    refresh_reach();
    if (x < 0 || y < 0 || x >= GRID_W || y >= GRID_H) return 0;
    return your_reach.dist[y][x] > 0;
}

int combat_path_to(int x, int y, int out_x[], int out_y[], int max) {
    if (!combat_can_reach(x, y)) return 0;
    return trace_in(&your_reach, x, y, out_x, out_y, max);
}

int combat_in_reach(int x, int y) {
    if (!F->active) return 0;
    return can_hit_from(F->fighters[ME].weapon, F->fighters[ME].x, F->fighters[ME].y, x, y);
}

int combat_player_moved(void)    { return F->active && F->fighters[ME].moved; }
int combat_player_attacked(void) { return F->active && F->fighters[ME].attacked; }

/* Whether you can hit this fighter from where you stand: 0 if so, and
   where (your own tile), -1 if not. A turn is one thing, so no walking into
   reach and striking; the rest is kept for if that comes back. */
static int approach(int target, int* ax, int* ay) {
    if (!F->active || target < 0 || target >= F->fighter_count || !up(&F->fighters[target]) ||
        F->fighters[target].foe < 0) return -1;
    if (F->fighters[ME].attacked) return -1;
    const Fighter* you = &F->fighters[ME];
    const Fighter* t = &F->fighters[target];
    if (can_hit_from(you->weapon, you->x, you->y, t->x, t->y)) { *ax = you->x; *ay = you->y; return 0; }
    if (1) return -1;
    refresh_reach();
    int best = -1;
    for (int y = you->y - you->move; y <= you->y + you->move; y++)
        for (int x = you->x - you->move; x <= you->x + you->move; x++) {
            if (x < 0 || y < 0 || x >= GRID_W || y >= GRID_H) continue;
            int d = your_reach.dist[y][x];
            if (d <= 0 || (best >= 0 && d >= best)) continue;
            if (!can_hit_from(you->weapon, x, y, t->x, t->y)) continue;
            best = d; *ax = x; *ay = y;
        }
    return best;
}

static int targets_in(int out[], int max) {
    int n = 0, ax, ay;
    for (int i = 0; i < F->fighter_count && n < max; i++)
        if (approach(i, &ax, &ay) >= 0) out[n++] = i;
    return n;
}

static int attack_path_in(int target, int out_x[], int out_y[], int max) {
    int ax, ay;
    int d = approach(target, &ax, &ay);
    if (d <= 0) return d;
    return trace_in(&your_reach, ax, ay, out_x, out_y, max);
}

// Running about under fire is how athletics grows.
static void walked_under_fire(int steps) {
    if (steps < 2) return;
    for (int i = 0; i < F->fighter_count; i++)
        if (up(&F->fighters[i]) && threatening(&F->fighters[i])) {
            if (skill_use(SKILL_ATHLETICS))
                F->fighters[ME].turn_seconds = PLAYER_TURN_SECONDS - skill_level(SKILL_ATHLETICS) * 0.005f;
            return;
        }
}

void combat_player_move(int x, int y) {
    if (!combat_player_ready() || F->fighters[ME].moved) return;
    int px[COMBAT_PATH_MAX], py[COMBAT_PATH_MAX];
    int n = combat_path_to(x, y, px, py, COMBAT_PATH_MAX);
    if (n <= 0) return;
    walked_under_fire(n);
    F->fighters[ME].queued = -1;
    begin_path(&F->fighters[ME], px, py, n);
}

static void player_attack_in(int target) {
    if (!combat_player_ready()) return;
    int px[COMBAT_PATH_MAX], py[COMBAT_PATH_MAX];
    int n = attack_path_in(target, px, py, COMBAT_PATH_MAX);
    if (n < 0) return;
    if (n == 0) { attack(ME, target); return; }
    walked_under_fire(n);
    F->fighters[ME].queued = target;
    begin_path(&F->fighters[ME], px, py, n);
}

/* Who stops you running: anyone close, or anyone with a gun who has you in
   their sights where they stand. */
static int pins_you(const Fighter* f) {
    const Fighter* you = &F->fighters[ME];
    if (!up(f) || f->foe < 0) return 0;
    if (manhattan(f->x, f->y, you->x, you->y) < RUN_DISTANCE) return 1;
    return weapon_def(f->weapon)->shape == ATTACK_SHOT && can_hit_from(f->weapon, f->x, f->y, you->x, you->y);
}

int combat_player_can_run(void) {
    if (!combat_player_ready()) return 0;
    for (int i = 0; i < F->fighter_count; i++)
        if (pins_you(&F->fighters[i])) return 0;
    return 1;
}

int combat_player_run_blocker(void) {
    for (int i = 0; i < F->fighter_count; i++) {
        if (!pins_you(&F->fighters[i])) continue;
        return manhattan(F->fighters[i].x, F->fighters[i].y, F->fighters[ME].x, F->fighters[ME].y) < RUN_DISTANCE ? 1 : 2;
    }
    return 0;
}

void combat_player_run(void) {
    if (!combat_player_can_run()) return;
    end_turn(&F->fighters[ME]);
    player_got_away(ME, 0.2f);
}

void combat_player_wait(void) {
    if (!combat_player_ready()) return;
    end_turn(&F->fighters[ME]);
}

void combat_player_switch_weapon(void) {
    if (!F->active) return;
    gear_equip_weapon(gear_next_weapon());
    F->fighters[ME].weapon = gear_weapon();
    F->fighters[ME].grade = gear_weapon_grade();
    F->fighters[ME].skill = skill_level(weapon_def(F->fighters[ME].weapon)->skill);
    F->fighters[ME].move = gear_move_range();
    moved();
}

int combat_effect_count(void) { return F->active ? F->effect_count : 0; }
const Effect* combat_effect(int i) {
    return (i >= 0 && i < F->effect_count) ? &F->effects[i] : NULL;
}

/* ---- casting ---- */

int combat_player_psi(void)     { return F->active ? F->fighters[ME].psi : stat_psi_max(); }
int combat_player_psi_max(void) { return F->active ? F->fighters[ME].psi_max : stat_psi_max(); }

static int cast_targets_in(Ability a, int out[], int max) {
    if (!F->active) return 0;
    int n = 0;
    for (int i = 0; i < F->fighter_count && n < max; i++)
        if ((i == ME || opposed(ME, i)) && cast_reaches(a, &F->fighters[ME], &F->fighters[i])) out[n++] = i;
    return n;
}

int combat_in_cast_range(Ability a, int x, int y) {
    if (!F->active || ability_def(a)->aim == AIM_SELF) return 0;
    const Fighter* you = &F->fighters[ME];
    int dx = x - you->x, dy = y - you->y, r = ability_def(a)->range;
    if (dx == 0 && dy == 0) return 0;
    return dx * dx + dy * dy <= r * r && combat_line_of_sight(you->x, you->y, x, y);
}

CastCheck combat_can_cast(Ability a) {
    if (!ability_known(a)) return CAST_UNKNOWN;
    if (!combat_player_ready() || F->fighters[ME].attacked) return CAST_USED;
    if (F->fighters[ME].psi < ability_cost(a)) return CAST_NO_PSI;
    if (a == ABILITY_MEND && F->fighters[ME].health >= F->fighters[ME].health_max) return CAST_UNHURT;
    int t[COMBATANT_MAX];
    if (cast_targets_in(a, t, COMBATANT_MAX) == 0) return CAST_NO_TARGET;
    return CAST_OK;
}

static void player_cast_in(Ability a, int target) {
    if (combat_can_cast(a) != CAST_OK) return;
    if (target < 0 || target >= F->fighter_count || !cast_reaches(a, &F->fighters[ME], &F->fighters[target])) return;
    F->fighters[ME].queued = -1;
    cast(target, a);
}

/* ---- the outside's numbering: fighter 0 is you (pub, above) ---- */

static void pub_all(int out[], int n) { for (int k = 0; k < n; k++) out[k] = pub(out[k]); }

const Fighter* combat_fighter(int i) { return fighter_in(i < 0 ? i : pub(i)); }
int combat_fighter_of_foe(int foe) { int i = fighter_of_foe_in(foe); return i < 0 ? i : pub(i); }
int combat_tech_targets(Technique tech, int out[], int max) {
    int n = tech_targets_in(tech, out, max); pub_all(out, n); return n;
}
void combat_player_technique(Technique tech, int ti) { player_technique_in(tech, ti < 0 ? ti : pub(ti)); }
int combat_targets(int out[], int max) { int n = targets_in(out, max); pub_all(out, n); return n; }
int combat_attack_path(int target, int out_x[], int out_y[], int max) {
    return attack_path_in(target < 0 ? target : pub(target), out_x, out_y, max);
}
void combat_player_attack(int target) { player_attack_in(target < 0 ? target : pub(target)); }
int combat_cast_targets(Ability a, int out[], int max) {
    int n = cast_targets_in(a, out, max); pub_all(out, n); return n;
}
void combat_player_cast(Ability a, int target) { player_cast_in(a, target < 0 ? target : pub(target)); }

/* Split screen: each player's fight -- which, their own outcome, their
   pay -- and where they can walk this turn (session.h). The fights are
   everyone's. */
SESSION_STATE(combat,
    SESSION_VAR(my_fight) SESSION_VAR(my_result) SESSION_VAR(credits_won) SESSION_VAR(pay_percent)
    SESSION_VAR(your_reach) SESSION_VAR(reach_version))
