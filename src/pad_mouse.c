#include "pad_mouse.h"
#include "display.h"
#include "input.h"
#include "camera.h"

#include <math.h>

static float cur_x = -1.0f, cur_y = -1.0f;
static Uint32 last_tick = 0, used_at = 0;
static int was_down[SDL_CONTROLLER_BUTTON_MAX];

#define DEADZONE 0.18f

static float stick(SDL_GameControllerAxis a) {
    float v = input_pad_axis(a);
    if (fabsf(v) < DEADZONE) return 0.0f;
    float m = (fabsf(v) - DEADZONE) / (1.0f - DEADZONE);
    return (v < 0 ? -1.0f : 1.0f) * m;
}

static void push_mouse(Uint32 type, int x, int y, Uint8 button) {
    SDL_Event e;
    SDL_memset(&e, 0, sizeof(e));
    e.type = type;
    if (type == SDL_MOUSEMOTION) {
        e.motion.x = x; e.motion.y = y;
        e.motion.state = was_down[SDL_CONTROLLER_BUTTON_A] ? SDL_BUTTON_LMASK : 0;
    } else {
        e.button.x = x; e.button.y = y;
        e.button.button = button;
        e.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
        e.button.clicks = 1;
        e.button.which = SDL_TOUCH_MOUSEID;   // made up here: not the mouse being used (input.c)
    }
    SDL_PushEvent(&e);
}

static void push_key(SDL_Keycode k) {
    if (!k) return;
    SDL_Event e;
    SDL_memset(&e, 0, sizeof(e));
    e.type = SDL_KEYDOWN;
    e.key.state = SDL_PRESSED;
    e.key.keysym.sym = k;
    e.key.keysym.scancode = SDL_GetScancodeFromKey(k);
    e.key.keysym.unused = PAD_MOUSE_MARK;   // made up here: not the keyboard being used (input.c)
    SDL_PushEvent(&e);
}

void pad_mouse_update(const PadMouseKeys* keys) {
    Uint32 now = SDL_GetTicks();
    float dt = (now - last_tick) / 1000.0f;
    if (dt > 0.05f || last_tick == 0) dt = 0.0f;
    // Not called for a while: the screen opened again. Start from the mouse,
    // and let whatever is held already (the button that opened it) go first.
    if (now - last_tick > 250 || last_tick == 0) {
        int mx, my;
        display_mouse_state(&mx, &my);
        cur_x = (float)mx; cur_y = (float)my;
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; b++) was_down[b] = input_pad_button((SDL_GameControllerButton)b);
        used_at = 0;
    }
    last_tick = now;
    if (!input_controller_connected()) return;

    // The mouse moved by hand: the cursor goes where it is.
    {
        int mx, my;
        static int last_mx = -1, last_my = -1;
        display_mouse_state(&mx, &my);
        if ((mx != last_mx || my != last_my) && last_mx >= 0) { cur_x = (float)mx; cur_y = (float)my; used_at = 0; }
        last_mx = mx; last_my = my;
    }

    float sx = stick(SDL_CONTROLLER_AXIS_LEFTX), sy = stick(SDL_CONTROLLER_AXIS_LEFTY);
    if (sx || sy) {
        // Slow near the middle for placing, quick at the edge for crossing the screen.
        float speed = 260.0f + 1300.0f * (sx * sx + sy * sy);
        cur_x += sx * speed * dt;
        cur_y += sy * speed * dt;
        if (cur_x < 0) cur_x = 0;
        if (cur_y < 0) cur_y = 0;
        if (cur_x > VIEW_WIDTH - 1) cur_x = (float)(VIEW_WIDTH - 1);
        if (cur_y > VIEW_HEIGHT - 1) cur_y = (float)(VIEW_HEIGHT - 1);
        push_mouse(SDL_MOUSEMOTION, (int)cur_x, (int)cur_y, 0);
        used_at = now;
    }

    static const SDL_GameControllerButton BUTTONS[] = {
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
        SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
        SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
        SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT };
    for (size_t i = 0; i < sizeof(BUTTONS) / sizeof(BUTTONS[0]); i++) {
        SDL_GameControllerButton b = BUTTONS[i];
        int down = input_pad_button(b);
        int pressed = down && !was_down[b], released = !down && was_down[b];
        was_down[b] = down;
        if (!pressed && !released) continue;
        used_at = now;
        if (b == SDL_CONTROLLER_BUTTON_A) {
            push_mouse(pressed ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP, (int)cur_x, (int)cur_y, SDL_BUTTON_LEFT);
            continue;
        }
        if (!pressed) continue;
        SDL_Keycode k = 0;
        switch (b) {
            case SDL_CONTROLLER_BUTTON_B: k = keys->b; break;
            case SDL_CONTROLLER_BUTTON_X: k = keys->x; break;
            case SDL_CONTROLLER_BUTTON_Y: k = keys->y; break;
            case SDL_CONTROLLER_BUTTON_START: k = keys->start; break;
            case SDL_CONTROLLER_BUTTON_BACK: k = keys->back; break;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: k = keys->lb; break;
            case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: k = keys->rb; break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: k = keys->left; break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: k = keys->right; break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: case SDL_CONTROLLER_BUTTON_DPAD_DOWN: {
                // Up and down are the wheel, for scrolling a list.
                SDL_Event e;
                SDL_memset(&e, 0, sizeof(e));
                e.type = SDL_MOUSEWHEEL;
                e.wheel.y = b == SDL_CONTROLLER_BUTTON_DPAD_UP ? 1 : -1;
                SDL_PushEvent(&e);
                break;
            }
            default: break;
        }
        push_key(k);
    }
}

void pad_mouse_pan(float* x, float* y) {
    *x = input_controller_connected() ? stick(SDL_CONTROLLER_AXIS_RIGHTX) : 0.0f;
    *y = input_controller_connected() ? stick(SDL_CONTROLLER_AXIS_RIGHTY) : 0.0f;
}

void pad_mouse_draw(SDL_Renderer* r) {
    if (!used_at) return;
    int x = (int)cur_x, y = (int)cur_y;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    // An arrow: dark under, light over, so it shows on anything.
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0) SDL_SetRenderDrawColor(r, 0, 0, 0, 220);
        else SDL_SetRenderDrawColor(r, 240, 240, 245, 255);
        int grow = pass == 0 ? 2 : 0;
        for (int i = 0; i < 22 + grow; i++) {
            int w = i * 11 / 22 + grow;
            SDL_RenderDrawLine(r, x - grow / 2, y + i - grow, x + w - grow / 2, y + i - grow);
        }
    }
}
