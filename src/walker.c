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
    w->fx = (float)x;
    w->fy = (float)y;
    w->free = 0;   // on the tile; the next glide frees them from it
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
    if (w->free) { *tx = w->fx; *ty = w->fy; return; }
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

/* ---- free movement ----

   A body is a box round its middle, (fx + 0.5, fy + 0.5): narrower than a
   tile, so it goes through a doorway one wide, and short, so it walks close
   under a wall's front. */
#define BODY_HALF_W 0.30f
#define BODY_HALF_H 0.26f
#define LINE_UP     0.48f   // how far off a gap's middle you are still lined up into it

#include <math.h>

static void covered(float fx, float fy, int* x0, int* y0, int* x1, int* y1) {
    float cx = fx + 0.5f, cy = fy + 0.5f;
    *x0 = (int)floorf(cx - BODY_HALF_W); *x1 = (int)floorf(cx + BODY_HALF_W);
    *y0 = (int)floorf(cy - BODY_HALF_H); *y1 = (int)floorf(cy + BODY_HALF_H);
}

int walker_fits(float fx, float fy, float ox, float oy, int (*open)(int x, int y)) {
    int x0, y0, x1, y1, a0, b0, a1, b1;
    covered(fx, fy, &x0, &y0, &x1, &y1);
    covered(ox, oy, &a0, &b0, &a1, &b1);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (x >= a0 && x <= a1 && y >= b0 && y <= b1) continue;   // already in it: never stuck
            if (!open(x, y)) return 0;
        }
    return 1;
}

// One axis: as far as it goes. Returns 1 if it went all the way.
static int slide(float* fx, float* fy, float dx, float dy, int (*open)(int x, int y)) {
    if (dx == 0.0f && dy == 0.0f) return 1;
    if (walker_fits(*fx + dx, *fy + dy, *fx, *fy, open)) { *fx += dx; *fy += dy; return 1; }
    // Part of the way: up to the wall, in a few bites.
    for (int k = 3; k >= 1; k--) {
        float t = k / 4.0f;
        if (walker_fits(*fx + dx * t, *fy + dy * t, *fx, *fy, open)) { *fx += dx * t; *fy += dy * t; break; }
    }
    return 0;
}

void walker_glide_point(float* fx, float* fy, float vx, float vy, float dt, int (*open)(int x, int y)) {
    float dx = vx * dt, dy = vy * dt;
    // In small steps, so a fast frame can't jump a wall.
    int steps = (int)ceilf(fmaxf(fabsf(dx), fabsf(dy)) / 0.2f);
    if (steps < 1) steps = 1;
    dx /= steps; dy /= steps;
    for (int s = 0; s < steps; s++) {
        int went_x = slide(fx, fy, dx, 0.0f, open);
        int went_y = slide(fx, fy, 0.0f, dy, open);
        /* Blocked one way with nothing held the other: line up with the
           tile you are mostly in, if it is open ahead, and slip past. */
        float step = fmaxf(fabsf(dx), fabsf(dy));
        if (!went_x && fabsf(dy) < 1e-4f) {
            float mid = floorf(*fy + 0.5f), off = mid - *fy;
            int ahead = (int)floorf(*fx + 0.5f + (dx > 0 ? 1.0f : -1.0f) * (BODY_HALF_W + 0.3f));
            if (fabsf(off) < LINE_UP && fabsf(off) > 1e-3f && open(ahead, (int)mid))
                slide(fx, fy, 0.0f, fabsf(off) < step ? off : (off > 0 ? step : -step), open);
        }
        if (!went_y && fabsf(dx) < 1e-4f) {
            float mid = floorf(*fx + 0.5f), off = mid - *fx;
            int ahead = (int)floorf(*fy + 0.5f + (dy > 0 ? 1.0f : -1.0f) * (BODY_HALF_H + 0.3f));
            if (fabsf(off) < LINE_UP && fabsf(off) > 1e-3f && open((int)mid, ahead))
                slide(fx, fy, fabsf(off) < step ? off : (off > 0 ? step : -step), 0.0f, open);
        }
    }
}

void walker_set_free(Walker* w, float fx, float fy) {
    w->free = 1;
    w->fx = fx;
    w->fy = fy;
    w->x = w->from_x = (int)floorf(fx + 0.5f);
    w->y = w->from_y = (int)floorf(fy + 0.5f);
    w->progress = 0.0f;
}

void walker_glide(Walker* w, float mx, float my, float speed, float dt, int (*open)(int x, int y)) {
    if (!w->free) walker_set_free(w, (float)w->x, (float)w->y);
    float len = sqrtf(mx * mx + my * my);
    if (len > 1.0f) { mx /= len; my /= len; len = 1.0f; }
    if (len < 0.05f) { w->moving = 0; return; }
    float was_x = w->fx, was_y = w->fy;
    walker_glide_point(&w->fx, &w->fy, mx * speed, my * speed, dt, open);
    w->facing = fabsf(mx) >= fabsf(my) ? (mx > 0 ? FACE_RIGHT : FACE_LEFT) : (my > 0 ? FACE_DOWN : FACE_UP);
    w->moving = fabsf(w->fx - was_x) + fabsf(w->fy - was_y) > 1e-4f;
    w->x = w->from_x = (int)floorf(w->fx + 0.5f);
    w->y = w->from_y = (int)floorf(w->fy + 0.5f);
}
