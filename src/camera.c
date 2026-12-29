#include "session.h"
#include "camera.h"

#include <math.h>

static float cam_x = 0.0f, cam_y = 0.0f;
static float last_dx = 0.0f, last_dy = 0.0f;

/* Space is seen from the cockpit, and only from there. The 2D draw code each
   object is drawn with still works in screen pixels from a camera corner, so
   that corner is kept -- centred on the ship -- and a pushed origin lets the
   3D view put any one object in a cell of its own (view3d.c). */
static int origin_pushed = 0;
static float origin_x = 0.0f, origin_y = 0.0f;

int camera_is_cockpit(void) { return 1; }

void camera_begin_pass(void) {}
void camera_end_pass(void)   {}
int  camera_pass_open(void)  { return 0; }
float camera_pass_width(void)  { return VIEW_WIDTH; }
float camera_pass_height(void) { return VIEW_HEIGHT; }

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

float camera_x(void) { return origin_pushed ? origin_x : cam_x; }
float camera_y(void) { return origin_pushed ? origin_y : cam_y; }
float camera_center_x(void) { return cam_x + VIEW_WIDTH / 2.0f; }
float camera_center_y(void) { return cam_y + VIEW_HEIGHT / 2.0f; }
float camera_delta_x(void)  { return last_dx; }
float camera_delta_y(void)  { return last_dy; }

void camera_push_origin(float x, float y) { origin_pushed = 1; origin_x = x; origin_y = y; }
void camera_pop_origin(void)              { origin_pushed = 0; }
int  camera_origin_pushed(void)           { return origin_pushed; }

/* ---- the cockpit camera ----

   The pilot's eye, in the hull and turned with it: looking along its forward
   axis, its up axis up the screen. A point's offset from the eye, measured
   along forward, right and up, is its depth and where it sits across and up
   the screen; dividing by the depth is the perspective. */
#define EYE_UP     CAMERA_EYE_UP
/* The world's reaches were made for the flat view, where a mining beam of 100
   or a scoop of 26 is a fair way across the screen. From the seat at that
   scale everything you can touch would be under your nose. So the eye sees
   every distance this many times larger -- which is the same as seeing
   everything that much smaller: what is in reach sits out in front. */
#define EYE_REACH  4.0f

static Vec3 eye_pos = { 0, 0, 0 }, eye_fwd = { 0, -1, 0 }, eye_up = { 0, 0, 1 }, eye_right = { 1, 0, 0 };

void camera_set_eye(float x, float y, float z, Vec3 fwd, Vec3 up) {
    eye_fwd = v3norm(fwd);
    eye_right = v3norm(v3cross(up, eye_fwd));
    eye_up = v3cross(eye_fwd, eye_right);
    eye_pos = v3add(v3(x, y, z), v3scale(eye_up, EYE_UP));
}

Vec3 camera_eye_fwd(void)   { return eye_fwd; }
Vec3 camera_eye_up(void)    { return eye_up; }
Vec3 camera_eye_right(void) { return eye_right; }
Vec3 camera_eye_pos(void)   { return eye_pos; }

int camera_project(float world_x, float world_y, float world_z, CameraProjection* out) {
    Vec3 d = v3scale(v3sub(v3(world_x, world_y, world_z), eye_pos), EYE_REACH);
    float z = v3dot(d, eye_fwd);
    if (z < CAMERA_NEAR) return 0;
    out->depth = z;
    out->scale = CAMERA_FOCAL / z;
    out->sx = VIEW_WIDTH / 2.0f + v3dot(d, eye_right) * out->scale;
    out->sy = VIEW_HEIGHT / 2.0f - v3dot(d, eye_up) * out->scale;
    return 1;
}

int camera_project_direction(float dx, float dy, float dz, float* sx, float* sy) {
    Vec3 d = v3(dx, dy, dz);
    float z = v3dot(d, eye_fwd);
    if (z < 0.05f) return 0;
    *sx = VIEW_WIDTH / 2.0f + v3dot(d, eye_right) / z * CAMERA_FOCAL;
    *sy = VIEW_HEIGHT / 2.0f - v3dot(d, eye_up) / z * CAMERA_FOCAL;
    return 1;
}

void camera_world_to_screen(float world_x, float world_y, float world_z, float* screen_x, float* screen_y) {
    CameraProjection p;
    if (camera_project(world_x, world_y, world_z, &p)) {
        *screen_x = p.sx;
        *screen_y = p.sy;
        return;
    }
    /* Behind: well off the screen on the side it is round to, so an edge
       marker points the way to turn to it. */
    Vec3 d = v3sub(v3(world_x, world_y, world_z), eye_pos);
    float across = v3dot(d, eye_right), upward = v3dot(d, eye_up);
    float len = sqrtf(across * across + upward * upward);
    if (len < 0.001f) { across = 0.0f; upward = -1.0f; len = 1.0f; }   // dead astern: below
    *screen_x = VIEW_WIDTH / 2.0f + across / len * 4000.0f;
    *screen_y = VIEW_HEIGHT / 2.0f - upward / len * 4000.0f;
}

void camera_gunsight(float* sx, float* sy) {
    /* Straight down the line from your eye: what sits under it is what the
       mining beam meets, at any range (mining.c aims from the eye). Rounds
       leave a touch below, which shows only right up close. */
    Vec3 p = v3add(eye_pos, v3scale(eye_fwd, 300.0f));
    CameraProjection q;
    if (camera_project(p.x, p.y, p.z, &q)) { *sx = q.sx; *sy = q.sy; }
    else { *sx = VIEW_WIDTH / 2.0f; *sy = VIEW_HEIGHT / 2.0f; }
}

// How the view is rolled against the old map's up: for things that only lie on it.
float camera_roll(void) {
    return atan2f(-eye_right.z, eye_up.z);
}

/* Split screen: one player's camera: where it looks from and how (session.h). */
SESSION_STATE(camera,
    SESSION_VAR(cam_x) SESSION_VAR(cam_y) SESSION_VAR(last_dx) SESSION_VAR(last_dy)
    SESSION_VAR(origin_pushed) SESSION_VAR(origin_x) SESSION_VAR(origin_y) SESSION_VAR(eye_pos)
    SESSION_VAR(eye_fwd) SESSION_VAR(eye_up) SESSION_VAR(eye_right))
