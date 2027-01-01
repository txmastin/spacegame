#ifndef REFINE_H
#define REFINE_H

#include "ore.h"

/* Refining. Ore comes out of the rock raw: it can't be sold or delivered
   until it has been through a refiner, one unit a second. Every ore trader
   keeps one you can load and come back to; a ship can carry its own (the
   Ore Refiner module), which works the hold as you go.

   Work runs on the game clock -- a unit takes REFINE_MINUTES_PER_UNIT game
   minutes, which is a second as the clock normally runs -- so it carries on
   while you are away, wait or travel. No graphics here. */

#define REFINERY_MAX 16
#define REFINE_MINUTES_PER_UNIT (1440.0 / 900.0)

typedef struct {
    signed char    station;
    short          building;
    unsigned short raw[ORE_COUNT];    // loaded, waiting its turn
    unsigned short done[ORE_COUNT];   // refined, waiting for you
    double         last;              // the game minute it was last brought up to date
    int            batch;             // units loaded since it was last idle, for a progress bar
    int            announced;         // its finish has been told
} Refinery;

typedef struct {
    Refinery at[REFINERY_MAX];
    int      count;
    double   ship_last;               // the ship's refiner, likewise
} RefineRecord;

void refine_init(void);

// Brings every refiner up to the clock, the ship's included. Call each frame.
void refine_update(void);

// The trader refiner in `building` on `station`: what it holds.
int refine_waiting(int station, int building);
/* The current player's ship's Ore Refiner: notes whether it has ore to work,
   and (`work`) works it, on the clock. Every player, every frame. */
void refine_update_ship(int work);
// Player `who`'s ship's Ore Refiner is at work (raw ore in the hold), as of their last update.
int refine_ship_working(int who);            // raw units still to do
int refine_ready(int station, int building);              // refined units to collect
int refine_ready_of(int station, int building, OreType ore);
// How far through what it was given it is, 0..1 (1 when idle).
float refine_progress(int station, int building);

// Loads raw ore from your hold into it (amount < 0: all of that ore).
// Returns the units loaded.
int refine_load(int station, int building, OreType ore, int amount);
// Takes everything refined into your hold. Returns the units.
int refine_collect(int station, int building);

/* A trader refiner that has just finished on this station since the last
   ask, as its building; -1 if none. Each is told once. */
int refine_take_finished(int station);

#endif // REFINE_H
