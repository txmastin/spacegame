#include "traffic.h"
#include "station.h"
#include "fleetart.h"
#include "vfx.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Speeds in world units a second (a unit is a metre). They cruise the lanes
   quicker than most pilots bother to, and come in to a port at a crawl. */
#define CRUISE_MIN      120.0f
#define CRUISE_MAX      190.0f
#define DOCK_SPEED       28.0f
#define SLOW_REACH     1100.0f   // from a port's middle: slowing to dock, or speeding up away
#define LANE_JOIN      1800.0f   // ...and how far they fly before keeping to their lane
#define GATE            (STATION_SHIELD_RADIUS + 40.0f)   // from a port's middle: where they blink in and out, at its shield
#define BELT_MIN       2600.0f   // a run out into the belt: this far from the port
#define BELT_MAX       6000.0f
#define WAIT_MIN         45.0f   // docked, between trips: seconds
#define WAIT_MAX        150.0f
#define BELT_ODDS          4     // one trip in this many is a run out to the belt
#define LANE_SPREAD     320.0f   // each keeps a little off the straight line
#define LANE_HEIGHT     220.0f

typedef struct {
    TrafficShip s;
    int   home;            // the port it left
    int   dest;            // the port it is going to; -1 out to the belt point
    int   from_port;       // its trip starts at a port (else out at the belt)
    float ax, ay, az;      // the trip's two ends
    float bx, by, bz;
    float off_x, off_y, off_z;   // its lane: how far off the straight line
    float along, length;   // metres flown, and the whole trip
    float cruise;          // its own pace
    float wait;            // >0: docked at `home`, this many seconds yet
    float speed;
    int   health, max_health, shield, max_shield;
} Trip;

static Trip trips[TRAFFIC_MAX];
static int  ready = 0;
static float focus_x, focus_y, focus_z, focus_reach;   // where the flashes are worth showing

// The blink of a ship jumping into or out of a port's traffic, where you'd see it.
static void flash(const Trip* t) {
    float dx = t->s.x - focus_x, dy = t->s.y - focus_y, dz = t->s.z - focus_z;
    if (dx * dx + dy * dy + dz * dz > focus_reach * focus_reach) return;
    vfx_height(t->s.z, 0.0f);
    vfx_spawn(VFX_SPACE, VFX_DOCK_FLASH, t->s.x, t->s.y, 0.0f, 1.0f, 0);
}

static float frand(void) { return (float)rand() / (float)RAND_MAX; }

/* Paint as the prospectors wear it (npc.c), worn halfway to grey; and off
   the police's blues, greens and reds. */
static SDL_Color livery(int flashy) {
    static const SDL_Color LIVERY[] = {
        { 240, 160,  90, 255 }, { 235, 140, 200, 255 }, { 245, 225, 130, 255 },
        { 140, 225, 235, 255 }, { 210, 170, 245, 255 }, { 225, 225, 225, 255 },
    };
    SDL_Color c = LIVERY[rand() % (int)(sizeof(LIVERY) / sizeof(LIVERY[0]))];
    if (!flashy) {
        c.r = (Uint8)((c.r * 55 + 225 * 45) / 100);
        c.g = (Uint8)((c.g * 55 + 225 * 45) / 100);
        c.b = (Uint8)((c.b * 55 + 225 * 45) / 100);
    }
    return c;
}

static int live_port_other_than(int not) {
    int n = station_count(), pick = -1, seen = 0;
    for (int i = 0; i < n; i++) {
        if (i == not || !station_is_alive(i)) continue;
        if (rand() % ++seen == 0) pick = i;   // any of them, evenly
    }
    return pick;
}

// A new trip from `home`: to another port, or out to the belt and back.
static void plan(Trip* t, int home) {
    t->home = home;
    t->ax = station_x(home);
    t->ay = station_y(home);
    t->az = 0.0f;
    int other = rand() % BELT_ODDS ? live_port_other_than(home) : -1;
    t->dest = other;
    if (other >= 0) {
        t->bx = station_x(other);
        t->by = station_y(other);
        t->bz = 0.0f;
    } else {
        float a = frand() * 6.2831853f, d = BELT_MIN + frand() * (BELT_MAX - BELT_MIN);
        t->bx = t->ax + cosf(a) * d;
        t->by = t->ay + sinf(a) * d;
        t->bz = (frand() - 0.5f) * 800.0f;
    }
    float dx = t->bx - t->ax, dy = t->by - t->ay, dz = t->bz - t->az;
    float whole = sqrtf(dx * dx + dy * dy + dz * dz);
    if (whole < 1.0f) whole = 1.0f;
    // From the port's ring, not its middle; and to the far one's.
    t->ax += dx / whole * GATE; t->ay += dy / whole * GATE; t->az += dz / whole * GATE;
    if (other >= 0) { t->bx -= dx / whole * GATE; t->by -= dy / whole * GATE; t->bz -= dz / whole * GATE; }
    dx = t->bx - t->ax; dy = t->by - t->ay; dz = t->bz - t->az;
    t->length = sqrtf(dx * dx + dy * dy + dz * dz);
    if (t->length < 1.0f) t->length = 1.0f;
    // Its lane: to one side of the line, and above or below it.
    float side = (frand() * 2.0f - 1.0f) * LANE_SPREAD;
    t->off_x = -dy / t->length * side;
    t->off_y = dx / t->length * side;
    t->off_z = (frand() * 2.0f - 1.0f) * LANE_HEIGHT;
    t->from_port = 1;
    t->along = 0.0f;
    t->speed = DOCK_SPEED;
    t->cruise = CRUISE_MIN + frand() * (CRUISE_MAX - CRUISE_MIN);
}

static void new_ship(Trip* t) {
    static const char* const BIG[] = { "Freighter", "Hauler", "Liner", "Tanker" };
    static const char* const SMALL[] = { "Shuttle", "Courier", "Tender" };
    t->s.fleet = fleet_pick_line();
    // Mostly the bigger hulls: freighters and liners more than fighters.
    int big = rand() % 3 != 0;
    t->s.art = big ? fleet_pick_heavy((FleetArt)t->s.fleet) : fleet_pick_light((FleetArt)t->s.fleet);
    t->s.what = big ? BIG[rand() % 4] : SMALL[rand() % 3];
    // The big ones are built heavier, and some carry a shield.
    t->max_health = big ? NPC_MINER_HEALTH * 3 : NPC_MINER_HEALTH;
    t->health = t->max_health;
    t->max_shield = rand() % 3 == 0 ? NPC_MINER_SHIELD * (big ? 2 : 1) : 0;
    t->shield = t->max_shield;
    t->s.flashy = fleet_pick_flashy(12);
    t->s.color = livery(t->s.flashy);
}

static float smooth(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

// How far it is from the nearer port end of its trip (a belt point is none).
static float from_ports(const Trip* t) {
    float rest = t->length - t->along, near = 1e9f;
    if (t->from_port) near = t->along;
    if (t->dest >= 0 && rest < near) near = rest;
    return near;
}

// How far out on its lane at `along`: on it, clear of the ports; in to the middle at each.
static float lane_at(const Trip* t, float along) {
    float lane = 1.0f;
    if (t->from_port) lane *= smooth(0.0f, LANE_JOIN, along);
    if (t->dest >= 0) lane *= smooth(0.0f, LANE_JOIN, t->length - along);
    return lane;
}

// Where it is along the trip, and which way it points.
static void place(Trip* t) {
    float k = t->along / t->length;
    // Out on the lane once clear of the ports; into the middle at each end.
    float lane = lane_at(t, t->along);
    float x = t->ax + (t->bx - t->ax) * k + t->off_x * lane;
    float y = t->ay + (t->by - t->ay) * k + t->off_y * lane;
    float z = t->az + (t->bz - t->az) * k + t->off_z * lane;
    // Its nose: the way the lane takes it, a step ahead.
    float k2 = (t->along + 40.0f) / t->length;
    float lane2 = lane_at(t, t->along + 40.0f);
    float nx = t->ax + (t->bx - t->ax) * k2 + t->off_x * lane2 - x;
    float ny = t->ay + (t->by - t->ay) * k2 + t->off_y * lane2 - y;
    float nz = t->az + (t->bz - t->az) * k2 + t->off_z * lane2 - z;
    t->s.vx = x - t->s.x;   // how far this step took it: made a frame's worth in traffic_update
    t->s.vy = y - t->s.y;
    t->s.vz = z - t->s.z;
    t->s.x = x;
    t->s.y = y;
    t->s.z = z;
    t->s.angle = atan2f(ny, nx);
    t->s.pitch = atan2f(nz, sqrtf(nx * nx + ny * ny));
    t->s.shown = t->wait <= 0.0f;   // docked: inside, out of sight
}

void traffic_init(void) {
    if (ready) return;
    ready = 1;
    int ports = station_count();
    for (int i = 0; i < TRAFFIC_MAX; i++) {
        Trip* t = &trips[i];
        memset(t, 0, sizeof(*t));
        new_ship(t);
        plan(t, i % (ports > 0 ? ports : 1));
        // Partway along already, as if it had all been going for a while.
        if (rand() % 5 < 2) t->wait = frand() * WAIT_MAX;
        else {
            t->along = frand() * t->length;
            t->speed = t->cruise;
        }
        place(t);
    }
}

void traffic_update(float dt, float fx, float fy, float fz, float reach) {
    if (!ready) traffic_init();
    focus_x = fx; focus_y = fy; focus_z = fz; focus_reach = reach;
    if (dt <= 0.0f) return;
    if (dt > 0.1f) dt = 0.1f;
    for (int i = 0; i < TRAFFIC_MAX; i++) {
        Trip* t = &trips[i];
        if (t->wait > 0.0f) {
            t->wait -= dt;
            if (t->wait <= 0.0f) {
                // Off again: a new ship now and then, as crews change over.
                if (rand() % 4 == 0) new_ship(t);
                int from = station_is_alive(t->home) ? t->home : live_port_other_than(-1);
                if (from < 0) { t->wait = WAIT_MAX; continue; }   // nowhere left to fly from
                plan(t, from);
                place(t);
                flash(t);   // out of the port, at its ring
            } else place(t);
            t->s.vx = t->s.vy = t->s.vz = 0.0f;
            t->s.jet[0] = t->s.jet[1] = t->s.jet[2] = 0.0f;
            continue;
        }
        // Easing out of a port and in to the next, cruising between.
        float near = from_ports(t);
        float want = DOCK_SPEED + (t->cruise - DOCK_SPEED) * smooth(0.0f, SLOW_REACH, near);
        float before = t->speed;
        float step = 60.0f * dt;   // up or down by 60 m/s each second at most
        if (t->speed < want) t->speed = t->speed + step < want ? t->speed + step : want;
        else                 t->speed = t->speed - step > want ? t->speed - step : want;
        t->along += t->speed * dt;
        t->s.jet[0] = t->speed > before + 0.01f ? 1.0f : t->speed < before - 0.01f ? -0.6f : 0.25f;
        t->s.jet[1] = t->s.jet[2] = 0.0f;
        if (t->along >= t->length) {
            if (t->dest >= 0) {
                // In: docked a while, then off from here.
                t->along = t->length;
                place(t);
                flash(t);
                t->home = t->dest;
                t->wait = WAIT_MIN + frand() * (WAIT_MAX - WAIT_MIN);
            } else {
                // Out at the belt: back the way it came.
                int home = t->home;
                float bx = t->bx, by = t->by, bz = t->bz;
                t->ax = bx; t->ay = by; t->az = bz;
                t->bx = station_x(home); t->by = station_y(home); t->bz = 0.0f;
                t->dest = home;
                t->from_port = 0;   // at speed from out here, not crawling off a dock
                t->along = 0.0f;
            }
        }
        place(t);
        // Units a frame, from how far it went this step.
        float frames = dt * 60.0f;
        if (frames > 0.0f) { t->s.vx /= frames; t->s.vy /= frames; t->s.vz /= frames; }
    }
}

void traffic_put_hulls(NpcMiner out[]) {
    for (int i = 0; i < TRAFFIC_MAX; i++) {
        const Trip* t = &trips[i];
        NpcMiner* m = &out[i];
        if (!t->s.shown) { m->alive = 0; continue; }
        int fresh = !m->alive;   // a record just taken up: start its shield state clean
        m->x = t->s.x; m->y = t->s.y; m->z = t->s.z;
        m->vx = t->s.vx; m->vy = t->s.vy; m->vz = t->s.vz;
        m->angle = t->s.angle;
        m->pitch = t->s.pitch;
        m->color = t->s.color;
        m->fleet = t->s.fleet;
        m->art = t->s.art;
        m->flashy = t->s.flashy;
        m->health = t->health;
        m->max_health = t->max_health;
        m->shield = t->shield;
        m->max_shield = t->max_shield;
        if (fresh) { m->shield_hit_at = 0; m->shield_tick = 0; m->shield_seen = 0; }
        m->alive = 1;
        m->target = -1;
        memcpy(m->jet, t->s.jet, sizeof(m->jet));
    }
}

void traffic_take_hulls(const NpcMiner in[]) {
    for (int i = 0; i < TRAFFIC_MAX; i++) {
        Trip* t = &trips[i];
        if (!t->s.shown) continue;
        if (in[i].alive) { t->health = in[i].health; t->shield = in[i].shield; continue; }
        // Destroyed, or now a hostile of its own: off the lanes. In a while
        // another ship leaves some port in its place.
        int from = live_port_other_than(-1);
        new_ship(t);
        t->s.shown = 0;
        t->wait = 120.0f + frand() * 180.0f;
        if (from >= 0) { plan(t, from); t->along = 0.0f; }
    }
}

int traffic_count(void) { return TRAFFIC_MAX; }

const TrafficShip* traffic_get(int i) {
    if (i < 0 || i >= TRAFFIC_MAX) return NULL;
    return &trips[i].s;
}
