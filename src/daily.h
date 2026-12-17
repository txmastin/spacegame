#ifndef DAILY_H
#define DAILY_H

/* The world's one heartbeat: once per in-game day, rumors take a step,
   artifacts may change hands, and a few everyday things happen somewhere.
   A handful of dice rolls, with nothing running in between.

   The dice are part of the world record, so a save carries on exactly where
   it left off. No graphics here. */

// A new world: seeds the dice, hands out the artifacts, clears the rumors.
// Needs people_generate() and clock_start() first.
void daily_start(unsigned seed);

/* Runs every day the clock has passed since the last update. Call it each
   frame; it does nothing until midnight. Returns how many days ran. */
int daily_catch_up(void);

// Runs one day now, whatever the clock says (debug).
void daily_run_one(void);

// The world's dice: 0..n-1, and true with probability p.
int daily_roll(int n);
int daily_chance(float p);

/* Things you did, reported by the rest of the game so the world can talk
   about them. `station` is where word of it starts. */
void daily_report_kills(int station, int pirates);
void daily_report_contracts(int station, int mission_faction, int count);
void daily_report_crime(int station, int bounty_added);

#endif // DAILY_H
