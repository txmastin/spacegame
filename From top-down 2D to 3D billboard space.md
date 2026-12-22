# From top-down 2D to 3D billboard space

Dec 21, 2026 · @Tucker Mastin

## Overview

The game logic barely changes. Positions gain a z, a camera replaces the scrolling viewport, and the renderer projects each object to the screen, sorts by depth, and draws its sprite scaled and rotated. Every object stays a flat sprite that faces the camera (a billboard).

Each frame:

1. Update the simulation in 3D: the same code as before, with `vec3` in place of `vec2`.
2. Move the camera from input: yaw, pitch, roll, thrust.
3. Project each object into camera space and drop the ones behind the camera.
4. Sort far to near.
5. Draw each sprite at its projected position, scaled by distance and rotated by its projected up vector.

Conventions used below: camera space is x right, y up, z forward. Rendering uses the SDL3 renderer. Angles are in radians, except where SDL asks for degrees.

## Step 1: Promote the world to 3D

Replace `vec2` with `vec3` everywhere in the simulation, and replace each ship’s heading angle with two vectors: where it points and which way is up.

```c
typedef struct { float x, y, z; } vec3;

static vec3  v3(float x, float y, float z) { return (vec3){x, y, z}; }
static vec3  v3add(vec3 a, vec3 b)   { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static vec3  v3sub(vec3 a, vec3 b)   { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static vec3  v3scale(vec3 a, float s){ return v3(a.x * s, a.y * s, a.z * s); }
static float v3dot(vec3 a, vec3 b)   { return a.x * b.x + a.y * b.y + a.z * b.z; }
static vec3  v3cross(vec3 a, vec3 b) {
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static vec3  v3norm(vec3 a) { return v3scale(a, 1.0f / sqrtf(v3dot(a, a))); }

typedef struct {
    vec3 pos;
    vec3 dir;          /* unit forward, replaces the 2D heading angle */
    vec3 up;           /* unit up, perpendicular to dir; drives sprite roll */
    float speed;
    float roll;        /* bank angle around dir, radians */
    float size;        /* world units, sets on-screen size */
    SDL_Texture *tex;
} entity;
```

Migrating existing data:

- Old position (x, y) becomes (x, 0, y). The old top-down plane is now the horizontal plane, a good starting layout.
- Old heading angle θ becomes `dir = v3(sinf(θ), 0, cosf(θ))` and `up = v3(0, 1, 0)`.
- Circle collisions become sphere collisions: the same distance test, with z added.
- AI that turned by angle should steer by vector instead: nudge `dir` toward the target and renormalize. This also gives you pitch for free.

```c
/* steer toward a target; turn_rate in 1/s */
vec3 to = v3norm(v3sub(target, e->pos));
e->dir = v3norm(v3add(e->dir, v3scale(to, turn_rate * dt)));
e->pos = v3add(e->pos, v3scale(e->dir, e->speed * dt));
```

## Step 2: Add a 6DOF camera

The camera is a position plus three perpendicular unit vectors. Every rotation turns one pair of them inside the plane they span, which means no Euler angles and no gimbal lock.

```c
typedef struct { vec3 pos, fwd, up, right; } camera;

/* rotate a toward b by t radians, inside the plane of a and b */
static void turn_pair(vec3 *a, vec3 *b, float t) {
    float c = cosf(t), s = sinf(t);
    vec3 na = v3add(v3scale(*a, c), v3scale(*b, s));
    vec3 nb = v3sub(v3scale(*b, c), v3scale(*a, s));
    *a = na; *b = nb;
}

void cam_yaw  (camera *c, float t) { turn_pair(&c->fwd, &c->right, t); }
void cam_pitch(camera *c, float t) { turn_pair(&c->fwd, &c->up,    t); }
void cam_roll (camera *c, float t) { turn_pair(&c->up,  &c->right, t); }

/* call once per frame so rounding error never skews the basis */
void cam_fix(camera *c) {
    c->fwd   = v3norm(c->fwd);
    c->right = v3norm(v3cross(c->up, c->fwd));
    c->up    = v3cross(c->fwd, c->right);
}
```

Start with `fwd = (0,0,1)`, `up = (0,1,0)`, `right = (1,0,0)`. Map the mouse or right stick to yaw and pitch, shoulder buttons or Q/E to roll, and the throttle to `pos += fwd * speed * dt`.

## Step 3: Project to the screen

Projection is three dot products and a divide. Take the offset d from the camera to the object and measure it along the camera’s axes, which gives camera-space coordinates (x, y, z). Then divide by depth:

```latex
s_x = \frac{W}{2} + F\,\frac{x}{z}, \qquad s_y = \frac{H}{2} - F\,\frac{y}{z}, \qquad F = \frac{W/2}{\tan(\mathrm{fov}/2)}
```

F is the focal length in pixels. The same factor F/z sets the sprite’s on-screen size.

```c
#define NEAR 1.5f

typedef struct { float sx, sy, scale, depth; } proj;

bool project(const camera *c, vec3 p, proj *out) {
    vec3  d = v3sub(p, c->pos);
    float z = v3dot(d, c->fwd);
    if (z < NEAR) return false;               /* behind or too close */
    out->scale = FOCAL / z;
    out->sx    = SCREEN_W * 0.5f + v3dot(d, c->right) * out->scale;
    out->sy    = SCREEN_H * 0.5f - v3dot(d, c->up)    * out->scale;
    out->depth = z;
    return true;
}
```

Skip anything whose sprite lands fully off screen before drawing it.

## Step 4: Depth sort and draw

Use the painter’s algorithm: collect everything visible, sort by depth from far to near, and draw in that order. There’s no depth buffer, because each sprite is flat.

```c
typedef struct { entity *e; proj p; } drawitem;

static int far_first(const void *a, const void *b) {
    float da = ((const drawitem *)a)->p.depth, db = ((const drawitem *)b)->p.depth;
    return (da < db) - (da > db);
}

int n = 0;
for (int i = 0; i < num_entities; i++)
    if (project(&cam, ents[i].pos, &items[n].p)) items[n++].e = &ents[i];
qsort(items, n, sizeof *items, far_first);

for (int i = 0; i < n; i++) {
    entity *e = items[i].e;  proj *p = &items[i].p;
    float w = e->size * p->scale;
    float h = w * tex_h(e->tex) / tex_w(e->tex);
    if (w > MAX_SPRITE_PX) continue;            /* filling the screen: skip */
    float alpha = fmaxf(0.3f, 1.0f - p->depth / FOG_DIST);
    if (p->depth < 8.0f) alpha *= (p->depth - NEAR) / (8.0f - NEAR);  /* fade, don't pop */
    SDL_SetTextureAlphaModFloat(e->tex, alpha);
    SDL_FRect dst = { p->sx - w * 0.5f, p->sy - h * 0.5f, w, h };
    SDL_RenderTextureRotated(ren, e->tex, NULL, &dst,
                             sprite_angle_deg(&cam, e->up), NULL, SDL_FLIP_NONE);
}
```

For the uniform-pixel look, render at a low logical resolution and upscale with nearest-neighbor sampling:

```c
SDL_SetRenderLogicalPresentation(ren, 320, 180, SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);   /* for every sprite texture */
```

Snap `dst.x` and `dst.y` to whole pixels (`floorf`) so sprites don’t shimmer as they move.

## Step 5: Rotate sprites for roll and banking

One formula handles both your own roll and other ships’ roll. Project the object’s up vector onto the screen, then rotate the sprite so its top points that way:

```c
/* SDL3 wants degrees, clockwise positive (screen y points down) */
float sprite_angle_deg(const camera *c, vec3 up) {
    return atan2f(v3dot(up, c->right), v3dot(up, c->up)) * (180.0f / SDL_PI_F);
}
```

- When you roll, `c->right` and `c->up` turn, so every sprite rotates and the scene rolls around you correctly.
- When another ship rolls, only its `up` changes, so only that sprite rotates.
- Static objects such as stations keep `up = (0,1,0)`. Tumbling asteroids rotate their `up` around a fixed random axis each frame.

Ships banking into turns: measure how fast `dir` is turning, ease `roll` toward a bank proportional to it, and rebuild `up` from a level reference.

```c
vec3 old_dir = e->dir;
/* ... steering from Step 1 updates e->dir ... */

vec3 ref = v3sub(v3(0, 1, 0), v3scale(e->dir, e->dir.y));   /* world up, made perpendicular to dir */
ref = v3dot(ref, ref) < 1e-6f ? v3(1, 0, 0) : v3norm(ref);

float turn   = v3dot(v3cross(old_dir, e->dir), ref) / dt;    /* yaw rate, rad/s */
float target = SDL_clamp(-turn * 2.2f, -1.1f, 1.1f);           /* bank up to ~63 degrees */
e->roll += (target - e->roll) * fminf(1.0f, 3.0f * dt);

e->up = v3add(v3scale(ref, cosf(e->roll)),
              v3scale(v3cross(e->dir, ref), sinf(e->roll)));
```

For a barrel roll, set `e->roll += spin * dt` in place of the easing line.

## Step 6: Stars, planets and depth cues

Stars and distant planets sit at infinity. Store only a unit direction for each, never a position, and project the direction with the camera position left out. Flying then never brings them closer, and they move only when you turn, which sells the scale.

```c
float z = v3dot(d, cam.fwd);
if (z > 0.05f) {
    float sx = SCREEN_W * 0.5f + v3dot(d, cam.right) / z * FOCAL;
    float sy = SCREEN_H * 0.5f - v3dot(d, cam.up)    / z * FOCAL;
    /* stars: one pixel; planets: a fixed-size sprite, rotated by sprite_angle_deg too */
}
```

Draw these first, before the sorted list.

Flat sprites need help to read as 3D. These cues do the most for the least work:

- Engine trails: spawn a particle behind each ship every frame (position = ship pos − dir × 2.5), give it about 1 s of life, and project and sort it like any entity. Trails show each ship’s 3D heading, which a camera-facing sprite can’t.
- Fog: fade alpha with depth (Step 4), so distance reads at a glance.
- Local wrap: keep asteroids and dust in a box around the camera, and when one drifts more than half the box away, move it to the far side. A small set of objects then feels endless.
- Speed dust: a few dozen tiny one-pixel motes close by give strong motion parallax when you thrust or turn.

## Gotchas

- Pixel crawl on rotation. Nearest-neighbor rotation by arbitrary angles makes pixel-art edges shimmer. The fix is to pre-rotate each sprite into 16–32 frames with RotSprite at build time and pick the closest frame, then let `SDL_RenderTextureRotated` cover only the small leftover angle.
- Roll is the only real rotation. In-plane rotation shows roll as seen from the camera, but not another ship’s pitch or yaw. Trails carry heading. Optionally, spend the rotation on heading instead, turning the nose toward the ship’s on-screen velocity.
- Big objects. Stations and capital ships visibly fail to turn as you fly past. Keep them far away, make them low-poly, or use sprite stacking for fake volume.
- Sign mistakes. If the scene rolls the wrong way or turning feels mirrored, the handedness is flipped somewhere. Swap the `v3cross` argument order in `cam_fix` and in the bank code together, not one at a time.
- Draw order ties. Two sprites at nearly the same depth can flicker as they trade places. Add a tiny per-entity bias to the sort key.
