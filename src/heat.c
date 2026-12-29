#include "session.h"
#include "heat.h"

#include <SDL.h>

static float heat = 0.0f;
static Uint32 locked_until = 0, last_heat = 0, last_update = 0;

void heat_reset(void) { heat = 0.0f; locked_until = 0; }

int heat_locked(void) { return locked_until != 0; }

float heat_level(void) { return heat; }

void heat_add(float amount) {
    if (locked_until || amount <= 0.0f) return;
    Uint32 now = SDL_GetTicks();
    heat += amount;
    last_heat = now;
    if (heat >= 1.0f) {   // too hot: everything on the bar shuts down
        heat = 1.0f;
        locked_until = now + HEAT_LOCK_MS;
    }
}

void heat_update(void) {
    Uint32 now = SDL_GetTicks();
    float dt = last_update ? (now - last_update) / 1000.0f : 0.0f;
    if (dt > 0.1f) dt = 0.1f;
    last_update = now;
    if (locked_until) {
        if (now >= locked_until) { locked_until = 0; heat = 0.0f; }
        else heat = (locked_until - now) / (float)HEAT_LOCK_MS;   // venting
        return;
    }
    if (now - last_heat >= HEAT_COOL_DELAY_MS) {
        heat -= HEAT_COOL_PER_SEC * dt;
        if (heat < 0.0f) heat = 0.0f;
    }
}

/* Split screen: one player's energy weapons' heat (session.h). */
SESSION_STATE(heat,
    SESSION_VAR(heat) SESSION_VAR(locked_until) SESSION_VAR(last_heat) SESSION_VAR(last_update))
