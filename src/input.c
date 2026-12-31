#include "session.h"
#include "input.h"
#include "tap.h"
#include "binds.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>

#define STICK_DEADZONE    8000    // of 32767
#define TRIGGER_THRESHOLD 8000

/* Every controller attached, read together: a gamepad and a HOTAS at once,
   say. A stick reads whichever is pushed furthest, a button any that holds it;
   a lever (a throttle) reads the controller that last moved that axis. */
#define PAD_MAX 4
static SDL_GameController* pads[PAD_MAX];
static int pad_count = 0;
#define pad (pad_count > 0)   // whether any controller is attached
/* Split screen: each player reads only their own devices. Player 1 has the
   keyboard and mouse, and every controller nobody else has claimed; player 2
   claims one (input_claim_pad). With one player, that is everything. */
static int pad_owner[PAD_MAX];
static int player_count = 1;
// Who last moved each axis, among each player's own controllers.
static SDL_GameController* lever_pad[INPUT_PLAYERS][SDL_CONTROLLER_AXIS_MAX];
/* What player 1 last pressed with: the keyboard and mouse, or which pad (by
   when), so a second player claiming a pad never takes the one player 1 is
   playing on. */
static Uint32 keys_used_at = 0, pad_used_at[PAD_MAX];
/* When each pad was in use before its latest burst of presses: the press
   that claims a pad for player 2 is its latest use, and must not count as
   player 1 playing on it. */
static Uint32 pad_used_before[PAD_MAX];
#define PAD_BURST_MS 500

static int join_held[PAD_MAX], join_pressed[PAD_MAX];   // A or Start, for claiming
/* An axis counts once it has moved from where it sat when its controller
   connected: some (a HOTAS in one of its modes) report a control they do not
   have pinned at one end, which would otherwise hold the ship in a turn. */
static int axis_start[PAD_MAX][SDL_CONTROLLER_AXIS_MAX];
static unsigned char axis_live[PAD_MAX][SDL_CONTROLLER_AXIS_MAX];
#define AXIS_WAKE 6000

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
    EDGE_TOGGLE_VIEW,
    EDGE_DEBUG_CREDITS,
    EDGE_DEBUG_VIEW,
    EDGE_ATTACK, EDGE_SPECIAL, EDGE_SPELL, EDGE_ITEMS,
    EDGE_DEBUG_GIVE,
    EDGE_STEP_UP, EDGE_STEP_DOWN, EDGE_STEP_LEFT, EDGE_STEP_RIGHT,
    EDGE_ABILITY_1, EDGE_ABILITY_2, EDGE_ABILITY_3, EDGE_ABILITY_4,
    EDGE_DROP,
    EDGE_QUICK_1,   // ... through EDGE_QUICK_1 + 9: the number keys 1 to 0, on foot
    EDGE_COUNT = EDGE_QUICK_1 + 10
} EdgeAction;

/* What one player's devices add up to this frame, and what is kept from
   frame to frame to tell what was newly pressed. */
typedef struct {
    InputState state;
    int prev_held[EDGE_COUNT];
    int flying;            // at the controls in space, not paused (input_set_flying)
    int bank;              // which pair of hardpoints a pad's triggers fire
    int target_was;
    int last_mouse_x, last_mouse_y;
    // The quick-slot dial: L1 held, the right stick picking; L1 let go uses it.
    int l1_was, dial_pick;   // dial_pick -1: the stick at the middle
} PlayerInput;
static PlayerInput players[INPUT_PLAYERS];

void input_set_flying(int on) { input_set_flying_for(0, on); }
void input_set_flying_for(int who, int on) { players[who].flying = on; }

/* Pointing (see tap.h): a press waiting to be handled, and the item the
   cursor is being stepped toward. */
static int press_pending = 0, press_x, press_y, cancel_pending = 0;
static int hover_pending = 0, hover_x, hover_y;
static int steer_target = -1, steer_confirm = 0, steer_frames = 0;
#define STEER_GIVE_UP 40   // frames: the cursor never got there

static int holding(SDL_JoystickID id) {
    for (int p = 0; p < pad_count; p++)
        if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[p])) == id) return p;
    return -1;
}

// Opens every attached controller we do not hold yet.
static void open_controllers(void) {
    for (int i = 0; i < SDL_NumJoysticks() && pad_count < PAD_MAX; i++) {
        if (!SDL_IsGameController(i) || holding(SDL_JoystickGetDeviceInstanceID(i)) >= 0) continue;
        SDL_GameController* gc = SDL_GameControllerOpen(i);
        if (!gc) continue;
        SDL_GameControllerUpdate();
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; a++) {
            axis_start[pad_count][a] = SDL_GameControllerGetAxis(gc, (SDL_GameControllerAxis)a);
            axis_live[pad_count][a] = 0;
        }
        pad_owner[pad_count] = 0;   // player 1's, until someone claims it
        join_held[pad_count] = join_pressed[pad_count] = 0;
        pads[pad_count++] = gc;
        SDL_Log("Controller connected: %s", SDL_GameControllerName(gc));
    }
}

static void close_controller(int p) {
    for (int w = 0; w < INPUT_PLAYERS; w++)
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; a++) if (lever_pad[w][a] == pads[p]) lever_pad[w][a] = NULL;
    if (pad_owner[p] != 0) SDL_Log("Player %d's controller is gone", pad_owner[p] + 1);
    SDL_GameControllerClose(pads[p]);
    --pad_count;
    pads[p] = pads[pad_count];
    pad_owner[p] = pad_owner[pad_count];
    join_held[p] = join_held[pad_count];
    join_pressed[p] = join_pressed[pad_count];
    pad_used_at[p] = pad_used_at[pad_count];
    pad_used_before[p] = pad_used_before[pad_count];
    pad_used_at[pad_count] = pad_used_before[pad_count] = 0;
    memcpy(axis_start[p], axis_start[pad_count], sizeof(axis_start[p]));
    memcpy(axis_live[p], axis_live[pad_count], sizeof(axis_live[p]));
}

void input_init(void) {
    memset(players, 0, sizeof(players));
    for (int w = 0; w < INPUT_PLAYERS; w++) {
        players[w].state.aim_source = w == 0 ? AIM_SOURCE_MOUSE : AIM_SOURCE_STICK;
        players[w].last_mouse_x = players[w].last_mouse_y = -1;
    }
    binds_init();
    open_controllers();
}

void input_shutdown(void) {
    while (pad_count > 0) close_controller(pad_count - 1);
}

void input_handle_event(const SDL_Event* event) {
    if (event->type == SDL_KEYDOWN || event->type == SDL_MOUSEBUTTONDOWN) keys_used_at = SDL_GetTicks() | 1;
    if (event->type == SDL_CONTROLLERBUTTONDOWN) {
        int p = holding(event->cbutton.which);
        if (p >= 0) {
            Uint32 now = SDL_GetTicks() | 1;
            if (now - pad_used_at[p] > PAD_BURST_MS) pad_used_before[p] = pad_used_at[p];
            pad_used_at[p] = now;
        }
    }
    if (binds_capturing()) {   // the next press is being bound, not acted on
        binds_handle_event(event);
        return;
    }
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
        open_controllers();
    } else if (event->type == SDL_CONTROLLERDEVICEREMOVED) {
        int p = holding(event->cdevice.which);
        if (p >= 0) close_controller(p);
    } else if (event->type == SDL_CONTROLLERAXISMOTION && event->caxis.axis < SDL_CONTROLLER_AXIS_MAX) {
        int p = holding(event->caxis.which), a = event->caxis.axis;
        if (p >= 0 && !axis_live[p][a] && abs(event->caxis.value - axis_start[p][a]) > AXIS_WAKE) axis_live[p][a] = 1;
        if (p >= 0 && axis_live[p][a]) lever_pad[pad_owner[p]][a] = pads[p];
    }
}

// The current player's (session.h): whoever is being updated or drawn.
int input_controller_connected(void) { return input_controller_connected_for(session_current()); }

int input_controller_connected_for(int who) {
    for (int p = 0; p < pad_count; p++) if (pad_owner[p] == who) return 1;
    return 0;
}

// The axis on whichever controller has it furthest from centre.
static int axis_raw(int who, SDL_GameControllerAxis axis) {
    int best = 0;
    for (int p = 0; p < pad_count; p++) {
        if (pad_owner[p] != who || !axis_live[p][axis]) continue;
        int v = SDL_GameControllerGetAxis(pads[p], axis);
        if (abs(v) > abs(best)) best = v;
    }
    return best;
}

// Reads an axis as -1..1, flattening anything inside the deadzone to zero.
static float axis_value(int who, SDL_GameControllerAxis axis) {
    if (!pad) return 0.0f;

    int raw = axis_raw(who, axis);
    if (raw > -STICK_DEADZONE && raw < STICK_DEADZONE) return 0.0f;

    // Rescale so motion starts at zero just outside the deadzone.
    float sign = (raw < 0) ? -1.0f : 1.0f;
    float magnitude = (fabsf((float)raw) - STICK_DEADZONE) / (32767.0f - STICK_DEADZONE);
    if (magnitude > 1.0f) magnitude = 1.0f;
    return sign * magnitude;
}

static int button_down(int who, SDL_GameControllerButton button) {
    for (int p = 0; p < pad_count; p++)
        if (pad_owner[p] == who && SDL_GameControllerGetButton(pads[p], button)) return 1;
    return 0;
}

/* How hard a flight binding is held, 0..1: a key or button all or nothing,
   a stick by how far it is pushed that way past the deadzone, a trigger as
   pulled once past its threshold. */
static float bind_value(int who, Bind b, const Uint8* keys, Uint32 mouse) {
    switch (b.kind) {
        case BIND_KEY:        return keys[b.code] ? 1.0f : 0.0f;
        case BIND_MOUSE:      return (mouse & SDL_BUTTON(b.code)) ? 1.0f : 0.0f;
        case BIND_PAD_BUTTON: return button_down(who, (SDL_GameControllerButton)b.code) ? 1.0f : 0.0f;
        case BIND_PAD_AXIS: {
            if (!pad) return 0.0f;   // no controller: a lever counts as shut, not halfway
            if (b.dir == 2 || b.dir == -2) {
                // The whole axis as a lever: 0 at one end, 1 at the other.
                // The controller that last moved it (a throttle that has not moved
                // since the game started counts as shut, not wherever it sits).
                SDL_GameController* from = lever_pad[who][b.code];
                if (!from) return 0.0f;
                float raw = SDL_GameControllerGetAxis(from, (SDL_GameControllerAxis)b.code) / 32767.0f;
                int trigger = b.code == SDL_CONTROLLER_AXIS_TRIGGERLEFT || b.code == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
                float v = trigger ? raw : (raw + 1.0f) * 0.5f;
                if (b.dir < 0) v = 1.0f - v;
                if (v < 0.03f) v = 0.0f;   // a little give at each end
                if (v > 0.97f) v = 1.0f;
                return v;
            }
            if (b.code == SDL_CONTROLLER_AXIS_TRIGGERLEFT || b.code == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
                return axis_raw(who, (SDL_GameControllerAxis)b.code) > TRIGGER_THRESHOLD ? 1.0f : 0.0f;
            float v = axis_value(who, (SDL_GameControllerAxis)b.code) * (float)b.dir;
            return v > 0.0f ? v : 0.0f;
        }
        default: return 0.0f;
    }
}

/* Turns a press on a menu item into menu input, one step a frame, watching
   the cursor the screen last drew until it sits on the item. */
static void update_pointing(void) {
#define state (players[0].state)   // the pointer and the mouse: player 1's
    state.pointed = 0;
    state.clicked = 0;
    state.menu_jump = 0;
    // A right click backs out of menus; on foot it casts (station_mode.c).
    state.right_clicked = 0;
    if (cancel_pending) { state.menu_cancel = 1; state.right_clicked = 1; cancel_pending = 0; }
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
#undef state
}

/* One player's frame, from their devices: player 1 the keyboard and mouse
   and their controllers, player 2 their controller alone. */
static void update_player(int who) {
    PlayerInput* pi = &players[who];
    InputState* st = &pi->state;
    static const Uint8 no_keys[SDL_NUM_SCANCODES];
    const Uint8* keys = who == 0 ? SDL_GetKeyboardState(NULL) : no_keys;
    Uint32 buttons = 0;
    if (who == 0) buttons = SDL_GetMouseState(&st->mouse_x, &st->mouse_y);
    int* prev_held = pi->prev_held;
    int flying = pi->flying;
#define state (*st)

    /* ---- thrust ---- */
    float kx = 0.0f, ky = 0.0f;
    if (keys[SDL_SCANCODE_A]) kx -= 1.0f;
    if (keys[SDL_SCANCODE_D]) kx += 1.0f;
    if (keys[SDL_SCANCODE_W]) ky -= 1.0f;
    if (keys[SDL_SCANCODE_S]) ky += 1.0f;

    float sx = axis_value(who, SDL_CONTROLLER_AXIS_LEFTX);
    float sy = axis_value(who, SDL_CONTROLLER_AXIS_LEFTY);

    // Keyboard wins when held, so the two never cancel each other out.
    state.move_x = (kx != 0.0f) ? kx : sx;
    state.move_y = (ky != 0.0f) ? ky : sy;

    // The D-pad is kept apart from thrust: on foot it walks, in flight it
    // only steers menus.
    state.dpad_x = button_down(who, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) -
                   button_down(who, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    state.dpad_y = button_down(who, SDL_CONTROLLER_BUTTON_DPAD_DOWN) -
                   button_down(who, SDL_CONTROLLER_BUTTON_DPAD_UP);

    /* ---- flight: everything here is rebindable (binds.h) ---- */
    float fly[FLY_ACTION_COUNT];
    for (int a = 0; a < FLY_ACTION_COUNT; a++) {
        float k = bind_value(who, binds_get((FlyAction)a, BIND_SLOT_KEYS), keys, buttons);
        float p = bind_value(who, binds_get((FlyAction)a, BIND_SLOT_PAD), keys, buttons);
        fly[a] = k > p ? k : p;
    }
    // Boost and brake are off for now: nothing binds them (binds.h).
    state.boost = 0;
    state.brake = 0;
    int target_now = fly[FLY_TARGET] > 0.5f;
    state.target = target_now && !pi->target_was && flying;
    pi->target_was = target_now;

    // On foot, B runs, as it always has; on the keyboard, shift does both.
    state.sprint = keys[SDL_SCANCODE_LSHIFT] || button_down(who, SDL_CONTROLLER_BUTTON_B);

    /* ---- weapons ----
       A pad's triggers are shared: when one control fires a hardpoint of
       each pair (1+2 and 3+4), the bank chosen decides which. Anything bound
       to one hardpoint alone fires it whatever the bank. */
    // Only while flying: the D-pad also steps through the pause menu and walks.
    if (flying && fly[FLY_BANK_12] > 0.5f) pi->bank = 0;
    if (flying && fly[FLY_BANK_34] > 0.5f) pi->bank = 1;
    int bank = pi->bank;
    state.trigger_bank = bank;
    for (int h = 0; h < 4; h++) {
        FlyAction act = (FlyAction)(FLY_HARDPOINT_1 + h);
        Bind kb = binds_get(act, BIND_SLOT_KEYS), pb = binds_get(act, BIND_SLOT_PAD);
        int pad_on = bind_value(who, pb, keys, buttons) > 0.5f;
        if (pad_on && (h / 2) != bank) {
            for (int o = 0; o < 4; o++) {
                if (o / 2 == h / 2) continue;
                Bind ob = binds_get((FlyAction)(FLY_HARDPOINT_1 + o), BIND_SLOT_PAD);
                if (ob.kind == pb.kind && ob.code == pb.code && ob.dir == pb.dir) { pad_on = 0; break; }
            }
        }
        state.hardpoint[h] = pad_on || bind_value(who, kb, keys, buttons) > 0.5f;
    }

    /* ---- aiming ---- */
    float ax = axis_value(who, SDL_CONTROLLER_AXIS_RIGHTX);
    float ay = axis_value(who, SDL_CONTROLLER_AXIS_RIGHTY);
    state.aim_active = (ax != 0.0f || ay != 0.0f);
    state.aim_x = ax;
    state.aim_y = ay;

    state.turn = fly[FLY_YAW_RIGHT] - fly[FLY_YAW_LEFT];

    /* Flight in 3D: thrust along the hull's three axes, turn about them. The
       mouse, captured while flying, turns the nose too (space_mode.c). */
    state.fly_forward = fly[FLY_FORWARD] - fly[FLY_BACK];
    state.throttle = fly[FLY_THROTTLE];
    state.fly_strafe  = fly[FLY_STRAFE_RIGHT] - fly[FLY_STRAFE_LEFT];
    state.lift  = fly[FLY_LIFT_UP] - fly[FLY_LIFT_DOWN];
    state.pitch = fly[FLY_PITCH_UP] - fly[FLY_PITCH_DOWN];
    state.yaw   = state.turn;
    state.roll  = fly[FLY_ROLL_RIGHT] - fly[FLY_ROLL_LEFT];
    // The mouse is player 1's: the stick it is while flying, and the pointer.
    int rel_x = 0, rel_y = 0;
    if (who == 0) SDL_GetRelativeMouseState(&rel_x, &rel_y);
    state.look_dx = who == 0 && SDL_GetRelativeMouseMode() ? (float)rel_x : 0.0f;
    state.look_dy = who == 0 && SDL_GetRelativeMouseMode() ? (float)rel_y : 0.0f;

    int mouse_moved = who == 0 && (state.mouse_x != pi->last_mouse_x || state.mouse_y != pi->last_mouse_y);
    pi->last_mouse_x = state.mouse_x;
    pi->last_mouse_y = state.mouse_y;

    // Latch onto whichever device was used most recently.
    if (state.aim_active)     state.aim_source = AIM_SOURCE_STICK;
    else if (mouse_moved)     state.aim_source = AIM_SOURCE_MOUSE;

    /* ---- edge-triggered actions ---- */
    int held[EDGE_COUNT];
    held[EDGE_UP] = keys[SDL_SCANCODE_UP] ||
                    button_down(who, SDL_CONTROLLER_BUTTON_DPAD_UP) || sy < -0.5f;
    held[EDGE_DOWN] = keys[SDL_SCANCODE_DOWN] ||
                      button_down(who, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || sy > 0.5f;
    held[EDGE_LEFT] = keys[SDL_SCANCODE_LEFT] ||
                      button_down(who, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || sx < -0.5f;
    held[EDGE_RIGHT] = keys[SDL_SCANCODE_RIGHT] ||
                       button_down(who, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || sx > 0.5f;
    held[EDGE_CONFIRM] = keys[SDL_SCANCODE_RETURN] || keys[SDL_SCANCODE_SPACE] ||
                         button_down(who, SDL_CONTROLLER_BUTTON_A);
    held[EDGE_CANCEL] = keys[SDL_SCANCODE_ESCAPE] ||
                        button_down(who, SDL_CONTROLLER_BUTTON_B);
    held[EDGE_PAUSE] = keys[SDL_SCANCODE_ESCAPE] ||
                       button_down(who, SDL_CONTROLLER_BUTTON_START);
    held[EDGE_INTERACT] = keys[SDL_SCANCODE_E] ||
                          button_down(who, SDL_CONTROLLER_BUTTON_A);
    held[EDGE_LAUNCH] = keys[SDL_SCANCODE_RETURN] ||
                        button_down(who, SDL_CONTROLLER_BUTTON_START);
    // C and V: adjacent, reachable without leaving WASD, and C is mnemonic for
    // contracts. R and F were too close to the hardpoint keys.
    held[EDGE_TOGGLE_CONTRACTS] = keys[SDL_SCANCODE_C] ||
                                  button_down(who, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    held[EDGE_TOGGLE_HOLD] = keys[SDL_SCANCODE_V] ||
                             button_down(who, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    held[EDGE_ABILITY_1] = keys[SDL_SCANCODE_1] || button_down(who, SDL_CONTROLLER_BUTTON_A);
    held[EDGE_ABILITY_2] = keys[SDL_SCANCODE_2] || button_down(who, SDL_CONTROLLER_BUTTON_B);
    held[EDGE_ABILITY_3] = keys[SDL_SCANCODE_3] || button_down(who, SDL_CONTROLLER_BUTTON_X);
    held[EDGE_ABILITY_4] = keys[SDL_SCANCODE_4] || button_down(who, SDL_CONTROLLER_BUTTON_Y);

    // DEBUG: F1 on the keyboard, and nothing on a pad. Remove with the cheat itself.
    held[EDGE_DEBUG_CREDITS] = keys[SDL_SCANCODE_F1];

    held[EDGE_DEBUG_VIEW] = keys[SDL_SCANCODE_F3];
    held[EDGE_DEBUG_GIVE] = keys[SDL_SCANCODE_F4];
    /* On foot: strike, the special attack and the spell you have ready, and
       (in a fight) something to eat. A and E stay talking and using things. */
    // Twin-stick: the right thumb aims, so the triggers strike (X and Y too).
    int rt = axis_raw(who, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TRIGGER_THRESHOLD;
    int lt = axis_raw(who, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TRIGGER_THRESHOLD;
    held[EDGE_ATTACK]  = keys[SDL_SCANCODE_F] || rt;   // R2
    held[EDGE_SPECIAL] = keys[SDL_SCANCODE_Q] || lt;   // L2
    held[EDGE_SPELL]   = keys[SDL_SCANCODE_R] || button_down(who, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    held[EDGE_ITEMS]   = keys[SDL_SCANCODE_TAB];
    held[EDGE_DROP]    = keys[SDL_SCANCODE_G] || keys[SDL_SCANCODE_DELETE] || button_down(who, SDL_CONTROLLER_BUTTON_X);
    // Quick slots: 1 to 9 and 0 on foot (in flight the numbers are the ship's).
    static const SDL_Scancode DIGIT[10] = { SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
                                            SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0 };
    for (int k = 0; k < 10; k++) held[EDGE_QUICK_1 + k] = !flying && keys[DIGIT[k]];
    /* L1: held, the dial of the quick slots, the right stick picking one;
       let go with the stick still out, that slot; back at the middle, nothing. */
    int l1 = button_down(who, SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    state.dial_open = 0;
    state.dial_pick = -1;
    state.quick = 0;
    state.quick_dialed = 0;
    int l1_tap = 0;
    if (l1 && !flying) {
        pi->dial_pick = -1;
        if (ax * ax + ay * ay > 0.35f) {
            // Slot 1 straight up, then round clockwise.
            float a = atan2f(ax, -ay);
            if (a < 0.0f) a += 6.2831853f;
            pi->dial_pick = (int)(a / 6.2831853f * 10.0f + 0.5f) % 10;
        }
        state.dial_open = 1;
        state.dial_pick = pi->dial_pick;
        // The stick is the dial's while it is up, not the aim.
        state.aim_active = 0; state.aim_x = state.aim_y = 0.0f;
    } else if (pi->l1_was && !flying) {
        if (pi->dial_pick >= 0) { state.quick = pi->dial_pick + 1; state.quick_dialed = 1; }
        pi->dial_pick = -1;
    }
    if (l1 && flying) l1_tap = !pi->l1_was;
    pi->l1_was = l1;
    // The view: V (the hold's panel in flight), or the right stick pressed in (the target lock in flight).
    held[EDGE_TOGGLE_VIEW] = !flying && (keys[SDL_SCANCODE_V] || button_down(who, SDL_CONTROLLER_BUTTON_RIGHTSTICK));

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
    state.attack  = held[EDGE_ATTACK]  && !prev_held[EDGE_ATTACK];
    state.special = held[EDGE_SPECIAL] && !prev_held[EDGE_SPECIAL];
    state.spell   = held[EDGE_SPELL]   && !prev_held[EDGE_SPELL];
    state.items   = (held[EDGE_ITEMS]   && !prev_held[EDGE_ITEMS]) || l1_tap;
    for (int k = 0; k < 10; k++) if (held[EDGE_QUICK_1 + k] && !prev_held[EDGE_QUICK_1 + k]) state.quick = k + 1;
    state.toggle_view = held[EDGE_TOGGLE_VIEW] && !prev_held[EDGE_TOGGLE_VIEW];
    state.drop = held[EDGE_DROP] && !prev_held[EDGE_DROP];

#define PRESSED(e) (held[e] && !prev_held[e])
    state.step_x = PRESSED(EDGE_STEP_RIGHT) - PRESSED(EDGE_STEP_LEFT);
    state.step_y = PRESSED(EDGE_STEP_DOWN)  - PRESSED(EDGE_STEP_UP);
    for (int k = 0; k < 4; k++) state.ability[k] = PRESSED(EDGE_ABILITY_1 + k);
#undef PRESSED

    memcpy(prev_held, held, sizeof(held));
#undef state
}

void input_update(void) {
    // A or Start newly pressed on each controller: what claiming one goes by.
    for (int p = 0; p < pad_count; p++) {
        int down = SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_A) ||
                   SDL_GameControllerGetButton(pads[p], SDL_CONTROLLER_BUTTON_START);
        join_pressed[p] = down && !join_held[p];
        join_held[p] = down;
    }
    for (int w = 0; w < player_count; w++) update_player(w);
    update_pointing();   // the mouse and touch: player 1's
}

void input_consume_edges(void) { input_consume_edges_for(session_current()); }

void input_consume_edges_for(int who) {
    InputState* st = &players[who].state;
    st->menu_up = st->menu_down = 0;
    st->menu_left = st->menu_right = 0;
    st->menu_confirm = st->menu_cancel = 0;
    st->pause = st->interact = st->launch = 0;
    st->debug_credits = 0;
    st->toggle_contracts = st->toggle_hold = 0;
    st->attack = st->special = st->spell = st->items = 0;
    st->quick = 0;
}

const InputState* input_get(void) { return input_get_for(session_current()); }
const InputState* input_get_for(int who) { return &players[who].state; }

int input_trigger_bank(void) { return players[session_current()].state.trigger_bank; }

int input_pad_button(SDL_GameControllerButton button) { return button_down(0, button); }

/* ---- players ---- */

void input_set_remote(int who, const InputState* in) {
    if (who < 2 || who >= INPUT_PLAYERS || !in) return;   // only the online seats
    players[who].state = *in;
}

void input_set_players(int n) {
    if (n < 1) n = 1;
    if (n > 2) n = 2;   // at the screen: the online seats read nothing here
    if (n == player_count) return;
    // Anyone leaving gives their controllers back to player 1.
    for (int p = 0; p < pad_count; p++) if (pad_owner[p] >= n) pad_owner[p] = 0;
    for (int w = n; w < 2; w++) {
        memset(&players[w].state, 0, sizeof(players[w].state));
        memset(players[w].prev_held, 0, sizeof(players[w].prev_held));
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; a++) {
            if (lever_pad[w][a]) lever_pad[0][a] = lever_pad[w][a];
            lever_pad[w][a] = NULL;
        }
    }
    player_count = n;
}

int input_players(void) { return player_count; }

int input_claim_pad(int who) {
    if (who <= 0 || who >= player_count || input_controller_connected_for(who)) return 0;
    // Player 1's own pad, if a pad is what they are playing with.
    int theirs = -1;
    Uint32 latest = keys_used_at;
    for (int p = 0; p < pad_count; p++) {
        Uint32 used = join_pressed[p] ? pad_used_before[p] : pad_used_at[p];   // not counting this press
        if (pad_owner[p] == 0 && used > latest) { latest = used; theirs = p; }
    }
    for (int p = 0; p < pad_count; p++) {
        if (pad_owner[p] != 0 || !join_pressed[p] || p == theirs) continue;
        pad_owner[p] = who;
        join_pressed[p] = 0;
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; a++)
            if (lever_pad[0][a] == pads[p]) { lever_pad[0][a] = NULL; lever_pad[who][a] = pads[p]; }
        // The press that claimed it is not player 1's as well.
        memset(&players[who].state, 0, sizeof(players[who].state));
        input_consume_edges_for(0);
        SDL_Log("Player %d joins on %s", who + 1, SDL_GameControllerName(pads[p]));
        return 1;
    }
    return 0;
}
