#include "session.h"
#include "controls_menu.h"
#include "binds.h"
#include "camera.h"
#include "skin.h"
#include "tap.h"
#include "ui.h"
#include "retro.h"

#include <stdio.h>

/* Every control, in three parts (flying, on foot, both), then Reset and
   Back. Two columns, keyboard and pad. Longer than the screen: the list
   scrolls with the cursor. */
#define HEADER_FLY  -1
#define HEADER_FOOT -2
#define HEADER_BOTH -3
#define ROW_RESET_ID -4
#define ROW_BACK_ID  -5

static const int ENTRIES[] = {
    HEADER_FLY,
    FLY_THROTTLE, FLY_FORWARD, FLY_BACK, FLY_STRAFE_LEFT, FLY_STRAFE_RIGHT, FLY_LIFT_UP, FLY_LIFT_DOWN,
    FLY_PITCH_UP, FLY_PITCH_DOWN, FLY_YAW_LEFT, FLY_YAW_RIGHT, FLY_ROLL_LEFT, FLY_ROLL_RIGHT,
    FLY_TARGET, FLY_HARDPOINT_1, FLY_HARDPOINT_2, FLY_HARDPOINT_3, FLY_HARDPOINT_4, FLY_BANK_12, FLY_BANK_34,
    FLY_ABILITY_1, FLY_ABILITY_2, FLY_ABILITY_3, FLY_ABILITY_4, FLY_ITEMS, FLY_CONTRACTS, FLY_HOLD_PANEL,
    FLY_LEAVE_HELM,
    HEADER_FOOT,
    FOOT_UP, FOOT_DOWN, FOOT_LEFT, FOOT_RIGHT, FOOT_SPRINT,
    FOOT_AIM_UP, FOOT_AIM_DOWN, FOOT_AIM_LEFT, FOOT_AIM_RIGHT,
    FOOT_ATTACK, FOOT_SPECIAL, FOOT_SPELL, FOOT_ITEMS, FOOT_DROP, FOOT_VIEW, FOOT_DIAL,
    FOOT_QUICK_1, FOOT_QUICK_2, FOOT_QUICK_3, FOOT_QUICK_4, FOOT_QUICK_5,
    FOOT_QUICK_6, FOOT_QUICK_7, FOOT_QUICK_8, FOOT_QUICK_9, FOOT_QUICK_10,
    HEADER_BOTH,
    ACT_INTERACT, ACT_PAUSE,
    ROW_RESET_ID, ROW_BACK_ID,
};
#define ENTRY_COUNT ((int)(sizeof(ENTRIES) / sizeof(ENTRIES[0])))

static int open_now = 0;
static int row = 1, col = 0;  // row: an index into ENTRIES (never a header)
static int top = 0;           // the first entry shown
static int waiting = 0;       // capturing a press for (row, col)
static int settle = 0;        // frames to ignore input after a capture
static int prev_clear = 0;

static const SDL_Color WHITE = { 255, 255, 255, 255 };
static const SDL_Color DIM   = { 130, 130, 130, 255 };
static const SDL_Color FAINT = { 90, 96, 104, 255 };

static int is_header(int e) { return e == HEADER_FLY || e == HEADER_FOOT || e == HEADER_BOTH; }
static int is_action(int e) { return e >= 0; }

void controls_menu_open(void) {
    open_now = 1;
    row = 1; col = 0; top = 0;
    waiting = 0;
    settle = 2;   // the press that opened it is still down
}

int controls_menu_is_open(void) { return open_now; }

static void step(int d) {
    do row = (row + d + ENTRY_COUNT) % ENTRY_COUNT; while (is_header(ENTRIES[row]));
}

int controls_menu_update(const InputState* in) {
    if (!open_now) return 0;
    int act = ENTRIES[row];
    if (waiting) {
        Bind b;
        int got = binds_capture_take(&b);
        if (got == 0) return 1;
        waiting = 0;
        if (got > 0 && is_action(act)) {
            // Throttle takes a whole axis as a lever, the way it was pushed.
            if (act == FLY_THROTTLE && b.kind == BIND_PAD_AXIS) b.dir *= 2;
            binds_set((FlyAction)act, col, b);
            binds_save();
        }
        settle = 2;
        input_consume_edges();
        return 1;
    }
    if (settle > 0) { settle--; return 1; }

    // Clearing: Backspace or Delete, or X on a pad, on the cell under the cursor.
    const Uint8* keys = SDL_GetKeyboardState(NULL);
    int clear = keys[SDL_SCANCODE_BACKSPACE] || keys[SDL_SCANCODE_DELETE] ||
                input_pad_button(SDL_CONTROLLER_BUTTON_X);
    if (clear && !prev_clear && is_action(act)) {
        binds_set((FlyAction)act, col, (Bind){ BIND_NONE, 0, 0 });
        binds_save();
    }
    prev_clear = clear;

    /* Esc and B close it (the menus' own keys, fixed), and so does the pause
       control, unless that is one of them. */
    if (in->menu_cancel || in->pause) { open_now = 0; return 0; }
    if (in->menu_up)    step(-1);
    if (in->menu_down)  step(+1);
    if (in->menu_jump > 0 && in->menu_jump - 1 < ENTRY_COUNT * 2) {
        int e = (in->menu_jump - 1) / 2;
        if (!is_header(ENTRIES[e])) { row = e; col = (in->menu_jump - 1) % 2; }
    }
    if (in->menu_left)  col = 0;
    if (in->menu_right) col = 1;
    act = ENTRIES[row];
    if (!is_action(act)) col = 0;

    if (in->menu_confirm) {
        if (act == ROW_BACK_ID) { open_now = 0; return 0; }
        if (act == ROW_RESET_ID) { binds_reset(); return 1; }
        waiting = 1;
        binds_capture_begin(col);
        if (act == ACT_PAUSE) binds_capture_escape(1);   // Esc / Start may be what you want it on
    }
    return 1;
}

void controls_menu_draw(SDL_Renderer* r, TTF_Font* font) {
    if (!open_now) return;
    int lh = TTF_FontHeight(font), pitch = lh + 8;
    // A narrow view (split screen): the whole of its width, the columns closer.
    int narrow = ui_narrow();
    SDL_Rect panel = { 0, 0, narrow ? VIEW_WIDTH - STATION_PAD * 2 : 1240, VIEW_HEIGHT - 80 };
    panel.x = (VIEW_WIDTH - panel.w) / 2;
    panel.y = (VIEW_HEIGHT - panel.h) / 2;
    int shown = (panel.h - 22 - (pitch + 8) - pitch * 2 - 20) / pitch;   // rows that fit
    if (shown < 4) shown = 4;
    if (row < top + 1) top = row - 1;
    if (row > top + shown - 2) top = row - shown + 2;
    if (top > ENTRY_COUNT - shown) top = ENTRY_COUNT - shown;
    if (top < 0) top = 0;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 160);
    SDL_Rect veil = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_RenderFillRect(r, &veil);
    retro_veil(r);
    skin_panel(r, panel, SKIN_CARD, 255);

    int x = panel.x + 40, y = panel.y + 22;
    int col_x[2] = { panel.x + 560, panel.x + 900 }, cell_w = 320;
    if (narrow) { col_x[0] = panel.x + 380; col_x[1] = panel.x + 640; cell_w = 250; }
    draw_text(r, font, "CONTROLS", x, y, SKIN_ACCENT, 0);
    draw_text(r, font, "Keyboard / Mouse", col_x[0], y, DIM, 0);
    draw_text(r, font, "Controller", col_x[1], y, DIM, 0);
    y += pitch + 8;

    tap_group(row * 2 + col, TAP_FREE, 2, 0);
    for (int i = top; i < ENTRY_COUNT && i < top + shown; i++, y += pitch) {
        int e = ENTRIES[i], on_row = i == row;
        if (is_header(e)) {
            const char* h = e == HEADER_FLY ? "IN FLIGHT" : e == HEADER_FOOT ? "ON FOOT" : "BOTH";
            draw_text(r, font, h, x, y + 4, SKIN_ACCENT, 0);
            continue;
        }
        if (!is_action(e)) {
            SDL_Rect hit = { panel.x + 20, y - 4, panel.w - 40, pitch };
            tap_item(hit, i * 2);
            if (on_row) skin_row(r, hit);
            draw_text(r, font, e == ROW_RESET_ID ? "Reset all to defaults" : "Back", x, y, on_row ? WHITE : DIM, 0);
            continue;
        }
        draw_text(r, font, binds_action_name((FlyAction)e), x, y, on_row ? WHITE : DIM, 0);
        for (int c = 0; c < BIND_SLOTS; c++) {
            SDL_Rect cell = { col_x[c] - 12, y - 4, cell_w, pitch };
            tap_item(cell, i * 2 + c);
            int chosen = on_row && c == col;
            if (chosen) skin_row(r, cell);
            char name[48];
            if (chosen && waiting) snprintf(name, sizeof(name), c ? "Press a button..." : "Press a key...");
            else binds_describe(binds_get((FlyAction)e, c), name, sizeof(name));
            SDL_Color color = chosen ? WHITE : binds_get((FlyAction)e, c).kind == BIND_NONE ? FAINT : DIM;
            draw_text(r, font, name, col_x[c], y, color, 0);
        }
    }
    // More above or below.
    if (top > 0) draw_text(r, font, "...", panel.x + panel.w - 80, panel.y + 22 + pitch + 8, FAINT, 0);
    if (top + shown < ENTRY_COUNT) draw_text(r, font, "...", panel.x + panel.w - 80, y - pitch, FAINT, 0);
    y += pitch / 2;
    const char* help = waiting ? (ENTRIES[row] == ACT_PAUSE ? "Press what pauses the game." : "Esc or Start cancels.")
                               : "Enter / A: rebind     Backspace / X: clear     Esc / B: back";
    draw_text(r, font, help, x, y, FAINT, 0);
}

/* Split screen: one player's controls menu: open, its cursor, a key being bound (session.h). */
SESSION_STATE(controls_menu,
    SESSION_VAR(open_now) SESSION_VAR(row) SESSION_VAR(col) SESSION_VAR(top) SESSION_VAR(waiting) SESSION_VAR(settle)
    SESSION_VAR(prev_clear))
