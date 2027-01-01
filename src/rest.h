#ifndef REST_H
#define REST_H

/* Staying up. Past midnight you get tired; past one you are about to drop
   (the clock goes red); at two you fall asleep wherever you are -- after the
   fight, if you are in one -- and wake there in the morning, a tenth of
   your money gone, and worn out: fatigue and psi come back slowly till you
   next sleep properly (a bed, or a camp kit). Aboard a ship you go to its
   bed instead, at no cost. Each player's own (world.quick is). */

enum { REST_FINE, REST_TIRED, REST_DROPPING, REST_ASLEEP };

// Where the clock has you: REST_ASLEEP from 02:00 till morning (07:00).
int  rest_stage(void);
// The clock drawn red: about to drop.
int  rest_clock_red(void);
// The pop-up for a stage just reached, once each night (else NULL).
const char* rest_warning(void);

// Fell asleep on your feet, not yet slept it off.
int  rest_exhausted(void);
void rest_set_exhausted(int on);
// Slept properly: the exhaustion goes.
void rest_slept(void);
// What the fatigue and psi that come back are multiplied by (1, or much less worn out).
float rest_regen_factor(void);

// Minutes from now to 07:00, when everyone wakes (the next one, if it is just gone).
int  rest_minutes_to_morning(void);
// Falling asleep on your feet: a tenth of your money gone, worn out. What it cost.
int  rest_collapse(void);

#endif
