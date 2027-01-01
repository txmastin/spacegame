#include "skin.h"
#include "tap.h"
#include "start_menu.h"
#include "settings_menu.h"
#include "sprite.h"
#include "save.h"
#include "geo.h"
#include "people.h"
#include "ui.h"
#include "camera.h"
#include "deck_art.h"
#include "station_draw.h"
#include "station_map.h"
#include "clock.h"
#include "world.h"
#include <stdlib.h>
#include <math.h>
#include <SDL_ttf.h>
#include "rockart.h"
#include "retro.h"

#include <stdio.h>
#include <string.h>

#define NAME_MAX_LEN 20

typedef enum { VIEW_TITLE, VIEW_LIST, VIEW_NAME, VIEW_LOOK, VIEW_DELETE,
               VIEW_ONLINE, VIEW_HOST, VIEW_JOIN, VIEW_EDIT, VIEW_PICK } View;


static View     view = VIEW_TITLE;
static SaveInfo saves[SAVE_SLOTS];
static int      rows[SAVE_SLOTS + 5];   // a slot, or ROW_NEW / ROW_ONLINE / ROW_VERSUS / ROW_QUIT
static int      row_count = 0;
static int      cursor = 0;
static int      chosen_slot = 0;
static char     name[NAME_MAX_LEN + 1];
static int      name_suggested = 0;     // still the suggestion: typing replaces it
static Appearance made;                 // the character being made
static int      look_cursor = 0;        // its row (CC_*)

// What raw events asked for this frame.
static int typed_enter = 0, typed_escape = 0, want_delete = 0, want_reroll = 0;
static int any_press = 0;           // any key, button, click or touch: leaves the title
static Uint32 title_started = 0;

enum { ROW_NEW = -1, ROW_QUIT = -2, ROW_VERSUS = -3, ROW_ONLINE = -4, ROW_SETTINGS = -5 };

/* ---- online: host or join ----

   Hosting: a port (forwarded on the router), a password if you want one
   (none: anyone with your address may join), then the character to play.
   Joining: the host's address and password, then the character to bring.
   The last ones used are kept in online.txt beside the saves. */
static int  online_cursor = 0;
static int  host_port = 27960;
static char port_text[8] = "27960";
static char join_address[128] = "";
static char join_code[16] = "";         // the host's password, as typed to join
static char host_password[16] = "";     // yours, hosting ("" none)
static int  picking_for = 0;            // START_HOST or START_JOIN
static int  pick_rows[SAVE_SLOTS], pick_count = 0;
static char* edit_buf = NULL;           // the field being typed into (VIEW_EDIT)
static size_t edit_max = 0;
static int  edit_digits = 0;            // the port: digits only
static View edit_back = VIEW_HOST;
static const char* edit_label = "";

static const char* online_file(void) {
    static char path[1024];
    char* dir = SDL_GetPrefPath("txmastin", "spacegame");
    snprintf(path, sizeof(path), "%sonline.txt", dir ? dir : "");
    SDL_free(dir);
    return path;
}

static void online_load(void) {
    static int loaded = 0;
    if (loaded) return;
    loaded = 1;
    FILE* f = fopen(online_file(), "r");
    if (!f) return;
    char line[200];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "port ", 5)) snprintf(port_text, sizeof(port_text), "%.*s", (int)sizeof(port_text) - 1, line + 5);
        else if (!strncmp(line, "address ", 8)) snprintf(join_address, sizeof(join_address), "%.*s", (int)sizeof(join_address) - 1, line + 8);
        else if (!strncmp(line, "code ", 5)) snprintf(join_code, sizeof(join_code), "%.*s", (int)sizeof(join_code) - 1, line + 5);
        else if (!strncmp(line, "password ", 9)) snprintf(host_password, sizeof(host_password), "%.*s", (int)sizeof(host_password) - 1, line + 9);
    }
    fclose(f);
}

static void online_save(void) {
    FILE* f = fopen(online_file(), "w");
    if (!f) return;
    fprintf(f, "port %s\naddress %s\ncode %s\npassword %s\n", port_text, join_address, join_code, host_password);
    fclose(f);
}

static int port_ok(void) {
    int p = atoi(port_text);
    return p >= 1024 && p <= 65535;
}

static void begin_edit(char* buf, size_t max, int digits, const char* label, View back) {
    edit_buf = buf; edit_max = max; edit_digits = digits; edit_label = label; edit_back = back;
    view = VIEW_EDIT;
    SDL_StartTextInput();
}

static void begin_pick(int purpose) {
    picking_for = purpose;
    pick_count = 0;
    for (int s = 0; s < SAVE_SLOTS; s++) if (saves[s].used && saves[s].compatible) pick_rows[pick_count++] = s;
    online_cursor = 0;
    view = VIEW_PICK;
}

int         start_menu_host_port(void) { return host_port; }
const char* start_menu_join_address(void) { return join_address; }
const char* start_menu_join_code(void) { return join_code; }
const char* start_menu_host_password(void) { return host_password; }

static void refresh(void) {
    save_list(saves);
    row_count = 0;
    for (int s = 0; s < SAVE_SLOTS; s++) if (saves[s].used) rows[row_count++] = s;
    rows[row_count++] = ROW_NEW;
    rows[row_count++] = ROW_ONLINE;
    rows[row_count++] = ROW_VERSUS;
    rows[row_count++] = ROW_SETTINGS;
    rows[row_count++] = ROW_QUIT;
    if (cursor >= row_count) cursor = row_count - 1;
}

/* ---- making a character ----

   One person, built a part at a time: their species, then (for a human) the
   head (its hair, or whatever is on it, comes with it), the skin, the hair's
   colour, the clothes (a uniform) and the clothes' colour. Left / Right turns
   through each; Randomize deals someone as the game makes up its crowds. */

enum { CC_KIND, CC_HEAD, CC_SKIN, CC_HAIR, CC_BODY, CC_OUTFIT, CC_RANDOM, CC_BEGIN, CC_ROWS };

static const Look HUMANS[] = {
    LOOK_PILOT, LOOK_ADMIRAL, LOOK_BOTANIST, LOOK_CADET, LOOK_CAPTAIN, LOOK_COOK,
    LOOK_ENGINEER, LOOK_MECHANIC, LOOK_MEDIC, LOOK_SCIENTIST, LOOK_SECURITY, LOOK_SPACEWALKER,
};
#define HUMAN_COUNT ((int)(sizeof(HUMANS) / sizeof(HUMANS[0])))
// Clothes: any of the crew's, the aliens' too; only the android's is its own.
static const Look BODIES[] = {
    LOOK_PILOT, LOOK_ADMIRAL, LOOK_BOTANIST, LOOK_CADET, LOOK_CAPTAIN, LOOK_COOK,
    LOOK_ENGINEER, LOOK_MECHANIC, LOOK_MEDIC, LOOK_SCIENTIST, LOOK_SECURITY, LOOK_SPACEWALKER,
    LOOK_ALIEN_BLUE, LOOK_ALIEN_GREEN,
};
#define BODY_COUNT ((int)(sizeof(BODIES) / sizeof(BODIES[0])))
static int body_index(int look) {
    for (int i = 0; i < BODY_COUNT; i++) if ((int)BODIES[i] == look) return i;
    return 0;
}
static const Look KINDS[] = { LOOK_PILOT, LOOK_ALIEN_BLUE, LOOK_ALIEN_GREEN, LOOK_ANDROID };
#define KIND_COUNT 4

// A colour: the art's own (0), or one of DYES turns round the wheel.
#define DYES 10
static unsigned char dye_hue(int k) { return (unsigned char)(k * 256 / (DYES + 1)); }
static int hue_dye(unsigned char hue) {
    if (!hue) return 0;
    int k = (hue * (DYES + 1) + 128) / 256;
    return k < 1 ? 1 : k > DYES ? DYES : k;
}
static Appearance last_human;   // what a human looked like, for turning back from an alien

static int human_index(int look) {
    for (int i = 0; i < HUMAN_COUNT; i++) if ((int)HUMANS[i] == look) return i;
    return 0;
}
static int kind_of(const Appearance* a) {   // the head says
    for (int k = 1; k < KIND_COUNT; k++) if ((int)KINDS[k] == a->head) return k;
    return 0;
}

static void randomize_look(void) {
    made = appearance_random((unsigned)rand());
    if (look_is_human((Look)made.head)) last_human = made;
}

// Row `row` turned one step (`dir` -1 or 1).
static void turn_row(int row, int dir) {
    int human = look_is_human((Look)made.head);
    switch (row) {
        case CC_KIND: {   // the head changes; the clothes stay, but for the android's own
            int k = (kind_of(&made) + dir + KIND_COUNT) % KIND_COUNT;
            if (human) last_human = made;
            int body = made.body == LOOK_ANDROID ? last_human.body : made.body;
            unsigned char hue = made.outfit_hue;
            if (k == 0) made = last_human;
            else made = appearance_plain(KINDS[k]);
            if (KINDS[k] != LOOK_ANDROID) made.body = (unsigned char)body;
            made.outfit_hue = hue;
            break;
        }
        case CC_HEAD:
            if (human) made.head = (unsigned char)HUMANS[(human_index(made.head) + dir + HUMAN_COUNT) % HUMAN_COUNT];
            break;
        case CC_SKIN:
            if (human) made.skin = (unsigned char)((made.skin + dir + SKIN_TONES + 1) % (SKIN_TONES + 1));
            break;
        case CC_HAIR:
            if (human) {   // as drawn, silver, then the dyes
                int k = made.flags & APPEAR_SILVER_HAIR ? 1 : made.hair_hue ? 1 + hue_dye(made.hair_hue) : 0;
                k = (k + dir + DYES + 2) % (DYES + 2);
                made.flags = (unsigned char)(k == 1 ? made.flags | APPEAR_SILVER_HAIR : made.flags & ~APPEAR_SILVER_HAIR);
                made.hair_hue = k >= 2 ? dye_hue(k - 1) : 0;
            }
            break;
        case CC_BODY:
            if (made.body != LOOK_ANDROID) made.body = (unsigned char)BODIES[(body_index(made.body) + dir + BODY_COUNT) % BODY_COUNT];
            break;
        case CC_OUTFIT: {
            int k = (hue_dye(made.outfit_hue) + dir + DYES + 1) % (DYES + 1);
            made.outfit_hue = k ? dye_hue(k) : 0;
            break;
        }
        default: break;
    }
    if (look_is_human((Look)made.head)) last_human = made;
}

// What row `row` shows (a number: which of how many), and whether it means anything for this character.
static int row_text(int row, char* out, size_t n) {
    int human = look_is_human((Look)made.head);
    int at = 0, of = 0;
    switch (row) {
        case CC_KIND:   at = kind_of(&made); of = KIND_COUNT; break;
        case CC_HEAD:   at = human_index(made.head); of = HUMAN_COUNT; break;
        case CC_SKIN:   at = made.skin <= SKIN_TONES ? made.skin : 0; of = SKIN_TONES + 1; break;
        case CC_HAIR:   // as drawn, silver, then the dyes
            at = made.flags & APPEAR_SILVER_HAIR ? 1 : made.hair_hue ? 1 + hue_dye(made.hair_hue) : 0;
            of = DYES + 2;
            break;
        case CC_BODY:   at = body_index(made.body); of = BODY_COUNT; break;
        case CC_OUTFIT: at = hue_dye(made.outfit_hue); of = DYES + 1; break;
        default: out[0] = 0; return 1;
    }
    int live = human || row == CC_KIND || row == CC_OUTFIT || (row == CC_BODY && made.body != LOOK_ANDROID);
    if (live) snprintf(out, n, "%d / %d", at + 1, of);
    else      snprintf(out, n, "-");
    return live;
}

static void roll_looks(void) {   // a new character: someone at random to start from
    last_human = appearance_random_in((unsigned)rand(), LOOK_PILOT);
    randomize_look();
    look_cursor = 0;
}

static void suggest_name(void) {
    people_random_name(name, sizeof(name));
    name_suggested = 1;
}

static void backdrop_build(void);

void start_menu_open(void) {
    backdrop_build();
    view = VIEW_TITLE;
    title_started = SDL_GetTicks();
    any_press = 0;
    cursor = 0;
    refresh();
}

int         start_menu_slot(void) { return chosen_slot; }
const char* start_menu_name(void) { return name; }
Appearance  start_menu_look(void) { return made; }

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
    if ((e->type == SDL_KEYDOWN && !e->key.repeat) || e->type == SDL_MOUSEBUTTONDOWN ||
        e->type == SDL_CONTROLLERBUTTONDOWN || e->type == SDL_FINGERDOWN)
        any_press = 1;
    if (e->type == SDL_TEXTINPUT && view == VIEW_EDIT && edit_buf) {
        for (const char* c = e->text.text; *c; c++) {
            size_t len = strlen(edit_buf);
            int fits = edit_digits ? (*c >= '0' && *c <= '9') : (*c > 32 && *c < 127);   // no spaces in an address
            if (fits && len + 1 < edit_max) { edit_buf[len] = *c; edit_buf[len + 1] = '\0'; }
        }
    }
    if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_BACKSPACE && view == VIEW_EDIT && edit_buf) {
        size_t len = strlen(edit_buf);
        if (len > 0) edit_buf[len - 1] = '\0';
    }
    if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_v && (e->key.keysym.mod & KMOD_CTRL) &&
        view == VIEW_EDIT && edit_buf && SDL_HasClipboardText()) {   // an address pasted in
        char* clip = SDL_GetClipboardText();
        for (const char* c = clip; c && *c; c++) {
            size_t len = strlen(edit_buf);
            int fits = edit_digits ? (*c >= '0' && *c <= '9') : (*c > 32 && *c < 127);
            if (fits && len + 1 < edit_max) { edit_buf[len] = *c; edit_buf[len + 1] = '\0'; }
        }
        SDL_free(clip);
    }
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
        if (e->cbutton.button == SDL_CONTROLLER_BUTTON_A && (view == VIEW_NAME || view == VIEW_LOOK || view == VIEW_EDIT)) typed_enter = 1;
        if (e->cbutton.button == SDL_CONTROLLER_BUTTON_B && (view == VIEW_NAME || view == VIEW_LOOK || view == VIEW_EDIT)) typed_escape = 1;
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
    int pressed = any_press;
    typed_enter = typed_escape = want_delete = want_reroll = any_press = 0;
    if (settings_menu_is_open()) { settings_menu_update(input); return START_NOTHING; }

    switch (view) {
        case VIEW_TITLE:
            // The press that leaves the title does nothing else.
            if (pressed) { view = VIEW_LIST; cursor = 0; refresh(); }
            return START_NOTHING;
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
            if (reroll) randomize_look();
            if (input->menu_up)   look_cursor = (look_cursor - 1 + CC_ROWS) % CC_ROWS;
            if (input->menu_down) look_cursor = (look_cursor + 1) % CC_ROWS;
            if (input->menu_left  || input->step_x < 0) turn_row(look_cursor, -1);
            if (input->menu_right || input->step_x > 0) turn_row(look_cursor, 1);
            if (enter || input->menu_confirm) {
                if (look_cursor == CC_BEGIN) { view = VIEW_LIST; return START_NEW; }
                if (look_cursor == CC_RANDOM) randomize_look();
                else turn_row(look_cursor, 1);   // a click on a part: its next
            }
            return START_NOTHING;

        case VIEW_ONLINE: {
            int n = 3;   // host, join, back
            if (input->menu_up)   online_cursor = (online_cursor - 1 + n) % n;
            if (input->menu_down) online_cursor = (online_cursor + 1) % n;
            if (input->menu_cancel || escape) { view = VIEW_LIST; return START_NOTHING; }
            if (!input->menu_confirm && !input->interact && !enter) return START_NOTHING;
            if (online_cursor == 0) { view = VIEW_HOST; online_cursor = 0; }
            else if (online_cursor == 1) { view = VIEW_JOIN; online_cursor = join_address[0] ? 2 : 0; }
            else view = VIEW_LIST;
            return START_NOTHING;
        }
        case VIEW_HOST: {
            int n = 4;   // port, password, start, back
            if (input->menu_up)   online_cursor = (online_cursor - 1 + n) % n;
            if (input->menu_down) online_cursor = (online_cursor + 1) % n;
            if (input->menu_cancel || escape) { view = VIEW_ONLINE; online_cursor = 0; return START_NOTHING; }
            if (!input->menu_confirm && !input->interact && !enter) return START_NOTHING;
            if (online_cursor == 0) begin_edit(port_text, sizeof(port_text), 1, "Port", VIEW_HOST);
            else if (online_cursor == 1) begin_edit(host_password, sizeof(host_password), 0, "Password", VIEW_HOST);
            else if (online_cursor == 2 && port_ok()) begin_pick(START_HOST);
            else if (online_cursor == 3) { view = VIEW_ONLINE; online_cursor = 0; }
            return START_NOTHING;
        }
        case VIEW_JOIN: {
            int n = 4;   // address, code, join, back
            if (input->menu_up)   online_cursor = (online_cursor - 1 + n) % n;
            if (input->menu_down) online_cursor = (online_cursor + 1) % n;
            if (input->menu_cancel || escape) { view = VIEW_ONLINE; online_cursor = 1; return START_NOTHING; }
            if (!input->menu_confirm && !input->interact && !enter) return START_NOTHING;
            if (online_cursor == 0) begin_edit(join_address, sizeof(join_address), 0, "Host's address", VIEW_JOIN);
            else if (online_cursor == 1) begin_edit(join_code, sizeof(join_code), 0, "Password", VIEW_JOIN);
            else if (online_cursor == 2 && join_address[0]) begin_pick(START_JOIN);
            else if (online_cursor == 3) { view = VIEW_ONLINE; online_cursor = 1; }
            return START_NOTHING;
        }
        case VIEW_EDIT:
            if (enter || escape) {   // typed straight in: kept either way
                SDL_StopTextInput();
                view = edit_back;
                edit_buf = NULL;
            }
            return START_NOTHING;
        case VIEW_PICK: {
            int n = pick_count + 1;   // the saves, back
            if (input->menu_up)   online_cursor = (online_cursor - 1 + n) % n;
            if (input->menu_down) online_cursor = (online_cursor + 1) % n;
            View back = picking_for == START_HOST ? VIEW_HOST : VIEW_JOIN;
            if (input->menu_cancel || escape) { view = back; online_cursor = 0; return START_NOTHING; }
            if (!input->menu_confirm && !input->interact && !enter) return START_NOTHING;
            if (online_cursor >= pick_count) { view = back; online_cursor = 0; return START_NOTHING; }
            chosen_slot = pick_rows[online_cursor];
            host_port = atoi(port_text);
            online_save();
            view = VIEW_LIST;
            return (StartChoice)picking_for;
        }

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
            if (rows[cursor] == ROW_VERSUS) return START_VERSUS;
            if (rows[cursor] == ROW_SETTINGS) { settings_menu_open(); return START_NOTHING; }
            if (rows[cursor] == ROW_ONLINE) { online_load(); view = VIEW_ONLINE; online_cursor = 0; return START_NOTHING; }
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

/* Behind the menu: the real stations, built fresh from the shared layouts
   each time the menu opens, so a change made in decorate mode shows here
   too. A camera drifts past one bar, shop or hall after another, at a
   random hour, with the people going about it. A dip to black between. */
#define SHOT_MS      11000
#define SHOT_FADE_MS   900
#define SHOT_MAX       96

static int shot_station[SHOT_MAX], shot_x[SHOT_MAX], shot_y[SHOT_MAX];
static int shot_count = 0, shot_index = -1, shot_drift = 1;
static Uint32 shot_started = 0, backdrop_last = 0;

static void backdrop_build(void) {
    station_map_init();       // reads assets/layouts as they are now
    people_generate();
    clock_start();
    shot_count = 0;
    for (int s = 0; s < GEO_STATION_COUNT; s++)
        for (int b = 0; b < station_map_building_count_in(s) && shot_count < SHOT_MAX; b++) {
            const Building* bd = station_map_building_in(s, b);
            if (bd->dest == DEST_NONE) continue;
            shot_station[shot_count] = s;
            shot_x[shot_count] = (bd->x0 + bd->x1 + 1) * TILE_SCREEN / 2;
            shot_y[shot_count] = (bd->y0 + bd->y1 + 1) * TILE_SCREEN / 2;
            shot_count++;
        }
    for (int i = shot_count - 1; i > 0; i--) {
        int j = rand() % (i + 1), t;
        t = shot_station[i]; shot_station[i] = shot_station[j]; shot_station[j] = t;
        t = shot_x[i]; shot_x[i] = shot_x[j]; shot_x[j] = t;
        t = shot_y[i]; shot_y[i] = shot_y[j]; shot_y[j] = t;
    }
    shot_index = -1;
}

static void next_shot(void) {
    shot_index = (shot_index + 1) % shot_count;
    station_map_set_current(shot_station[shot_index]);
    // Mostly by day; now and then the lights are down.
    int hour = rand() % 4 == 0 ? (22 + rand() % 7) % 24 : 7 + rand() % 14;
    world.time.minutes = (unsigned)(MINUTES_PER_DAY + hour * 60 + (rand() % 12) * 5);
    people_motion_reset();    // everyone where the hour has put them
    shot_drift = rand() % 2 ? 1 : -1;
    shot_started = SDL_GetTicks();
}

static void draw_backdrop(SDL_Renderer* r, TTF_Font* font) {
    SDL_SetRenderDrawColor(r, 6, 8, 14, 255);
    SDL_RenderClear(r);
    if (shot_count == 0) return;
    Uint32 now = SDL_GetTicks();
    if (shot_index < 0 || now - shot_started >= SHOT_MS) next_shot();
    float dt = backdrop_last ? (now - backdrop_last) / 1000.0f : 0.0f;
    if (dt > 0.1f) dt = 0.1f;
    backdrop_last = now;
    people_motion_update(dt, -1000, -1000, -1);

    // A slow drift sideways across the place.
    Uint32 into = now - shot_started;
    float t = (float)into / SHOT_MS - 0.5f;
    int cx = shot_x[shot_index] + (int)(shot_drift * t * 4.0f * TILE_SCREEN);
    // Low on the screen, under the menu panel.
    station_draw_hold_camera(1, cx - VIEW_WIDTH / 2, shot_y[shot_index] - VIEW_HEIGHT * 2 / 3);
    station_draw_world(r, font, NULL);
    station_draw_hold_camera(0, 0, 0);

    // Dimmed, so the menu reads over it; darker still at each cut.
    int dark = 140;
    if (into < SHOT_FADE_MS) dark += (255 - dark) * (int)(SHOT_FADE_MS - into) / SHOT_FADE_MS;
    else if (into > SHOT_MS - SHOT_FADE_MS) dark += (255 - dark) * (int)(into - (SHOT_MS - SHOT_FADE_MS)) / SHOT_FADE_MS;
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 6, 8, 14, (Uint8)dark);
    SDL_RenderFillRect(r, &all);
    retro_veil(r);
}

/* ---- the title: the name fading in over the stations ---- */

#define TITLE_FONT "assets/fonts/VCR_OSD_MONO_1.001.ttf"
#define LOGO_SIZE 84
#define FADE_MS 1800

// Both words of the name, a deep teal.
static const SDL_Color LOGO = { 70, 156, 141, 255 };

static TTF_Font* title_font(int big) {
    static TTF_Font* fonts[2];
    static int tried[2];
    if (!tried[big]) { tried[big] = 1; fonts[big] = TTF_OpenFont(TITLE_FONT, big ? LOGO_SIZE : 24); }
    return fonts[big];
}

// A word drawn centred on x, its top at y, faded by alpha.
// Made once each and kept: the title's few words are the same every frame.
#define TITLE_WORDS 12
static struct { TTF_Font* f; SDL_Renderer* r; Uint32 rgb; char text[48]; SDL_Texture* t; int w, h; } title_cache[TITLE_WORDS];
static int title_next = 0;

static void title_word(SDL_Renderer* r, TTF_Font* f, const char* text, int cx, int y, SDL_Color c, Uint8 alpha) {
    Uint32 rgb = ((Uint32)c.r << 16) | ((Uint32)c.g << 8) | c.b;
    int k = -1;
    for (int i = 0; i < TITLE_WORDS && k < 0; i++)
        if (title_cache[i].t && title_cache[i].f == f && title_cache[i].r == r && title_cache[i].rgb == rgb &&
            strcmp(title_cache[i].text, text) == 0) k = i;
    if (k < 0) {
        if (strlen(text) >= sizeof(title_cache[0].text)) return;
        SDL_Surface* s = TTF_RenderText_Blended(f, text, c);
        if (!s) return;
        SDL_Texture* t = SDL_CreateTextureFromSurface(r, s);
        if (!t) { SDL_FreeSurface(s); return; }
        k = title_next;
        title_next = (title_next + 1) % TITLE_WORDS;
        if (title_cache[k].t) SDL_DestroyTexture(title_cache[k].t);
        title_cache[k].f = f; title_cache[k].r = r; title_cache[k].rgb = rgb;
        snprintf(title_cache[k].text, sizeof(title_cache[k].text), "%s", text);
        title_cache[k].t = t; title_cache[k].w = s->w; title_cache[k].h = s->h;
        SDL_FreeSurface(s);
    }
    {
        SDL_SetTextureAlphaMod(title_cache[k].t, alpha);
        SDL_Rect dst = { cx - title_cache[k].w / 2, y, title_cache[k].w, title_cache[k].h };
        SDL_RenderCopy(r, title_cache[k].t, NULL, &dst);
    }
}

/* One of the belt's own asteroids, `size` across (the rock, not its frame),
   turning slowly; `which` picks the rock and the way it turns. */
static void title_asteroid(SDL_Renderer* r, float cx, float cy, float size, Uint8 alpha, Uint32 now, int which) {
    const SpriteSheet* art = which ? rock_art(ORE_SILICA, 1) : rock_art(ORE_SILICA, 0);
    SDL_Texture* t = art ? sprite_load(r, art->path) : NULL;
    if (!t) return;
    float frame = art->frame_w > 0 ? (float)art->frame_w : 700.0f;
    float scale = size / (frame * rock_ink_fraction(art));
    float spin = (which ? -1.0f : 1.0f) * now / (which ? 7000.0f : 9000.0f) + which * 1.3f;
    sprite_draw_frame(r, t, art->frame_w, art->frame_h, 0, cx, cy, scale, spin,
                      (SDL_Color){ 255, 255, 255, alpha });
}

static void draw_title(SDL_Renderer* r, TTF_Font* font) {
    Uint32 now = SDL_GetTicks(), into = now - title_started;
    // Out of black, and the logo with it.
    float k = into >= FADE_MS ? 1.0f : (float)into / FADE_MS;
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 6, 8, 14, (Uint8)(255 - 85 * k));
    SDL_RenderFillRect(r, &all);
    retro_veil(r);

    TTF_Font* big = title_font(1) ? title_font(1) : font;
    TTF_Font* small = title_font(0) ? title_font(0) : font;
    Uint8 a = (Uint8)(255 * k);
    // Capitals' height, and how far below a rendered line's top they start.
    int miny = 0, maxy = 0, adv = 0, gx = 0, gx2 = 0;
    int letter = TTF_GlyphMetrics(big, 'E', &gx, &gx2, &miny, &maxy, &adv) == 0 ? maxy : TTF_FontAscent(big);
    int cap_top = TTF_FontAscent(big) - letter;
    int line = TTF_FontHeight(big);
    int kepler_w = 0, belt_w = 0, h = 0;
    TTF_SizeText(big, "KEPLER", &kepler_w, &h);
    TTF_SizeText(big, "BELT", &belt_w, &h);

    /* As drawn on the sketch: "Kepler" with a small rock just after it, the
       rock's foot on the word's baseline. Under the K, a big rock, its left
       edge in line with the K and its top just under that baseline; "Belt"
       tucked in to its right, the tops of the rock and of "Belt" level, the
       two lines close. */
    float small_rock = letter * 0.7f, big_rock = letter * 1.75f, gap = letter * 0.15f;
    int belt_dx = (int)(big_rock + gap);
    int width = kepler_w + (int)(gap + small_rock);
    if (belt_dx + belt_w > width) width = belt_dx + belt_w;
    int tall = (int)(letter * 1.05f + big_rock);
    int left = (VIEW_WIDTH - width) / 2;
    int kepler_caps = VIEW_HEIGHT / 2 - tall / 2 - 50;          // where Kepler's capitals start
    int baseline = kepler_caps + letter;
    int belt_caps = baseline + (int)(letter * 0.18f);
    int rock_top = baseline + (int)(letter * 0.05f);
    title_word(r, big, "KEPLER", left + kepler_w / 2, kepler_caps - cap_top, LOGO, a);
    title_word(r, big, "BELT", left + belt_dx + belt_w / 2, belt_caps - cap_top, LOGO, a);
    title_asteroid(r, left + kepler_w + gap + small_rock / 2, baseline - small_rock / 2,
                   small_rock, a, now, 1);
    title_asteroid(r, left + big_rock / 2, rock_top + big_rock / 2, big_rock, a, now, 0);
    int belt_y = rock_top + (int)big_rock - line + 20;   // the prompt goes under the big rock

    // Once it's in: the prompt, breathing.
    if (into > FADE_MS / 2) {
        float p = into >= FADE_MS * 3 / 2 ? 1.0f : (float)(into - FADE_MS / 2) / FADE_MS;
        float breathe = 0.6f + 0.4f * sinf(now / 450.0f);
        // Through draw_text, like every other line: with the retro filter on it
        // is kept back and drawn sharp over it (the logo goes through the filter).
        const char* prompt = "Press any key to continue";
        int pw = 0, ph = 0;
        TTF_SizeText(small, prompt, &pw, &ph);
        draw_text(r, small, prompt, VIEW_WIDTH / 2 - pw / 2, belt_y + line + 70,
                  (SDL_Color){ 190, 200, 210, (Uint8)(255 * p * breathe) }, 0);
    }
}

void start_menu_draw(SDL_Renderer* r, TTF_Font* font) {
    static char lines[SAVE_SLOTS + 5][160];
    const char* shown[SAVE_SLOTS + 5];

    draw_backdrop(r, font);
    if (view == VIEW_TITLE) { draw_title(r, font); return; }

    if (view == VIEW_LOOK) {
        /* The character large on a pad at the left, walking on the spot, and
           under it the four ways they face; the parts down the right. */
        const SDL_Color white = { 230, 230, 235, 255 }, accent = SKIN_ACCENT,
                        dim = { 140, 140, 150, 255 }, off = { 95, 95, 105, 255 };
        const int panel_w = 1240, panel_h = 720;
        int px = (VIEW_WIDTH - panel_w) / 2, py = (VIEW_HEIGHT - panel_h) / 2;
        SDL_Rect panel = { px, py, panel_w, panel_h };
        skin_panel(r, panel, SKIN_CARD, 255);

        static char heading[80];
        snprintf(heading, sizeof(heading), "NEW CHARACTER - %s", name);
        draw_text(r, font, heading, px + 40, py + 30, accent, 0);

        // Large: two and a half times a person on the deck, about the feet.
        SDL_Rect pad = { px + 40, py + 90, 440, 400 };
        skin_button(r, pad, SKIN_BUTTON_NORMAL);
        int cx = pad.x + pad.w / 2, feet = pad.y + pad.h - 30;
        int w1 = 16 * TILE_SCALE, h1 = 32 * TILE_SCALE;
        deck_art_character_posed(r, cx - TILE_SCREEN / 2, feet - TILE_SCREEN, &made, FACE_DOWN, 1, 0,
                                 (SDL_Color){ 255, 255, 255, 255 }, 0, w1 * 3 / 2, h1 * 3 / 2);
        static const Facing ways[4] = { FACE_DOWN, FACE_LEFT, FACE_UP, FACE_RIGHT };
        for (int i = 0; i < 4; i++) {
            int wx = pad.x + 55 + i * 110;
            deck_art_character(r, wx - TILE_SCREEN / 2, py + 640 - TILE_SCREEN, &made, ways[i], 0, 0,
                               (SDL_Color){ 255, 255, 255, 255 });
        }

        static const char* const LABELS[CC_ROWS] = { "Species", "Head", "Skin", "Hair colour", "Clothes",
                                                     "Clothes colour", "Randomize", "Begin" };
        tap_group(look_cursor, TAP_LIST, 1, 0);
        int rx = px + 540, rw = panel_w - 580, ry = py + 90, rh = 62;
        for (int i = 0; i < CC_ROWS; i++) {
            SDL_Rect row = { rx, ry + i * (rh + 8) + (i >= CC_RANDOM ? 24 : 0), rw, rh };
            tap_item(row, i);
            int chosen = i == look_cursor;
            char value[48];
            int live = row_text(i, value, sizeof(value));
            skin_button(r, row, chosen ? SKIN_BUTTON_ON : SKIN_BUTTON_NORMAL);
            int ty = row.y + (rh - TTF_FontHeight(font)) / 2;
            if (i >= CC_RANDOM) {
                int tw = 0, th = 0;
                TTF_SizeText(font, LABELS[i], &tw, &th);
                draw_text(r, font, LABELS[i], row.x + rw / 2 - tw / 2, ty, chosen ? accent : white, 0);
                continue;
            }
            draw_text(r, font, LABELS[i], row.x + 24, ty, live ? white : off, 0);
            char shown[64];
            snprintf(shown, sizeof(shown), live ? "<  %s  >" : "%s", value);
            int tw = 0, th = 0;
            TTF_SizeText(font, shown, &tw, &th);
            draw_text(r, font, shown, row.x + rw - 24 - tw, ty, live ? (chosen ? accent : white) : off, 0);
        }
        draw_text(r, font, "Up / Down: part   Left / Right: change   Tab / X: randomize   Esc: back",
                  px + 40, py + panel_h - 50, dim, 0);
        return;
    }

    if (view == VIEW_ONLINE) {
        const char* intro[1] = { "" };
        const char* row[3] = { "Host a game", "Join a game", "Back" };
        draw_list_screen(r, font, "PLAY ONLINE", intro, 1, row, 3, online_cursor, "Enter: choose   Esc: back");
        return;
    }
    if (view == VIEW_HOST) {
        static char port_row[48], pw_row[48];
        snprintf(port_row, sizeof(port_row), "Port      %s%s", port_text, port_ok() ? "" : "  (1024 to 65535)");
        snprintf(pw_row, sizeof(pw_row), "Password  %s", host_password[0] ? host_password : "none");
        const char* intro[1] = { "" };
        const char* row[4] = { port_row, pw_row, "Choose a character and open the game", "Back" };
        draw_list_screen(r, font, "HOST A GAME", intro, 1, row, 4, online_cursor, "Enter: choose or change   Esc: back");
        return;
    }
    if (view == VIEW_JOIN) {
        static char a_row[160], c_row[48];
        snprintf(a_row, sizeof(a_row), "Address   %s", join_address[0] ? join_address : "-");
        snprintf(c_row, sizeof(c_row), "Password  %s", join_code[0] ? join_code : "none");
        const char* intro[1] = { "" };
        const char* row[4] = { a_row, c_row, "Choose a character and join", "Back" };
        draw_list_screen(r, font, "JOIN A GAME", intro, 1, row, 4, online_cursor, "Enter: choose or change   Esc: back");
        return;
    }
    if (view == VIEW_EDIT) {
        static char field[160];
        int blink = (SDL_GetTicks() / 500) % 2;
        snprintf(field, sizeof(field), "%s%s", edit_buf ? edit_buf : "", blink ? "_" : " ");
        const char* intro[2] = { edit_label, "" };
        const char* row[1] = { field };
        draw_list_screen(r, font, picking_for == START_HOST || edit_back == VIEW_HOST ? "HOST A GAME" : "JOIN A GAME",
                         intro, 2, row, 1, -1, "Ctrl+V: paste   Enter: done");
        return;
    }
    if (view == VIEW_PICK) {
        for (int i = 0; i < pick_count; i++) {
            int s = pick_rows[i];
            snprintf(lines[i], sizeof(lines[i]), "%-20s  Day %-4d %d cr", saves[s].name, saves[s].day, saves[s].credits);
            shown[i] = lines[i];
        }
        snprintf(lines[pick_count], sizeof(lines[pick_count]), "Back");
        shown[pick_count] = lines[pick_count];
        const char* intro[2] = { picking_for == START_HOST ? "Who do you play? The world is this character's."
                                                           : "Who do you bring? What they earn comes home with them.", "" };
        draw_list_screen(r, font, picking_for == START_HOST ? "HOST A GAME" : "JOIN A GAME", intro, 2,
                         shown, pick_count + 1, online_cursor, pick_count ? "Enter: go   Esc: back" : "Make a character first.   Esc: back");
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
        } else if (s == ROW_ONLINE) {
            snprintf(lines[i], sizeof(lines[i]), "Play online");
        } else if (s == ROW_VERSUS) {
            snprintf(lines[i], sizeof(lines[i]), "Versus (two players)");
        } else if (s == ROW_SETTINGS) {
            snprintf(lines[i], sizeof(lines[i]), "Settings");
        } else if (s == ROW_QUIT) {
            snprintf(lines[i], sizeof(lines[i]), "Quit");
        } else if (!saves[s].compatible) {
            snprintf(lines[i], sizeof(lines[i]), "%-20s  (from an older version)", saves[s].name);
        } else {
            const char* where = saves[s].station == SAVE_AT_ASTEROID ? "An asteroid"
                              : saves[s].station == SAVE_AT_HIDEOUT  ? "Pirate hideout"
                              : geo_station(saves[s].station)->name;
            snprintf(lines[i], sizeof(lines[i]), "%-20s  Day %-4d %-14s %d cr", saves[s].name, saves[s].day,
                     where, saves[s].credits);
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
    draw_list_screen(r, font, "KEPLER BELT", intro, 1, shown, row_count, cursor,
                     "Enter: play    Del / X: delete a save");
    settings_menu_draw(r, font);   // over the list, when it is open
}
