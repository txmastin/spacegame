#include "session.h"
#include "display.h"
#include "home_view.h"
#include "home.h"
#include "station_map.h"
#include "station_draw.h"
#include "deck_art.h"
#include "decor.h"
#include "camera.h"
#include "geo.h"
#include "ui.h"
#include "credits.h"
#include "ship.h"
#include "world.h"
#include "session.h"
#include "pad_mouse.h"
#include "input.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The decorator a home's catalog opens: decorate mode's hands, kept to the
   home's own walls. Pieces are picked, dragged, mirrored and sold back; the
   catalog's five pieces of the day are bought and put down straight away. */

static int is_open = 0, closing = 0;
static int home = -1, building = -1;
/* Or your own ship's inside (station_map.h), opened from the hangar: the
   whole ship is yours to arrange, all but the pilot's chair, and nothing
   may stand in the way of the helm or the airlock. */
static int ship_mode = 0;
static int player_x, player_y;
static int cam_x, cam_y;
static int mouse_x, mouse_y;

static int sel = 0, sel_layer, sel_x, sel_y;

typedef enum { HOLD_NONE, HOLD_BOUGHT, HOLD_MOVE } Hold;
static Hold hold = HOLD_NONE;
static int held_slot;                                  // HOLD_BOUGHT: which of today's pieces
static int held_layer, held_id, held_orient, held_nudge, held_kind;
static int held_from_x, held_from_y, held_from_nudge;   // HOLD_MOVE: where it was
static int held_top, held_top_orient, held_top_nudge;
static int grab_qx, grab_qy;

#define DRAG_PIXELS 8
static int pressing = 0, press_x, press_y;
static int press_again = 0;   // the press began on the piece already picked

#define PANEL_W   470
#define PANEL_TOP 112
#define CELL_H    112

static char message[168];
static Uint32 message_until = 0;

static void say(const char* text) {
    snprintf(message, sizeof(message), "%s", text);
    message_until = SDL_GetTicks() + 2800;
}

/* ---- names and kinds ---- */

static int layer_for(int id) {
    const PropDef* p = decor_prop(id);
    if (!p) return DECOR_PROP;
    switch (p->place) {
        case PLACE_WALL:  return DECOR_WALL;
        case PLACE_DECAL:
        case PLACE_AIR:   return DECOR_DECAL;
        case PLACE_TOP:   return DECOR_TOP;
        default:          return DECOR_PROP;
    }
}

static int kind_for(int id) {
    const PropDef* p = decor_prop(id);
    if (!p || layer_for(id) != DECOR_PROP) return TILE_CRATE;
    if (!strncmp(p->name, "bed_", 4) && strcmp(p->name, "bed_double")) return TILE_BED;
    if (!strcmp(p->name, "table_round_small")) return TILE_TABLE;
    return TILE_CRATE;
}

// "bed_blue" as "Blue bed"; the catalog as itself.
static void nice_name(int id, int kind, char* out, size_t size) {
    if (home_piece_is_catalog(id)) { snprintf(out, size, "Catalog"); return; }
    const PropDef* p = decor_prop(id);
    static const char* const NAMES[][2] = {
        { "crate_small", "Small chest" }, { "table_round_small", "Small round table" },
        { "viewport_stars", "Window" }, { "rug_round", "Round rug" }, { "bed_double", "Double bed" },
        { "bunk_stack", "Bunk beds" }, { "arcade_on", "Arcade machine" }, { "arcade", "Arcade machine (off)" },
        { "coffee_brew", "Coffee machine, brewing" }, { "space_cat", "Space cat" }, { "space_cat_sleep", "Space cat, asleep" },
        { "holo_planet", "Planet hologram" }, { "hydro_tank_live", "Hydroponic tank" }, { "sprout_bloom", "Blooming sprout" },
        { "wall_screen_map", "Wall map" }, { "radar_wall", "Radar screen" }, { "plant_alien_tree", "Alien tree" },
        { "lamp_floor", "Floor lamp" }, { "water_cooler", "Water cooler" }, { "food_dispenser", "Food dispenser" },
        { "suit_locker", "Suit locker" }, { "desk_terminal", "Desk terminal" }, { "beaker_set", "Beakers" },
    };
    for (size_t i = 0; p && i < sizeof(NAMES) / sizeof(NAMES[0]); i++)
        if (!strcmp(p->name, NAMES[i][0])) { snprintf(out, size, "%s", NAMES[i][1]); return; }
    if (!p) {
        snprintf(out, size, "%s", kind == TILE_TABLE ? "Table" : kind == TILE_BED ? "Bed" : kind == TILE_PLANTER ? "Planter" : "Crate");
        return;
    }
    static const char* const COLOURS[] = { "amber", "blue", "green", "red", "violet", "grey", "orange" };
    char words[48];
    snprintf(words, sizeof(words), "%s", p->name);
    for (char* c = words; *c; c++) if (*c == '_') *c = ' ';
    char* last = strrchr(words, ' ');
    for (size_t i = 0; last && i < sizeof(COLOURS) / sizeof(COLOURS[0]); i++)
        if (!strcmp(last + 1, COLOURS[i])) {
            *last = '\0';
            snprintf(out, size, "%s %.30s", COLOURS[i], words);
            out[0] = (char)toupper((unsigned char)out[0]);
            return;
        }
    snprintf(out, size, "%s", words);
    out[0] = (char)toupper((unsigned char)out[0]);
}

// A standing piece's id, giving the dice's own furniture the one it is drawn with.
static int own_id(int layer, int id, int x, int y) {
    if (layer != DECOR_PROP || id != 0 || station_map_kind(x, y) == TILE_CRATE) return id;
    int dice = deck_art_dice_piece(x, y);
    return dice ? dice : id;
}

/* ---- the mouse on the deck ---- */

static int tile_of_mouse(int* tx, int* ty) {
    int wx = mouse_x + cam_x, wy = mouse_y + cam_y;
    *tx = wx >= 0 ? wx / TILE_SCREEN : -1;
    *ty = wy >= 0 ? wy / TILE_SCREEN : -1;
    return *tx >= 0 && *ty >= 0 && *tx < station_map_width() && *ty < station_map_height();
}

static void split_quarters(int q, int* tile, int* off) {
    int t = q + 2;
    *tile = (t >= 0 ? t : t - 3) / 4;
    *off = q - *tile * 4;
}

static int held_anchor(int* ax, int* ay, int* nudge) {
    int tx, ty, nx, ny;
    if (!tile_of_mouse(&tx, &ty)) return 0;
    int wx = mouse_x + cam_x, wy = mouse_y + cam_y;
    int qx = wx / (TILE_SCREEN / 4), qy = wy / (TILE_SCREEN / 4);
    int whole = (SDL_GetModState() & KMOD_ALT) != 0;
    if (held_layer == DECOR_WALL) {
        split_quarters(qx - 2, ax, &nx);
        *ay = ty;
        if (station_map_face_row(*ax, ty) == 2) (*ay)--;
        else if (station_map_face_row(*ax, ty) == 0 && station_map_face_row(*ax, ty + 1) == 1) (*ay)++;
        *nudge = whole ? 0 : NUDGE_PACK(nx, 0);
        return 1;
    }
    split_quarters(qx - grab_qx, ax, &nx);
    split_quarters(qy - grab_qy, ay, &ny);
    *nudge = whole ? 0 : NUDGE_PACK(nx, ny);
    return 1;
}

static int over_panel(void) {
    return mouse_x >= VIEW_WIDTH - PANEL_W && mouse_y >= PANEL_TOP && mouse_y < VIEW_HEIGHT - 96;
}

static SDL_Rect cell_rect(int slot) {
    return (SDL_Rect){ VIEW_WIDTH - PANEL_W + 16, PANEL_TOP + 64 + slot * CELL_H, PANEL_W - 32, CELL_H - 10 };
}

static int cell_under_mouse(void) {
    for (int i = 0; i < HOME_STOCK; i++) {
        SDL_Rect c = cell_rect(i);
        if (mouse_x >= c.x && mouse_x < c.x + c.w && mouse_y >= c.y && mouse_y < c.y + c.h) return i;
    }
    return -1;
}

/* ---- what may go where ---- */

/* 0 no, 1 yes; `why` says what is wrong. Inside the home's walls, never on
   you, and never in the way of the door or the deck beyond. */
static int fits_here(int layer, int id, int orient, int nudge, int kind, int x, int y, const char** why) {
    static const char* outside = "Only inside your quarters";
    static const char* on_you = "You're standing there";
    static const char* blocks = "That would block the way";
    static const char* nope = "It doesn't fit there";
    if (ship_mode) {
        if (layer == DECOR_PROP && station_map_ship_keep_clear(x, y, decor_tiles_wide(id) > 0 ? decor_tiles_wide(id) : 1)) {
            *why = "Keep the helm and the airlock clear";
            return 0;
        }
    } else if (!station_map_piece_inside(building, layer, id, orient, x, y)) { *why = outside; return 0; }
    if (layer == DECOR_PROP && station_map_piece_covers(id, kind, nudge, x, y, player_x, player_y)) { *why = on_you; return 0; }
    int f = station_map_decor_fits(layer, id, orient, nudge, kind, x, y);
    if (f == 2) { *why = blocks; return 0; }
    if (f == 0) { *why = nope; return 0; }
    return 1;
}

typedef struct { int layer, x, y, depth; } Hit;

// The home's pieces under the mouse, frontmost first.
static int hits_under_mouse(Hit* out, int max) {
    int tx, ty, n = 0;
    if (!tile_of_mouse(&tx, &ty)) return 0;
    for (int y = ty - 2; y <= ty + 5; y++)
        for (int x = tx - 4; x <= tx + 2; x++) {
            if (!ship_mode && !station_map_property_inside(station_map_current(), building, x, y)) continue;
            for (int layer = 0; layer < DECOR_LAYERS; layer++) {
                int ax, ay, id = station_map_decor_at(x, y, layer, &ax, &ay);
                if (id < 0 || ax != x || ay != y) continue;
                // The pilot's chair is the helm: it stays.
                if (ship_mode && layer == DECOR_PROP && station_map_portal_at(x, y) >= 0) continue;
                SDL_Rect b;
                int nudge = station_map_decor_nudge(x, y, layer);
                deck_art_piece_bounds(layer, id, station_map_decor_orient(x, y, layer), nudge, x, y, cam_x, cam_y, &b);
                if (layer == DECOR_DECAL && decor_prop(id) && decor_prop(id)->place != PLACE_AIR)
                    b = (SDL_Rect){ x * TILE_SCREEN - cam_x + NUDGE_X(nudge) * TILE_SCREEN / 4,
                                    y * TILE_SCREEN - cam_y + NUDGE_Y(nudge) * TILE_SCREEN / 4, TILE_SCREEN, TILE_SCREEN };
                if (mouse_x < b.x || mouse_x >= b.x + b.w || mouse_y < b.y || mouse_y >= b.y + b.h) continue;
                if (n >= max) continue;
                int standing = layer == DECOR_PROP || layer == DECOR_TOP;
                out[n++] = (Hit){ layer, x, y, (standing ? 10000 : 0) + y * 4 + (layer == DECOR_TOP || layer == DECOR_WALL) };
            }
        }
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && out[j].depth > out[j - 1].depth; j--) {
            Hit t = out[j]; out[j] = out[j - 1]; out[j - 1] = t;
        }
    return n;
}

/* ---- changing things ---- */

// What is in it now, kept: in the home's record, or the ship's (world.h).
static void changed(void) {
    if (!ship_mode) { home_capture(home); return; }
    int slot = world.ships.active;
    const Ship* sh = ship_get();
    if (slot < 0 || slot >= FLEET_MAX || !sh) return;
    ShipDecor* d = &world.ship_decor.ship[slot];
    d->hull = (unsigned char)(sh->ship_class + 1);
    d->style = (unsigned char)sh->style;
    d->count = (short)station_map_ship_read(station_map_current(), d->pieces, SHIP_DECOR_PIECES);
}

// Room aboard for one more (what a ship's record keeps).
static int ship_has_room(void) {
    static HomePiece scratch[SHIP_DECOR_PIECES + 1];
    return station_map_ship_read(station_map_current(), scratch, SHIP_DECOR_PIECES + 1) < SHIP_DECOR_PIECES;
}

static void note_top(int layer, int x, int y) {
    int ax, ay;
    held_top = held_top_orient = held_top_nudge = 0;
    if (layer != DECOR_PROP) return;
    int top = station_map_decor_at(x, y, DECOR_TOP, &ax, &ay);
    if (top > 0) {
        held_top = top;
        held_top_orient = station_map_decor_orient(x, y, DECOR_TOP);
        held_top_nudge = station_map_decor_nudge(x, y, DECOR_TOP);
    }
}

static void pick_up(void) {
    int ax, ay, id = station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay);
    if (id < 0) return;
    int qx = (press_x + cam_x) / (TILE_SCREEN / 4), qy = (press_y + cam_y) / (TILE_SCREEN / 4);
    hold = HOLD_MOVE;
    held_from_x = sel_x;
    held_from_y = sel_y;
    held_layer = sel_layer;
    held_id = own_id(sel_layer, id, sel_x, sel_y);
    held_kind = sel_layer == DECOR_PROP ? station_map_kind(sel_x, sel_y) : 0;
    held_orient = station_map_decor_orient(sel_x, sel_y, sel_layer);
    held_nudge = held_from_nudge = station_map_decor_nudge(sel_x, sel_y, sel_layer);
    note_top(sel_layer, sel_x, sel_y);
    grab_qx = qx - (sel_x * 4 + NUDGE_X(held_nudge));
    grab_qy = qy - (sel_y * 4 + NUDGE_Y(held_nudge));
    station_map_decor_remove(sel_layer, sel_x, sel_y);
    sel = 0;
}

static int put_at(int x, int y, int nudge) {
    if (!station_map_decor_put(held_layer, held_id, held_orient, nudge, held_kind, x, y)) return 0;
    if (held_top) station_map_decor_put(DECOR_TOP, held_top, held_top_orient, held_top_nudge, 0, x, y);
    sel = 1; sel_layer = held_layer; sel_x = x; sel_y = y;
    return 1;
}

// A moved piece back where it was, as it was.
static void put_back(void) {
    if (hold == HOLD_MOVE) put_at(held_from_x, held_from_y, held_from_nudge);
    hold = HOLD_NONE;
}

// A bought piece never put down goes back to the catalog, and the money back to you.
static void refund(void) {
    if (hold != HOLD_BOUGHT) return;
    credits_add(furniture_price(held_id));
    home_stock_return(held_slot);
    hold = HOLD_NONE;
    say("Sent back to the catalog, refunded");
}

static void put_down(void) {
    int ax, ay, nudge;
    const char* why = "";
    if (over_panel() || !held_anchor(&ax, &ay, &nudge) ||
        !fits_here(held_layer, held_id, held_orient, nudge, held_kind, ax, ay, &why) || !put_at(ax, ay, nudge)) {
        if (!why[0]) why = "It doesn't fit there";
        say(why);
        if (hold == HOLD_MOVE) { put_back(); }   // a bought one stays in hand to try elsewhere
        return;
    }
    hold = HOLD_NONE;
    changed();
}

static void buy(int slot) {
    int id = home_stock(slot);
    char name[48], line[120];
    nice_name(id, kind_for(id), name, sizeof(name));
    if (home_stock_sold(slot)) { say("Bought already today. Look again tomorrow."); return; }
    if (ship_mode && !ship_has_room()) { say("The ship is full: sell something back first"); return; }
    if (!credits_spend(furniture_price(id))) {
        snprintf(line, sizeof(line), "%s costs %d cr; you have %d", name, furniture_price(id), credits_get());
        say(line);
        return;
    }
    home_stock_take(slot);
    hold = HOLD_BOUGHT;
    held_slot = slot;
    held_id = id;
    held_layer = layer_for(id);
    held_kind = kind_for(id);
    held_orient = held_nudge = 0;
    held_top = 0;
    grab_qx = held_layer == DECOR_PROP ? decor_tiles_wide(id) * 2 : 2;
    grab_qy = 2;
    sel = 0;
    snprintf(line, sizeof(line), "Bought: %s. Click inside your %s to put it down", name, ship_mode ? "ship" : "quarters");
    say(line);
}

static void mirror(void) {
    if (hold != HOLD_NONE) { held_orient ^= ORIENT_MIRROR; return; }
    int ax, ay, id = sel ? station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) : -1;
    if (id < 0) return;
    int orient = station_map_decor_orient(sel_x, sel_y, sel_layer) ^ ORIENT_MIRROR;
    if (station_map_decor_swap(sel_layer, sel_x, sel_y, id, orient)) changed();
}

static void sell(void) {
    int ax, ay, id = sel ? station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) : -1;
    if (id < 0) { say("Click a piece first"); return; }
    if (sel_layer == DECOR_TOP && home_piece_is_catalog(id)) { say("The catalog stays: it's how you arrange the place"); return; }
    int top = -1;
    if (sel_layer == DECOR_PROP) top = station_map_decor_at(sel_x, sel_y, DECOR_TOP, &ax, &ay);
    if (home_piece_is_catalog(top)) { say("Move the catalog off it first"); return; }
    int own = own_id(sel_layer, id, sel_x, sel_y);
    if (!ship_mode && sel_layer == DECOR_PROP && home_piece_is_storage(own) && home_storage_count(home) <= 1 &&
        home_chest_count(home) > 0) {
        say("Empty the chest first: this is the last place you have to keep things");
        return;
    }
    int paid = furniture_resale(own) + (top > 0 ? furniture_resale(top) : 0);
    char name[48], line[120];
    nice_name(own, sel_layer == DECOR_PROP ? station_map_kind(sel_x, sel_y) : 0, name, sizeof(name));
    station_map_decor_remove(sel_layer, sel_x, sel_y);
    credits_add(paid);
    sel = 0;
    changed();
    name[0] = (char)tolower((unsigned char)name[0]);
    snprintf(line, sizeof(line), "Sold the %s for %d cr", name, paid);
    say(line);
}

/* ---- open and shut ---- */

int home_deco_is_open(void) { return is_open; }

void home_deco_open(int h, int px, int py) {
    const Home* hm = home_get(h);
    if (!hm || !hm->owned || hm->station != station_map_current()) return;
    const Building* b = station_map_building(hm->building);
    if (!b) return;
    ship_mode = 0;
    home = h;
    building = hm->building;
    player_x = px;
    player_y = py;
    // The home in the middle of what the catalog's panel leaves.
    int mid_x = (b->x0 + b->x1 + 1) * TILE_SCREEN / 2, mid_y = (b->y0 + b->y1 + 1) * TILE_SCREEN / 2;
    cam_x = mid_x - (VIEW_WIDTH - PANEL_W) / 2;
    cam_y = mid_y - VIEW_HEIGHT / 2;
    station_draw_hold_camera(1, cam_x, cam_y);
    is_open = 1;
    closing = 0;
    sel = 0;
    hold = HOLD_NONE;
    pressing = 0;
    display_mouse_state(&mouse_x, &mouse_y);
    say("Click a piece to pick it, drag to move it; buy from the catalog on the right");
}

void home_deco_open_ship(int px, int py) {
    if (!station_map_is_ship() || station_map_current() != STATION_MAP_SHIP + session_current()) return;
    ship_mode = 1;
    home = building = -1;
    player_x = px;
    player_y = py;
    // The ship in the middle of what the panel leaves; a long one is panned along.
    cam_x = station_map_width() * TILE_SCREEN / 2 - (VIEW_WIDTH - PANEL_W) / 2;
    cam_y = player_y * TILE_SCREEN - VIEW_HEIGHT / 2;
    station_draw_hold_camera(1, cam_x, cam_y);
    is_open = 1;
    closing = 0;
    sel = 0;
    hold = HOLD_NONE;
    pressing = 0;
    display_mouse_state(&mouse_x, &mouse_y);
    say("Click a piece to pick it, drag to move it; buy from the catalog on the right");
}

static void close_deco(void) {
    put_back();
    refund();
    changed();
    is_open = 0;
    closing = 1;
    station_draw_hold_camera(0, 0, 0);
}

int home_deco_update(void) {
    if (closing) { closing = 0; return 2; }
    if (!is_open) return 0;
    // Arrows, WASD or the right stick pan along a ship too long for the view.
    static Uint32 last = 0;
    Uint32 now = SDL_GetTicks();
    float dt = (now - last) / 1000.0f;
    if (dt > 0.05f) dt = 0.05f;
    last = now;
    float vx = 0.0f, vy = 0.0f;
    const Uint8* keys = SDL_GetKeyboardState(NULL);
    if (keys[SDL_SCANCODE_LEFT]  || keys[SDL_SCANCODE_A]) vx -= 1.0f;
    if (keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D]) vx += 1.0f;
    if (keys[SDL_SCANCODE_UP]    || keys[SDL_SCANCODE_W]) vy -= 1.0f;
    if (keys[SDL_SCANCODE_DOWN]  || keys[SDL_SCANCODE_S]) vy += 1.0f;
    // A controller: the left stick is the mouse, A its button; B backs out,
    // X sells, Y mirrors, Start is done.
    static const PadMouseKeys PAD = { .b = SDLK_ESCAPE, .x = SDLK_x, .y = SDLK_m, .start = SDLK_RETURN };
    pad_mouse_update(&PAD);
    float px, py;
    pad_mouse_pan(&px, &py);
    vx += px; vy += py;
    if (ship_mode && (vx || vy)) {
        cam_x += (int)(vx * 900.0f * dt);
        cam_y += (int)(vy * 900.0f * dt);
        int max_x = station_map_width() * TILE_SCREEN - VIEW_WIDTH / 2, max_y = station_map_height() * TILE_SCREEN - VIEW_HEIGHT / 2;
        if (cam_x < -VIEW_WIDTH / 2) cam_x = -VIEW_WIDTH / 2;
        if (cam_y < -VIEW_HEIGHT / 2) cam_y = -VIEW_HEIGHT / 2;
        if (cam_x > max_x) cam_x = max_x;
        if (cam_y > max_y) cam_y = max_y;
        station_draw_hold_camera(1, cam_x, cam_y);
    }
    return 1;
}

/* ---- input ---- */

void home_deco_handle_event(const SDL_Event* e) {
    if (!is_open) return;
    switch (e->type) {
        case SDL_MOUSEMOTION:
            mouse_x = e->motion.x;
            mouse_y = e->motion.y;
            if (pressing && hold == HOLD_NONE && sel && abs(mouse_x - press_x) + abs(mouse_y - press_y) > DRAG_PIXELS) {
                pressing = 0;
                pick_up();
            }
            break;

        case SDL_MOUSEBUTTONDOWN:
            mouse_x = e->button.x;
            mouse_y = e->button.y;
            if (e->button.button == SDL_BUTTON_RIGHT) {
                if (hold == HOLD_BOUGHT) refund();
                else if (hold == HOLD_MOVE) put_back();
                else sel = 0;
                break;
            }
            if (e->button.button != SDL_BUTTON_LEFT) break;
            if (over_panel()) {
                int slot = cell_under_mouse();
                if (slot >= 0 && hold == HOLD_NONE) buy(slot);
                else if (slot >= 0) say("Put down what you're holding first");
                break;
            }
            if (hold == HOLD_BOUGHT) { put_down(); break; }
            {
                // Pressing on the piece already picked keeps it, to drag; a
                // click on it that never drags goes on to whatever is behind.
                Hit hits[16];
                int n = hits_under_mouse(hits, 16);
                if (n == 0) { sel = 0; break; }
                press_again = 0;
                for (int i = 0; i < n; i++)
                    if (sel && hits[i].layer == sel_layer && hits[i].x == sel_x && hits[i].y == sel_y) press_again = 1;
                if (!press_again) { sel = 1; sel_layer = hits[0].layer; sel_x = hits[0].x; sel_y = hits[0].y; }
                pressing = 1;
                press_x = mouse_x; press_y = mouse_y;
            }
            break;

        case SDL_MOUSEBUTTONUP:
            if (e->button.button == SDL_BUTTON_LEFT) {
                if (hold == HOLD_MOVE) {
                    put_down();
                } else if (pressing && press_again) {
                    Hit hits[16];
                    int n = hits_under_mouse(hits, 16);
                    for (int i = 0; i < n; i++)
                        if (hits[i].layer == sel_layer && hits[i].x == sel_x && hits[i].y == sel_y) {
                            const Hit* next = &hits[(i + 1) % n];
                            sel_layer = next->layer; sel_x = next->x; sel_y = next->y;
                            break;
                        }
                }
                pressing = 0;
                press_again = 0;
            }
            break;

        case SDL_KEYDOWN: {
            if (e->key.repeat) break;
            SDL_Keycode k = e->key.keysym.sym;
            if (k == SDLK_ESCAPE) {
                if (hold == HOLD_BOUGHT) refund();
                else if (hold == HOLD_MOVE) put_back();
                else if (sel) sel = 0;
                else close_deco();
            } else if (k == SDLK_m) {
                mirror();
            } else if (k == SDLK_x || k == SDLK_DELETE || k == SDLK_BACKSPACE) {
                if (hold == HOLD_NONE) sell();
            } else if (k == SDLK_RETURN || k == SDLK_TAB) {
                if (hold == HOLD_NONE) close_deco();
            }
            break;
        }
        default: break;
    }
}

/* ---- drawing ---- */

static void fill(SDL_Renderer* r, SDL_Rect rect, Uint8 red, Uint8 green, Uint8 blue, Uint8 alpha) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, red, green, blue, alpha);
    SDL_RenderFillRect(r, &rect);
}

static void outline(SDL_Renderer* r, SDL_Rect rect, SDL_Color c, Uint8 alpha, int thick) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, alpha);
    for (int i = 0; i < thick; i++) {
        SDL_Rect o = { rect.x - i, rect.y - i, rect.w + 2 * i, rect.h + 2 * i };
        SDL_RenderDrawRect(r, &o);
    }
}

static void draw_panel(SDL_Renderer* r, TTF_Font* font) {
    const SDL_Color white = { 230, 230, 235, 255 }, dim = { 140, 140, 150, 255 }, accent = { 150, 255, 150, 255 },
                    gold = { 255, 215, 120, 255 };
    SDL_Rect panel = { VIEW_WIDTH - PANEL_W, PANEL_TOP, PANEL_W, VIEW_HEIGHT - 96 - PANEL_TOP };
    fill(r, panel, 10, 12, 18, 235);
    outline(r, panel, (SDL_Color){ 70, 80, 100, 255 }, 255, 1);
    draw_text(r, font, "CATALOG: TODAY'S FURNITURE", panel.x + 16, panel.y + 16, accent, 0);

    int hovered = cell_under_mouse();
    for (int i = 0; i < HOME_STOCK; i++) {
        SDL_Rect c = cell_rect(i);
        int id = home_stock(i), sold = home_stock_sold(i), held = hold == HOLD_BOUGHT && held_slot == i;
        fill(r, c, 26, 30, 42, 255);
        if ((i == hovered && !sold) || held) outline(r, c, held ? accent : (SDL_Color){ 120, 220, 255, 255 }, 255, 2);
        SDL_Rect icon = { c.x + 6, c.y + 6, c.h - 12, c.h - 12 };
        fill(r, icon, 16, 18, 26, 255);
        deck_art_prop_icon(r, id, (SDL_Rect){ icon.x + 4, icon.y + 4, icon.w - 8, icon.h - 8 });
        if (sold && !held) fill(r, icon, 10, 12, 18, 170);
        char name[48], price[32];
        nice_name(id, kind_for(id), name, sizeof(name));
        snprintf(price, sizeof(price), "%d cr", furniture_price(id));
        int tx = icon.x + icon.w + 16;
        draw_text(r, font, name, tx, c.y + 18, sold ? dim : white, 0);
        draw_text(r, font, held ? "in hand" : sold ? "bought" : price, tx, c.y + 56,
                  held ? accent : sold ? dim : credits_get() >= furniture_price(id) ? gold : (SDL_Color){ 230, 110, 100, 255 }, 0);
    }
    draw_text(r, font, "New pieces tomorrow.", panel.x + 16, panel.y + panel.h - 44, dim, 0);
}

void home_deco_draw(SDL_Renderer* r, TTF_Font* font) {
    if (!is_open) return;
    const SDL_Color white = { 235, 235, 240, 255 }, dim = { 150, 150, 160, 255 }, accent = { 150, 255, 150, 255 },
                    gold = { 255, 215, 120, 255 };
    const Home* hm = ship_mode ? NULL : home_get(home);
    const Building* b = ship_mode ? NULL : station_map_building(building);
    if (!ship_mode && (!hm || !b)) return;

    // Everything but the home in shadow.
    if (!ship_mode) {
    SDL_Rect in = { b->x0 * TILE_SCREEN - cam_x, b->y0 * TILE_SCREEN - cam_y,
                    (b->x1 - b->x0 + 1) * TILE_SCREEN, (b->y1 - b->y0 + 1) * TILE_SCREEN };
    fill(r, (SDL_Rect){ 0, 0, VIEW_WIDTH, in.y }, 0, 0, 0, 175);
    fill(r, (SDL_Rect){ 0, in.y + in.h, VIEW_WIDTH, VIEW_HEIGHT - in.y - in.h }, 0, 0, 0, 175);
    fill(r, (SDL_Rect){ 0, in.y, in.x, in.h }, 0, 0, 0, 175);
    fill(r, (SDL_Rect){ in.x + in.w, in.y, VIEW_WIDTH - in.x - in.w, in.h }, 0, 0, 0, 175);
    }

    int tx, ty;
    int on_map = tile_of_mouse(&tx, &ty) && !over_panel();
    if (on_map && hold == HOLD_NONE && (ship_mode || station_map_property_inside(station_map_current(), building, tx, ty)))
        outline(r, (SDL_Rect){ tx * TILE_SCREEN - cam_x, ty * TILE_SCREEN - cam_y, TILE_SCREEN, TILE_SCREEN },
                (SDL_Color){ 255, 255, 255, 255 }, 70, 1);

    int ax, ay, id = sel ? station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) : -1;
    if (id < 0) sel = 0;
    Uint8 pulse = (Uint8)(170 + 85 * ((SDL_GetTicks() / 300) % 2));
    if (sel) {
        SDL_Rect bb;
        deck_art_piece_bounds(sel_layer, id, station_map_decor_orient(sel_x, sel_y, sel_layer),
                              station_map_decor_nudge(sel_x, sel_y, sel_layer), sel_x, sel_y, cam_x, cam_y, &bb);
        outline(r, bb, (SDL_Color){ 255, 220, 90, 255 }, pulse, 3);
    }

    // What is in hand, where it would go: green if it fits, red if not.
    if (hold != HOLD_NONE && on_map) {
        int hx, hy, hn;
        if (held_anchor(&hx, &hy, &hn)) {
            static int key[8] = { -1 }, ok = 0;
            int now[8] = { held_layer, held_id, held_orient, hn, held_kind, hx, hy, (int)hold };
            if (memcmp(now, key, sizeof(now))) {
                const char* why;
                ok = fits_here(held_layer, held_id, held_orient, hn, held_kind, hx, hy, &why);
                memcpy(key, now, sizeof(now));
            }
            SDL_Color tint = ok ? (SDL_Color){ 190, 255, 190, 255 } : (SDL_Color){ 255, 110, 110, 255 };
            deck_art_piece(r, held_layer, held_id, held_orient, hn, hx, hy, cam_x, cam_y, 210, tint);
            if (held_top) deck_art_top_on(r, held_id, hn, held_top, held_top_orient, held_top_nudge, hx, hy, cam_x, cam_y, 210, tint);
            SDL_Rect bb;
            deck_art_piece_bounds(held_layer, held_id, held_orient, hn, hx, hy, cam_x, cam_y, &bb);
            outline(r, bb, tint, 160, 1);
        }
    }

    // Across the top: whose, where, and what is picked.
    fill(r, (SDL_Rect){ 0, 24, VIEW_WIDTH, 72 }, 0, 0, 0, 190);
    char line[200];
    if (ship_mode) snprintf(line, sizeof(line), "CUSTOMIZING   your %s", ship_class_name());
    else snprintf(line, sizeof(line), "DECORATING   %s, %s, %s", home_label(home), geo_district(b->district)->name,
                  geo_station(hm->station)->name);
    draw_text(r, font, line, 40, 32, accent, 0);
    snprintf(line, sizeof(line), "%d cr", credits_get());
    draw_text(r, font, line, VIEW_WIDTH - PANEL_W - 200, 32, gold, 0);
    if (hold != HOLD_NONE || sel) {
        char name[48];
        int pid = hold != HOLD_NONE ? held_id : own_id(sel_layer, id, sel_x, sel_y);
        int pkind = hold != HOLD_NONE ? held_kind : sel_layer == DECOR_PROP ? (int)station_map_kind(sel_x, sel_y) : 0;
        nice_name(pid, pkind, name, sizeof(name));
        if (hold == HOLD_BOUGHT)    snprintf(line, sizeof(line), "%s, just bought: click inside to put it down", name);
        else if (hold == HOLD_MOVE) snprintf(line, sizeof(line), "Moving the %s", name);
        else if (home_piece_is_catalog(pid)) snprintf(line, sizeof(line), "Catalog: drag to move it; it can't be sold");
        else {
            int top = sel_layer == DECOR_PROP ? station_map_decor_at(sel_x, sel_y, DECOR_TOP, &ax, &ay) : -1;
            snprintf(line, sizeof(line), "%s: sells back for %d cr", name,
                     furniture_resale(pid) + (top > 0 ? furniture_resale(top) : 0));
        }
        draw_text(r, font, line, 40, 62, white, 0);
    }

    draw_panel(r, font);

    fill(r, (SDL_Rect){ 0, VIEW_HEIGHT - 88, VIEW_WIDTH, 88 }, 0, 0, 0, 190);
    if (input_controller_connected()) {
        draw_text(r, font, "Left stick: cursor   A pick / hold A to drag / A on the catalog to buy   Y mirror   X sell back (half price)",
                  40, VIEW_HEIGHT - 80, dim, 0);
        draw_text(r, font, ship_mode ? "B drop what's in hand (a new piece is refunded)   Right stick pan   Start when done"
                                     : "B drop what's in hand (a new piece is refunded)   Start when done",
                  40, VIEW_HEIGHT - 48, dim, 0);
    } else {
        draw_text(r, font, "Click pick   Drag move (Alt: whole tiles)   M mirror   X sell back (half price)   "
                           "Click the catalog to buy", 40, VIEW_HEIGHT - 80, dim, 0);
        draw_text(r, font, ship_mode ? "Right-click / Esc drop what's in hand   WASD pan   Esc or Enter when done"
                                     : "Right-click / Esc drop what's in hand (a new piece goes back, refunded)   "
                                       "Esc or Enter when done", 40, VIEW_HEIGHT - 48, dim, 0);
    }

    if (message[0] && !SDL_TICKS_PASSED(SDL_GetTicks(), message_until)) {
        int w = 0, h = 0;
        TTF_SizeText(font, message, &w, &h);
        SDL_Rect box = { (VIEW_WIDTH - PANEL_W - w) / 2 - 20, VIEW_HEIGHT - 150, w + 40, h + 16 };
        fill(r, box, 0, 0, 0, 200);
        draw_text(r, font, message, box.x + 20, box.y + 8, white, 0);
    }
    pad_mouse_draw(r);
}

/* Split screen: one player decorating their home: the editor, its camera, what is held (session.h). */
SESSION_STATE(home_deco,
    SESSION_VAR(is_open) SESSION_VAR(closing) SESSION_VAR(home) SESSION_VAR(building) SESSION_VAR(ship_mode)
    SESSION_VAR(player_x) SESSION_VAR(player_y) SESSION_VAR(cam_x) SESSION_VAR(cam_y)
    SESSION_VAR(mouse_x) SESSION_VAR(mouse_y) SESSION_VAR(sel) SESSION_VAR(sel_layer)
    SESSION_VAR(sel_x) SESSION_VAR(sel_y) SESSION_VAR(hold) SESSION_VAR(held_slot)
    SESSION_VAR(held_layer) SESSION_VAR(held_id) SESSION_VAR(held_orient) SESSION_VAR(held_nudge)
    SESSION_VAR(held_kind) SESSION_VAR(held_from_x) SESSION_VAR(held_from_y)
    SESSION_VAR(held_from_nudge) SESSION_VAR(held_top) SESSION_VAR(held_top_orient)
    SESSION_VAR(held_top_nudge) SESSION_VAR(grab_qx) SESSION_VAR(grab_qy) SESSION_VAR(pressing)
    SESSION_VAR(press_x) SESSION_VAR(press_y) SESSION_VAR(press_again) SESSION_VAR(message)
    SESSION_VAR(message_until))
