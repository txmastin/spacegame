#include "session.h"
#include "barter.h"
#include "artifact.h"
#include "camera.h"
#include "credits.h"
#include "gear.h"
#include "hangar.h"
#include "icons.h"
#include "ship.h"
#include "skin.h"
#include "station_map.h"
#include "stock.h"
#include "story.h"
#include "tap.h"
#include "ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Every thing on the table is a good: yours to sell, or theirs. A good moves
   across a piece at a time into the deal (`moved`), and back. The lists are
   built from the goods each frame, so the two sides never disagree. */

typedef enum { G_PART, G_AMMO, G_BAG, G_ARTIFACT, G_JEWEL, G_WEAPON, G_ARMOR, G_STORY } GoodKind;

#define GOODS_MAX 160

typedef struct {
    GoodKind kind;
    int      mine;      // yours, to sell; else theirs, for sale
    int      a, b, c;   // part/ammo: store index; bag: kind, type, grade; else the artifact, jewel, weapon or armor
    PartSpec spec;      // a spare part
    char     name[48];
    int      price;     // each
    int      have;      // pieces there are to move; -1 as many as you like
    int      moved;     // pieces across, in the deal
    int      in_use;    // the last of what you have in hand or on
    Icon     icon;
    char     about[112];
} Good;

static Good goods[GOODS_MAX];
static int  good_count = 0;
static StationDest dest = DEST_NONE;
static int  building = -1;

// The cursor: a side (0 yours, 1 theirs, 2 the buttons) and a row on each.
static int side = 1, row_at[2] = { 0, 0 }, button = 0, last_side = 1;

// After a deal: parts bought that could go on now, asked about one at a time.
#define FIT_QUEUE 16
static int fit_queue[FIT_QUEUE], fit_count = 0, fit_yes = 1;

static char message[200];
static int  has_message = 0;

static void say(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);
    has_message = 1;
}

const char* barter_message(void) {
    if (!has_message) return NULL;
    has_message = 0;
    return message;
}

static Good* add(GoodKind kind, int mine) {
    if (good_count >= GOODS_MAX) return NULL;
    Good* g = &goods[good_count++];
    memset(g, 0, sizeof(*g));
    g->kind = kind;
    g->mine = mine;
    return g;
}

static int store_index_of(PartSpec part) {
    for (int i = 0; i < ship_store_count(); i++) {
        const StoreItem* it = ship_store_get(i);
        if (it->kind == STORE_PART && it->part.cls == part.cls && it->part.type == part.type &&
            it->part.size == part.size)
            return i;
    }
    return -1;
}

static void part_about(PartSpec part, int spare, char* out, int size) {
    if (part.cls == SLOT_POWER) snprintf(out, (size_t)size, "Gives %d kW.", part_power_supply(part));
    else                        snprintf(out, (size_t)size, "Draws %d kW.", part_power_draw(part));
    if (spare > 0) {
        size_t n = strlen(out);
        snprintf(out + n, (size_t)size - n, "  You have %d spare.", spare);
    }
}

static int bag_in_use(const BagItem* it) {
    return (it->kind == BAG_WEAPON && gear_weapon() == (Weapon)it->type && gear_weapon_grade() == (Grade)it->grade) ||
           (it->kind == BAG_ARMOR && gear_armor() == (Armor)it->type && gear_armor_grade() == (Grade)it->grade);
}

static Icon bag_icon(const BagItem* it) {
    if (it->kind == BAG_WEAPON) return icon_for_weapon(it->type);
    if (it->kind == BAG_ARMOR)  return icon_for_armor(it->type);
    return salvage_def((Salvage)it->type)->tier >= 4 ? ICON_GEAR_BOX : ICON_GEARS;
}

/* What is on the table: theirs from their stock, yours from what they would
   buy off you. */
static void build(void) {
    good_count = 0;
    int station = station_map_current();
    int district = stock_district();

    // Theirs.
    if (dest == DEST_OUTFITTER) {
        for (int i = 0; i < ship_store_count(); i++) {
            const StoreItem* it = ship_store_get(i);
            if (!stock_part(district, it->name)) continue;
            if (it->kind == STORE_AMMO && !ship_is_owned()) continue;   // nothing to load it into
            Good* g = add(it->kind == STORE_AMMO ? G_AMMO : G_PART, 0);
            if (!g) break;
            g->a = i;
            g->spec = it->part;
            snprintf(g->name, sizeof(g->name), "%s", it->name);
            g->price = it->price;
            g->have = -1;
            if (it->kind == STORE_AMMO) {
                g->icon = ICON_AMMO_BOX;
                int k = it->ordnance;
                snprintf(g->about, sizeof(g->about), "%d a load. Aboard: %d of %d.", it->ammo_rounds,
                         k < 0 ? ship_ammo() : ship_ordnance(k), k < 0 ? ship_ammo_capacity() : ship_ordnance_capacity(k));
            } else {
                g->icon = hangar_part_icon(it->part);
                part_about(it->part, ship_storage_has(it->part), g->about, sizeof(g->about));
            }
        }
    } else {
        static const char* const SHAPES[] = { "jab", "sweep", "shot" };
        for (int w = 0; w < WEAPON_COUNT; w++) {
            const WeaponDef* d = weapon_def((Weapon)w);
            if (d->price <= 0 || w == WEAPON_FISTS || w == WEAPON_CLAWS || !stock_gear(district, d->name)) continue;
            Good* g = add(G_WEAPON, 0);
            if (!g) break;
            g->a = w;
            snprintf(g->name, sizeof(g->name), "%s", d->name);
            g->price = d->price;
            g->have = -1;
            g->icon = icon_for_weapon(w);
            snprintf(g->about, sizeof(g->about), "A %s, %d-%d damage.", SHAPES[d->shape], d->damage_min, d->damage_max);
        }
        for (int a = 1; a < ARMOR_COUNT; a++) {
            const ArmorDef* d = armor_def((Armor)a);
            if (d->price <= 0 || !stock_gear(district, d->name)) continue;
            Good* g = add(G_ARMOR, 0);
            if (!g) break;
            g->a = a;
            snprintf(g->name, sizeof(g->name), "%s", d->name);
            g->price = d->price;
            g->have = -1;
            g->icon = icon_for_armor(a);
            snprintf(g->about, sizeof(g->about), "%s armor, +%d protection.", d->heavy ? "Heavy" : "Light", d->protection);
        }
        for (int j = 0; j < JEWEL_COUNT; j++) {
            const JewelDef* d = jewel_def((Jewel)j);
            if (d->price <= 0 || gear_owns_jewel((Jewel)j) || !stock_gear(district, d->name)) continue;
            Good* g = add(G_JEWEL, 0);
            if (!g) break;
            g->a = j;
            snprintf(g->name, sizeof(g->name), "%s", d->name);
            g->price = d->price;
            g->have = 1;
            g->icon = icon_for_jewel(j);
            gear_jewel_describe((Jewel)j, g->about, sizeof(g->about));
        }
    }
    // Curios on their shelf, and the story's thing if there is one.
    int items[ARTIFACT_COUNT];
    int n = artifact_on_shelf(station, building, items, ARTIFACT_COUNT);
    for (int i = 0; i < n; i++) {
        Good* g = add(G_ARTIFACT, 0);
        if (!g) break;
        g->a = items[i];
        snprintf(g->name, sizeof(g->name), "%s", artifact_def(items[i])->name);
        g->price = artifact_def(items[i])->value;
        g->have = 1;
        g->icon = icon_for_artifact(items[i]);
        snprintf(g->about, sizeof(g->about), "%s", artifact_def(items[i])->about);
    }
    char shelf[48];
    int price;
    if (story_shelf(station, building, shelf, sizeof(shelf), &price)) {
        Good* g = add(G_STORY, 0);
        if (g) {
            snprintf(g->name, sizeof(g->name), "%s", shelf);
            g->price = price;
            g->have = 1;
            g->icon = ICON_PAPER;
            snprintf(g->about, sizeof(g->about), "Ask about it.");
        }
    }

    // Yours: spare parts to the outfitter.
    if (dest == DEST_OUTFITTER) {
        for (int i = 0; i < ship_storage_count(); i++) {
            PartSpec part = *ship_storage_get(i);
            int seen = 0;
            for (int k = 0; k < i && !seen; k++) {
                const PartSpec* o = ship_storage_get(k);
                seen = o->cls == part.cls && o->type == part.type && o->size == part.size;
            }
            if (seen) continue;
            int store = store_index_of(part);
            if (store < 0) continue;   // nobody deals in it
            Good* g = add(G_PART, 1);
            if (!g) break;
            g->a = store;
            g->spec = part;
            snprintf(g->name, sizeof(g->name), "%s", ship_store_get(store)->name);
            g->price = ship_store_get(store)->price / 2;
            g->have = ship_storage_has(part);
            g->icon = hangar_part_icon(part);
            part_about(part, 0, g->about, sizeof(g->about));
            size_t len = strlen(g->about);
            snprintf(g->about + len, sizeof(g->about) - len, "  A spare: they pay half.");
        }
    }
    // The pack: the outfitter takes only salvage, the armory anything.
    for (int i = 0; i < BAG_MAX; i++) {
        const BagItem* it = bag_item(i);
        if (!it || (dest == DEST_OUTFITTER && it->kind != BAG_SALVAGE)) continue;
        Good* g = add(G_BAG, 1);
        if (!g) break;
        g->a = it->kind;
        g->b = it->type;
        g->c = it->grade;
        gear_item_name(it->kind, it->type, (Grade)it->grade, g->name, sizeof(g->name));
        g->price = gear_sell_value(it);
        g->in_use = bag_in_use(it);
        g->have = it->count - g->in_use;
        g->icon = bag_icon(it);
        if (it->kind == BAG_SALVAGE) snprintf(g->about, sizeof(g->about), "%s", salvage_def((Salvage)it->type)->about);
        else if (g->in_use && g->have <= 0) snprintf(g->about, sizeof(g->about), "In use. Put it away first.");
        else if (g->in_use) snprintf(g->about, sizeof(g->about), "One is in use; the rest can go.");
    }
    // Curios of the kind they buy.
    n = artifact_carried(items, ARTIFACT_COUNT);
    for (int i = 0; i < n; i++) {
        if (artifact_buyer(items[i]) != (int)dest) continue;
        Good* g = add(G_ARTIFACT, 1);
        if (!g) break;
        g->a = items[i];
        snprintf(g->name, sizeof(g->name), "%s", artifact_def(items[i])->name);
        g->price = artifact_sell_price(items[i]);
        g->have = 1;
        g->icon = icon_for_artifact(items[i]);
        snprintf(g->about, sizeof(g->about), "%s", artifact_def(items[i])->about);
    }
}

void barter_open(StationDest d, int b) {
    dest = d;
    building = b;
    side = 1;
    last_side = 1;
    row_at[0] = row_at[1] = 0;
    button = 0;
    fit_count = 0;
    build();
}

void barter_refresh(void) {
    good_count = 0;
    build();   // a fresh table: anything moved was never paid for
}

/* ---- the deal ---- */

static int sell_total(void) {
    int t = 0;
    for (int i = 0; i < good_count; i++) if (goods[i].mine) t += goods[i].price * goods[i].moved;
    return t;
}

static int buy_total(void) {
    int t = 0;
    for (int i = 0; i < good_count; i++) if (!goods[i].mine) t += goods[i].price * goods[i].moved;
    return t;
}

static int anything_moved(void) {
    for (int i = 0; i < good_count; i++) if (goods[i].moved) return 1;
    return 0;
}

// Spare-part storage left over once the deal is done.
static int storage_room(void) {
    int room = STORAGE_MAX - ship_storage_count();
    for (int i = 0; i < good_count; i++)
        if (goods[i].kind == G_PART) room += goods[i].mine ? goods[i].moved : -goods[i].moved;
    return room;
}

// Entries left in the pack once the deal is done: a new kind takes one, a kind sold off frees one.
static int bag_room(void) {
    int room = BAG_MAX - bag_count();
    for (int i = 0; i < good_count; i++) {
        const Good* g = &goods[i];
        if (g->kind == G_BAG && g->mine && g->moved > 0 && g->moved == g->have && !g->in_use) room++;
        if ((g->kind == G_WEAPON || g->kind == G_ARMOR) && g->moved > 0 &&
            bag_find(g->kind == G_WEAPON ? BAG_WEAPON : BAG_ARMOR, g->a, GRADE_STANDARD) < 0)
            room--;
    }
    return room;
}

// Loads of ammunition the ship has room for.
static int ammo_loads(const Good* g) {
    const StoreItem* it = ship_store_get(g->a);
    int k = it->ordnance;
    int gap = k < 0 ? ship_ammo_capacity() - ship_ammo() : ship_ordnance_capacity(k) - ship_ordnance(k);
    if (gap <= 0 || it->ammo_rounds <= 0) return 0;
    return (gap + it->ammo_rounds - 1) / it->ammo_rounds;
}

/* One more of it across, or the whole stack; 0 with a word if it can't go. */
static int move_over(Good* g, int whole) {
    if (g->mine) {
        int left = g->have - g->moved;
        if (left <= 0) {
            if (g->in_use) say("You're using that one. Put it away first.");
            return 0;
        }
        g->moved += whole ? left : 1;
        return 1;
    }
    if (g->have >= 0 && g->moved >= g->have) return 0;
    switch (g->kind) {
        case G_PART:
            if (storage_room() <= 0) { say("No room in storage for another spare."); return 0; }
            break;
        case G_AMMO:
            if (g->moved >= ammo_loads(g)) { say("The magazines are full."); return 0; }
            break;
        case G_WEAPON:
        case G_ARMOR:
            if (g->moved == 0 && bag_find(g->kind == G_WEAPON ? BAG_WEAPON : BAG_ARMOR, g->a, GRADE_STANDARD) < 0 &&
                bag_room() <= 0) {
                say("Your pack can't take another kind of thing.");
                return 0;
            }
            break;
        default: break;
    }
    g->moved++;
    return 1;
}

static void move_back(Good* g, int whole) {
    if (g->moved <= 0) return;
    g->moved = whole ? 0 : g->moved - 1;
}

static void deal(void) {
    int sold = sell_total(), cost = buy_total();
    if (!anything_moved()) { say("Nothing on the table yet."); return; }
    if (credits_get() + sold < cost) { say("You can't cover that: %d cr short.", cost - sold - credits_get()); return; }

    int station = station_map_current();
    // Yours go first, so what they fetch pays for the rest.
    for (int i = 0; i < good_count; i++) {
        Good* g = &goods[i];
        if (!g->mine || g->moved <= 0) continue;
        switch (g->kind) {
            case G_PART:
                for (int n = 0; n < g->moved; n++)
                    if (ship_storage_take(g->spec)) credits_add(g->price);
                break;
            case G_BAG:
                if (bag_remove(g->a, g->b, (Grade)g->c, g->moved)) credits_add(g->price * g->moved);
                break;
            case G_ARTIFACT:
                artifact_sell(g->a, station, building);   // pays as it goes
                break;
            default: break;
        }
    }
    fit_count = 0;
    for (int i = 0; i < good_count; i++) {
        Good* g = &goods[i];
        if (g->mine || g->moved <= 0) continue;
        switch (g->kind) {
            case G_PART: {
                int got = 0;
                for (int n = 0; n < g->moved; n++) got += ship_store_buy(g->a);
                if (got && fit_count < FIT_QUEUE && ship_can_install(ship_store_get(g->a))) fit_queue[fit_count++] = g->a;
                break;
            }
            case G_AMMO:
                for (int n = 0; n < g->moved; n++) ship_store_buy(g->a);
                break;
            case G_WEAPON:
            case G_ARMOR: {
                int bk = g->kind == G_WEAPON ? BAG_WEAPON : BAG_ARMOR;
                if (!credits_spend(g->price * g->moved)) break;
                if (!bag_add(bk, g->a, GRADE_STANDARD, g->moved)) { credits_add(g->price * g->moved); break; }
                // Into your hands only if they were empty.
                if (g->kind == G_WEAPON && gear_weapon() == WEAPON_FISTS) gear_equip_weapon_graded((Weapon)g->a, GRADE_STANDARD);
                if (g->kind == G_ARMOR && gear_armor() == ARMOR_NONE)    gear_equip_armor_graded((Armor)g->a, GRADE_STANDARD);
                break;
            }
            case G_JEWEL:
                gear_buy_jewel((Jewel)g->a);
                break;
            case G_ARTIFACT:
                artifact_buy(g->a);
                break;
            default: break;
        }
    }
    int net = sold - cost;
    if (net > 0)      say("Done. They paid you %d cr.", net);
    else if (net < 0) say("Done. You paid %d cr.", -net);
    else              say("Done. An even trade.");
    fit_yes = 1;
    barter_refresh();
}

/* ---- the lists ---- */

/* A side's rows: its own goods still there, then what has come across from
   the other side in the deal. Each is a good, and whether it came across. */
#define ROWS_MAX GOODS_MAX
typedef struct { int good, across; } Row;

static int rows_of(int s, Row out[]) {
    int n = 0;
    // What has come across, on top where it can't be missed.
    for (int i = 0; i < good_count; i++) {
        const Good* g = &goods[i];
        if (g->mine == (s == 0) || g->moved <= 0) continue;
        out[n].good = i;
        out[n++].across = 1;
    }
    for (int i = 0; i < good_count; i++) {
        const Good* g = &goods[i];
        if (g->mine != (s == 0)) continue;
        if (g->have >= 0 && g->have - g->moved <= 0 && !g->in_use) continue;
        out[n].good = i;
        out[n++].across = 0;
    }
    return n;
}

enum { BUTTON_DEAL, BUTTON_FIT, BUTTON_LEAVE, BUTTON_COUNT };

static int button_shown(int b) {
    return b != BUTTON_FIT || (dest == DEST_OUTFITTER && ship_is_owned());
}

static int step_button(int b, int dir) {
    for (int k = 0; k < BUTTON_COUNT; k++) {
        b = (b + dir + BUTTON_COUNT) % BUTTON_COUNT;
        if (button_shown(b)) return b;
    }
    return BUTTON_DEAL;
}

BarterAct barter_update(const InputState* input) {
    // After a deal: whether to fit each part bought, one by one.
    if (fit_count > 0) {
        if (input->menu_up || input->menu_down || input->menu_left || input->menu_right) fit_yes = !fit_yes;
        if (input->menu_confirm || input->menu_cancel) {
            if (input->menu_confirm && fit_yes && ship_install(ship_store_get(fit_queue[0])) == 2)
                say("Fitted, but switched off: not enough power.");
            memmove(fit_queue, fit_queue + 1, sizeof(int) * (size_t)(fit_count - 1));
            fit_count--;
            fit_yes = 1;
            barter_refresh();
            return BARTER_DEAL;
        }
        return BARTER_NONE;
    }

    if (input->menu_cancel) return BARTER_CLOSE;

    Row rows[2][ROWS_MAX];
    int count[2] = { rows_of(0, rows[0]), rows_of(1, rows[1]) };
    for (int s = 0; s < 2; s++) {
        if (row_at[s] >= count[s]) row_at[s] = count[s] - 1;
        if (row_at[s] < 0) row_at[s] = 0;
    }

    if (input->menu_jump > 0) {   // a click or the pointer: 0.. yours, 200.. theirs, 400.. the buttons
        int at = input->menu_jump - 1;
        if (at >= 400)      { side = 2; button = at - 400; }
        else if (at >= 200) { side = last_side = 1; row_at[1] = at - 200; }
        else                { side = last_side = 0; row_at[0] = at; }
    }
    if (side < 2) {
        if (input->menu_left || input->menu_right) {
            int other = 1 - side;
            if (count[other] > 0) side = last_side = other;
        }
        if (input->menu_up && count[side] > 0) row_at[side] = row_at[side] > 0 ? row_at[side] - 1 : count[side] - 1;
        if (input->menu_down) {
            if (count[side] == 0 || row_at[side] >= count[side] - 1) side = 2;
            else row_at[side]++;
        }
    } else {
        if (input->menu_left)  button = step_button(button, -1);
        if (input->menu_right) button = step_button(button, +1);
        if (input->menu_up) {
            side = count[last_side] > 0 ? last_side : 1 - last_side;
            if (count[side] == 0) side = 2;
            else row_at[side] = count[side] - 1;
        }
    }
    if (side == 2 && !button_shown(button)) button = step_button(button, +1);

    if (!input->menu_confirm) return BARTER_NONE;
    if (side == 2) {
        if (button == BUTTON_LEAVE) return BARTER_CLOSE;
        if (button == BUTTON_FIT)   return BARTER_FIT;
        int before = anything_moved();
        deal();
        return before && !anything_moved() ? BARTER_DEAL : BARTER_NONE;
    }
    if (count[side] == 0) return BARTER_NONE;
    const Row* r = &rows[side][row_at[side]];
    Good* g = &goods[r->good];
    int whole = input->sprint;   // Shift: the whole stack
    if (r->across) move_back(g, whole);
    else if (g->kind == G_STORY) return BARTER_STORY;
    else move_over(g, whole);
    return BARTER_NONE;
}

/* ---- drawing ---- */

static const SDL_Color WHITE  = { 235, 240, 240, 255 };
static const SDL_Color DIM    = { 130, 140, 140, 255 };
static const SDL_Color GOLD   = { 255, 220, 120, 255 };
static const SDL_Color RED    = { 220, 95, 85, 255 };
static const SDL_Color BOUGHT = { 255, 205, 110, 255 };   // theirs, come over to you
static const SDL_Color SOLD   = { 140, 225, 150, 255 };   // yours, gone over to them

static void text_right(SDL_Renderer* r, TTF_Font* font, const char* s, int right, int y, SDL_Color c) {
    draw_text(r, font, s, right - ui_text_width(font, s), y, c, 0);
}

static void draw_side(SDL_Renderer* r, TTF_Font* font, int s, const Row rows[], int count,
                      SDL_Rect area, int visible, int net) {
    int fh = TTF_FontHeight(font), pitch = fh + 12;
    int chosen = side == s ? row_at[s] : -1;
    int first = 0;
    if (count > visible) {
        first = row_at[s] - visible / 2;
        if (first > count - visible) first = count - visible;
        if (first < 0) first = 0;
    }
    int y = area.y;
    for (int i = first; i < count && i < first + visible; i++, y += pitch) {
        const Good* g = &goods[rows[i].good];
        SDL_Rect line = { area.x, y - 6, area.w, pitch };
        tap_item(line, (s == 0 ? 0 : 200) + i);
        if (i == chosen) skin_row(r, line);

        int units = rows[i].across ? g->moved : g->have - g->moved;
        SDL_Color c = rows[i].across ? (s == 0 ? BOUGHT : SOLD) : WHITE;
        if (!rows[i].across && g->in_use && units <= 0) c = DIM;
        skin_icon(r, g->icon, area.x + 8, y - 2, fh + 4, c);
        draw_text(r, font, g->name, area.x + fh + 22, y, c, 0);

        char count_text[16] = "", price[24];
        if (g->in_use && units <= 0 && !rows[i].across) snprintf(count_text, sizeof(count_text), "in use");
        else if (units > 1 || (g->have > 1 && !rows[i].across)) snprintf(count_text, sizeof(count_text), "x%d", units);
        text_right(r, font, count_text, area.x + area.w - 170, y, rows[i].across ? c : DIM);
        snprintf(price, sizeof(price), "%d cr", g->price);
        // Theirs that you could not cover, even with the deal as it stands.
        SDL_Color pc = rows[i].across ? c : GOLD;
        if (!g->mine && !rows[i].across && credits_get() + net < g->price) pc = RED;
        text_right(r, font, price, area.x + area.w - 12, y, pc);
    }
    if (first > 0) draw_text(r, font, "^", area.x + area.w + 4, area.y, DIM, 0);
    if (first + visible < count) draw_text(r, font, "v", area.x + area.w + 4, area.y + (visible - 1) * pitch, DIM, 0);
    if (count == 0)
        draw_text(r, font, s == 0 ? "Nothing they'd buy." : "Nothing left on the shelves.", area.x + 12, area.y, DIM, 0);
}

static int shown_side = 0;   // a narrow view, on the buttons: the side you came from

void barter_draw(SDL_Renderer* r, TTF_Font* font, const char* title) {
    int fh = TTF_FontHeight(font), pitch = fh + 12;
    /* A narrow view (split screen) has no room for the two lists side by
       side: it shows the side you are on, the whole width, and the other is
       a Left/Right away as ever. It starts under the top bar's two lines. */
    int narrow = ui_narrow();
    if (side != 2) shown_side = side;
    SDL_Rect panel = narrow ? (SDL_Rect){ STATION_PAD, 130, VIEW_WIDTH - STATION_PAD * 2, VIEW_HEIGHT - 180 }
                            : (SDL_Rect){ 60, 70, VIEW_WIDTH - 120, VIEW_HEIGHT - 120 };
    skin_panel(r, panel, SKIN_CARD, 255);

    int sold = sell_total(), cost = buy_total(), net = sold - cost;
    char line[160];
    draw_text(r, font, title, panel.x + 30, panel.y + 24, SKIN_ACCENT, 0);
    snprintf(line, sizeof(line), "Your credits: %d cr", credits_get());
    text_right(r, font, line, panel.x + panel.w - 30, panel.y + 24, GOLD);

    int col_w = narrow ? panel.w - 30 * 2 : (panel.w - 30 * 2 - 40) / 2;
    SDL_Rect left  = { panel.x + 30, panel.y + 24 + pitch * 2, col_w, 0 };
    SDL_Rect right = { narrow ? left.x : left.x + col_w + 40, left.y, col_w, 0 };
    if (narrow) {
        // The two sides as tabs, the one shown lit.
        int theirs_x = left.x + ui_text_width(font, "YOURS") + 40;
        draw_text(r, font, "YOURS", left.x, left.y - pitch, shown_side == 0 ? SKIN_ACCENT : DIM, 0);
        draw_text(r, font, "THEIRS", theirs_x, left.y - pitch, shown_side == 1 ? SKIN_ACCENT : DIM, 0);
        text_right(r, font, shown_side == 0 ? "what they'd pay" : "what they ask", left.x + left.w - 12, left.y - pitch, DIM);
    } else {
        draw_text(r, font, "YOURS", left.x, left.y - pitch, SKIN_ACCENT, 0);
        text_right(r, font, "what they'd pay", left.x + left.w - 12, left.y - pitch, DIM);
        draw_text(r, font, "THEIRS", right.x, right.y - pitch, SKIN_ACCENT, 0);
        text_right(r, font, "what they ask", right.x + right.w - 12, right.y - pitch, DIM);
    }
    SDL_SetRenderDrawColor(r, 120, 240, 220, 60);
    // Up from the foot: the buttons, the keys, the total, what the chosen thing is.
    int by = panel.y + panel.h - 30 - (fh + 20);
    int keys_y = by - pitch - 8;
    int total_y = keys_y - pitch;
    int about_y = total_y - pitch - 6;
    if (!narrow) SDL_RenderDrawLine(r, left.x + col_w + 20, left.y - pitch, left.x + col_w + 20, about_y - 16);

    int bottom = about_y - 14;   // the lists stop above all that
    int visible = (bottom - left.y) / pitch;
    if (visible < 3) visible = 3;

    tap_group(side == 2 ? 400 + button : (side == 0 ? 0 : 200) + row_at[side], TAP_FREE, 1, 0);
    Row rows[ROWS_MAX];
    int n = rows_of(0, rows);
    if (row_at[0] >= n) row_at[0] = n > 0 ? n - 1 : 0;
    if (!narrow || shown_side == 0) draw_side(r, font, 0, rows, n, left, visible, net);
    Row theirs[ROWS_MAX];
    int m = rows_of(1, theirs);
    if (row_at[1] >= m) row_at[1] = m > 0 ? m - 1 : 0;
    if (!narrow || shown_side == 1) draw_side(r, font, 1, theirs, m, right, visible, net);

    // What the chosen thing is.
    int y = about_y;
    const Row* at = side == 0 && n > 0 ? &rows[row_at[0]] : side == 1 && m > 0 ? &theirs[row_at[1]] : NULL;
    if (at) draw_text(r, font, goods[at->good].about, panel.x + 30, y, DIM, 0);

    // The deal as it stands.
    y = total_y;
    SDL_Color tc = WHITE;
    if (!anything_moved())  snprintf(line, sizeof(line), "Nothing on the table. Pick things to move them across.");
    else {
        char who[64];
        if (net > 0)      snprintf(who, sizeof(who), "They pay you %d cr", net);
        else if (net < 0) snprintf(who, sizeof(who), "You pay %d cr", -net);
        else              snprintf(who, sizeof(who), "Even trade");
        snprintf(line, sizeof(line), "Selling %d cr   Buying %d cr   =   %s", sold, cost, who);
        tc = credits_get() + net < 0 ? RED : net >= 0 ? SOLD : GOLD;
    }
    draw_text(r, font, line, panel.x + 30, y, tc, 0);

    // The buttons.
    static const char* const LABELS[BUTTON_COUNT] = { "Confirm deal", "Fit modules", "Leave" };
    int bx = panel.x + 30;
    for (int b = 0; b < BUTTON_COUNT; b++) {
        if (!button_shown(b)) continue;
        int w = ui_text_width(font, LABELS[b]) + 60;
        SDL_Rect rect = { bx, by, w, fh + 20 };
        int chosen = side == 2 && button == b;
        int off = b == BUTTON_DEAL && (!anything_moved() || credits_get() + net < 0);
        skin_button(r, rect, chosen ? SKIN_BUTTON_ON : off ? SKIN_BUTTON_OFF : SKIN_BUTTON_NORMAL);
        if (chosen) skin_chosen_edge(r, rect);
        draw_text(r, font, LABELS[b], rect.x + 30, rect.y + 10, off ? DIM : WHITE, 0);
        tap_item(rect, 400 + b);
        bx += w + 24;
    }
    draw_text(r, font, narrow ? "Enter: move   Shift: whole stack   Left/Right: sides"
                              : "Enter: move one across (Shift: the whole stack)   Left/Right: sides   Down: the buttons   Esc: leave, no deal",
              panel.x + 30, keys_y, DIM, 0);

    if (fit_count > 0) draw_install_prompt(r, font, ship_store_get(fit_queue[0])->name, fit_yes);
}

/* Split screen: one player's deal at a counter: the goods on the table, the cursor, the fitting queue (session.h). */
SESSION_STATE(barter,
    SESSION_VAR(goods) SESSION_VAR(good_count) SESSION_VAR(dest) SESSION_VAR(building)
    SESSION_VAR(side) SESSION_VAR(row_at) SESSION_VAR(button) SESSION_VAR(last_side)
    SESSION_VAR(fit_queue) SESSION_VAR(fit_count) SESSION_VAR(fit_yes) SESSION_VAR(message)
    SESSION_VAR(has_message) SESSION_VAR(shown_side))
