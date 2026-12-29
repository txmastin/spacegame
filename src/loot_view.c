#include "session.h"
#include "loot.h"
#include "icons.h"
#include "ui.h"

#include <stdio.h>

/* The pile after a fight, as a screen (loot.c holds the pile). */

static int selected = 0;
static char message[320];
static int has_message = 0;

static void say(const char* text) {
    snprintf(message, sizeof(message), "%s", text);
    has_message = 1;
}

const char* loot_message(void) {
    if (!has_message) return NULL;
    has_message = 0;
    return message;
}

/* ---- the screen ---- */

// Row 0 takes everything; the rest are the pile, one row each.
static int rows(void) { return loot_count() ? loot_count() + 1 : 0; }

void loot_open(void) { selected = 0; }

static float pile_weight(void) {
    float kg = 0.0f;
    for (int i = 0; i < loot_count(); i++) kg += bag_item_weight(loot_item(i)) * loot_item(i)->count;
    return kg;
}


int loot_update(const InputState* input) {
    if (!loot_count() || input->menu_cancel) return 0;
    int n = rows();
    if (input->menu_jump) selected = input->menu_jump - 1;
    if (input->menu_up)   selected = (selected - 1 + n) % n;
    if (input->menu_down) selected = (selected + 1) % n;
    if (selected >= n) selected = n - 1;
    if (!input->menu_confirm) return 1;

    char name[64], line[320];
    if (selected == 0) {
        int took = 0, left = 0;
        while (loot_count() > left) { if (loot_take(left)) took++; else left++; }
        if (left) say("You take what you can; there's no more room in your pack for new kinds of thing.");
        else      { snprintf(line, sizeof(line), "You take everything (%d).", took); say(line); }
    } else {
        int i = selected - 1;
        gear_item_name(loot_item(i)->kind, loot_item(i)->type, (Grade)loot_item(i)->grade, name, sizeof(name));
        if (loot_take(i)) { snprintf(line, sizeof(line), "You take the %s.", name); say(line); }
        else         say("No room in your pack for another kind of thing.");
    }
    if (selected >= rows()) selected = rows() - 1;
    if (selected < 0) selected = 0;
    if (gear_overloaded()) {
        snprintf(line, sizeof(line), "%.200s You're carrying %.1f of %.0f kg: too much to move freely.",
                 message, gear_load(), gear_capacity());
        say(line);
    }
    return loot_count() > 0;
}

static SDL_Color grade_color(Grade g) {
    switch (g) {
        case GRADE_SCRAP:     return (SDL_Color){ 150, 150, 150, 255 };
        case GRADE_FINE:      return (SDL_Color){ 120, 230, 120, 255 };
        case GRADE_MILITARY:  return (SDL_Color){ 110, 170, 255, 255 };
        case GRADE_PROTOTYPE: return (SDL_Color){ 220, 140, 255, 255 };
        default:              return (SDL_Color){ 235, 240, 245, 255 };
    }
}

void loot_draw(SDL_Renderer* r, TTF_Font* font) {
    static char labels[LOOT_MAX + 1][112], tails[LOOT_MAX + 1][24];
    const char* lines[LOOT_MAX + 1];
    const char* tail_rows[LOOT_MAX + 1];
    SDL_Color colors[LOOT_MAX + 1];
    Icon icons[LOOT_MAX + 1];
    int n = rows();
    snprintf(labels[0], sizeof(labels[0]), "Take everything            %5.1f kg", pile_weight());
    tails[0][0] = '\0';
    colors[0] = (SDL_Color){ 220, 232, 255, 255 };
    icons[0] = ICON_BAG;
    for (int i = 0; i < loot_count(); i++) {
        const BagItem* it = loot_item(i);
        char name[64];
        gear_item_name(it->kind, it->type, (Grade)it->grade, name, sizeof(name));
        char count[8] = "";
        if (it->count > 1) snprintf(count, sizeof(count), " x%d", it->count);
        snprintf(labels[i + 1], sizeof(labels[0]), "%-24.24s%-4s %5.1f kg  %5d cr", name, count,
                 bag_item_weight(it) * it->count, gear_sell_value(it) * it->count);
        icons[i + 1] = it->kind == BAG_WEAPON ? icon_for_weapon(it->type)
                     : it->kind == BAG_ARMOR  ? icon_for_armor(it->type)
                     : salvage_def((Salvage)it->type)->tier >= 4 ? ICON_GEAR_BOX : ICON_GEARS;
        if (it->kind == BAG_SALVAGE) {
            snprintf(tails[i + 1], sizeof(tails[0]), "salvage");
            colors[i + 1] = (SDL_Color){ 120, 135, 145, 255 };
        } else {
            snprintf(tails[i + 1], sizeof(tails[0]), "%s", grade_name((Grade)it->grade));
            colors[i + 1] = grade_color((Grade)it->grade);
        }
    }
    for (int i = 0; i < n; i++) { lines[i] = labels[i]; tail_rows[i] = tails[i]; }

    char carry[96];
    snprintf(carry, sizeof(carry), "You're carrying %.1f of %.0f kg.%s", gear_load(), gear_capacity(),
             gear_overloaded() ? " Over: you'll be slower in a fight." : "");
    const char* intro[1] = { carry };
    ui_list_tails(tail_rows, colors);
    draw_list_screen_icons(r, font, "SPOILS", intro, 1, lines, icons, n, selected,
                           "Enter  take      Esc  leave the rest");
}

/* Split screen: one player's spoils screen (session.h). */
SESSION_STATE(loot_view,
    SESSION_VAR(selected) SESSION_VAR(message) SESSION_VAR(has_message))
