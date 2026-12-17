#include "start_menu.h"
#include "sprite.h"
#include "save.h"
#include "geo.h"
#include "people.h"
#include "ui.h"
#include "camera.h"
#include "deck_art.h"
#include "station_draw.h"
#include <stdlib.h>

#include <stdio.h>
#include <string.h>

#define NAME_MAX_LEN 20

typedef enum { VIEW_LIST, VIEW_NAME, VIEW_LOOK, VIEW_DELETE } View;

#define LOOK_CHOICES 5

static View     view = VIEW_LIST;
static SaveInfo saves[SAVE_SLOTS];
static int      rows[SAVE_SLOTS + 2];   // a slot, or ROW_NEW / ROW_QUIT
static int      row_count = 0;
static int      cursor = 0;
static int      chosen_slot = 0;
static char     name[NAME_MAX_LEN + 1];
static int      name_suggested = 0;     // still the suggestion: typing replaces it
static Appearance looks[LOOK_CHOICES];  // the people on offer
static int      look_cursor = 0;

// What raw events asked for this frame.
static int typed_enter = 0, typed_escape = 0, want_delete = 0, want_reroll = 0;

enum { ROW_NEW = -1, ROW_QUIT = -2 };

static void refresh(void) {
    save_list(saves);
    row_count = 0;
    for (int s = 0; s < SAVE_SLOTS; s++) if (saves[s].used) rows[row_count++] = s;
    rows[row_count++] = ROW_NEW;
    rows[row_count++] = ROW_QUIT;
    if (cursor >= row_count) cursor = row_count - 1;
}

// Five people made up at random, each in a different uniform.
static void roll_looks(void) {
    for (int i = 0; i < LOOK_CHOICES; i++) {
        for (int tries = 0; tries < 20; tries++) {
            looks[i] = appearance_random((unsigned)rand());
            int clash = 0;
            for (int j = 0; j < i; j++) if (looks[j].body == looks[i].body) clash = 1;
            if (!clash) break;
        }
    }
    look_cursor = 0;
}

static void suggest_name(void) {
    people_random_name(name, sizeof(name));
    name_suggested = 1;
}

void start_menu_open(void) {
    view = VIEW_LIST;
    cursor = 0;
    refresh();
}

int         start_menu_slot(void) { return chosen_slot; }
const char* start_menu_name(void) { return name; }
Appearance  start_menu_look(void) { return looks[look_cursor]; }

static void begin_naming(void) {
    int s = save_free_slot();
    if (s < 0) return;
    chosen_slot = s;
    suggest_name();
    view = VIEW_NAME;
    SDL_StartTextInput();
}

static void end_naming(void) {
    SDL_StopTextInput();
    view = VIEW_LIST;
}

void start_menu_handle_event(const SDL_Event* e) {
    if (e->type == SDL_TEXTINPUT && view == VIEW_NAME) {
        if (name_suggested) { name[0] = '\0'; name_suggested = 0; }
        for (const char* c = e->text.text; *c; c++) {
            size_t len = strlen(name);
            // Plain printable characters only: the font has nothing else.
            if (len < NAME_MAX_LEN && *c >= 32 && *c < 127) { name[len] = *c; name[len + 1] = '\0'; }
        }
    } else if (e->type == SDL_KEYDOWN && !e->key.repeat) {
        switch (e->key.keysym.sym) {
            case SDLK_RETURN: case SDLK_KP_ENTER: typed_enter = 1;  break;
            case SDLK_ESCAPE:                     typed_escape = 1; break;
            case SDLK_DELETE:                     want_delete = 1;  break;
            case SDLK_TAB:                        want_reroll = 1;  break;
            default: break;
        }
    } else if (e->type == SDL_CONTROLLERBUTTONDOWN) {
        if (e->cbutton.button == SDL_CONTROLLER_BUTTON_X) { want_delete = 1; want_reroll = 1; }
        if (e->cbutton.button == SDL_CONTROLLER_BUTTON_A && (view == VIEW_NAME || view == VIEW_LOOK)) typed_enter = 1;
        if (e->cbutton.button == SDL_CONTROLLER_BUTTON_B && (view == VIEW_NAME || view == VIEW_LOOK)) typed_escape = 1;
    }
    // Backspace repeats while held.
    if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_BACKSPACE && view == VIEW_NAME) {
        size_t len = strlen(name);
        if (name_suggested) { name[0] = '\0'; name_suggested = 0; }
        else if (len > 0) name[len - 1] = '\0';
    }
}

static int name_ok(void) {
    for (const char* c = name; *c; c++) if (*c != ' ') return 1;
    return 0;
}

StartChoice start_menu_update(const InputState* input) {
    int enter = typed_enter, escape = typed_escape, del = want_delete, reroll = want_reroll;
    typed_enter = typed_escape = want_delete = want_reroll = 0;

    switch (view) {
        case VIEW_NAME:
            // Keys are letters here, so only Enter / Escape (or A / B) count.
            if (escape) { end_naming(); return START_NOTHING; }
            if (reroll) suggest_name();
            if (enter && name_ok()) {
                SDL_StopTextInput();
                roll_looks();
                view = VIEW_LOOK;
            }
            return START_NOTHING;

        case VIEW_LOOK:
            if (escape) { view = VIEW_NAME; SDL_StartTextInput(); return START_NOTHING; }
            if (reroll) roll_looks();
            if (input->menu_left || input->step_x < 0)
                look_cursor = (look_cursor - 1 + LOOK_CHOICES) % LOOK_CHOICES;
            if (input->menu_right || input->step_x > 0)
                look_cursor = (look_cursor + 1) % LOOK_CHOICES;
            if (enter) { view = VIEW_LIST; return START_NEW; }
            return START_NOTHING;

        case VIEW_DELETE:
            if (input->menu_cancel || escape) { view = VIEW_LIST; return START_NOTHING; }
            if (input->menu_confirm || input->interact || enter) {
                save_delete(rows[cursor]);
                view = VIEW_LIST;
                refresh();
            }
            return START_NOTHING;

        case VIEW_LIST:
            if (input->menu_up)   cursor = (cursor - 1 + row_count) % row_count;
            if (input->menu_down) cursor = (cursor + 1) % row_count;
            if (del && rows[cursor] >= 0) { view = VIEW_DELETE; return START_NOTHING; }
            if (!input->menu_confirm && !input->interact && !enter) return START_NOTHING;

            if (rows[cursor] == ROW_QUIT) return START_QUIT;
            if (rows[cursor] == ROW_NEW) {
                if (save_free_slot() < 0) return START_NOTHING;   // shown as full
                begin_naming();
                return START_NOTHING;
            }
            if (!saves[rows[cursor]].compatible) return START_NOTHING;
            chosen_slot = rows[cursor];
            return START_CONTINUE;
    }
    return START_NOTHING;
}

/* Behind the menu: the tileset's example decks, one after another, every
   deck in every palette by day and by night, slowly crossfading. */
#define SCENE_HOLD_MS 9000
#define SCENE_FADE_MS 1800

static SDL_Texture* scene_texture(SDL_Renderer* r, int index) {
    static const char* const DECKS[] = { "bridge", "crew_quarters", "engine_room", "hydroponics", "medbay_lab", "mess_cargo" };
    static const char* const PALETTES[] = { "", "variants/luxury/", "variants/military/", "variants/derelict/" };
    int deck = index % 6, light = (index / 6) % 2, pal = (index / 12) % 4;
    char path[160];
    snprintf(path, sizeof(path), "assets/starship_interiors/%sscenes/%s_%s.png", PALETTES[pal], DECKS[deck],
             light ? "night" : "day");
    return sprite_load(r, path);
}

static void draw_scene(SDL_Renderer* r, int index, Uint8 alpha, Uint32 shown_ms) {
    SDL_Texture* t = scene_texture(r, index);
    if (!t) return;
    int w = 0, h = 0;
    SDL_QueryTexture(t, NULL, NULL, &w, &h);
    if (w <= 0 || h <= 0) return;
    // Cover the screen, and drift down it while shown.
    float scale = (float)VIEW_WIDTH / w > (float)VIEW_HEIGHT / h ? (float)VIEW_WIDTH / w : (float)VIEW_HEIGHT / h;
    int dw = (int)(w * scale), dh = (int)(h * scale);
    float drift = (float)shown_ms / (SCENE_HOLD_MS + SCENE_FADE_MS);
    if (drift > 1.0f) drift = 1.0f;
    SDL_Rect dst = { (VIEW_WIDTH - dw) / 2, -(int)((dh - VIEW_HEIGHT) * drift), dw, dh };
    SDL_SetTextureAlphaMod(t, alpha);
    SDL_RenderCopy(r, t, NULL, &dst);
    SDL_SetTextureAlphaMod(t, 255);
}

static void draw_backdrop(SDL_Renderer* r) {
    static int order[48];
    static int ready = 0;
    if (!ready) {
        for (int i = 0; i < 48; i++) order[i] = i;
        for (int i = 47; i > 0; i--) { int j = rand() % (i + 1), t = order[i]; order[i] = order[j]; order[j] = t; }
        ready = 1;
    }
    Uint32 now = SDL_GetTicks();
    Uint32 period = SCENE_HOLD_MS + SCENE_FADE_MS;
    int n = (int)(now / period);
    Uint32 into = now % period;
    draw_scene(r, order[n % 48], 255, into + SCENE_FADE_MS);
    if (into > SCENE_HOLD_MS)
        draw_scene(r, order[(n + 1) % 48], (Uint8)(255 * (into - SCENE_HOLD_MS) / SCENE_FADE_MS),
                   into - SCENE_HOLD_MS);
    // Dimmed, so the menu reads over it.
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 6, 8, 14, 165);
    SDL_RenderFillRect(r, &all);
}

void start_menu_draw(SDL_Renderer* r, TTF_Font* font) {
    static char lines[SAVE_SLOTS + 2][96];
    const char* shown[SAVE_SLOTS + 2];

    draw_backdrop(r);

    if (view == VIEW_LOOK) {
        // A panel of five, each standing on a pad; the chosen one walks on the spot.
        const SDL_Color white = { 230, 230, 235, 255 }, accent = { 120, 220, 255, 255 },
                        dim = { 140, 140, 150, 255 };
        const int slot_w = 260, panel_w = slot_w * LOOK_CHOICES + 80, panel_h = 560;
        int px = (VIEW_WIDTH - panel_w) / 2, py = (VIEW_HEIGHT - panel_h) / 2;
        SDL_Rect panel = { px, py, panel_w, panel_h };
        SDL_SetRenderDrawColor(r, 14, 16, 24, 235);
        SDL_RenderFillRect(r, &panel);
        SDL_SetRenderDrawColor(r, 70, 80, 100, 255);
        SDL_RenderDrawRect(r, &panel);

        static char heading[80];
        snprintf(heading, sizeof(heading), "NEW CHARACTER - %s", name);
        draw_text(r, font, heading, px + 40, py + 30, accent, 0);
        draw_text(r, font, "How do you look?", px + 40, py + 80, white, 0);

        for (int i = 0; i < LOOK_CHOICES; i++) {
            int cx = px + 40 + i * slot_w + slot_w / 2;
            int feet = py + 380;
            int chosen = i == look_cursor;
            SDL_Rect pad = { cx - 90, feet - 210, 180, 240 };
            SDL_SetRenderDrawColor(r, chosen ? 40 : 24, chosen ? 60 : 28, chosen ? 70 : 38, 255);
            SDL_RenderFillRect(r, &pad);
            if (chosen) {
                Uint8 pulse = (Uint8)(150 + 100 * ((SDL_GetTicks() / 300) % 2));
                SDL_SetRenderDrawColor(r, 90, pulse, 140, 255);
                SDL_RenderDrawRect(r, &pad);
                SDL_Rect inner = { pad.x + 1, pad.y + 1, pad.w - 2, pad.h - 2 };
                SDL_RenderDrawRect(r, &inner);
            }
            // The sprite's tile is TILE_SCREEN wide with the feet on its bottom edge.
            deck_art_character(r, cx - TILE_SCREEN / 2, feet - TILE_SCREEN, &looks[i],
                               FACE_DOWN, chosen, (Uint32)i * 173u,
                               (SDL_Color){ 255, 255, 255, 255 });
        }
        draw_text(r, font, "Left / Right: choose   Enter: begin   Tab / X: five others   Esc: back",
                  px + 40, py + panel_h - 60, dim, 0);
        return;
    }

    if (view == VIEW_NAME) {
        static char field[64];
        int blink = (SDL_GetTicks() / 500) % 2;
        snprintf(field, sizeof(field), "%s%s", name, blink ? "_" : " ");
        const char* intro[2] = { "What do they call you?", "" };
        const char* row[1] = { field };
        draw_list_screen(r, font, "NEW CHARACTER", intro, 2, row, 1, -1,
                         "Type a name.  Enter: begin   Tab / X: another   Esc: back");
        return;
    }

    for (int i = 0; i < row_count; i++) {
        int s = rows[i];
        if (s == ROW_NEW) {
            snprintf(lines[i], sizeof(lines[i]), save_free_slot() < 0 ? "New character (no free slots)" : "New character");
        } else if (s == ROW_QUIT) {
            snprintf(lines[i], sizeof(lines[i]), "Quit");
        } else if (!saves[s].compatible) {
            snprintf(lines[i], sizeof(lines[i]), "%-20s  (from an older version)", saves[s].name);
        } else {
            const StationDef* st = geo_station(saves[s].station);
            snprintf(lines[i], sizeof(lines[i]), "%-20s  Day %-4d %-14s %d cr", saves[s].name, saves[s].day,
                     st ? st->name : "", saves[s].credits);
        }
        shown[i] = lines[i];
    }

    if (view == VIEW_DELETE) {
        static char ask[80];
        snprintf(ask, sizeof(ask), "Delete %s for good?", saves[rows[cursor]].name);
        const char* intro[1] = { ask };
        const char* row[1] = { "Enter: delete    Esc: keep" };
        draw_list_screen(r, font, "DELETE", intro, 1, row, 1, -1, "");
        return;
    }

    const char* intro[1] = { "" };
    draw_list_screen(r, font, "SPACE GAME", intro, 1, shown, row_count, cursor,
                     "Enter: play    Del / X: delete a save");
}
