#include "refine.h"
#include "session.h"
#include "world.h"
#include "cargo.h"
#include "ship.h"

#include <string.h>

static double now_minutes(void) {
    return (double)world.time.minutes + (double)world.time.carry;
}

void refine_init(void) {
    memset(&world.refine, 0, sizeof(world.refine));
    world.refine.ship_last = now_minutes();
}

static Refinery* find(int station, int building, int make) {
    RefineRecord* R = &world.refine;
    for (int i = 0; i < R->count; i++)
        if (R->at[i].station == station && R->at[i].building == building) return &R->at[i];
    if (!make || R->count >= REFINERY_MAX) return NULL;
    Refinery* f = &R->at[R->count++];
    memset(f, 0, sizeof(*f));
    f->station = (signed char)station;
    f->building = (short)building;
    f->last = now_minutes();
    f->announced = 1;
    return f;
}

static int waiting_in(const Refinery* f) {
    int n = 0;
    for (int o = 0; o < ORE_COUNT; o++) n += f->raw[o];
    return n;
}

// Units of work the time since `*last` pays for, keeping the remainder.
static int units_due(double* last) {
    double now = now_minutes();
    if (now < *last) *last = now;   // a clock set back (a new game): start again
    int units = (int)((now - *last) / REFINE_MINUTES_PER_UNIT);
    *last += units * REFINE_MINUTES_PER_UNIT;
    return units;
}

static void work(Refinery* f) {
    if (waiting_in(f) == 0) { f->last = now_minutes(); return; }
    int units = units_due(&f->last);
    // In ore order, one unit at a time.
    for (int o = 0; o < ORE_COUNT && units > 0; o++) {
        int n = f->raw[o] < units ? f->raw[o] : units;
        f->raw[o] = (unsigned short)(f->raw[o] - n);
        f->done[o] = (unsigned short)(f->done[o] + n);
        units -= n;
    }
    if (waiting_in(f) == 0) f->announced = 0;   // just finished: to be told
}

static int ship_working[SESSION_PLAYERS];   // each player's ship's refiner has ore in hand
/* Each player's ship refines on its own clock: player 1's is the saved one,
   the others' start when they join. */
static double ship_last_other[SESSION_PLAYERS];

void refine_update_ship(int work) {
    int me = session_current();
    if (me < 0 || me >= SESSION_PLAYERS) return;
    double* last = me == 0 ? &world.refine.ship_last : &ship_last_other[me];
    if (*last <= 0.0) *last = now_minutes();
    int level = ship_is_owned() ? ship_aux_level(AUX_REFINER) : 0;
    ship_working[me] = level > 0 && cargo_raw_units() > 0;
    if (!work || !ship_working[me]) { *last = now_minutes(); return; }
    int units = units_due(last) * level;
    for (int o = 0; o < ORE_COUNT && units > 0; o++) {
        int n = cargo_take_raw((OreType)o, units);
        cargo_add((OreType)o, n);
        units -= n;
    }
}

int refine_ship_working(int who) { return who >= 0 && who < SESSION_PLAYERS && ship_working[who]; }

void refine_update(void) {
    for (int i = 0; i < world.refine.count; i++) work(&world.refine.at[i]);
}

int refine_waiting(int station, int building) {
    Refinery* f = find(station, building, 0);
    if (!f) return 0;
    work(f);
    return waiting_in(f);
}

int refine_ready_of(int station, int building, OreType ore) {
    Refinery* f = find(station, building, 0);
    if (!f || ore < 0 || ore >= ORE_COUNT) return 0;
    work(f);
    return f->done[ore];
}

float refine_progress(int station, int building) {
    Refinery* f = find(station, building, 0);
    if (!f) return 1.0f;
    work(f);
    int left = waiting_in(f);
    if (left == 0 || f->batch <= 0) return 1.0f;
    return 1.0f - (float)left / (float)f->batch;
}

int refine_ready(int station, int building) {
    int n = 0;
    for (int o = 0; o < ORE_COUNT; o++) n += refine_ready_of(station, building, (OreType)o);
    return n;
}

int refine_load(int station, int building, OreType ore, int amount) {
    if (ore < 0 || ore >= ORE_COUNT) return 0;
    if (amount < 0) amount = cargo_raw(ore);
    if (amount <= 0) return 0;
    Refinery* f = find(station, building, 1);
    if (!f) return 0;
    work(f);
    if (waiting_in(f) == 0) { f->last = now_minutes(); f->batch = 0; }   // an idle one starts now
    int room = 65535 - f->raw[ore];
    if (amount > room) amount = room;
    int n = cargo_take_raw(ore, amount);
    f->raw[ore] = (unsigned short)(f->raw[ore] + n);
    f->batch += n;
    if (n > 0) f->announced = 1;   // busy again: nothing to tell yet
    return n;
}

int refine_collect(int station, int building) {
    Refinery* f = find(station, building, 0);
    if (!f) return 0;
    work(f);
    int n = 0;
    for (int o = 0; o < ORE_COUNT; o++) {
        // What the hold has room for; the rest waits here.
        int take = f->done[o] < cargo_room() ? f->done[o] : cargo_room();
        cargo_add((OreType)o, take);
        n += take;
        f->done[o] = (unsigned short)(f->done[o] - take);
    }
    return n;
}

int refine_take_finished(int station) {
    for (int i = 0; i < world.refine.count; i++) {
        Refinery* f = &world.refine.at[i];
        if (f->station != station || f->announced) continue;
        f->announced = 1;
        return f->building;
    }
    return -1;
}
