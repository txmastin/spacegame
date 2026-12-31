#include "rewind.h"
#include "session.h"

#define SLOTS 96   // about a second and a half at 60 a second: far more than any lag is allowed

typedef struct { Uint32 at; float x, y, z; } Pose;
static Pose poses[SESSION_PLAYERS][SLOTS];
static int  newest[SESSION_PLAYERS], held[SESSION_PLAYERS];

void rewind_record(int who, Uint32 at, float x, float y, float z) {
    if (who < 0 || who >= SESSION_PLAYERS) return;
    int n = (newest[who] + 1) % SLOTS;
    poses[who][n] = (Pose){ at, x, y, z };
    newest[who] = n;
    if (held[who] < SLOTS) held[who]++;
}

void rewind_forget(int who) {
    if (who >= 0 && who < SESSION_PLAYERS) held[who] = 0;
}

int rewind_pose(int who, Uint32 at, float* x, float* y, float* z) {
    if (who < 0 || who >= SESSION_PLAYERS || held[who] < 2) return 0;
    // Newest back: the first at or before `at`, and the one after it.
    const Pose* later = &poses[who][newest[who]];
    if ((Sint32)(at - later->at) >= 0) { *x = later->x; *y = later->y; *z = later->z; return 1; }
    for (int k = 1; k < held[who]; k++) {
        const Pose* p = &poses[who][(newest[who] - k + SLOTS) % SLOTS];
        if ((Sint32)(at - p->at) >= 0) {
            float span = (float)(later->at - p->at);
            float f = span > 0.0f ? (float)(at - p->at) / span : 0.0f;
            *x = p->x + (later->x - p->x) * f;
            *y = p->y + (later->y - p->y) * f;
            *z = p->z + (later->z - p->z) * f;
            return 1;
        }
        later = p;
    }
    return 0;
}
