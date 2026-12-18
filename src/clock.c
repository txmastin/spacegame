#include "clock.h"
#include "world.h"

#include <stdio.h>

// 1440 game minutes in 900 real seconds: 10 minutes of day, 5 of night.
#define GAME_MINUTES_PER_SECOND (1440.0f / 900.0f)

void clock_start(void) {
    world.time.minutes = 8 * 60;
    world.time.carry = 0.0f;
}

void clock_tick(float real_seconds) {
    if (real_seconds <= 0.0f) return;
    world.time.carry += real_seconds * GAME_MINUTES_PER_SECOND;
    int whole = (int)world.time.carry;
    if (whole > 0) {
        world.time.minutes += (unsigned)whole;
        world.time.carry -= (float)whole;
    }
}

void clock_advance(int minutes) {
    if (minutes > 0) world.time.minutes += (unsigned)minutes;
}

int clock_day(void)    { return (int)(world.time.minutes / MINUTES_PER_DAY) + 1; }
int clock_hour(void)   { return (int)(world.time.minutes % MINUTES_PER_DAY) / 60; }
int clock_minute(void) { return (int)(world.time.minutes % 60); }

int clock_is_night(void) {
    int h = clock_hour();
    return h < LIGHTS_UP_HOUR || h >= LIGHTS_DOWN_HOUR;
}

// To the five minutes: a ticking minute is just noise.
void clock_format(char* out, int size) {
    snprintf(out, (size_t)size, "Day %d, %02d:%02d", clock_day(), clock_hour(), clock_minute() / 5 * 5);
}
