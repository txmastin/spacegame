#include "session.h"
#include "home_view.h"
#include "home.h"
#include "geo.h"
#include "icons.h"
#include "ui.h"
#include "credits.h"

#include <stdio.h>

/* A home's screens, drawn as lists: the chest, buying the place, its bed. */

static HomeViewKind kind;
static int home = -1, selected = 0, tab = 0;   // the chest: 0 what is in it, 1 your pack
static char message[200];
static int has_message = 0;

static void say(const char* text) {
    snprintf(message, sizeof(message), "%s", text);
    has_message = 1;
}

const char* home_view_message(void) {
    if (!has_message) return NULL;
    has_message = 0;
    return message;
}

void home_view_open(HomeViewKind k, int h) {
    kind = k;
    home = h;
    selected = 0;
    tab = 0;
}

/* ---- the chest ---- */

static int in_use(const BagItem* it) {
    return it->count == 1 &&
           ((it->kind == BAG_WEAPON && gear_weapon() == (Weapon)it->type && gear_weapon_grade() == (Grade)it->grade) ||
            (it->kind == BAG_ARMOR && gear_armor() == (Armor)it->type && gear_armor_grade() == (Grade)it->grade));
}

// The pack's entries, in order, by their place in the bag.
static int pack_rows(int out[BAG_MAX]) {
    int n = 0;
    for (int i = 0; i < BAG_MAX; i++) if (bag_item(i)) out[n++] = i;
    return n;
}

static int chest_rows(void) {
    int pack[BAG_MAX];
    return tab == 0 ? home_chest_count(home) : pack_rows(pack);
}

static HomeAct update_chest(const InputState* input) {
    if (input->menu_left || input->menu_right) { tab ^= 1; selected = 0; }
    int n = chest_rows();
    if (n > 0) {
        if (input->menu_jump) selected = input->menu_jump - 1;
        if (input->menu_up)   selected = (selected - 1 + n) % n;
        if (input->menu_down) selected = (selected + 1) % n;
    }
    if (selected >= n) selected = n > 0 ? n - 1 : 0;
    if (!input->menu_confirm || n == 0) return HOME_ACT_NONE;

    char name[64], line[160];
    if (tab == 0) {
        const BagItem* it = home_chest_item(home, selected);
        gear_item_name(it->kind, it->type, (Grade)it->grade, name, sizeof(name));
        int count = it->count, took = home_chest_take(home, selected, count);
        if (!took) { say("No room in your pack for another kind of thing."); return HOME_ACT_NONE; }
        if (took > 1) snprintf(line, sizeof(line), "You take %d x %s.", took, name);
        else          snprintf(line, sizeof(line), "You take the %s.", name);
        say(line);
    } else {
        int pack[BAG_MAX];
        pack_rows(pack);
        const BagItem* it = bag_item(pack[selected]);
        gear_item_name(it->kind, it->type, (Grade)it->grade, name, sizeof(name));
        if (in_use(it)) { say("You're using that. Put something else in your hand first."); return HOME_ACT_NONE; }
        int put = home_chest_put(home, pack[selected], it->count);
        if (!put) { say("The chest has no room for another kind of thing."); return HOME_ACT_NONE; }
        if (put > 1) snprintf(line, sizeof(line), "You put %d x %s in the chest.", put, name);
        else         snprintf(line, sizeof(line), "You put the %s in the chest.", name);
        say(line);
    }
    n = chest_rows();
    if (selected >= n) selected = n > 0 ? n - 1 : 0;
    return HOME_ACT_CHANGED;
}

static Icon item_icon(const BagItem* it) {
    return it->kind == BAG_WEAPON ? icon_for_weapon(it->type)
         : it->kind == BAG_ARMOR  ? icon_for_armor(it->type)
         : it->kind == BAG_KIT    ? ICON_CHEST
         : salvage_def((Salvage)it->type)->tier >= 4 ? ICON_GEAR_BOX : ICON_GEARS;
}

static void draw_chest(SDL_Renderer* r, TTF_Font* font) {
    enum { MAX = HOME_CHEST > BAG_MAX ? HOME_CHEST : BAG_MAX };
    static char labels[MAX][112], tails[MAX][24];
    const char* lines[MAX];
    const char* tail_rows[MAX];
    SDL_Color colors[MAX];
    Icon icons[MAX];
    int pack[BAG_MAX], n = 0;
    int count = tab == 0 ? home_chest_count(home) : pack_rows(pack);
    for (int i = 0; i < count && n < MAX; i++, n++) {
        const BagItem* it = tab == 0 ? home_chest_item(home, i) : bag_item(pack[i]);
        char name[64], num[8] = "";
        gear_item_name(it->kind, it->type, (Grade)it->grade, name, sizeof(name));
        if (it->count > 1) snprintf(num, sizeof(num), " x%d", it->count);
        snprintf(labels[n], sizeof(labels[n]), "%-24.24s%-5s %6.1f kg", name, num, bag_item_weight(it) * it->count);
        icons[n] = item_icon(it);
        if (tab == 1 && in_use(it)) {
            snprintf(tails[n], sizeof(tails[n]), "in use");
            colors[n] = (SDL_Color){ 120, 135, 145, 255 };
        } else if (it->kind == BAG_SALVAGE || it->kind == BAG_KIT) {
            snprintf(tails[n], sizeof(tails[n]), it->kind == BAG_KIT ? "kit" : "salvage");
            colors[n] = (SDL_Color){ 120, 135, 145, 255 };
        } else {
            snprintf(tails[n], sizeof(tails[n]), "%s", grade_name((Grade)it->grade));
            colors[n] = (SDL_Color){ 235, 240, 245, 255 };
        }
        lines[n] = labels[n];
        tail_rows[n] = tails[n];
    }
    static const char* empty_chest = "Nothing in the chest yet.";
    static const char* empty_pack = "Your pack is empty.";
    if (n == 0) {
        lines[0] = tab == 0 ? empty_chest : empty_pack;
        icons[0] = ICON_NONE;
        tail_rows[0] = "";
        colors[0] = (SDL_Color){ 150, 150, 160, 255 };
    }
    char head[96], carry[96];
    char chest[40];
    snprintf(chest, sizeof(chest), "In the chest (%d of %d kinds)", home_chest_count(home), HOME_CHEST);
    snprintf(head, sizeof(head), tab == 0 ? "[ %s ]    Your pack        Left/Right switches"
                                          : "  %s      [ Your pack ]    Left/Right switches", chest);
    snprintf(carry, sizeof(carry), "You're carrying %.1f of %.0f kg.", gear_load(), gear_capacity());
    const char* intro[2] = { head, carry };
    ui_list_tails(tail_rows, colors);
    draw_list_screen_icons(r, font, "CHEST", intro, 2, lines, icons, n ? n : 1, n ? selected : -1,
                           tab == 0 ? "Enter  take it      Esc  close" : "Enter  put it in the chest      Esc  close");
}

/* ---- buying a home, and sleeping in one ---- */

static HomeAct update_choice(const InputState* input) {
    if (input->menu_up || input->menu_down) selected ^= 1;
    if (input->menu_jump > 0) selected = (input->menu_jump - 1) & 1;
    if (!input->menu_confirm) return HOME_ACT_NONE;
    if (selected != 0) return HOME_ACT_CLOSE;
    if (kind == HOME_VIEW_BED) return HOME_ACT_SLEEP;
    if (!home_buy(home)) { say("Not enough credits for these quarters."); return HOME_ACT_CLOSE; }
    say("The quarters are yours. The catalog on the table lets you arrange them.");
    return HOME_ACT_BOUGHT;
}

static void draw_choice(SDL_Renderer* r, TTF_Font* font) {
    static char first[96], about[160];
    const Home* h = home_get(home);
    const char* rows[2] = { first, "Not now" };
    Icon icons[2] = { kind == HOME_VIEW_BED ? ICON_HEART : ICON_CREDITS, ICON_EXIT };
    if (kind == HOME_VIEW_BED) {
        snprintf(first, sizeof(first), "Sleep until morning");
        const char* intro[1] = { "Your own bed. You'll wake rested, and it costs nothing." };
        draw_list_screen_icons(r, font, "BED", intro, 1, rows, icons, 2, selected, "Esc  back");
        return;
    }
    snprintf(first, sizeof(first), "Buy these quarters   %d cr", home_price(home));
    const Building* b = h ? station_map_building_in(h->station, h->building) : NULL;
    int w = b ? b->x1 - b->x0 - 1 : 0, d = b ? b->y1 - b->y0 - 3 : 0;
    snprintf(about, sizeof(about), "Empty quarters in %s, %d by %d, yours to furnish as you like.",
             b ? geo_district(b->district)->name : "the station", w, d);
    char purse[64];
    snprintf(purse, sizeof(purse), "You have %d cr.", credits_get());
    const char* intro[2] = { about, purse };
    draw_list_screen_icons(r, font, "FOR SALE", intro, 2, rows, icons, 2, selected, "Esc  back");
}

HomeAct home_view_update(const InputState* input) {
    if (input->menu_cancel || !home_get(home)) return HOME_ACT_CLOSE;
    return kind == HOME_VIEW_CHEST ? update_chest(input) : update_choice(input);
}

void home_view_draw(SDL_Renderer* r, TTF_Font* font) {
    if (kind == HOME_VIEW_CHEST) draw_chest(r, font);
    else                         draw_choice(r, font);
}

/* Split screen: one player's view of a home: bed, chest or sale (session.h). */
SESSION_STATE(home_view,
    SESSION_VAR(kind) SESSION_VAR(home) SESSION_VAR(selected) SESSION_VAR(tab) SESSION_VAR(message)
    SESSION_VAR(has_message))
