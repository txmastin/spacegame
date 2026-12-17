#ifndef WALKER_H
#define WALKER_H

/* Someone moving on foot, one tile at a time. A step is committed when it
   starts and slides smoothly to the next tile, so the logical position is
   always a whole tile -- which is what grid combat will need -- while the
   drawn position never jumps. No graphics here. */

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
} Walker;

void walker_place(Walker* w, int x, int y, Facing facing);

// dx, dy: the direction held this frame, each -1, 0 or 1, at most one nonzero.
// Holding a direction into something solid just turns to face it.
void walker_update(Walker* w, int dx, int dy, int sprint, float dt);

// Where to draw them, in fractional tiles.
void walker_position(const Walker* w, float* tx, float* ty);

// The tile directly in front of them.
void walker_facing_tile(const Walker* w, int* x, int* y);

#endif // WALKER_H
