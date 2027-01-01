#include "session.h"
#include "lock.h"
#include "vec3.h"
#include "station.h"
#include "traffic.h"
#include "npc.h"

#include <math.h>

static LockKind kind = LOCK_NONE;
static int locked = -1;
static Vec3 last;   // where it was last frame: a slot reused shows as a jump

/* Civilians: prospectors first, then traffic after them, in one count. */
static const NpcMiner* prospectors = NULL;
static int prospector_count = 0;

void lock_set_prospectors(const NpcMiner* miners, int count) {
    prospectors = miners;
    prospector_count = count;
}

static int civilian_count(void) { return prospector_count; }

// Civilian `i`: there to lock (alive, out in space), where, and how it moves.
static int civilian(int i, Vec3* at, Vec3* vel) {
    if (!prospectors || i < 0 || i >= prospector_count || !prospectors[i].alive) return 0;
    const NpcMiner* m = &prospectors[i];
    if (at) *at = v3(m->x, m->y, m->z);
    if (vel) *vel = v3(m->vx, m->vy, m->vz);
    return 1;
}

const char* lock_civilian(void) {
    if (kind != LOCK_CIVILIAN || !civilian(locked, NULL, NULL)) return NULL;
    // The traffic follows the prospectors in the list (space_mode.c's CIVILIANS).
    if (locked >= NPC_MAX_MINERS) {
        const TrafficShip* t = traffic_get(locked - NPC_MAX_MINERS);
        if (t && t->what) return t->what;
    }
    return "Prospector";
}

void lock_clear(void) { kind = LOCK_NONE; locked = -1; }
static int player_seen = 0;   // the player locked has been out there since: gone again, it lets go
void lock_set_player(int who) { kind = LOCK_PLAYER; locked = who; player_seen = 0; }

/* The other players' ships (session.h's numbering in `who`): shared, set
   by space mode for whoever is about to pick or draw. */
#define LOCK_OTHERS 4
static const PlayerShip* others[LOCK_OTHERS];
static int other_who[LOCK_OTHERS], other_count = 0, others_hostile = 0;

void lock_set_others(const PlayerShip* const ships[], const int who[], int count, int hostile) {
    if (count > LOCK_OTHERS) count = LOCK_OTHERS;
    other_count = count < 0 ? 0 : count;
    for (int i = 0; i < other_count; i++) { others[i] = ships[i]; other_who[i] = who[i]; }
    others_hostile = hostile;
}

// Player `who`'s ship, out there and whole, or NULL.
static const PlayerShip* other_ship(int who) {
    for (int i = 0; i < other_count; i++)
        if (other_who[i] == who && !others[i]->destroyed) return others[i];
    return NULL;
}
static Vec3 ship_at(const PlayerShip* s) { return v3(s->x + s->width / 2.0f, s->y + s->height / 2.0f, s->z); }

int lock_player(void) { return kind == LOCK_PLAYER && other_ship(locked) ? locked : -1; }
int lock_player_hostile(void) { return others_hostile; }

static Vec3 rock_at(const Asteroid* a) { return v3(a->x, a->y, a->z); }
static Vec3 enemy_at(const Enemy* e)   { return v3(e->x, e->y, e->z); }
static Vec3 station_at(int i)          { return v3(station_x(i), station_y(i), 0.0f); }   // ports hang at height 0

/* How far off the line of the guns a thing sits, as an angle, less the angle
   its own size takes up: so a big rock is as easy to pick as a small ship. */
static float off_line(Vec3 eye, Vec3 fwd, Vec3 at, float radius, float* dist) {
    Vec3 d = v3sub(at, eye);
    float len = v3len(d);
    *dist = len;
    if (len < 1.0f) return 0.0f;
    float c = v3dot(d, fwd) / len;
    if (c <= 0.0f) return 10.0f;   // behind
    return acosf(c > 1.0f ? 1.0f : c) - atanf(radius / len);
}

void lock_pick(const PlayerShip* p, const Asteroid rocks[], int rock_count,
               const Enemy enemies[], int enemy_count) {
    Vec3 eye = v3(p->x + p->width / 2.0f, p->y + p->height / 2.0f, p->z);
    LockKind best_kind = LOCK_NONE;
    int best = -1;
    float best_score = 1e9f;
    for (int i = 0; i < enemy_count; i++) {
        const Enemy* e = &enemies[i];
        if (!e->alive) continue;
        float dist, off = off_line(eye, p->fwd, enemy_at(e), 30.0f, &dist);
        if (dist > LOCK_RANGE || off > 0.22f) continue;   // about 12 degrees
        float score = off - 0.06f;                          // ships first, on a near tie
        if (score < best_score) { best_score = score; best = i; best_kind = LOCK_ENEMY; }
    }
    // Civilian ships, as easy to pick as a pirate.
    for (int i = 0; i < civilian_count(); i++) {
        Vec3 at;
        if (!civilian(i, &at, NULL)) continue;
        float dist, off = off_line(eye, p->fwd, at, 30.0f, &dist);
        if (dist > LOCK_RANGE || off > 0.22f) continue;
        float score = off - 0.05f;   // a pirate still wins a near tie
        if (score < best_score) { best_score = score; best = i; best_kind = LOCK_CIVILIAN; }
    }
    // The other players, as easy to pick as anyone, and first on a near tie.
    for (int i = 0; i < other_count; i++) {
        if (others[i]->destroyed) continue;
        float dist, off = off_line(eye, p->fwd, ship_at(others[i]), 30.0f, &dist);
        if (dist > LOCK_RANGE || off > 0.22f) continue;
        float score = off - 0.07f;
        if (score < best_score) { best_score = score; best = other_who[i]; best_kind = LOCK_PLAYER; }
    }
    for (int i = 0; i < rock_count; i++) {
        const Asteroid* a = &rocks[i];
        if (!a->alive) continue;
        float dist, off = off_line(eye, p->fwd, rock_at(a), a->radius, &dist);
        if (dist > LOCK_RANGE || off > 0.14f) continue;
        if (off < best_score) { best_score = off; best = i; best_kind = LOCK_ROCK; }
    }
    /* The ports, at any range. However far, one is drawn at least a mark's
       size, so it is as easy to pick as that; and it wins a near tie, as it
       is what you meant when it sits behind a rock. */
    for (int i = 0; i < station_count(); i++) {
        if (!station_is_alive(i)) continue;
        Vec3 at = station_at(i);
        float far = v3len(v3sub(at, eye));
        float reach = STATION_DOCK_RANGE > far * 0.03f ? STATION_DOCK_RANGE : far * 0.03f;
        float dist, off = off_line(eye, p->fwd, at, reach, &dist);
        if (off > 0.14f) continue;
        float score = off - 0.08f;
        if (score < best_score) { best_score = score; best = i; best_kind = LOCK_STATION; }
    }
    // The same thing again, or nothing there: let go.
    if (best < 0 || (best_kind == kind && best == locked)) { lock_clear(); return; }
    kind = best_kind;
    locked = best;
    if (kind == LOCK_CIVILIAN) civilian(locked, &last, NULL);
    else if (kind == LOCK_PLAYER) last = ship_at(other_ship(locked));
    else last = kind == LOCK_ENEMY ? enemy_at(&enemies[locked])
              : kind == LOCK_STATION ? station_at(locked) : rock_at(&rocks[locked]);
}

int lock_where(const Asteroid rocks[], int rock_count, const Enemy enemies[], int enemy_count,
               Vec3* at, float* radius, LockKind* out_kind) {
    if (kind == LOCK_NONE) return 0;
    Vec3 now;
    float r;
    if (kind == LOCK_STATION) {
        if (!station_is_alive(locked)) { lock_clear(); return 0; }
        now = station_at(locked);
        r = STATION_RADIUS;
    } else if (kind == LOCK_CIVILIAN) {
        if (!civilian(locked, &now, NULL)) { lock_clear(); return 0; }   // docked, or gone
        r = 30.0f;
    } else if (kind == LOCK_PLAYER) {
        const PlayerShip* o = other_ship(locked);
        /* Docked or gone, it lets go. Just picked for you (a match's round
           starting) and not out there yet, or in a match and between rounds:
           kept for when they are. */
        if (!o) { if (player_seen && !others_hostile) lock_clear(); return 0; }
        player_seen = 1;
        now = ship_at(o);
        r = 30.0f;
        last = now;   // a player's ship is theirs alone: no slot to be taken
    } else if (kind == LOCK_ENEMY) {
        if (locked >= enemy_count || !enemies[locked].alive) { lock_clear(); return 0; }
        now = enemy_at(&enemies[locked]);
        r = 30.0f;
    } else {
        if (locked >= rock_count || !rocks[locked].alive) { lock_clear(); return 0; }
        now = rock_at(&rocks[locked]);
        r = rocks[locked].radius;
    }
    if (v3len(v3sub(now, last)) > 120.0f) { lock_clear(); return 0; }   // someone else in its slot
    last = now;
    if (at) *at = now;
    if (radius) *radius = r;
    if (out_kind) *out_kind = kind;
    return 1;
}

const Enemy* lock_enemy(const Enemy enemies[], int enemy_count) {
    if (kind != LOCK_ENEMY || locked < 0 || locked >= enemy_count || !enemies[locked].alive) return NULL;
    return &enemies[locked];
}

int lock_station(void) {
    if (kind != LOCK_STATION || !station_is_alive(locked)) return -1;
    return locked;
}

Vec3 lock_velocity(const Asteroid rocks[], const Enemy enemies[]) {
    if (kind == LOCK_ENEMY) return v3(enemies[locked].vx, enemies[locked].vy, enemies[locked].vz);
    if (kind == LOCK_ROCK)  return v3(rocks[locked].vx, rocks[locked].vy, rocks[locked].vz);
    if (kind == LOCK_PLAYER) {
        const PlayerShip* o = other_ship(locked);
        return o ? v3(o->vx, o->vy, o->vz) : v3(0.0f, 0.0f, 0.0f);
    }
    if (kind == LOCK_CIVILIAN) {
        Vec3 v = v3(0.0f, 0.0f, 0.0f);
        civilian(locked, NULL, &v);
        return v;
    }
    return v3(0.0f, 0.0f, 0.0f);
}

/* Split screen: one player's target lock (session.h). */
SESSION_STATE(lock,
    SESSION_VAR(kind) SESSION_VAR(locked) SESSION_VAR(last) SESSION_VAR(player_seen))
