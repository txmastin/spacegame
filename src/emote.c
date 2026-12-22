#include "emote.h"

#include <SDL.h>
#include <math.h>

#include "music.h"

#define EMOTES_MAX 4

static const int LENGTH_MS[MOOD_COUNT] = { 0, 420, 460, 520 };

static struct {
    int    who;
    Mood   mood;
    Uint32 start;     // when it begins (may be ahead)
    int    sounded;
} active[EMOTES_MAX];

void emote_play(int who, Mood mood, int delay_ms) {
    if (mood <= MOOD_NONE || mood >= MOOD_COUNT) return;
    // One at a time each: a new one takes over theirs, else a free slot,
    // else the oldest.
    int slot = -1;
    for (int i = 0; i < EMOTES_MAX && slot < 0; i++)
        if (active[i].mood != MOOD_NONE && active[i].who == who) slot = i;
    for (int i = 0; i < EMOTES_MAX && slot < 0; i++)
        if (active[i].mood == MOOD_NONE) slot = i;
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < EMOTES_MAX; i++)
            if ((Sint32)(active[i].start - active[slot].start) < 0) slot = i;
    }
    active[slot].who = who;
    active[slot].mood = mood;
    active[slot].start = SDL_GetTicks() + (Uint32)(delay_ms < 0 ? 0 : delay_ms);
    active[slot].sounded = 0;
}

int emote_pose(int who, int* dx, int* dy, int* dw, int* dh) {
    *dx = *dy = *dw = *dh = 0;
    Uint32 now = SDL_GetTicks();
    for (int i = 0; i < EMOTES_MAX; i++) {
        if (active[i].mood == MOOD_NONE || active[i].who != who) continue;
        if ((Sint32)(now - active[i].start) < 0) return 0;   // not yet
        float len = (float)LENGTH_MS[active[i].mood];
        float t = (now - active[i].start) / len;              // 0..1
        if (t >= 1.0f) { active[i].mood = MOOD_NONE; return 0; }
        if (!active[i].sounded) { sound_emote(active[i].mood); active[i].sounded = 1; }
        const float PI = 3.14159265f;
        switch (active[i].mood) {
            case MOOD_GOOD: {
                // Two hops, the second a little lower; squashed a touch on landing.
                float hop = fabsf(sinf(t * 2.0f * PI));
                *dy = -(int)(hop * (t < 0.5f ? 16.0f : 11.0f));
                if (hop < 0.25f) { *dw = 3; *dh = -3; }
                break;
            }
            case MOOD_NEUTRAL: {
                // Down and wide, then up and narrow, then settle: one huff.
                float s;
                if (t < 0.25f)      s = -(t / 0.25f);                   // squash in
                else if (t < 0.5f)  s = -1.0f + 2.2f * ((t - 0.25f) / 0.25f);   // puff out
                else                s = 1.2f * (1.0f - (t - 0.5f) / 0.5f);    // let it go
                *dh = (int)(s * 9.0f);
                *dw = (int)(-s * 7.0f);
                break;
            }
            case MOOD_BAD:
                // Side to side, twice, dying away.
                *dx = (int)(sinf(t * 4.0f * PI) * 7.0f * (1.0f - t * 0.6f));
                break;
            default:
                break;
        }
        return 1;
    }
    return 0;
}
