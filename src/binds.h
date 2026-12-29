#ifndef BINDS_H
#define BINDS_H

#include <SDL2/SDL.h>

/* What flies the ship, rebindable from the pause menu (controls_menu.c) and
   kept in the save folder (controls.txt), not in a save slot: it is yours,
   whichever game you load. Each action has two bindings, one for the
   keyboard and mouse and one for a controller. Menus, walking and the rest
   keep their fixed keys (input.c). */
typedef enum {
    FLY_THROTTLE, FLY_FORWARD, FLY_BACK, FLY_STRAFE_LEFT, FLY_STRAFE_RIGHT, FLY_LIFT_UP, FLY_LIFT_DOWN,
    FLY_PITCH_UP, FLY_PITCH_DOWN, FLY_YAW_LEFT, FLY_YAW_RIGHT, FLY_ROLL_LEFT, FLY_ROLL_RIGHT,
    FLY_TARGET,   // lock onto what is near the gunsight (lock.h)
    FLY_HARDPOINT_1, FLY_HARDPOINT_2, FLY_HARDPOINT_3, FLY_HARDPOINT_4,
    FLY_BANK_12, FLY_BANK_34,
    FLY_ACTION_COUNT
} FlyAction;

enum { BIND_SLOT_KEYS, BIND_SLOT_PAD, BIND_SLOTS };

typedef enum {
    BIND_NONE,
    BIND_KEY,          // code: an SDL_Scancode
    BIND_MOUSE,        // code: an SDL mouse button
    BIND_PAD_BUTTON,   // code: an SDL_GameControllerButton
    BIND_PAD_AXIS      // code: an SDL_GameControllerAxis; dir +-1 one half of a stick,
                       // +-2 the whole axis as a lever (a throttle), read 0..1
} BindKind;

typedef struct { int kind, code, dir; } Bind;

void        binds_init(void);                  // the defaults, then controls.txt over them
void        binds_reset(void);                 // back to the defaults (and saved)
void        binds_save(void);
Bind        binds_get(FlyAction action, int slot);
void        binds_set(FlyAction action, int slot, Bind bind);
const char* binds_action_name(FlyAction action);
// How a binding reads on screen: "W", "Mouse Left", "RB", "Left Stick Up"; "-" for none.
void        binds_describe(Bind bind, char* out, int size);
// Whether a binding is the controller's kind (else the keyboard's and mouse's).
int         binds_is_pad(Bind bind);

/* Waiting for the next press, to bind it: begin, then every event goes
   through binds_handle_event until binds_capture_take hands one over.
   Escape (or a pad's Start) cancels: take returns -1. */
void binds_capture_begin(int slot);
int  binds_capturing(void);
void binds_handle_event(const SDL_Event* event);
int  binds_capture_take(Bind* out);   // 1 with a binding, -1 cancelled, 0 still waiting

#endif // BINDS_H
