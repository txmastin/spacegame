#ifndef INPUT_H
#define INPUT_H

#include <SDL2/SDL.h>
#include "ship.h"

// Where the ship is currently taking its facing from. It latches to whichever
// device the player last used, so a centred stick does not fight a still mouse.
typedef enum {
    AIM_SOURCE_MOUSE,
    AIM_SOURCE_STICK
} AimSource;

// One frame of player intent, merged from keyboard/mouse and gamepad. Held
// fields are level-triggered; the rest fire once on the frame they are pressed.
typedef struct {
    /* analog / held */
    float move_x, move_y;      // thrust direction, each -1..1
    float turn;                // -1..1 torque: right stick X, or the arrow keys
    int   boost, brake;
    int   sprint;              // same controls as brake; used on foot in the station
    int   dpad_x, dpad_y;      // D-pad held, each -1..1; walks on foot
    int   step_x, step_y;      // a direction newly pressed this frame (WASD,
                               // arrows, D-pad or stick): moves a tile cursor
    int   hardpoint[HARDPOINT_MAX];   // see hardpoint bindings in input.c
    int   ability[4];          // an ability key pressed this frame: 1-4, or A B X Y

    /* aiming */
    AimSource aim_source;
    float aim_x, aim_y;        // stick direction, valid while aim_active
    int   aim_active;          // stick is deflected past its deadzone
    int   mouse_x, mouse_y;
    int   pointed;             // a click or tap landed on a menu item this frame
    int   clicked;             // one landed on no menu item: on the world, at
    int   click_x, click_y;    //   these screen coordinates

    /* edge-triggered */
    int menu_up, menu_down, menu_confirm, menu_cancel;
    int menu_jump;          // a TAP_FREE screen: put the cursor on item menu_jump - 1 (0: no jump)
    int menu_left, menu_right;   // switching tabs on a screen
    int pause, interact, launch;
    int toggle_contracts, toggle_hold;   // collapse/expand the flight HUD boxes
    int end_turn;              // B: waits, your turn in a fight
    int debug_credits;         // DEBUG: Select / F1 tops up the wallet
    int debug_view;            // DEBUG: F3 shows the world's artifacts and rumors
    int debug_give;            // DEBUG: F4 hands you any item or ability, on foot
} InputState;

void input_init(void);
void input_shutdown(void);

// Feed SDL events here so controllers can be hot-plugged.
void input_handle_event(const SDL_Event* event);

// Samples every device and recomputes edges. Call once per frame.
void input_update(void);

const InputState* input_get(void);

// Marks this frame's edge-triggered actions as spent. Call after an action that
// changes context (a mode switch), so one physical press cannot also be read as
// a different action by whatever the player just switched into.
void input_consume_edges(void);
int input_controller_connected(void);

#endif // INPUT_H
