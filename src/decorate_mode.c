#include "decorate_mode.h"
#include "station_map.h"
#include "station_draw.h"
#include "deck_art.h"
#include "decor.h"
#include "camera.h"
#include "geo.h"
#include "ui.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- state ---- */

static int is_open = 0, toggle_wanted = 0;
static float cam_x, cam_y;
static Uint32 last_tick = 0;
static int mouse_x = 0, mouse_y = 0;

// The piece picked out: its layer and anchor.
static int sel = 0, sel_layer, sel_x, sel_y;

/* Something following the mouse: a new piece from the catalogue or a copy,
   or a piece lifted off the deck to be put down somewhere else. */
typedef enum { HOLD_NONE, HOLD_NEW, HOLD_MOVE } Hold;
static Hold hold = HOLD_NONE;
static int held_layer, held_id, held_orient, grab_dx, grab_dy;
static int held_from_x, held_from_y;   // where a lifted piece came from
static int held_top, held_top_orient;     // what was sitting on it, carried along

// A press on a piece becomes a drag once the mouse has moved this far.
#define DRAG_PIXELS 8
static int pressing = 0, press_x, press_y;
static int press_again = 0;   // the press began on the piece already picked out

// Panning with the right button held; a right click that never moves cancels.
static int panning = 0, pan_moved = 0, pan_mx, pan_my;
static float pan_cx, pan_cy;

// The catalogue, down the right of the screen.
#define PANEL_W     456
#define PANEL_TOP   112
#define PANEL_COLS  4
#define CELL        104
static int panel_open = 0, panel_scroll = 0;
static char filter[32];
static int shown[256], shown_count = 0;

// Undo: whole copies of the station's map, oldest dropped first.
#define UNDO_MAX 48
static void* undo_maps[UNDO_MAX];
static int undo_station[UNDO_MAX];
static int undo_count = 0;

static int dirty[GEO_STATION_COUNT];
static int changes = 0;   // counts every change to the map, for knowing what is stale

static char message[128];
static Uint32 message_until = 0;

static void say(const char* text) {
    snprintf(message, sizeof(message), "%s", text);
    message_until = SDL_GetTicks() + 2600;
}

/* ---- the map under the mouse ---- */

static int tile_of_mouse(int* tx, int* ty) {
    int wx = mouse_x + (int)cam_x, wy = mouse_y + (int)cam_y;
    *tx = wx >= 0 ? wx / TILE_SCREEN : -1;
    *ty = wy >= 0 ? wy / TILE_SCREEN : -1;
    return *tx >= 0 && *ty >= 0 && *tx < station_map_width() && *ty < station_map_height();
}

static int over_panel(void) {
    return panel_open && mouse_x >= VIEW_WIDTH - PANEL_W && mouse_y >= PANEL_TOP &&
           mouse_y < VIEW_HEIGHT - 96;
}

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

static const char* piece_name(int layer, int id) {
    const PropDef* p = decor_prop(id);
    return p ? p->name : layer == DECOR_PROP ? "crate" : "?";
}

/* Where a held piece would go with the mouse where it is: wall pieces hang
   from a front's upper row, wide ones are held where they were grabbed. */
static int held_anchor(int* ax, int* ay) {
    int tx, ty;
    if (!tile_of_mouse(&tx, &ty)) return 0;
    if (held_layer == DECOR_WALL) {
        // Onto the wall the mouse is on, by its upper row, from either row
        // of its front or the wall's top just above.
        *ax = tx;
        *ay = ty;
        if (station_map_face_row(tx, ty) == 2) (*ay)--;
        else if (station_map_face_row(tx, ty) == 0 && station_map_face_row(tx, ty + 1) == 1) (*ay)++;
        return 1;
    }
    *ax = tx - grab_dx;
    *ay = ty - grab_dy;
    return 1;
}

// Everything whose picture is under the mouse, frontmost first.
typedef struct { int layer, x, y, depth; } Hit;

static int hits_under_mouse(Hit* out, int max) {
    int tx, ty, n = 0;
    if (!tile_of_mouse(&tx, &ty)) return 0;
    int cx = (int)cam_x, cy = (int)cam_y;
    for (int y = ty - 2; y <= ty + 4; y++)
        for (int x = tx - 4; x <= tx + 1; x++)
            for (int layer = 0; layer < DECOR_LAYERS; layer++) {
                int ax, ay, id = station_map_decor_at(x, y, layer, &ax, &ay);
                if (id < 0 || ax != x || ay != y) continue;
                SDL_Rect b;
                deck_art_piece_bounds(layer, id, station_map_decor_orient(x, y, layer), x, y, cx, cy, &b);
                if (layer == DECOR_DECAL && decor_prop(id) && decor_prop(id)->place != PLACE_AIR) {
                    // Flat marks: the tile they lie on, however small they are.
                    b = (SDL_Rect){ x * TILE_SCREEN - cx, y * TILE_SCREEN - cy, TILE_SCREEN, TILE_SCREEN };
                }
                if (mouse_x < b.x || mouse_x >= b.x + b.w || mouse_y < b.y || mouse_y >= b.y + b.h) continue;
                if (n >= max) continue;
                // Standing things are drawn row by row over the marks and walls.
                int standing = layer == DECOR_PROP || layer == DECOR_TOP;
                out[n++] = (Hit){ layer, x, y, (standing ? 10000 : 0) + y * 4 + (layer == DECOR_TOP || layer == DECOR_WALL) };
            }
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && out[j].depth > out[j - 1].depth; j--) {
            Hit t = out[j]; out[j] = out[j - 1]; out[j - 1] = t;
        }
    return n;
}

/* ---- undo ---- */

static void remember(void) {
    size_t size = station_map_decor_state_size();
    if (undo_count == UNDO_MAX) {
        free(undo_maps[0]);
        memmove(undo_maps, undo_maps + 1, sizeof(undo_maps[0]) * (UNDO_MAX - 1));
        memmove(undo_station, undo_station + 1, sizeof(undo_station[0]) * (UNDO_MAX - 1));
        undo_count--;
    }
    void* copy = malloc(size);
    if (!copy) return;
    station_map_decor_state_get(copy);
    undo_maps[undo_count] = copy;
    undo_station[undo_count] = station_map_current();
    undo_count++;
    dirty[station_map_current()] = 1;
    changes++;
}

// Puts back the last copy taken, and drops it.
static int take_back(void) {
    if (undo_count == 0) return 0;
    if (undo_station[undo_count - 1] != station_map_current()) {
        say("The last change was on another station");
        return 0;
    }
    undo_count--;
    station_map_decor_state_set(undo_maps[undo_count]);
    free(undo_maps[undo_count]);
    changes++;
    return 1;
}

/* ---- changing things ---- */

/* Turning. Only what makes sense turned from up here: pieces the pack draws
   both ways change to the other drawing (pipes across and up, chairs from
   the front and the back), and flat things take a quarter turn (marks on the
   deck; signs, arrows, cables and pipe bends on a wall, which faces you).
   Anything else would need art the pack does not have: it only mirrors. */
static const char* const TURNED_PAIRS[][2] = {
    { "pipe_h", "pipe_v" }, { "pipe_h_rust", "pipe_v_rust" },
    { "chair_captain", "chair_captain_up" }, { "chair_crew", "chair_crew_up" },
    { "chair_pilot", "chair_pilot_up" },
};

static int flat_on_wall(const char* name) {
    return !strncmp(name, "sign_", 5) || strstr(name, "arrow") || strstr(name, "cable") ||
           !strcmp(name, "pipe_elbow") || !strcmp(name, "wall_pipes") || strstr(name, "warning");
}

static int turned(int layer, int id, int orient, int* nid, int* norient) {
    const PropDef* p = decor_prop(id);
    if (!p) return 0;
    for (size_t i = 0; i < sizeof(TURNED_PAIRS) / sizeof(TURNED_PAIRS[0]); i++)
        for (int k = 0; k < 2; k++)
            if (!strcmp(p->name, TURNED_PAIRS[i][k])) {
                *nid = decor_find(TURNED_PAIRS[i][!k]);
                *norient = orient;
                return *nid != 0;
            }
    int quarter = (layer == DECOR_DECAL && p->place == PLACE_DECAL) ||
                  (layer == DECOR_WALL && !decor_is_wall_tile(id) && flat_on_wall(p->name));
    if (!quarter) return 0;
    *nid = id;
    *norient = (orient & ORIENT_MIRROR) | (((ORIENT_TURNS(orient) + 1) & 3) << 1);
    return 1;
}

static void describe_orient(char* out, size_t size, int orient) {
    static const char* const TURNS[4] = { "", ", turned 90", ", turned 180", ", turned 270" };
    snprintf(out, size, "%s%s", orient & ORIENT_MIRROR ? ", mirrored" : "", TURNS[ORIENT_TURNS(orient)]);
}

// Swaps the picked piece for another; takes it all back if it will not go.
static int replace_selected(int id, int orient) {
    int ax, ay;
    if (!sel || station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) < 0) return 0;
    remember();
    if (station_map_decor_swap(sel_layer, sel_x, sel_y, id, orient)) return 1;
    take_back();
    return 0;
}

static void turn(void) {
    int nid, norient;
    if (hold != HOLD_NONE) {
        if (turned(held_layer, held_id, held_orient, &nid, &norient)) { held_id = nid; held_orient = norient; }
        else say("That piece has no turned art: M mirrors it");
        return;
    }
    int ax, ay, id = sel ? station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) : -1;
    if (id < 0) return;
    if (!turned(sel_layer, id, station_map_decor_orient(sel_x, sel_y, sel_layer), &nid, &norient))
        say("That piece has no turned art: M mirrors it");
    else if (!replace_selected(nid, norient))
        say("No room to turn it there");
}

static void mirror(void) {
    if (hold != HOLD_NONE) {
        held_orient ^= ORIENT_MIRROR;
        return;
    }
    int ax, ay, id = sel ? station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) : -1;
    if (id < 0) return;
    replace_selected(id, station_map_decor_orient(sel_x, sel_y, sel_layer) ^ ORIENT_MIRROR);
}

// The next piece of the same kind in the catalogue that fits where this one is.
static void swap_kind(int step) {
    int ax, ay, id = sel ? station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) : -1;
    if (id < 0) return;
    if (id == 0) { say("Plain crates have no catalogue entry to swap through"); return; }
    int orient = station_map_decor_orient(sel_x, sel_y, sel_layer);
    int n = decor_count();
    for (int k = 1; k < n; k++) {
        int other = ((id - 1 + step * k) % n + n) % n + 1;
        if (layer_for(other) != sel_layer) continue;
        if (replace_selected(other, orient)) return;
    }
    say("Nothing else of that kind fits there");
}

static void delete_selected(void) {
    int ax, ay;
    if (!sel || station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) < 0) return;
    remember();
    station_map_decor_remove(sel_layer, sel_x, sel_y);
    sel = 0;
}

// What sits on the floor piece anchored at (x, y), to carry with it.
static void note_top(int layer, int x, int y) {
    int ax, ay;
    held_top = 0;
    held_top_orient = 0;
    if (layer != DECOR_PROP) return;
    int top = station_map_decor_at(x, y, DECOR_TOP, &ax, &ay);
    if (top > 0) {
        held_top = top;
        held_top_orient = station_map_decor_orient(x, y, DECOR_TOP);
    }
}

static void copy_selected(void) {
    int ax, ay, id = sel ? station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) : -1;
    if (id < 0) return;
    hold = HOLD_NEW;
    held_layer = sel_layer;
    held_id = id;
    held_orient = station_map_decor_orient(sel_x, sel_y, sel_layer);
    note_top(sel_layer, sel_x, sel_y);
    grab_dx = held_layer == DECOR_PROP && id ? (decor_tiles_wide(id) - 1) / 2 : 0;
    grab_dy = 0;
}

static void pick_up(void) {
    int ax, ay, id = station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay);
    if (id < 0) return;
    // Held by wherever the press was, not where the mouse has got to since.
    int tx = (press_x + (int)cam_x) / TILE_SCREEN, ty = (press_y + (int)cam_y) / TILE_SCREEN;
    remember();   // to put it back if it will not go down anywhere else
    hold = HOLD_MOVE;
    held_from_x = sel_x;
    held_from_y = sel_y;
    held_layer = sel_layer;
    held_id = id;
    held_orient = station_map_decor_orient(sel_x, sel_y, sel_layer);
    note_top(sel_layer, sel_x, sel_y);
    // Held by the same spot on it all the way: a tall piece picked up by its
    // top stays the same height under the mouse.
    grab_dx = tx - sel_x;
    grab_dy = ty - sel_y;
    int tw = held_layer == DECOR_PROP && id ? decor_tiles_wide(id) : 1;
    if (grab_dx < 0) grab_dx = 0;
    if (grab_dx > tw - 1) grab_dx = tw - 1;
    station_map_decor_remove(sel_layer, sel_x, sel_y);
    sel = 0;
}

static void put_down(void) {
    int ax, ay;
    if (hold == HOLD_NEW) {
        if (!held_anchor(&ax, &ay)) return;
        remember();
        if (station_map_decor_place(held_layer, held_id, held_orient, ax, ay)) {
            if (held_top) station_map_decor_place(DECOR_TOP, held_top, held_top_orient, ax, ay);
            sel = 1; sel_layer = held_layer; sel_x = ax; sel_y = ay;
        } else {
            take_back();
            say("It doesn't fit there");
        }
        return;
    }
    if (hold == HOLD_MOVE) {
        hold = HOLD_NONE;
        if (held_anchor(&ax, &ay) && station_map_decor_place(held_layer, held_id, held_orient, ax, ay)) {
            if (held_top) station_map_decor_place(DECOR_TOP, held_top, held_top_orient, ax, ay);
            sel = 1; sel_layer = held_layer; sel_x = ax; sel_y = ay;
            return;
        }
        // Back where it came from, as it was, still picked out.
        take_back();
        sel = 1; sel_layer = held_layer; sel_x = held_from_x; sel_y = held_from_y;
        say("It doesn't fit there");
    }
}

static void save(void) {
    int st = station_map_current();
    char path[96];
    station_map_layout_path(st, path, sizeof(path));
    char line[160];
    if (station_map_layout_save(st)) {
        dirty[st] = 0;
        snprintf(line, sizeof(line), "Saved %s: every new game starts with it", path);
    } else {
        snprintf(line, sizeof(line), "Could not write %s", path);
    }
    say(line);
}

/* ---- the catalogue ---- */

static void refresh_shown(void) {
    shown_count = 0;
    for (int id = 1; id <= decor_count() && shown_count < (int)(sizeof(shown) / sizeof(shown[0])); id++) {
        const char* name = decor_prop(id)->name;
        if (filter[0] && !strstr(name, filter)) continue;
        shown[shown_count++] = id;
    }
    int rows = (shown_count + PANEL_COLS - 1) / PANEL_COLS;
    int visible = (VIEW_HEIGHT - 96 - PANEL_TOP - 96) / CELL;
    if (panel_scroll > rows - visible) panel_scroll = rows - visible;
    if (panel_scroll < 0) panel_scroll = 0;
}

static SDL_Rect cell_rect(int i) {
    int row = i / PANEL_COLS - panel_scroll, col = i % PANEL_COLS;
    return (SDL_Rect){ VIEW_WIDTH - PANEL_W + 16 + col * CELL, PANEL_TOP + 88 + row * CELL, CELL - 8, CELL - 8 };
}

static int cell_under_mouse(void) {
    for (int i = 0; i < shown_count; i++) {
        SDL_Rect c = cell_rect(i);
        if (c.y < PANEL_TOP + 88 || c.y + c.h > VIEW_HEIGHT - 104) continue;
        if (mouse_x >= c.x && mouse_x < c.x + c.w && mouse_y >= c.y && mouse_y < c.y + c.h) return i;
    }
    return -1;
}

static void set_panel(int on) {
    panel_open = on;
    if (on) { SDL_StartTextInput(); refresh_shown(); }
    else SDL_StopTextInput();
}

/* ---- open and shut ---- */

int decorate_mode_take_toggle(void) {
    int t = toggle_wanted;
    toggle_wanted = 0;
    return t;
}

int decorate_mode_is_open(void) { return is_open; }

void decorate_mode_open(void) {
    int x, y;
    station_draw_camera(&x, &y);
    cam_x = (float)x;
    cam_y = (float)y;
    station_draw_hold_camera(1, x, y);
    is_open = 1;
    sel = 0;
    hold = HOLD_NONE;
    pressing = panning = 0;
    last_tick = SDL_GetTicks();
    SDL_GetMouseState(&mouse_x, &mouse_y);
    say("Decorate mode: F2 to go back to the game");
}

void decorate_mode_close(void) {
    if (hold == HOLD_MOVE) take_back();
    hold = HOLD_NONE;
    if (panel_open) set_panel(0);
    is_open = 0;
    station_draw_hold_camera(0, 0, 0);
}

/* ---- input ---- */

void decorate_mode_handle_event(const SDL_Event* e) {
    // DEBUG: F2 is a development key, like F1 and F3. Remove the binding before release.
    if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_F2 && !e->key.repeat) {
        toggle_wanted = 1;
        return;
    }
    if (!is_open) return;

    switch (e->type) {
        case SDL_MOUSEMOTION:
            mouse_x = e->motion.x;
            mouse_y = e->motion.y;
            if (panning) {
                int dx = mouse_x - pan_mx, dy = mouse_y - pan_my;
                if (abs(dx) + abs(dy) > 4) pan_moved = 1;
                cam_x = pan_cx - dx;
                cam_y = pan_cy - dy;
            }
            if (pressing && hold == HOLD_NONE && sel &&
                abs(mouse_x - press_x) + abs(mouse_y - press_y) > DRAG_PIXELS) {
                pressing = 0;
                pick_up();
            }
            break;

        case SDL_MOUSEWHEEL:
            if (over_panel()) {
                panel_scroll -= e->wheel.y;
                refresh_shown();
            }
            break;

        case SDL_MOUSEBUTTONDOWN:
            mouse_x = e->button.x;
            mouse_y = e->button.y;
            if (e->button.button == SDL_BUTTON_RIGHT || e->button.button == SDL_BUTTON_MIDDLE) {
                panning = 1; pan_moved = 0;
                pan_mx = mouse_x; pan_my = mouse_y; pan_cx = cam_x; pan_cy = cam_y;
                break;
            }
            if (e->button.button != SDL_BUTTON_LEFT) break;
            if (over_panel()) {
                int i = cell_under_mouse();
                if (i >= 0) {
                    hold = HOLD_NEW;
                    held_id = shown[i];
                    held_layer = layer_for(held_id);
                    held_orient = 0;
                    held_top = 0;
                    grab_dx = held_layer == DECOR_PROP ? (decor_tiles_wide(held_id) - 1) / 2 : 0;
                    grab_dy = 0;
                    sel = 0;
                }
                break;
            }
            if (hold == HOLD_NEW) { put_down(); break; }
            {
                Hit hits[16];
                int n = hits_under_mouse(hits, 16);
                if (n == 0) { sel = 0; break; }
                // Pressing on the piece already picked out keeps it, to drag;
                // a click on it without dragging goes on to whatever is behind.
                press_again = 0;
                for (int i = 0; i < n; i++)
                    if (sel && hits[i].layer == sel_layer && hits[i].x == sel_x && hits[i].y == sel_y) press_again = 1;
                if (!press_again) {
                    sel = 1;
                    sel_layer = hits[0].layer; sel_x = hits[0].x; sel_y = hits[0].y;
                }
                pressing = 1;
                press_x = mouse_x; press_y = mouse_y;
            }
            break;

        case SDL_MOUSEBUTTONUP:
            if (e->button.button == SDL_BUTTON_RIGHT || e->button.button == SDL_BUTTON_MIDDLE) {
                if (panning && !pan_moved && e->button.button == SDL_BUTTON_RIGHT) {
                    if (hold == HOLD_NEW) hold = HOLD_NONE;
                    else sel = 0;
                }
                panning = 0;
                break;
            }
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

        case SDL_TEXTINPUT:
            if (panel_open && !(SDL_GetModState() & KMOD_CTRL)) {
                size_t len = strlen(filter);
                for (const char* c = e->text.text; *c && len + 1 < sizeof(filter); c++)
                    if (isalnum((unsigned char)*c) || *c == '_') filter[len++] = (char)tolower((unsigned char)*c);
                filter[len] = '\0';
                panel_scroll = 0;
                refresh_shown();
            }
            break;

        case SDL_KEYDOWN: {
            SDL_Keycode k = e->key.keysym.sym;
            int ctrl = (e->key.keysym.mod & KMOD_CTRL) != 0;
            if (ctrl && k == SDLK_z) {
                if (hold == HOLD_MOVE) { take_back(); hold = HOLD_NONE; }
                else if (take_back()) say("Undone");
                sel = 0;
                break;
            }
            if (ctrl && k == SDLK_s) { save(); break; }
            if (ctrl && k == SDLK_d) { copy_selected(); break; }
            if (e->key.repeat && k != SDLK_BACKSPACE) break;
            if (k == SDLK_TAB) { set_panel(!panel_open); break; }
            if (k == SDLK_ESCAPE) {
                if (hold == HOLD_NEW) hold = HOLD_NONE;
                else if (panel_open && filter[0]) { filter[0] = '\0'; refresh_shown(); }
                else if (panel_open) set_panel(0);
                else sel = 0;
                break;
            }
            if (panel_open && k == SDLK_BACKSPACE && filter[0]) {
                filter[strlen(filter) - 1] = '\0';
                refresh_shown();
                break;
            }
            if (k == SDLK_DELETE || k == SDLK_BACKSPACE) { delete_selected(); break; }
            // Letters are for searching while the catalogue is open.
            if (panel_open || ctrl) break;
            if (k == SDLK_r) turn();
            else if (k == SDLK_m) mirror();
            else if (k == SDLK_x) delete_selected();
            else if (k == SDLK_c) copy_selected();
            else if (k == SDLK_LEFTBRACKET)  swap_kind(-1);
            else if (k == SDLK_RIGHTBRACKET) swap_kind(1);
            break;
        }
        default: break;
    }
}

void decorate_mode_update(void) {
    Uint32 now = SDL_GetTicks();
    float dt = (now - last_tick) / 1000.0f;
    if (dt > 0.05f) dt = 0.05f;
    last_tick = now;

    // Arrow keys pan, and WASD while nothing is being typed.
    const Uint8* keys = SDL_GetKeyboardState(NULL);
    int typing = panel_open;
    float vx = 0, vy = 0;
    if (keys[SDL_SCANCODE_LEFT]  || (!typing && keys[SDL_SCANCODE_A])) vx -= 1;
    if (keys[SDL_SCANCODE_RIGHT] || (!typing && keys[SDL_SCANCODE_D])) vx += 1;
    if (keys[SDL_SCANCODE_UP]    || (!typing && keys[SDL_SCANCODE_W])) vy -= 1;
    if (keys[SDL_SCANCODE_DOWN]  || (!typing && keys[SDL_SCANCODE_S])) vy += 1;
    float speed = (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) ? 2400.0f : 1000.0f;
    cam_x += vx * speed * dt;
    cam_y += vy * speed * dt;

    float max_x = (float)(station_map_width() * TILE_SCREEN - VIEW_WIDTH / 2);
    float max_y = (float)(station_map_height() * TILE_SCREEN - VIEW_HEIGHT / 2);
    if (cam_x < -VIEW_WIDTH / 2) cam_x = -VIEW_WIDTH / 2;
    if (cam_y < -VIEW_HEIGHT / 2) cam_y = -VIEW_HEIGHT / 2;
    if (cam_x > max_x) cam_x = max_x;
    if (cam_y > max_y) cam_y = max_y;
    station_draw_hold_camera(1, (int)cam_x, (int)cam_y);
}

/* ---- drawing ---- */

static void fill(SDL_Renderer* r, SDL_Rect rect, Uint8 red, Uint8 green, Uint8 blue, Uint8 alpha) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, red, green, blue, alpha);
    SDL_RenderFillRect(r, &rect);
}

static void outline(SDL_Renderer* r, SDL_Rect rect, Uint8 red, Uint8 green, Uint8 blue, Uint8 alpha, int thick) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, red, green, blue, alpha);
    for (int i = 0; i < thick; i++) {
        SDL_Rect o = { rect.x - i, rect.y - i, rect.w + 2 * i, rect.h + 2 * i };
        SDL_RenderDrawRect(r, &o);
    }
}

static const char* const LAYER_LABELS[DECOR_LAYERS] = { "standing", "on the wall", "on the deck", "on top" };

static void draw_panel(SDL_Renderer* r, TTF_Font* font) {
    const SDL_Color white = { 230, 230, 235, 255 }, dim = { 140, 140, 150, 255 }, accent = { 150, 255, 150, 255 };
    SDL_Rect panel = { VIEW_WIDTH - PANEL_W, PANEL_TOP, PANEL_W, VIEW_HEIGHT - 96 - PANEL_TOP };
    fill(r, panel, 10, 12, 18, 230);
    outline(r, panel, 70, 80, 100, 255, 1);

    char line[64];
    snprintf(line, sizeof(line), "PIECES  %d", shown_count);
    draw_text(r, font, line, panel.x + 16, panel.y + 14, accent, 0);
    snprintf(line, sizeof(line), "find: %s%s", filter, (SDL_GetTicks() / 500) % 2 ? "_" : " ");
    draw_text(r, font, line, panel.x + 16, panel.y + 48, filter[0] ? white : dim, 0);

    int hovered = cell_under_mouse();
    SDL_Rect clip = { panel.x, PANEL_TOP + 88, PANEL_W, panel.h - 88 - 48 };
    SDL_RenderSetClipRect(r, &clip);
    for (int i = 0; i < shown_count; i++) {
        SDL_Rect c = cell_rect(i);
        if (c.y + c.h < clip.y || c.y > clip.y + clip.h) continue;
        int held = hold == HOLD_NEW && held_id == shown[i];
        fill(r, c, 30, 34, 46, 255);
        if (i == hovered || held) outline(r, c, held ? 150 : 120, held ? 255 : 220, held ? 150 : 255, 255, 2);
        deck_art_prop_icon(r, shown[i], (SDL_Rect){ c.x + 4, c.y + 4, c.w - 8, c.h - 8 });
    }
    SDL_RenderSetClipRect(r, NULL);

    if (hovered >= 0) {
        int id = shown[hovered];
        snprintf(line, sizeof(line), "%s  (%s)", decor_prop(id)->name, LAYER_LABELS[layer_for(id)]);
        draw_text(r, font, line, panel.x + 16, panel.y + panel.h - 40, white, 0);
    }
}

void decorate_mode_draw(SDL_Renderer* r, TTF_Font* font) {
    const SDL_Color white = { 235, 235, 240, 255 }, dim = { 150, 150, 160, 255 }, accent = { 150, 255, 150, 255 },
                    warn = { 255, 200, 90, 255 };
    int cx = (int)cam_x, cy = (int)cam_y;
    int tx, ty;
    int on_map = tile_of_mouse(&tx, &ty) && !over_panel();

    // The tile under the mouse.
    if (on_map && hold == HOLD_NONE)
        outline(r, (SDL_Rect){ tx * TILE_SCREEN - cx, ty * TILE_SCREEN - cy, TILE_SCREEN, TILE_SCREEN },
                255, 255, 255, 70, 1);

    // The piece picked out.
    int ax, ay, id = sel ? station_map_decor_at(sel_x, sel_y, sel_layer, &ax, &ay) : -1;
    if (id < 0) sel = 0;
    if (sel) {
        SDL_Rect b;
        deck_art_piece_bounds(sel_layer, id, station_map_decor_orient(sel_x, sel_y, sel_layer), sel_x, sel_y, cx, cy, &b);
        Uint8 pulse = (Uint8)(170 + 85 * ((SDL_GetTicks() / 300) % 2));
        outline(r, b, 255, 220, 90, pulse, 3);
    }

    // Whatever is in hand, where it would go: green if it fits there, red if not.
    if (hold != HOLD_NONE && on_map) {
        int hx, hy;
        if (held_anchor(&hx, &hy)) {
            static int cache_key[7] = { -1 }, cache_fits = 0;
            int key[7] = { held_layer, held_id, held_orient, hx, hy, station_map_current(), changes };
            if (memcmp(key, cache_key, sizeof(key))) {
                cache_fits = station_map_decor_fits(held_layer, held_id, held_orient, hx, hy);
                memcpy(cache_key, key, sizeof(key));
            }
            SDL_Color tint = cache_fits ? (SDL_Color){ 190, 255, 190, 255 } : (SDL_Color){ 255, 110, 110, 255 };
            deck_art_piece(r, held_layer, held_id, held_orient, hx, hy, cx, cy, 210, tint);
            if (held_top) deck_art_top_on(r, held_id, held_top, held_top_orient, hx, hy, cx, cy, 210, tint);
            SDL_Rect b;
            deck_art_piece_bounds(held_layer, held_id, held_orient, hx, hy, cx, cy, &b);
            outline(r, b, cache_fits ? 120 : 255, cache_fits ? 255 : 90, 120, 160, 1);
        }
    }

    // Across the top: where, what is picked out, and whether it is saved.
    fill(r, (SDL_Rect){ 0, 24, VIEW_WIDTH, 72 }, 0, 0, 0, 190);
    int st = station_map_current();
    char line[200];
    snprintf(line, sizeof(line), "DECORATE   %s - %s", geo_station(st)->name,
             on_map ? station_map_area_name(tx, ty) : "");
    draw_text(r, font, line, 40, 32, accent, 0);
    if (dirty[st]) draw_text(r, font, "unsaved changes", VIEW_WIDTH - 300, 32, warn, 0);
    if (hold != HOLD_NONE) {
        char how[40];
        describe_orient(how, sizeof(how), held_orient);
        snprintf(line, sizeof(line), "holding %s%s (%s)", piece_name(held_layer, held_id), how, LAYER_LABELS[held_layer]);
        draw_text(r, font, line, 40, 62, white, 0);
    } else if (sel) {
        char how[40];
        describe_orient(how, sizeof(how), station_map_decor_orient(sel_x, sel_y, sel_layer));
        snprintf(line, sizeof(line), "%s%s (%s) at %d, %d", piece_name(sel_layer, id), how,
                 LAYER_LABELS[sel_layer], sel_x, sel_y);
        draw_text(r, font, line, 40, 62, white, 0);
    } else if (on_map) {
        snprintf(line, sizeof(line), "tile %d, %d", tx, ty);
        draw_text(r, font, line, 40, 62, dim, 0);
    }

    if (panel_open) draw_panel(r, font);

    // Down the bottom: the keys.
    fill(r, (SDL_Rect){ 0, VIEW_HEIGHT - 88, VIEW_WIDTH, 88 }, 0, 0, 0, 190);
    draw_text(r, font, "Click pick   Drag move   M mirror   R turn   [ ] swap   C copy   Del remove   "
                       "Tab pieces   Right-drag / WASD pan", 40, VIEW_HEIGHT - 80, dim, 0);
    draw_text(r, font, "Ctrl+Z undo   Ctrl+S save as this station's default   F2 back to the game",
              40, VIEW_HEIGHT - 48, dim, 0);

    if (message[0] && !SDL_TICKS_PASSED(SDL_GetTicks(), message_until)) {
        int w = 0, h = 0;
        TTF_SizeText(font, message, &w, &h);
        SDL_Rect box = { (VIEW_WIDTH - w) / 2 - 20, VIEW_HEIGHT - 150, w + 40, h + 16 };
        fill(r, box, 0, 0, 0, 200);
        draw_text(r, font, message, box.x + 20, box.y + 8, white, 0);
    }
}
