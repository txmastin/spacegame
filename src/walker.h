#ifndef WALKER_H
#define WALKER_H

/* Someone moving on foot. People about their day go a tile at a time: a
   step is committed when it starts and slides smoothly to the next tile.
   The players move freely (walker_glide): anywhere on the deck, sliding
   along walls, their tile the one under their middle. No graphics here. */

typedef enum {
    FACE_DOWN,
    FACE_UP,
    FACE_LEFT,
    FACE_RIGHT
} Facing;

typedef struct {
    int    x, y;            // the tile they occupy (or are stepping onto)
    int    from_x, from_y;  // the tile they are stepping off
    Facing facing;
    float  progress;        // 0..1 through the current step
    int    moving;
    // Free: where they are exactly, in tiles (x, y is the nearest tile).
    int    free;
    float  fx, fy;
} Walker;

void walker_place(Walker* w, int x, int y, Facing facing);

// dx, dy: the direction held this frame, each -1, 0 or 1, at most one nonzero.
// Holding a direction into something solid just turns to face it.
void walker_update(Walker* w, int dx, int dy, int sprint, float dt);

/* Free movement, a frame at a time: (mx, my) the way held, up to 1 long
   (a stick's tilt), at `speed` tiles a second. Stops at walls and at
   whatever `open` says is in the way, and slides along them; into a doorway
   it lines you up. Turns them the way they go (dx dominant). */
#define WALKER_SPEED        3.85f   // tiles a second, walking
#define WALKER_SPRINT_SPEED 6.90f
void walker_glide(Walker* w, float mx, float my, float speed, float dt, int (*open)(int x, int y));
// Puts a free walker exactly at (fx, fy).
void walker_set_free(Walker* w, float fx, float fy);
/* Whether a body at (fx, fy) fits: none of the tiles it covers are shut
   (`open`), counting only tiles a body at (ox, oy) didn't already cover.
   Exposed for fights, which move people the same way. */
int  walker_fits(float fx, float fy, float ox, float oy, int (*open)(int x, int y));
// One axis at a time, with a nudge to line up for a gap: the same glide on bare floats.
void walker_glide_point(float* fx, float* fy, float vx, float vy, float dt, int (*open)(int x, int y));

// Where to draw them, in fractional tiles.
void walker_position(const Walker* w, float* tx, float* ty);

// The tile directly in front of them.
void walker_facing_tile(const Walker* w, int* x, int* y);

#endif // WALKER_H
