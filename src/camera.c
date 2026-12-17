#include "camera.h"

#include <math.h>

static float cam_x = 0.0f, cam_y = 0.0f;
static float last_dx = 0.0f, last_dy = 0.0f;

// The game starts pinned: the view turns with the ship, which suits the
// Newtonian flight it boots into. The pause menu toggles it.
static int pinned = 1;
static int pass_open = 0;

/* How much further out the pass target's origin sits than the screen's. */
static float pass_offset_x(void) {
    return (CAMERA_PASS_SIZE - VIEW_WIDTH) / 2.0f;
}
static float pass_offset_y(void) {
    return (CAMERA_PASS_SIZE - VIEW_HEIGHT) / 2.0f;
}

void camera_set_pinned(int value) { pinned = value ? 1 : 0; }
int  camera_is_pinned(void)       { return pinned; }

void camera_begin_pass(void) { if (pinned) pass_open = 1; }
void camera_end_pass(void)   { pass_open = 0; }
int  camera_pass_open(void)  { return pass_open; }

float camera_pass_width(void)  { return pass_open ? CAMERA_PASS_SIZE : VIEW_WIDTH; }
float camera_pass_height(void) { return pass_open ? CAMERA_PASS_SIZE : VIEW_HEIGHT; }

void camera_reset(float world_x, float world_y) {
    cam_x = world_x - VIEW_WIDTH / 2.0f;
    cam_y = world_y - VIEW_HEIGHT / 2.0f;
    last_dx = last_dy = 0.0f;
}

void camera_center_on(float world_x, float world_y) {
    float next_x = world_x - VIEW_WIDTH / 2.0f;
    float next_y = world_y - VIEW_HEIGHT / 2.0f;

    last_dx = next_x - cam_x;
    last_dy = next_y - cam_y;
    cam_x = next_x;
    cam_y = next_y;
}

void camera_world_to_screen(float ship_angle, float world_x, float world_y,
                            float* screen_x, float* screen_y) {
    float sx = world_x - cam_x;
    float sy = world_y - cam_y;

    if (!pinned) {
        *screen_x = sx;
        *screen_y = sy;
        return;
    }

    // The same turn world_pass_end applies, about the middle of the view.
    float turn = -1.5707963f - ship_angle;
    float ca = cosf(turn), sa = sinf(turn);
    float dx = sx - VIEW_WIDTH / 2.0f, dy = sy - VIEW_HEIGHT / 2.0f;

    *screen_x = VIEW_WIDTH  / 2.0f + dx * ca - dy * sa;
    *screen_y = VIEW_HEIGHT / 2.0f + dx * sa + dy * ca;
}

float camera_x(void) { return pass_open ? cam_x - pass_offset_x() : cam_x; }
float camera_y(void) { return pass_open ? cam_y - pass_offset_y() : cam_y; }
float camera_center_x(void) { return cam_x + VIEW_WIDTH / 2.0f; }
float camera_center_y(void) { return cam_y + VIEW_HEIGHT / 2.0f; }
float camera_delta_x(void)  { return last_dx; }
float camera_delta_y(void)  { return last_dy; }
