#include "walker.h"
#include "station_map.h"

// Walking keeps pace with people going about their business (people.c's
// COMMUTE_STEP); running is what walking used to be, and a tenth quicker.
#define STEP_SECONDS        0.26f
#define SPRINT_STEP_SECONDS (0.16f / 1.1f)

static void facing_delta(Facing f, int* dx, int* dy) {
    *dx = (f == FACE_RIGHT) - (f == FACE_LEFT);
    *dy = (f == FACE_DOWN)  - (f == FACE_UP);
}

static Facing facing_for(int dx, int dy) {
    if (dx < 0) return FACE_LEFT;
    if (dx > 0) return FACE_RIGHT;
    if (dy < 0) return FACE_UP;
    return FACE_DOWN;
}

void walker_place(Walker* w, int x, int y, Facing facing) {
    w->x = w->from_x = x;
    w->y = w->from_y = y;
    w->facing = facing;
    w->progress = 0.0f;
    w->moving = 0;
}

// Turns toward (dx, dy) and starts a step if the tile is free.
static int try_step(Walker* w, int dx, int dy) {
    w->facing = facing_for(dx, dy);
    if (!station_map_walkable(w->x + dx, w->y + dy)) return 0;

    w->from_x = w->x;
    w->from_y = w->y;
    w->x += dx;
    w->y += dy;
    w->moving = 1;
    return 1;
}

void walker_update(Walker* w, int dx, int dy, int sprint, float dt) {
    int held = (dx != 0 || dy != 0);

    if (!w->moving) {
        if (held && try_step(w, dx, dy)) w->progress = 0.0f;
        return;
    }

    w->progress += dt / (sprint ? SPRINT_STEP_SECONDS : STEP_SECONDS);
    if (w->progress < 1.0f) return;

    // Arrived. Chain straight into the next step while a direction is held,
    // carrying the overshoot so a long walk does not hitch at every tile.
    float carry = w->progress - 1.0f;
    w->moving = 0;
    w->progress = 0.0f;
    w->from_x = w->x;
    w->from_y = w->y;

    if (held && try_step(w, dx, dy)) w->progress = carry;
}

void walker_position(const Walker* w, float* tx, float* ty) {
    if (!w->moving) {
        *tx = (float)w->x;
        *ty = (float)w->y;
        return;
    }
    *tx = w->from_x + (w->x - w->from_x) * w->progress;
    *ty = w->from_y + (w->y - w->from_y) * w->progress;
}

void walker_facing_tile(const Walker* w, int* x, int* y) {
    int dx, dy;
    facing_delta(w->facing, &dx, &dy);
    *x = w->x + dx;
    *y = w->y + dy;
}
