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
    /* Flight in 3D: rates, each -1..1, and the mouse's own turn this frame.
       Pitch + is nose up, yaw + is to the right, roll + rolls right. */
    float pitch, yaw, roll;
    float lift;                // thrust up (+) or down, along the hull's own up
    float fly_forward;         // thrust forward (+) or back, -1..1
    float throttle;            // a throttle lever, 0..1 (0 when none is bound)
    float fly_strafe;          // thrust right (+) or left
    float look_dx, look_dy;    // mouse movement this frame, in pixels, while captured
    int   boost, brake;
    int   target;              // the target lock pressed, this frame
    int   sprint;              // same controls as brake; used on foot in the station
    int   dpad_x, dpad_y;      // D-pad held, each -1..1; walks on foot
    int   step_x, step_y;      // a direction newly pressed this frame (WASD,
                               // arrows, D-pad or stick): moves a tile cursor
    int   hardpoint[HARDPOINT_MAX];   // see hardpoint bindings in input.c
    int   trigger_bank;        // 0: a pad's triggers fire hardpoints 1+2; 1: 3+4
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

/* Split screen: up to two players, each reading only their own devices.
   Player 1 (0) has the keyboard and mouse, and every controller nobody else
   has claimed; player 2 (1) has the one they claimed. With one player,
   everything is player 1's, as it always was. The calls without a player
   are player 1's. */
#define INPUT_PLAYERS 2

void input_init(void);
void input_shutdown(void);

// Feed SDL events here so controllers can be hot-plugged.
void input_handle_event(const SDL_Event* event);

// Samples every device and recomputes edges. Call once per frame.
void input_update(void);

const InputState* input_get(void);
const InputState* input_get_for(int who);

// How many players read input (1 or 2). Going back to one gives every
// controller to player 1.
void input_set_players(int n);
int input_players(void);
/* Player `who` (not player 1) takes the first of player 1's controllers on
   which A or Start was pressed this frame, if they have none yet. Returns 1
   if they did; that press then counts for nobody. */
int input_claim_pad(int who);

// Marks this frame's edge-triggered actions as spent. Call after an action that
// changes context (a mode switch), so one physical press cannot also be read as
// a different action by whatever the player just switched into.
void input_consume_edges(void);
void input_consume_edges_for(int who);
int input_controller_connected(void);
int input_controller_connected_for(int who);

/* Which pair of hardpoints a pad's triggers fire: 0 for 1+2, 1 for 3+4.
   D-pad up and down choose. */
int input_trigger_bank(void);

// Whether a controller button is held right now (for screens with their own keys).
int input_pad_button(SDL_GameControllerButton button);

/* Whether the ship is being flown this frame (in space, not paused): flight
   bindings that share buttons with menus, the trigger bank, only count then. */
void input_set_flying(int on);
void input_set_flying_for(int who, int on);

#endif // INPUT_H
