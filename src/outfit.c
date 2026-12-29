#include "session.h"
#include "outfit.h"
#include "gear.h"
#include "artifact.h"
#include "food.h"
#include "skills.h"
#include "icons.h"
#include "skin.h"
#include "tap.h"
#include "ui.h"
#include "camera.h"
#include "world.h"
#include "deck_art.h"
#include "outline_view.h"

#include <stdio.h>
#include <string.h>

enum { SLOT_WEAPON, SLOT_ARMOR, SLOT_JEWEL_1, SLOT_JEWEL_2, SLOTS };

#define BOX_W 300
#define BOX_H 74

static const SDL_Color TEAL  = { 220, 232, 255, 255 };   // SKIN_ACCENT's blue-white, as was its teal
static const SDL_Color WHITE = { 235, 240, 245, 255 };
static const SDL_Color DIM   = { 120, 135, 145, 255 };
static const SDL_Color GOLD  = { 240, 200, 80, 255 };

static int selected = 0;
static char message[96];
static int has_message = 0;

static void say(const char* text) {
    snprintf(message, sizeof(message), "%s", text);
    has_message = 1;
}

const char* outfit_message(void) {
    if (!has_message) return NULL;
    has_message = 0;
    return message;
}

/* ---- you, as a shape ---- */

// Your shape and your art, made again only if how you look changes.
static HullShape* figure(SDL_Renderer* r, SDL_Texture** art) {
    static char key[64];
    static Appearance known;
    static int have = 0;
    static SDL_Texture* texture = NULL;
    const Appearance* look = &world.player.look;
    if (!have || memcmp(&known, look, sizeof(known)) != 0) {
        known = *look;
        have = 1;
        snprintf(key, sizeof(key), "person %u %u %u %u %u", look->head, look->body, look->skin,
                 look->hair_hue, look->outfit_hue);
        if (texture) { SDL_DestroyTexture(texture); texture = NULL; }
    }
    HullShape* h = hull_shape_of_pixels(r, key, NULL);
    if (!h || (r && !texture)) {
        SDL_Surface* px = deck_art_character_still(look);
        if (px) {
            if (!h) h = hull_shape_of_pixels(r, key, px);
            if (r && !texture) {
                texture = SDL_CreateTextureFromSurface(r, px);
                if (texture) SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
            }
            SDL_FreeSurface(px);
        }
    }
    if (art) *art = texture;
    return h;
}

/* Each box inside you, near where the thing is worn: jewelry at the neck and
   the wrist, armor on the chest, the weapon at the hip. */
static void layout(SDL_Rect out[SLOTS]) {
    static SDL_Rect cache[SLOTS];
    static const HullShape* cached_for = NULL;
    static int cached_w = 0, cached_h = 0;   // the view it was made for (split screen)
    const HullShape* h = figure(NULL, NULL);
    if (h && h == cached_for && cached_w == VIEW_WIDTH && cached_h == VIEW_HEIGHT) {
        memcpy(out, cache, sizeof(cache));
        return;
    }
    // Placed in slot order, so the weapon and armor get the best of the room.
    static const OutlineTarget DOWN[SLOTS]  = { { 0.5f, 0.77f }, { 0.5f, 0.64f }, { 0.5f, 0.52f }, { 0.5f, 0.90f } };
    static const OutlineTarget SIDES[SLOTS] = { { 0.32f, 0.76f }, { 0.5f, 0.63f }, { 0.5f, 0.52f }, { 0.68f, 0.76f } };
    const OutlineTarget* alts[2] = { DOWN, SIDES };
    static const int SIZES[3][2] = { { BOX_W, BOX_H }, { 260, 68 }, { 220, 64 } };
    outline_arrange(h, SLOTS, alts, 2, SIZES, 3, out);
    memcpy(cache, out, sizeof(cache));
    cached_for = h;
    cached_w = VIEW_WIDTH;
    cached_h = VIEW_HEIGHT;
}

/* ---- choosing what goes in a slot ---- */

enum { OPT_WIELD, OPT_WEAR, OPT_JEWEL, OPT_TAKE_OFF };
#define OPT_MAX (WEAPON_COUNT + ARMOR_COUNT + JEWEL_COUNT + 2)
static int chooser_open = 0, chooser_sel = 0, opt_count = 0;
static int opt_kind[OPT_MAX], opt_item[OPT_MAX];
static char opt_label[OPT_MAX][112];
static Icon opt_icon[OPT_MAX];

static const char* const SHAPES[] = { "jab", "sweep", "shot" };

static void build_chooser(void) {
    opt_count = 0;
    switch (selected) {
        case SLOT_WEAPON:
            for (int w = 0; w < WEAPON_COUNT && opt_count < OPT_MAX; w++) {
                if (w == WEAPON_CLAWS || !gear_owns_weapon((Weapon)w)) continue;
                const WeaponDef* d = weapon_def((Weapon)w);
                opt_kind[opt_count] = OPT_WIELD;
                opt_item[opt_count] = w;
                opt_icon[opt_count] = icon_for_weapon(w);
                snprintf(opt_label[opt_count++], 112, "%-18s %-6s %2d-%-2d %s", d->name, SHAPES[d->shape],
                         d->damage_min, d->damage_max, (int)gear_weapon() == w ? " wielded" : "");
            }
            break;
        case SLOT_ARMOR:
            for (int a = 0; a < ARMOR_COUNT && opt_count < OPT_MAX; a++) {
                if (a != ARMOR_NONE && !gear_owns_armor((Armor)a)) continue;
                const ArmorDef* d = armor_def((Armor)a);
                opt_kind[opt_count] = OPT_WEAR;
                opt_item[opt_count] = a;
                opt_icon[opt_count] = icon_for_armor(a);
                if (a == ARMOR_NONE)
                    snprintf(opt_label[opt_count++], 112, "%-18s %-6s     %s", "No armor", "",
                             (int)gear_armor() == a ? " worn" : "");
                else
                    snprintf(opt_label[opt_count++], 112, "%-18s %-6s +%-3d %s", d->name,
                             d->heavy ? "heavy" : "light", d->protection, (int)gear_armor() == a ? " worn" : "");
            }
            break;
        default: {
            int slot = selected - SLOT_JEWEL_1;
            if (gear_jewel(slot) != JEWEL_COUNT) {
                opt_kind[opt_count] = OPT_TAKE_OFF;
                opt_icon[opt_count] = ICON_CHEST;
                snprintf(opt_label[opt_count++], 112, "Take off the %s", jewel_def(gear_jewel(slot))->name);
            }
            for (int j = 0; j < JEWEL_COUNT && opt_count < OPT_MAX; j++) {
                if (!gear_owns_jewel((Jewel)j) || gear_jewel(slot) == (Jewel)j) continue;
                char gifts[64];
                gear_jewel_describe((Jewel)j, gifts, sizeof(gifts));
                opt_kind[opt_count] = OPT_JEWEL;
                opt_item[opt_count] = j;
                opt_icon[opt_count] = icon_for_jewel(j);
                snprintf(opt_label[opt_count++], 112, "%-20s %-22s%s", jewel_def((Jewel)j)->name, gifts,
                         gear_wearing_jewel((Jewel)j) ? " worn, moves" : "");
            }
            break;
        }
    }
    if (chooser_sel >= opt_count) chooser_sel = opt_count ? opt_count - 1 : 0;
}

static void choose(int* changed) {
    int item = opt_item[chooser_sel], slot = selected - SLOT_JEWEL_1;
    switch (opt_kind[chooser_sel]) {
        case OPT_WIELD:
            gear_equip_weapon((Weapon)item);
            say("Wielded.");
            break;
        case OPT_WEAR:
            gear_equip_armor((Armor)item);
            say(item == ARMOR_NONE ? "Armor off." : "Armor on.");
            break;
        case OPT_JEWEL:
            gear_wear_jewel((Jewel)item, slot);
            say("Put on.");
            break;
        case OPT_TAKE_OFF:
            gear_take_off_jewel(slot);
            say("Taken off.");
            break;
    }
    *changed = 1;
    chooser_open = 0;
}

/* ---- input ---- */

void outfit_open(void) {
    selected = 0;
    chooser_open = 0;
    has_message = 0;
}

int outfit_update(const InputState* input, int* changed) {
    *changed = 0;
    if (chooser_open) {
        build_chooser();
        if (input->menu_cancel) { chooser_open = 0; return 1; }
        if (opt_count == 0) { if (input->menu_confirm) chooser_open = 0; return 1; }
        if (input->menu_up)   chooser_sel = (chooser_sel - 1 + opt_count) % opt_count;
        if (input->menu_down) chooser_sel = (chooser_sel + 1) % opt_count;
        if (input->menu_confirm) choose(changed);
        return 1;
    }
    if (input->menu_cancel) return 0;
    if (input->menu_jump > 0 && input->menu_jump - 1 < SLOTS) selected = input->menu_jump - 1;
    SDL_Rect boxes[SLOTS];
    layout(boxes);
    if (input->menu_up)    selected = outline_step(boxes, SLOTS, selected, 0, -1);
    if (input->menu_down)  selected = outline_step(boxes, SLOTS, selected, 0, 1);
    if (input->menu_left)  selected = outline_step(boxes, SLOTS, selected, -1, 0);
    if (input->menu_right) selected = outline_step(boxes, SLOTS, selected, 1, 0);
    if (input->menu_confirm) {
        chooser_open = 1;
        chooser_sel = 0;
        build_chooser();
    }
    return 1;
}

/* ---- drawing ---- */

static TTF_Font* font_sized(int size) {
    static TTF_Font* fonts[2];
    static int tried[2];
    int k = size > 18;
    if (!tried[k]) { tried[k] = 1; fonts[k] = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", size); }
    return fonts[k];
}

static int width_of(TTF_Font* font, const char* text) {
    int w = 0, h = 0;
    if (font) TTF_SizeText(font, text, &w, &h);
    return w;
}

static const char* const CAPTIONS[SLOTS] = { "WEAPON", "ARMOR", "JEWELRY 1", "JEWELRY 2" };

// What is in a slot: its name, icon, and a few words on what it does.
static int slot_contents(int s, char* name, size_t name_size, char* note, size_t note_size, Icon* icon) {
    note[0] = '\0';
    switch (s) {
        case SLOT_WEAPON: {
            const WeaponDef* d = weapon_def(gear_weapon());
            snprintf(name, name_size, "%s", d->name);
            snprintf(note, note_size, "%s %d-%d", SHAPES[d->shape], d->damage_min, d->damage_max);
            *icon = icon_for_weapon(gear_weapon());
            return 1;
        }
        case SLOT_ARMOR: {
            if (gear_armor() == ARMOR_NONE) return 0;
            const ArmorDef* d = armor_def(gear_armor());
            snprintf(name, name_size, "%s", d->name);
            snprintf(note, note_size, "%s +%d", d->heavy ? "heavy" : "light", d->protection);
            *icon = icon_for_armor(gear_armor());
            return 1;
        }
        default: {
            Jewel j = gear_jewel(s - SLOT_JEWEL_1);
            if (j == JEWEL_COUNT) return 0;
            snprintf(name, name_size, "%s", jewel_def(j)->name);
            gear_jewel_describe(j, note, (int)note_size);
            *icon = icon_for_jewel(j);
            return 1;
        }
    }
}

static void draw_box(SDL_Renderer* r, TTF_Font* big, int s, SDL_Rect box) {
    TTF_Font* small = font_sized(17);
    TTF_Font* font = font_sized(20) ? font_sized(20) : big;
    if (box.w < BOX_W && small) font = small;   // a box made smaller to fit
    if (!small) small = font;
    char name[48], note[64];
    Icon icon = ICON_NONE;
    int full = slot_contents(s, name, sizeof(name), note, sizeof(note), &icon);

    skin_panel(r, box, SKIN_CARD, full ? 235 : 170);
    if (s == selected) skin_chosen_edge(r, box);
    int x = box.x + 14, y = box.y + 11;
    draw_text(r, small, CAPTIONS[s], x, y, DIM, 0);
    // What it does, small, on the caption's line at the right.
    if (note[0]) {
        int nw = width_of(small, note);
        if (nw > box.w - 28 - width_of(small, CAPTIONS[s]) - 12) {
            // Too long beside the caption: just as much as fits.
            char cut[64];
            snprintf(cut, sizeof(cut), "%s", note);
            int room = box.w - 40 - width_of(small, CAPTIONS[s]);
            for (int n = (int)strlen(cut); n > 0 && width_of(small, cut) > room; n--) cut[n - 1] = '\0';
            draw_text(r, small, cut, box.x + box.w - 14 - width_of(small, cut), y, GOLD, 0);
        } else {
            draw_text(r, small, note, box.x + box.w - 14 - nw, y, GOLD, 0);
        }
    }
    int ly = y + TTF_FontHeight(small) + 6;
    if (!full) { draw_text(r, font, s == SLOT_ARMOR ? "no armor" : "empty", x, ly, DIM, 0); return; }
    int size = TTF_FontHeight(font);
    skin_icon(r, icon, x, ly, size, WHITE);
    draw_text(r, font, name, x + size + 8, ly, WHITE, 0);
}

static void draw_figure(SDL_Renderer* r, Uint32 now) {
    SDL_Texture* art = NULL;
    const HullShape* h = figure(r, &art);
    outline_draw_shape(r, h, now);
    if (!h || !art) return;
    // Your own art, faintly, inside the glass.
    float scale = outline_scale(h), ox, oy;
    outline_origin(h, &ox, &oy);
    SDL_FRect dst = { ox - h->fw * scale / 2, oy - h->fh * scale / 2, h->fw * scale, h->fh * scale };
    SDL_SetTextureBlendMode(art, SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(art, 150, 190, 200);
    SDL_SetTextureAlphaMod(art, 80);
    SDL_RenderCopyF(r, art, NULL, &dst);
    SDL_SetTextureColorMod(art, 255, 255, 255);
    SDL_SetTextureAlphaMod(art, 255);
}

// What you carry that is not for wearing, down the right side.
static void draw_carried(SDL_Renderer* r, TTF_Font* font) {
    TTF_Font* small = font_sized(17) ? font_sized(17) : font;
    int x = VIEW_WIDTH - 470, y = 40;
    draw_text(r, font, "CARRIED", x, y, TEAL, 0);
    y += TTF_FontHeight(font) + 10;
    int carried[16], n = artifact_carried(carried, 16), shown = 0;
    for (int i = 0; i < n; i++) {
        if (artifact_is_gear(carried[i])) continue;
        const ArtifactDef* d = artifact_def(carried[i]);
        int size = TTF_FontHeight(small);
        skin_icon(r, icon_for_artifact(carried[i]), x, y, size, GOLD);
        char line[80];
        snprintf(line, sizeof(line), "%s  ~%d cr", d->name, d->value);
        draw_text(r, small, line, x + size + 8, y, WHITE, 0);
        y += size + 8;
        shown++;
    }
    if (!shown) { draw_text(r, small, "No artifacts.", x, y, DIM, 0); y += TTF_FontHeight(small) + 8; }

    y += 14;
    draw_text(r, font, "POCKETS", x, y, TEAL, 0);
    y += TTF_FontHeight(font) + 10;
    if (food_carried_total() == 0) { draw_text(r, small, "No food or drink.", x, y, DIM, 0); return; }
    for (int f = 0; f < FOOD_COUNT; f++) {
        if (!food_carried((Food)f)) continue;
        char line[64];
        snprintf(line, sizeof(line), "%d  %s", food_carried((Food)f), food_def((Food)f)->name);
        draw_text(r, small, line, x, y, WHITE, 0);
        y += TTF_FontHeight(small) + 6;
    }
}

void outfit_draw(SDL_Renderer* r, TTF_Font* font) {
    Uint32 now = SDL_GetTicks();
    outline_draw_backdrop(r);
    draw_figure(r, now);

    SDL_Rect boxes[SLOTS];
    layout(boxes);
    tap_group(selected, TAP_FREE, 1, 0);
    for (int s = 0; s < SLOTS; s++) {
        draw_box(r, font, s, boxes[s]);
        tap_item(boxes[s], s);
    }

    // Who you are, and what it all adds up to.
    TTF_Font* small = font_sized(17) ? font_sized(17) : font;
    draw_text(r, font, world.player.name[0] ? world.player.name : "OUTFIT", 40, 28, TEAL, 0);
    char line[96];
    snprintf(line, sizeof(line), "Protection %d   Move %d", gear_protection(), gear_move_range());
    draw_text(r, font, line, 40, 64, WHITE, 0);
    snprintf(line, sizeof(line), "Health %d   Psi %d   Fatigue %d", stat_health_max(), stat_psi_max(),
             stat_fatigue_max());
    draw_text(r, small, line, 40, 104, DIM, 0);
    // A narrow view (split screen) has no room for it beside you; the
    // inventory's tabs list the same things.
    if (!ui_narrow()) draw_carried(r, font);
    draw_text(r, small, "Enter  change     Esc  back", 40, VIEW_HEIGHT - 70, DIM, 0);

    if (chooser_open) {
        const char* rows[OPT_MAX];
        for (int i = 0; i < opt_count; i++) rows[i] = opt_label[i];
        static const char* const HINTS[SLOTS] = {
            "Every weapon of a kind attacks the same way.",
            "Heavy armor slows you until you are used to it.",
            "Two pieces of jewelry at once.", "Two pieces of jewelry at once.",
        };
        const char* intro[1] = { HINTS[selected] };
        if (opt_count == 0) {
            static const char* none = "You have nothing else to put here.";
            Icon no_icon = ICON_NONE;
            draw_list_screen_icons(r, font, CAPTIONS[selected], intro, 1, &none, &no_icon, 1, -1, "Esc  back");
        } else {
            draw_list_screen_icons(r, font, CAPTIONS[selected], intro, 1, rows, opt_icon, opt_count,
                                   chooser_sel, "Esc  back");
        }
    }
}

/* Split screen: one player's outfit screen and its chooser (session.h). */
SESSION_STATE(outfit,
    SESSION_VAR(selected) SESSION_VAR(message) SESSION_VAR(has_message) SESSION_VAR(chooser_open)
    SESSION_VAR(chooser_sel) SESSION_VAR(opt_count) SESSION_VAR(opt_kind) SESSION_VAR(opt_item)
    SESSION_VAR(opt_label) SESSION_VAR(opt_icon))
