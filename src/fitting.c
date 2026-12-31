#include "session.h"
#include "fitting.h"
#include "ship.h"
#include "hangar.h"
#include "skin.h"
#include "sprite.h"
#include "tap.h"
#include "ui.h"
#include "camera.h"
#include "hull_shape.h"
#include "outline_view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define BOX_W 290
#define BOX_H 74
#define SLOTS_MAX (SLOT_CORE_COUNT + HARDPOINT_MAX + AUX_SLOT_MAX + 1)   // + the turret's mount

static const SDL_Color TEAL  = { 220, 232, 255, 255 };   // SKIN_ACCENT's blue-white, as was its teal
static const SDL_Color WHITE = { 235, 240, 245, 255 };
static const SDL_Color DIM   = { 120, 135, 145, 255 };
static const SDL_Color OFF   = { 230, 130, 110, 255 };
static const SDL_Color AMBER = { 240, 200, 80, 255 };

static int selected = 0;
static char message[96];
static int has_message = 0;

/* ---- where the boxes go ---- */

typedef struct {
    SDL_Rect box;
} Place;

/* Each box inside the hull, near where its part sits: the core in the
   middle, thrusters at the stern, the guns on the nose (in pairs, or stacked
   down a narrow nose), the auxiliaries in two columns down the flanks.
   Worked out once per hull class. */
static void layout(const Ship* ship, Place out[]) {
    static Place cache[SHIP_LOOK_COUNT][SLOTS_MAX];
    static int cached[SHIP_LOOK_COUNT];
    static int cached_w = 0, cached_h = 0;   // the view they were made for (split screen)
    if (cached_w != VIEW_WIDTH || cached_h != VIEW_HEIGHT) {
        memset(cached, 0, sizeof(cached));
        cached_w = VIEW_WIDTH;
        cached_h = VIEW_HEIGHT;
    }
    int cls = ship_look_of(ship);   // the boxes go round the hull's own shape
    int n = ship_slot_count(ship);
    if (cached[cls] == n) { memcpy(out, cache[cls], sizeof(Place) * (size_t)n); return; }

    int hp = ship->hardpoint_count, rows = (ship->aux_slot_count + 1) / 2;
    OutlineTarget paired[SLOTS_MAX], stacked[SLOTS_MAX];
    for (int s = 0; s < n; s++) {
        int i = ship_slot_index(ship, s);
        OutlineTarget t = { 0.5f, 0.5f }, u = t;
        switch (ship_slot_class(ship, s)) {
            case SLOT_POWER:    break;
            case SLOT_THRUSTER: t.v = u.v = 0.9f; break;
            case SLOT_COMPUTER: t.v = u.v = 0.72f; break;   // between the core and the stern
            case SLOT_TURRET:   t.v = u.v = 0.28f + 0.14f * i; break;   // on the spine, behind the guns
            case SLOT_HARDPOINT:
                u = (OutlineTarget){ 0.5f, 0.08f + 0.08f * i };
                t = hp == 1 ? u : (OutlineTarget){ (i & 1) ? 0.66f : 0.34f, 0.10f + 0.09f * (i / 2) };
                break;
            default:
                t.u = u.u = (i & 1) ? 0.72f : 0.28f;
                t.v = u.v = rows <= 1 ? 0.55f : 0.36f + 0.46f * (i / 2) / (float)(rows - 1);
                break;
        }
        paired[s] = t;
        stacked[s] = u;
    }
    const OutlineTarget* alts[2] = { paired, stacked };
    static const int SIZES[2][2] = { { BOX_W, BOX_H }, { 256, 68 } };
    SDL_Rect boxes[SLOTS_MAX];
    outline_arrange(hull_shape(NULL, cls), n, alts, 2, SIZES, 2, boxes);
    for (int s = 0; s < n; s++) out[s].box = boxes[s];
    memcpy(cache[cls], out, sizeof(Place) * (size_t)n);
    cached[cls] = n;
}

/* ---- choosing what goes in a slot ---- */

enum { OPT_TOGGLE, OPT_REMOVE, OPT_FIT };
#define OPT_MAX (2 + STORAGE_MAX)
static int chooser_open = 0, chooser_sel = 0, opt_count = 0;
static int opt_kind[OPT_MAX], opt_stored[OPT_MAX];
static char opt_label[OPT_MAX][72];
static Icon opt_icon[OPT_MAX];

static void say(const char* text) {
    snprintf(message, sizeof(message), "%s", text);
    has_message = 1;
}

const char* fitting_message(void) {
    if (!has_message) return NULL;
    has_message = 0;
    return message;
}

static int power_free(const Ship* ship) {
    return ship_power_supply_of(ship) - ship_power_draw_of(ship);
}

static void build_chooser(void) {
    Ship* ship = ship_get();
    PartSpec here = ship_slot_part(ship, selected);
    const Fitted* f = ship_slot(ship, selected);
    opt_count = 0;

    if (here.type && selected != 0) {
        int draw = part_power_draw(here);
        opt_kind[opt_count] = OPT_TOGGLE;
        opt_icon[opt_count] = ICON_LIGHTNING;
        if (f->on) snprintf(opt_label[opt_count++], 72, "Switch off      frees %d kW", draw);
        else       snprintf(opt_label[opt_count++], 72, "Switch on       needs %d kW, %d free",
                            draw, power_free(ship));
    }
    if (here.type) {
        opt_kind[opt_count] = OPT_REMOVE;
        opt_icon[opt_count] = ICON_CHEST;
        snprintf(opt_label[opt_count++], 72, "Take it off, into storage");
    }
    // Each spare that fits, once however many there are.
    for (int i = 0; i < ship_storage_count() && opt_count < OPT_MAX; i++) {
        PartSpec p = *ship_storage_get(i);
        if (!ship_part_fits(ship, selected, p)) continue;
        int seen = 0;
        for (int j = 0; j < i; j++) {
            const PartSpec* q = ship_storage_get(j);
            if (q->cls == p.cls && q->type == p.type && q->size == p.size) { seen = 1; break; }
        }
        if (seen) continue;
        opt_kind[opt_count] = OPT_FIT;
        opt_stored[opt_count] = i;
        opt_icon[opt_count] = hangar_part_icon(p);
        char power[24];
        if (p.cls == SLOT_POWER) snprintf(power, sizeof(power), "gives %d kW", part_power_supply(p));
        else                     snprintf(power, sizeof(power), "%d kW", part_power_draw(p));
        int count = ship_storage_has(p);
        snprintf(opt_label[opt_count++], 72, "Fit %-20s %-12s%s", part_name(p), power,
                 count > 1 ? (count > 9 ? "x9+" : (char[]){ 'x', (char)('0' + count), 0 }) : "");
    }
    if (chooser_sel >= opt_count) chooser_sel = opt_count ? opt_count - 1 : 0;
}

static void choose(int* changed) {
    Ship* ship = ship_get();
    switch (opt_kind[chooser_sel]) {
        case OPT_TOGGLE: {
            int was_on = ship_slot(ship, selected)->on;
            if (ship_toggle(ship, selected)) { *changed = 1; say(was_on ? "Switched off." : "Switched on."); }
            else say("Not enough power: switch something else off first.");
            break;
        }
        case OPT_REMOVE:
            if (ship_unfit(ship, selected)) { *changed = 1; say("Taken off and put in storage."); }
            else say("Storage is full.");
            break;
        case OPT_FIT: {
            int result = ship_fit(ship, selected, opt_stored[chooser_sel]);
            if (result) *changed = 1;
            if (result == 1)      say("Fitted and switched on.");
            else if (result == 2) say("Fitted, but switched off: not enough power.");
            else                  say("That doesn't fit here.");
            break;
        }
    }
    chooser_open = 0;
}

/* ---- moving between boxes ---- */

static int step(const Ship* ship, int dx, int dy) {
    Place places[SLOTS_MAX];
    SDL_Rect boxes[SLOTS_MAX];
    layout(ship, places);
    int n = ship_slot_count(ship);
    for (int s = 0; s < n; s++) boxes[s] = places[s].box;
    return outline_step(boxes, n, selected, dx, dy);
}

void fitting_open(void) {
    selected = 0;
    chooser_open = 0;
    has_message = 0;
}

int fitting_update(const InputState* input, int* changed) {
    *changed = 0;
    Ship* ship = ship_get();
    if (!ship_is_owned()) return 0;
    int n = ship_slot_count(ship);
    if (selected >= n) selected = 0;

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
    if (input->menu_jump > 0 && input->menu_jump - 1 < n) selected = input->menu_jump - 1;
    if (input->menu_up)    selected = step(ship, 0, -1);
    if (input->menu_down)  selected = step(ship, 0, 1);
    if (input->menu_left)  selected = step(ship, -1, 0);
    if (input->menu_right) selected = step(ship, 1, 0);
    if (input->menu_confirm) {
        chooser_open = 1;
        chooser_sel = 0;
        build_chooser();
    }
    return 1;
}

/* ---- drawing ---- */

static TTF_Font* small_font(void) {
    static TTF_Font* small = NULL;
    static int tried = 0;
    if (!tried) { tried = 1; small = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", 17); }
    return small;
}

static int width_of(TTF_Font* font, const char* text) {
    int w = 0, h = 0;
    if (font) TTF_SizeText(font, text, &w, &h);
    return w;
}

static TTF_Font* name_font(void) {
    static TTF_Font* mid = NULL;
    static int tried = 0;
    if (!tried) { tried = 1; mid = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", 20); }
    return mid;
}

static void draw_hull(SDL_Renderer* r, const Ship* ship, Uint32 now) {
    const HullShape* h = hull_shape(r, ship_look_of(ship));
    const SpriteSheet* hull = ship_look_hull(ship_look_of(ship));
    outline_draw_shape(r, h, now);
    // The hull's own art, faintly, inside the glass.
    float hx, hy;
    outline_origin(h, &hx, &hy);
    SDL_Texture* art = hull->path ? sprite_load(r, hull->path) : NULL;
    if (art)
        sprite_draw_frame(r, art, hull->frame_w, hull->frame_h, 0, hx, hy,
                          outline_scale(h), -1.5707963f, (SDL_Color){ 140, 190, 200, 70 });
}

static void slot_caption(const Ship* ship, int s, char* out, size_t size) {
    int i = ship_slot_index(ship, s);
    switch (ship_slot_class(ship, s)) {
        case SLOT_POWER:     snprintf(out, size, "POWER SYSTEM"); break;
        case SLOT_THRUSTER:  snprintf(out, size, "THRUSTERS");    break;
        case SLOT_COMPUTER:  snprintf(out, size, "FLIGHT COMPUTER"); break;
        case SLOT_HARDPOINT: snprintf(out, size, "HARDPOINT %d  %s", i + 1, hangar_hardpoint_control(i)); break;
        case SLOT_TURRET:    snprintf(out, size, "TURRET %d MOUNT", i + 1); break;
        default:             snprintf(out, size, "AUXILIARY %d", i + 1); break;
    }
}

static void draw_box(SDL_Renderer* r, TTF_Font* big, const Ship* ship, int s, const Place* p) {
    TTF_Font* small = small_font();
    TTF_Font* font = name_font() ? name_font() : big;
    if (p->box.w < BOX_W && small) font = small;   // a box made smaller to fit the hull
    PartSpec part = ship_slot_part(ship, s);
    const Fitted* f = ship_slot((Ship*)ship, s);
    int empty = part.type == 0;

    skin_panel(r, p->box, SKIN_CARD, empty ? 170 : 235);
    if (s == selected) skin_chosen_edge(r, p->box);

    int x = p->box.x + 14, y = p->box.y + 11;
    char caption[40];
    slot_caption(ship, s, caption, sizeof(caption));
    draw_text(r, small ? small : font, caption, x, y, DIM, 0);

    // The slot's size, as a badge in the corner.
    char badge[8];
    snprintf(badge, sizeof(badge), "%c", size_letter(ship_slot_size(ship, s)));
    TTF_Font* bf = small ? small : font;
    int bw = width_of(bf, badge);
    SDL_Rect pill = { p->box.x + p->box.w - bw - 26, y - 2, bw + 14, TTF_FontHeight(bf) + 4 };
    SDL_SetRenderDrawColor(r, 120, 240, 220, 60);
    SDL_RenderFillRect(r, &pill);
    draw_text(r, bf, badge, pill.x + 7, y, TEAL, 0);

    int ly = y + (small ? TTF_FontHeight(small) : TTF_FontHeight(font)) + 6;
    if (empty) {
        draw_text(r, font, "empty", x, ly, DIM, 0);
        return;
    }
    SDL_Color c = (f->on || s == 0) ? WHITE : OFF;
    int icon = TTF_FontHeight(font);
    skin_icon(r, hangar_part_icon(part), x, ly, icon, c);
    draw_text(r, font, part_name(part), x + icon + 8, ly, c, 0);

    char power[16];
    if (s == 0)      snprintf(power, sizeof(power), "+%d", part_power_supply(part));
    else if (!f->on) snprintf(power, sizeof(power), "OFF");
    else             snprintf(power, sizeof(power), "%dkW", part_power_draw(part));
    draw_text(r, font, power, p->box.x + p->box.w - 12 - width_of(font, power), ly,
              s == 0 ? AMBER : c, 0);
}

void fitting_draw(SDL_Renderer* r, TTF_Font* font) {
    const Ship* ship = ship_get();
    if (!ship_is_owned()) return;
    Uint32 now = SDL_GetTicks();

    outline_draw_backdrop(r);

    draw_hull(r, ship, now);

    Place places[SLOTS_MAX];
    layout(ship, places);
    int n = ship_slot_count(ship);

    tap_group(selected, TAP_FREE, 1, 0);
    for (int s = 0; s < n; s++) {
        draw_box(r, font, ship, s, &places[s]);
        tap_item(places[s].box, s);
    }

    // The title and the power budget.
    char title[64];
    snprintf(title, sizeof(title), "FITTING  -  %s", ship_fleet_name(ship_fleet_active()));
    draw_text(r, font, title, 40, 28, TEAL, 0);
    int supply = ship_power_supply_of(ship), draw = ship_power_draw_of(ship);
    char power[48];
    snprintf(power, sizeof(power), "POWER  %d / %d kW", draw, supply);
    int free_kw = supply - draw;
    draw_text(r, font, power, 40, 64, free_kw < 2 ? AMBER : WHITE, 0);
    SDL_Rect bar = { 40, 98, 400, 16 };
    skin_bar(r, bar, supply > 0 ? (float)draw / supply : 1.0f,
             free_kw < 2 ? AMBER : (SDL_Color){ 120, 240, 150, 255 });
    char spare[48];
    snprintf(spare, sizeof(spare), "%d spare part%s in storage", ship_storage_count(),
             ship_storage_count() == 1 ? "" : "s");
    TTF_Font* small = small_font();
    draw_text(r, small ? small : font, spare, 40, 124, DIM, 0);

    const char* problem = ship_flight_problem();
    if (problem) draw_text(r, font, problem, 40, VIEW_HEIGHT - 120, OFF, 0);
    draw_text(r, small ? small : font, "Enter  fit / switch     Esc  back", 40, VIEW_HEIGHT - 70, DIM, 0);

    if (chooser_open) {
        char head[48];
        slot_caption(ship, selected, head, sizeof(head));
        char sized[64];
        snprintf(sized, sizeof(sized), "%s  (%c)", head, size_letter(ship_slot_size(ship, selected)));
        const char* rows[OPT_MAX];
        for (int i = 0; i < opt_count; i++) rows[i] = opt_label[i];
        static char intro0[80];
        PartSpec here = ship_slot_part(ship, selected);
        snprintf(intro0, sizeof(intro0), "Fitted: %s", here.type ? part_name(here) : "nothing");
        const char* intro[2] = { intro0, "Takes a part its size or smaller." };
        if (opt_count == 0) {
            static const char* none = "No spare part in storage fits here.";
            Icon no_icon = ICON_NONE;
            draw_list_screen_icons(r, font, sized, intro, 2, &none, &no_icon, 1, -1, "Esc  back");
        } else {
            draw_list_screen_icons(r, font, sized, intro, 2, rows, opt_icon, opt_count, chooser_sel, "Esc  back");
        }
    }
}

/* Split screen: one player's fitting screen and its chooser (session.h). */
SESSION_STATE(fitting,
    SESSION_VAR(selected) SESSION_VAR(message) SESSION_VAR(has_message) SESSION_VAR(chooser_open)
    SESSION_VAR(chooser_sel) SESSION_VAR(opt_count) SESSION_VAR(opt_kind) SESSION_VAR(opt_stored)
    SESSION_VAR(opt_label) SESSION_VAR(opt_icon))
