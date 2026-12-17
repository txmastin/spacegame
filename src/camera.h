#ifndef CAMERA_H
#define CAMERA_H

// The world is unbounded; the camera is the window onto it. Entities are stored
// in world coordinates and rendering subtracts the camera to get screen pixels.

#define VIEW_WIDTH  1920
#define VIEW_HEIGHT 1080

// How far past the view an entity may drift before it stops being our problem.
// These are deliberately well beyond the screen so the surroundings stay
// coherent: things you fly past are still there when you turn around.
#define DESPAWN_ASTEROID_RADIUS   1700.0f
#define DESPAWN_ENEMY_RADIUS      2800.0f
#define DESPAWN_PROJECTILE_RADIUS 1600.0f

// Ring just outside the view where new arrivals appear.
#define SPAWN_MARGIN 140.0f

/* Two ways to hold the camera. Fixed keeps the world square to the screen and
   lets the hull turn within it; pinned turns the whole view instead, so the
   ship's nose always points up the screen. The world pass is rendered into a
   square target big enough to cover the screen at any rotation. */
#define CAMERA_PASS_SIZE 2208   /* >= the 1920x1080 diagonal, rounded up */

void camera_set_pinned(int pinned);
int  camera_is_pinned(void);

/* Bracket the world drawing. While a pinned pass is open the camera reports the
   larger target's origin, so every existing draw call lands in the right place
   with no changes of its own. */
void camera_begin_pass(void);
void camera_end_pass(void);
int  camera_pass_open(void);

// The extent the starfield wraps within: the screen, or the pass target.
float camera_pass_width(void);
float camera_pass_height(void);

/* World point to screen pixels, including the view's own rotation when the
   camera is pinned. HUD marks that point at something in the world have to go
   through this or they drift away from what they are pointing at. */
void camera_world_to_screen(float ship_angle, float world_x, float world_y,
                            float* screen_x, float* screen_y);

void camera_reset(float world_x, float world_y);
void camera_center_on(float world_x, float world_y);

float camera_x(void);          // world coord of the view's left edge
float camera_y(void);          // world coord of the view's top edge
float camera_center_x(void);
float camera_center_y(void);

// How far the camera moved on the last update, for motion-streaked stars.
float camera_delta_x(void);
float camera_delta_y(void);

#endif // CAMERA_H
