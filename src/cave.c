#include "session.h"
#include "cave.h"
#include "station_map.h"
#include "station.h"
#include "difficulty.h"
#include "foe.h"
#include "combat.h"
#include "mission.h"
#include "world.h"
#include "scrap.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CAVE_CHECK_MS        8000      // how often the field might turn one up
#define CAVE_CHANCE_PERCENT   8        // ...and how likely it is each time
#define CAVE_SPAWN_MIN       1800.0f   // how far from the ship it turns up
#define CAVE_SPAWN_SPREAD     900.0f
#define CAVE_PORT_CLEARANCE  1400.0f   // never in a port's front yard
#define CAVE_FORGET_RANGE    9000.0f   // left this far behind, it is gone

static unsigned dice = 0x2545F491u;
static unsigned last_check = 0;

static float chance(void) {   // 0..1
    dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5;
    return (float)(dice % 100000u) / 100000.0f;
}

int cave_anyone_inside(void);
int cave_space_update(float ship_x, float ship_y, float ship_vx, float ship_vy, unsigned now) {
    CaveRecord* c = &world.cave;
    if (c->active) {
        if (cave_anyone_inside()) return 0;   // someone in it: not forgotten
        float dx = c->x - ship_x, dy = c->y - ship_y;
        if (dx * dx + dy * dy > CAVE_FORGET_RANGE * CAVE_FORGET_RANGE) c->active = 0;
        return 0;
    }
    if (last_check == 0 || now < last_check) last_check = now;
    if (now - last_check < CAVE_CHECK_MS) return 0;
    last_check = now;
    dice ^= now * 2654435761u + world.time.minutes;
    if (chance() * 100.0f >= CAVE_CHANCE_PERCENT) return 0;

    // Somewhere ahead if you are going anywhere, else anywhere about.
    float speed = sqrtf(ship_vx * ship_vx + ship_vy * ship_vy);
    float heading = speed > 0.5f ? atan2f(ship_vy, ship_vx) + (chance() - 0.5f) * 1.6f
                                 : chance() * 6.2831853f;
    float range = CAVE_SPAWN_MIN + chance() * CAVE_SPAWN_SPREAD;
    float x = ship_x + cosf(heading) * range, y = ship_y + sinf(heading) * range;
    float from_port = station_range_from(x, y);
    if (from_port < CAVE_PORT_CLEARANCE) return 0;

    c->active = 1;
    c->spent = 0;
    c->inside = 0;
    c->x = x;
    c->y = y;
    c->seed = dice ^ (unsigned)(x * 31.0f) ^ ((unsigned)(y * 17.0f) << 7);
    // Further out, worse company.
    int level = difficulty_level_at(from_port);
    c->threat = level;
    c->danger = level < 2 ? 0 : level < 4 ? 1 : level < 7 ? 2 : 3;
    c->cursed = level >= CAVE_CURSED_THREAT;
    return 1;
}

int cave_site(float* x, float* y, int* landable) {
    const CaveRecord* c = &world.cave;
    if (!c->active) return 0;
    *x = c->x;
    *y = c->y;
    if (landable) *landable = !c->spent;
    return 1;
}

int cave_can_land(float ship_x, float ship_y) {
    const CaveRecord* c = &world.cave;
    if (!c->active || c->spent) return 0;
    float dx = c->x - ship_x, dy = c->y - ship_y;
    return dx * dx + dy * dy <= CAVE_LAND_RANGE * CAVE_LAND_RANGE;
}

/* ---- hideouts: a named pirate's, from a bounty ---- */

// The hideout the ship is over, as an active mission's index, or -1.
static int hideout_near(float ship_x, float ship_y) {
    for (int k = 0; k < mission_active_count(); k++) {
        const Mission* m = mission_active_get(k);
        if (!m || m->type != MISSION_BOUNTY || !m->holed_up || m->complete) continue;
        float dx = m->x - ship_x, dy = m->y - ship_y;
        if (dx * dx + dy * dy <= CAVE_LAND_RANGE * CAVE_LAND_RANGE) return k;
    }
    return -1;
}

static int other_inside(void);
int cave_landing_here(float ship_x, float ship_y) {
    // Split screen: the other is in one: down only into theirs, nowhere else.
    if (other_inside()) {
        float dx = world.cave.x - ship_x, dy = world.cave.y - ship_y;
        if (dx * dx + dy * dy > CAVE_LAND_RANGE * CAVE_LAND_RANGE) return 0;
        return world.cave.bounty_id ? CAVE_LANDING_HIDEOUT : CAVE_LANDING_FOUND;
    }
    if (hideout_near(ship_x, ship_y) >= 0) return CAVE_LANDING_HIDEOUT;
    if (cave_can_land(ship_x, ship_y))     return CAVE_LANDING_FOUND;
    return 0;
}

void cave_land(float ship_x, float ship_y) {
    if (other_inside()) { cave_enter(); return; }   // in after them
    int k = hideout_near(ship_x, ship_y);
    if (k < 0) {
        world.cave.bounty_id = 0;
        world.cave.boss[0] = '\0';
        cave_enter();
        return;
    }
    /* Into the hideout. It takes the cave's record while you are in it: any
       rock the field had turned up is let go. Its rooms are the pirate's own,
       the same each time you come back (and the crew too: they regroup). */
    const Mission* m = mission_active_get(k);
    CaveRecord* c = &world.cave;
    memset(c, 0, sizeof(*c));
    c->x = m->x;
    c->y = m->y;
    c->seed = m->id * 2246822519u + 7u;
    c->danger = m->threat;   // a hideout's danger is the bounty's threat, 1..9
    c->threat = m->threat;
    c->bounty_id = m->id;
    snprintf(c->boss, sizeof(c->boss), "%s", m->name);
    cave_enter();
    c->active = 0;           // nothing left out there to land on but the hideout
}

int cave_boss_down(char* name, int size) {
    CaveRecord* c = &world.cave;
    if (!c->inside || !c->bounty_id || c->boss_x < 0) return 0;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* f = foe_get(i);
        if (f->station == STATION_MAP_CAVE && f->home_x == c->boss_x && f->home_y == c->boss_y)
            if (f->alive) return 0;
    }
    mission_report_bounty(c->bounty_id);
    snprintf(name, (size_t)size, "%s", c->boss);
    c->bounty_id = 0;   // said once
    return 1;
}

/* One foe somewhere free in a room. Returns 1 with where, if there was room. */
static int put_foe(FoeKind kind, int room, int group, unsigned* r, int* fx, int* fy) {
    int x0, y0, x1, y1;
    station_map_cave_room(room, &x0, &y0, &x1, &y1);
    for (int tries = 0; tries < 60; tries++) {
        *r = *r * 1103515245u + 12345u;
        int x = x0 + (int)((*r >> 16) % (unsigned)(x1 - x0 + 1));
        *r = *r * 1103515245u + 12345u;
        int y = y0 + (int)((*r >> 16) % (unsigned)(y1 - y0 + 1));
        if (!station_map_walkable(x, y)) continue;
        if (!foe_add(kind, STATION_MAP_CAVE, x, y, group)) return 0;
        if (fx) { *fx = x; *fy = y; }
        return 1;
    }
    return 0;
}

/* A hideout's crew: thugs and pirates in the rooms on the way, the boss with
   their best in the last room, the furthest from the way in. */
static void populate_hideout(void) {
    CaveRecord* c = &world.cave;
    unsigned r = c->seed ^ 0xB0057u;
    int rooms = station_map_cave_room_count();
    int deep = c->danger >= 5;
    FoeKind boss_kind = deep ? FOE_PIRATE_CAPTAIN : FOE_PIRATE;
    c->boss_x = c->boss_y = -1;
    // The deepest room first, so the boss always has a place however full the rest get.
    for (int i = rooms - 1; i >= 1; i--) {
        int last = i == rooms - 1;
        int crew = last ? 1 + (c->danger >= 3) : 1 + (int)((r >> 20) % 2u) + (c->danger >= 7);
        r = r * 1103515245u + 12345u;
        if (last) put_foe(boss_kind, i, 60 + i, &r, &c->boss_x, &c->boss_y);
        for (int k = 0; k < crew; k++) {
            r = r * 1103515245u + 12345u;
            FoeKind kind = deep || (r >> 16) % 3u == 0 ? FOE_PIRATE : FOE_THUG;
            put_foe(kind, i, 60 + i, &r, NULL, NULL);
        }
    }
}

/* Who lives here, by how far out it is: vermin near the ports, then thugs
   holed up, then pirates, with a captain in the deepest room. Mining
   machinery left out here has been got at too, and fights alongside them. */
static void populate(void) {
    unsigned r = world.cave.seed ^ 0xC0FFEEu;
    #define ROLL(n) ((r = r * 1103515245u + 12345u), (int)((r >> 16) % (unsigned)(n)))
    static const FoeKind BY_DANGER[4][3] = {
        { FOE_VERMIN, FOE_VERMIN, FOE_SWEEPER }, { FOE_VERMIN, FOE_THUG, FOE_DRONE },
        { FOE_THUG, FOE_PIRATE, FOE_BUTLER },    { FOE_PIRATE, FOE_PIRATE, FOE_DRONE },
    };
    int danger = world.cave.danger < 0 ? 0 : world.cave.danger > 3 ? 3 : world.cave.danger;
    int rooms = station_map_cave_room_count();

    // What grows in the cursed ones has nothing in it yet that walks about.
    if (world.cave.cursed) return;

    int was = station_map_current();
    station_map_set_current(STATION_MAP_CAVE);
    if (world.cave.bounty_id) {
        populate_hideout();
        station_map_set_current(was);
        return;
    }
    for (int i = 1; i < rooms; i++) {   // never the room you come in by
        int x0, y0, x1, y1;
        station_map_cave_room(i, &x0, &y0, &x1, &y1);
        int count = 1 + ROLL(danger >= 2 ? 3 : 2);
        for (int k = 0; k < count; k++) {
            FoeKind kind = BY_DANGER[danger][ROLL(3)];
            if (danger == 3 && i == rooms - 1 && k == 0) kind = ROLL(2) ? FOE_PIRATE_CAPTAIN : FOE_LOADER;
            if (danger >= 2 && i == 1 && k == 0 && ROLL(3) == 0) kind = FOE_TURRET;   // guarding the way in
            for (int tries = 0; tries < 40; tries++) {
                int x = x0 + ROLL(x1 - x0 + 1), y = y0 + ROLL(y1 - y0 + 1);
                if (!station_map_walkable(x, y)) continue;
                foe_add(kind, STATION_MAP_CAVE, x, y, 60 + i);   // a room fights as one
                break;
            }
        }
    }
    station_map_set_current(was);
    #undef ROLL
}

/* Fighters hold foes by index, and taking a cave's foes away moves the rest
   down: never with a fight still on. */
static void clear_foes(void) {
    combat_end();
    foes_remove_station(STATION_MAP_CAVE);
    scrap_remove_station(STATION_MAP_CAVE);   // its junk goes with it
}

// Deeper out, every kill pays more: a fifth again per threat level.
static void set_pay(void) { combat_set_pay_percent(100 + world.cave.threat * 20); }

/* Split screen: whether the other player is in the cave now. Each player's
   `inside` is their own (world.c); the cave and its foes are everyone's. */
static int other_inside(void) {
    int me = session_current();
    for (int who = 0; who < SESSION_PLAYERS; who++)
        if (who != me && *(int*)session_var_for(who, &world.cave.inside)) return 1;
    return 0;
}

int cave_anyone_inside(void) { return world.cave.inside || other_inside(); }

/* The cave's map, as made last: online, someone else's game may have made
   the cave (and its foes), and this one has still to make its rooms. */
static int made_map = 0;
static unsigned made_seed;
static int made_cursed;
static void map_for_this_cave(void) {
    if (made_map && made_seed == world.cave.seed && made_cursed == world.cave.cursed) return;
    station_map_generate_cave(world.cave.seed, world.cave.cursed);
    made_map = 1;
    made_seed = world.cave.seed;
    made_cursed = world.cave.cursed;
}

void cave_enter(void) {
    if (other_inside()) {   // in after them: the cave as they have it
        set_pay();
        map_for_this_cave();
        world.cave.inside = 1;
        return;
    }
    clear_foes();
    set_pay();
    made_map = 0;   // made fresh, whatever was made before
    map_for_this_cave();
    populate();
    scrap_place_cave(world.cave.seed, world.cave.threat, world.cave.bounty_id != 0);
    world.cave.inside = 1;
    world.cave.spent = 1;
}

void cave_restore(void) {
    set_pay();
    made_map = 0;
    map_for_this_cave();
}

/* Online: someone else's game says whether they are in the cave (`who`'s
   session). Their game made it and its foes (shared with the world); here
   only its rooms are made, if nobody here is in already. */
void cave_puppet(int who, int in) {
    int* inside = session_var_for(who, &world.cave.inside);
    if (!*inside == !in) return;
    if (in) {
        int anyone = 0;
        for (int w = 0; w < SESSION_PLAYERS; w++) if (*(int*)session_var_for(w, &world.cave.inside)) anyone = 1;
        if (!anyone) map_for_this_cave();
    }
    *inside = in ? 1 : 0;
}

void cave_leave(void) {
    if (other_inside()) {   // the other is still in there: it stays as it is
        world.cave.inside = 0;
        return;
    }
    clear_foes();
    combat_set_pay_percent(100);
    world.cave.inside = 0;
    world.cave.spent = 1;
}

int cave_is_inside(void) { return world.cave.inside; }
