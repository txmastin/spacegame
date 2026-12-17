#ifndef CLOCK_H
#define CLOCK_H

/* The one clock, shared by every station and by space. A day lasts about 30
   real minutes: 20 with the lights up (06:00-22:00) and 10 dimmed. Travel and
   rest move it forward in jumps. No graphics here. */

#define MINUTES_PER_DAY   1440
#define LIGHTS_UP_HOUR       6
#define LIGHTS_DOWN_HOUR    22

void clock_start(void);                  // a new game: day 1, 08:00
void clock_tick(float real_seconds);     // the clock running in real time
void clock_advance(int minutes);         // travel, rest

int clock_day(void);                     // 1 on the first day
int clock_hour(void);
int clock_minute(void);
int clock_is_night(void);                // lights dimmed

// "Day 3, 21:40"
void clock_format(char* out, int size);

#endif // CLOCK_H
