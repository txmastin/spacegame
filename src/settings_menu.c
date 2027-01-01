#include "session.h"
#include "settings_menu.h"
#include "controls_menu.h"
#include "display.h"
#include "camera.h"
#include "skin.h"
#include "tap.h"
#include "ui.h"
#include "retro.h"

#include <stdio.h>

/* Four rows: how the window is, its resolution, the controls, back. Left and
   right step the first two through their choices; Enter steps them on too. */
enum { ROW_DISPLAY, ROW_SIZE, ROW_CONTROLS, ROW_BACK, ROW_COUNT };

static int open_now = 0;
static int row = 0;

static const SDL_Color WHITE = { 255, 255, 255, 255 };
static const SDL_Color DIM   = { 130, 130, 130, 255 };
static const SDL_Color FAINT = { 90, 96, 104, 255 };

void settings_menu_open(void) {
    open_now = 1;
    row = 0;
}

int settings_menu_is_open(void) { return open_now; }

static void step_display(int d) {
    int m = ((int)display_mode() + d + DISPLAY_MODE_COUNT) % DISPLAY_MODE_COUNT;
    display_set_mode((DisplayMode)m);
}

static void step_size(int d) {
    int n = display_size_count();
    if (n <= 1) return;
    int i = display_size_index();
    if (i < 0) {   // a size of its own (the window dragged): from the nearest below or above
        i = d > 0 ? -1 : n;
    }
    i += d;
    if (i < 0) i = n - 1;
    if (i >= n) i = 0;
    display_set_size_index(i);
}

int settings_menu_update(const InputState* in) {
    if (!open_now) return 0;
    if (controls_menu_is_open()) { controls_menu_update(in); return 1; }   // its own Esc and B

    if (in->menu_cancel || in->pause) { open_now = 0; return 0; }
    if (in->menu_up)   row = (row + ROW_COUNT - 1) % ROW_COUNT;
    if (in->menu_down) row = (row + 1) % ROW_COUNT;
    if (in->menu_left || in->menu_right) {
        int d = in->menu_right ? 1 : -1;
        if (row == ROW_DISPLAY) step_display(d);
        else if (row == ROW_SIZE) step_size(d);
    }
    if (in->menu_confirm) {
        switch (row) {
            case ROW_DISPLAY:  step_display(1); break;
            case ROW_SIZE:     step_size(1); break;
            case ROW_CONTROLS: controls_menu_open(); break;
            case ROW_BACK:     open_now = 0; return 0;
        }
    }
    return 1;
}

void settings_menu_draw(SDL_Renderer* r, TTF_Font* font) {
    if (!open_now) return;
    if (controls_menu_is_open()) { controls_menu_draw(r, font); return; }
    int lh = TTF_FontHeight(font), pitch = lh + 14;
    int narrow = ui_narrow();
    SDL_Rect panel = { 0, 0, narrow ? VIEW_WIDTH - STATION_PAD * 2 : 900, pitch * (ROW_COUNT + 3) + 40 };
    panel.x = (VIEW_WIDTH - panel.w) / 2;
    panel.y = (VIEW_HEIGHT - panel.h) / 2;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 160);
    SDL_Rect veil = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_RenderFillRect(r, &veil);
    retro_veil(r);
    skin_panel(r, panel, SKIN_CARD, 255);

    int x = panel.x + 40, y = panel.y + 22, value_x = panel.x + (narrow ? panel.w / 2 : 380);
    draw_text(r, font, "SETTINGS", x, y, SKIN_ACCENT, 0);
    y += pitch + 8;

    tap_group(row, TAP_LIST, 1, 0);
    for (int i = 0; i < ROW_COUNT; i++, y += pitch) {
        int on = i == row;
        SDL_Rect hit = { panel.x + 20, y - 6, panel.w - 40, pitch };
        tap_item(hit, i);
        if (on) skin_row(r, hit);
        SDL_Color c = on ? WHITE : DIM;
        char value[64] = "";
        int fixed = 0;   // only the one choice
        switch (i) {
            case ROW_DISPLAY:
                draw_text(r, font, "Display", x, y, c, 0);
                snprintf(value, sizeof(value), "%s", display_mode_name(display_mode()));
                break;
            case ROW_SIZE:
                draw_text(r, font, "Resolution", x, y, c, 0);
                display_size_text(value, sizeof(value));
                fixed = display_size_count() <= 1;
                break;
            case ROW_CONTROLS: draw_text(r, font, "Controls", x, y, c, 0); break;
            case ROW_BACK:     draw_text(r, font, "Back", x, y, c, 0); break;
        }
        if (value[0]) {
            char shown[80];
            if (on && !fixed) snprintf(shown, sizeof(shown), "<  %s  >", value);
            else snprintf(shown, sizeof(shown), "%s", value);
            draw_text(r, font, shown, value_x, y, fixed ? FAINT : c, 0);
        }
    }
    y += pitch / 2;
    const char* help = row == ROW_SIZE && display_mode() == DISPLAY_BORDERLESS ? "Borderless is always the desktop's resolution."
                     : row <= ROW_SIZE ? "Left / Right: change     Esc / B: back"
                                       : "Enter / A: choose     Esc / B: back";
    draw_text(r, font, help, x, y, FAINT, 0);
}

/* Split screen: one player's settings screen: open, and its cursor (session.h). */
SESSION_STATE(settings_menu, SESSION_VAR(open_now) SESSION_VAR(row))
