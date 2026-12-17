#include "station_mode.h"
#include "station_draw.h"
#include "station_map.h"
#include "people.h"
#include "talk.h"
#include "travel.h"
#include "walker.h"
#include "world.h"
#include "save.h"
#include "ui.h"
#include "mission.h"
#include "hangar.h"
#include "lounge.h"
#include "contracts.h"
#include "ship.h"
#include "input.h"
#include "cargo.h"
#include "camera.h"
#include "decorate_mode.h"
#include "cave.h"
#include "clock.h"
#include "flight.h"
#include "artifact.h"
#include "debug_view.h"
#include "job.h"
#include "bay.h"
#include <string.h>
#include "combat.h"
#include "fight_draw.h"
#include "skills.h"
#include "gear.h"
#include <stdlib.h>
#include "credits.h"

#include <SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

/* On foot. You walk a station's decks tile by tile; facing a counter or a
   person and pressing interact opens a screen over the room. The shop screens
   are the ones the station always had; conversations and travel are new. */

typedef enum {
    SCREEN_NONE,     // walking
    SCREEN_SHOP,     // one of the counters, see open_dest
    SCREEN_TALK,
    SCREEN_TRAVEL,
    SCREEN_PAUSE,
    SCREEN_COUNTER,   // a shop's curios, before its usual screen
    SCREEN_FIGHT,     // a fight on the tiles where you stand
    SCREEN_CHARACTER, // your skills, from the pause menu
    SCREEN_ARMORY,    // weapons and armor for on foot
    SCREEN_BOARD,     // the contract board: local work
    SCREEN_JOBS,      // your jobs, from the pause menu
    SCREEN_ACROSS     // at a staffed counter: do business, or talk
} Screen;

// SCREEN_ACROSS: what the counter is, and who stands behind it.
static int         across_cursor = 0;
static int         across_person = -1;
static StationDest across_dest = DEST_NONE;
static int         across_building = -1;
static int         across_district = -1;

/* The contract board: local work, pinned up by people around here. */
#define BOARD_ROWS 12
static int  board_rows[BOARD_ROWS];   // jobs
static int  board_row_count = 0;
static int  board_cursor = 0;
static int  board_district = -1;

/* A fight's own controls: whose turn it is, and what you are choosing. */
static FightView fight_view = FIGHT_VIEW_WATCH;
static int fight_selected = 0;
static int fight_cursor_x, fight_cursor_y;
static int fight_target = 0;   // index into the current targets
enum { FIGHT_MOVE, FIGHT_ATTACK, FIGHT_WAIT, FIGHT_SWITCH, FIGHT_OPTION_COUNT };

/* Health comes back slowly with time: a point every few game minutes. */
#define REGEN_MINUTES 12
static unsigned regen_from = 0;

static int armory_selected = 0;
static void build_armory(void);

/* The counter menu: the shop itself first, then what is on its shelf, then
   what you could sell it. */
#define COUNTER_MAX 16
typedef enum { COUNTER_SHOP, COUNTER_BUY, COUNTER_SELL } CounterRowKind;
static CounterRowKind counter_kind[COUNTER_MAX];
static int  counter_artifact[COUNTER_MAX];
static char counter_label[COUNTER_MAX][96];
static int  counter_count = 0;
static int  counter_selected = 0;
static StationDest counter_dest = DEST_NONE;
static int  counter_building = -1;

/* The same pause menu as in flight, so the settings can be changed from
   either half of the game. */
enum { PAUSE_RESUME, PAUSE_JOBS, PAUSE_CHARACTER, PAUSE_FLIGHT, PAUSE_CAMERA, PAUSE_EXIT, PAUSE_OPTION_COUNT };
static int pause_selected = 0;
static int pause_from = 0;   // the screen under the pause menu (a Screen)
static int quit_requested = 0;

static Walker player;
static Uint32 last_tick = 0;

static Screen screen = SCREEN_NONE;
static StationDest open_dest = DEST_NONE;
static int open_building = -1;   // the bar whose roster is open

static int board_selected = 0;
static MissionFaction board_tab = MFACTION_DEVELOPMENT;   /* whose office is open */
static int hangar_selected = 0;
static int outfitter_selected = 0;
static int shipyard_selected = 0;
static int lounge_selected = 0;
static int launch_requested = 0;

/* Set when a purchase could be fitted right now, so the store can ask. */
static int install_prompt_item = -1;
static int install_yes = 1;

static int talk_selected = 0;

static TravelOption travel[TRAVEL_MAX_OPTIONS];
static int travel_count = 0;
static int travel_selected = 0;
static StationDest travel_via = DEST_NONE;

/* Fast travel cuts through black: a quick fade out, the move made while the
   screen is dark, then a fade back in at the other end. Input waits. */
#define FADE_OUT_MS 450
#define FADE_IN_MS  600

typedef enum { FADE_NONE, FADE_OUT, FADE_IN } FadePhase;
typedef enum { ARRIVE_TRAVEL, ARRIVE_COURSE, ARRIVE_KNOCKED_OUT } ArrivalKind;

static FadePhase   fade = FADE_NONE;
static Uint32      fade_started = 0;
static ArrivalKind arrival_kind;
static TravelOption arrival_travel;           // ARRIVE_TRAVEL
static int         arrival_station, arrival_minutes;   // ARRIVE_COURSE
static char        fade_caption[96];

static void start_fade(const char* caption);

/* A line shown for a few seconds, e.g. "Not enough credits." */
static char notice[96];
static Uint32 notice_until = 0;

/* Button names for prompts, following whichever device is plugged in. */
static int pad(void) { return input_controller_connected(); }
static const char* use_key(void)  { return pad() ? "A" : "E"; }
static const char* back_key(void) { return pad() ? "B" : "ESC"; }
static const char* walk_hint(void) {
    return pad() ? "STICK move   B run   A use" : "WASD move   SHIFT run   E use";
}

static void show_notice(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(notice, sizeof(notice), fmt, args);
    va_end(args);
    notice_until = SDL_GetTicks() + 2500;
}

int station_take_launch_request(void) {
    int requested = launch_requested;
    launch_requested = 0;
    return requested;
}

int station_take_quit_request(void) {
    int requested = quit_requested;
    quit_requested = 0;
    return requested;
}

int station_mode_is_paused(void) {
    return screen == SCREEN_PAUSE || debug_view_open() || decorate_mode_is_open();
}

int station_board_is_open(void) {
    return screen != SCREEN_NONE;
}

// Copies where the player stands into the world record, so it is saved.
static void remember_position(void) {
    world.player.foot_x = player.x;
    world.player.foot_y = player.y;
    world.player.foot_facing = player.facing;
    world.player.foot_valid = 1;
}

// In front of the counter you arrived by, facing it.
static void place_at_arrival(int district, StationDest via) {
    int x, y;
    if (!station_map_arrival(district, via, &x, &y) &&
        !station_map_arrival(geo_port_district(station_map_current()), DEST_HANGAR, &x, &y)) {
        x = y = 1;
    }
    // Facing whatever you came to use.
    Facing facing = FACE_DOWN;
    if      (station_map_dest(x, y - 1) != DEST_NONE) facing = FACE_UP;
    else if (station_map_dest(x, y + 1) != DEST_NONE) facing = FACE_DOWN;
    else if (station_map_dest(x - 1, y) != DEST_NONE) facing = FACE_LEFT;
    else if (station_map_dest(x + 1, y) != DEST_NONE) facing = FACE_RIGHT;
    walker_place(&player, x, y, facing);
    remember_position();
}

static void close_screens(void) {
    screen = SCREEN_NONE;
    open_dest = DEST_NONE;
    install_prompt_item = -1;
    talk_end();
}

void station_mode_reset(void) {
    // Back at a port, however you got here: any cave is behind you.
    if (cave_is_inside()) cave_leave();
    // Whether you docked or were towed in, you step off in the hangar.
    station_map_set_current(world.player.station);
    world.player.visited |= 1u << world.player.station;
    place_at_arrival(geo_port_district(world.player.station), DEST_HANGAR);
    // Better still: beside the ship you came in on.
    int berth = bay_berth_of_fleet(ship_fleet_active());
    if (berth >= 0) {
        int x, y, toward;
        station_map_berth_front(berth, &x, &y, &toward);
        if (station_map_walkable(x, y)) {
            walker_place(&player, x, y, toward < 0 ? FACE_UP : FACE_DOWN);
            remember_position();
        }
    }
    last_tick = SDL_GetTicks();

    close_screens();
    launch_requested = 0;

    contracts_build(board_tab, 0);
    board_selected = contracts_first_selectable();

    hangar_build_loadout();
    hangar_selected = hangar_default_row();
    hangar_build_store();
    outfitter_selected = hangar_first_selectable();
    hangar_build_shipyard();
    shipyard_selected = hangar_first_selectable();
}

/* Into a cave (cave_enter has made it): just inside the arch, looking in. */
void station_mode_enter_cave(void) {
    close_screens();
    launch_requested = 0;
    station_map_set_current(STATION_MAP_CAVE);
    int ex, ey;
    if (!station_map_cave_exit(&ex, &ey)) { ex = 2; ey = 2; }
    walker_place(&player, ex, ey + 2, FACE_DOWN);   // below both rows of the front
    remember_position();
    last_tick = SDL_GetTicks();
    regen_from = world.time.minutes;
}

void station_mode_restore(void) {
    // Saved partway through a cave: back into it, where you stood.
    if (cave_is_inside()) {
        PlayerRecord saved = world.player;
        cave_restore();
        station_mode_enter_cave();
        if (saved.foot_valid && station_map_walkable(saved.foot_x, saved.foot_y)) {
            walker_place(&player, saved.foot_x, saved.foot_y, saved.foot_facing);
            remember_position();
        }
        return;
    }
    // The reset records the hangar as where you stand, so keep the saved
    // spot aside first.
    PlayerRecord saved = world.player;
    station_mode_reset();

    // Put them back where the save left them, if that spot still makes sense
    // on this map; otherwise the hangar it is.
    if (saved.foot_valid && station_map_walkable(saved.foot_x, saved.foot_y)) {
        walker_place(&player, saved.foot_x, saved.foot_y, saved.foot_facing);
        remember_position();
    }
}

/* ---- shop screens ---- */

/* The factions' offices, each with its own contracts. The Ore Exchange is
   Port Development's, and buys ore over the same counter. */
static int office_faction(StationDest dest) {
    switch (dest) {
        case DEST_TRADER:    return MFACTION_DEVELOPMENT;
        case DEST_AUTHORITY: return MFACTION_PORT_AUTHORITY;
        case DEST_HELION:    return MFACTION_HIGH_TECH;
        case DEST_BACKROOM:  return MFACTION_BLACKMARKET;
        default:             return -1;
    }
}

// Rebuilds the open screen's contents, so it is never empty or stale.
static void refresh_panel(void) {
    switch (open_dest) {
        case DEST_OUTFITTER: hangar_build_store();       break;
        case DEST_SHIPYARD:  hangar_build_shipyard();    break;
        case DEST_HANGAR:    hangar_build_loadout();     break;
        case DEST_LOUNGE:    lounge_build(station_map_current(), open_building); break;
        default:
            if (office_faction(open_dest) >= 0)
                contracts_build(board_tab, open_dest == DEST_TRADER);
            break;
    }
}

// Opens a screen with its cursor somewhere sensible. The rows can change
// between visits, so an old cursor might point past the end.
static void open_shop(StationDest dest, int building) {
    screen = SCREEN_SHOP;
    open_dest = dest;
    open_building = building;
    if (office_faction(dest) >= 0) board_tab = (MissionFaction)office_faction(dest);
    refresh_panel();
    board_selected = contracts_first_selectable();
    lounge_selected = lounge_first_selectable();
    if (dest == DEST_OUTFITTER)     outfitter_selected = hangar_first_selectable();
    else if (dest == DEST_SHIPYARD) shipyard_selected = hangar_first_selectable();
    else                            hangar_selected = hangar_default_row();
}

static int shelves_curios(StationDest dest) {
    return dest == DEST_SHIPYARD || dest == DEST_OUTFITTER ||
           dest == DEST_TRADER   || dest == DEST_LOUNGE;
}

static void build_counter(void) {
    int station = station_map_current();
    counter_count = 0;

    counter_kind[0] = COUNTER_SHOP;
    counter_artifact[0] = -1;
    snprintf(counter_label[0], sizeof(counter_label[0]), "%s", station_dest_name(counter_dest));
    counter_count = 1;

    int items[COUNTER_MAX];
    int n = artifact_on_shelf(station, counter_building, items, COUNTER_MAX);
    for (int i = 0; i < n && counter_count < COUNTER_MAX; i++, counter_count++) {
        counter_kind[counter_count] = COUNTER_BUY;
        counter_artifact[counter_count] = items[i];
        snprintf(counter_label[counter_count], sizeof(counter_label[0]), "Buy   %-32s %5d cr",
                 artifact_def(items[i])->name, artifact_def(items[i])->value);
    }
    n = artifact_carried(items, COUNTER_MAX);
    for (int i = 0; i < n && counter_count < COUNTER_MAX; i++, counter_count++) {
        counter_kind[counter_count] = COUNTER_SELL;
        counter_artifact[counter_count] = items[i];
        snprintf(counter_label[counter_count], sizeof(counter_label[0]), "Sell  %-32s %5d cr",
                 artifact_def(items[i])->name, artifact_sell_price(items[i]));
    }
    if (counter_selected >= counter_count) counter_selected = counter_count - 1;
}

/* A shop that has curios on its shelf, or could buy yours, asks which you
   came for. Anywhere else goes straight to the usual screen. */
static void build_board(void) {
    board_row_count = job_posted_in(board_district, board_rows, BOARD_ROWS);
    if (board_cursor >= board_row_count) board_cursor = board_row_count - 1;
    if (board_cursor < 0) board_cursor = 0;
}

static void update_board(const InputState* input) {
    if (board_row_count == 0) return;
    if (input->menu_up)   board_cursor = (board_cursor - 1 + board_row_count) % board_row_count;
    if (input->menu_down) board_cursor = (board_cursor + 1) % board_row_count;
    if (!input->menu_confirm) return;

    int j = board_rows[board_cursor];
    if (!job_accept(j)) { show_notice("You have as many jobs as you can handle."); return; }
    char next[160];
    job_next_step(j, next, sizeof(next));
    show_notice("%s", next);
    save_write();
    build_board();
}

static void draw_board(SDL_Renderer* r, TTF_Font* font) {
    static char lines[BOARD_ROWS][128];
    const char* rows[BOARD_ROWS];
    for (int i = 0; i < board_row_count; i++) {
        job_board_line(board_rows[i], lines[i], sizeof(lines[i]));
        rows[i] = lines[i];
    }
    char title[96];
    snprintf(title, sizeof(title), "Contracts - %s", geo_district(board_district)->name);
    const char* intro[2] = { "Notices pinned up by people around here. The pay is on the slip.",
                             board_row_count > 0 ? "" : "Nothing local today." };
    char footer[96];
    int mine[JOB_MAX];
    snprintf(footer, sizeof(footer), "Jobs taken: %d of %d.  Pick one to take it.",
             job_active(mine, JOB_MAX), JOB_ACTIVE_MAX);
    draw_list_screen(r, font, title, intro, 2, rows, board_row_count,
                     board_row_count ? board_cursor : -1, footer);
}

static void draw_jobs(SDL_Renderer* r, TTF_Font* font) {
    static char lines[UI_LIST_MAX][160];
    const char* rows[UI_LIST_MAX];
    int mine[JOB_MAX];
    int n = job_active(mine, JOB_MAX), count = 0;
    for (int i = 0; i < n && count + 1 < UI_LIST_MAX; i++) {
        const Job* job = job_get(mine[i]);
        job_title(mine[i], lines[count], sizeof(lines[count]));
        size_t len = strlen(lines[count]);
        snprintf(lines[count] + len, sizeof(lines[count]) - len, "  (%d cr)", job->reward);
        rows[count] = lines[count]; count++;
        char next[140];
        job_next_step(mine[i], next, sizeof(next));
        snprintf(lines[count], sizeof(lines[count]), "    %s", next);
        rows[count] = lines[count]; count++;
    }
    if (count == 0) { snprintf(lines[0], sizeof(lines[0]), "No jobs. Try a contract board, or ask around."); rows[0] = lines[0]; count = 1; }
    draw_list_screen(r, font, "JOBS", rows, count, NULL, 0, -1, "Ask \"Got any work?\" or check a district's contract board.");
}

static void open_counter(StationDest dest, int building) {
    if (dest == DEST_MISSIONS) {
        board_district = station_map_district_at(player.x, player.y);
        if (board_district < 0) board_district = geo_port_district(station_map_current());
        board_cursor = 0;
        build_board();
        screen = SCREEN_BOARD;
        return;
    }
    if (dest == DEST_ARMORY) {
        build_armory();
        armory_selected = 0;
        screen = SCREEN_ARMORY;
        return;
    }
    int items[1];
    int station = station_map_current();
    if (!shelves_curios(dest) ||
        (artifact_on_shelf(station, building, items, 1) == 0 && artifact_carried(items, 1) == 0)) {
        open_shop(dest, building);
        return;
    }
    counter_dest = dest;
    counter_building = building;
    counter_selected = 0;
    build_counter();
    screen = SCREEN_COUNTER;
}

static void update_counter(const InputState* input) {
    if (input->menu_up)   counter_selected = (counter_selected - 1 + counter_count) % counter_count;
    if (input->menu_down) counter_selected = (counter_selected + 1) % counter_count;
    if (!input->menu_confirm) return;

    int a = counter_artifact[counter_selected];
    switch (counter_kind[counter_selected]) {
        case COUNTER_SHOP:
            open_shop(counter_dest, counter_building);
            return;
        case COUNTER_BUY:
            if (!artifact_buy(a)) { show_notice("Not enough credits."); return; }
            show_notice("Bought %s.", artifact_def(a)->name);
            break;
        case COUNTER_SELL:
            artifact_sell(a, station_map_current(), counter_building);
            show_notice("Sold %s.", artifact_def(a)->name);
            break;
    }
    save_write();
    build_counter();
}

static void draw_counter(SDL_Renderer* r, TTF_Font* font) {
    const char* lines[COUNTER_MAX];
    for (int i = 0; i < counter_count; i++) lines[i] = counter_label[i];
    char title[96];
    snprintf(title, sizeof(title), "%s - %s", station_dest_name(counter_dest),
             station_map_area_name(player.x, player.y));
    const char* intro[1] = { "\"Something caught your eye?\"" };
    char footer[48];
    snprintf(footer, sizeof(footer), "You have %d cr.", credits_get());
    draw_list_screen(r, font, title, intro, 1, lines, counter_count, counter_selected, footer);
}

static void open_talk(int person) {
    talk_begin(person);
    if (talk_person() < 0) return;
    screen = SCREEN_TALK;
    talk_selected = 0;
}

static void open_travel(StationDest via, int district) {
    travel_via = via;
    travel_count = travel_options(via, district, travel, TRAVEL_MAX_OPTIONS);
    travel_selected = 0;
    screen = SCREEN_TRAVEL;
}

static void update_mission_panel(const InputState* input) {
    contracts_build(board_tab, open_dest == DEST_TRADER);   // deliveries and sales reflow immediately

    if (input->menu_up)   board_selected = contracts_next_selectable(board_selected, -1);
    if (input->menu_down) board_selected = contracts_next_selectable(board_selected, +1);

    if (input->menu_confirm) {
        contracts_activate(board_tab, board_selected);
        const ContractRow* row = contracts_get_row(board_selected);
        if (!row || !row->selectable)
            board_selected = contracts_next_selectable(board_selected, +1);
    }
}

// The store: buy parts, then be asked whether to fit them.
static void update_outfitter_panel(const InputState* input) {
    if (install_prompt_item >= 0) {
        if (input->menu_up || input->menu_down ||
            input->menu_left || input->menu_right)
            install_yes = !install_yes;

        if (input->menu_confirm) {
            if (install_yes) ship_install(ship_store_get(install_prompt_item));
            install_prompt_item = -1;
            hangar_build_store();
        } else if (input->menu_cancel) {
            install_prompt_item = -1;      // declining is the same as "No"
        }
        return;
    }

    hangar_build_store();   // prices and affordability stay current

    if (input->menu_up)   outfitter_selected = hangar_next_selectable(outfitter_selected, -1);
    if (input->menu_down) outfitter_selected = hangar_next_selectable(outfitter_selected, +1);

    if (input->menu_confirm) {
        HangarAction action = hangar_activate(outfitter_selected);
        if (action == HANGAR_ACTION_BOUGHT) {
            install_prompt_item = hangar_last_purchase();
            install_yes = 1;
        }
        const HangarRow* row = hangar_get_row(outfitter_selected);
        if (!row || !row->selectable)
            outfitter_selected = hangar_next_selectable(outfitter_selected, +1);
    }
}

// The shipyard: buy hulls. Owning several lets you fit them differently.
static void update_shipyard_panel(const InputState* input) {
    hangar_build_shipyard();

    if (input->menu_up)   shipyard_selected = hangar_next_selectable(shipyard_selected, -1);
    if (input->menu_down) shipyard_selected = hangar_next_selectable(shipyard_selected, +1);

    if (input->menu_confirm) {
        hangar_activate(shipyard_selected);
        const HangarRow* row = hangar_get_row(shipyard_selected);
        if (!row || !row->selectable)
            shipyard_selected = hangar_next_selectable(shipyard_selected, +1);
    }
}

// The hangar: pick a hull, fit what you own, patch it up, and fly.
static void update_hangar_panel(const InputState* input) {
    // Left and right flip between the ships you own, so each keeps its own
    // loadout and you choose which one goes out.
    int fleet = ship_fleet_count();
    if (fleet > 1 && (input->menu_left || input->menu_right)) {
        int step = input->menu_right ? 1 : -1;
        ship_fleet_set_active((ship_fleet_active() + step + fleet) % fleet);
        hangar_build_loadout();
        hangar_selected = hangar_default_row();
        return;
    }

    hangar_build_loadout();

    if (input->menu_up)   hangar_selected = hangar_next_selectable(hangar_selected, -1);
    if (input->menu_down) hangar_selected = hangar_next_selectable(hangar_selected, +1);

    if (input->menu_confirm) {
        HangarAction action = hangar_activate(hangar_selected);
        if (action == HANGAR_ACTION_LAUNCH)
            launch_requested = 1;

        if (action == HANGAR_ACTION_COURSE) {
            // The trip happens off screen, behind a fade.
            hangar_last_course(&arrival_station, &arrival_minutes);
            arrival_kind = ARRIVE_COURSE;
            char caption[96];
            snprintf(caption, sizeof(caption), "Flying to %s",
                     geo_station(arrival_station)->name);
            start_fade(caption);
            return;
        }

        const HangarRow* row = hangar_get_row(hangar_selected);
        if (!row || !row->selectable)
            hangar_selected = hangar_next_selectable(hangar_selected, +1);
    }
}

// A bar: who is in tonight. Picking someone starts a conversation.
static void update_lounge_panel(const InputState* input) {
    if (input->menu_up)   lounge_selected = lounge_next_selectable(lounge_selected, -1);
    if (input->menu_down) lounge_selected = lounge_next_selectable(lounge_selected, +1);

    if (input->menu_confirm) {
        int person = lounge_activate(lounge_selected);
        if (person >= 0) open_talk(person);
    }
}

static void update_talk(const InputState* input) {
    int count = talk_option_count();
    if (count == 0) { close_screens(); return; }

    if (input->menu_up)   talk_selected = (talk_selected - 1 + count) % count;
    if (input->menu_down) talk_selected = (talk_selected + 1) % count;

    if (input->menu_confirm && !talk_choose(talk_selected)) close_screens();
}

static void update_pause(const InputState* input) {
    // Start or ESC toggles it off; B backs out. ESC also raises cancel, and
    // the pause check already handled that press.
    if (input->pause || (input->menu_cancel && !input->pause)) {
        screen = (Screen)pause_from;
        return;
    }

    if (input->menu_up)   pause_selected = (pause_selected - 1 + PAUSE_OPTION_COUNT) % PAUSE_OPTION_COUNT;
    if (input->menu_down) pause_selected = (pause_selected + 1) % PAUSE_OPTION_COUNT;

    if (!input->menu_confirm) return;
    switch (pause_selected) {
        case PAUSE_RESUME: screen = (Screen)pause_from;                  break;
        case PAUSE_CHARACTER: screen = SCREEN_CHARACTER;                 break;
        case PAUSE_JOBS:   screen = SCREEN_JOBS;                         break;
        case PAUSE_FLIGHT: flight_next_model();                          break;
        case PAUSE_CAMERA: camera_set_pinned(!camera_is_pinned());       break;
        case PAUSE_EXIT:   quit_requested = 1;                           break;
        default: break;
    }
}

static void start_fade(const char* caption) {
    fade = FADE_OUT;
    fade_started = SDL_GetTicks();
    snprintf(fade_caption, sizeof(fade_caption), "%s", caption);
}

// The move itself, made while the screen is black.
static void arrive(void) {
    if (arrival_kind == ARRIVE_TRAVEL) {
        close_screens();
        station_map_set_current(arrival_travel.station);
        place_at_arrival(arrival_travel.district, arrival_travel.via);
    } else if (arrival_kind == ARRIVE_KNOCKED_OUT) {
        // Somebody drags you to the hangar medbay. Your pockets get lighter
        // on the way, and the day moves on without you.
        int lost = credits_get() / 4;
        credits_spend(lost);
        clock_advance(6 * 60);
        world.player.health = stat_health_max() / 2;
        station_mode_reset();
        regen_from = world.time.minutes;
        if (lost > 0) show_notice("You come to in the hangar, %d cr lighter.", lost);
        else          show_notice("You come to in the hangar.");
    } else {
        // Your own ship: time passes and you step off at the far hangar.
        clock_advance(arrival_minutes);
        world.player.station = arrival_station;
        station_mode_reset();
    }
    save_write();
}

// Runs the fade. Returns 1 while it is still going, so nothing else moves.
static int update_fade(void) {
    if (fade == FADE_NONE) return 0;

    Uint32 elapsed = SDL_GetTicks() - fade_started;
    if (fade == FADE_OUT && elapsed >= FADE_OUT_MS) {
        arrive();
        fade = FADE_IN;
        fade_started = SDL_GetTicks();
    } else if (fade == FADE_IN && elapsed >= FADE_IN_MS) {
        fade = FADE_NONE;
        return 0;
    }
    return 1;
}

// How dark the screen is right now, 0..255.
static int fade_alpha(void) {
    if (fade == FADE_NONE) return 0;
    float t = (SDL_GetTicks() - fade_started) /
              (float)(fade == FADE_OUT ? FADE_OUT_MS : FADE_IN_MS);
    if (t > 1.0f) t = 1.0f;
    return (int)(255.0f * (fade == FADE_OUT ? t : 1.0f - t));
}

static void update_travel(const InputState* input) {
    if (travel_count == 0) return;

    if (input->menu_up)   travel_selected = (travel_selected - 1 + travel_count) % travel_count;
    if (input->menu_down) travel_selected = (travel_selected + 1) % travel_count;

    if (!input->menu_confirm) return;

    const TravelOption* o = &travel[travel_selected];
    if (!travel_take(o)) {
        show_notice("Not enough credits.");
        return;
    }

    // Off you go: the station (perhaps another one), the stop at the far end.
    // The fare is paid and the clock moved now; the move happens in the dark.
    arrival_kind = ARRIVE_TRAVEL;
    arrival_travel = *o;
    char caption[96];
    if (o->via == DEST_SHUTTLE)
        snprintf(caption, sizeof(caption), "Shuttle to %s", geo_station(o->station)->name);
    else
        snprintf(caption, sizeof(caption), "Tram to %s", geo_district(o->district)->name);
    start_fade(caption);
}

/* ---- walking ---- */

// Reduces the stick or keys to one of four directions, or none. The larger
// axis wins, so a slightly diagonal stick still walks in a straight line.
static void walk_direction(const InputState* input, int* dx, int* dy) {
    const float deadzone = 0.4f;
    float mx = input->move_x, my = input->move_y;
    *dx = *dy = 0;

    // The D-pad walks too, and wins while held.
    if (input->dpad_x || input->dpad_y) {
        if (input->dpad_x) *dx = input->dpad_x;
        else               *dy = input->dpad_y;
        return;
    }

    if (fabsf(mx) < deadzone && fabsf(my) < deadzone) return;
    if (fabsf(mx) >= fabsf(my)) *dx = (mx > 0) ? 1 : -1;
    else                        *dy = (my > 0) ? 1 : -1;
}

/* Whoever is across the counter in front of you: straight over it, or the
   keeper of that counter a step along. -1 if nobody (or they are asleep). */
static int person_across(int fx, int fy) {
    if (station_map_kind(fx, fy) != TILE_COUNTER) return -1;
    int station = station_map_current();
    int bx = fx + (fx - player.x), by = fy + (fy - player.y);
    int p = people_at(station, bx, by);
    if (p < 0) {
        const Building* bd = station_map_building(station_map_building_at(fx, fy));
        if (bd && bd->keeper_x >= 0 && abs(bd->keeper_x - bx) + abs(bd->keeper_y - by) <= 2)
            p = people_at(station, bd->keeper_x, bd->keeper_y);
    }
    if (p < 0) return -1;
    int px, py;
    people_tile(p, &px, &py);
    return station_map_kind(px, py) == TILE_BED ? -1 : p;
}

static void use_dest(StationDest dest, int district, int building) {
    if (dest == DEST_TRAM || dest == DEST_SHUTTLE) open_travel(dest, district);
    else                                           open_counter(dest, building);
}

static void update_across(const InputState* input) {
    if (input->menu_cancel) { screen = SCREEN_NONE; return; }
    if (input->menu_up || input->menu_down || input->step_y) across_cursor ^= 1;
    if (!input->menu_confirm && !input->interact) return;
    screen = SCREEN_NONE;
    if (across_cursor == 0) use_dest(across_dest, across_district, across_building);
    else                    open_talk(across_person);
}

static void draw_across(SDL_Renderer* r, TTF_Font* font) {
    char talk[80];
    const Person* p = people_get(across_person);
    snprintf(talk, sizeof(talk), "Talk to %s", p ? p->name : "them");
    const char* rows[2] = { station_dest_name(across_dest), talk };
    const char* intro[1] = { p ? p->title : "" };
    draw_list_screen(r, font, p ? p->name : "", intro, 1, rows, 2, across_cursor, "");
}

// The bay building, for opening the hangar screen from a pad.
static int bay_building(void) {
    for (int b = 0; b < station_map_building_count(); b++) {
        const Building* bd = station_map_building(b);
        if (bd->kind == BUILDING_SHOP && bd->dest == DEST_HANGAR) return b;
    }
    return -1;
}

// In a cave, facing its arch: the way back to the ship.
static int facing_cave_exit(int fx, int fy) {
    int ex, ey;
    return station_map_cave_exit(&ex, &ey) && (fx == ex || fx == ex + 1) && (fy == ey || fy == ey + 1);
}

// Uses whatever is in front of the player, if anything.
static void interact_ahead(void) {
    int fx, fy;
    walker_facing_tile(&player, &fx, &fy);

    if (facing_cave_exit(fx, fy)) {
        launch_requested = 1;   // back aboard, and off
        return;
    }

    // A landing pad: board your own ship; look at anyone else's.
    int berth = bay_berth_at(fx, fy);
    if (berth >= 0) {
        BerthShip ship;
        bay_berth(berth, &ship);
        if (ship.kind == BERTH_YOURS) {
            ship_fleet_set_active(ship.fleet);
            open_counter(DEST_HANGAR, bay_building());
        } else if (ship.kind == BERTH_VISITOR) {
            show_notice("%s. Not yours.", ship.label);
        }
        return;
    }

    int person = people_at(station_map_current(), fx, fy);
    if (person >= 0) {
        if (station_map_kind(fx, fy) == TILE_BED) {
            show_notice("They are asleep.");
            return;
        }
        open_talk(person);
        return;
    }

    // A counter: its business, or a word with whoever is behind it.
    StationDest dest = station_map_dest(fx, fy);
    int across = person_across(fx, fy);
    if (dest == DEST_NONE) {
        if (across >= 0) open_talk(across);
        return;
    }
    if (across >= 0) {
        across_person = across;
        across_dest = dest;
        across_building = station_map_building_at(fx, fy);
        across_district = station_map_district_at(fx, fy);
        across_cursor = 0;
        screen = SCREEN_ACROSS;
        return;
    }
    use_dest(dest, station_map_district_at(fx, fy), station_map_building_at(fx, fy));
}

static void update_walking(const InputState* input, float dt) {
    // Finish the current step before acting, so you use what you arrive at.
    if (!player.moving && (input->interact || input->menu_confirm)) {
        interact_ahead();
        return;
    }

    int dx, dy;
    walk_direction(input, &dx, &dy);
    int was_x = player.x, was_y = player.y;
    walker_update(&player, dx, dy, input->sprint, dt);
    if (!player.moving) remember_position();

    // Running trains athletics, a little.
    static int sprint_steps = 0;
    if (input->sprint && (player.x != was_x || player.y != was_y) && ++sprint_steps >= 25) {
        sprint_steps = 0;
        skill_use(SKILL_ATHLETICS);
    }

    // Something hostile noticing you starts a fight right where you are.
    if (!player.moving && combat_try_start(player.x, player.y, player.facing)) {
        screen = SCREEN_FIGHT;
        fight_view = FIGHT_VIEW_WATCH;
        fight_selected = FIGHT_ATTACK;
    }
}

/* ---- fights ---- */

static void sync_walker_to_fight(void) {
    const Fighter* you = combat_fighter(0);
    if (!you) return;
    player.x = you->x; player.y = you->y;
    player.from_x = you->from_x; player.from_y = you->from_y;
    player.progress = you->step > 1.0f ? 1.0f : you->step;
    player.moving = you->state == FIGHTER_MOVING && you->step < 1.0f;
    player.facing = you->facing;
}

static void finish_fight(void) {
    CombatResult result = combat_result();
    int won = combat_credits_won();
    combat_end();
    screen = SCREEN_NONE;
    player.moving = 0;
    player.progress = 1.0f;
    remember_position();

    switch (result) {
        case COMBAT_WON: {
            char boss[32];
            if (cave_boss_down(boss, sizeof(boss))) {
                if (won > 0) show_notice("%s is down. Bounty's yours at any port. +%d cr", boss, won);
                else         show_notice("%s is down. Bounty's yours at any port.", boss);
            } else if (job_take_ready_notice())
                show_notice("Job done. Go back and tell them.");
            else if (won > 0) show_notice("The fight is over. +%d cr", won);
            else              show_notice("The fight is over.");
            if (won > 0) credits_add(won);
            save_write();
            break;
        }
        case COMBAT_FLED:
            show_notice("You got away.");
            save_write();
            break;
        case COMBAT_LOST:
            arrival_kind = ARRIVE_KNOCKED_OUT;
            start_fade("Everything goes dark...");
            break;
        default: break;
    }
}

static int fight_option_enabled(int option) {
    int targets[COMBATANT_MAX];
    if (option == FIGHT_ATTACK) return combat_targets(targets, COMBATANT_MAX) > 0;
    if (option == FIGHT_MOVE)   return !combat_player_moved();
    return 1;
}

static void update_fight(const InputState* input, float dt) {
    // The world pauses with you; choosing a tile, ESC only backs out.
    if (input->pause && (fight_view == FIGHT_VIEW_WATCH || fight_view == FIGHT_VIEW_MENU)) {
        pause_from = SCREEN_FIGHT;
        pause_selected = PAUSE_RESUME;
        screen = SCREEN_PAUSE;
        return;
    }

    combat_update(dt);
    sync_walker_to_fight();
    if (combat_result() != COMBAT_ONGOING) {
        finish_fight();
        return;
    }

    if (!combat_player_ready()) { fight_view = FIGHT_VIEW_WATCH; return; }
    if (fight_view == FIGHT_VIEW_WATCH) {
        fight_view = FIGHT_VIEW_MENU;
        // Land on whatever is still worth doing.
        if (!fight_option_enabled(fight_selected) || fight_selected == FIGHT_WAIT) {
            if      (fight_option_enabled(FIGHT_ATTACK)) fight_selected = FIGHT_ATTACK;
            else if (fight_option_enabled(FIGHT_MOVE))   fight_selected = FIGHT_MOVE;
            else                                         fight_selected = FIGHT_WAIT;
        }
    }
    const Fighter* you = combat_fighter(0);

    switch (fight_view) {
        case FIGHT_VIEW_MENU:
            if (input->step_x || input->step_y) {
                int d = input->step_x ? input->step_x : input->step_y;
                fight_selected = (fight_selected + d + FIGHT_OPTION_COUNT) % FIGHT_OPTION_COUNT;
            }
            if (!input->menu_confirm && !input->interact) return;
            switch (fight_selected) {
                case FIGHT_MOVE:
                    if (!fight_option_enabled(FIGHT_MOVE)) break;
                    fight_view = FIGHT_VIEW_MOVE;
                    fight_cursor_x = you->x;
                    fight_cursor_y = you->y;
                    break;
                case FIGHT_ATTACK:
                    if (!fight_option_enabled(FIGHT_ATTACK)) {
                        show_notice(combat_player_attacked() ? "You've already attacked this turn." : "Nothing in reach.");
                        break;
                    }
                    fight_view = FIGHT_VIEW_ATTACK;
                    fight_target = 0;
                    break;
                case FIGHT_WAIT:
                    combat_player_wait();
                    fight_view = FIGHT_VIEW_WATCH;
                    break;
                case FIGHT_SWITCH:
                    combat_player_switch_weapon();
                    break;
            }
            return;

        case FIGHT_VIEW_MOVE: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_MENU; return; }
            int nx = fight_cursor_x + input->step_x, ny = fight_cursor_y + input->step_y;
            // The cursor stays near you: a little past how far you can go.
            if (abs(nx - you->x) + abs(ny - you->y) <= you->move + 3) {
                fight_cursor_x = nx;
                fight_cursor_y = ny;
            }
            if (!input->menu_confirm && !input->interact) return;
            if (!combat_can_reach(fight_cursor_x, fight_cursor_y)) { show_notice("Can't get there this turn."); return; }
            combat_player_move(fight_cursor_x, fight_cursor_y);
            fight_view = FIGHT_VIEW_WATCH;
            return;
        }

        case FIGHT_VIEW_ATTACK: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_MENU; return; }
            int targets[COMBATANT_MAX];
            int n = combat_targets(targets, COMBATANT_MAX);
            if (n == 0) { fight_view = FIGHT_VIEW_MENU; return; }
            int d = input->step_x ? input->step_x : input->step_y;
            if (d) fight_target = (fight_target + d + n) % n;
            if (fight_target >= n) fight_target = 0;
            if (!input->menu_confirm && !input->interact) return;
            combat_player_attack(targets[fight_target]);
            fight_view = FIGHT_VIEW_WATCH;
            return;
        }
        default: return;
    }
}

static void draw_fight(SDL_Renderer* r, TTF_Font* font) {
    int targets[COMBATANT_MAX];
    int n = combat_targets(targets, COMBATANT_MAX);
    int target = (fight_view == FIGHT_VIEW_ATTACK && n > 0) ? targets[fight_target % n] : -1;
    fight_draw_overlay(r, font, fight_view, fight_cursor_x, fight_cursor_y, target);

    char weapon[40], status[96];
    snprintf(weapon, sizeof(weapon), "Weapon: %s", weapon_def(gear_weapon())->name);
    int moved = combat_player_moved(), attacked = combat_player_attacked();
    const char* labels[FIGHT_OPTION_COUNT] = { "Move", "Attack", moved || attacked ? "End turn" : "Wait", weapon };
    int enabled[FIGHT_OPTION_COUNT];
    for (int i = 0; i < FIGHT_OPTION_COUNT; i++) enabled[i] = fight_option_enabled(i);

    switch (fight_view) {
        case FIGHT_VIEW_MENU:
            fight_draw_menu(r, font, labels, enabled, FIGHT_OPTION_COUNT, fight_selected,
                            moved    ? "Moved. Attack, or end your turn." :
                            attacked ? "Attacked. Move, or end your turn." :
                                       "Your turn: a move and an attack.");
            break;
        case FIGHT_VIEW_MOVE:
            snprintf(status, sizeof(status), "Where to?   %s go   %s back", use_key(), back_key());
            fight_draw_menu(r, font, labels, enabled, 0, -1, status);
            break;
        case FIGHT_VIEW_ATTACK:
        {
            int px[COMBAT_PATH_MAX], py[COMBAT_PATH_MAX];
            int walk = target >= 0 ? combat_attack_path(target, px, py, COMBAT_PATH_MAX) : 0;
            const char* what = weapon_def(gear_weapon())->shape == ATTACK_SWEEP
                             ? (walk > 0 ? "Close in and sweep" : "Everything in reach")
                             : (walk > 0 ? "Close in and strike" : "Pick a target");
            snprintf(status, sizeof(status), "%s   %s strike   %s back", what, use_key(), back_key());
        }
            fight_draw_menu(r, font, labels, enabled, 0, -1, status);
            break;
        default:
            fight_draw_menu(r, font, labels, enabled, 0, -1, combat_result() == COMBAT_ONGOING ? "" : "");
            break;
    }
}

/* ---- your character ---- */

static void draw_character(SDL_Renderer* r, TTF_Font* font) {
    static char lines[UI_LIST_MAX][80];
    const char* rows[UI_LIST_MAX];
    int n = 0;
    snprintf(lines[n++], 80, "Health %d/%d    Psi %d    Fatigue %d",
             world.player.health, stat_health_max(), stat_psi_max(), stat_fatigue_max());
    snprintf(lines[n++], 80, "%s, %s", weapon_def(gear_weapon())->name, armor_def(gear_armor())->name);
    for (int g = 0; g < (int)GROUP_COUNT && n < UI_LIST_MAX; g++) {
        char row[80] = "";
        int len = snprintf(row, sizeof(row), "%-9s", skill_group_stat((SkillGroup)g));
        for (int s = 0; s < SKILL_COUNT; s++) {
            if ((int)skill_group((Skill)s) != g) continue;
            if (len > 50) { snprintf(lines[n++], 80, "%s", row); len = snprintf(row, sizeof(row), "%-9s", ""); }
            len += snprintf(row + len, sizeof(row) - (size_t)len, " %s %d,", skill_name((Skill)s), skill_level((Skill)s));
        }
        if (len > 0 && row[len - 1] == ',') row[len - 1] = '\0';
        snprintf(lines[n++], 80, "%s", row);
    }
    for (int i = 0; i < n; i++) rows[i] = lines[i];
    draw_list_screen(r, font, world.player.name[0] ? world.player.name : "CHARACTER", rows, n, NULL, 0, -1,
                     "Skills grow with use, against things that can still hurt you.");
}

/* ---- the armory: weapons and armor for on foot ---- */

#define ARMORY_ROWS (WEAPON_COUNT + ARMOR_COUNT)
static char armory_label[ARMORY_ROWS][96];
static int  armory_kind[ARMORY_ROWS];    // 0 weapon, 1 armor
static int  armory_item[ARMORY_ROWS];
static int  armory_count = 0;

static void build_armory(void) {
    static const char* const SHAPES[] = { "jab", "sweep", "shot" };
    armory_count = 0;
    for (int w = 0; w < WEAPON_COUNT; w++) {
        const WeaponDef* d = weapon_def((Weapon)w);
        if (d->price <= 0 && !gear_owns_weapon((Weapon)w)) continue;
        if (w == WEAPON_FISTS || w == WEAPON_CLAWS) continue;
        const char* state = (int)gear_weapon() == w ? "equipped" : gear_owns_weapon((Weapon)w) ? "owned" : "";
        char price[16];
        snprintf(price, sizeof(price), "%d cr", d->price);
        snprintf(armory_label[armory_count], 96, "%-14s %-6s %2d-%-2d  %8s", d->name, SHAPES[d->shape],
                 d->damage_min, d->damage_max, state[0] ? state : price);
        armory_kind[armory_count] = 0;
        armory_item[armory_count++] = w;
    }
    for (int a = 1; a < ARMOR_COUNT; a++) {
        const ArmorDef* d = armor_def((Armor)a);
        const char* state = (int)gear_armor() == a ? "worn" : gear_owns_armor((Armor)a) ? "owned" : "";
        char price[16];
        snprintf(price, sizeof(price), "%d cr", d->price);
        snprintf(armory_label[armory_count], 96, "%-14s %-6s  +%d    %8s", d->name, d->heavy ? "heavy" : "light",
                 d->protection, state[0] ? state : price);
        armory_kind[armory_count] = 1;
        armory_item[armory_count++] = a;
    }
    if (armory_selected >= armory_count) armory_selected = armory_count - 1;
}

static void update_armory(const InputState* input) {
    if (input->menu_up)   armory_selected = (armory_selected - 1 + armory_count) % armory_count;
    if (input->menu_down) armory_selected = (armory_selected + 1) % armory_count;
    if (!input->menu_confirm) return;

    int item = armory_item[armory_selected];
    if (armory_kind[armory_selected] == 0) {
        Weapon w = (Weapon)item;
        if (gear_owns_weapon(w))       gear_equip_weapon(w);
        else if (gear_buy_weapon(w))   show_notice("Bought a %s.", weapon_def(w)->name);
        else                           show_notice("Not enough credits.");
    } else {
        Armor a = (Armor)item;
        if (gear_owns_armor(a))        gear_equip_armor(gear_armor() == a ? ARMOR_NONE : a);
        else if (gear_buy_armor(a))    show_notice("Bought %s.", armor_def(a)->name);
        else                           show_notice("Not enough credits.");
    }
    build_armory();
    save_write();
}

static void draw_armory(SDL_Renderer* r, TTF_Font* font) {
    const char* rows[ARMORY_ROWS];
    for (int i = 0; i < armory_count; i++) rows[i] = armory_label[i];
    char title[96], footer[64];
    snprintf(title, sizeof(title), "Armory - %s", station_map_area_name(player.x, player.y));
    snprintf(footer, sizeof(footer), "You have %d cr. Pick an owned piece to wear it.", credits_get());
    const char* intro[1] = { "\"Nothing here is legal past the passages. Everything here is needed there.\"" };
    draw_list_screen(r, font, title, intro, 1, rows, armory_count, armory_selected, footer);
}

void update_station_mode(const InputState* input) {
    Uint32 now = SDL_GetTicks();
    float dt = (now - last_tick) / 1000.0f;
    if (dt > 0.05f) dt = 0.05f;   // a long stall should not teleport anyone
    last_tick = now;

    if (update_fade()) return;

    // F2: decorate mode, which stops everything and takes the mouse.
    if (decorate_mode_take_toggle()) {
        if (decorate_mode_is_open()) decorate_mode_close();
        else if (screen == SCREEN_NONE && !station_map_is_cave()) decorate_mode_open();
    }
    if (decorate_mode_is_open()) {
        decorate_mode_update();
        return;
    }

    // DEBUG: F3 opens the world view over everything; it takes the input.
    if (input->debug_view) debug_view_toggle();
    if (debug_view_open()) {
        debug_view_update(input);
        return;
    }

    // Time heals, outside a fight.
    if (screen != SCREEN_FIGHT) {
        if (regen_from == 0 || regen_from > world.time.minutes) regen_from = world.time.minutes;
        unsigned points = (world.time.minutes - regen_from) / REGEN_MINUTES;
        if (points > 0) {
            regen_from += points * REGEN_MINUTES;
            int max = stat_health_max();
            world.player.health += (int)points;
            if (world.player.health > max) world.player.health = max;
        }
    }

    switch (screen) {
        case SCREEN_NONE:
            // ESC raises both pause and cancel; while walking it pauses.
            if (input->pause) {
                pause_from = SCREEN_NONE;
                screen = SCREEN_PAUSE;
                pause_selected = PAUSE_RESUME;
                return;
            }
            update_walking(input, dt);
            return;

        case SCREEN_FIGHT:
            update_fight(input, dt);
            return;

        case SCREEN_CHARACTER:
            if (input->menu_cancel || input->menu_confirm) screen = SCREEN_PAUSE;
            return;

        case SCREEN_ARMORY:
            if (input->menu_cancel) { close_screens(); return; }
            update_armory(input);
            return;

        case SCREEN_BOARD:
            if (input->menu_cancel) { close_screens(); return; }
            update_board(input);
            return;

        case SCREEN_ACROSS:
            update_across(input);
            return;

        case SCREEN_JOBS:
            if (input->menu_cancel || input->menu_confirm) screen = SCREEN_PAUSE;
            return;

        case SCREEN_PAUSE:
            update_pause(input);
            return;

        case SCREEN_TALK:
            if (input->menu_cancel) { close_screens(); return; }
            update_talk(input);
            return;

        case SCREEN_TRAVEL:
            if (input->menu_cancel) { close_screens(); return; }
            update_travel(input);
            return;

        case SCREEN_COUNTER:
            if (input->menu_cancel) { close_screens(); return; }
            update_counter(input);
            return;

        case SCREEN_SHOP:
            break;
    }

    refresh_panel();

    switch (open_dest) {
        case DEST_OUTFITTER: update_outfitter_panel(input); break;
        case DEST_SHIPYARD:  update_shipyard_panel(input);  break;
        case DEST_HANGAR:    update_hangar_panel(input);    break;
        case DEST_LOUNGE:    update_lounge_panel(input);    break;

        default:
            if (office_faction(open_dest) >= 0) update_mission_panel(input);
            break;
    }

    // Step back from the counter. Checked last so a screen gets first refusal
    // on the press -- and never while a prompt is waiting on an answer.
    // Whatever was bought or taken on is banked as you turn away.
    if (screen == SCREEN_SHOP && input->menu_cancel && install_prompt_item < 0) {
        close_screens();
        save_write();
    }
}

/* ---- drawing ---- */

// What the player would use by pressing interact right now, or 0.
static int describe_ahead(char* out, size_t size) {
    if (player.moving) return 0;

    int fx, fy;
    walker_facing_tile(&player, &fx, &fy);

    int berth = bay_berth_at(fx, fy);
    if (berth >= 0) {
        BerthShip ship;
        bay_berth(berth, &ship);
        if (ship.kind == BERTH_EMPTY) return 0;
        if (ship.kind == BERTH_YOURS) snprintf(out, size, "%s  Board your %s", use_key(), ship.label + 5);
        else                          snprintf(out, size, "%s", ship.label);
        return 1;
    }

    if (facing_cave_exit(fx, fy)) {
        snprintf(out, size, "%s  Back to your ship", use_key());
        return 1;
    }

    int person = people_at(station_map_current(), fx, fy);
    if (person >= 0) {
        const Person* p = people_get(person);
        if (station_map_kind(fx, fy) == TILE_BED)
            snprintf(out, size, "%s (asleep)", p->name);
        else
            snprintf(out, size, "%s  Talk to %s, %s", use_key(), p->name, p->title);
        return 1;
    }

    StationDest dest = station_map_dest(fx, fy);
    int across = person_across(fx, fy);
    if (dest != DEST_NONE && across >= 0) {
        snprintf(out, size, "%s  %s / talk to %s", use_key(), station_dest_name(dest), people_get(across)->name);
        return 1;
    }
    if (dest != DEST_NONE) {
        snprintf(out, size, "%s  %s", use_key(), station_dest_name(dest));
        return 1;
    }
    if (across >= 0) {
        snprintf(out, size, "%s  Talk to %s, %s", use_key(), people_get(across)->name, people_get(across)->title);
        return 1;
    }
    return 0;
}

// "Kestrel Port · The Hub · Ore Trader"
static void describe_location(char* out, size_t size) {
    if (station_map_is_cave()) {
        snprintf(out, size, station_map_cave_cursed() ? "An alien asteroid" : "A hollow asteroid");
        return;
    }
    const char* station = geo_station(station_map_current())->name;
    const char* area = station_map_area_name(player.x, player.y);

    char inside[64] = "";
    int b = station_map_building_at(player.x, player.y);
    const Building* bd = station_map_building(b);
    if (bd) {
        if (bd->kind == BUILDING_SHOP) {
            snprintf(inside, sizeof(inside), "%s", station_dest_name(bd->dest));
        } else if (bd->kind == BUILDING_FOR_SALE) {
            snprintf(inside, sizeof(inside), "Empty quarters");
        } else {
            const Person* owner = people_get(people_resident_of(station_map_current(), b));
            if (owner) snprintf(inside, sizeof(inside), "%s's quarters", owner->name);
        }
    }

    if (inside[0]) snprintf(out, size, "%s - %s - %s", station, area, inside);
    else           snprintf(out, size, "%s - %s", station, area);
}

// Splits `text` into lines of at most `width` characters, breaking at spaces.
static int wrap(const char* text, char lines[][96], int max_lines, int width) {
    int n = 0;
    const char* p = text;
    while (*p && n < max_lines) {
        int len = (int)strlen(p);
        int take = len < width ? len : width;
        if (take < len) {
            int cut = take;
            while (cut > 0 && p[cut] != ' ') cut--;
            if (cut > 0) take = cut;
        }
        snprintf(lines[n++], 96, "%.*s", take, p);
        p += take;
        while (*p == ' ') p++;
    }
    return n;
}

static void draw_talk(SDL_Renderer* r, TTF_Font* font) {
    const Person* p = people_get(talk_person());
    if (!p) return;

    char title[96];
    snprintf(title, sizeof(title), "%s, %s", p->name, p->title);

    char wrapped[4][96];
    char quoted[300];
    snprintf(quoted, sizeof(quoted), "\"%s\"", talk_reply());
    int lines = wrap(quoted, wrapped, 4, 60);
    const char* intro[4];
    for (int i = 0; i < lines; i++) intro[i] = wrapped[i];

    const char* options[TALK_MAX_OPTIONS];
    int count = talk_option_count();
    for (int i = 0; i < count; i++) options[i] = talk_option(i);

    draw_list_screen(r, font, title, intro, lines, options, count, talk_selected, NULL);
}

static void draw_travel(SDL_Renderer* r, TTF_Font* font) {
    char title[96];
    snprintf(title, sizeof(title), "%s - %s", station_dest_name(travel_via),
             station_map_area_name(player.x, player.y));

    const char* lines[TRAVEL_MAX_OPTIONS];
    for (int i = 0; i < travel_count; i++) lines[i] = travel[i].label;

    const char* empty[1] = { "No service from here." };
    if (travel_count == 0)
        draw_list_screen(r, font, title, empty, 1, NULL, 0, -1, NULL);
    else
        draw_list_screen(r, font, title, NULL, 0, lines, travel_count, travel_selected,
                         "Fares are paid at the gate.");
}

static void draw_shop(SDL_Renderer* r, TTF_Font* font) {
    SDL_Color accent = { 150, 255, 150, 255 };
    draw_text(r, font, station_dest_name(open_dest), STATION_COLUMN_X, STATION_PANEL_Y, accent, 0);

    // Standing reference down the left: what you owe and what you carry.
    int y = STATION_PANEL_Y + TTF_FontHeight(font) + 34;
    int after_contracts = draw_station_contracts(r, font, STATION_COLUMN_X, y, STATION_COLUMN_W);
    draw_station_hold(r, font, STATION_COLUMN_X, after_contracts + 24, STATION_COLUMN_W);

    switch (open_dest) {
        case DEST_OUTFITTER:
            draw_hangar_screen(r, font, "SHIP OUTFITTER", outfitter_selected);
            if (install_prompt_item >= 0)
                draw_install_prompt(r, font, ship_store_get(install_prompt_item)->name,
                                    install_yes);
            break;
        case DEST_SHIPYARD:
            draw_hangar_screen(r, font, "SHIPYARD", shipyard_selected);
            break;
        case DEST_HANGAR:
            draw_fleet_screen(r, font, hangar_selected);
            break;
        case DEST_LOUNGE:
            draw_lounge_screen(r, font, lounge_selected);
            break;
        default:
            if (office_faction(open_dest) >= 0) {
                char title[64];
                if (open_dest == DEST_TRADER)
                    snprintf(title, sizeof(title), "ORE EXCHANGE - %s", mission_faction_name(board_tab));
                else {
                    snprintf(title, sizeof(title), "%s", station_dest_name(open_dest));
                    for (char* c = title; *c; c++) *c = (char)toupper((unsigned char)*c);
                }
                draw_mission_board(r, font, title, mission_faction_blurb(board_tab), board_selected);
            }
            break;
    }
}

void draw_station_mode(SDL_Renderer* renderer, TTF_Font* font) {
    SDL_SetRenderDrawColor(renderer, 8, 8, 12, 255);
    SDL_RenderClear(renderer);

    station_draw_world(renderer, font, &player);
    if (decorate_mode_is_open()) {
        decorate_mode_draw(renderer, font);
        return;
    }

    char location[160];
    describe_location(location, sizeof(location));

    if (screen == SCREEN_FIGHT) {
        station_draw_top_bar(renderer, font, location);
        draw_fight(renderer, font);
    } else if (screen == SCREEN_PAUSE) {
        if (pause_from == SCREEN_FIGHT) fight_draw_overlay(renderer, font, FIGHT_VIEW_WATCH, 0, 0, -1);
        station_draw_top_bar(renderer, font, location);
        char flight[40], camera[40];
        snprintf(flight, sizeof(flight), "Controls: %s", flight_model_name());
        snprintf(camera, sizeof(camera), "Camera: %s", camera_is_pinned() ? "Pinned" : "Fixed");
        const char* options[PAUSE_OPTION_COUNT] = { "Resume", "Jobs", "Character", flight, camera, "Exit Game" };
        draw_pause_menu(renderer, font, options, PAUSE_OPTION_COUNT, pause_selected);
    } else if (screen == SCREEN_NONE) {
        station_draw_top_bar(renderer, font, location);
        char prompt[96];
        if (describe_ahead(prompt, sizeof(prompt)))
            station_draw_prompt(renderer, font, prompt, VIEW_HEIGHT - 140);
        station_draw_hint(renderer, font, walk_hint());
    } else {
        station_draw_dim(renderer);
        station_draw_top_bar(renderer, font, location);
        switch (screen) {
            case SCREEN_SHOP:   draw_shop(renderer, font);   break;
            case SCREEN_TALK:   draw_talk(renderer, font);   break;
            case SCREEN_TRAVEL: draw_travel(renderer, font); break;
            case SCREEN_COUNTER: draw_counter(renderer, font); break;
            case SCREEN_CHARACTER: draw_character(renderer, font); break;
            case SCREEN_ARMORY: draw_armory(renderer, font); break;
            case SCREEN_BOARD:  draw_board(renderer, font);  break;
            case SCREEN_ACROSS: draw_across(renderer, font); break;
            case SCREEN_JOBS:   draw_jobs(renderer, font);   break;
            default: break;
        }
        char back[24];
        snprintf(back, sizeof(back), "%s  back", back_key());
        station_draw_hint(renderer, font, back);
    }

    if (notice[0] && !SDL_TICKS_PASSED(SDL_GetTicks(), notice_until))
        station_draw_prompt(renderer, font, notice, VIEW_HEIGHT - 220);

    // Fast travel: black over everything, with where you are going on it
    // while it is dark enough to read.
    int alpha = fade_alpha();
    if (alpha > 0) {
        SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, (Uint8)alpha);
        SDL_RenderFillRect(renderer, &all);
        if (alpha > 160) {
            int tw = 0, th = 0;
            TTF_SizeText(font, fade_caption, &tw, &th);
            SDL_Color dim = { 170, 170, 180, 255 };
            draw_text(renderer, font, fade_caption, (VIEW_WIDTH - tw) / 2,
                      (VIEW_HEIGHT - th) / 2, dim, 0);
        }
    }

    debug_view_draw(renderer, font);
}
