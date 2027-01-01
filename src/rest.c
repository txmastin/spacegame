#include "rest.h"
#include "clock.h"
#include "credits.h"
#include "session.h"
#include "world.h"

#define WAKE_HOUR 7   // minutes_to_morning's (station_mode.c)

int rest_stage(void) {
    int h = clock_hour();
    if (h >= 2 && h < WAKE_HOUR) return REST_ASLEEP;
    if (h == 1) return REST_DROPPING;
    if (h == 0) return REST_TIRED;
    return REST_FINE;
}

int rest_clock_red(void) { return rest_stage() >= REST_DROPPING; }

static int warned = REST_FINE;   // the last stage said, tonight
const char* rest_warning(void) {
    int s = rest_stage();
    if (s == REST_FINE) { warned = REST_FINE; return NULL; }
    if (s <= warned || s == REST_ASLEEP) return NULL;
    warned = s;
    return s == REST_TIRED ? "You're getting tired." : "You are about to fall asleep.";
}

int  rest_exhausted(void) { return world.quick.exhausted != 0; }
void rest_set_exhausted(int on) { world.quick.exhausted = (unsigned char)(on != 0); }
void rest_slept(void) { world.quick.exhausted = 0; warned = REST_FINE; }
float rest_regen_factor(void) { return world.quick.exhausted ? 0.25f : 1.0f; }

int rest_minutes_to_morning(void) {
    int now = clock_hour() * 60 + clock_minute(), wait = WAKE_HOUR * 60 - now;
    if (wait <= 0) wait += 24 * 60;
    return wait;
}

int rest_collapse(void) {
    int lost = credits_get() > 0 ? credits_get() / 10 : 0;   // a tenth (knocked out in a fight is a quarter); none of a debt
    credits_spend(lost);
    world.quick.exhausted = 1;
    warned = REST_FINE;
    return lost;
}

SESSION_STATE(rest, SESSION_VAR(warned))
