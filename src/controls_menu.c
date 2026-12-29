#include "session.h"
#include "controls_menu.h"
#include "binds.h"
#include "camera.h"
#include "skin.h"
#include "tap.h"
#include "ui.h"
#include "retro.h"

#include <stdio.h>

/* Rows: one an action, then Reset and Back. Two columns, keyboard and pad. */
#define ROW_RESET (FLY_ACTION_COUNT)
#define ROW_BACK  (FLY_ACTION_COUNT + 1)
#define ROW_COUNT (FLY_ACTION_COUNT + 2)

static int open_now = 0;
static int row = 0, col = 0;
static int waiting = 0;       // capturing a press for (row, col)
static int settle = 0;        // frames to ignore input after a capture
static int prev_clear = 0;

static const SDL_Color WHITE = { 255, 255, 255, 255 };
static const SDL_Color DIM   = { 130, 130, 130, 255 };
static const SDL_Color FAINT = { 90, 96, 104, 255 };

void controls_menu_open(void) {
    open_now = 1;
    row = col = 0;
    waiting = 0;
    settle = 2;   // the press that opened it is still down
}

int controls_menu_is_open(void) { return open_now; }

int controls_menu_update(const InputState* in) {
    if (!open_now) return 0;
    if (waiting) {
        Bind b;
        int got = binds_capture_take(&b);
        if (got == 0) return 1;
        waiting = 0;
        if (got > 0) {
            // Throttle takes a whole axis as a lever, the way it was pushed.
            if (row == FLY_THROTTLE && b.kind == BIND_PAD_AXIS) b.dir *= 2;
            binds_set((FlyAction)row, col, b);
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
    if (clear && !prev_clear && row < FLY_ACTION_COUNT) {
        binds_set((FlyAction)row, col, (Bind){ BIND_NONE, 0, 0 });
        binds_save();
    }
    prev_clear = clear;

    if (in->menu_cancel || in->pause) { open_now = 0; return 0; }
    if (in->menu_up)    row = (row - 1 + ROW_COUNT) % ROW_COUNT;
    if (in->menu_down)  row = (row + 1) % ROW_COUNT;
    if (in->menu_left)  col = 0;
    if (in->menu_right) col = 1;
    if (row >= FLY_ACTION_COUNT) col = 0;

    if (in->menu_confirm) {
        if (row == ROW_BACK) { open_now = 0; return 0; }
        if (row == ROW_RESET) { binds_reset(); return 1; }
        waiting = 1;
        binds_capture_begin(col);
    }
    return 1;
}

void controls_menu_draw(SDL_Renderer* r, TTF_Font* font) {
    if (!open_now) return;
    int lh = TTF_FontHeight(font), pitch = lh + 8;
    // A narrow view (split screen): the whole of its width, the columns closer.
    int narrow = ui_narrow();
    SDL_Rect panel = { 0, 0, narrow ? VIEW_WIDTH - STATION_PAD * 2 : 1240, pitch * (ROW_COUNT + 4) + 40 };
    panel.x = (VIEW_WIDTH - panel.w) / 2;
    panel.y = (VIEW_HEIGHT - panel.h) / 2;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 160);
    SDL_Rect veil = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_RenderFillRect(r, &veil);
    retro_veil(r);
    skin_panel(r, panel, SKIN_CARD, 255);

    int x = panel.x + 40, y = panel.y + 22;
    int col_x[2] = { panel.x + 520, panel.x + 880 }, cell_w = 340;
    if (narrow) { col_x[0] = panel.x + 380; col_x[1] = panel.x + 640; cell_w = 250; }
    draw_text(r, font, "FLIGHT CONTROLS", x, y, SKIN_ACCENT, 0);
    draw_text(r, font, "Keyboard / Mouse", col_x[0], y, DIM, 0);
    draw_text(r, font, "Controller", col_x[1], y, DIM, 0);
    y += pitch + 8;

    tap_group(row * 2 + col, TAP_GRID, 2, 0);
    for (int i = 0; i < ROW_COUNT; i++, y += pitch) {
        if (i == ROW_RESET) y += pitch / 2;   // a gap before the two buttons
        int on_row = i == row;
        if (i >= FLY_ACTION_COUNT) {
            SDL_Rect hit = { panel.x + 20, y - 4, panel.w - 40, pitch };
            tap_item(hit, i * 2);
            if (on_row) skin_row(r, hit);
            draw_text(r, font, i == ROW_RESET ? "Reset to defaults" : "Back", x, y, on_row ? WHITE : DIM, 0);
            continue;
        }
        draw_text(r, font, binds_action_name((FlyAction)i), x, y, on_row ? WHITE : DIM, 0);
        for (int c = 0; c < BIND_SLOTS; c++) {
            SDL_Rect cell = { col_x[c] - 12, y - 4, cell_w, pitch };
            tap_item(cell, i * 2 + c);
            int chosen = on_row && c == col;
            if (chosen) skin_row(r, cell);
            char name[48];
            if (chosen && waiting) snprintf(name, sizeof(name), c ? "Press a button..." : "Press a key...");
            else binds_describe(binds_get((FlyAction)i, c), name, sizeof(name));
            SDL_Color color = chosen ? WHITE : binds_get((FlyAction)i, c).kind == BIND_NONE ? FAINT : DIM;
            draw_text(r, font, name, col_x[c], y, color, 0);
        }
    }
    y += pitch / 2;
    const char* help = waiting ? "Esc or Start cancels."
                               : "Enter / A: rebind     Backspace / X: clear     Esc / B: back";
    draw_text(r, font, help, x, y, FAINT, 0);
}

/* Split screen: one player's controls menu: open, its cursor, a key being bound (session.h). */
SESSION_STATE(controls_menu,
    SESSION_VAR(open_now) SESSION_VAR(row) SESSION_VAR(col) SESSION_VAR(waiting) SESSION_VAR(settle)
    SESSION_VAR(prev_clear))
