#include "input.h"
#include "tap.h"

#include <math.h>
#include <string.h>

#define STICK_DEADZONE    8000    // of 32767
#define TRIGGER_THRESHOLD 8000

static SDL_GameController* pad = NULL;
static InputState state;

// Held state of each edge-triggered action on the previous frame.
typedef enum {
    EDGE_UP,
    EDGE_DOWN,
    EDGE_LEFT,
    EDGE_RIGHT,
    EDGE_CONFIRM,
    EDGE_CANCEL,
    EDGE_PAUSE,
    EDGE_INTERACT,
    EDGE_LAUNCH,
    EDGE_TOGGLE_CONTRACTS,
    EDGE_TOGGLE_HOLD,
    EDGE_DEBUG_CREDITS,
    EDGE_DEBUG_VIEW,
    EDGE_END_TURN,
    EDGE_DEBUG_GIVE,
    EDGE_STEP_UP, EDGE_STEP_DOWN, EDGE_STEP_LEFT, EDGE_STEP_RIGHT,
    EDGE_ABILITY_1, EDGE_ABILITY_2, EDGE_ABILITY_3, EDGE_ABILITY_4,
    EDGE_COUNT
} EdgeAction;

static int prev_held[EDGE_COUNT];

/* Pointing (see tap.h): a press waiting to be handled, and the item the
   cursor is being stepped toward. */
static int press_pending = 0, press_x, press_y, cancel_pending = 0;
static int hover_pending = 0, hover_x, hover_y;
static int steer_target = -1, steer_confirm = 0, steer_frames = 0;
#define STEER_GIVE_UP 40   // frames: the cursor never got there

// Opens the first attached controller, if we do not already hold one.
static void open_first_controller(void) {
    if (pad) return;

    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i)) continue;
        pad = SDL_GameControllerOpen(i);
        if (pad) {
            SDL_Log("Controller connected: %s", SDL_GameControllerName(pad));
            return;
        }
    }
}

void input_init(void) {
    memset(&state, 0, sizeof(state));
    memset(prev_held, 0, sizeof(prev_held));
    state.aim_source = AIM_SOURCE_MOUSE;
    open_first_controller();
}

void input_shutdown(void) {
    if (pad) {
        SDL_GameControllerClose(pad);
        pad = NULL;
    }
}

void input_handle_event(const SDL_Event* event) {
    if (event->type == SDL_MOUSEBUTTONDOWN) {
        if (event->button.button == SDL_BUTTON_LEFT) {
            press_pending = 1;
            press_x = event->button.x;
            press_y = event->button.y;
        } else if (event->button.button == SDL_BUTTON_RIGHT) {
            cancel_pending = 1;   // a right click backs out, like B
        }
    } else if (event->type == SDL_MOUSEMOTION && event->motion.which != SDL_TOUCH_MOUSEID) {
        // A finger dragging is not hovering; a mouse over a row is.
        hover_pending = 1;
        hover_x = event->motion.x;
        hover_y = event->motion.y;
    } else if (event->type == SDL_CONTROLLERDEVICEADDED) {
        open_first_controller();
    } else if (event->type == SDL_CONTROLLERDEVICEREMOVED) {
        if (pad && event->cdevice.which ==
            SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad))) {
            SDL_GameControllerClose(pad);
            pad = NULL;
            open_first_controller();   // fall back to another pad if one is left
        }
    }
}

int input_controller_connected(void) {
    return pad != NULL;
}

// Reads an axis as -1..1, flattening anything inside the deadzone to zero.
static float axis_value(SDL_GameControllerAxis axis) {
    if (!pad) return 0.0f;

    int raw = SDL_GameControllerGetAxis(pad, axis);
    if (raw > -STICK_DEADZONE && raw < STICK_DEADZONE) return 0.0f;

    // Rescale so motion starts at zero just outside the deadzone.
    float sign = (raw < 0) ? -1.0f : 1.0f;
    float magnitude = (fabsf((float)raw) - STICK_DEADZONE) / (32767.0f - STICK_DEADZONE);
    if (magnitude > 1.0f) magnitude = 1.0f;
    return sign * magnitude;
}

static int button_down(SDL_GameControllerButton button) {
    return pad && SDL_GameControllerGetButton(pad, button);
}

static int trigger_down(SDL_GameControllerAxis axis) {
    return pad && SDL_GameControllerGetAxis(pad, axis) > TRIGGER_THRESHOLD;
}

/* Turns a press on a menu item into menu input, one step a frame, watching
   the cursor the screen last drew until it sits on the item. */
static void update_pointing(void) {
    state.pointed = 0;
    state.clicked = 0;
    state.menu_jump = 0;
    if (cancel_pending) { state.menu_cancel = 1; cancel_pending = 0; }
    if (press_pending) {
        press_pending = 0;
        int item = tap_find(press_x, press_y);
        if (item < 0) {
            state.clicked = 1;
            state.click_x = press_x;
            state.click_y = press_y;
        } else {
            state.pointed = 1;
            int selected = tap_selected();
            steer_target = item;
            steer_confirm = !tap_first_selects() || item == selected;
            steer_frames = 0;
        }
    } else if (hover_pending && steer_target < 0) {
        int item = tap_find(hover_x, hover_y);
        if (item >= 0 && item != tap_selected()) {
            steer_target = item;
            steer_confirm = 0;
            steer_frames = 0;
        }
    }
    hover_pending = 0;
    if (steer_target < 0) return;

    int selected = tap_selected();
    if (selected < 0 || ++steer_frames > STEER_GIVE_UP) { steer_target = -1; return; }
    if (selected == steer_target) {
        if (steer_confirm) state.menu_confirm = 1;
        steer_target = -1;
        return;
    }
    // Laid out anyhow: no step leads there, so say where to jump.
    if (tap_nav() == TAP_FREE) { state.menu_jump = steer_target + 1; return; }

    // One step toward it. Lists wrap, so either way gets there.
    int dx = 0, dy = 0;
    switch (tap_nav()) {
        case TAP_LIST: dy = steer_target > selected ? 1 : -1; break;
        case TAP_ROW:  dx = steer_target > selected ? 1 : -1; break;
        case TAP_FREE: break;   // handled above
        case TAP_GRID: {
            int c = tap_columns();
            int tc = steer_target % c, sc = selected % c;
            if (tc != sc) dx = tc > sc ? 1 : -1;
            else          dy = steer_target > selected ? 1 : -1;
            break;
        }
    }
    // Menus read the menu edges; grids and tile cursors read the steps.
    if (dy) { state.menu_down = dy > 0; state.menu_up = dy < 0; state.step_y = dy; }
    if (dx) { state.menu_right = dx > 0; state.menu_left = dx < 0; state.step_x = dx; }
}

void input_update(void) {
    const Uint8* keys = SDL_GetKeyboardState(NULL);
    Uint32 buttons = SDL_GetMouseState(&state.mouse_x, &state.mouse_y);

    /* ---- thrust ---- */
    float kx = 0.0f, ky = 0.0f;
    if (keys[SDL_SCANCODE_A]) kx -= 1.0f;
    if (keys[SDL_SCANCODE_D]) kx += 1.0f;
    if (keys[SDL_SCANCODE_W]) ky -= 1.0f;
    if (keys[SDL_SCANCODE_S]) ky += 1.0f;

    float sx = axis_value(SDL_CONTROLLER_AXIS_LEFTX);
    float sy = axis_value(SDL_CONTROLLER_AXIS_LEFTY);

    // Keyboard wins when held, so the two never cancel each other out.
    state.move_x = (kx != 0.0f) ? kx : sx;
    state.move_y = (ky != 0.0f) ? ky : sy;

    // The D-pad is kept apart from thrust: on foot it walks, in flight it
    // only steers menus.
    state.dpad_x = button_down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) -
                   button_down(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    state.dpad_y = button_down(SDL_CONTROLLER_BUTTON_DPAD_DOWN) -
                   button_down(SDL_CONTROLLER_BUTTON_DPAD_UP);

    /* In flight A B X Y are the four ability keys, so boost and brake sit on
       the stick clicks (and the D-pad, up and down). */
    state.boost = keys[SDL_SCANCODE_SPACE] ||
                  button_down(SDL_CONTROLLER_BUTTON_LEFTSTICK) ||
                  button_down(SDL_CONTROLLER_BUTTON_DPAD_UP);
    state.brake = keys[SDL_SCANCODE_LSHIFT] ||
                  button_down(SDL_CONTROLLER_BUTTON_RIGHTSTICK) ||
                  button_down(SDL_CONTROLLER_BUTTON_DPAD_DOWN);

    // On foot, B runs, as it always has; on the keyboard, shift does both.
    state.sprint = keys[SDL_SCANCODE_LSHIFT] || button_down(SDL_CONTROLLER_BUTTON_B);

    /* ---- weapons ---- */
    // Hardpoint 1 is the primary trigger: left mouse, or R2 on a pad. Hulls with
    // more than two hardpoints reach for the shoulder buttons.
    state.hardpoint[0] = (buttons & SDL_BUTTON(SDL_BUTTON_LEFT)) ||
                         trigger_down(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    state.hardpoint[1] = (buttons & SDL_BUTTON(SDL_BUTTON_RIGHT)) ||
                         trigger_down(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    state.hardpoint[2] = keys[SDL_SCANCODE_Q] ||
                         button_down(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    state.hardpoint[3] = keys[SDL_SCANCODE_R] ||
                         button_down(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);

    /* ---- aiming ---- */
    float ax = axis_value(SDL_CONTROLLER_AXIS_RIGHTX);
    float ay = axis_value(SDL_CONTROLLER_AXIS_RIGHTY);
    state.aim_active = (ax != 0.0f || ay != 0.0f);
    state.aim_x = ax;
    state.aim_y = ay;

    // Under the Newtonian model the right stick is a rudder rather than a
    // heading, so its X axis is published separately. On the keyboard the arrow
    // keys turn, leaving WASD for the translation thrusters.
    float kturn = 0.0f;
    if (keys[SDL_SCANCODE_LEFT])  kturn -= 1.0f;
    if (keys[SDL_SCANCODE_RIGHT]) kturn += 1.0f;
    state.turn = (kturn != 0.0f) ? kturn : ax;

    static int last_mouse_x = -1, last_mouse_y = -1;
    int mouse_moved = (state.mouse_x != last_mouse_x || state.mouse_y != last_mouse_y);
    last_mouse_x = state.mouse_x;
    last_mouse_y = state.mouse_y;

    // Latch onto whichever device was used most recently.
    if (state.aim_active)     state.aim_source = AIM_SOURCE_STICK;
    else if (mouse_moved)     state.aim_source = AIM_SOURCE_MOUSE;

    /* ---- edge-triggered actions ---- */
    int held[EDGE_COUNT];
    held[EDGE_UP] = keys[SDL_SCANCODE_UP] ||
                    button_down(SDL_CONTROLLER_BUTTON_DPAD_UP) || sy < -0.5f;
    held[EDGE_DOWN] = keys[SDL_SCANCODE_DOWN] ||
                      button_down(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || sy > 0.5f;
    held[EDGE_LEFT] = keys[SDL_SCANCODE_LEFT] ||
                      button_down(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || sx < -0.5f;
    held[EDGE_RIGHT] = keys[SDL_SCANCODE_RIGHT] ||
                       button_down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || sx > 0.5f;
    held[EDGE_CONFIRM] = keys[SDL_SCANCODE_RETURN] || keys[SDL_SCANCODE_SPACE] ||
                         button_down(SDL_CONTROLLER_BUTTON_A);
    held[EDGE_CANCEL] = keys[SDL_SCANCODE_ESCAPE] ||
                        button_down(SDL_CONTROLLER_BUTTON_B);
    held[EDGE_PAUSE] = keys[SDL_SCANCODE_ESCAPE] ||
                       button_down(SDL_CONTROLLER_BUTTON_START);
    held[EDGE_INTERACT] = keys[SDL_SCANCODE_E] ||
                          button_down(SDL_CONTROLLER_BUTTON_A);
    held[EDGE_LAUNCH] = keys[SDL_SCANCODE_RETURN] ||
                        button_down(SDL_CONTROLLER_BUTTON_START);
    // C and V: adjacent, reachable without leaving WASD, and C is mnemonic for
    // contracts. R and F were too close to the hardpoint keys.
    held[EDGE_TOGGLE_CONTRACTS] = keys[SDL_SCANCODE_C] ||
                                  button_down(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    held[EDGE_TOGGLE_HOLD] = keys[SDL_SCANCODE_V] ||
                             button_down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    held[EDGE_ABILITY_1] = keys[SDL_SCANCODE_1] || button_down(SDL_CONTROLLER_BUTTON_A);
    held[EDGE_ABILITY_2] = keys[SDL_SCANCODE_2] || button_down(SDL_CONTROLLER_BUTTON_B);
    held[EDGE_ABILITY_3] = keys[SDL_SCANCODE_3] || button_down(SDL_CONTROLLER_BUTTON_X);
    held[EDGE_ABILITY_4] = keys[SDL_SCANCODE_4] || button_down(SDL_CONTROLLER_BUTTON_Y);

    // DEBUG: Select on a pad, F1 on the keyboard. Remove with the cheat itself.
    held[EDGE_DEBUG_CREDITS] = keys[SDL_SCANCODE_F1] ||
                               button_down(SDL_CONTROLLER_BUTTON_BACK);

    held[EDGE_DEBUG_VIEW] = keys[SDL_SCANCODE_F3];
    held[EDGE_DEBUG_GIVE] = keys[SDL_SCANCODE_F4];
    held[EDGE_END_TURN]   = keys[SDL_SCANCODE_B];

    held[EDGE_STEP_UP]    = held[EDGE_UP]    || keys[SDL_SCANCODE_W];
    held[EDGE_STEP_DOWN]  = held[EDGE_DOWN]  || keys[SDL_SCANCODE_S];
    held[EDGE_STEP_LEFT]  = held[EDGE_LEFT]  || keys[SDL_SCANCODE_A];
    held[EDGE_STEP_RIGHT] = held[EDGE_RIGHT] || keys[SDL_SCANCODE_D];

    state.menu_up      = held[EDGE_UP]       && !prev_held[EDGE_UP];
    state.menu_down    = held[EDGE_DOWN]     && !prev_held[EDGE_DOWN];
    state.menu_left    = held[EDGE_LEFT]     && !prev_held[EDGE_LEFT];
    state.menu_right   = held[EDGE_RIGHT]    && !prev_held[EDGE_RIGHT];
    state.menu_confirm = held[EDGE_CONFIRM]  && !prev_held[EDGE_CONFIRM];
    state.menu_cancel  = held[EDGE_CANCEL]   && !prev_held[EDGE_CANCEL];
    state.pause        = held[EDGE_PAUSE]    && !prev_held[EDGE_PAUSE];
    state.interact     = held[EDGE_INTERACT] && !prev_held[EDGE_INTERACT];
    state.launch       = held[EDGE_LAUNCH]   && !prev_held[EDGE_LAUNCH];
    state.toggle_contracts = held[EDGE_TOGGLE_CONTRACTS] && !prev_held[EDGE_TOGGLE_CONTRACTS];
    state.toggle_hold      = held[EDGE_TOGGLE_HOLD]      && !prev_held[EDGE_TOGGLE_HOLD];
    state.debug_credits = held[EDGE_DEBUG_CREDITS] && !prev_held[EDGE_DEBUG_CREDITS];
    state.debug_view    = held[EDGE_DEBUG_VIEW]    && !prev_held[EDGE_DEBUG_VIEW];
    state.debug_give    = held[EDGE_DEBUG_GIVE]    && !prev_held[EDGE_DEBUG_GIVE];
    state.end_turn      = held[EDGE_END_TURN]      && !prev_held[EDGE_END_TURN];

#define PRESSED(e) (held[e] && !prev_held[e])
    state.step_x = PRESSED(EDGE_STEP_RIGHT) - PRESSED(EDGE_STEP_LEFT);
    state.step_y = PRESSED(EDGE_STEP_DOWN)  - PRESSED(EDGE_STEP_UP);
    for (int k = 0; k < 4; k++) state.ability[k] = PRESSED(EDGE_ABILITY_1 + k);
#undef PRESSED

    memcpy(prev_held, held, sizeof(held));
    update_pointing();
}

void input_consume_edges(void) {
    state.menu_up = state.menu_down = 0;
    state.menu_left = state.menu_right = 0;
    state.menu_confirm = state.menu_cancel = 0;
    state.pause = state.interact = state.launch = 0;
    state.debug_credits = 0;
    state.toggle_contracts = state.toggle_hold = 0;
}

const InputState* input_get(void) {
    return &state;
}
