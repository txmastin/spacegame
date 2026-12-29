#ifndef CAMERA_H
#define CAMERA_H

#include "vec3.h"

// The world is unbounded; the camera is the window onto it. Entities are stored
// in world coordinates and rendering subtracts the camera to get screen pixels.

// The window, always this size.
#define SCREEN_WIDTH  1920
#define SCREEN_HEIGHT 1080

/* The view being drawn: the whole window, or one player's half of it in split
   screen (view.h). Everything that lays itself out on screen goes by these. */
extern int view_w, view_h;
#define VIEW_WIDTH  view_w
#define VIEW_HEIGHT view_h

// How far past the view an entity may drift before it stops being our problem.
// These are deliberately well beyond the screen so the surroundings stay
// coherent: things you fly past are still there when you turn around.
#define CAMERA_EYE_UP 6.0f   // the eye sits a little above the guns, so shots rise from below
#define DESPAWN_ASTEROID_RADIUS   7950.0f
#define DESPAWN_ENEMY_RADIUS      8700.0f
#define DESPAWN_PROJECTILE_RADIUS 5000.0f

// Ring just outside the view where new arrivals appear.
#define SPAWN_MARGIN 140.0f

/* Space is seen from the cockpit: the pilot's eye, in the hull and turned
   with it (camera_set_eye each frame). Every object is drawn as a sprite
   standing up to face it (view3d.c), with the dashboard round it (cockpit.c). */
int  camera_is_cockpit(void);     // always, now; kept for code that asks

/* What is left of the flat camera, for the 2D draw code the 3D view reuses:
   a corner of the view, centred on the ship. */
void  camera_begin_pass(void);
void  camera_end_pass(void);
int   camera_pass_open(void);
float camera_pass_width(void);
float camera_pass_height(void);
void  camera_reset(float world_x, float world_y);
void  camera_center_on(float world_x, float world_y);
float camera_x(void);          // world coord of the view's left edge
float camera_y(void);          // world coord of the view's top edge
float camera_center_x(void);
float camera_center_y(void);
float camera_delta_x(void);
float camera_delta_y(void);

/* Draw one object into a cell of its own: while an origin is pushed,
   camera_x()/camera_y() report it, so the existing draw code puts the object
   wherever the cell is, and nothing culls it against the screen. */
void camera_push_origin(float x, float y);
void camera_pop_origin(void);
int  camera_origin_pushed(void);

/* ---- the cockpit camera ---- */
#define CAMERA_FOCAL 1371.0f      // pixels: a 70 degree view across the screen
#define CAMERA_NEAR    24.0f      // nothing closer than this is drawn
typedef struct { float sx, sy, scale, depth; } CameraProjection;

// Put the eye in the hull: its middle, and which way it faces.
void camera_set_eye(float x, float y, float z, Vec3 fwd, Vec3 up);
Vec3 camera_eye_fwd(void);
Vec3 camera_eye_up(void);
Vec3 camera_eye_right(void);
Vec3 camera_eye_pos(void);    // where the eye is, in the world
// Where a world point lands on screen. 0 when it is behind the eye.
int  camera_project(float world_x, float world_y, float world_z, CameraProjection* out);
// A direction from the eye (stars), with no position: 0 when behind.
int  camera_project_direction(float dx, float dy, float dz, float* sx, float* sy);
/* World point to screen pixels for HUD marks: behind the eye, somewhere well
   off the screen on the side it lies, so an edge arrow points the way to turn. */
void camera_world_to_screen(float world_x, float world_y, float world_z, float* screen_x, float* screen_y);
// Where the guns' line crosses the field ahead, on screen.
void camera_gunsight(float* sx, float* sy);
// How the view is rolled against the old map's up.
float camera_roll(void);

#endif // CAMERA_H
