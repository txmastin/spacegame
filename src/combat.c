#include "combat.h"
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
#define ATTACK_SECONDS  0.45f   // an attack playing out
#define END_DELAY       0.9f    // let the last blow land before it is over
#define HIT_BASE_YOU 0.65f   // chance to hit at skill 0, before evasion
#define HIT_BASE_FOE 0.55f   // enemies are a little less sure of themselves
#define HIT_PER_SKILL 0.003f  // +0.3% a skill level: 92% at 90
#define FLEE_DISTANCE   12      // tiles from every foe and you got away
#define JOIN_DISTANCE   8       // other foes this close join in
#define AI_SEARCH       30      // how far a foe looks for a way to you
// A turn that ends early starts the next one this far along.
#define HELD_ATTACK     0.30f   // no attack made
#define HELD_MOVE       0.20f   // no move made

#define GRID_W 256
#define GRID_H 64

static Fighter fighters[COMBATANT_MAX];
static int     fighter_count = 0;
static int     active = 0;
static CombatResult result = COMBAT_NONE;
static CombatResult pending = COMBAT_NONE;
static float   end_delay = 0.0f;
static int     credits_won = 0;
static int     pay_percent = 100;   // what a kill pays here, against a foe's own range

static Effect effects[EFFECT_MAX];
static int    effect_count = 0;

/* ---- small helpers ---- */

static float frand(void) { return rand() / (RAND_MAX + 1.0f); }
static int   irand(int lo, int hi) { return hi <= lo ? lo : lo + rand() % (hi - lo + 1); }

static void effect(EffectKind kind, float x0, float y0, float x1, float y1,
                   const char* text, unsigned char r, unsigned char g, unsigned char b) {
    if (effect_count >= EFFECT_MAX) {
        memmove(&effects[0], &effects[1], sizeof(Effect) * (EFFECT_MAX - 1));
        effect_count--;
    }
    Effect* e = &effects[effect_count++];
    e->kind = kind;
    e->x0 = x0; e->y0 = y0; e->x1 = x1; e->y1 = y1;
    snprintf(e->text, sizeof(e->text), "%s", text ? text : "");
    e->r = r; e->g = g; e->b = b;
    e->age = 0.0f;
    e->life = kind == FX_TEXT ? 1.1f : 0.3f;
}

static void say(const Fighter* f, const char* text, unsigned char r, unsigned char g, unsigned char b) {
    effect(FX_TEXT, (float)f->x, (float)f->y, 0, 0, text, r, g, b);
}

static int up(const Fighter* f) { return f->down == DOWN_NOT; }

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
    return (fighters[a].foe < 0) != (fighters[b].foe < 0);
}

/* ---- where people can stand ---- */

static int free_tile(int x, int y) {
    int station = station_map_current();
    if (!station_map_passable(x, y)) return 0;
    if (people_at(station, x, y) >= 0 || foe_at(station, x, y) >= 0) return 0;
    if (fighter_count > 0 && fighters[0].x == x && fighters[0].y == y && up(&fighters[0])) return 0;
    return 1;
}

typedef struct {
    short       dist[GRID_H][GRID_W];
    signed char came[GRID_H][GRID_W];   // direction stepped in by
} Flood;

static Flood ai_flood;       // scratch for the foes' thinking
static Flood your_reach;     // where you can go this turn, kept until something moves
static unsigned board_version = 1, reach_version = 0;

static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };


static void moved(void) { board_version++; }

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
    if (reach_version == board_version) return;
    flood_into(&your_reach, fighters[0].x, fighters[0].y, fighters[0].moved ? 0 : fighters[0].move);
    reach_version = board_version;
}

/* ---- turns ---- */

static void end_turn(Fighter* f) {
    f->state = FIGHTER_FILLING;
    f->timer = (f->attacked ? 0.0f : HELD_ATTACK) + (f->moved ? 0.0f : HELD_MOVE);
    f->moved = f->attacked = 0;
    f->queued = -1;
    f->path_len = f->path_at = 0;
    if (f == &fighters[0]) moved();   // your reach is a new turn's
}

/* ---- starting and ending ---- */

static void add_player(int x, int y, Facing facing) {
    Fighter* f = &fighters[fighter_count++];
    memset(f, 0, sizeof(*f));
    f->foe = -1;
    f->x = f->from_x = x;
    f->y = f->from_y = y;
    f->step = 1.0f;
    f->facing = facing;
    f->health_max = stat_health_max();
    f->health = world.player.health > 0 ? world.player.health : 1;
    if (f->health > f->health_max) f->health = f->health_max;
    f->weapon = gear_weapon();
    f->skill = skill_level(weapon_def(f->weapon)->skill);
    f->protection = armor_def(gear_armor())->protection;
    f->move = gear_move_range();
    // Athletics: you recover sooner.
    f->turn_seconds = 1.9f - skill_level(SKILL_ATHLETICS) * 0.008f;
    f->timer = 0.5f;
    f->state = FIGHTER_FILLING;
    f->queued = -1;
}

static void add_foe(int index) {
    if (fighter_count >= COMBATANT_MAX) return;
    const Foe* foe = foe_get(index);
    const FoeDef* d = foe_def((FoeKind)foe->kind);
    Fighter* f = &fighters[fighter_count++];
    memset(f, 0, sizeof(*f));
    f->foe = index;
    f->x = f->from_x = foe->x;
    f->y = f->from_y = foe->y;
    f->step = 1.0f;
    f->facing = facing_toward(foe->x, foe->y, fighters[0].x, fighters[0].y);
    f->health = f->health_max = d->health;
    f->weapon = d->weapon;
    f->skill = d->skill;
    f->protection = d->protection;
    f->move = d->move;
    f->turn_seconds = d->turn_seconds;
    f->timer = frand() * 0.4f;
    f->state = FIGHTER_FILLING;
    f->queued = -1;
}

int combat_try_start(int x, int y, Facing facing) {
    if (active) return 0;
    int station = station_map_current();

    int noticed = -1;
    for (int i = 0; i < foe_count() && noticed < 0; i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station) continue;
        int sight = foe_def((FoeKind)foe->kind)->sight - (clock_is_night() ? 2 : 0);
        int dx = foe->x - x, dy = foe->y - y;
        if (dx * dx + dy * dy > sight * sight) continue;
        if (!combat_line_of_sight(foe->x, foe->y, x, y)) continue;
        noticed = i;
    }
    if (noticed < 0) return 0;

    fighter_count = 0;
    effect_count = 0;
    credits_won = 0;
    add_player(x, y, facing);

    int group = foe_get(noticed)->group;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* foe = foe_get(i);
        if (!foe->alive || foe->station != station) continue;
        int near = manhattan(foe->x, foe->y, x, y) <= JOIN_DISTANCE;
        if (foe->group != group && !near) continue;
        add_foe(i);
        say(&fighters[fighter_count - 1], "!", 255, 220, 80);
    }

    active = 1;
    moved();
    result = COMBAT_ONGOING;
    pending = COMBAT_NONE;
    return 1;
}

int combat_active(void) { return active; }
CombatResult combat_result(void) { return active ? result : COMBAT_NONE; }
int combat_credits_won(void) { return credits_won; }
void combat_set_pay_percent(int percent) { pay_percent = percent > 0 ? percent : 100; }

void combat_end(void) {
    if (!active) return;
    world.player.health = fighters[0].health > 0 ? fighters[0].health : 0;
    active = 0;
    fighter_count = 0;
    effect_count = 0;
    result = COMBAT_NONE;
}

int combat_fighter_count(void) { return active ? fighter_count : 0; }
const Fighter* combat_fighter(int i) {
    return (active && i >= 0 && i < fighter_count) ? &fighters[i] : NULL;
}

int combat_fighter_of_foe(int foe) {
    if (!active) return -1;
    for (int i = 1; i < fighter_count; i++) if (fighters[i].foe == foe) return i;
    return -1;
}

/* ---- blows ---- */

// Would a fight against this fighter teach you anything?
static int threatening(const Fighter* foe) {
    if (foe->foe < 0) return 0;
    int tier = foe_def((FoeKind)foe_get(foe->foe)->kind)->tier;
    int might = 1 + skill_level(weapon_def(gear_weapon())->skill) / 25;
    return tier >= might;
}

static float evasion(const Fighter* f) {
    if (f->foe < 0) return skill_level(SKILL_ATHLETICS) * 0.0015f;
    return 0.02f * foe_def((FoeKind)foe_get(f->foe)->kind)->tier;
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
    credits_won += irand(d->credits_min, d->credits_max) * pay_percent / 100;
}

static void strike(Fighter* a, Fighter* t) {
    const WeaponDef* w = weapon_def(a->weapon);
    float chance = (a->foe < 0 ? HIT_BASE_YOU : HIT_BASE_FOE) + a->skill * HIT_PER_SKILL - evasion(t);
    if (chance < 0.10f) chance = 0.10f;
    if (chance > 0.95f) chance = 0.95f;

    if (frand() >= chance) {
        say(t, "miss", 170, 170, 180);
        return;
    }

    int damage = irand(w->damage_min, w->damage_max) + a->skill / 30 - t->protection;
    if (damage < 1) damage = 1;
    char text[16];

    if (damage >= t->health) {
        if (t->health > 1 && holds_on(t)) {
            t->health = 1;
            say(t, "holds on", 255, 220, 80);
        } else {
            fell(t, w->knocks_out && t->foe >= 0);
            say(t, t->down == DOWN_OUT ? "KO" : "down", 255, 90, 80);
        }
    } else {
        t->health -= damage;
        snprintf(text, sizeof(text), "-%d", damage);
        say(t, text, 255, 120, 100);
    }

    // What you learn: hitting something dangerous, and wearing armor while
    // something dangerous hits you.
    if (a->foe < 0 && threatening(t)) {
        skill_use(w->skill);
        a->skill = skill_level(w->skill);
    }
    if (t->foe < 0 && gear_armor() != ARMOR_NONE && threatening(a))
        skill_use(armor_def(gear_armor())->skill);
}

static void attack(int ai, int ti) {
    Fighter* a = &fighters[ai];
    Fighter* t = &fighters[ti];
    const WeaponDef* w = weapon_def(a->weapon);

    a->facing = facing_toward(a->x, a->y, t->x, t->y);
    a->state = FIGHTER_ATTACKING;
    a->busy = ATTACK_SECONDS;

    if (w->shape == ATTACK_SWEEP) {
        // Everything in reach, all at once.
        effect(FX_SLASH, (float)a->x, (float)a->y, (float)w->range, 0, NULL, 230, 230, 255);
        for (int i = 0; i < fighter_count; i++)
            if (up(&fighters[i]) && opposed(ai, i) &&
                can_hit_from(a->weapon, a->x, a->y, fighters[i].x, fighters[i].y))
                strike(a, &fighters[i]);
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

static int far_from_everyone(void) {
    for (int i = 1; i < fighter_count; i++)
        if (up(&fighters[i]) && manhattan(fighters[i].x, fighters[i].y, fighters[0].x, fighters[0].y) <= FLEE_DISTANCE)
            return 0;
    return 1;
}

/* ---- the foes' turn ---- */

static void think(int i) {
    Fighter* f = &fighters[i];
    Fighter* you = &fighters[0];

    if (can_hit_from(f->weapon, f->x, f->y, you->x, you->y)) {
        attack(i, 0);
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
    // Close enough to get there and strike, all in this turn?
    if (best_x >= 0 && n <= f->move) f->queued = 0;
    if (n > f->move) n = f->move;
    begin_path(f, px, py, n);   // nothing to do is a wait
}

/* ---- the clock ---- */

// What comes after a walk: the attack it was for, more orders, or the end.
static void after_walk(int i) {
    Fighter* f = &fighters[i];
    f->moved = 1;
    f->path_len = f->path_at = 0;
    int t = f->queued;
    f->queued = -1;
    if (t >= 0 && t < fighter_count && up(&fighters[t]) &&
        can_hit_from(f->weapon, f->x, f->y, fighters[t].x, fighters[t].y)) {
        attack(i, t);
        return;
    }
    if (i == 0 && !f->attacked) { f->state = FIGHTER_READY; moved(); return; }
    end_turn(f);
}

static void after_attack(int i) {
    Fighter* f = &fighters[i];
    f->attacked = 1;
    if (i == 0 && !f->moved) { f->state = FIGHTER_READY; return; }
    end_turn(f);
}

void combat_update(float dt) {
    if (!active) return;

    for (int i = 0; i < effect_count; ) {
        effects[i].age += dt;
        if (effects[i].age >= effects[i].life) {
            memmove(&effects[i], &effects[i + 1], sizeof(Effect) * (size_t)(effect_count - i - 1));
            effect_count--;
        } else i++;
    }

    if (pending != COMBAT_NONE) {
        end_delay -= dt;
        if (end_delay <= 0.0f) result = pending;
        return;
    }

    // Time stands still while you choose.
    if (fighters[0].state == FIGHTER_READY && up(&fighters[0])) return;

    for (int i = 0; i < fighter_count; i++) {
        Fighter* f = &fighters[i];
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
                        if (i == 0 && far_from_everyone()) {
                            end_turn(f);
                            pending = COMBAT_FLED;
                            end_delay = 0.2f;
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

    if (!up(&fighters[0])) {
        pending = COMBAT_LOST;
        end_delay = END_DELAY;
        return;
    }
    for (int i = 1; i < fighter_count; i++) if (up(&fighters[i])) return;
    pending = COMBAT_WON;
    end_delay = END_DELAY;
}

/* ---- your orders ---- */

int combat_player_ready(void) {
    return active && pending == COMBAT_NONE && fighters[0].state == FIGHTER_READY;
}

int combat_can_reach(int x, int y) {
    if (!active) return 0;
    refresh_reach();
    if (x < 0 || y < 0 || x >= GRID_W || y >= GRID_H) return 0;
    return your_reach.dist[y][x] > 0;
}

int combat_path_to(int x, int y, int out_x[], int out_y[], int max) {
    if (!combat_can_reach(x, y)) return 0;
    return trace_in(&your_reach, x, y, out_x, out_y, max);
}

int combat_in_reach(int x, int y) {
    if (!active) return 0;
    return can_hit_from(fighters[0].weapon, fighters[0].x, fighters[0].y, x, y);
}

int combat_player_moved(void)    { return active && fighters[0].moved; }
int combat_player_attacked(void) { return active && fighters[0].attacked; }

/* The fewest steps to somewhere you could hit this fighter from, and where:
   0 from where you stand, -1 if not this turn. */
static int approach(int target, int* ax, int* ay) {
    if (!active || target <= 0 || target >= fighter_count || !up(&fighters[target])) return -1;
    if (fighters[0].attacked) return -1;
    const Fighter* you = &fighters[0];
    const Fighter* t = &fighters[target];
    if (can_hit_from(you->weapon, you->x, you->y, t->x, t->y)) { *ax = you->x; *ay = you->y; return 0; }
    if (you->moved) return -1;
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

int combat_targets(int out[], int max) {
    int n = 0, ax, ay;
    for (int i = 1; i < fighter_count && n < max; i++)
        if (approach(i, &ax, &ay) >= 0) out[n++] = i;
    return n;
}

int combat_attack_path(int target, int out_x[], int out_y[], int max) {
    int ax, ay;
    int d = approach(target, &ax, &ay);
    if (d <= 0) return d;
    return trace_in(&your_reach, ax, ay, out_x, out_y, max);
}

// Running about under fire is how athletics grows.
static void walked_under_fire(int steps) {
    if (steps < 2) return;
    for (int i = 1; i < fighter_count; i++)
        if (up(&fighters[i]) && threatening(&fighters[i])) {
            if (skill_use(SKILL_ATHLETICS))
                fighters[0].turn_seconds = 1.9f - skill_level(SKILL_ATHLETICS) * 0.008f;
            return;
        }
}

void combat_player_move(int x, int y) {
    if (!combat_player_ready() || fighters[0].moved) return;
    int px[COMBAT_PATH_MAX], py[COMBAT_PATH_MAX];
    int n = combat_path_to(x, y, px, py, COMBAT_PATH_MAX);
    if (n <= 0) return;
    walked_under_fire(n);
    fighters[0].queued = -1;
    begin_path(&fighters[0], px, py, n);
}

void combat_player_attack(int target) {
    if (!combat_player_ready()) return;
    int px[COMBAT_PATH_MAX], py[COMBAT_PATH_MAX];
    int n = combat_attack_path(target, px, py, COMBAT_PATH_MAX);
    if (n < 0) return;
    if (n == 0) { attack(0, target); return; }
    walked_under_fire(n);
    fighters[0].queued = target;
    begin_path(&fighters[0], px, py, n);
}

void combat_player_wait(void) {
    if (!combat_player_ready()) return;
    end_turn(&fighters[0]);
}

void combat_player_switch_weapon(void) {
    if (!active) return;
    gear_equip_weapon(gear_next_weapon());
    fighters[0].weapon = gear_weapon();
    fighters[0].skill = skill_level(weapon_def(fighters[0].weapon)->skill);
    fighters[0].move = gear_move_range();
    moved();
}

int combat_effect_count(void) { return active ? effect_count : 0; }
const Effect* combat_effect(int i) {
    return (i >= 0 && i < effect_count) ? &effects[i] : NULL;
}
