#include "session.h"
#include "abilities_menu.h"
#include "quick.h"
#include "technique.h"
#include "psionics.h"
#include "skills.h"
#include "skin.h"
#include "tap.h"
#include "ui.h"
#include "camera.h"
#include "retro.h"
#include "world.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static TTF_Font* font_sized(int size) {
    static TTF_Font* fonts[4];
    static int tried[4];
    int k = size <= 16 ? 0 : size <= 18 ? 1 : size <= 22 ? 2 : 3;
    if (!tried[k]) { tried[k] = 1; fonts[k] = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", size); }
    return fonts[k];
}

static const SDL_Color TEAL  = { 220, 232, 255, 255 };
static const SDL_Color WHITE = { 235, 240, 245, 255 };
static const SDL_Color DIM   = { 120, 135, 145, 255 };
static const SDL_Color GOLD  = { 240, 200, 80, 255 };

/* ---- the rows: special attacks, then psionics, those you know ---- */

typedef struct { int kind; int index; } Row;   // kind: QUICK_SPECIAL or QUICK_SPELL
static Row rows[TECH_COUNT + ABILITY_COUNT];
static int row_count = 0, techs_shown = 0;
static int cursor = 0;
static char message[160];
static int has_message = 0;

static void build(void) {
    row_count = 0;
    for (int t = 0; t < TECH_COUNT; t++) if (technique_known((Technique)t)) rows[row_count++] = (Row){ QUICK_SPECIAL, t };
    techs_shown = row_count;
    for (int a = 0; a < ABILITY_COUNT; a++) if (ability_known((Ability)a)) rows[row_count++] = (Row){ QUICK_SPELL, a };
    if (cursor >= row_count) cursor = row_count ? row_count - 1 : 0;
}

static void say(const char* text) { snprintf(message, sizeof(message), "%s", text); has_message = 1; }

const char* abilities_menu_message(void) {
    if (!has_message) return NULL;
    has_message = 0;
    return message;
}

static const char* row_name(const Row* w) {
    return w->kind == QUICK_SPECIAL ? technique_def((Technique)w->index)->name : ability_def((Ability)w->index)->name;
}

static int row_ready(const Row* w) {
    return w->kind == QUICK_SPECIAL ? technique_ready() == (Technique)w->index : ability_ready() == (Ability)w->index;
}

void abilities_menu_open(void) { cursor = 0; build(); }

int abilities_menu_update(const InputState* input, int* changed) {
    *changed = 0;
    build();
    if (input->menu_cancel) return 0;
    if (!row_count) return !input->menu_confirm;
    if (input->menu_jump > 0 && input->menu_jump <= row_count) cursor = input->menu_jump - 1;
    if (input->menu_up)   cursor = (cursor - 1 + row_count) % row_count;
    if (input->menu_down) cursor = (cursor + 1) % row_count;
    // Left and right hop between the two lists.
    if ((input->menu_left || input->menu_right) && techs_shown && techs_shown < row_count)
        cursor = cursor < techs_shown ? techs_shown : 0;
    const Row* w = &rows[cursor];
    char line[160];
    if (input->quick) {
        int s = input->quick - 1, i;
        // The slot it is in already: taken out again.
        if (quick_get(s, &i) == w->kind && i == w->index) {
            quick_clear(s);
            snprintf(line, sizeof(line), "%s taken out of quick slot %d.", row_name(w), (s + 1) % 10);
        } else {
            quick_set(s, w->kind, w->index);
            snprintf(line, sizeof(line), "%s in quick slot %d.", row_name(w), (s + 1) % 10);
        }
        say(line);
        *changed = 1;
    }
    if (input->menu_confirm) {
        if (w->kind == QUICK_SPECIAL) technique_make_ready((Technique)w->index);
        else                          ability_make_ready((Ability)w->index);
        snprintf(line, sizeof(line), "%s is ready.", row_name(w));
        say(line);
        *changed = 1;
    }
    return 1;
}

/* ---- drawing ---- */

#define LIST_X   60
#define LIST_Y   130
#define ROW_H    44
#define COL_W    460
#define BAR_CELL 76

static SDL_Rect row_rect(int i) {
    // Specials in the left column, psionics in the right; each under its heading.
    int right = i >= techs_shown;
    int k = right ? i - techs_shown : i;
    int w = ui_narrow() ? (VIEW_WIDTH - 2 * LIST_X) : COL_W;
    int x = ui_narrow() ? LIST_X : LIST_X + right * (COL_W + 40);
    int y = ui_narrow() ? LIST_Y + 40 + (i + right) * ROW_H + right * 40 : LIST_Y + 40 + k * ROW_H;
    return (SDL_Rect){ x, y, w, ROW_H - 4 };
}

static void draw_bar(SDL_Renderer* r, int y) {
    TTF_Font* small = font_sized(16);
    int x0 = (VIEW_WIDTH - QUICK_SLOTS * (BAR_CELL + 8)) / 2;
    for (int s = 0; s < QUICK_SLOTS; s++) {
        SDL_Rect box = { x0 + s * (BAR_CELL + 8), y, BAR_CELL, BAR_CELL };
        skin_panel(r, box, SKIN_CARD, 200);
        int i;
        int kind = quick_get(s, &i);
        if (kind) skin_icon(r, quick_icon(s), box.x + 14, box.y + 10, BAR_CELL - 28, WHITE);
        if (cursor < row_count && kind == rows[cursor].kind && i == rows[cursor].index) skin_chosen_edge(r, box);
        char n[4];
        snprintf(n, sizeof(n), "%d", (s + 1) % 10);
        draw_text(r, small, n, box.x + 5, box.y + 3, GOLD, 0);
    }
}

void abilities_menu_draw(SDL_Renderer* r, TTF_Font* font) {
    build();
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 4, 10, 14, 235);
    SDL_RenderFillRect(r, NULL);
    retro_veil(r);
    draw_text(r, font, "ABILITIES", 40, 40, TEAL, 0);
    TTF_Font* mid = font_sized(20), *small = font_sized(16);
    if (!row_count) {
        draw_text(r, mid, "Nothing learned yet. Mercenaries teach special attacks; the Order teaches psionics.",
                  LIST_X, LIST_Y, DIM, 0);
        return;
    }
    // Headings.
    SDL_Rect first_tech = row_rect(0), first_spell = row_rect(techs_shown);
    if (techs_shown) draw_text(r, mid, "SPECIAL ATTACKS  (fatigue)", first_tech.x, first_tech.y - 36, GOLD, 0);
    if (techs_shown < row_count) draw_text(r, mid, "PSIONICS  (psi)", first_spell.x, first_spell.y - 36, GOLD, 0);

    tap_group(cursor, TAP_FREE, 1, 0);
    for (int i = 0; i < row_count; i++) {
        const Row* w = &rows[i];
        SDL_Rect box = row_rect(i);
        if (box.y + box.h > VIEW_HEIGHT - BAR_CELL - 180) continue;   // past the room there is
        skin_panel(r, box, SKIN_CARD, 150);
        Icon icon = w->kind == QUICK_SPECIAL ? icon_for_technique(w->index) : icon_for_ability(w->index);
        skin_icon(r, icon, box.x + 6, box.y + 4, box.h - 8, WHITE);
        draw_text(r, mid, row_name(w), box.x + box.h + 8, box.y + 9, row_ready(w) ? GOLD : WHITE, 0);
        char right[24];
        int cost = w->kind == QUICK_SPECIAL ? technique_def((Technique)w->index)->cost : ability_cost((Ability)w->index);
        int s = quick_slot_of(w->kind, w->index);
        if (s >= 0) snprintf(right, sizeof(right), "[%d]  %d", (s + 1) % 10, cost);
        else        snprintf(right, sizeof(right), "%d", cost);
        draw_text(r, small, right, box.x + box.w - 12 - ui_text_width(small, right), box.y + 12, DIM, 0);
        if (i == cursor) skin_chosen_edge(r, box);
        tap_item(box, i + 1);
    }

    // The one the cursor is on, said in full.
    const Row* w = &rows[cursor];
    int y = VIEW_HEIGHT - BAR_CELL - 170;
    char line[160];
    if (w->kind == QUICK_SPECIAL) {
        const TechniqueDef* d = technique_def((Technique)w->index);
        snprintf(line, sizeof(line), "%s: %s", d->name, d->blurb);
        draw_text(r, mid, line, LIST_X, y, WHITE, 0);
        draw_text(r, small, d->with, LIST_X, y + 30, GOLD, 0);
    } else {
        const AbilityDef* d = ability_def((Ability)w->index);
        snprintf(line, sizeof(line), "%s: %s", d->name, d->blurb);
        draw_text(r, mid, line, LIST_X, y, WHITE, 0);
        Ability a = (Ability)w->index;
        char needs[64];
        ability_needs(a, needs, sizeof(needs));
        if (ability_skilled(a)) snprintf(line, sizeof(line), "%s, %d psi", needs, ability_cost(a));
        else snprintf(line, sizeof(line), "%s: your %s is %d, not enough to cast it yet", needs, skill_name(d->skill), skill_level(d->skill));
        draw_text(r, small, line, LIST_X, y + 30, ability_skilled(a) ? GOLD : (SDL_Color){ 230, 110, 100, 255 }, 0);
    }
    draw_text(r, small, "Enter: make it the one ready     1-0, or hold LB and tilt the right stick: put it in a quick slot (again: take it out)",
              LIST_X, y + 56, DIM, 0);
    draw_bar(r, VIEW_HEIGHT - BAR_CELL - 50);
}

void abilities_draw_dial(SDL_Renderer* r, int pick) { abilities_draw_dial_at(r, pick, VIEW_WIDTH / 2, VIEW_HEIGHT / 2); }

void abilities_draw_dial_at(SDL_Renderer* r, int pick, int cx, int cy) {
    TTF_Font* small = font_sized(16);
    int radius = VIEW_HEIGHT / 4, cell = 64;
    // All of it on screen, wherever it is centred.
    int reach = radius + cell / 2 + 4;
    if (cx < reach) cx = reach;
    if (cx > VIEW_WIDTH - reach) cx = VIEW_WIDTH - reach;
    if (cy < reach) cy = reach;
    if (cy > VIEW_HEIGHT - reach) cy = VIEW_HEIGHT - reach;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    for (int s = 0; s < QUICK_SLOTS; s++) {
        // Slot 1 straight up, round clockwise, as the stick picks them (input.c).
        float a = (float)s / QUICK_SLOTS * 6.2831853f;
        int x = cx + (int)(sinf(a) * radius) - cell / 2, y = cy - (int)(cosf(a) * radius) - cell / 2;
        SDL_Rect box = { x, y, cell, cell };
        skin_panel(r, box, SKIN_CARD, s == pick ? 235 : 170);
        int i;
        if (quick_get(s, &i)) skin_icon(r, quick_icon(s), x + 10, y + 10, cell - 20, s == pick ? WHITE : DIM);
        if (s == pick) skin_chosen_edge(r, box);
        char n[4];
        snprintf(n, sizeof(n), "%d", (s + 1) % 10);
        draw_text(r, small, n, x + 4, y + 2, GOLD, 0);
    }
    const char* name = pick >= 0 ? quick_name(pick) : "";   // -1: the stick at the middle, none
    TTF_Font* mid = font_sized(20);
    if (name[0]) draw_text(r, mid, name, cx - ui_text_width(mid, name) / 2, cy - 10, WHITE, 0);
}

/* Split screen: each player's own cursor. */
SESSION_STATE(abilities_menu, SESSION_VAR(cursor))
