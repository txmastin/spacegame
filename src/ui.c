#include "cave.h"
#include "world.h"
#include "ui.h"
#include "clock.h"
#include "space_mode.h"
#include "mission.h"
#include "credits.h"
#include "ship.h"
#include "hangar.h"
#include "input.h"
#include "difficulty.h"
#include "cargo.h"
#include "ore.h"
#include "station.h"
#include "contracts.h"
#include "bounty.h"
#include "camera.h"
#include "skin.h"
#include "icons.h"

#include <math.h>

#include <stdio.h>
#include <string.h>

// name, units, value -- used for both the HOLD header and its ore rows so the
// columns always agree.
#define CARGO_ROW_FORMAT "%-8s %4du %6d cr"

// Row pitch and framing shared by every station panel, so they all sit on the
// same grid however different their contents are.
static int station_pitch(TTF_Font* font) {
    return TTF_FontHeight(font) + STATION_ROW_GAP;
}

static SDL_Rect station_frame(SDL_Renderer* renderer, TTF_Font* font,
                              int x, int y, int content_width, int rows,
                              int min_width) {
    int width = content_width + STATION_PAD * 2;
    if (width < min_width) width = min_width;

    SDL_Rect rect = { x, y, width,
                      rows * station_pitch(font) + STATION_PAD * 2 };

    skin_panel(renderer, rect, SKIN_CARD, 255);
    return rect;
}

#define UI_PADDING 8
#define UI_SPACING 4

static const SDL_Color COLOR_WHITE   = { 255, 255, 255, 255 };
static const SDL_Color COLOR_DIM     = { 130, 130, 130, 255 };
static const SDL_Color COLOR_ACCENT  = { 120, 240, 220, 255 };   // SKIN_ACCENT
static const SDL_Color COLOR_CREDITS = { 255, 220, 120, 255 };
static const SDL_Color COLOR_UNAFFORDABLE = { 170, 80, 80, 255 };

int draw_text(SDL_Renderer* renderer, TTF_Font* font, const char* text,
              int x, int y, SDL_Color color, int strike) {
    SDL_Surface* surface = TTF_RenderText_Solid(font, text, color);
    if (!surface) return 0;

    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    if (texture) SDL_SetTextureAlphaMod(texture, color.a);   // so text fades with its box
    SDL_Rect dst = { x, y, surface->w, surface->h };
    SDL_RenderCopy(renderer, texture, NULL, &dst);

    if (strike) {
        int mid = y + surface->h / 2;
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
        SDL_RenderDrawLine(renderer, x, mid, x + surface->w, mid);
    }

    int height = surface->h;
    SDL_FreeSurface(surface);
    SDL_DestroyTexture(texture);
    return height;
}

// Measures the pixel width of a string in `font`, 0 if it can't be measured.
static int text_width(TTF_Font* font, const char* text) {
    int w = 0, h = 0;
    if (TTF_SizeText(font, text, &w, &h) != 0) return 0;
    (void)h;
    return w;
}

// Draws the translucent panel background used by every UI box.
static void draw_panel(SDL_Renderer* renderer, SDL_Rect rect) {
    skin_panel(renderer, rect, SKIN_FRAME, 230);
}

/* Icons sit in a column of their own at the start of a row, as tall as the
   text, so rows with and without one still line up. */
static int icon_size(TTF_Font* font) { return TTF_FontHeight(font); }
static int icon_column(TTF_Font* font) { return icon_size(font) + 10; }

static void draw_icon_text(SDL_Renderer* r, TTF_Font* font, Icon icon, const char* text,
                           int x, int y, SDL_Color color, int strike) {
    skin_icon(r, icon, x, y, icon_size(font), color);
    draw_text(r, font, text, x + icon_column(font), y, color, strike);
}

/* The lit bar behind the chosen row of a panel, `text_y` being the row's
   text; it reaches across the panel inside its padding. */
static void highlight_row(SDL_Renderer* r, TTF_Font* font, SDL_Rect panel, int text_y) {
    int h = TTF_FontHeight(font) + STATION_ROW_GAP;
    SDL_Rect row = { panel.x + STATION_PAD / 2, text_y - STATION_ROW_GAP / 2,
                     panel.w - STATION_PAD, h };
    skin_row(r, row);
}

#define HUD_BAR_W 140
#define HUD_BAR_H 14

int draw_ui_box(SDL_Renderer* renderer, TTF_Font* font, const PlayerShip* player) {
    char lines[8][80];
    Icon icons[8];
    float meter[8];   // < 0: no bar beside this line
    SDL_Color meter_color[8];

    (void)player;

    for (int i = 0; i < 8; i++) meter[i] = -1;

    sprintf(lines[0], "HULL    %d/%d", ship_hull(), ship_max_hull());
    icons[0] = ICON_ROCKET;
    meter[0] = ship_max_hull() > 0 ? (float)ship_hull() / ship_max_hull() : 0;
    meter_color[0] = meter[0] < 0.3f ? (SDL_Color){ 235, 90, 80, 255 } : (SDL_Color){ 110, 230, 150, 255 };
    if (ship_shield_capacity() > 0) {
        sprintf(lines[1], "SHIELD  %d/%d", ship_shield(), ship_shield_capacity());
        meter[1] = (float)ship_shield() / ship_shield_capacity();
        meter_color[1] = (SDL_Color){ 110, 190, 255, 255 };
    } else
        sprintf(lines[1], "SHIELD  --");
    icons[1] = ICON_SHIELD;
    sprintf(lines[2], "AMMO    %d", ship_ammo());
    icons[2] = ICON_AMMO;
    sprintf(lines[3], "THREAT  %d   %dm", difficulty_level(),
            (int)difficulty_player_distance());
    icons[3] = ICON_SKULL;
    sprintf(lines[4], "CREDITS %d", credits_get());
    icons[4] = ICON_CREDITS;
    char when[32];
    clock_format(when, sizeof(when));   // the same clock as on the stations
    snprintf(lines[5], sizeof(lines[5]), "%s", when);
    icons[5] = ICON_NONE;

    int line_count = 6;
    if (bounty_get() > 0) {
        sprintf(lines[6], "WANTED  %d", bounty_get());
        icons[6] = ICON_POLICE;
        line_count = 7;
    }
    int line_height = TTF_FontHeight(font);

    int max_width = 0;
    for (int i = 0; i < line_count; i++) {
        int w = text_width(font, lines[i]);
        if (w > max_width) max_width = w;
    }

    SDL_Rect bg_rect = {
        10, 10,
        icon_column(font) + max_width + 16 + HUD_BAR_W + UI_PADDING * 3,
        line_height * line_count + UI_SPACING * (line_count - 1) + UI_PADDING * 4
    };
    draw_panel(renderer, bg_rect);

    int x = bg_rect.x + UI_PADDING * 3 / 2;
    int y = bg_rect.y + UI_PADDING * 2;
    for (int i = 0; i < line_count; i++) {
        SDL_Color color = COLOR_WHITE;
        if (bounty_get() > 0 && i == line_count - 1) color = COLOR_UNAFFORDABLE;
        else if (i == 4) color = COLOR_CREDITS;
        else if (i == 5) color = COLOR_DIM;
        SDL_Color tint = (i < 4) ? COLOR_ACCENT : color;
        skin_icon(renderer, icons[i], x, y, line_height, tint);
        draw_text(renderer, font, lines[i], x + icon_column(font), y, color, 0);
        if (meter[i] >= 0) {
            SDL_Rect bar = { x + icon_column(font) + max_width + 16,
                             y + (line_height - HUD_BAR_H) / 2, HUD_BAR_W, HUD_BAR_H };
            skin_bar(renderer, bar, meter[i], meter_color[i]);
        }
        y += line_height + UI_SPACING;
    }

    return bg_rect.y + bg_rect.h;
}

static int contracts_expanded = 1;
static int hold_expanded = 1;

void ui_toggle_contracts_panel(void) { contracts_expanded = !contracts_expanded; }
void ui_toggle_hold_panel(void)      { hold_expanded = !hold_expanded; }
int  ui_contracts_panel_expanded(void) { return contracts_expanded; }
int  ui_hold_panel_expanded(void)      { return hold_expanded; }

int draw_mission_panel(SDL_Renderer* renderer, TTF_Font* font, int x, int y) {
    int count = contracts_expanded ? mission_active_count() : 0;
    int line_height = TTF_FontHeight(font);

    char header[64];
    int pending = mission_pending_reward();
    if (pending > 0)
        snprintf(header, sizeof(header), "CONTRACTS   %d cr due", pending);
    else
        snprintf(header, sizeof(header), "CONTRACTS");

    char lines[MAX_ACTIVE_MISSIONS][96];
    for (int i = 0; i < count; i++) {
        const Mission* m = mission_active_get(i);
        char desc[64];
        mission_describe(m, desc, sizeof(desc));

        if (m->type == MISSION_MINE)
            // Progress only moves at the counter, so show the hold alongside it.
            snprintf(lines[i], sizeof(lines[i]), "%s  %d/%d  (hold %d)",
                     desc, m->progress, m->target, cargo_get(m->ore));
        else
            snprintf(lines[i], sizeof(lines[i]), "%s  %d/%d", desc, m->progress, m->target);
    }

    const char* empty_text = "none";

    // Collapsed: the title line alone, nothing under it.
    if (!contracts_expanded) {
        SDL_Rect bar = { x, y, text_width(font, header) + UI_PADDING * 2,
                         line_height + UI_PADDING * 2 };
        draw_panel(renderer, bar);
        draw_text(renderer, font, header, bar.x + UI_PADDING, bar.y + UI_PADDING,
                  COLOR_ACCENT, 0);
        return bar.y + bar.h;
    }

    int max_width = text_width(font, header);
    if (count == 0) {
        int w = text_width(font, empty_text);
        if (w > max_width) max_width = w;
    }
    for (int i = 0; i < count; i++) {
        int w = text_width(font, lines[i]) + icon_column(font);
        if (w > max_width) max_width = w;
    }

    int body_lines = (count == 0) ? 1 : count;
    int total_lines = body_lines + 1;               // header

    SDL_Rect bg_rect = {
        x, y,
        max_width + UI_PADDING * 2,
        line_height * total_lines + UI_SPACING * (total_lines - 1) + UI_PADDING * 2
    };
    draw_panel(renderer, bg_rect);

    int text_x = bg_rect.x + UI_PADDING;
    int text_y = bg_rect.y + UI_PADDING;

    draw_text(renderer, font, header, text_x, text_y, COLOR_ACCENT, 0);
    text_y += line_height + UI_SPACING;

    if (count == 0) {
        draw_text(renderer, font, empty_text, text_x, text_y, COLOR_DIM, 0);
        return bg_rect.y + bg_rect.h;
    }

    for (int i = 0; i < count; i++) {
        const Mission* m = mission_active_get(i);
        SDL_Color color = m->complete ? COLOR_ACCENT : COLOR_WHITE;
        draw_icon_text(renderer, font, icon_for_mission(m->type), lines[i], text_x, text_y,
                       color, m->complete);
        text_y += line_height + UI_SPACING;
    }

    return bg_rect.y + bg_rect.h;
}

void draw_cargo_panel(SDL_Renderer* renderer, TTF_Font* font, int x, int y) {
    int line_height = TTF_FontHeight(font);

    char header[64];
    snprintf(header, sizeof(header), CARGO_ROW_FORMAT, "HOLD", cargo_units(), cargo_value());

    char lines[ORE_COUNT][64];
    OreType shown[ORE_COUNT];
    int count = 0;
    for (int i = 0; i < ORE_COUNT; i++) {
        int units = cargo_get((OreType)i);
        if (units <= 0) continue;   // only list what is actually aboard

        snprintf(lines[count], sizeof(lines[count]), CARGO_ROW_FORMAT,
                 ore_name((OreType)i), units, units * ore_value((OreType)i));
        shown[count] = (OreType)i;
        count++;
    }

    const char* empty_text = "empty";

    // Collapsed: the title carries the totals, so it stays useful on its own.
    if (!hold_expanded) {
        SDL_Rect bar = { x, y, text_width(font, header) + UI_PADDING * 2,
                         line_height + UI_PADDING * 2 };
        draw_panel(renderer, bar);
        draw_text(renderer, font, header, bar.x + UI_PADDING, bar.y + UI_PADDING,
                  COLOR_ACCENT, 0);
        return;
    }

    int max_width = text_width(font, header);
    if (count == 0) {
        int w = text_width(font, empty_text);
        if (w > max_width) max_width = w;
    }
    for (int i = 0; i < count; i++) {
        int w = text_width(font, lines[i]) + icon_column(font);
        if (w > max_width) max_width = w;
    }

    int total_lines = (count == 0 ? 1 : count) + 1;
    SDL_Rect bg_rect = {
        x, y,
        max_width + UI_PADDING * 2,
        line_height * total_lines + UI_SPACING * (total_lines - 1) + UI_PADDING * 2
    };
    draw_panel(renderer, bg_rect);

    int text_x = bg_rect.x + UI_PADDING;
    int text_y = bg_rect.y + UI_PADDING;

    draw_text(renderer, font, header, text_x, text_y, COLOR_ACCENT, 0);
    text_y += line_height + UI_SPACING;

    if (count == 0) {
        draw_text(renderer, font, empty_text, text_x, text_y, COLOR_DIM, 0);
        return;
    }

    // Each line is tinted with its ore so the hold reads at a glance.
    for (int i = 0; i < count; i++) {
        draw_icon_text(renderer, font, ICON_RESOURCES, lines[i], text_x, text_y,
                       ore_color(shown[i]), 0);
        text_y += line_height + UI_SPACING;
    }
}

void draw_mission_board(SDL_Renderer* renderer, TTF_Font* font,
                        const char* title, const char* blurb, int selected) {
    int count = contracts_row_count();

    char header[96];
    snprintf(header, sizeof(header), "%s", title);

    char lines[CONTRACT_MAX_ROWS][192];
    for (int i = 0; i < count; i++) {
        const ContractRow* row = contracts_get_row(i);

        if (row->kind == CONTRACT_ROW_HEADER)
            snprintf(lines[i], sizeof(lines[i]), "  %s", row->label);
        else
            snprintf(lines[i], sizeof(lines[i]), "%-40s %-14s %s",
                     row->label, row->value, row->status);
    }

    int lead = text_width(font, "> ");   // the cursor's column
    int max_width = text_width(font, header);
    int tw = text_width(font, blurb);
    if (tw > max_width) max_width = tw;
    for (int i = 0; i < count; i++) {
        int w = text_width(font, lines[i]) + lead + icon_column(font);
        if (w > max_width) max_width = w;
    }

    SDL_Rect bg_rect = station_frame(renderer, font, STATION_PANEL_X, STATION_PANEL_Y,
                                     max_width, count + 3, STATION_PANEL_MIN_W);
    int pitch = station_pitch(font);
    int text_x = bg_rect.x + STATION_PAD;
    int text_y = bg_rect.y + STATION_PAD;

    draw_text(renderer, font, header, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch;
    draw_text(renderer, font, blurb, text_x, text_y, COLOR_DIM, 0);
    text_y += pitch + STATION_ROW_GAP;

    for (int i = 0; i < count; i++) {
        const ContractRow* row = contracts_get_row(i);

        SDL_Color color = COLOR_WHITE;
        if (row->kind == CONTRACT_ROW_HEADER)   color = COLOR_ACCENT;
        else if (row->kind == CONTRACT_ROW_BOUNTY)
            color = row->affordable ? COLOR_CREDITS : COLOR_UNAFFORDABLE;
        else if (row->kind == CONTRACT_ROW_SELL)  color = COLOR_CREDITS;
        else if (row->tinted)                   color = ore_color(row->ore);
        if (!row->selectable && row->kind != CONTRACT_ROW_HEADER) {
            // Dim anything that cannot be acted on right now.
            color.r = (Uint8)(color.r * 0.55f);
            color.g = (Uint8)(color.g * 0.55f);
            color.b = (Uint8)(color.b * 0.55f);
        }

        if (row->kind == CONTRACT_ROW_HEADER) {
            draw_text(renderer, font, lines[i], text_x, text_y, color, 0);
        } else {
            if (i == selected) {
                highlight_row(renderer, font, bg_rect, text_y);
                draw_text(renderer, font, ">", text_x, text_y, COLOR_ACCENT, 0);
            }
            draw_icon_text(renderer, font, row->icon, lines[i], text_x + lead, text_y, color, 0);
        }
        text_y += pitch;
    }

}

/* The hangar and its two stores share one row panel. `tabs`, when given, is a
   strip drawn under the title the way the mission board lists its factions. */
static void draw_hangar_panel(SDL_Renderer* renderer, TTF_Font* font,
                              const char* title, const char* tabs, int selected) {
    int count = hangar_row_count();

    const char* header = title;

    char lines[HANGAR_MAX_ROWS][128];
    for (int i = 0; i < count; i++) {
        const HangarRow* row = hangar_get_row(i);

        if (row->kind == HANGAR_ROW_HEADER) {
            snprintf(lines[i], sizeof(lines[i]), "  %s", row->label);
        } else {
            snprintf(lines[i], sizeof(lines[i]), "%-22s %-16s %s",
                     row->label, row->value, row->status);
        }
    }

    int lead = text_width(font, "> ");
    int max_width = text_width(font, header);
    if (tabs) {
        int tw = text_width(font, tabs);
        if (tw > max_width) max_width = tw;
    }
    for (int i = 0; i < count; i++) {
        int w = text_width(font, lines[i]) + lead + icon_column(font);
        if (w > max_width) max_width = w;
    }

    SDL_Rect bg_rect = station_frame(renderer, font, STATION_PANEL_X, STATION_PANEL_Y,
                                     max_width, count + (tabs ? 3 : 2),
                                     STATION_PANEL_MIN_W);
    int pitch = station_pitch(font);
    int text_x = bg_rect.x + STATION_PAD;
    int text_y = bg_rect.y + STATION_PAD;

    draw_text(renderer, font, header, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch;

    if (tabs) {
        draw_text(renderer, font, tabs, text_x, text_y, COLOR_WHITE, 0);
        text_y += pitch + STATION_ROW_GAP;
    }

    for (int i = 0; i < count; i++) {
        const HangarRow* row = hangar_get_row(i);

        SDL_Color color = COLOR_WHITE;
        if (row->kind == HANGAR_ROW_HEADER)      color = COLOR_ACCENT;
        else if (row->kind == HANGAR_ROW_INFO)   color = COLOR_WHITE;
        else if (row->kind == HANGAR_ROW_LAUNCH) color = COLOR_CREDITS;
        else if (row->kind == HANGAR_ROW_HULL)
            color = row->affordable ? COLOR_WHITE : COLOR_UNAFFORDABLE;
        else if (row->kind == HANGAR_ROW_CLAIM)  color = COLOR_CREDITS;
        else if (row->kind == HANGAR_ROW_REPAIR)
            color = row->selectable ? COLOR_CREDITS
                  : (row->affordable ? COLOR_DIM : COLOR_UNAFFORDABLE);
        else if (row->owned)                     color = COLOR_DIM;
        else if (row->kind == HANGAR_ROW_STORE && !row->affordable)
                                                 color = COLOR_UNAFFORDABLE;

        if (row->kind == HANGAR_ROW_HEADER) {
            draw_text(renderer, font, lines[i], text_x, text_y, color, 0);
        } else {
            if (i == selected) {
                highlight_row(renderer, font, bg_rect, text_y);
                draw_text(renderer, font, ">", text_x, text_y, COLOR_ACCENT, 0);
            }
            draw_icon_text(renderer, font, row->icon, lines[i], text_x + lead, text_y, color, 0);
        }
        text_y += pitch;
    }

}

void draw_hangar_screen(SDL_Renderer* renderer, TTF_Font* font,
                        const char* title, int selected) {
    draw_hangar_panel(renderer, font, title, NULL, selected);
}

void draw_fleet_screen(SDL_Renderer* renderer, TTF_Font* font, int selected) {
    // One tab per hull you own, so the fleet reads at a glance rather than as
    // an "N of M" counter. Duplicated classes are numbered apart.
    int fleet = ship_fleet_count();
    if (fleet <= 0) {
        draw_hangar_panel(renderer, font, "HANGAR", NULL, selected);
        return;
    }

    char labels[FLEET_MAX][48];
    for (int i = 0; i < fleet && i < FLEET_MAX; i++) {
        const char* name = ship_fleet_name(i);

        int ordinal = 1, duplicated = 0;
        for (int j = 0; j < fleet; j++) {
            if (j == i || strcmp(ship_fleet_name(j), name)) continue;
            duplicated = 1;
            if (j < i) ordinal++;
        }

        if (duplicated) snprintf(labels[i], sizeof(labels[i]), "%s %d", name, ordinal);
        else            snprintf(labels[i], sizeof(labels[i]), "%s", name);
    }

    // A big fleet is a lot of names. Close the gaps between them rather than
    // letting the strip push the panel off the side of the screen.
    char tabs[512];
    int room = STATION_PANEL_MIN_W - STATION_PAD * 2;

    for (int gap = 3; gap >= 1; gap--) {
        snprintf(tabs, sizeof(tabs), "  ");
        for (int i = 0; i < fleet && i < FLEET_MAX; i++) {
            int active = (i == ship_fleet_active());
            char entry[64];
            snprintf(entry, sizeof(entry), "%s%s%s%*s",
                     active ? "[" : " ", labels[i], active ? "]" : " ", gap, "");
            strncat(tabs, entry, sizeof(tabs) - strlen(tabs) - 1);
        }
        if (text_width(font, tabs) <= room) break;
    }

    draw_hangar_panel(renderer, font, "HANGAR", tabs, selected);
}

void draw_list_screen(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                      const char* const intro[], int intro_count,
                      const char* const lines[], int count, int selected,
                      const char* footer) {
    draw_list_screen_icons(renderer, font, title, intro, intro_count, lines, NULL,
                           count, selected, footer);
}

void draw_list_screen_icons(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                            const char* const intro[], int intro_count,
                            const char* const lines[], const Icon icons[], int count,
                            int selected, const char* footer) {
    /* A longer list shows a window of it that follows the cursor, marked in
       the margin where there is more above (^) or below (v). */
    const char* marks[UI_LIST_MAX];
    int first = 0;
    if (count > UI_LIST_MAX) {
        first = (selected >= 0 ? selected : 0) - UI_LIST_MAX / 2;
        if (first > count - UI_LIST_MAX) first = count - UI_LIST_MAX;
        if (first < 0) first = 0;
    }
    int total = count;
    if (count > UI_LIST_MAX) count = UI_LIST_MAX;
    for (int i = 0; i < count; i++) {
        int at = first + i;
        marks[i] = (selected >= 0 && at == selected) ? ">"
                 : (i == 0 && first > 0) ? "^"
                 : (i == count - 1 && first + count < total) ? "v" : "";
    }

    int lead = text_width(font, "> ") + (icons ? icon_column(font) : 0);
    int max_width = text_width(font, title);
    for (int i = 0; i < intro_count; i++) {
        int w = text_width(font, intro[i]);
        if (w > max_width) max_width = w;
    }
    for (int i = 0; i < count; i++) {
        int w = lead + text_width(font, lines[first + i]);
        if (w > max_width) max_width = w;
    }
    if (footer) {
        int w = text_width(font, footer);
        if (w > max_width) max_width = w;
    }

    int body = count + (intro_count ? intro_count + 1 : 0) + (footer ? 2 : 0);
    SDL_Rect bg_rect = station_frame(renderer, font, STATION_PANEL_X, STATION_PANEL_Y,
                                     max_width, body + 2, STATION_PANEL_MIN_W);
    int pitch = station_pitch(font);
    int text_x = bg_rect.x + STATION_PAD;
    int text_y = bg_rect.y + STATION_PAD;

    draw_text(renderer, font, title, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch;

    for (int i = 0; i < intro_count; i++) {
        draw_text(renderer, font, intro[i], text_x, text_y, COLOR_WHITE, 0);
        text_y += pitch;
    }
    if (intro_count) text_y += pitch;

    int mark_w = text_width(font, "> ");
    for (int i = 0; i < count; i++) {
        int at = first + i;
        int chosen = at == selected;
        if (chosen) highlight_row(renderer, font, bg_rect, text_y);
        if (marks[i][0])
            draw_text(renderer, font, marks[i], text_x, text_y, chosen ? COLOR_ACCENT : COLOR_DIM, 0);
        SDL_Color color = chosen ? COLOR_WHITE : COLOR_DIM;
        if (icons) draw_icon_text(renderer, font, icons[at], lines[at], text_x + mark_w, text_y, color, 0);
        else       draw_text(renderer, font, lines[at], text_x + mark_w, text_y, color, 0);
        text_y += pitch;
    }

    if (footer) {
        text_y += pitch;
        draw_text(renderer, font, footer, text_x, text_y, COLOR_DIM, 0);
    }
}

void draw_pause_menu(SDL_Renderer* renderer, TTF_Font* font,
                     const char* const options[], const Icon icons[], int count, int selected) {
    int line_height = TTF_FontHeight(font);
    int pitch = line_height + STATION_ROW_GAP + 4;
    const char* header = "PAUSED";
    if (count > 8) count = 8;

    int lead = icons ? icon_column(font) : 0;
    int max_width = text_width(font, header);
    for (int i = 0; i < count; i++) {
        int w = lead + text_width(font, options[i]);
        if (w > max_width) max_width = w;
    }

    SDL_Rect bg_rect = { 0, 0, max_width + STATION_PAD * 4,
                         pitch * (count + 1) + STATION_PAD * 3 };
    // Centre it on the play area rather than anchoring to a corner.
    int screen_w = 0, screen_h = 0;
    SDL_GetRendererOutputSize(renderer, &screen_w, &screen_h);
    bg_rect.x = (screen_w - bg_rect.w) / 2;
    bg_rect.y = (screen_h - bg_rect.h) / 2;

    // Dim the frozen scene behind the menu.
    SDL_Rect veil = { 0, 0, screen_w, screen_h };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
    SDL_RenderFillRect(renderer, &veil);

    skin_panel(renderer, bg_rect, SKIN_CARD, 255);

    int text_x = bg_rect.x + STATION_PAD * 2;
    int text_y = bg_rect.y + STATION_PAD + 4;

    draw_text(renderer, font, header, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch + STATION_PAD / 2;

    for (int i = 0; i < count; i++) {
        int chosen = i == selected;
        if (chosen) {
            SDL_Rect row = { bg_rect.x + STATION_PAD, text_y - (pitch - line_height) / 2,
                             bg_rect.w - STATION_PAD * 2, pitch };
            skin_row(renderer, row);
        }
        SDL_Color color = chosen ? COLOR_WHITE : COLOR_DIM;
        if (icons) draw_icon_text(renderer, font, icons[i], options[i], text_x, text_y, color, 0);
        else       draw_text(renderer, font, options[i], text_x, text_y, color, 0);
        text_y += pitch;
    }
}

/* The station names are set smaller than the rest of the HUD: they are
   labels on the map, not things to read closely. Opened on first use. */
static TTF_Font* marker_font(TTF_Font* fallback) {
    static TTF_Font* small = NULL;
    static int tried = 0;
    if (!tried) {
        tried = 1;
        small = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", 16);
    }
    return small ? small : fallback;
}

/* A place on the map: its name over it when it is in view (`lift` pixels
   above its centre), or an arrow at the edge of the view pointing to it, with
   its name and range. */
static void draw_map_marker(SDL_Renderer* renderer, TTF_Font* small, const PlayerShip* player,
                            float wx, float wy, const char* name, SDL_Color color, int lift,
                            float ship_x, float ship_y) {
    // Through the camera, so the mark follows the place when the view is pinned.
    float sx, sy;
    camera_world_to_screen(player->angle, wx, wy, &sx, &sy);
    float dx = wx - ship_x, dy = wy - ship_y;
    int distance = (int)sqrtf(dx * dx + dy * dy);
    const SDL_Color gold = color;

    const int edge = 60;
    if (sx > edge && sx < VIEW_WIDTH - edge && sy > edge && sy < VIEW_HEIGHT - edge) {
        int w = text_width(small, name);
        draw_text(renderer, small, name, (int)sx - w / 2, (int)sy - lift, gold, 0);
        return;
    }

    float cx = VIEW_WIDTH / 2.0f, cy = VIEW_HEIGHT / 2.0f;
    float angle = atan2f(sy - cy, sx - cx);

    float ax = cx + cosf(angle) * (VIEW_WIDTH / 2.0f - edge);
    float ay = cy + sinf(angle) * (VIEW_HEIGHT / 2.0f - edge);

    // Clamp onto the border box so the arrow always sits just inside the view.
    if (ax < edge) ax = edge;
    if (ax > VIEW_WIDTH - edge) ax = VIEW_WIDTH - edge;
    if (ay < edge) ay = edge;
    if (ay > VIEW_HEIGHT - edge) ay = VIEW_HEIGHT - edge;

    float size = 16.0f;
    SDL_FPoint tip   = { ax + cosf(angle) * size,          ay + sinf(angle) * size };
    SDL_FPoint left  = { ax + cosf(angle + 2.5f) * size,   ay + sinf(angle + 2.5f) * size };
    SDL_FPoint right = { ax + cosf(angle - 2.5f) * size,   ay + sinf(angle - 2.5f) * size };

    SDL_SetRenderDrawColor(renderer, gold.r, gold.g, gold.b, 255);
    SDL_RenderDrawLineF(renderer, tip.x, tip.y, left.x, left.y);
    SDL_RenderDrawLineF(renderer, left.x, left.y, right.x, right.y);
    SDL_RenderDrawLineF(renderer, right.x, right.y, tip.x, tip.y);

    // Name and range just below the arrow (above it along the bottom edge),
    // kept inside the view.
    char label[64];
    snprintf(label, sizeof(label), "%s %dm", name, distance);
    int w = text_width(small, label);
    int lx = (int)ax - w / 2;
    int ly = ay > cy ? (int)ay - 44 : (int)ay + 22;
    if (lx < 8) lx = 8;
    if (lx > VIEW_WIDTH - 8 - w) lx = VIEW_WIDTH - 8 - w;
    if (ly < 8) ly = 8;
    if (ly > VIEW_HEIGHT - 28) ly = VIEW_HEIGHT - 28;
    draw_text(renderer, small, label, lx, ly, COLOR_DIM, 0);
}

void draw_station_marker(SDL_Renderer* renderer, TTF_Font* font, const PlayerShip* player) {
    float ship_x = player->x + player->width / 2.0f;
    float ship_y = player->y + player->height / 2.0f;

    if (station_nearest(ship_x, ship_y) < 0) {
        // There is no way back and no way on. That was the point.
        SDL_Color red = { 220, 90, 90, 255 };
        const char* line1 = "EVERY PORT IS GONE";
        const char* line2 = "nowhere left to dock, refit, or sell";

        int w1 = text_width(font, line1);
        int w2 = text_width(font, line2);
        draw_text(renderer, font, line1, (VIEW_WIDTH - w1) / 2, 120, red, 0);
        draw_text(renderer, font, line2, (VIEW_WIDTH - w2) / 2, 152, COLOR_DIM, 0);
        return;
    }

    // Every port still standing keeps its own marker, the same wherever you are.
    TTF_Font* small = marker_font(font);
    const SDL_Color gold = { 235, 190, 80, 255 };
    for (int s = 0; s < station_count(); s++)
        if (station_is_alive(s))
            draw_map_marker(renderer, small, player, station_x(s), station_y(s), station_name(s),
                            gold, (int)STATION_RADIUS + 28, ship_x, ship_y);

    // And every named pirate you are hunting, in red, wherever they are now.
    const SDL_Color red = { 235, 70, 60, 255 };
    for (int k = 0; k < mission_active_count(); k++) {
        const Mission* m = mission_active_get(k);
        if (!m || m->type != MISSION_BOUNTY || m->complete) continue;
        char label[48];
        if (m->holed_up) snprintf(label, sizeof(label), "%s's hideout", m->name);
        else             snprintf(label, sizeof(label), "%s", m->name);
        draw_map_marker(renderer, small, player, m->x, m->y, label, red,
                        m->holed_up ? (int)CAVE_RADIUS + 28 : 70, ship_x, ship_y);
    }

    // A hollow asteroid you have not been into yet.
    float cave_x, cave_y;
    int landable;
    if (cave_site(&cave_x, &cave_y, &landable) && landable)
        draw_map_marker(renderer, small, player, cave_x, cave_y,
                        world.cave.cursed ? "Alien asteroid" : "Hollow asteroid",
                        world.cave.cursed ? (SDL_Color){ 200, 120, 255, 255 } : (SDL_Color){ 120, 230, 255, 255 },
                        (int)CAVE_RADIUS + 28, ship_x, ship_y);

    int dock = station_dock_target(player);
    int landing = dock < 0 ? cave_landing_here(ship_x, ship_y) : 0;
    if (landing) {
        char prompt[64];
        snprintf(prompt, sizeof(prompt), "%s  %s", input_controller_connected() ? "A" : "E",
                 landing == CAVE_LANDING_HIDEOUT ? "LAND AT THE HIDEOUT" : "LAND ON THE ASTEROID");
        int w = text_width(font, prompt);
        draw_text(renderer, font, prompt, (VIEW_WIDTH - w) / 2, VIEW_HEIGHT / 2 + 70, COLOR_ACCENT, 0);
    }
    if (dock >= 0) {
        char prompt[96];
        snprintf(prompt, sizeof(prompt), "%s  DOCK AT %s",
                 input_controller_connected() ? "A" : "E", station_name(dock));

        int w = text_width(font, prompt);
        draw_text(renderer, font, prompt,
                  (VIEW_WIDTH - w) / 2, VIEW_HEIGHT / 2 + 70, COLOR_ACCENT, 0);
    }
}

/* A compact reference box for the left column: title, then rows. */
static int station_box(SDL_Renderer* renderer, TTF_Font* font, int x, int y, int w,
                       const char* title, char rows[][64], SDL_Color colors[],
                       const Icon icons[], int count) {
    int pitch = station_pitch(font);

    // Size to the widest line it actually holds, with the column width as a
    // floor. Passing zero here is what let rows run past the border.
    int content = text_width(font, title);
    for (int i = 0; i < count; i++) {
        int rw = text_width(font, rows[i]) + icon_column(font);
        if (rw > content) content = rw;
    }

    SDL_Rect rect = station_frame(renderer, font, x, y, content, count + 1, w);

    int text_x = rect.x + STATION_PAD;
    int text_y = rect.y + STATION_PAD;

    draw_text(renderer, font, title, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch;

    for (int i = 0; i < count; i++) {
        draw_icon_text(renderer, font, icons[i], rows[i], text_x, text_y, colors[i], 0);
        text_y += pitch;
    }
    return rect.y + rect.h;
}

int draw_station_contracts(SDL_Renderer* renderer, TTF_Font* font, int x, int y, int w) {
    char rows[MAX_ACTIVE_MISSIONS + 1][64];
    SDL_Color colors[MAX_ACTIVE_MISSIONS + 1];
    Icon icons[MAX_ACTIVE_MISSIONS + 1] = { ICON_NONE };
    int count = mission_active_count();

    if (count == 0) {
        snprintf(rows[0], sizeof(rows[0]), "none accepted");
        colors[0] = COLOR_DIM;
        return station_box(renderer, font, x, y, w, "CONTRACTS", rows, colors, icons, 1);
    }

    for (int i = 0; i < count; i++) {
        const Mission* m = mission_active_get(i);
        char desc[48];
        mission_describe(m, desc, sizeof(desc));
        icons[i] = icon_for_mission(m->type);

        if (m->type == MISSION_MINE) {
            // The hold is the number that matters between here and the counter.
            snprintf(rows[i], sizeof(rows[i]), "%-22s %d/%d", desc, m->progress, m->target);
            colors[i] = ore_color(m->ore);
        } else {
            snprintf(rows[i], sizeof(rows[i]), "%-22s %d/%d", desc, m->progress, m->target);
            colors[i] = COLOR_WHITE;
        }
    }
    return station_box(renderer, font, x, y, w, "CONTRACTS", rows, colors, icons, count);
}

int draw_station_hold(SDL_Renderer* renderer, TTF_Font* font, int x, int y, int w) {
    char rows[ORE_COUNT + 1][64];
    SDL_Color colors[ORE_COUNT + 1];
    Icon icons[ORE_COUNT + 1];
    int count = 0;

    for (int i = 0; i < ORE_COUNT; i++) {
        int units = cargo_get((OreType)i);
        if (units <= 0) continue;

        snprintf(rows[count], sizeof(rows[count]), CARGO_ROW_FORMAT,
                 ore_name((OreType)i), units, units * ore_value((OreType)i));
        colors[count] = ore_color((OreType)i);
        icons[count] = ICON_RESOURCES;
        count++;
    }

    // The title is a total row, so it uses the row layout. Giving it a format of
    // its own is what knocked the columns out of line.
    char title[64];
    snprintf(title, sizeof(title), CARGO_ROW_FORMAT, "HOLD", cargo_units(), cargo_value());

    if (count == 0) {
        snprintf(rows[0], sizeof(rows[0]), "empty");
        colors[0] = COLOR_DIM;
        icons[0] = ICON_NONE;
        count = 1;
    }
    return station_box(renderer, font, x, y, w, title, rows, colors, icons, count);
}

void draw_install_prompt(SDL_Renderer* renderer, TTF_Font* font,
                         const char* part, int yes_selected) {
    int pitch = station_pitch(font);

    char question[96];
    snprintf(question, sizeof(question), "Install %s to your ship?", part);

    const char* options[2] = { "Yes", "No" };
    int content = text_width(font, question);
    for (int i = 0; i < 2; i++) {
        int w = text_width(font, options[i]) + STATION_PAD * 2;
        if (w > content) content = w;
    }

    // Centred over the panel it interrupts, so it reads as a modal.
    int width = content + STATION_PAD * 4;
    int height = pitch * 4 + STATION_PAD * 2;
    SDL_Rect rect = { STATION_PANEL_X + 120, STATION_PANEL_Y + 160, width, height };

    skin_panel(renderer, rect, SKIN_CARD, 255);

    int text_x = rect.x + STATION_PAD * 2;
    int text_y = rect.y + STATION_PAD;

    draw_text(renderer, font, question, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch + STATION_ROW_GAP;

    for (int i = 0; i < 2; i++) {
        int chosen = (i == 0) == (yes_selected != 0);
        if (chosen) highlight_row(renderer, font, rect, text_y);
        char line[32];
        snprintf(line, sizeof(line), "%s %s", chosen ? ">" : " ", options[i]);
        draw_text(renderer, font, line, text_x, text_y, chosen ? COLOR_WHITE : COLOR_DIM, 0);
        text_y += pitch;
    }
}
