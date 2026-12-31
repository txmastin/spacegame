#include "binds.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static Bind table[FLY_ACTION_COUNT][BIND_SLOTS];

static const char* const NAMES[FLY_ACTION_COUNT] = {
    [FLY_THROTTLE] = "Throttle (lever)",
    [FLY_FORWARD] = "Thrust forward",   [FLY_BACK] = "Thrust back",
    [FLY_STRAFE_LEFT] = "Strafe left",  [FLY_STRAFE_RIGHT] = "Strafe right",
    [FLY_LIFT_UP] = "Thrust up",        [FLY_LIFT_DOWN] = "Thrust down",
    [FLY_PITCH_UP] = "Pitch up",        [FLY_PITCH_DOWN] = "Pitch down",
    [FLY_YAW_LEFT] = "Yaw left",        [FLY_YAW_RIGHT] = "Yaw right",
    [FLY_ROLL_LEFT] = "Roll left",      [FLY_ROLL_RIGHT] = "Roll right",
    [FLY_TARGET] = "Target lock",
    [FLY_HARDPOINT_1] = "Hardpoint 1",  [FLY_HARDPOINT_2] = "Hardpoint 2",
    [FLY_HARDPOINT_3] = "Hardpoint 3",  [FLY_HARDPOINT_4] = "Hardpoint 4",
    [FLY_BANK_12] = "Triggers: hardpoints 1+2", [FLY_BANK_34] = "Triggers: hardpoints 3+4",
    [FLY_LEAVE_HELM] = "Leave the helm",
    [FLY_ABILITY_1] = "Ability 1", [FLY_ABILITY_2] = "Ability 2", [FLY_ABILITY_3] = "Ability 3", [FLY_ABILITY_4] = "Ability 4",
    [FLY_CONTRACTS] = "Contracts panel", [FLY_HOLD_PANEL] = "Hold panel", [FLY_ITEMS] = "Eat / items",
    [ACT_INTERACT] = "Interact (hold: repair)", [ACT_PAUSE] = "Pause menu",
    [FOOT_UP] = "Walk up", [FOOT_DOWN] = "Walk down", [FOOT_LEFT] = "Walk left", [FOOT_RIGHT] = "Walk right",
    [FOOT_SPRINT] = "Sprint", [FOOT_ATTACK] = "Attack", [FOOT_SPECIAL] = "Special attack", [FOOT_SPELL] = "Spell",
    [FOOT_ITEMS] = "Eat / items", [FOOT_DROP] = "Drop (in the inventory)", [FOOT_VIEW] = "First person / overhead",
    [FOOT_DIAL] = "Quick slot dial (hold)",
    [FOOT_AIM_UP] = "Aim up", [FOOT_AIM_DOWN] = "Aim down", [FOOT_AIM_LEFT] = "Aim left", [FOOT_AIM_RIGHT] = "Aim right",
    [FOOT_QUICK_1] = "Quick slot 1", [FOOT_QUICK_2] = "Quick slot 2", [FOOT_QUICK_3] = "Quick slot 3",
    [FOOT_QUICK_4] = "Quick slot 4", [FOOT_QUICK_5] = "Quick slot 5", [FOOT_QUICK_6] = "Quick slot 6",
    [FOOT_QUICK_7] = "Quick slot 7", [FOOT_QUICK_8] = "Quick slot 8", [FOOT_QUICK_9] = "Quick slot 9",
    [FOOT_QUICK_10] = "Quick slot 10",
};
// How each is written in controls.txt: stable, whatever the names above become.
static const char* const IDS[FLY_ACTION_COUNT] = {
    "throttle", "forward", "back", "strafe_left", "strafe_right", "lift_up", "lift_down",
    "pitch_up", "pitch_down", "yaw_left", "yaw_right", "roll_left", "roll_right",
    "target", "hardpoint_1", "hardpoint_2", "hardpoint_3", "hardpoint_4",
    "bank_12", "bank_34", "leave_helm",
    "ability_1", "ability_2", "ability_3", "ability_4", "contracts", "hold_panel", "fly_items",
    "interact", "pause",
    "walk_up", "walk_down", "walk_left", "walk_right", "sprint",
    "attack", "special", "spell", "items", "drop", "view", "dial",
    "aim_up", "aim_down", "aim_left", "aim_right",
    "quick_1", "quick_2", "quick_3", "quick_4", "quick_5", "quick_6", "quick_7", "quick_8", "quick_9", "quick_10",
};

static Bind key(SDL_Scancode s)                 { return (Bind){ BIND_KEY, (int)s, 0 }; }
static Bind mouse(int b)                        { return (Bind){ BIND_MOUSE, b, 0 }; }
static Bind button(SDL_GameControllerButton b)  { return (Bind){ BIND_PAD_BUTTON, (int)b, 0 }; }
static Bind axis(SDL_GameControllerAxis a, int d) { return (Bind){ BIND_PAD_AXIS, (int)a, d }; }
static const Bind NONE = { BIND_NONE, 0, 0 };

static void defaults(void) {
    #define SET(a, k, p) (table[a][BIND_SLOT_KEYS] = (k), table[a][BIND_SLOT_PAD] = (p))
    SET(FLY_THROTTLE,     NONE,                     NONE);   // bound to a HOTAS's throttle
    SET(FLY_FORWARD,      key(SDL_SCANCODE_W),      axis(SDL_CONTROLLER_AXIS_LEFTY, -1));
    SET(FLY_BACK,         key(SDL_SCANCODE_S),      axis(SDL_CONTROLLER_AXIS_LEFTY, +1));
    SET(FLY_STRAFE_LEFT,  key(SDL_SCANCODE_A),      axis(SDL_CONTROLLER_AXIS_LEFTX, -1));
    SET(FLY_STRAFE_RIGHT, key(SDL_SCANCODE_D),      axis(SDL_CONTROLLER_AXIS_LEFTX, +1));
    SET(FLY_LIFT_UP,      key(SDL_SCANCODE_R),      NONE);
    SET(FLY_LIFT_DOWN,    key(SDL_SCANCODE_F),      NONE);
    SET(FLY_PITCH_UP,     key(SDL_SCANCODE_UP),     axis(SDL_CONTROLLER_AXIS_RIGHTY, -1));
    SET(FLY_PITCH_DOWN,   key(SDL_SCANCODE_DOWN),   axis(SDL_CONTROLLER_AXIS_RIGHTY, +1));
    SET(FLY_YAW_LEFT,     key(SDL_SCANCODE_LEFT),   axis(SDL_CONTROLLER_AXIS_RIGHTX, -1));
    SET(FLY_YAW_RIGHT,    key(SDL_SCANCODE_RIGHT),  axis(SDL_CONTROLLER_AXIS_RIGHTX, +1));
    SET(FLY_ROLL_LEFT,    key(SDL_SCANCODE_Z),      button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER));
    SET(FLY_ROLL_RIGHT,   key(SDL_SCANCODE_X),      button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
    SET(FLY_TARGET,       key(SDL_SCANCODE_T),      button(SDL_CONTROLLER_BUTTON_RIGHTSTICK));
    SET(FLY_HARDPOINT_1,  mouse(SDL_BUTTON_LEFT),   axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, +1));
    SET(FLY_HARDPOINT_2,  mouse(SDL_BUTTON_RIGHT),  axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, +1));
    SET(FLY_HARDPOINT_3,  key(SDL_SCANCODE_Q),      axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, +1));
    SET(FLY_HARDPOINT_4,  key(SDL_SCANCODE_G),      axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, +1));
    SET(FLY_BANK_12,      NONE,                     button(SDL_CONTROLLER_BUTTON_DPAD_UP));
    SET(FLY_BANK_34,      NONE,                     button(SDL_CONTROLLER_BUTTON_DPAD_DOWN));
    SET(FLY_LEAVE_HELM,   key(SDL_SCANCODE_H),      button(SDL_CONTROLLER_BUTTON_BACK));
    SET(FLY_ABILITY_1,    key(SDL_SCANCODE_1),      button(SDL_CONTROLLER_BUTTON_A));
    SET(FLY_ABILITY_2,    key(SDL_SCANCODE_2),      button(SDL_CONTROLLER_BUTTON_B));
    SET(FLY_ABILITY_3,    key(SDL_SCANCODE_3),      button(SDL_CONTROLLER_BUTTON_X));
    SET(FLY_ABILITY_4,    key(SDL_SCANCODE_4),      button(SDL_CONTROLLER_BUTTON_Y));
    SET(FLY_CONTRACTS,    key(SDL_SCANCODE_C),      button(SDL_CONTROLLER_BUTTON_DPAD_LEFT));
    SET(FLY_HOLD_PANEL,   key(SDL_SCANCODE_V),      button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT));
    SET(FLY_ITEMS,        key(SDL_SCANCODE_TAB),    button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER));
    SET(ACT_INTERACT,     key(SDL_SCANCODE_E),      button(SDL_CONTROLLER_BUTTON_A));
    SET(ACT_PAUSE,        key(SDL_SCANCODE_ESCAPE), button(SDL_CONTROLLER_BUTTON_START));
    SET(FOOT_UP,          key(SDL_SCANCODE_W),      axis(SDL_CONTROLLER_AXIS_LEFTY, -1));
    SET(FOOT_DOWN,        key(SDL_SCANCODE_S),      axis(SDL_CONTROLLER_AXIS_LEFTY, +1));
    SET(FOOT_LEFT,        key(SDL_SCANCODE_A),      axis(SDL_CONTROLLER_AXIS_LEFTX, -1));
    SET(FOOT_RIGHT,       key(SDL_SCANCODE_D),      axis(SDL_CONTROLLER_AXIS_LEFTX, +1));
    SET(FOOT_SPRINT,      key(SDL_SCANCODE_LSHIFT), button(SDL_CONTROLLER_BUTTON_B));
    SET(FOOT_ATTACK,      key(SDL_SCANCODE_F),      axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, +1));
    SET(FOOT_SPECIAL,     key(SDL_SCANCODE_Q),      axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, +1));
    SET(FOOT_SPELL,       key(SDL_SCANCODE_R),      button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
    SET(FOOT_ITEMS,       key(SDL_SCANCODE_TAB),    NONE);
    SET(FOOT_DROP,        key(SDL_SCANCODE_G),      button(SDL_CONTROLLER_BUTTON_X));
    SET(FOOT_VIEW,        key(SDL_SCANCODE_V),      button(SDL_CONTROLLER_BUTTON_RIGHTSTICK));
    SET(FOOT_DIAL,        NONE,                     button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER));
    SET(FOOT_AIM_UP,      NONE,                     axis(SDL_CONTROLLER_AXIS_RIGHTY, -1));
    SET(FOOT_AIM_DOWN,    NONE,                     axis(SDL_CONTROLLER_AXIS_RIGHTY, +1));
    SET(FOOT_AIM_LEFT,    NONE,                     axis(SDL_CONTROLLER_AXIS_RIGHTX, -1));
    SET(FOOT_AIM_RIGHT,   NONE,                     axis(SDL_CONTROLLER_AXIS_RIGHTX, +1));
    for (int k = 0; k < 10; k++)
        SET(FOOT_QUICK_1 + k, key(k < 9 ? (SDL_Scancode)(SDL_SCANCODE_1 + k) : SDL_SCANCODE_0), NONE);
    #undef SET
}

static const char* file_path(void) {
    static char path[1024];
    char* dir = SDL_GetPrefPath("txmastin", "spacegame");
    snprintf(path, sizeof(path), "%scontrols.txt", dir ? dir : "");
    SDL_free(dir);
    return path;
}

static int valid(Bind b) {
    switch (b.kind) {
        case BIND_NONE:       return 1;
        case BIND_KEY:        return b.code > 0 && b.code < SDL_NUM_SCANCODES;
        case BIND_MOUSE:      return b.code >= 1 && b.code <= 5;
        case BIND_PAD_BUTTON: return b.code >= 0 && b.code < SDL_CONTROLLER_BUTTON_MAX;
        case BIND_PAD_AXIS:   return b.code >= 0 && b.code < SDL_CONTROLLER_AXIS_MAX &&
                                     (b.dir == 1 || b.dir == -1 || b.dir == 2 || b.dir == -2);
        default:              return 0;
    }
}

void binds_init(void) {
    defaults();
    FILE* f = fopen(file_path(), "r");
    if (!f) return;
    // One line an action: its id, then kind code dir for each slot.
    char id[64];
    Bind k, p;
    while (fscanf(f, "%63s %d %d %d %d %d %d", id, &k.kind, &k.code, &k.dir, &p.kind, &p.code, &p.dir) == 7) {
        for (int a = 0; a < FLY_ACTION_COUNT; a++) {
            if (strcmp(id, IDS[a]) != 0) continue;
            if (valid(k)) table[a][BIND_SLOT_KEYS] = k;
            if (valid(p)) table[a][BIND_SLOT_PAD] = p;
        }
    }
    fclose(f);
}

void binds_save(void) {
    FILE* f = fopen(file_path(), "w");
    if (!f) { SDL_Log("controls: cannot write %s", file_path()); return; }
    for (int a = 0; a < FLY_ACTION_COUNT; a++) {
        const Bind* k = &table[a][BIND_SLOT_KEYS];
        const Bind* p = &table[a][BIND_SLOT_PAD];
        fprintf(f, "%s %d %d %d %d %d %d\n", IDS[a], k->kind, k->code, k->dir, p->kind, p->code, p->dir);
    }
    fclose(f);
}

void binds_reset(void) { defaults(); binds_save(); }

Bind binds_get(FlyAction a, int slot) {
    if (a < 0 || a >= FLY_ACTION_COUNT || slot < 0 || slot >= BIND_SLOTS) return NONE;
    return table[a][slot];
}

void binds_set(FlyAction a, int slot, Bind b) {
    if (a < 0 || a >= FLY_ACTION_COUNT || slot < 0 || slot >= BIND_SLOTS || !valid(b)) return;
    table[a][slot] = b;
}

const char* binds_action_name(FlyAction a) {
    return (a >= 0 && a < FLY_ACTION_COUNT) ? NAMES[a] : "?";
}

int binds_is_pad(Bind b) { return b.kind == BIND_PAD_BUTTON || b.kind == BIND_PAD_AXIS; }

void binds_describe(Bind b, char* out, int size) {
    static const char* const BUTTONS[SDL_CONTROLLER_BUTTON_MAX] = {
        [SDL_CONTROLLER_BUTTON_A] = "A", [SDL_CONTROLLER_BUTTON_B] = "B",
        [SDL_CONTROLLER_BUTTON_X] = "X", [SDL_CONTROLLER_BUTTON_Y] = "Y",
        [SDL_CONTROLLER_BUTTON_BACK] = "Back", [SDL_CONTROLLER_BUTTON_GUIDE] = "Guide",
        [SDL_CONTROLLER_BUTTON_START] = "Start",
        [SDL_CONTROLLER_BUTTON_LEFTSTICK] = "L3", [SDL_CONTROLLER_BUTTON_RIGHTSTICK] = "R3",
        [SDL_CONTROLLER_BUTTON_LEFTSHOULDER] = "LB", [SDL_CONTROLLER_BUTTON_RIGHTSHOULDER] = "RB",
        [SDL_CONTROLLER_BUTTON_DPAD_UP] = "D-pad Up", [SDL_CONTROLLER_BUTTON_DPAD_DOWN] = "D-pad Down",
        [SDL_CONTROLLER_BUTTON_DPAD_LEFT] = "D-pad Left", [SDL_CONTROLLER_BUTTON_DPAD_RIGHT] = "D-pad Right",
    };
    static const char* const MOUSE[] = { "", "Mouse Left", "Mouse Middle", "Mouse Right", "Mouse 4", "Mouse 5" };
    switch (b.kind) {
        case BIND_KEY: {
            const char* n = SDL_GetScancodeName((SDL_Scancode)b.code);
            snprintf(out, size, "%s", n && n[0] ? n : "?");
            break;
        }
        case BIND_MOUSE:
            snprintf(out, size, "%s", b.code >= 1 && b.code <= 5 ? MOUSE[b.code] : "Mouse ?");
            break;
        case BIND_PAD_BUTTON: {
            const char* n = (b.code >= 0 && b.code < SDL_CONTROLLER_BUTTON_MAX) ? BUTTONS[b.code] : NULL;
            snprintf(out, size, "%s", n ? n : "Button ?");
            break;
        }
        case BIND_PAD_AXIS:
            if (b.dir == 2 || b.dir == -2) {   // the whole axis, as a lever
                static const char* const AXES[] = { "Left Stick X", "Left Stick Y", "Right Stick X",
                                                    "Right Stick Y", "LT", "RT" };
                const char* n = (b.code >= 0 && b.code < 6) ? AXES[b.code] : "Axis ?";
                snprintf(out, size, "%s lever%s", n, b.dir < 0 ? " (rev)" : "");
                break;
            }
            switch (b.code) {
                case SDL_CONTROLLER_AXIS_LEFTX:  snprintf(out, size, "Left Stick %s",  b.dir > 0 ? "Right" : "Left"); break;
                case SDL_CONTROLLER_AXIS_LEFTY:  snprintf(out, size, "Left Stick %s",  b.dir > 0 ? "Down" : "Up"); break;
                case SDL_CONTROLLER_AXIS_RIGHTX: snprintf(out, size, "Right Stick %s", b.dir > 0 ? "Right" : "Left"); break;
                case SDL_CONTROLLER_AXIS_RIGHTY: snprintf(out, size, "Right Stick %s", b.dir > 0 ? "Down" : "Up"); break;
                case SDL_CONTROLLER_AXIS_TRIGGERLEFT:  snprintf(out, size, "LT"); break;
                case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: snprintf(out, size, "RT"); break;
                default: snprintf(out, size, "Axis ?"); break;
            }
            break;
        default:
            snprintf(out, size, "-");
            break;
    }
}

/* ---- capturing the next press ---- */

static int capture_slot = -1;   // -1: not capturing
static int capture_escape = 0;  // Escape and Start bind rather than cancel
static int captured = 0;        // 1 a binding waiting, -1 cancelled
static Bind capture;

/* Where each axis sat when the capture began: a press is a move well away
   from there, so a throttle parked at one end is not caught by a twitch. */
#define REST_PADS 8
static SDL_JoystickID rest_id[REST_PADS];
static int rest_count;
static int axis_rest[REST_PADS][SDL_CONTROLLER_AXIS_MAX];

void binds_capture_escape(int on) { capture_escape = on; }

void binds_capture_begin(int slot) {
    capture_escape = 0;
    capture_slot = slot;
    captured = 0;
    rest_count = 0;
    for (int i = 0; i < SDL_NumJoysticks() && rest_count < REST_PADS; i++) {
        if (!SDL_IsGameController(i)) continue;
        SDL_GameController* gc = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
        if (!gc) continue;
        rest_id[rest_count] = SDL_JoystickGetDeviceInstanceID(i);
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; a++)
            axis_rest[rest_count][a] = SDL_GameControllerGetAxis(gc, (SDL_GameControllerAxis)a);
        rest_count++;
    }
}

static int rest_of(SDL_JoystickID id, int axis) {
    for (int p = 0; p < rest_count; p++) if (rest_id[p] == id) return axis_rest[p][axis];
    return 0;
}

int binds_capturing(void) { return capture_slot >= 0; }

static void caught(Bind b) {
    capture = b;
    captured = 1;
    capture_slot = -1;
}

static void cancelled(void) {
    captured = -1;
    capture_slot = -1;
}

void binds_handle_event(const SDL_Event* e) {
    if (capture_slot < 0) return;
    if (capture_slot == BIND_SLOT_KEYS) {
        if (e->type == SDL_KEYDOWN && !e->key.repeat) {
            if (e->key.keysym.scancode == SDL_SCANCODE_ESCAPE && !capture_escape) cancelled();
            else caught(key(e->key.keysym.scancode));
        } else if (e->type == SDL_MOUSEBUTTONDOWN && e->button.which != SDL_TOUCH_MOUSEID) {
            caught(mouse(e->button.button));
        } else if (e->type == SDL_CONTROLLERBUTTONDOWN && e->cbutton.button == SDL_CONTROLLER_BUTTON_START) {
            cancelled();
        }
    } else {
        if (e->type == SDL_CONTROLLERBUTTONDOWN) {
            if (e->cbutton.button == SDL_CONTROLLER_BUTTON_START && !capture_escape) cancelled();
            else caught(button((SDL_GameControllerButton)e->cbutton.button));
        } else if (e->type == SDL_CONTROLLERAXISMOTION && e->caxis.axis < SDL_CONTROLLER_AXIS_MAX) {
            int moved = (int)e->caxis.value - rest_of(e->caxis.which, e->caxis.axis);
            // A stick pushed out from the middle, or a lever pushed a good way along.
            if (abs(e->caxis.value) > 24000 && abs(moved) > 12000)
                caught(axis((SDL_GameControllerAxis)e->caxis.axis, moved > 0 ? 1 : -1));
            else if (abs(moved) > 30000)
                caught(axis((SDL_GameControllerAxis)e->caxis.axis, moved > 0 ? 1 : -1));
        } else if (e->type == SDL_KEYDOWN && e->key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
            cancelled();
        }
    }
}

int binds_capture_take(Bind* out) {
    if (captured == 0) return 0;
    int r = captured;
    captured = 0;
    if (r > 0) *out = capture;
    return r;
}
