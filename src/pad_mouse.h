#ifndef PAD_MOUSE_H
#define PAD_MOUSE_H

// On the key presses this makes up, so they are not taken for the keyboard in use.
#define PAD_MOUSE_MARK 0x50AD

#include <SDL.h>

/* A controller as a mouse, for the screens that are worked with one (the
   decorators): player 1's left stick moves a cursor, A is the left button
   (hold it and move to drag), and the other buttons press the keys the
   screen gives them. It feeds the screen the same SDL events a mouse and
   keyboard would, so the screen needs nothing of its own for it. */

// Which key each button presses: 0 for none. (D-pad up and down are the wheel.)
typedef struct {
    SDL_Keycode b, x, y, start, back, lb, rb, left, right;
} PadMouseKeys;

// Each frame the screen is open. Pushes this frame's events.
void pad_mouse_update(const PadMouseKeys* keys);
// The right stick, -1..1 each way, for panning.
void pad_mouse_pan(float* x, float* y);
// The cursor, while a controller is moving it (the system's pointer stays where the mouse left it).
void pad_mouse_draw(SDL_Renderer* r);

#endif // PAD_MOUSE_H
