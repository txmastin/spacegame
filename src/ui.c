#include "session.h"
#include "tap.h"
#include "cave.h"
#include "lock.h"
#include "world.h"
#include "ui.h"
#include "rest.h"
#include "retro.h"
#include "docking.h"

#include <stdint.h>
#include <string.h>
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
#define CARGO_RAW_FORMAT "%-8s %4du    raw"   // unrefined: worth nothing until it is

// Row pitch and framing shared by every station panel, so they all sit on the
// same grid however different their contents are.
static int station_pitch(TTF_Font* font) {
    return TTF_FontHeight(font) + STATION_ROW_GAP;
}

int ui_narrow(void)      { return VIEW_WIDTH < UI_NARROW_BELOW; }
int ui_panel_x(void)     { return ui_narrow() ? STATION_PAD : STATION_PANEL_X; }
int ui_panel_min_w(void) { return ui_narrow() ? VIEW_WIDTH - STATION_PAD * 2 : STATION_PANEL_MIN_W; }

static int panel_bottom = 0;
int ui_panel_bottom(void) { return panel_bottom; }

static SDL_Rect station_frame(SDL_Renderer* renderer, TTF_Font* font,
                              int x, int y, int content_width, int rows,
                              int min_width) {
    int width = content_width + STATION_PAD * 2;
    if (width < min_width) width = min_width;
    // A narrow view: never past its right edge.
    if (ui_narrow() && x + width > VIEW_WIDTH - STATION_PAD) width = VIEW_WIDTH - STATION_PAD - x;

    SDL_Rect rect = { x, y, width,
                      rows * station_pitch(font) + STATION_PAD * 2 };

    skin_panel(renderer, rect, SKIN_CARD, 255);
    panel_bottom = rect.y + rect.h;
    return rect;
}

/* A panel at the top of the screen with more rows than fit under it shows a
   window of them that follows the cursor. `extra` is the rows the panel
   spends on its title and the like. Returns how many show; *first, the top. */
static int list_window(TTF_Font* font, int count, int selected, int extra, int* first) {
    int fit = (VIEW_HEIGHT - 40 - STATION_PANEL_Y - STATION_PAD * 2) / station_pitch(font) - extra;
    if (fit < 4) fit = 4;
    *first = 0;
    if (count <= fit) return count;
    int f = (selected >= 0 ? selected : 0) - fit / 2;
    if (f > count - fit) f = count - fit;
    if (f < 0) f = 0;
    *first = f;
    return fit;
}

#define UI_PADDING 8
#define UI_SPACING 4

static const SDL_Color COLOR_WHITE   = { 255, 255, 255, 255 };
static const SDL_Color COLOR_DIM     = { 130, 130, 130, 255 };
static const SDL_Color COLOR_ACCENT  = { 220, 232, 255, 255 };   // SKIN_ACCENT
static const SDL_Color COLOR_CREDITS = { 255, 220, 120, 255 };
static const SDL_Color COLOR_UNAFFORDABLE = { 170, 80, 80, 255 };
static const SDL_Color COLOR_MISSION     = { 255, 205, 100, 255 };   // a line about a mission, chosen
static const SDL_Color COLOR_MISSION_DIM = { 185, 145, 70, 255 };    // and not
static const unsigned char* list_mission = NULL;   // the dialogue box's mission lines, while it draws
static const char* const*   list_tails = NULL;      // a right-hand column, for the next list
static const SDL_Color*     list_tail_colors = NULL;

void ui_list_tails(const char* const tails[], const SDL_Color colors[]) {
    list_tails = tails;
    list_tail_colors = colors;
}

/* Text, kept: turning a line into a texture is the dearest thing drawn
   (the font rasterised, the pixels sent to the card), and nearly every line
   on screen is the same as last frame's. So each is made once and reused,
   the least lately drawn making way when the cache is full. */
#define TEXT_CACHE     512
#define TEXT_CACHE_LEN 200

typedef struct {
    SDL_Renderer* renderer;
    TTF_Font*     font;
    Uint32        rgb;
    Uint32        hash;
    char          text[TEXT_CACHE_LEN];
    SDL_Texture*  texture;
    int           w, h;
    Uint32        used;
} CachedText;

static CachedText text_cache[TEXT_CACHE];
static Uint32 text_clock = 0;

static Uint32 text_hash(const char* s, Uint32 rgb, const void* font) {
    Uint32 h = 2166136261u ^ rgb ^ (Uint32)(uintptr_t)font;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

static CachedText* text_texture(SDL_Renderer* renderer, TTF_Font* font, const char* text, SDL_Color color) {
    if (strlen(text) >= TEXT_CACHE_LEN) return NULL;
    Uint32 rgb = ((Uint32)color.r << 16) | ((Uint32)color.g << 8) | color.b;
    Uint32 h = text_hash(text, rgb, font);
    CachedText* oldest = &text_cache[0];
    text_clock++;
    for (int i = 0; i < TEXT_CACHE; i++) {
        CachedText* c = &text_cache[i];
        if (c->texture && c->hash == h && c->font == font && c->rgb == rgb && c->renderer == renderer &&
            strcmp(c->text, text) == 0) {
            c->used = text_clock;
            return c;
        }
        if (!c->texture) { if (oldest->texture) oldest = c; }
        else if (oldest->texture && c->used < oldest->used) oldest = c;
    }
    SDL_Surface* surface = TTF_RenderText_Solid(font, text, color);
    if (!surface) return NULL;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    if (!texture) { SDL_FreeSurface(surface); return NULL; }
    if (oldest->texture) SDL_DestroyTexture(oldest->texture);
    oldest->renderer = renderer;
    oldest->font = font;
    oldest->rgb = rgb;
    oldest->hash = h;
    snprintf(oldest->text, sizeof(oldest->text), "%s", text);
    oldest->texture = texture;
    oldest->w = surface->w;
    oldest->h = surface->h;
    oldest->used = text_clock;
    SDL_FreeSurface(surface);
    return oldest;
}

int draw_text(SDL_Renderer* renderer, TTF_Font* font, const char* text,
              int x, int y, SDL_Color color, int strike) {
    if (!text || !text[0]) return TTF_FontHeight(font);
    if (retro_hold_text(renderer, font, text, x, y, color, strike)) {   // drawn sharp over the filter
        int w = 0, h = 0;
        TTF_SizeText(font, text, &w, &h);
        return h;
    }
    CachedText* c = text_texture(renderer, font, text, color);
    SDL_Texture* texture = NULL;
    SDL_Surface* surface = NULL;
    int w, h;
    if (c) {
        texture = c->texture;
        w = c->w;
        h = c->h;
    } else {
        // Too long to keep: made, drawn and dropped, the old way.
        surface = TTF_RenderText_Solid(font, text, color);
        if (!surface) return 0;
        texture = SDL_CreateTextureFromSurface(renderer, surface);
        w = surface->w;
        h = surface->h;
    }
    if (texture) {
        SDL_SetTextureAlphaMod(texture, color.a);   // so text fades with its box
        SDL_Rect dst = { x, y, w, h };
        SDL_RenderCopy(renderer, texture, NULL, &dst);
    }

    if (strike) {
        int mid = y + h / 2;
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
        SDL_RenderDrawLine(renderer, x, mid, x + w, mid);
    }
    if (!c) {
        SDL_FreeSurface(surface);
        if (texture) SDL_DestroyTexture(texture);
    }
    return h;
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
static SDL_Rect row_rect(TTF_Font* font, SDL_Rect panel, int text_y) {
    int h = TTF_FontHeight(font) + STATION_ROW_GAP;
    SDL_Rect row = { panel.x + STATION_PAD / 2, text_y - STATION_ROW_GAP / 2,
                     panel.w - STATION_PAD, h };
    return row;
}

static void highlight_row(SDL_Renderer* r, TTF_Font* font, SDL_Rect panel, int text_y) {
    skin_row(r, row_rect(font, panel, text_y));
}

// A row that can be clicked or tapped (see tap.h).
static void tap_row(TTF_Font* font, SDL_Rect panel, int text_y, int index) {
    tap_item(row_rect(font, panel, text_y), index);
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
    {   // the launchers' stores beside the rounds, once you carry any
        int n = snprintf(lines[2], sizeof(lines[2]), "AMMO    %d", ship_ammo());
        static const char* const TAG[ORDNANCE_COUNT] = { "RKT", "TRP", "BMB" };
        for (int k = 0; k < ORDNANCE_COUNT && n < (int)sizeof(lines[2]); k++)
            if (ship_ordnance(k) > 0)
                n += snprintf(lines[2] + n, sizeof(lines[2]) - (size_t)n, "  %s %d", TAG[k], ship_ordnance(k));
    }
    icons[2] = ICON_AMMO;
    sprintf(lines[3], "THREAT  %d   %s", difficulty_level(),
            ui_distance(difficulty_player_distance()));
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
        else if (i == 5) color = rest_clock_red() ? (SDL_Color){ 235, 70, 60, 255 } : COLOR_DIM;   // about to drop (rest.h)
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

    char lines[ORE_COUNT * 2][64];
    OreType shown[ORE_COUNT * 2];
    int count = 0;
    for (int i = 0; i < ORE_COUNT; i++) {
        int units = cargo_get((OreType)i), raw = cargo_raw((OreType)i);
        // Only list what is actually aboard: refined, then raw.
        if (units > 0) {
            snprintf(lines[count], sizeof(lines[count]), CARGO_ROW_FORMAT,
                     ore_name((OreType)i), units, units * ore_value((OreType)i));
            shown[count++] = (OreType)i;
        }
        if (raw > 0) {
            snprintf(lines[count], sizeof(lines[count]), CARGO_RAW_FORMAT, ore_name((OreType)i), raw);
            shown[count++] = (OreType)i;
        }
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

/* A narrow view's columns for a three-part row (label, value, status): as wide
   as what is in them, the labels cut short only if the rest won't fit.
   `room` is the text's width in pixels. The whole width keeps its fixed ones. */
static void narrow_columns(TTF_Font* font, int room, const char* const labels[], const char* const values[],
                           const char* const statuses[], int count, int* label_w, int* value_w) {
    int lw = 0, vw = 0, sw = 0;
    for (int i = 0; i < count; i++) {
        if (!labels[i]) continue;   // a header: not in the columns
        int l = (int)strlen(labels[i]), v = (int)strlen(values[i]), st = (int)strlen(statuses[i]);
        if (l > lw) lw = l;
        if (v > vw) vw = v;
        if (st > sw) sw = st;
    }
    int fits = room / text_width(font, "M");
    if (lw + vw + sw + 2 > fits) lw = fits - vw - sw - 2;
    if (lw < 12) lw = 12;
    *label_w = lw;
    *value_w = vw;
}

void draw_mission_board(SDL_Renderer* renderer, TTF_Font* font,
                        const char* title, const char* blurb, int selected) {
    int count = contracts_row_count();

    char header[96];
    snprintf(header, sizeof(header), "%s", title);

    // The columns: fixed on the whole width; in a narrow view, to fit it.
    int label_w = 40, value_w = 14;
    if (ui_narrow()) {
        const char* labels[CONTRACT_MAX_ROWS], *values[CONTRACT_MAX_ROWS], *statuses[CONTRACT_MAX_ROWS];
        for (int i = 0; i < count; i++) {
            const ContractRow* row = contracts_get_row(i);
            int header = row->kind == CONTRACT_ROW_HEADER;
            labels[i] = header ? NULL : row->label;
            values[i] = row->value;
            statuses[i] = row->status;
        }
        int room = ui_panel_min_w() - STATION_PAD * 2 - text_width(font, "> ") - icon_column(font);
        narrow_columns(font, room, labels, values, statuses, count, &label_w, &value_w);
    }

    char lines[CONTRACT_MAX_ROWS][192];
    for (int i = 0; i < count; i++) {
        const ContractRow* row = contracts_get_row(i);

        if (row->kind == CONTRACT_ROW_HEADER)
            snprintf(lines[i], sizeof(lines[i]), "  %s", row->label);
        else
            snprintf(lines[i], sizeof(lines[i]), "%-*.*s %-*s %s",
                     label_w, ui_narrow() ? label_w : 999, row->label, value_w, row->value, row->status);
    }

    int lead = text_width(font, "> ");   // the cursor's column
    int max_width = text_width(font, header);
    int tw = text_width(font, blurb);
    if (tw > max_width) max_width = tw;
    for (int i = 0; i < count; i++) {
        int w = text_width(font, lines[i]) + lead + icon_column(font);
        if (w > max_width) max_width = w;
    }

    int first, shown = list_window(font, count, selected, 3, &first);
    SDL_Rect bg_rect = station_frame(renderer, font, ui_panel_x(), STATION_PANEL_Y,
                                     max_width, shown + 3, ui_panel_min_w());
    int pitch = station_pitch(font);
    int text_x = bg_rect.x + STATION_PAD;
    int text_y = bg_rect.y + STATION_PAD;

    draw_text(renderer, font, header, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch;
    draw_text(renderer, font, blurb, text_x, text_y, COLOR_DIM, 0);
    text_y += pitch + STATION_ROW_GAP;

    tap_group(selected, TAP_LIST, 1, 0);
    for (int i = first; i < first + shown; i++) {
        const ContractRow* row = contracts_get_row(i);
        // More above or below, marked in the cursor's margin.
        if (i != selected && ((i == first && first > 0) || (i == first + shown - 1 && i < count - 1)))
            draw_text(renderer, font, i == first ? "^" : "v", text_x, text_y, COLOR_DIM, 0);

        SDL_Color color = COLOR_WHITE;
        if (row->kind == CONTRACT_ROW_HEADER)   color = COLOR_ACCENT;
        else if (row->kind == CONTRACT_ROW_BOUNTY)
            color = row->affordable ? COLOR_CREDITS : COLOR_UNAFFORDABLE;
        else if (row->kind == CONTRACT_ROW_SELL || row->kind == CONTRACT_ROW_TURN_IN)
            color = COLOR_CREDITS;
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
            if (row->selectable) tap_row(font, bg_rect, text_y, i);   // the cursor can't land on the rest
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

    // The columns: fixed on the whole width; in a narrow view, to fit it.
    int label_w = 22, value_w = 16;
    if (ui_narrow()) {
        const char* labels[HANGAR_MAX_ROWS], *values[HANGAR_MAX_ROWS], *statuses[HANGAR_MAX_ROWS];
        for (int i = 0; i < count; i++) {
            const HangarRow* row = hangar_get_row(i);
            labels[i] = row->kind == HANGAR_ROW_HEADER ? NULL : row->label;
            values[i] = row->value;
            statuses[i] = row->status;
        }
        int room = ui_panel_min_w() - STATION_PAD * 2 - text_width(font, "> ") - icon_column(font);
        narrow_columns(font, room, labels, values, statuses, count, &label_w, &value_w);
    }

    char lines[HANGAR_MAX_ROWS][128];
    for (int i = 0; i < count; i++) {
        const HangarRow* row = hangar_get_row(i);

        if (row->kind == HANGAR_ROW_HEADER) {
            snprintf(lines[i], sizeof(lines[i]), "  %s", row->label);
        } else {
            snprintf(lines[i], sizeof(lines[i]), "%-*.*s %-*s %s",
                     label_w, ui_narrow() ? label_w : 999, row->label, value_w, row->value, row->status);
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

    int first, shown = list_window(font, count, selected, tabs ? 3 : 2, &first);
    SDL_Rect bg_rect = station_frame(renderer, font, ui_panel_x(), STATION_PANEL_Y,
                                     max_width, shown + (tabs ? 3 : 2),
                                     ui_panel_min_w());
    int pitch = station_pitch(font);
    int text_x = bg_rect.x + STATION_PAD;
    int text_y = bg_rect.y + STATION_PAD;

    draw_text(renderer, font, header, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch;

    if (tabs) {
        draw_text(renderer, font, tabs, text_x, text_y, COLOR_WHITE, 0);
        text_y += pitch + STATION_ROW_GAP;
    }

    tap_group(selected, TAP_LIST, 1, 0);
    for (int i = first; i < first + shown; i++) {
        const HangarRow* row = hangar_get_row(i);
        if (i != selected && ((i == first && first > 0) || (i == first + shown - 1 && i < count - 1)))
            draw_text(renderer, font, i == first ? "^" : "v", text_x, text_y, COLOR_DIM, 0);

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
            if (row->selectable) tap_row(font, bg_rect, text_y, i);   // the cursor can't land on the rest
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
    int room = ui_panel_min_w() - STATION_PAD * 2;

    for (int gap = 3; gap >= 1; gap--) {
        snprintf(tabs, sizeof(tabs), "  ");
        for (int i = 0; i < fleet && i < FLEET_MAX; i++) {
            int active = (i == ship_fleet_active());
            char entry[420];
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

// Set while a dialogue box draws: the panel goes at the foot of the screen.
static int list_at_bottom = 0;
static int dialog_top = SCREEN_HEIGHT;   // where the last one's top edge fell

int ui_dialog_top(void) { return dialog_top; }

void draw_dialog_screen(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                        const char* const intro[], int intro_count,
                        const char* const lines[], const unsigned char mission[],
                        int count, int selected) {
    list_at_bottom = 1;
    list_mission = mission;
    draw_list_screen_icons(renderer, font, title, intro, intro_count, lines, NULL, count, selected, NULL);
    list_mission = NULL;
    list_at_bottom = 0;
}

/* `text` broken at its spaces into lines no wider than `room` pixels, at most
   `max` of them, into `out`. Returns how many. A word too long for a line
   gets one to itself. */
static int wrap_to(TTF_Font* font, const char* text, int room, char out[][160], int max) {
    int n = 0;
    const char* p = text;
    while (*p && n < max) {
        char line[160] = "";
        int len = 0;
        const char* next = p;
        for (;;) {
            const char* end = next;
            while (*end && *end != ' ') end++;
            char trial[160];
            int add = (int)(end - next);
            if (len + (len ? 1 : 0) + add >= (int)sizeof(trial)) break;
            snprintf(trial, sizeof(trial), "%s%s%.*s", line, len ? " " : "", add, next);
            if (len && text_width(font, trial) > room) break;
            snprintf(line, sizeof(line), "%s", trial);
            len = (int)strlen(line);
            next = end;
            while (*next == ' ') next++;
            if (!*next) break;
        }
        if (next == p) {   // nothing fitted at all: take what there is
            snprintf(line, sizeof(line), "%.159s", p);
            next = p + strlen(line);
        }
        snprintf(out[n++], 160, "%s", line);
        p = next;
    }
    return n;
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

    /* A narrow view: an intro line too long for it is wrapped at its spaces,
       and a footer too, so nothing runs off the panel's side. */
    char narrow_text[UI_LIST_MAX + 3][160];
    const char* narrow_intro[UI_LIST_MAX];
    int footer_lines = 1;
    if (ui_narrow()) {
        int room = ui_panel_min_w() - STATION_PAD * 2, n = 0;
        for (int i = 0; i < intro_count; i++) n += wrap_to(font, intro[i], room, narrow_text + n, UI_LIST_MAX - n);
        for (int i = 0; i < n; i++) narrow_intro[i] = narrow_text[i];
        intro = narrow_intro;
        intro_count = n;
        if (footer && text_width(font, footer) > room) {
            footer_lines = wrap_to(font, footer, room, narrow_text + UI_LIST_MAX, 3);
            footer = narrow_text[UI_LIST_MAX];
        }
    }

    int lead = text_width(font, "> ") + (icons ? icon_column(font) : 0);
    int max_width = text_width(font, title);
    for (int i = 0; i < intro_count; i++) {
        int w = text_width(font, intro[i]);
        if (w > max_width) max_width = w;
    }
    int tail_w = 0;
    for (int i = 0; i < count && list_tails; i++) {
        int w = list_tails[first + i][0] ? text_width(font, list_tails[first + i]) : 0;
        if (w > tail_w) tail_w = w;
    }
    if (tail_w) tail_w += text_width(font, "   ");
    for (int i = 0; i < count; i++) {
        int w = lead + text_width(font, lines[first + i]) + tail_w;
        if (w > max_width) max_width = w;
    }
    for (int i = 0; footer && i < footer_lines; i++) {
        int w = text_width(font, i ? narrow_text[UI_LIST_MAX + i] : footer);
        if (w > max_width) max_width = w;
    }

    int body = count + (intro_count ? intro_count + 1 : 0) + (footer ? 1 + footer_lines : 0);
    int px = ui_panel_x(), py = STATION_PANEL_Y;
    if (list_at_bottom) {
        // Centred, its foot a little above the screen's.
        int w = max_width + STATION_PAD * 2;
        if (w < ui_panel_min_w()) w = ui_panel_min_w();
        if (w > VIEW_WIDTH - STATION_PAD * 2) w = VIEW_WIDTH - STATION_PAD * 2;
        px = (VIEW_WIDTH - w) / 2;
        py = VIEW_HEIGHT - 36 - ((body + 2) * station_pitch(font) + STATION_PAD * 2);
        dialog_top = py;
    }
    SDL_Rect bg_rect = station_frame(renderer, font, px, py, max_width, body + 2, ui_panel_min_w());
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
    if (selected >= 0) tap_group(selected, TAP_LIST, 1, 0);
    for (int i = 0; i < count; i++) {
        int at = first + i;
        int chosen = at == selected;
        if (selected >= 0) tap_row(font, bg_rect, text_y, at);
        if (chosen) highlight_row(renderer, font, bg_rect, text_y);
        if (marks[i][0])
            draw_text(renderer, font, marks[i], text_x, text_y, chosen ? COLOR_ACCENT : COLOR_DIM, 0);
        SDL_Color color = chosen ? COLOR_WHITE : COLOR_DIM;
        if (list_mission && list_mission[at]) color = chosen ? COLOR_MISSION : COLOR_MISSION_DIM;
        if (icons) draw_icon_text(renderer, font, icons[at], lines[at], text_x + mark_w, text_y, color, 0);
        else       draw_text(renderer, font, lines[at], text_x + mark_w, text_y, color, 0);
        if (list_tails && list_tails[at][0]) {
            int tw = text_width(font, list_tails[at]);
            draw_text(renderer, font, list_tails[at], bg_rect.x + bg_rect.w - STATION_PAD - tw, text_y,
                      list_tail_colors ? list_tail_colors[at] : color, 0);
        }
        text_y += pitch;
    }
    list_tails = NULL;
    list_tail_colors = NULL;

    if (footer) {
        text_y += pitch;
        for (int i = 0; i < footer_lines; i++, text_y += pitch)
            draw_text(renderer, font, i ? narrow_text[UI_LIST_MAX + i] : footer, text_x, text_y, COLOR_DIM, 0);
    }
}

void draw_pause_menu(SDL_Renderer* renderer, TTF_Font* font,
                     const char* const options[], const Icon icons[], int count, int selected) {
    int line_height = TTF_FontHeight(font);
    int pitch = line_height + STATION_ROW_GAP + 4;
    const char* header = "PAUSED";
    if (count > 10) count = 10;

    int lead = icons ? icon_column(font) : 0;
    int max_width = text_width(font, header);
    for (int i = 0; i < count; i++) {
        int w = lead + text_width(font, options[i]);
        if (w > max_width) max_width = w;
    }

    SDL_Rect bg_rect = { 0, 0, max_width + STATION_PAD * 4,
                         pitch * (count + 1) + STATION_PAD * 3 };
    // Centre it on the play area rather than anchoring to a corner.
    int screen_w = VIEW_WIDTH, screen_h = VIEW_HEIGHT;   // the view's, not the window's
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

    tap_group(selected, TAP_LIST, 1, 0);
    for (int i = 0; i < count; i++) {
        int chosen = i == selected;
        SDL_Rect row = { bg_rect.x + STATION_PAD, text_y - (pitch - line_height) / 2,
                         bg_rect.w - STATION_PAD * 2, pitch };
        tap_item(row, i);
        if (chosen) skin_row(renderer, row);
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
    camera_world_to_screen(wx, wy, 0.0f, &sx, &sy);   // places sit at height 0
    float dx = wx - ship_x, dy = wy - ship_y, dz = 0.0f - player->z;
    int distance = (int)sqrtf(dx * dx + dy * dy + dz * dz);
    const SDL_Color gold = color;

    const int edge = 60;
    if (sx > edge && sx < VIEW_WIDTH - edge && sy > edge && sy < VIEW_HEIGHT - edge) {
        /* `lift` is how far above the place, in the world, the name sits:
           through the camera, so it hugs a far port as close as a near one. */
        CameraProjection here;
        if (camera_project(wx, wy, 0.0f, &here)) {
            float above = lift * here.scale;
            if (above < 14.0f) above = 14.0f;
            if (above > 420.0f) above = 420.0f;
            lift = (int)above + 2 * TTF_FontHeight(small) + 2;   // the name, and its range under
        }
        int w = text_width(small, name);
        draw_text(renderer, small, name, (int)sx - w / 2, (int)sy - lift, gold, 0);
        // How far, on the line under the name.
        char range[24];
        snprintf(range, sizeof(range), "%s", ui_distance((float)distance));
        int rw = text_width(small, range);
        SDL_Color dim = { gold.r, gold.g, gold.b, (Uint8)(gold.a * 3 / 4) };
        draw_text(renderer, small, range, (int)sx - rw / 2, (int)sy - lift + TTF_FontHeight(small), dim, 0);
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
    snprintf(label, sizeof(label), "%s %s", name, ui_distance((float)distance));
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

    int landing = cave_landing_here(ship_x, ship_y);
    int y = VIEW_WIDTH >= 1600 ? 130 : 230;   // up on the canopy, clear of whatever you are flying at (and, split, of the comms panel)
    if (landing) {
        const char* prompt = landing == CAVE_LANDING_HIDEOUT ? "LAND AT THE HIDEOUT" : "LAND ON THE ASTEROID";
        draw_text(renderer, font, prompt, (VIEW_WIDTH - text_width(font, prompt)) / 2, y, COLOR_ACCENT, 0);
        y += TTF_FontHeight(font) + 4;
    }
    // Docking (docking.c): what the port says, and while flying its lane,
    // your speed against its limit.
    SDL_Color c;
    const char* said = docking_message(&c);
    (void)c;   // what the port says is on the comms panel (comms.h); here only whether it is saying something
    if (!docking_active() && !landing && !said) {
        int port = docking_can_request(player);
        if (port >= 0) {
            char line[64];
            snprintf(line, sizeof(line), "REQUEST DOCKING AT %s", station_name(port));
            draw_text(renderer, font, line, (VIEW_WIDTH - text_width(font, line)) / 2, y, COLOR_ACCENT, 0);
        }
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
    char rows[ORE_COUNT * 2 + 1][64];
    SDL_Color colors[ORE_COUNT * 2 + 1];
    Icon icons[ORE_COUNT * 2 + 1];
    int count = 0;

    for (int i = 0; i < ORE_COUNT; i++) {
        int units = cargo_get((OreType)i), raw = cargo_raw((OreType)i);
        SDL_Color c = ore_color((OreType)i);
        if (units > 0) {
            snprintf(rows[count], sizeof(rows[count]), CARGO_ROW_FORMAT,
                     ore_name((OreType)i), units, units * ore_value((OreType)i));
            colors[count] = c;
            icons[count] = ICON_RESOURCES;
            count++;
        }
        if (raw > 0) {
            // Raw ore reads duller, with a pick: it is still rock.
            snprintf(rows[count], sizeof(rows[count]), CARGO_RAW_FORMAT, ore_name((OreType)i), raw);
            colors[count] = (SDL_Color){ (Uint8)(c.r * 0.6f), (Uint8)(c.g * 0.6f), (Uint8)(c.b * 0.6f), 255 };
            icons[count] = ICON_PICKAXE;
            count++;
        }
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
    SDL_Rect rect = { ui_panel_x() + (ui_narrow() ? 0 : 120), STATION_PANEL_Y + 160, width, height };

    skin_panel(renderer, rect, SKIN_CARD, 255);

    int text_x = rect.x + STATION_PAD * 2;
    int text_y = rect.y + STATION_PAD;

    draw_text(renderer, font, question, text_x, text_y, COLOR_ACCENT, 0);
    text_y += pitch + STATION_ROW_GAP;

    tap_group(yes_selected ? 0 : 1, TAP_LIST, 1, 0);
    for (int i = 0; i < 2; i++) {
        int chosen = (i == 0) == (yes_selected != 0);
        tap_row(font, rect, text_y, i);
        if (chosen) highlight_row(renderer, font, rect, text_y);
        char line[32];
        snprintf(line, sizeof(line), "%s %s", chosen ? ">" : " ", options[i]);
        draw_text(renderer, font, line, text_x, text_y, chosen ? COLOR_WHITE : COLOR_DIM, 0);
        text_y += pitch;
    }
}

/* ---- two columns: the journal ---- */

#define COLUMNS_X       80
#define COLUMNS_Y       70
#define COLUMNS_W     1760
#define COLUMNS_H      940
#define COLUMNS_SPLIT   0.47f   // the left column's share of the width

int ui_text_width(TTF_Font* font, const char* text) { return text_width(font, text); }

int ui_columns_visible(TTF_Font* font) {
    // Title, column heads and footer take four rows.
    return (COLUMNS_H - STATION_PAD * 2) / station_pitch(font) - 4;
}

static void draw_rows(SDL_Renderer* r, TTF_Font* font, int x, int y, int w,
                      const UiRow* rows, int count, int first, int visible);

static void draw_column(SDL_Renderer* r, TTF_Font* font, int x, int y, int w, const char* title,
                        const UiRow* rows, int count, int first, int focused) {
    int pitch = station_pitch(font), visible = ui_columns_visible(font);
    SDL_Color head = focused ? COLOR_ACCENT : COLOR_DIM;
    draw_text(r, font, title, x, y, head, 0);
    SDL_SetRenderDrawColor(r, head.r, head.g, head.b, 120);
    SDL_RenderDrawLine(r, x, y + pitch - STATION_ROW_GAP / 2, x + w, y + pitch - STATION_ROW_GAP / 2);
    y += pitch;
    if (first > count - visible) first = count - visible;
    if (first < 0) first = 0;
    draw_rows(r, font, x, y, w, rows, count, first, visible);
}

static void draw_rows(SDL_Renderer* r, TTF_Font* font, int x, int y, int w,
                      const UiRow* rows, int count, int first, int visible) {
    int pitch = station_pitch(font);
    int box = icon_size(font) - 8;
    for (int i = 0; i < visible && first + i < count; i++) {
        const UiRow* row = &rows[first + i];
        int rx = x + row->indent * icon_column(font), ry = y + i * pitch;
        SDL_Color color = row->style == UI_ROW_HEAD ? COLOR_WHITE
                        : row->style == UI_ROW_DIM || row->style == UI_ROW_DONE ? COLOR_DIM
                        : row->style == UI_ROW_FAILED ? COLOR_UNAFFORDABLE
                        : (SDL_Color){ 210, 210, 210, 255 };
        int strike = row->style == UI_ROW_DONE || row->style == UI_ROW_FAILED;
        if (row->more) {
            draw_text(r, font, row->text, rx, ry, color, strike);
        } else if (row->style == UI_ROW_TODO) {
            // An empty box to tick.
            SDL_Rect b = { rx + 4, ry + 4, box, box };
            SDL_SetRenderDrawColor(r, 200, 200, 200, 255);
            SDL_RenderDrawRect(r, &b);
            draw_text(r, font, row->text, rx + icon_column(font), ry, color, 0);
        } else if (row->style == UI_ROW_DONE && row->icon == ICON_NONE) {
            skin_icon(r, ICON_CHECK, rx, ry, icon_size(font), COLOR_ACCENT);
            draw_text(r, font, row->text, rx + icon_column(font), ry, color, strike);
        } else if (row->icon != ICON_NONE) {
            SDL_Color ic = row->style == UI_ROW_DONE ? COLOR_ACCENT : color;
            skin_icon(r, row->icon, rx, ry, icon_size(font), ic);
            draw_text(r, font, row->text, rx + icon_column(font), ry, color, strike);
        } else {
            draw_text(r, font, row->text, rx, ry, color, strike);
        }
    }
    // More above or below.
    if (first > 0) draw_text(r, font, "^", x + w - text_width(font, "^"), y, COLOR_ACCENT, 0);
    if (first + visible < count)
        draw_text(r, font, "v", x + w - text_width(font, "v"), y + (visible - 1) * pitch, COLOR_ACCENT, 0);
}

void draw_columns_screen(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                         const char* left_title, const UiRow* left, int left_count, int left_first,
                         const char* right_title, const UiRow* right, int right_count, int right_first,
                         int focus, const char* footer) {
    SDL_Rect panel = { COLUMNS_X, COLUMNS_Y, COLUMNS_W, COLUMNS_H };
    skin_panel(renderer, panel, SKIN_CARD, 255);
    int pitch = station_pitch(font);
    int x = panel.x + STATION_PAD * 2, y = panel.y + STATION_PAD;
    int inner = panel.w - STATION_PAD * 4;
    int lw = (int)(inner * COLUMNS_SPLIT), gap = 60, rw = inner - lw - gap;
    draw_text(renderer, font, title, x, y, COLOR_ACCENT, 0);
    y += pitch * 2;
    draw_column(renderer, font, x, y, lw, left_title, left, left_count, left_first, focus == 0);
    draw_column(renderer, font, x + lw + gap, y, rw, right_title, right, right_count, right_first, focus == 1);
    if (footer) draw_text(renderer, font, footer, x, panel.y + panel.h - STATION_PAD - pitch, COLOR_DIM, 0);
}

int ui_columns_width(int column) {
    int inner = COLUMNS_W - STATION_PAD * 4;
    int lw = (int)(inner * COLUMNS_SPLIT);
    return column == 0 ? lw : inner - lw - 60;
}

/* ---- one page of several, tabs along the top: the journal ---- */

int ui_page_width(void) { return COLUMNS_W - STATION_PAD * 4; }

int ui_page_visible(TTF_Font* font) {
    // Title and tabs, the gap under them, and the footer.
    return (COLUMNS_H - STATION_PAD * 2) / station_pitch(font) - 4;
}

void draw_tabbed_screen(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                        const char* const tabs[], int tab_count, int tab,
                        const UiRow* rows, int count, int first, const char* footer) {
    SDL_Rect panel = { COLUMNS_X, COLUMNS_Y, COLUMNS_W, COLUMNS_H };
    skin_panel(renderer, panel, SKIN_CARD, 255);
    int pitch = station_pitch(font);
    int x = panel.x + STATION_PAD * 2, y = panel.y + STATION_PAD;
    int w = ui_page_width();

    // The title, then the tabs: the open one lit and underlined.
    draw_text(renderer, font, title, x, y, COLOR_ACCENT, 0);
    int tx = x + text_width(font, title) + 80;
    tap_group(tab, TAP_ROW, tab_count, 1);   // a press on a tab only switches to it
    for (int i = 0; i < tab_count; i++) {
        int tw = text_width(font, tabs[i]);
        SDL_Rect hit = { tx - 12, y - 6, tw + 24, pitch };
        tap_item(hit, i);
        draw_text(renderer, font, tabs[i], tx, y, i == tab ? COLOR_WHITE : COLOR_DIM, 0);
        if (i == tab) {
            SDL_SetRenderDrawColor(renderer, COLOR_ACCENT.r, COLOR_ACCENT.g, COLOR_ACCENT.b, 255);
            SDL_Rect bar = { tx, y + TTF_FontHeight(font) + 2, tw, 3 };
            SDL_RenderFillRect(renderer, &bar);
        }
        tx += tw + 60;
    }
    SDL_SetRenderDrawColor(renderer, COLOR_DIM.r, COLOR_DIM.g, COLOR_DIM.b, 120);
    SDL_RenderDrawLine(renderer, x, y + pitch + 6, x + w, y + pitch + 6);
    y += pitch * 2;

    int visible = ui_page_visible(font);
    if (first > count - visible) first = count - visible;
    if (first < 0) first = 0;
    draw_rows(renderer, font, x, y, w, rows, count, first, visible);
    if (footer) draw_text(renderer, font, footer, x, panel.y + panel.h - STATION_PAD - pitch, COLOR_DIM, 0);
}

/* ---- an open book: the journal ---- */

// A narrow view (split screen) opens the book to one page, the view's width.
#define BOOK_W        (ui_narrow() ? VIEW_WIDTH - STATION_PAD * 2 : 1560)
#define BOOK_H         (ui_narrow() ? 780 : 860)   // narrow: its footer clear of the hint
#define BOOK_X        ((VIEW_WIDTH - BOOK_W) / 2)
#define BOOK_Y         (ui_narrow() ? 180 : 140)   // narrow: under the top bar's two lines
#define BOOK_COVER      18     // the cover showing round the pages
#define BOOK_MARGIN     56     // text in from a page's edges
#define BOOK_TOP        50
#define BOOK_RADIUS     22

static const SDL_Color BOOK_COVER_COLOR = { 30, 58, 62, 255 };
static const SDL_Color BOOK_PAPER       = { 228, 219, 194, 255 };
static const SDL_Color BOOK_PAPER_EDGE  = { 196, 184, 154, 255 };
static const SDL_Color INK              = { 52, 44, 34, 255 };
static const SDL_Color INK_DIM          = { 128, 114, 92, 255 };
static const SDL_Color INK_HEAD         = { 24, 20, 16, 255 };
static const SDL_Color INK_TICK         = { 34, 120, 108, 255 };
static const SDL_Color INK_RED          = { 156, 52, 40, 255 };

// A filled box with rounded corners.
static void fill_round_rect(SDL_Renderer* r, SDL_Rect box, int radius, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    for (int y = 0; y < box.h; y++) {
        int inset = 0;
        int dy = y < radius ? radius - y : (y >= box.h - radius ? y - (box.h - radius - 1) : 0);
        if (dy > 0) {
            int dx = 0;
            while (dx < radius && (radius - dx) * (radius - dx) + dy * dy > radius * radius) dx++;
            inset = dx;
        }
        SDL_RenderDrawLine(r, box.x + inset, box.y + y, box.x + box.w - 1 - inset, box.y + y);
    }
}

// A page's width for text, and its lines.
int ui_book_pages(void) { return ui_narrow() ? 1 : 2; }
int ui_book_page_width(void) {
    if (ui_book_pages() == 1) return BOOK_W - BOOK_COVER * 2 - BOOK_MARGIN * 2;
    return BOOK_W / 2 - BOOK_COVER - BOOK_MARGIN * 2;
}
int ui_book_page_lines(TTF_Font* font) {
    return (BOOK_H - BOOK_COVER * 2 - BOOK_TOP * 2 - station_pitch(font)) / station_pitch(font);
}

static void draw_page_rows(SDL_Renderer* r, TTF_Font* font, int x, int y, const UiRow* rows, int from, int n) {
    int pitch = station_pitch(font), box = icon_size(font) - 8;
    for (int i = 0; i < n; i++) {
        const UiRow* row = &rows[from + i];
        int rx = x + row->indent * icon_column(font), ry = y + i * pitch;
        SDL_Color ink = row->style == UI_ROW_HEAD ? INK_HEAD
                      : row->style == UI_ROW_DIM || row->style == UI_ROW_DONE ? INK_DIM
                      : row->style == UI_ROW_FAILED ? INK_RED : INK;
        int strike = row->style == UI_ROW_DONE || row->style == UI_ROW_FAILED;
        if (row->more) {
            draw_text(r, font, row->text, rx, ry, ink, strike);
        } else if (row->style == UI_ROW_TODO) {
            SDL_Rect b = { rx + 4, ry + 4, box, box };
            SDL_SetRenderDrawColor(r, INK.r, INK.g, INK.b, 255);
            SDL_RenderDrawRect(r, &b);
            draw_text(r, font, row->text, rx + icon_column(font), ry, ink, 0);
        } else if (row->style == UI_ROW_DONE || row->icon != ICON_NONE) {
            Icon icon = row->icon == ICON_NONE ? ICON_CHECK : row->icon;
            SDL_Color ic = row->style == UI_ROW_DONE ? INK_TICK : ink;
            skin_icon(r, icon, rx, ry, icon_size(font), ic);
            draw_text(r, font, row->text, rx + icon_column(font), ry, ink, strike);
        } else {
            draw_text(r, font, row->text, rx, ry, ink, strike);
        }
    }
}

/* Bookmarks up from a top edge at y, centred on the screen so they stay
   put whichever page is under them: the open one taller, and lit. A click
   on one goes to it. */
static void draw_bookmarks(SDL_Renderer* renderer, TTF_Font* font, const char* const tabs[], int tab_count,
                           int tab, int y) {
    tap_group(tab, TAP_ROW, tab_count, 1);
    int total = 0;
    for (int i = 0; i < tab_count; i++) total += text_width(font, tabs[i]) + 48 + (i ? 16 : 0);
    int tx = (VIEW_WIDTH - total) / 2;
    for (int i = 0; i < tab_count; i++) {
        int tw = text_width(font, tabs[i]) + 48;
        int up = i == tab ? 64 : 50;
        SDL_Rect mark = { tx, y - up, tw, up + BOOK_RADIUS };
        fill_round_rect(renderer, mark, 12, i == tab ? COLOR_ACCENT : (SDL_Color){ 70, 110, 112, 255 });
        draw_text(renderer, font, tabs[i], tx + 24, y - up + 12,
                  i == tab ? (SDL_Color){ 16, 36, 38, 255 } : (SDL_Color){ 20, 40, 42, 255 }, 0);
        tap_item(mark, i);
        tx += tw + 16;
    }
}

void draw_book_screen(SDL_Renderer* renderer, TTF_Font* font,
                      const char* const tabs[], int tab_count, int tab,
                      const UiRow* rows, int count, int spread, const char* footer) {
    int pitch = station_pitch(font);
    SDL_Rect cover = { BOOK_X, BOOK_Y, BOOK_W, BOOK_H };

    draw_bookmarks(renderer, font, tabs, tab_count, tab, cover.y);

    // The cover, then the two pages on it (or the one).
    fill_round_rect(renderer, cover, BOOK_RADIUS + 6, BOOK_COVER_COLOR);
    int pages = ui_book_pages();
    int half = BOOK_W / 2;
    for (int side = 0; side < pages; side++) {
        SDL_Rect page = { cover.x + BOOK_COVER + side * (half - BOOK_COVER), cover.y + BOOK_COVER,
                          half - BOOK_COVER, BOOK_H - BOOK_COVER * 2 };
        if (pages == 1) page.w = BOOK_W - BOOK_COVER * 2;
        SDL_Rect under = page;
        under.y += 5;   // the pages under this one, at the bottom edge
        fill_round_rect(renderer, under, BOOK_RADIUS, BOOK_PAPER_EDGE);
        fill_round_rect(renderer, page, BOOK_RADIUS, BOOK_PAPER);
    }
    // Shade toward the crease, then the crease itself, dotted.
    int mid = cover.x + half;
    for (int k = 1; k <= 24 && pages == 2; k++) {
        Uint8 a = (Uint8)(60 - k * 2.5f);
        SDL_SetRenderDrawColor(renderer, 120, 100, 70, a);
        SDL_RenderDrawLine(renderer, mid - k, cover.y + BOOK_COVER, mid - k, cover.y + BOOK_H - BOOK_COVER - 1);
        SDL_RenderDrawLine(renderer, mid + k, cover.y + BOOK_COVER, mid + k, cover.y + BOOK_H - BOOK_COVER - 1);
    }
    SDL_SetRenderDrawColor(renderer, 110, 92, 66, 255);
    for (int y = cover.y + BOOK_COVER + 10; pages == 2 && y < cover.y + BOOK_H - BOOK_COVER - 10; y += 12) {
        SDL_Rect dot = { mid - 1, y, 3, 5 };
        SDL_RenderFillRect(renderer, &dot);
    }

    // The words, running from the left page on to the right.
    int lines = ui_book_page_lines(font);
    for (int side = 0; side < pages; side++) {
        int from = (spread * pages + side) * lines;
        int n = count - from;
        if (n > lines) n = lines;
        int px = cover.x + BOOK_COVER + side * (half - BOOK_COVER) + BOOK_MARGIN;
        int py = cover.y + BOOK_COVER + BOOK_TOP;
        if (n > 0) draw_page_rows(renderer, font, px, py, rows, from, n);
        // The page's number, at its foot.
        char num[16];
        snprintf(num, sizeof(num), "%d", spread * pages + side + 1);
        int nw = text_width(font, num);
        int nx = side == 0 ? px : px + ui_book_page_width() - nw;
        draw_text(renderer, font, num, nx, cover.y + BOOK_H - BOOK_COVER - BOOK_TOP / 2 - pitch + 6, INK_DIM, 0);
    }

    if (footer) {
        int fw = text_width(font, footer);
        draw_text(renderer, font, footer, (VIEW_WIDTH - fw) / 2, cover.y + BOOK_H + 24, COLOR_DIM, 0);
    }
}

/* ---- a notepad: the journal's to-do list ---- */

#define PAD_W        820
#define PAD_H        (ui_narrow() ? 780 : 860)
#define PAD_X        ((VIEW_WIDTH - PAD_W) / 2)
#define PAD_Y        (ui_narrow() ? 180 : 140)
#define PAD_BINDING   54     // the strip along the top it tears off from
#define PAD_MARGIN    96     // the red line, in from the left
#define PAD_HEAD      62     // under the binding: the heading's line

int ui_notepad_width(void) { return PAD_W - PAD_MARGIN - 40 - 30; }
int ui_notepad_lines(TTF_Font* font) {
    return (PAD_H - PAD_BINDING - PAD_HEAD - 70) / station_pitch(font);
}

void draw_notepad_screen(SDL_Renderer* renderer, TTF_Font* font, const char* heading,
                         const char* const tabs[], int tab_count, int tab,
                         const UiRow* rows, int count, int page, const char* footer) {
    int pitch = station_pitch(font);
    SDL_Rect pad = { PAD_X, PAD_Y, PAD_W, PAD_H };
    draw_bookmarks(renderer, font, tabs, tab_count, tab, pad.y);

    // Sheets under this one, a little askew at the foot; then the sheet.
    SDL_Rect under = { pad.x + 6, pad.y + 8, pad.w - 4, pad.h };
    fill_round_rect(renderer, under, 16, BOOK_PAPER_EDGE);
    fill_round_rect(renderer, pad, 16, BOOK_PAPER);

    // The binding, with its holes.
    SDL_Rect bind = { pad.x, pad.y, pad.w, PAD_BINDING };
    fill_round_rect(renderer, bind, 16, BOOK_COVER_COLOR);
    SDL_Rect seam = { pad.x, pad.y + PAD_BINDING - 16, pad.w, 16 };
    SDL_SetRenderDrawColor(renderer, BOOK_COVER_COLOR.r, BOOK_COVER_COLOR.g, BOOK_COVER_COLOR.b, 255);
    SDL_RenderFillRect(renderer, &seam);   // square where it meets the paper
    for (int hx = pad.x + 40; hx < pad.x + pad.w - 30; hx += 48) {
        SDL_Rect hole = { hx, pad.y + PAD_BINDING - 12, 14, 22 };
        fill_round_rect(renderer, hole, 6, (SDL_Color){ 18, 22, 26, 255 });
    }

    // Ruled lines under the writing, and the margin.
    int top = pad.y + PAD_BINDING + PAD_HEAD;
    int lines = ui_notepad_lines(font);
    SDL_SetRenderDrawColor(renderer, 150, 170, 190, 160);
    for (int i = 0; i <= lines; i++) {
        int ly = top + i * pitch - 6;
        SDL_RenderDrawLine(renderer, pad.x + 12, ly, pad.x + pad.w - 12, ly);
    }
    SDL_SetRenderDrawColor(renderer, 190, 80, 70, 200);
    SDL_RenderDrawLine(renderer, pad.x + PAD_MARGIN - 20, pad.y + PAD_BINDING, pad.x + PAD_MARGIN - 20, pad.y + pad.h - 14);
    SDL_RenderDrawLine(renderer, pad.x + PAD_MARGIN - 17, pad.y + PAD_BINDING, pad.x + PAD_MARGIN - 17, pad.y + pad.h - 14);

    // The heading, then this page's rows.
    draw_text(renderer, font, heading, pad.x + PAD_MARGIN, pad.y + PAD_BINDING + 18, INK_HEAD, 0);
    int from = page * lines, n = count - from;
    if (n > lines) n = lines;
    if (n > 0) draw_page_rows(renderer, font, pad.x + PAD_MARGIN, top, rows, from, n);
    int pages = (count + lines - 1) / lines;
    if (pages > 1) {
        char num[32];
        snprintf(num, sizeof(num), "%d / %d", page + 1, pages);
        draw_text(renderer, font, num, pad.x + pad.w - 40 - text_width(font, num), pad.y + PAD_BINDING + 18, INK_DIM, 0);
    }

    if (footer) {
        int fw = text_width(font, footer);
        draw_text(renderer, font, footer, (VIEW_WIDTH - fw) / 2, pad.y + PAD_H + 28, COLOR_DIM, 0);
    }
}

/* Split screen: one player's -- the flight HUD boxes they have open or shut,
   and where their last panels fell, read again the next frame (session.h). */
SESSION_STATE(ui,
    SESSION_VAR(panel_bottom)
    SESSION_VAR(contracts_expanded) SESSION_VAR(hold_expanded)
    SESSION_VAR(list_at_bottom) SESSION_VAR(dialog_top))

const char* ui_distance(float metres) {
    static char ring[8][16];
    static int at = 0;
    char* out = ring[at++ & 7];
    if (metres < 0.0f) metres = 0.0f;
    if (metres < 1000.0f)        snprintf(out, 16, "%dm", (int)metres);
    else if (metres < 100000.0f) snprintf(out, 16, "%.1fkm", metres / 1000.0f);
    else                         snprintf(out, 16, "%.0fkm", metres / 1000.0f);
    return out;
}
