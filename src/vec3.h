#ifndef VEC3_H
#define VEC3_H

#include <math.h>

/* Space is 3D: x and y run across what was the flat map (y down it), z is
   height off that old plane. An orientation is three unit axes at right
   angles: forward, up, and right = up x forward. */
typedef struct { float x, y, z; } Vec3;

static inline Vec3  v3(float x, float y, float z)   { Vec3 v = { x, y, z }; return v; }
static inline Vec3  v3add(Vec3 a, Vec3 b)           { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline Vec3  v3sub(Vec3 a, Vec3 b)           { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline Vec3  v3scale(Vec3 a, float s)        { return v3(a.x * s, a.y * s, a.z * s); }
static inline float v3dot(Vec3 a, Vec3 b)           { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec3  v3cross(Vec3 a, Vec3 b) {
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline float v3len(Vec3 a)                   { return sqrtf(v3dot(a, a)); }
static inline Vec3  v3norm(Vec3 a) {
    float l = v3len(a);
    return l > 1e-6f ? v3scale(a, 1.0f / l) : v3(1.0f, 0.0f, 0.0f);
}
// Squared distance and distance between two points given as coordinates.
static inline float dist2_3(float ax, float ay, float az, float bx, float by, float bz) {
    float dx = ax - bx, dy = ay - by, dz = az - bz;
    return dx * dx + dy * dy + dz * dz;
}
static inline float dist3(float ax, float ay, float az, float bx, float by, float bz) {
    return sqrtf(dist2_3(ax, ay, az, bx, by, bz));
}

/* Any unit vector at right angles to `a`: for the sides of something that
   has only a direction (a pirate's nose on you, a shot in flight). */
static inline Vec3 v3perp(Vec3 a) {
    Vec3 ref = fabsf(a.z) < 0.9f ? v3(0, 0, 1) : v3(1, 0, 0);
    return v3norm(v3cross(ref, a));
}

/* Turn a toward b by t radians, inside the plane the two span (both unit and
   at right angles): how an orientation pitches, yaws and rolls. */
static inline void v3turn_pair(Vec3* a, Vec3* b, float t) {
    float c = cosf(t), s = sinf(t);
    Vec3 na = v3add(v3scale(*a, c), v3scale(*b, s));
    Vec3 nb = v3sub(v3scale(*b, c), v3scale(*a, s));
    *a = na;
    *b = nb;
}

/* A direction a random amount off `dir`, up to `spread` radians: a gun's
   scatter, in a cone rather than a fan. */
static inline Vec3 v3scatter(Vec3 dir, float spread, float r1, float r2) {
    // r1, r2 in 0..1: how far off, and which way round.
    Vec3 side = v3perp(dir), up = v3cross(dir, side);
    float off = spread * sqrtf(r1), round = r2 * 6.2831853f;
    Vec3 tilt = v3add(v3scale(side, cosf(round)), v3scale(up, sinf(round)));
    return v3norm(v3add(v3scale(dir, cosf(off)), v3scale(tilt, sinf(off))));
}

#endif // VEC3_H
