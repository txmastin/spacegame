#ifndef HEAT_H
#define HEAT_H

/* The energy weapons' heat: the mining laser, the beam laser, plasma, ion,
   wave and arc all fill the one bar. Full, they shut down for HEAT_LOCK_MS
   while it vents; otherwise it cools once they stop. */
#define HEAT_LOCK_MS        3000
#define HEAT_COOL_PER_SEC   0.30f   // of the bar, once nothing has heated it for...
#define HEAT_COOL_DELAY_MS  400     // ...this long
#define HEAT_MINING_PER_SEC 0.10f   // the mining laser, held
#define HEAT_BEAM_BURST     0.12f   // a beam laser burst
#define HEAT_PLASMA_SHOT    0.10f
#define HEAT_ION_SHOT       0.06f
#define HEAT_WAVE_SHOT      0.12f
#define HEAT_ARC_SHOT       0.12f

void  heat_reset(void);
void  heat_add(float amount);   // nothing while shut down
void  heat_update(void);        // once a frame
int   heat_locked(void);        // shut down, venting
float heat_level(void);         // 0..1 (while venting, what is left to vent)

#endif // HEAT_H
