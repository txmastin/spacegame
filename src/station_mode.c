#include "session.h"
#include "station_mode.h"
#include "music.h"
#include "decor.h"
#include "story.h"
#include "mail.h"
#include "broker.h"
#include "emote.h"
#include "vfx.h"
#include "psionics.h"
#include "technique.h"
#include "food.h"
#include "station_draw.h"
#include "station_map.h"
#include "people.h"
#include "talk.h"
#include "travel.h"
#include "walker.h"
#include "world.h"
#include "save.h"
#include "ui.h"
#include "skin.h"
#include "mission.h"
#include "hangar.h"
#include "render.h"
#include "refine.h"
#include "fitting.h"
#include "outfit.h"
#include "cargo.h"
#include "contracts.h"
#include "ship.h"
#include "input.h"
#include "cargo.h"
#include "camera.h"
#include "decorate_mode.h"
#include "cave.h"
#include "stock.h"
#include "clock.h"
#include "flight.h"
#include "controls_menu.h"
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
#include "foe.h"
#include "inventory.h"
#include "loot.h"
#include "scrap.h"
#include "home.h"
#include "home_view.h"
#include "barter.h"
#include "journal_view.h"
#include "retro.h"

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
    SCREEN_INVENTORY, // what you own and carry, from the pause menu: wield and wear it here
    SCREEN_OUTFIT,    // you in outline, what you have on: from the inventory
    SCREEN_BARTER,    // trading at the outfitter or the armory (barter.c)
    SCREEN_POST,      // the Post Office: your letters and packages
    SCREEN_ASCENSION, // the Center of Ascension and Declination
    SCREEN_BROKER,    // the Commodity Broker: goods on paper, prices wandering
    SCREEN_ORDER,     // an Order hall's teacher: psionic abilities
    SCREEN_TRAINING,  // a mercenary teaching special attacks, from talking
    SCREEN_DEV_GIVE,  // DEBUG: F4, any item or ability, free
    SCREEN_BOARD,     // the contract board: local work
    SCREEN_JOBS,      // the journal: your jobs to tick off, and the diary
    SCREEN_WAIT,      // letting time pass, from the pause menu
    SCREEN_JOIN,      // split screen: which save player 2 brings in
    SCREEN_REFINER,   // an ore trader's refiner: load raw ore, collect refined
    SCREEN_HOSTEL,    // a hostel bed: rent it for the night
    SCREEN_FITTING,   // the hull laid out, parts going on and off (fitting.c)
    SCREEN_ACROSS,    // at a staffed counter: do business, or talk
    SCREEN_LOOT,      // after a fight won: what they dropped (loot.c)
    SCREEN_HOME       // a home's chest, its bed, or buying it (home_view.c)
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
static int wait_queued;   // B pressed before your turn came: it waits as soon as it does
static int fight_selected = 0;
static int fight_cursor_x, fight_cursor_y;
static int fight_target = 0;   // index into the current targets
static int fight_ability = 0;  // index into the abilities you know

// The abilities you know, in their usual order.
static int known_abilities(Ability out[]) {
    int n = 0;
    for (int a = 0; a < ABILITY_COUNT; a++) if (ability_known((Ability)a)) out[n++] = (Ability)a;
    return n;
}

static Ability chosen_ability(void) {
    Ability known[ABILITY_COUNT];
    int n = known_abilities(known);
    if (n == 0) return ABILITY_SPARK;
    if (fight_ability >= n) fight_ability = 0;
    return known[fight_ability];
}

static int fight_tech = 0;     // index into the techniques you know
static int fight_food = 0;     // index into what you carry

static int carried_food(Food out[]) {
    int n = 0;
    for (int f = 0; f < FOOD_COUNT; f++) if (food_carried((Food)f) > 0) out[n++] = (Food)f;
    return n;
}

static Icon icon_for_food(Food f) { return food_def(f)->drink ? ICON_POTION : ICON_DISH; }

// Lists of choices in a fight are grids this wide (narrower in a narrow view).
#define FIGHT_LIST_COLUMNS (ui_narrow() ? 2 : 3)
// Left and right step through a grid; up and down jump a row.
static int grid_step(int at, int n, const InputState* input) {
    if (n <= 0) return 0;
    if (input->step_x) at = (at + input->step_x + n) % n;
    if (input->step_y) {
        int to = at + input->step_y * FIGHT_LIST_COLUMNS;
        if (to >= 0 && to < n) at = to;
    }
    return at;
}

/* A click or tap on the map, as the tile under it. 0 if there was none. */
static int clicked_tile(const InputState* input, int* tx, int* ty) {
    if (!input->clicked) return 0;
    int cx, cy;
    station_draw_camera(&cx, &cy);
    *tx = (input->click_x + cx) / TILE_SCREEN;
    *ty = (input->click_y + cy) / TILE_SCREEN;
    return 1;
}

/* Which of `targets` was clicked on, as an index into them; -1 if none. */
static int clicked_target(const InputState* input, const int targets[], int n) {
    int tx, ty;
    if (!clicked_tile(input, &tx, &ty)) return -1;
    for (int i = 0; i < n; i++) {
        const Fighter* f = combat_fighter(targets[i]);
        if (f && f->x == tx && f->y == ty) return i;
    }
    return -1;
}

static int known_techniques(Technique out[]) {
    int n = 0;
    for (int t = 0; t < TECH_COUNT; t++) if (technique_known((Technique)t)) out[n++] = (Technique)t;
    return n;
}

static Technique chosen_technique(void) {
    Technique known[TECH_COUNT];
    int n = known_techniques(known);
    if (n == 0) return TECH_OVERHEAD_SLAM;
    if (fight_tech >= n) fight_tech = 0;
    return known[fight_tech];
}

static const char* tech_refusal(TechCheck c) {
    switch (c) {
        case TECH_UNKNOWN:   return "You don't know that one.";
        case TECH_NOT_NOW:   return "Not your turn.";
        case TECH_TIRED:     return "Too tired.";
        case TECH_NO_GUN:    return "That needs a gun in hand.";
        case TECH_NO_TARGET: return "Nobody it would reach.";
        default:             return "";
    }
}

static const char* cast_refusal(CastCheck c) {
    switch (c) {
        case CAST_UNKNOWN:   return "You don't know that one.";
        case CAST_USED:      return "You've already acted this turn.";
        case CAST_NO_PSI:    return "Not enough psi.";
        case CAST_NO_TARGET: return "Nobody in range you can see.";
        case CAST_UNHURT:    return "You're not hurt.";
        default:             return "";
    }
}
// The orders, two by two: Action Move / Items Run. B waits. Action opens a
// row of its own: Attack Special Psionics.
enum { FIGHT_ACTION, FIGHT_MOVE, FIGHT_ITEMS, FIGHT_RUN, FIGHT_OPTION_COUNT };
#define FIGHT_COLUMNS 2
enum { ACTION_ATTACK, ACTION_SPECIAL, ACTION_PSI, ACTION_COUNT };
static int fight_action = ACTION_ATTACK;

/* Health comes back slowly with time: a point every few game minutes. */
#define REGEN_MINUTES 12
static unsigned regen_from = 0;

static int order_selected = 0;
static int training_selected = 0;
static Screen fitting_return = SCREEN_SHOP;   // where the fitting view goes back to

/* The counter menu: the shop itself first, then what is on its shelf, then
   what you could sell it. */
#define COUNTER_MAX 40
typedef enum { COUNTER_SHOP, COUNTER_BUY, COUNTER_SELL, COUNTER_STORY } CounterRowKind;
static CounterRowKind counter_kind[COUNTER_MAX];
static int  counter_artifact[COUNTER_MAX];
static char counter_label[COUNTER_MAX][96];
static int  counter_count = 0;
static int  counter_selected = 0;
static StationDest counter_dest = DEST_NONE;
static int  counter_building = -1;

/* The same pause menu as in flight, so the settings can be changed from
   either half of the game. */
enum { PAUSE_RESUME, PAUSE_WAIT, PAUSE_INVENTORY, PAUSE_JOBS, PAUSE_CHARACTER, PAUSE_FLIGHT, PAUSE_CONTROLS,
       PAUSE_COOP, PAUSE_EXIT, PAUSE_OPTION_COUNT };

/* Split screen. Player 1, alone and docked, asks a second player in from a
   save slot of theirs (SCREEN_JOIN); main does the joining. With two playing
   the same place on the menu stops everything for both, and player 2's last
   one is leaving, not quitting. */
static int join_slots[SAVE_SLOTS], join_count = 0, join_selected = 0;
static int join_requested = -1, leave_requested = 0;
static int pause_both_by = -1;   // everyone's: the player who stopped the world, or -1

int station_take_join_request(void) { int s = join_requested; join_requested = -1; return s; }
int station_take_leave_request(void) { int l = leave_requested; leave_requested = 0; return l; }
int station_mode_pause_both(void) { return pause_both_by; }
void station_mode_clear_pause_both(void) { pause_both_by = -1; }
void station_mode_set_pause_both(int who) { pause_both_by = who; }

static void open_join(void) {
    SaveInfo info[SAVE_SLOTS];
    save_list(info);
    join_count = 0;
    for (int s = 0; s < SAVE_SLOTS; s++)
        if (info[s].used && info[s].compatible && s != save_current_slot()) join_slots[join_count++] = s;
    join_selected = 0;
}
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
static int dev_desk = 0;           // the shop screen is Port Development's liaison's list
static int dev_desk_person = -1;   // who: people_development_contact
static int hangar_selected = 0;
static int shipyard_selected = 0;
static int bar_selected = 0;
static int launch_requested = 0;


static int talk_selected = 0;
static int is_trash_bin(int x, int y);    // below
static int cat_at(int x, int y);          // below

// A stocked container just ahead: its index, or -1.
static int scrap_facing(int fx, int fy) { return scrap_at_tile(fx, fy); }
// A place's name where you stand (a bar may have one of its own).
static const char* here_name(StationDest dest);
static int hostel_bed_at(int x, int y);
static char typed_text[480];    // the reply being typed out (below)
static int  late_who = -1, late_mood = 0;   // a reaction held back till the words are out (a sigh at the end)

static TravelOption travel[TRAVEL_MAX_OPTIONS];
static int travel_count = 0;
static int travel_selected = 0;
static StationDest travel_via = DEST_NONE;

/* Fast travel cuts through black: a quick fade out, the move made while the
   screen is dark, then a fade back in at the other end. Input waits. */
#define FADE_OUT_MS 450
#define FADE_IN_MS  600

typedef enum { FADE_NONE, FADE_OUT, FADE_IN } FadePhase;
typedef enum { ARRIVE_TRAVEL, ARRIVE_COURSE, ARRIVE_KNOCKED_OUT, ARRIVE_WAIT } ArrivalKind;
static int wait_minutes = 0;   // ARRIVE_WAIT
static int wait_selected = 0;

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

static void show_notice(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(notice, sizeof(notice), fmt, args);
    va_end(args);
    notice_until = SDL_GetTicks() + 2500;
}

// Split screen: whether this player is on foot somewhere (not flying).
static int on_deck = 0;

int station_take_launch_request(void) {
    int requested = launch_requested;
    launch_requested = 0;
    if (requested) on_deck = 0;
    return requested;
}

int station_take_quit_request(void) {
    int requested = quit_requested;
    quit_requested = 0;
    return requested;
}

int station_mode_is_paused(void) {
    return screen == SCREEN_PAUSE || debug_view_open() || decorate_mode_is_open() || home_deco_is_open();
}

int station_board_is_open(void) {
    return screen != SCREEN_NONE;
}

// Going to bed (sleep_start): where you got in from, while you are in it.
static int nap_active(void);
static void nap_cancel(void);

/* The tile you face, or -- if that is the far end of something lying or
   leaning over it, like a bed's head -- the tile that piece stands on, so
   either end of it is the piece. */
static void piece_ahead(int* fx, int* fy) {
    walker_facing_tile(&player, fx, fy);
    int ax, ay;
    if (station_map_piece_over(*fx, *fy, &ax, &ay)) { *fx = ax; *fy = ay; }
}
static int nap_back_x, nap_back_y;
static Facing nap_face;

// Copies where the player stands into the world record, so it is saved.
// In bed, that is beside it: nobody wakes up inside the furniture.
static void remember_position(void) {
    int in_bed = nap_active();
    world.player.foot_x = in_bed ? nap_back_x : player.x;
    world.player.foot_y = in_bed ? nap_back_y : player.y;
    world.player.foot_facing = in_bed ? nap_face : player.facing;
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
    dev_desk = 0;
    talk_end();
}

void station_mode_reset(void) {
    nap_cancel();
    // Back at a port, however you got here: any cave is behind you.
    if (cave_is_inside()) cave_leave();
    // Whether you docked or were towed in, you step off in the hangar.
    station_map_set_current(world.player.station);
    on_deck = 1;
    people_motion_arrive();   // everyone on their spot, unless the other is about here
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
    hangar_build_shipyard();
    shipyard_selected = hangar_first_selectable();
}

/* Into a cave (cave_enter has made it): just inside the arch, looking in. */
void station_mode_enter_cave(void) {
    close_screens();
    launch_requested = 0;
    station_map_set_current(STATION_MAP_CAVE);
    on_deck = 1;
    int ex, ey;
    if (!station_map_cave_exit(&ex, &ey)) { ex = 2; ey = 2; }
    walker_place(&player, ex, ey + 2, FACE_DOWN);   // below both rows of the front
    remember_position();
    last_tick = SDL_GetTicks();
    regen_from = world.time.minutes;
}

void station_mode_restore(void) {
    people_motion_reset();   // everyone on their spot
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

/* The factions' offices, each with its own contracts. Port Development has
   no counter: its liaison in Kestrel Port's Hub talks the work over with you
   (dev_desk, with no counter open). The Ore Exchange only buys ore. */
static int office_faction(StationDest dest) {
    switch (dest) {
        case DEST_NONE:      return dev_desk ? MFACTION_DEVELOPMENT : -1;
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
        case DEST_TRADER:    contracts_build_exchange();  break;
        default:
            if (office_faction(open_dest) >= 0) contracts_build(board_tab, 0);
            break;
    }
}

// Opens a screen with its cursor somewhere sensible. The rows can change
// between visits, so an old cursor might point past the end.
static void open_shop(StationDest dest, int building) {
    screen = SCREEN_SHOP;
    open_dest = dest;
    open_building = building;
    // Each counter carries its own district's stock, and posts its own board.
    const Building* b = building >= 0 ? station_map_building(building) : NULL;
    stock_at(b ? b->district : geo_port_district(world.player.station));
    if (office_faction(dest) >= 0) board_tab = (MissionFaction)office_faction(dest);
    refresh_panel();
    board_selected = contracts_first_selectable();
    bar_selected = 0;
    if (dest == DEST_SHIPYARD) shipyard_selected = hangar_first_selectable();
    else                            hangar_selected = hangar_default_row();
}

// Port Development's liaison's list: its ore contracts, to take and to hand
// the ore in against, from the conversation.
static void open_dev_desk(int person) {
    talk_end();
    screen = SCREEN_SHOP;
    open_dest = DEST_NONE;
    open_building = -1;
    dev_desk = 1;
    dev_desk_person = person;
    stock_at(DEVELOPMENT_DISTRICT);
    board_tab = MFACTION_DEVELOPMENT;
    refresh_panel();
    board_selected = contracts_first_selectable();
}

// A counter's own screen: the armory and the Order have their own, the rest
// the shop.
static int post_selected = 0, post_reading = -1;
static int broker_selected = 0;

static void open_business(StationDest dest, int building) {
    if (dest == DEST_POST)      { post_selected = 0; post_reading = -1; screen = SCREEN_POST; return; }
    if (dest == DEST_ASCENSION) { screen = SCREEN_ASCENSION; return; }
    if (dest == DEST_BROKER)    { broker_selected = 0; screen = SCREEN_BROKER; return; }
    if (dest == DEST_ORDER) {
        order_selected = 0;
        screen = SCREEN_ORDER;
        return;
    }
    if (dest == DEST_ARMORY || dest == DEST_OUTFITTER) {
        // Trading, both sides of the counter at once.
        const Building* b = building >= 0 ? station_map_building(building) : NULL;
        stock_at(b ? b->district : geo_port_district(world.player.station));
        open_dest = dest;
        open_building = building;
        barter_open(dest, building);
        screen = SCREEN_BARTER;
        return;
    }
    open_shop(dest, building);
}

// Counters that deal in artifacts: the armory shelves gear; the others buy
// their own kind (artifact_buyer).
static int shelves_curios(StationDest dest) {
    return dest == DEST_ARMORY || dest == DEST_ORDER || dest == DEST_AUTHORITY ||
           dest == DEST_OUTFITTER || dest == DEST_SHIPYARD;
}

static void build_counter(void) {
    int station = station_map_current();
    counter_count = 0;

    counter_kind[0] = COUNTER_SHOP;
    counter_artifact[0] = -1;
    snprintf(counter_label[0], sizeof(counter_label[0]), "%s", here_name(counter_dest));
    counter_count = 1;

    int items[COUNTER_MAX];
    int n = artifact_on_shelf(station, counter_building, items, COUNTER_MAX);
    for (int i = 0; i < n && counter_count < COUNTER_MAX; i++, counter_count++) {
        counter_kind[counter_count] = COUNTER_BUY;
        counter_artifact[counter_count] = items[i];
        snprintf(counter_label[counter_count], sizeof(counter_label[0]), "Buy   %-32s %5d cr",
                 artifact_def(items[i])->name, artifact_def(items[i])->value);
    }
    // Something a story put there (story.h).
    char shelf[48];
    int price;
    if (counter_count < COUNTER_MAX && story_shelf(station, counter_building, shelf, sizeof(shelf), &price)) {
        counter_kind[counter_count] = COUNTER_STORY;
        counter_artifact[counter_count] = -1;
        snprintf(counter_label[counter_count], sizeof(counter_label[0]), "Buy   %-32s %5d cr", shelf, price);
        counter_count++;
    }
    n = artifact_carried(items, COUNTER_MAX);
    for (int i = 0; i < n && counter_count < COUNTER_MAX; i++) {
        if (artifact_buyer(items[i]) != (int)counter_dest) continue;   // not what they deal in
        counter_kind[counter_count] = COUNTER_SELL;
        counter_artifact[counter_count] = items[i];
        snprintf(counter_label[counter_count], sizeof(counter_label[0]), "Sell  %-32s %5d cr",
                 artifact_def(items[i])->name, artifact_sell_price(items[i]));
        counter_count++;
    }
    if (counter_selected >= counter_count) counter_selected = counter_count - 1;
}

/* A shop that has curios on its shelf, or could buy yours, asks which you
   came for. Anywhere else goes straight to the usual screen. */
static void build_board(void) {
    // This district's notices first, then the rest of the station's: the
    // districts without a board of their own post here too.
    board_row_count = job_posted_in(board_district, board_rows, BOARD_ROWS);
    int station = geo_district(board_district)->station;
    for (int d = 0; d < GEO_DISTRICT_COUNT && board_row_count < BOARD_ROWS; d++)
        if (d != board_district && geo_district(d)->station == station)
            board_row_count += job_posted_in(d, board_rows + board_row_count, BOARD_ROWS - board_row_count);
    if (board_cursor >= board_row_count) board_cursor = board_row_count - 1;
    if (board_cursor < 0) board_cursor = 0;
}

static void update_board(const InputState* input) {
    if (board_row_count == 0) return;
    if (input->menu_up)   board_cursor = (board_cursor - 1 + board_row_count) % board_row_count;
    if (input->menu_down) board_cursor = (board_cursor + 1) % board_row_count;
    if (!input->menu_confirm) return;

    int j = board_rows[board_cursor];
    const char* problem = job_accept_problem(j);
    if (problem || !job_accept(j)) { show_notice("%s", problem ? problem : "You can't take that one."); return; }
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
        job_board_line(board_rows[i], board_district, lines[i], sizeof(lines[i]));
        rows[i] = lines[i];
    }
    char title[96];
    snprintf(title, sizeof(title), "Contracts - %s", geo_district(board_district)->name);
    const char* intro[2] = { "Notices pinned up by people from all over the station. The pay is on the slip.",
                             board_row_count > 0 ? "" : "Nothing local today." };
    char footer[96];
    int mine[JOB_MAX];
    snprintf(footer, sizeof(footer), "Jobs taken: %d of %d.  Pick one to take it.",
             job_active(mine, JOB_MAX), JOB_ACTIVE_MAX);
    Icon icons[BOARD_ROWS];
    for (int i = 0; i < board_row_count; i++) icons[i] = ICON_PAPER;
    draw_list_screen_icons(r, font, title, intro, 2, rows, icons, board_row_count,
                           board_row_count ? board_cursor : -1, footer);
}

static void play_moods(int person);   // a conversation's reactions, below

/* The story's thing on a shelf: not for sale, as it turns out. The keeper
   has words about it. */
static void shelf_story(int building) {
    StoryReply said;
    int keeper = story_shelf_pick(station_map_current(), building, &said);
    if (keeper < 0) return;
    talk_begin_with(keeper, &said);
    if (talk_person() < 0) return;
    typed_text[0] = '\0';
    screen = SCREEN_TALK;
    talk_selected = 0;
    play_moods(keeper);
    save_write();
}

static void open_counter(StationDest dest, int building) {
    if (dest == DEST_ARMORY || dest == DEST_OUTFITTER) {   // the curios are on the trading screen
        open_business(dest, building);
        return;
    }
    if (dest == DEST_MISSIONS) {
        board_district = station_map_district_at(player.x, player.y);
        if (board_district < 0) board_district = geo_port_district(station_map_current());
        board_cursor = 0;
        build_board();
        screen = SCREEN_BOARD;
        return;
    }
    int items[ARTIFACT_COUNT];
    int station = station_map_current();
    int sellable = 0, carried = artifact_carried(items, ARTIFACT_COUNT);
    for (int i = 0; i < carried; i++) sellable += artifact_buyer(items[i]) == (int)dest;
    char shelf[48];
    int price;
    int story = story_shelf(station, building, shelf, sizeof(shelf), &price);   // a story's, not a curio
    if (!story && (!shelves_curios(dest) || (artifact_on_shelf(station, building, items, 1) == 0 && sellable == 0))) {
        open_business(dest, building);
        return;
    }
    counter_dest = dest;
    counter_building = building;
    counter_selected = 0;
    build_counter();
    screen = SCREEN_COUNTER;
}

static void play_moods(int person);   // a conversation's reactions, below

static void update_counter(const InputState* input) {
    if (input->menu_up)   counter_selected = (counter_selected - 1 + counter_count) % counter_count;
    if (input->menu_down) counter_selected = (counter_selected + 1) % counter_count;
    if (!input->menu_confirm) return;

    int a = counter_artifact[counter_selected];
    switch (counter_kind[counter_selected]) {
        case COUNTER_SHOP:
            open_business(counter_dest, counter_building);
            return;
        case COUNTER_BUY:
            if (!artifact_buy(a)) { show_notice("Not enough credits."); return; }
            show_notice("Bought %s.", artifact_def(a)->name);
            break;
        case COUNTER_SELL:
            if (!artifact_sell(a, station_map_current(), counter_building)) {
                show_notice("Nobody here to buy it.");
                return;
            }
            show_notice("Sold %s.", artifact_def(a)->name);
            break;
        case COUNTER_STORY:
            shelf_story(counter_building);
            return;
    }
    save_write();
    build_counter();
}

/* The ship beside the shipyard and outfitter lists: the hull on the chosen
   row, or your own hull showing off the chosen part. */
static int preview_top = 0;   // under the contracts and hold, in the left column
static int preview_x = STATION_COLUMN_X;   // beside them, in a narrow view

static void draw_row_preview(SDL_Renderer* r, int row, int own_hull_otherwise) {
    HangarPreview p = hangar_row_preview(row);
    if (p.kind == 0 && own_hull_otherwise && ship_is_owned()) p.kind = 1;   // your ship, as it sits
    if (p.kind == 0) return;
    ShipPreview what = PREVIEW_HULL;
    if (p.kind == 2) what = p.module == MODULE_CANNON     ? PREVIEW_CANNON
                          : p.module == MODULE_BEAM_LASER ? PREVIEW_BEAM_LASER
                          : p.module == MODULE_MINING_LASER ? PREVIEW_MINING_LASER
                          : (ShipPreview)PREVIEW_PART(SLOT_HARDPOINT, p.module);
    if (p.kind == 4) what = PREVIEW_CANNON;
    if (p.kind == 5) what = PREVIEW_POWER;
    if (p.kind == 6) what = PREVIEW_THRUSTER;
    if (p.kind == 3)
        what = p.aux == AUX_SHIELD      ? PREVIEW_SHIELD
             : p.aux == AUX_AUTO_MINER  ? PREVIEW_AUTO_MINER
             : p.aux == AUX_ROVER        ? PREVIEW_ROVER
             : p.aux == AUX_REFINER      ? PREVIEW_REFINER
             : p.aux == AUX_AMMO_FAB     ? PREVIEW_AMMO_FAB
             : (ShipPreview)PREVIEW_PART(SLOT_AUX, p.aux);
    int size = STATION_COLUMN_W, room = VIEW_HEIGHT - 110 - preview_top;
    if (size > room) size = room;
    if (size > VIEW_WIDTH - STATION_PAD - preview_x) size = VIEW_WIDTH - STATION_PAD - preview_x;
    if (size < 160) return;
    SDL_Rect frame = { preview_x, preview_top, size, size };
    skin_panel(r, frame, SKIN_FRAME, 255);   // framed like the boxes above it
    SDL_Rect box = { frame.x + 8, frame.y + 8, frame.w - 16, frame.h - 16 };
    draw_ship_preview(r, box, p.ship_class, what, p.size, SDL_GetTicks());
}

static void draw_counter(SDL_Renderer* r, TTF_Font* font) {
    const char* lines[COUNTER_MAX];
    Icon icons[COUNTER_MAX];
    for (int i = 0; i < counter_count; i++) {
        lines[i] = counter_label[i];
        icons[i] = counter_kind[i] == COUNTER_SHOP || counter_kind[i] == COUNTER_STORY
                   ? ICON_BAG : icon_for_artifact(counter_artifact[i]);
    }
    char title[96];
    snprintf(title, sizeof(title), "%s - %s", here_name(counter_dest),
             station_map_area_name(player.x, player.y));
    const char* intro[1] = { "\"Something caught your eye?\"" };
    char footer[48];
    snprintf(footer, sizeof(footer), "You have %d cr.", credits_get());
    draw_list_screen_icons(r, font, title, intro, 1, lines, icons, counter_count, counter_selected, footer);
}

// Whatever reactions the last line brought: theirs, then yours a beat after.
static void play_moods(int person) {
    int them, you, other_mood;
    talk_take_moods(&them, &you);
    int other = talk_take_other_mood(&other_mood);
    const char* note = talk_take_notice();
    if (note) show_notice("%s", note);
    if (other >= 0 && other_mood) emote_play(other, (Mood)other_mood, 0);
    if (them && talk_take_late()) { late_who = person; late_mood = them; them = MOOD_NONE; }
    if (them) emote_play(person, (Mood)them, 0);
    if (you)  emote_play(EMOTE_YOU, (Mood)you, them ? 650 : 0);
}

/* Things within reach you can use, marked: a little bobbing chevron over
   each, so a trash can or a bed reads as more than scenery. A counter gets
   one, over the spot where you'd stand to use it. */
#define USABLE_REACH 2

static void draw_mark(SDL_Renderer* r, int sx, int sy) {
    float t = SDL_GetTicks() / 1000.0f;
    int bob = (int)(sinf(t * 4.0f) * 3.0f);
    Uint8 a = (Uint8)(170 + 60 * sinf(t * 3.0f));
    for (int row = 0; row < 7; row++) {   // a chevron, point down
        int half = 7 - row;
        SDL_SetRenderDrawColor(r, 20, 30, 34, (Uint8)(a * 3 / 4));
        SDL_RenderDrawLine(r, sx - half - 1, sy + bob + row, sx + half + 1, sy + bob + row);
        SDL_SetRenderDrawColor(r, 140, 250, 230, a);
        if (row < 6) SDL_RenderDrawLine(r, sx - half + 1, sy + bob + row, sx + half - 1, sy + bob + row);
    }
}

static void draw_usable_marks(SDL_Renderer* r) {
    int cx, cy;
    station_draw_camera(&cx, &cy);
    int st = station_map_current();
    // Scrap worth going through, here or out in a cave.
    for (int i = 0; i < scrap_count(); i++) {
        const ScrapPile* p = scrap_get(i);
        if (!p || p->station != st || !scrap_full(i, clock_day())) continue;
        if (abs(p->x - player.x) > USABLE_REACH || abs(p->y - player.y) > USABLE_REACH) continue;
        draw_mark(r, p->x * TILE_SCREEN + TILE_SCREEN / 2 - cx, p->y * TILE_SCREEN - 18 - cy);
    }
    if (station_map_is_cave()) return;
    for (int y = player.y - USABLE_REACH; y <= player.y + USABLE_REACH; y++)
        for (int x = player.x - USABLE_REACH; x <= player.x + USABLE_REACH; x++) {
            int usable = is_trash_bin(x, y) || station_map_refiner_at(x, y) >= 0 ||
                         (hostel_bed_at(x, y) && people_at(st, x, y) < 0);
            if (usable) draw_mark(r, x * TILE_SCREEN + TILE_SCREEN / 2 - cx, y * TILE_SCREEN - 18 - cy);
        }
    // Counters: over the counter tile facing where you'd stand.
    for (int b = 0; b < station_map_building_count(); b++) {
        const Building* bd = station_map_building(b);
        if (bd->kind != BUILDING_SHOP || bd->arrive_x < 0) continue;
        if (abs(bd->arrive_x - player.x) > USABLE_REACH || abs(bd->arrive_y - player.y) > USABLE_REACH) continue;
        static const int DX[4] = { 0, 0, 1, -1 }, DY[4] = { -1, 1, 0, 0 };
        for (int k = 0; k < 4; k++) {
            int x = bd->arrive_x + DX[k], y = bd->arrive_y + DY[k];
            if (station_map_dest(x, y) == DEST_NONE) continue;
            draw_mark(r, x * TILE_SCREEN + TILE_SCREEN / 2 - cx, y * TILE_SCREEN - 18 - cy);
            break;
        }
    }
}

static void open_talk(int person) {
    talk_begin(person);
    if (talk_person() < 0) return;
    play_moods(person);
    typed_text[0] = '\0';   // a greeting heard before is typed again
    late_mood = MOOD_NONE;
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
    // Deliveries and sales reflow immediately.
    if (open_dest == DEST_TRADER) contracts_build_exchange();
    else                          contracts_build(board_tab, 0);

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
// The shipyard: buy hulls. Owning several lets you fit them differently.
static void update_shipyard_panel(const InputState* input) {
    hangar_build_shipyard();

    if (input->menu_up)   shipyard_selected = hangar_next_selectable(shipyard_selected, -1);
    if (input->menu_down) shipyard_selected = hangar_next_selectable(shipyard_selected, +1);

    if (input->menu_confirm) {
        const HangarRow* chosen = hangar_get_row(shipyard_selected);
        int hull = chosen && chosen->kind == HANGAR_ROW_HULL;
        if (hangar_activate(shipyard_selected) != HANGAR_ACTION_HULL && hull) {
            if (ship_fleet_count() >= FLEET_MAX) show_notice("Your fleet is full: %d hulls.", FLEET_MAX);
            else                                 show_notice("Not enough credits.");
        }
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
        if (action == HANGAR_ACTION_FIT) { fitting_open(); fitting_return = SCREEN_SHOP; screen = SCREEN_FITTING; return; }
        // A hull with no thrusters running goes nowhere, under its own power.
        if ((action == HANGAR_ACTION_LAUNCH || action == HANGAR_ACTION_COURSE) && ship_flight_problem()) {
            show_notice("%s", ship_flight_problem());
            return;
        }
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

// A bar: its own menu, a few credits a go, for your pockets.
static void update_lounge_panel(const InputState* input) {
    Food menu[FOOD_COUNT];
    int n = food_menu(stock_district(), menu, FOOD_COUNT);
    if (n == 0) return;
    if (bar_selected < 0 || bar_selected >= n) bar_selected = 0;
    if (input->menu_up)   bar_selected = (bar_selected - 1 + n) % n;
    if (input->menu_down) bar_selected = (bar_selected + 1) % n;
    if (!input->menu_confirm) return;

    Food f = menu[bar_selected];
    if (food_carried(f) >= FOOD_CARRY_MAX)
        show_notice("You can't carry any more %s.", food_def(f)->name);
    else if (!food_buy(f))
        show_notice("Not enough credits.");
    else
        show_notice("Bought %s. You have %d.", food_def(f)->name, food_carried(f));
}

static void draw_bar(SDL_Renderer* r, TTF_Font* font) {
    Food menu[FOOD_COUNT];
    int n = food_menu(stock_district(), menu, FOOD_COUNT);
    static char lines[FOOD_COUNT][112];
    const char* rows[FOOD_COUNT];
    Icon icons[FOOD_COUNT];
    for (int i = 0; i < n; i++) {
        const FoodDef* d = food_def(menu[i]);
        char effect[48], have[16] = "";
        food_effect_text(menu[i], effect, sizeof(effect));
        if (food_carried(menu[i])) snprintf(have, sizeof(have), "have %d", food_carried(menu[i]));
        if (ui_narrow())   // a narrow view: tighter columns, so the price stays on
            snprintf(lines[i], sizeof(lines[i]), "%-16s %-14s %-7s %3d cr", d->name, effect, have, d->price);
        else
            snprintf(lines[i], sizeof(lines[i]), "%-19s %-30s %-7s %3d cr", d->name, effect, have, d->price);
        rows[i] = lines[i];
        icons[i] = d->drink ? ICON_POTION : ICON_DISH;
    }
    int sel = bar_selected >= 0 && bar_selected < n ? bar_selected : 0;
    char title[96], footer[96];
    snprintf(title, sizeof(title), "%s - %s%s", food_bar_name(stock_district()), geo_district(stock_district())->name,
             food_bar_all_night(stock_district()) ? "  (open all night)" : "");
    snprintf(footer, sizeof(footer), "You have %d cr. Eat or drink it in a fight: Items.", credits_get());
    const char* intro[1] = { n ? food_def(menu[sel])->blurb : "" };
    draw_list_screen_icons(r, font, title, intro, 1, rows, icons, n, sel, footer);
}

/* What they say comes out typed, quickly, a soft click every other letter.
   A press while it's typing finishes the line instead of answering. */
#define TYPE_PER_SECOND 38.5f
static float typed_shown;       // letters of it out so far
static int   typed_clicks;      // letters clicked for

static void typer_sync(void) {
    const char* reply = talk_reply();
    if (strcmp(reply, typed_text) == 0) return;
    snprintf(typed_text, sizeof(typed_text), "%s", reply);
    typed_shown = 0.0f;
    typed_clicks = 0;
}

static int typer_busy(void) { return (int)typed_shown < (int)strlen(typed_text); }

static void typer_update(float dt) {
    int len = (int)strlen(typed_text);
    if (!typer_busy()) return;
    typed_shown += dt * TYPE_PER_SECOND;
    if (typed_shown > len) typed_shown = (float)len;
    for (int i = typed_clicks; i < (int)typed_shown; i++) {
        char ch = typed_text[i];
        if (ch != ' ' && i % 2 == 0) { sound_type_click(); break; }   // one a frame at most
    }
    typed_clicks = (int)typed_shown;
}

// Squared up to in a conversation: the fight starts where you stand.
static void start_story_fight(void) {
    if (!story_fight_begin()) return;
    if (!combat_try_start(player.x, player.y, player.facing)) {
        StoryReply none;
        story_fight_over(0, &none);   // couldn't start after all: as you were
        return;
    }
    screen = SCREEN_FIGHT;
    fight_view = FIGHT_VIEW_WATCH;
    wait_queued = 0;
    fight_selected = FIGHT_ACTION;
}

static void update_talk(const InputState* input, float dt) {
    // A scene's walking: no words, nothing to choose; on when they get there.
    if (story_scene_walking()) {
        StoryReply next;
        if (story_scene_next(&next)) {
            talk_show(&next);
            play_moods(talk_person());
            talk_selected = 0;
            save_write();
        }
        return;
    }
    int count = talk_option_count();
    if (count == 0) { close_screens(); return; }

    typer_sync();
    if (typer_busy()) {
        if (input->menu_confirm) { typed_shown = (float)strlen(typed_text); return; }
        typer_update(dt);
    }
    // The words are out: whatever reaction was waiting on them.
    if (!typer_busy() && late_mood != MOOD_NONE) {
        emote_play(late_who, (Mood)late_mood, 0);
        late_mood = MOOD_NONE;
    }

    if (input->menu_up)   talk_selected = (talk_selected - 1 + count) % count;
    if (input->menu_down) talk_selected = (talk_selected + 1) % count;

    if (input->menu_confirm) {
        int who = talk_person();
        int more = talk_choose(talk_selected);
        play_moods(who);
        if (!more) {
            const char* parting = talk_take_parting();
            const Person* p = people_get(who);
            close_screens();
            if (parting && p) show_notice("%s: \"%s\"", p->name, parting);
            if (story_take_changed()) save_write();
            if (story_take_fight()) start_story_fight();
            return;
        }
        if (story_take_changed()) save_write();   // a story moved on
        // A different list (asking the way, and back): start at its top.
        if (talk_option_count() != count) talk_selected = 0;
    }
    if (talk_take_training()) {
        training_selected = 0;
        screen = SCREEN_TRAINING;
    }
    if (talk_take_contracts()) open_dev_desk(talk_person());
}

static void open_inventory(void);   // the inventory, below

static void update_pause(const InputState* input) {
    if (controls_menu_is_open()) { controls_menu_update(input); return; }   // its own Esc and B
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
        case PAUSE_WAIT:
            if (pause_from == SCREEN_FIGHT) { show_notice("Not in the middle of a fight."); break; }
            wait_selected = 0;
            screen = SCREEN_WAIT;
            break;
        case PAUSE_CHARACTER: screen = SCREEN_CHARACTER;                 break;
        case PAUSE_INVENTORY: open_inventory();                          break;
        case PAUSE_JOBS:   screen = SCREEN_JOBS; journal_open();         break;
        case PAUSE_FLIGHT: flight_next_model();                          break;
        case PAUSE_CONTROLS: controls_menu_open();                       break;
        case PAUSE_COOP:
            if (session_players() > 1) {   // stop the world for both, or start it again
                pause_both_by = pause_both_by < 0 ? session_current() : -1;
                break;
            }
            if (station_map_is_cave()) { show_notice("Back at a port first."); break; }
            if (pause_from == SCREEN_FIGHT) { show_notice("Not in the middle of a fight."); break; }
            open_join();
            if (join_count == 0) { show_notice("No other saves to bring in."); break; }
            screen = SCREEN_JOIN;
            break;
        case PAUSE_EXIT:
            if (session_current() > 0) leave_requested = 1;   // home, to their own world
            else quit_requested = 1;
            break;
        default: break;
    }
}

static void update_join(const InputState* input) {
    if (input->menu_cancel) { screen = SCREEN_PAUSE; return; }
    if (join_count == 0) return;
    if (input->menu_up)   join_selected = (join_selected - 1 + join_count) % join_count;
    if (input->menu_down) join_selected = (join_selected + 1) % join_count;
    if (!input->menu_confirm) return;
    join_requested = join_slots[join_selected];
    screen = SCREEN_NONE;
}

static void draw_join(SDL_Renderer* r, TTF_Font* font) {
    SaveInfo info[SAVE_SLOTS];
    save_list(info);
    static char lines[SAVE_SLOTS][64];
    const char* rows[SAVE_SLOTS];
    Icon icons[SAVE_SLOTS];
    for (int i = 0; i < join_count; i++) {
        const SaveInfo* in = &info[join_slots[i]];
        snprintf(lines[i], sizeof(lines[i]), "%-16.16s day %-3d %d cr", in->name, in->day, in->credits);
        rows[i] = lines[i];
        icons[i] = ICON_HELMET;
    }
    const char* intro[1] = { "Player 2 brings a character from a save of theirs." };
    draw_list_screen_icons(r, font, "PLAYER 2", intro, 1, rows, icons, join_count, join_selected,
                           "They come aboard here, their ship in this hangar.");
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
    } else if (arrival_kind == ARRIVE_WAIT) {
        // Time passes; time heals (the regeneration catches it up).
        clock_advance(wait_minutes);
        people_motion_reset();   // everyone where their hours have put them
        char when[32];
        clock_format(when, sizeof(when));
        show_notice("%s.", when);
    } else if (arrival_kind == ARRIVE_KNOCKED_OUT) {
        // Somebody drags you to the hangar medbay. Your pockets get lighter
        // on the way, and the day moves on without you.
        int lost = credits_get() / 4;
        credits_spend(lost);
        // Split screen: the other plays on, so the clock can't jump for you.
        if (session_players() < 2) clock_advance(6 * 60);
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

/* ---- the ore refiner ---- */

static int refiner_building = -1, refiner_selected = 0;
enum { REFINE_ALL, REFINE_ONE, REFINE_COLLECT };
static int refiner_kind[ORE_COUNT + 2], refiner_ore[ORE_COUNT + 2], refiner_count = 0;
static char refiner_label[ORE_COUNT + 2][64];

static void build_refiner(void) {
    int st = station_map_current(), b = refiner_building;
    refiner_count = 0;
    int ready = refine_ready(st, b), raw = cargo_raw_units();
    if (ready > 0) {
        refiner_kind[refiner_count] = REFINE_COLLECT;
        snprintf(refiner_label[refiner_count++], sizeof(refiner_label[0]), "Collect refined ore   %d units", ready);
    }
    if (raw > 0) {
        refiner_kind[refiner_count] = REFINE_ALL;
        snprintf(refiner_label[refiner_count++], sizeof(refiner_label[0]), "Load all raw ore      %d units", raw);
    }
    for (int o = 0; o < ORE_COUNT && raw > 0; o++) {
        int n = cargo_raw((OreType)o);
        if (n <= 0) continue;
        refiner_kind[refiner_count] = REFINE_ONE;
        refiner_ore[refiner_count] = o;
        snprintf(refiner_label[refiner_count++], sizeof(refiner_label[0]), "Load %-16s %d units", ore_name((OreType)o), n);
    }
    if (refiner_selected >= refiner_count) refiner_selected = refiner_count ? refiner_count - 1 : 0;
}

static void open_refiner(int building) {
    refiner_building = building;
    refiner_selected = 0;
    build_refiner();
    screen = SCREEN_REFINER;
}

static void update_refiner(const InputState* input) {
    build_refiner();   // it works while you watch
    if (refiner_count == 0) return;
    if (input->menu_up)   refiner_selected = (refiner_selected - 1 + refiner_count) % refiner_count;
    if (input->menu_down) refiner_selected = (refiner_selected + 1) % refiner_count;
    if (!input->menu_confirm) return;
    int st = station_map_current(), b = refiner_building, n = 0;
    switch (refiner_kind[refiner_selected]) {
        case REFINE_COLLECT:
            n = refine_collect(st, b);
            show_notice("Collected %d units of refined ore.", n);
            break;
        case REFINE_ALL:
            for (int o = 0; o < ORE_COUNT; o++) n += refine_load(st, b, (OreType)o, -1);
            show_notice("Loaded %d units. About %d seconds.", n, refine_waiting(st, b));
            break;
        case REFINE_ONE:
            n = refine_load(st, b, (OreType)refiner_ore[refiner_selected], -1);
            show_notice("Loaded %d units of %s.", n, ore_name((OreType)refiner_ore[refiner_selected]));
            break;
    }
    save_write();
    build_refiner();
}

static void draw_refiner(SDL_Renderer* r, TTF_Font* font) {
    int st = station_map_current(), b = refiner_building;
    int left = refine_waiting(st, b), ready = refine_ready(st, b);
    static char status[96];
    if (left > 0)       snprintf(status, sizeof(status), "Working: %d units to go, about %d seconds.", left, left);
    else if (ready > 0) snprintf(status, sizeof(status), "Done. %d units of refined ore waiting.", ready);
    else                snprintf(status, sizeof(status), "Idle.");
    const char* intro[3] = { "Raw ore in, refined ore out: a unit a second.",
                             "It keeps working while you're away.", status };
    const char* rows[ORE_COUNT + 2];
    Icon icons[ORE_COUNT + 2];
    for (int i = 0; i < refiner_count; i++) {
        rows[i] = refiner_label[i];
        icons[i] = refiner_kind[i] == REFINE_COLLECT ? ICON_CHECK
                 : refiner_kind[i] == REFINE_ALL     ? ICON_RESOURCES : ICON_PICKAXE;
    }
    if (refiner_count == 0) {
        static const char* nothing = "No raw ore aboard to load.";
        rows[0] = nothing;
        icons[0] = ICON_NONE;
    }
    draw_list_screen_icons(r, font, "ORE REFINER", intro, 3, rows, icons, refiner_count ? refiner_count : 1,
                           refiner_count ? refiner_selected : -1, "Esc  back");
}

/* ---- the hostel: a bed for the night ---- */

#define HOSTEL_PRICE 25
static int hostel_selected = 0;

// A hostel bed nobody is sleeping in, at (x, y) on this station.
static const char* here_name(StationDest dest) {
    return geo_place_name(station_map_district_at(player.x, player.y), dest);
}

static int is_trash_bin(int x, int y) {
    static int trash_bin = -1;
    if (trash_bin < 0) trash_bin = decor_find("trash_bin");
    return trash_bin > 0 && station_map_prop(x, y) == trash_bin;
}

// A cat, awake (1) or curled up asleep (2); 0 for none.
static int cat_at(int x, int y) {
    static int awake = -1, asleep = -1;
    if (awake < 0) { awake = decor_find("space_cat"); asleep = decor_find("space_cat_sleep"); }
    int prop = station_map_prop(x, y);
    if (prop <= 0) return 0;
    return prop == awake ? 1 : prop == asleep ? 2 : 0;
}

/* How much of tile (fx, fy) the cat anchored at (ax, ay) covers as drawn,
   in sixteenths of a tile: a piece can sit off its tile by quarters
   (NUDGE_X/Y), so a cat nudged half a tile over is half on the next one. */
static int cat_cover(int ax, int ay, int fx, int fy) {
    const PropDef* d = decor_prop(station_map_prop(ax, ay));
    if (!d) return 0;
    int n = station_map_decor_nudge(ax, ay, DECOR_PROP);
    // In eighths of a tile, to keep halves of quarters whole: centred across, feet on the tile's foot.
    int w = d->w / 2, h = d->h / 2;                        // art pixels are sixteenths
    int cx = ax * 8 + 4 + NUDGE_X(n) * 2, bottom = ay * 8 + 8 + NUDGE_Y(n) * 2;
    int x0 = cx - w / 2, x1 = x0 + w, y0 = bottom - h, y1 = bottom;
    int ox = (x1 < fx * 8 + 8 ? x1 : fx * 8 + 8) - (x0 > fx * 8 ? x0 : fx * 8);
    int oy = (y1 < fy * 8 + 8 ? y1 : fy * 8 + 8) - (y0 > fy * 8 ? y0 : fy * 8);
    return ox > 0 && oy > 0 ? ox * oy / 4 : 0;
}

/* The cat you'd pet facing (fx, fy): whichever covers most of that tile as
   drawn, if any covers a quarter of it. A cat drawn on its tile's floor also
   looks to be sitting on whatever stands in front of it, so facing up at
   something solid with a cat just behind it reaches over to that cat. */
static int cat_ahead(int fx, int fy) {
    int best = 0, best_cover = 3;   // under a quarter of the tile: not this one
    for (int ay = fy - 1; ay <= fy + 1; ay++)
        for (int ax = fx - 1; ax <= fx + 1; ax++) {
            int cat = cat_at(ax, ay);
            if (!cat) continue;
            // Its own tile always counts, however far it is nudged off it.
            int cover = cat_cover(ax, ay, fx, fy) + (ax == fx && ay == fy ? 16 : 0);
            if (cover > best_cover) { best_cover = cover; best = cat; }
        }
    if (best) return best;
    if (fy == player.y - 1 && fx == player.x && !station_map_walkable(fx, fy)) return cat_at(fx, fy - 1);
    return 0;
}

static void pet_cat(int kind) {
    static const char* const AWAKE[] = {
        "The cat leans into your hand and purrs.",
        "The cat pushes its head up under your palm, purring.",
        "The cat blinks slowly at you and purrs.",
        "The cat purrs, and kneads the air a little.",
    };
    static const char* const ASLEEP[] = {
        "The cat purrs in its sleep.",
        "The cat stretches without waking, and purrs.",
        "One ear twitches. The cat purrs, still asleep.",
    };
    sound_purr();
    if (kind == 2) show_notice("%s", ASLEEP[rand() % (int)(sizeof(ASLEEP) / sizeof(ASLEEP[0]))]);
    else           show_notice("%s", AWAKE[rand() % (int)(sizeof(AWAKE) / sizeof(AWAKE[0]))]);
}

static int hostel_bed_at(int x, int y) {
    if (station_map_kind(x, y) != TILE_BED) return 0;
    int b = station_map_building_at(x, y);
    const Building* bd = station_map_building(b);
    return bd && bd->kind == BUILDING_HOSTEL;
}

// Minutes from now until seven in the morning, tomorrow if it's past that.
static int minutes_to_morning(void) {
    int now = clock_hour() * 60 + clock_minute(), wake = 7 * 60;
    int wait = wake - now;
    if (wait <= 60) wait += 24 * 60;   // just up already: the next morning
    return wait;
}

/* Going to bed: you get into the one ahead, the lights go out, a few z's
   drift up, the night passes in the dark, and you wake in it and get up. */
typedef enum { NAP_NONE, NAP_IN, NAP_ASKING, NAP_DARK, NAP_DREAM, NAP_LIGHT, NAP_OUT } NapPhase;

/* Split screen: time skips need both. Whoever wants to sleep or wait asks,
   the other gets the question in their own half (main.c), and the clock
   jumps only on a yes. Till then the clock runs as ever: a sleeper lies in
   bed, and can get up again with B. Everyone's, not one player's. */
enum { SKIP_NONE, SKIP_WAIT, SKIP_SLEEP };
static int  skip_by = -1, skip_kind = SKIP_NONE, skip_answer = 0;   // answer: 1 yes, -1 no
static char skip_what[64];

// Asks the other player; 1 if there is nobody to ask (go ahead now).
static int ask_skip(int kind, const char* what) {
    if (session_players() < 2) return 1;
    skip_by = session_current();
    skip_kind = kind;
    skip_answer = 0;
    snprintf(skip_what, sizeof(skip_what), "%s", what);
    return 0;
}
// The answer to this player's question: 1 yes, -1 no, 0 none yet (or none asked).
static int skip_answered(void) {
    if (skip_by != session_current()) return 0;
    int a = skip_answer;
    if (a) { skip_by = -1; skip_kind = SKIP_NONE; skip_answer = 0; }
    return a;
}
static void skip_withdraw(void) {
    if (skip_by == session_current()) { skip_by = -1; skip_kind = SKIP_NONE; skip_answer = 0; }
}

int station_skip_asked_by(void) { return skip_answer ? -1 : skip_by; }
const char* station_skip_question(void) { return skip_what; }
void station_skip_answer(int yes) { if (skip_by >= 0 && !skip_answer) skip_answer = yes ? 1 : -1; }
void station_skip_drop(void) { skip_by = -1; skip_kind = SKIP_NONE; skip_answer = 0; }

static const InputState* nap_input;   // this frame's, for getting up while asking
#define NAP_IN_MS     450
#define NAP_DARK_MS   1100
#define NAP_DREAM_MS  2600
#define NAP_LIGHT_MS  1200
#define NAP_OUT_MS    450

static NapPhase nap = NAP_NONE;
static Uint32   nap_started = 0;
static int      nap_bed_x, nap_bed_y;

static int nap_active(void) { return nap != NAP_NONE; }

static void nap_cancel(void) {
    nap = NAP_NONE;
    station_draw_player_in_bed(0);
}

static void nap_phase(NapPhase phase) {
    nap = phase;
    nap_started = SDL_GetTicks();
}

static void sleep_until_morning(void) {
    int fx, fy, ax, ay;
    piece_ahead(&fx, &fy);
    if (station_map_decor_at(fx, fy, DECOR_PROP, &ax, &ay) < 0) { ax = fx; ay = fy; }
    nap_bed_x = ax;
    nap_bed_y = ay;
    nap_back_x = player.x;
    nap_back_y = player.y;
    nap_face = player.facing;
    // A step onto it, slid by hand: the bed isn't somewhere to walk.
    player.from_x = player.x;
    player.from_y = player.y;
    player.x = ax;
    player.y = ay;
    player.progress = 0.0f;
    player.moving = 1;
    nap_phase(NAP_IN);
}

// Runs the night. Returns 1 while it is still going, so nothing else moves.
static int update_nap(void) {
    if (nap == NAP_NONE) return 0;
    Uint32 elapsed = SDL_GetTicks() - nap_started;
    switch (nap) {
        case NAP_IN:
            player.progress = elapsed / (float)NAP_IN_MS;
            if (elapsed >= NAP_IN_MS) {
                walker_place(&player, nap_bed_x, nap_bed_y, nap_face);
                station_draw_player_in_bed(1);
                char what[64];
                snprintf(what, sizeof(what), "Player %d wants to sleep till morning.", session_current() + 1);
                nap_phase(ask_skip(SKIP_SLEEP, what) ? NAP_DARK : NAP_ASKING);
            }
            break;
        case NAP_ASKING: {   // lying there, the clock running, till the other says
            int answer = skip_answered();
            if (answer > 0) { nap_phase(NAP_DARK); break; }
            if (answer < 0 || (nap_input && nap_input->menu_cancel)) {
                skip_withdraw();
                if (answer < 0) show_notice("Player %d isn't ready to sleep.", 2 - session_current());
                nap_phase(NAP_LIGHT);
                nap_started = SDL_GetTicks() - NAP_LIGHT_MS;   // up at once: it never got dark
            }
            break;
        }
        case NAP_DARK:
            if (elapsed >= NAP_DARK_MS) {
                // The night itself, while it's dark.
                clock_advance(minutes_to_morning());
                world.player.health = stat_health_max();
                people_motion_reset();
                nap_phase(NAP_DREAM);
            }
            break;
        case NAP_DREAM:
            if (elapsed >= NAP_DREAM_MS) nap_phase(NAP_LIGHT);
            break;
        case NAP_LIGHT:
            if (elapsed >= NAP_LIGHT_MS) {
                // Up, and out the way you got in, facing the room.
                station_draw_player_in_bed(0);
                int dx = nap_back_x - nap_bed_x, dy = nap_back_y - nap_bed_y;
                player.from_x = nap_bed_x;
                player.from_y = nap_bed_y;
                player.x = nap_back_x;
                player.y = nap_back_y;
                player.facing = dx < 0 ? FACE_LEFT : dx > 0 ? FACE_RIGHT : dy < 0 ? FACE_UP : FACE_DOWN;
                player.progress = 0.0f;
                player.moving = 1;
                nap_phase(NAP_OUT);
            }
            break;
        case NAP_OUT:
            player.progress = elapsed / (float)NAP_OUT_MS;
            if (elapsed >= NAP_OUT_MS) {
                walker_place(&player, nap_back_x, nap_back_y, player.facing);
                nap = NAP_NONE;
                show_notice("You sleep until morning and wake rested.");
                save_write();
            }
            break;
        default:
            nap = NAP_NONE;
            break;
    }
    if (player.progress > 1.0f) player.progress = 1.0f;
    return 1;
}

// How dark the night is on screen, 0..255.
static int nap_alpha(void) {
    float t = (SDL_GetTicks() - nap_started) / 1.0f;
    switch (nap) {
        case NAP_DARK:  t /= NAP_DARK_MS;  return (int)(255.0f * (t > 1.0f ? 1.0f : t));
        case NAP_DREAM: return 255;
        case NAP_LIGHT: t /= NAP_LIGHT_MS; return (int)(255.0f * (t > 1.0f ? 0.0f : 1.0f - t));
        default:        return 0;
    }
}

// The z's: drifting up from the bed, growing and fading as they go.
static void draw_nap(SDL_Renderer* r, TTF_Font* font) {
    int alpha = nap_alpha();
    if (alpha <= 0) return;
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, (Uint8)alpha);
    SDL_RenderFillRect(r, &all);
    retro_veil(r);

    static SDL_Texture* z = NULL;
    static int zw = 0, zh = 0;
    if (!z) {
        SDL_Surface* s = TTF_RenderText_Blended(font, "Z", (SDL_Color){ 200, 215, 255, 255 });
        if (!s) return;
        z = SDL_CreateTextureFromSurface(r, s);
        zw = s->w;
        zh = s->h;
        SDL_FreeSurface(s);
        if (!z) return;
        SDL_SetTextureBlendMode(z, SDL_BLENDMODE_BLEND);
    }
    // From the pillow, wherever the bed is on screen.
    int cx, cy;
    station_draw_camera(&cx, &cy);
    float bx = (float)(nap_bed_x * TILE_SCREEN - cx + TILE_SCREEN / 2);
    float by = (float)(nap_bed_y * TILE_SCREEN - cy - TILE_SCREEN / 2);
    // The z's come only once it's dark, and go as it gets light.
    float show = nap == NAP_DREAM ? 1.0f : nap == NAP_DARK ? (alpha - 160) / 95.0f : alpha / 255.0f;
    if (show <= 0.0f) return;
    Uint32 now = SDL_GetTicks();
    for (int i = 0; i < 3; i++) {
        float life = (float)((now + (Uint32)i * 600u) % 1800u) / 1800.0f;   // 0..1 up the screen
        float size = 0.8f + 1.4f * life;
        float fade = life < 0.15f ? life / 0.15f : life > 0.7f ? (1.0f - life) / 0.3f : 1.0f;
        int w = (int)(zw * size), h = (int)(zh * size);
        float x = bx + 70.0f * life + 14.0f * SDL_sinf(life * 9.0f + (float)i);
        float y = by - 240.0f * life;
        SDL_SetTextureAlphaMod(z, (Uint8)(255.0f * fade * show));
        SDL_Rect dst = { (int)x - w / 2, (int)y - h / 2, w, h };
        SDL_RenderCopy(r, z, NULL, &dst);
    }
}

static void update_hostel(const InputState* input) {
    if (input->menu_up || input->menu_down) hostel_selected ^= 1;
    if (input->menu_jump > 0) hostel_selected = input->menu_jump - 1;
    if (!input->menu_confirm) return;
    screen = SCREEN_NONE;
    if (hostel_selected != 0) return;
    if (!credits_spend(HOSTEL_PRICE)) { show_notice("Not enough credits for a bed."); return; }
    sleep_until_morning();
}

/* ---- homes (home.h): their beds, chests and catalogs, and buying one ---- */

typedef enum { HOME_USE_NONE, HOME_USE_CATALOG, HOME_USE_BED, HOME_USE_CHEST, HOME_USE_BUY } HomeUse;

// What there is to do with the home ahead, or the one you stand in; its index in *home.
static HomeUse home_use_ahead(int fx, int fy, int* home) {
    int st = station_map_current();
    int h = home_at(st, fx, fy);
    const Home* hm = home_get(h);
    if (hm && hm->owned && people_at(st, fx, fy) < 0) {
        int ax, ay;
        *home = h;
        if (home_piece_is_catalog(station_map_decor_at(fx, fy, DECOR_TOP, &ax, &ay))) return HOME_USE_CATALOG;
        int prop = station_map_decor_at(fx, fy, DECOR_PROP, &ax, &ay);
        if (home_piece_is_bed(prop))     return HOME_USE_BED;
        if (home_piece_is_storage(prop)) return HOME_USE_CHEST;
    }
    // In empty quarters, with nothing in particular ahead: buy them.
    h = home_at(st, player.x, player.y);
    hm = home_get(h);
    if (hm && !hm->owned && station_map_passable(fx, fy)) { *home = h; return HOME_USE_BUY; }
    return HOME_USE_NONE;
}

static int use_home(int fx, int fy) {
    int h = -1;
    switch (home_use_ahead(fx, fy, &h)) {
        case HOME_USE_CATALOG: people_set_editing(1); home_deco_open(h, player.x, player.y); return 1;
        case HOME_USE_BED:     home_view_open(HOME_VIEW_BED, h);   screen = SCREEN_HOME; return 1;
        case HOME_USE_CHEST:   home_view_open(HOME_VIEW_CHEST, h); screen = SCREEN_HOME; return 1;
        case HOME_USE_BUY:     home_view_open(HOME_VIEW_BUY, h);   screen = SCREEN_HOME; return 1;
        default:               return 0;
    }
}

static int describe_home(int fx, int fy, char* out, size_t size) {
    int h = -1;
    switch (home_use_ahead(fx, fy, &h)) {
        case HOME_USE_CATALOG: snprintf(out, size, "Read the catalog: arrange and furnish"); return 1;
        case HOME_USE_BED:     snprintf(out, size, "Sleep in your bed"); return 1;
        case HOME_USE_CHEST:   snprintf(out, size, "Open the chest"); return 1;
        case HOME_USE_BUY:     snprintf(out, size, "Buy these quarters   %d cr", home_price(h)); return 1;
        default:               return 0;
    }
}

static void draw_hostel(SDL_Renderer* r, TTF_Font* font) {
    static char rent[80];
    snprintf(rent, sizeof(rent), "Rent the bed and sleep until morning   %d cr", HOSTEL_PRICE);
    const char* rows[2] = { rent, "Not now" };
    Icon icons[2] = { ICON_HEART, ICON_EXIT };
    const char* intro[1] = { "A narrow bed, clean sheets, a locker. You'll wake rested." };
    draw_list_screen_icons(r, font, "HOSTEL", intro, 1, rows, icons, 2, hostel_selected, "Esc  back");
}

/* ---- trouble on the way: a job's ambush ---- */

// A thug turns up a few tiles off, in plain sight, and says their piece.
static void spring_ambush(void) {
    if (player.moving || combat_active()) return;
    int station = station_map_current(), district = station_map_district_at(player.x, player.y);
    if (district < 0) return;
    char line[160];
    int j = job_ambush_due(station, district, line, sizeof(line));
    if (j < 0) return;
    for (int d = 3; d <= 5; d++)
        for (int dy = -d; dy <= d; dy++)
            for (int dx = -d; dx <= d; dx++) {
                if (abs(dx) + abs(dy) != d) continue;
                int x = player.x + dx, y = player.y + dy;
                if (!station_map_walkable(x, y) || people_at(station, x, y) >= 0 || foe_at(station, x, y) >= 0) continue;
                if (!combat_line_of_sight(x, y, player.x, player.y)) continue;
                if (!foe_add_ambusher(FOE_THUG, station, x, y)) return;
                job_ambush_sprung(j);
                show_notice("%s", line);
                return;
            }
}

/* ---- waiting ---- */

#define WAIT_OPTIONS 4
static int wait_option_minutes(int option) {
    int now = clock_hour() * 60 + clock_minute();
    switch (option) {
        case 0:  return 60;
        case 1:  return 3 * 60;
        case 2:  return (6 * 60 - now + MINUTES_PER_DAY) % MINUTES_PER_DAY;    // till morning
        default: return (18 * 60 - now + MINUTES_PER_DAY) % MINUTES_PER_DAY;   // till evening
    }
}

static void update_wait(const InputState* input) {
    if (input->menu_up)   wait_selected = (wait_selected - 1 + WAIT_OPTIONS) % WAIT_OPTIONS;
    if (input->menu_down) wait_selected = (wait_selected + 1) % WAIT_OPTIONS;
    if (!input->menu_confirm) return;
    int minutes = wait_option_minutes(wait_selected);
    if (minutes <= 0) minutes = MINUTES_PER_DAY;   // already that hour: a whole day round
    wait_minutes = minutes;
    screen = SCREEN_NONE;
    char what[64];
    snprintf(what, sizeof(what), "Player %d wants to wait %dh %02dm.", session_current() + 1,
             minutes / 60, minutes % 60);
    if (!ask_skip(SKIP_WAIT, what)) {
        show_notice("Asking player %d...", 2 - session_current());
        return;
    }
    arrival_kind = ARRIVE_WAIT;
    start_fade("Time passes...");
}

static void draw_wait(SDL_Renderer* r, TTF_Font* font) {
    static char lines[WAIT_OPTIONS][48];
    const char* rows[WAIT_OPTIONS];
    Icon icons[WAIT_OPTIONS];
    static const char* const WHAT[WAIT_OPTIONS] = { "An hour", "Three hours", "Until morning (06:00)", "Until evening (18:00)" };
    for (int i = 0; i < WAIT_OPTIONS; i++) {
        int m = wait_option_minutes(i);
        if (m <= 0) m = MINUTES_PER_DAY;
        snprintf(lines[i], sizeof(lines[i]), "%-22s %2dh %02dm", WHAT[i], m / 60, m % 60);
        rows[i] = lines[i];
        icons[i] = ICON_RELOAD;
    }
    char now[32], intro[64];
    clock_format(now, sizeof(now));
    snprintf(intro, sizeof(intro), "It's %s. You heal as time passes.", now);
    const char* intro_lines[1] = { intro };
    draw_list_screen_icons(r, font, "WAIT", intro_lines, 1, rows, icons, WAIT_OPTIONS, wait_selected,
                           "Shops open as their keepers come in, from 05:00.");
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

// A counter meant to be staffed with nobody behind it: closed.
static int counter_closed(int fx, int fy, int across) {
    if (across >= 0) return 0;
    const Building* bd = station_map_building(station_map_building_at(fx, fy));
    return bd && bd->keeper_x >= 0;
}

static void use_dest(StationDest dest, int district, int building) {
    if (dest == DEST_TRAM) open_travel(dest, district);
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
    const char* rows[2] = { here_name(across_dest), talk };
    draw_list_screen(r, font, p ? p->name : "", NULL, 0, rows, 2, across_cursor, "");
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

// Steps run while sprinting, toward a little athletics (update_station_mode).
static int sprint_steps = 0;
// Talking, the view lifted to keep you and them clear of the box (draw_station_mode).
static int lift = 0, talk_frames = 0;

// Uses whatever is in front of the player, if anything.
/* Split screen: the other player, standing on (x, y) on this map: who, or -1. */
static int other_player_at(int x, int y) {
    int me = session_current(), map = station_map_current();
    for (int who = 0; who < session_players(); who++) {
        if (who == me || !*(int*)session_var_for(who, &on_deck) || station_map_current_for(who) != map) continue;
        const Walker* w = session_var_for(who, &player);
        if (w->x == x && w->y == y) return who;
    }
    return -1;
}

/* Split screen: riding with the other player -- aboard their ship when it
   launches, and off it with them (main.c). -1: your own ship. */
static int ride_with = -1;
int  station_mode_ride_with(void) { return ride_with; }

// Aboard the other player's ship as it launches: off the deck, nothing open.
void station_mode_board_other(void) {
    close_screens();
    nap_cancel();
    ride_with = -1;
    on_deck = 0;
    launch_requested = 0;
}
void station_mode_set_ride_with(int who) { ride_with = who; }

static void interact_ahead(void) {
    int fx, fy;
    piece_ahead(&fx, &fy);

    int other = other_player_at(fx, fy);
    if (other >= 0) {
        ride_with = ride_with == other ? -1 : other;
        if (ride_with >= 0) show_notice("You'll ride with player %d when they launch.", other + 1);
        else                show_notice("You'll fly your own ship.");
        return;
    }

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

    int refiner = station_map_refiner_at(fx, fy);
    if (refiner >= 0) {
        open_refiner(refiner);
        return;
    }

    // Your home's bed, chest and catalog.
    int home = -1;
    if (home_use_ahead(fx, fy, &home) != HOME_USE_BUY && use_home(fx, fy)) return;

    // A stocked container: salvage, if nobody's been through it lately.
    int pile = scrap_facing(fx, fy);
    if (pile >= 0) {
        char found[200];
        if (scrap_search(pile, clock_day(), found, sizeof(found)) > 0) save_write();
        show_notice("%s", found);
        return;
    }

    // A cat: pet it.
    if (cat_ahead(fx, fy)) {
        pet_cat(cat_ahead(fx, fy));
        return;
    }

    // A trash can: there might be something in it.
    if (is_trash_bin(fx, fy)) {
        char found[200];
        story_search_bin(station_map_current(), station_map_district_at(fx, fy), found, sizeof(found));
        show_notice("%s", found);
        if (story_take_changed()) save_write();
        return;
    }

    // Standing in empty quarters: buy them.
    if (use_home(fx, fy)) return;

    // A night drop: the marked spot, under your feet or just ahead.
    int drop = job_drop_at(station_map_current(), fx, fy);
    if (drop < 0) drop = job_drop_at(station_map_current(), player.x, player.y);
    if (drop >= 0) {
        if (!clock_is_night()) { show_notice("Too many people about. Come back after dark."); return; }
        int paid = job_do_step(drop);
        show_notice("You leave it there and walk on. +%d cr", paid);
        save_write();
        return;
    }

    int person = people_at(station_map_current(), fx, fy);
    if (person < 0 && hostel_bed_at(fx, fy)) {
        hostel_selected = 0;
        screen = SCREEN_HOSTEL;
        return;
    }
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
    if (counter_closed(fx, fy, across)) {
        show_notice("Closed. Nobody's behind the counter.");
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
    if (input->sprint && (player.x != was_x || player.y != was_y) && ++sprint_steps >= 25) {
        sprint_steps = 0;
        skill_use(SKILL_ATHLETICS);
    }

    // Something hostile noticing you starts a fight right where you are.
    if (!player.moving && combat_try_start(player.x, player.y, player.facing)) {
        screen = SCREEN_FIGHT;
        fight_view = FIGHT_VIEW_WATCH;
        wait_queued = 0;
        fight_selected = FIGHT_ACTION;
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
    // Beaten by a job's ambusher: what you carried goes with them.
    if (result == COMBAT_LOST)
        for (int i = 0; i < foe_count(); i++)
            if (foe_get(i)->group == FOE_GROUP_AMBUSH && combat_fighter_of_foe(i) >= 0) { job_robbed(); break; }
    combat_end();
    screen = SCREEN_NONE;
    player.moving = 0;
    player.progress = 1.0f;
    remember_position();

    // A story's opponent: up again, and (if you won) talking.
    StoryReply after;
    int talker = story_fight_over(result == COMBAT_WON, &after);
    if (talker >= 0) {
        loot_clear();   // they get up again, with their things
        if (won > 0) credits_add(won);
        talk_begin_with(talker, &after);
        if (talk_person() >= 0) {
            typed_text[0] = '\0';
            late_mood = MOOD_NONE;
            screen = SCREEN_TALK;
            talk_selected = 0;
            play_moods(talker);
        }
        save_write();
        return;
    }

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
            if (won > 0) {
                credits_add(won);
                // What they had on them, in a little shower over your head.
                for (int i = 0; i < 4; i++)
                    vfx_spawn(VFX_DECK, VFX_COIN_PICKUP, player.x + 0.5f + (i - 1.5f) * 0.25f,
                              player.y - 0.2f - (i % 2) * 0.2f, 0.0f, 1.0f, (Uint32)i * 90u);
            }
            // Whatever they dropped, to go through.
            if (loot_count() > 0) { loot_open(); screen = SCREEN_LOOT; }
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

static int action_enabled(int action) {
    int targets[COMBATANT_MAX];
    if (action == ACTION_ATTACK)  return combat_targets(targets, COMBATANT_MAX) > 0;
    if (action == ACTION_PSI)     return ability_known_count() > 0 && !combat_player_attacked();
    if (action == ACTION_SPECIAL) return technique_known_count() > 0;
    return 0;
}

static int fight_option_enabled(int option) {
    if (option == FIGHT_ACTION) return 1;   // what's inside says why not
    if (option == FIGHT_MOVE)   return !combat_player_moved();
    if (option == FIGHT_ITEMS)  return food_carried_total() > 0;
    if (option == FIGHT_RUN)    return combat_player_can_run();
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

    // B waits: now if it's your turn, else as soon as it is.
    if (input->end_turn && !combat_player_ready()) wait_queued = 1;
    if (!combat_player_ready()) { fight_view = FIGHT_VIEW_WATCH; return; }
    if (wait_queued) {
        wait_queued = 0;
        combat_player_wait();
        fight_view = FIGHT_VIEW_WATCH;
        return;
    }
    if (fight_view == FIGHT_VIEW_WATCH) {
        fight_view = FIGHT_VIEW_MENU;
        // Land on whatever is still worth doing.
        if (!fight_option_enabled(fight_selected) || fight_selected == FIGHT_ITEMS || fight_selected == FIGHT_RUN)
            fight_selected = action_enabled(ACTION_ATTACK) ? FIGHT_ACTION : FIGHT_MOVE;
    }
    const Fighter* you = combat_fighter(0);

    // B waits: the key from anywhere in the turn; a pad's B (which is also
    // "back") only from the top of the menu.
    if (input->end_turn || (fight_view == FIGHT_VIEW_MENU && input->menu_cancel)) {
        combat_player_wait();
        fight_view = FIGHT_VIEW_WATCH;
        return;
    }

    switch (fight_view) {
        case FIGHT_VIEW_MENU:
            if (input->step_x || input->step_y) {
                // Across, or up and down, wrapping round within the grid.
                int col = fight_selected % FIGHT_COLUMNS, row = fight_selected / FIGHT_COLUMNS;
                int rows = (FIGHT_OPTION_COUNT + FIGHT_COLUMNS - 1) / FIGHT_COLUMNS;
                col = (col + input->step_x + FIGHT_COLUMNS) % FIGHT_COLUMNS;
                row = (row + input->step_y + rows) % rows;
                int pick = row * FIGHT_COLUMNS + col;
                if (pick < FIGHT_OPTION_COUNT) fight_selected = pick;
            }
            if (!input->menu_confirm && !input->interact) return;
            switch (fight_selected) {
                case FIGHT_MOVE:
                    if (!fight_option_enabled(FIGHT_MOVE)) break;
                    fight_view = FIGHT_VIEW_MOVE;
                    fight_cursor_x = you->x;
                    fight_cursor_y = you->y;
                    break;
                case FIGHT_ACTION:
                    fight_view = FIGHT_VIEW_ACTION;
                    if (!action_enabled(fight_action))
                        fight_action = action_enabled(ACTION_ATTACK)  ? ACTION_ATTACK
                                     : action_enabled(ACTION_SPECIAL) ? ACTION_SPECIAL
                                     : action_enabled(ACTION_PSI)     ? ACTION_PSI : ACTION_ATTACK;
                    break;
                case FIGHT_ITEMS:
                    if (food_carried_total() == 0) {
                        show_notice("Nothing on you to eat or drink. Bars sell it.");
                        break;
                    }
                    fight_view = FIGHT_VIEW_ITEMS;
                    break;
                case FIGHT_RUN:
                    if (!combat_player_can_run()) {
                        if (combat_player_run_blocker() == 2)
                            show_notice("Someone has a clear shot at you. Get out of their sight first.");
                        else
                            show_notice("Too close to run. Get %d tiles from them first.", RUN_DISTANCE);
                        break;
                    }
                    combat_player_run();
                    fight_view = FIGHT_VIEW_WATCH;
                    break;
            }
            return;

        case FIGHT_VIEW_ACTION: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_MENU; return; }
            int d = input->step_x ? input->step_x : input->step_y;
            if (d) fight_action = (fight_action + d + ACTION_COUNT) % ACTION_COUNT;
            if (!input->menu_confirm && !input->interact) return;
            switch (fight_action) {
                case ACTION_ATTACK:
                    if (!action_enabled(ACTION_ATTACK)) { show_notice("Nothing in reach. Move closer first."); break; }
                    fight_view = FIGHT_VIEW_ATTACK;
                    fight_target = 0;
                    break;
                case ACTION_SPECIAL:
                    if (technique_known_count() == 0) {
                        show_notice("You know no special attacks. Mercenaries teach them, for a price.");
                        break;
                    }
                    fight_view = FIGHT_VIEW_SPECIAL;
                    break;
                case ACTION_PSI:
                    if (ability_known_count() == 0) {
                        show_notice("You know no psionics. The Order teaches them in its halls.");
                        break;
                    }
                    fight_view = FIGHT_VIEW_PSI;
                    break;
            }
            return;
        }

        case FIGHT_VIEW_ITEMS: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_MENU; return; }
            Food have[FOOD_COUNT];
            int n = carried_food(have);
            if (n == 0) { fight_view = FIGHT_VIEW_MENU; return; }
            if (fight_food >= n) fight_food = 0;
            fight_food = grid_step(fight_food, n, input);
            if (!input->menu_confirm && !input->interact) return;
            Food f = have[fight_food];
            if (!combat_food_helps(f)) { show_notice("You don't need that right now."); return; }
            combat_player_eat(f);
            fight_view = FIGHT_VIEW_WATCH;
            return;
        }

        case FIGHT_VIEW_SPECIAL: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_ACTION; return; }
            Technique known[TECH_COUNT];
            int n = known_techniques(known);
            if (n == 0) { fight_view = FIGHT_VIEW_ACTION; return; }
            fight_tech = grid_step(fight_tech, n, input);
            if (!input->menu_confirm && !input->interact) return;
            Technique t = chosen_technique();
            TechCheck check = combat_can_use(t);
            if (check != TECH_OK) { show_notice("%s", tech_refusal(check)); return; }
            fight_view = FIGHT_VIEW_TECH;
            fight_target = 0;
            return;
        }

        case FIGHT_VIEW_TECH: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_SPECIAL; return; }
            Technique t = chosen_technique();
            int targets[COMBATANT_MAX];
            int n = combat_tech_targets(t, targets, COMBATANT_MAX);
            if (n == 0) { fight_view = FIGHT_VIEW_SPECIAL; return; }
            int d = input->step_x ? input->step_x : input->step_y;
            if (d) fight_target = (fight_target + d + n) % n;
            if (fight_target >= n) fight_target = 0;
            int hit = clicked_target(input, targets, n);
            if (hit >= 0) fight_target = hit;
            if (!input->menu_confirm && !input->interact && hit < 0) return;
            combat_player_technique(t, targets[fight_target]);
            fight_view = FIGHT_VIEW_WATCH;
            return;
        }

        case FIGHT_VIEW_MOVE: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_MENU; return; }
            int nx = fight_cursor_x + input->step_x, ny = fight_cursor_y + input->step_y;
            // The cursor stays near you: a little past how far you can go.
            if (abs(nx - you->x) + abs(ny - you->y) <= you->move + 3) {
                fight_cursor_x = nx;
                fight_cursor_y = ny;
            }
            int tx, ty, tapped = clicked_tile(input, &tx, &ty);
            if (tapped) { fight_cursor_x = tx; fight_cursor_y = ty; }
            if (!input->menu_confirm && !input->interact && !tapped) return;
            if (!combat_can_reach(fight_cursor_x, fight_cursor_y)) { show_notice("Can't get there this turn."); return; }
            combat_player_move(fight_cursor_x, fight_cursor_y);
            fight_view = FIGHT_VIEW_WATCH;
            return;
        }

        case FIGHT_VIEW_PSI: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_ACTION; return; }
            Ability known[ABILITY_COUNT];
            int n = known_abilities(known);
            if (n == 0) { fight_view = FIGHT_VIEW_MENU; return; }
            fight_ability = grid_step(fight_ability, n, input);
            if (!input->menu_confirm && !input->interact) return;
            Ability a = chosen_ability();
            CastCheck check = combat_can_cast(a);
            if (check != CAST_OK) { show_notice("%s", cast_refusal(check)); return; }
            if (ability_def(a)->aim == AIM_SELF) {
                combat_player_cast(a, 0);
                fight_view = FIGHT_VIEW_WATCH;
                return;
            }
            fight_view = FIGHT_VIEW_CAST;
            fight_target = 0;
            return;
        }

        case FIGHT_VIEW_CAST: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_PSI; return; }
            Ability a = chosen_ability();
            int targets[COMBATANT_MAX];
            int n = combat_cast_targets(a, targets, COMBATANT_MAX);
            if (n == 0) { fight_view = FIGHT_VIEW_PSI; return; }
            int d = input->step_x ? input->step_x : input->step_y;
            if (d) fight_target = (fight_target + d + n) % n;
            if (fight_target >= n) fight_target = 0;
            int hit = clicked_target(input, targets, n);
            if (hit >= 0) fight_target = hit;
            if (!input->menu_confirm && !input->interact && hit < 0) return;
            combat_player_cast(a, targets[fight_target]);
            fight_view = FIGHT_VIEW_WATCH;
            return;
        }

        case FIGHT_VIEW_ATTACK: {
            if (input->menu_cancel) { fight_view = FIGHT_VIEW_ACTION; return; }
            int targets[COMBATANT_MAX];
            int n = combat_targets(targets, COMBATANT_MAX);
            if (n == 0) { fight_view = FIGHT_VIEW_ACTION; return; }
            int d = input->step_x ? input->step_x : input->step_y;
            if (d) fight_target = (fight_target + d + n) % n;
            if (fight_target >= n) fight_target = 0;
            int hit = clicked_target(input, targets, n);
            if (hit >= 0) fight_target = hit;
            if (!input->menu_confirm && !input->interact && hit < 0) return;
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
    Ability ability = chosen_ability();
    if (fight_view == FIGHT_VIEW_CAST) {
        n = combat_cast_targets(ability, targets, COMBATANT_MAX);
        target = n > 0 ? targets[fight_target % n] : -1;
    }
    Technique tech = chosen_technique();
    if (fight_view == FIGHT_VIEW_TECH) {
        n = combat_tech_targets(tech, targets, COMBATANT_MAX);
        target = n > 0 ? targets[fight_target % n] : -1;
    }
    fight_draw_set_ability(ability);
    fight_draw_set_technique(tech);
    fight_draw_overlay(r, font, fight_view, fight_cursor_x, fight_cursor_y, target);

    char status[192];
    const char* labels[FIGHT_OPTION_COUNT] = { "Action", "Move", "Items", "Run" };
    const Icon icons[FIGHT_OPTION_COUNT] = { ICON_LIGHTNING, ICON_MOVE, ICON_BAG, ICON_BOOT };
    char psi[48] = "";
    int at = 0;
    if (technique_known_count() > 0)
        at += snprintf(psi + at, sizeof(psi) - (size_t)at, "   Fatigue %d/%d", combat_player_fatigue(), combat_player_fatigue_max());
    if (ability_known_count() > 0)
        snprintf(psi + at, sizeof(psi) - (size_t)at, "   Psi %d/%d", combat_player_psi(), combat_player_psi_max());
    int enabled[FIGHT_OPTION_COUNT];
    for (int i = 0; i < FIGHT_OPTION_COUNT; i++) enabled[i] = fight_option_enabled(i);

    switch (fight_view) {
        case FIGHT_VIEW_MENU:
            snprintf(status, sizeof(status), "Your turn.   B wait%s", psi);
            fight_draw_grid(r, font, labels, icons, enabled, FIGHT_OPTION_COUNT, FIGHT_COLUMNS, fight_selected, status);
            break;
        case FIGHT_VIEW_ACTION: {
            const char* acts[ACTION_COUNT] = { "Attack", "Special", "Psionics" };
            const Icon pics[ACTION_COUNT] = { icon_for_weapon(gear_weapon()), ICON_STAR, ICON_MAGIC };
            int ok[ACTION_COUNT];
            for (int i = 0; i < ACTION_COUNT; i++) ok[i] = action_enabled(i);
            snprintf(status, sizeof(status), "%s   %s back%s", weapon_def(gear_weapon())->name, back_key(), psi);
            fight_draw_grid(r, font, acts, pics, ok, ACTION_COUNT, ACTION_COUNT, fight_action, status);
            break;
        }
        case FIGHT_VIEW_PSI: {
            Ability known[ABILITY_COUNT];
            int count = known_abilities(known);
            static char names[ABILITY_COUNT][32];
            const char* rows[ABILITY_COUNT];
            Icon pics[ABILITY_COUNT];
            int ok[ABILITY_COUNT];
            for (int i = 0; i < count; i++) {
                snprintf(names[i], sizeof(names[i]), "%s %d", ability_def(known[i])->name, ability_cost(known[i]));
                rows[i] = names[i];
                pics[i] = icon_for_ability(known[i]);
                ok[i] = combat_can_cast(known[i]) == CAST_OK;
            }
            CastCheck check = combat_can_cast(ability);
            snprintf(status, sizeof(status), "%s%s",
                     check == CAST_OK ? ability_def(ability)->blurb : cast_refusal(check), psi);
            fight_draw_grid(r, font, rows, pics, ok, count, FIGHT_LIST_COLUMNS, fight_ability, status);
            break;
        }
        case FIGHT_VIEW_SPECIAL: {
            Technique known[TECH_COUNT];
            int count = known_techniques(known);
            static char names[TECH_COUNT][32];
            const char* rows[TECH_COUNT];
            Icon pics[TECH_COUNT];
            int ok[TECH_COUNT];
            for (int i = 0; i < count; i++) {
                snprintf(names[i], sizeof(names[i]), "%s %d%s", technique_def(known[i])->name,
                         technique_def(known[i])->cost, technique_synergy(known[i]) ? " *" : "");
                rows[i] = names[i];
                pics[i] = icon_for_technique(known[i]);
                ok[i] = combat_can_use(known[i]) == TECH_OK;
            }
            TechCheck check = combat_can_use(tech);
            const TechniqueDef* td = technique_def(tech);
            char why[96];
            if (check != TECH_OK) snprintf(why, sizeof(why), "%s", tech_refusal(check));
            else if (technique_synergy(tech) && !td->needs_synergy) snprintf(why, sizeof(why), "* %s", td->with);
            else snprintf(why, sizeof(why), "%s", td->blurb);
            snprintf(status, sizeof(status), "%s%s", why, psi);
            fight_draw_grid(r, font, rows, pics, ok, count, FIGHT_LIST_COLUMNS, fight_tech, status);
            break;
        }
        case FIGHT_VIEW_ITEMS: {
            Food have[FOOD_COUNT];
            int count = carried_food(have);
            static char names[FOOD_COUNT][40];
            const char* rows[FOOD_COUNT];
            Icon pics[FOOD_COUNT];
            int ok[FOOD_COUNT];
            for (int i = 0; i < count; i++) {
                snprintf(names[i], sizeof(names[i]), "%s x%d", food_def(have[i])->name, food_carried(have[i]));
                rows[i] = names[i];
                pics[i] = icon_for_food(have[i]);
                ok[i] = combat_food_helps(have[i]);
            }
            char what[64] = "";
            if (count > 0) food_effect_text(have[fight_food < count ? fight_food : 0], what, sizeof(what));
            snprintf(status, sizeof(status), "%s   %s back   HP %d/%d%s", what, back_key(),
                     combat_fighter(0)->health, combat_fighter(0)->health_max, psi);
            fight_draw_grid(r, font, rows, pics, ok, count, FIGHT_LIST_COLUMNS, fight_food < count ? fight_food : 0, status);
            break;
        }
        case FIGHT_VIEW_TECH:
            snprintf(status, sizeof(status), "%s: %s   %s use   %s back", technique_def(tech)->name,
                     technique_def(tech)->aim == TECH_AIM_AROUND ? "everyone marked" : "pick a target",
                     use_key(), back_key());
            fight_draw_menu(r, font, labels, NULL, enabled, 0, -1, status);
            break;
        case FIGHT_VIEW_CAST:
            snprintf(status, sizeof(status), "%s: pick a target   %s cast   %s back",
                     ability_def(ability)->name, use_key(), back_key());
            fight_draw_menu(r, font, labels, NULL, enabled, 0, -1, status);
            break;
        case FIGHT_VIEW_MOVE:
            snprintf(status, sizeof(status), "Where to?   %s go   %s back", use_key(), back_key());
            fight_draw_menu(r, font, labels, NULL, enabled, 0, -1, status);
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
            fight_draw_menu(r, font, labels, NULL, enabled, 0, -1, status);
            break;
        default:
            fight_draw_menu(r, font, labels, NULL, enabled, 0, -1, combat_result() == COMBAT_ONGOING ? "" : "");
            break;
    }
}

/* ---- your character ---- */

static void draw_character(SDL_Renderer* r, TTF_Font* font) {
    static char lines[UI_LIST_MAX][80];
    const char* rows[UI_LIST_MAX];
    Icon icons[UI_LIST_MAX] = { ICON_NONE };
    int n = 0;
    icons[n] = ICON_STAR;
    snprintf(lines[n++], 80, "Level %d    %d/%d skill levels to the next",
             character_level(), character_level_progress(), SKILLS_PER_LEVEL);
    icons[n] = ICON_HEART;
    snprintf(lines[n++], 80, "Health %d/%d    Psi %d    Fatigue %d",
             world.player.health, stat_health_max(), stat_psi_max(), stat_fatigue_max());
    icons[n] = icon_for_weapon(gear_weapon());
    snprintf(lines[n++], 80, "%s, %s", weapon_def(gear_weapon())->name, armor_def(gear_armor())->name);
    for (int s = 0; s < JEWEL_SLOTS; s++)
        if (gear_jewel(s) != JEWEL_COUNT) {
            char gifts[48];
            gear_jewel_describe(gear_jewel(s), gifts, sizeof(gifts));
            icons[n] = icon_for_jewel(gear_jewel(s));
            snprintf(lines[n++], 80, "%s: %s", jewel_def(gear_jewel(s))->name, gifts);
        }
    for (int g = 0; g < (int)GROUP_COUNT && n < UI_LIST_MAX; g++) {
        static const Icon GROUP_ICONS[GROUP_COUNT] = { ICON_SWORDS, ICON_MAGIC, ICON_BOOT };
        icons[n] = GROUP_ICONS[g];
        char row[80] = "";
        int len = snprintf(row, sizeof(row), "%-9s", skill_group_stat((SkillGroup)g));
        for (int s = 0; s < SKILL_COUNT; s++) {
            if ((int)skill_group((Skill)s) != g) continue;
            if (len > (ui_narrow() ? 34 : 50)) { snprintf(lines[n++], 80, "%s", row); len = snprintf(row, sizeof(row), "%-9s", ""); }
            len += snprintf(row + len, sizeof(row) - (size_t)len, " %s %d,", skill_name((Skill)s), skill_level((Skill)s));
        }
        if (len > 0 && row[len - 1] == ',') row[len - 1] = '\0';
        snprintf(lines[n++], 80, "%s", row);
    }
    for (int i = 0; i < n; i++) rows[i] = lines[i];
    draw_list_screen_icons(r, font, world.player.name[0] ? world.player.name : "CHARACTER", NULL, 0, rows, icons, n, -1,
                     "Skills grow with use, against things that can still hurt you.");
}

/* ---- the inventory: you in outline, what you wield and wear (outfit.c) ---- */

static void open_inventory(void) {
    screen = SCREEN_INVENTORY;
    inventory_open();
}

static int wrap(const char* text, char lines[][96], int max_lines, int width);   // below

/* ---- the Post Office: your letters and packages ---- */

static void update_post(const InputState* input) {
    int n = mail_count();
    if (post_reading >= 0) {
        if (input->menu_confirm) post_reading = -1;
        return;
    }
    if (n == 0) { if (input->menu_confirm) close_screens(); return; }
    if (input->menu_up)   post_selected = (post_selected - 1 + n) % n;
    if (input->menu_down) post_selected = (post_selected + 1) % n;
    if (!input->menu_confirm) return;
    const Mail* m = mail_get(post_selected);
    if (!m) return;
    int was_new = m->state == MAIL_WAITING;
    int got = mail_open(post_selected);
    if (got > 0) show_notice("The package holds %d cr.", got);
    post_reading = post_selected;
    if (was_new) save_write();
}

static void draw_post(SDL_Renderer* r, TTF_Font* font) {
    char title[96];
    snprintf(title, sizeof(title), "Post Office - %s", station_map_area_name(player.x, player.y));
    int n = mail_count();
    if (post_reading >= 0) {
        const Mail* m = mail_get(post_reading);
        if (!m) { post_reading = -1; return; }
        char head[96], wrapped[7][96];
        snprintf(head, sizeof(head), "From %s, day %d: %s", m->from, m->day, m->subject);
        int lines = wrap(m->body, wrapped, 7, 60);
        const char* intro[8];
        intro[0] = head;
        for (int i = 0; i < lines; i++) intro[1 + i] = wrapped[i];
        const char* rows[1] = { "Back" };
        draw_list_screen(r, font, title, intro, 1 + lines, rows, 1, 0, NULL);
        return;
    }
    if (n == 0) {
        const char* intro[1] = { "\"Nothing for you today. Check back once people know where to find you.\"" };
        const char* rows[1] = { "Leave" };
        draw_list_screen(r, font, title, intro, 1, rows, 1, 0, NULL);
        return;
    }
    static char labels[MAIL_MAX][112];
    const char* rows[MAIL_MAX];
    for (int i = 0; i < n && i < MAIL_MAX; i++) {
        const Mail* m = mail_get(i);
        const char* fresh = m->state == MAIL_WAITING ? "new " : "    ";
        if (m->kind == MAIL_PACKAGE)
            snprintf(labels[i], sizeof(labels[i]), "%s Package from %-20s %s", fresh, m->from,
                     m->state == MAIL_WAITING ? "to collect" : "collected");
        else
            snprintf(labels[i], sizeof(labels[i]), "%s Letter  from %-20.31s %.40s", fresh, m->from, m->subject);
        rows[i] = labels[i];
    }
    char footer[64];
    snprintf(footer, sizeof(footer), "%d waiting.", mail_waiting());
    draw_list_screen(r, font, title, NULL, 0, rows, n, post_selected, footer);
}

/* ---- the Center of Ascension and Declination ---- */

static void draw_ascension(SDL_Renderer* r, TTF_Font* font) {
    const char* intro[2] = {
        "Incense, and a low chant from somewhere further in.",
        "\"The Center welcomes seekers. Come back when you are ready to listen.\"",
    };
    const char* rows[1] = { "Leave quietly" };
    draw_list_screen(r, font, geo_place_name(station_map_district_at(player.x, player.y), DEST_ASCENSION),
                     intro, 2, rows, 1, 0, NULL);
}

/* ---- the Commodity Broker: goods on paper, prices wandering ---- */

static void update_broker(const InputState* input) {
    if (input->menu_up)   broker_selected = (broker_selected - 1 + BROKER_GOODS) % BROKER_GOODS;
    if (input->menu_down) broker_selected = (broker_selected + 1) % BROKER_GOODS;
    int g = broker_selected;
    if (input->menu_confirm || input->menu_right) {
        if (broker_buy(g)) { show_notice("Bought a lot of %s for %d cr.", broker_name(g), broker_price(g)); save_write(); }
        else               show_notice("Not enough credits.");
    } else if (input->menu_left) {
        int got = broker_sell(g);
        if (got) { show_notice("Sold a lot of %s for %d cr.", broker_name(g), got); save_write(); }
        else     show_notice("You hold no %s.", broker_name(g));
    }
}

static void draw_broker(SDL_Renderer* r, TTF_Font* font) {
    static char labels[BROKER_GOODS][96], tails[BROKER_GOODS][24];
    const char* rows[BROKER_GOODS];
    const char* tail_rows[BROKER_GOODS];
    SDL_Color colors[BROKER_GOODS];
    for (int g = 0; g < BROKER_GOODS; g++) {
        int change = broker_change(g);
        char moved[16];
        if (change) snprintf(moved, sizeof(moved), "%+d", change);
        else        snprintf(moved, sizeof(moved), "=");
        char held[16] = "";
        if (broker_held(g)) snprintf(held, sizeof(held), "you hold %d", broker_held(g));
        snprintf(labels[g], sizeof(labels[g]), "%-18s %5d cr  %-5s  %s", broker_name(g), broker_price(g), moved, held);
        rows[g] = labels[g];
        int gain = broker_gain(g);
        if (!broker_held(g))   tails[g][0] = '\0';
        else if (gain == 0)    snprintf(tails[g], sizeof(tails[g]), "even");
        else                   snprintf(tails[g], sizeof(tails[g]), "%+d cr", gain);
        tail_rows[g] = tails[g];
        colors[g] = gain > 0 ? (SDL_Color){ 110, 220, 120, 255 }
                  : gain < 0 ? (SDL_Color){ 235, 95, 90, 255 }
                             : (SDL_Color){ 170, 170, 170, 255 };
    }
    char title[96], footer[96];
    snprintf(title, sizeof(title), "Commodity Broker - %s", station_map_area_name(player.x, player.y));
    snprintf(footer, sizeof(footer), "%s / Right buy one   Left sell one   You have %d cr.", use_key(), credits_get());
    const char* intro[1] = { "\"Prices move every day. What you hold, we hold for you.\"" };
    ui_list_tails(tail_rows, colors);
    draw_list_screen(r, font, title, intro, 1, rows, BROKER_GOODS, broker_selected, footer);
}

/* ---- an Order hall: its teachers sell what they know ---- */

static void update_order(const InputState* input) {
    if (input->menu_up)   order_selected = (order_selected - 1 + ABILITY_COUNT) % ABILITY_COUNT;
    if (input->menu_down) order_selected = (order_selected + 1) % ABILITY_COUNT;
    if (!input->menu_confirm) return;
    Ability a = (Ability)order_selected;
    if (ability_known(a))     show_notice("You already know %s.", ability_def(a)->name);
    else if (ability_buy(a))  show_notice("You learned %s. It costs psi to use in a fight.", ability_def(a)->name);
    else                      show_notice("Not enough credits.");
}

static void draw_order(SDL_Renderer* r, TTF_Font* font) {
    static const char* const SKILL_SHORT[] = { "elemental", "healing", "illusion", "kinesis" };
    static char labels[ABILITY_COUNT][112];
    const char* rows[ABILITY_COUNT];
    Icon icons[ABILITY_COUNT];
    for (int a = 0; a < ABILITY_COUNT; a++) {
        const AbilityDef* d = ability_def((Ability)a);
        char price[16];
        snprintf(price, sizeof(price), "%d cr", d->price);
        // A narrow view leaves the blurb out of the row: the chosen one's is above.
        if (ui_narrow())
            snprintf(labels[a], sizeof(labels[a]), "%-9s %-9s %2d psi  %7s", d->name,
                     SKILL_SHORT[d->skill - SKILL_ELEMENTAL], ability_cost((Ability)a),
                     ability_known((Ability)a) ? "known" : price);
        else
            snprintf(labels[a], sizeof(labels[a]), "%-9s %-9s %2d psi  %-40s %7s", d->name,
                     SKILL_SHORT[d->skill - SKILL_ELEMENTAL], ability_cost((Ability)a), d->blurb,
                     ability_known((Ability)a) ? "known" : price);
        rows[a] = labels[a];
        icons[a] = icon_for_ability(a);
    }
    char title[96], footer[96];
    snprintf(title, sizeof(title), "Order Hall - %s", station_map_area_name(player.x, player.y));
    snprintf(footer, sizeof(footer), "You have %d cr. Psi refills after every fight; yours is %d.",
             credits_get(), stat_psi_max());
    const char* intro[2] = { "\"Anyone can learn. Few practise. Practice is what makes it cheap.\"",
                             ability_def((Ability)order_selected)->blurb };
    draw_list_screen_icons(r, font, title, intro, ui_narrow() ? 2 : 1, rows, icons, ABILITY_COUNT, order_selected, footer);
}

/* ---- a mercenary's training: special attacks ---- */

static void update_training(const InputState* input) {
    if (input->menu_up)   training_selected = (training_selected - 1 + TECH_COUNT) % TECH_COUNT;
    if (input->menu_down) training_selected = (training_selected + 1) % TECH_COUNT;
    if (!input->menu_confirm) return;
    Technique t = (Technique)training_selected;
    if (technique_known(t))     show_notice("You already know %s.", technique_def(t)->name);
    else if (technique_buy(t)) { show_notice("You learned %s. It costs fatigue in a fight.", technique_def(t)->name); save_write(); }
    else                        show_notice("Not enough credits.");
}

static void draw_training(SDL_Renderer* r, TTF_Font* font) {
    static char labels[TECH_COUNT][128];
    const char* rows[TECH_COUNT];
    Icon icons[TECH_COUNT];
    for (int t = 0; t < TECH_COUNT; t++) {
        const TechniqueDef* d = technique_def((Technique)t);
        char price[16];
        snprintf(price, sizeof(price), "%d cr", d->price);
        if (ui_narrow())   // the blurb goes above, the chosen one's
            snprintf(labels[t], sizeof(labels[t]), "%-14s %2d fatigue  %7s", d->name, d->cost,
                     technique_known((Technique)t) ? "known" : price);
        else
            snprintf(labels[t], sizeof(labels[t]), "%-14s %2d fatigue  %-40s %7s", d->name, d->cost, d->blurb,
                     technique_known((Technique)t) ? "known" : price);
        rows[t] = labels[t];
        icons[t] = icon_for_technique(t);
    }
    const TechniqueDef* d = technique_def((Technique)training_selected);
    const Person* p = people_get(talk_person());
    char title[96], with[96], footer[128];
    snprintf(title, sizeof(title), "Training - %s", p ? p->name : "a mercenary");
    snprintf(with, sizeof(with), "%s: %s", d->name, d->with);
    snprintf(footer, sizeof(footer), "You have %d cr. Fatigue refills after every fight; yours is %d.",
             credits_get(), stat_fatigue_max());
    const char* intro[3] = { "\"The right weapon does half the work. Learn which.\"", with, d->blurb };
    draw_list_screen_icons(r, font, title, intro, ui_narrow() ? 3 : 2, rows, icons, TECH_COUNT, training_selected, footer);
}

/* ---- DEBUG: F4 hands you anything, for trying it out ----

   Every ability, every piece of gear the shops could sell, and every
   artifact (artifact weapons, armor and jewels are only those). Free, and
   artifacts are taken from whoever had them. */

enum { GIVE_ALL, GIVE_ABILITY, GIVE_WEAPON, GIVE_ARMOR, GIVE_JEWEL, GIVE_ARTIFACT, GIVE_TECHNIQUE, GIVE_FOOD };
#define GIVE_ROWS (1 + ABILITY_COUNT + TECH_COUNT + FOOD_COUNT + WEAPON_COUNT + ARMOR_COUNT + JEWEL_COUNT + ARTIFACT_COUNT)
static int give_kind[GIVE_ROWS], give_item[GIVE_ROWS];
static int give_count = 0, give_selected = 0;

static void build_give(void) {
    give_count = 0;
    #define ROW(k, i) do { give_kind[give_count] = (k); give_item[give_count++] = (i); } while (0)
    ROW(GIVE_ALL, 0);
    for (int a = 0; a < ABILITY_COUNT; a++) ROW(GIVE_ABILITY, a);
    for (int t = 0; t < TECH_COUNT; t++) ROW(GIVE_TECHNIQUE, t);
    for (int f = 0; f < FOOD_COUNT; f++) ROW(GIVE_FOOD, f);
    for (int w = 0; w < WEAPON_COUNT; w++) {
        const WeaponDef* d = weapon_def((Weapon)w);
        if (!d->artifact && d->price > 0) ROW(GIVE_WEAPON, w);   // not fists, claws, robot parts
    }
    for (int a = 1; a < ARMOR_COUNT; a++)
        if (!armor_def((Armor)a)->artifact) ROW(GIVE_ARMOR, a);
    for (int j = 0; j < JEWEL_COUNT; j++)
        if (!jewel_def((Jewel)j)->artifact) ROW(GIVE_JEWEL, j);
    for (int a = 0; a < ARTIFACT_COUNT; a++) ROW(GIVE_ARTIFACT, a);
    #undef ROW
    if (give_selected >= give_count) give_selected = 0;
}

static int give_have(int kind, int item) {
    switch (kind) {
        case GIVE_ABILITY:  return ability_known((Ability)item);
        case GIVE_TECHNIQUE: return technique_known((Technique)item);
        case GIVE_FOOD:     return food_carried((Food)item) >= FOOD_CARRY_MAX;
        case GIVE_WEAPON:   return gear_owns_weapon((Weapon)item);
        case GIVE_ARMOR:    return gear_owns_armor((Armor)item);
        case GIVE_JEWEL:    return gear_owns_jewel((Jewel)item);
        case GIVE_ARTIFACT: return artifact_state(item)->holder.kind == HOLD_PLAYER;
        default:            return 0;
    }
}

static void give_one(int kind, int item) {
    switch (kind) {
        case GIVE_ABILITY:  ability_learn((Ability)item); break;
        case GIVE_TECHNIQUE: technique_learn((Technique)item); break;
        case GIVE_FOOD:     food_give((Food)item); break;
        case GIVE_WEAPON:   bag_add(BAG_WEAPON, item, GRADE_STANDARD, 1); break;
        case GIVE_ARMOR:    bag_add(BAG_ARMOR, item, GRADE_STANDARD, 1); break;
        case GIVE_JEWEL:    world.player.jewels_owned  |= 1u << item; break;
        case GIVE_ARTIFACT: artifact_dev_give(item); break;
        default: break;
    }
}

static const char* give_name(int kind, int item) {
    switch (kind) {
        case GIVE_ALL:      return "Everything below";
        case GIVE_ABILITY:  return ability_def((Ability)item)->name;
        case GIVE_TECHNIQUE: return technique_def((Technique)item)->name;
        case GIVE_FOOD:     return food_def((Food)item)->name;
        case GIVE_WEAPON:   return weapon_def((Weapon)item)->name;
        case GIVE_ARMOR:    return armor_def((Armor)item)->name;
        case GIVE_JEWEL:    return jewel_def((Jewel)item)->name;
        default:            return artifact_def(item)->name;
    }
}

static void update_give(const InputState* input) {
    if (input->menu_up)    give_selected = (give_selected - 1 + give_count) % give_count;
    if (input->menu_down)  give_selected = (give_selected + 1) % give_count;
    // Left and right page through the long list.
    if (input->menu_left)  give_selected = give_selected >= 10 ? give_selected - 10 : 0;
    if (input->menu_right) give_selected = give_selected + 10 < give_count ? give_selected + 10 : give_count - 1;
    if (!input->menu_confirm) return;

    int kind = give_kind[give_selected], item = give_item[give_selected];
    if (kind == GIVE_ALL) {
        for (int i = 1; i < give_count; i++) give_one(give_kind[i], give_item[i]);
        show_notice("DEV: you have everything.");
    } else if (give_have(kind, item)) {
        show_notice("DEV: you already have %s.", give_name(kind, item));
    } else {
        give_one(kind, item);
        show_notice("DEV: gave you %s.", give_name(kind, item));
    }
    save_write();
}

static void draw_give(SDL_Renderer* r, TTF_Font* font) {
    static const char* const KINDS[] = { "", "psionic", "weapon", "armor", "jewel", "artifact", "special", "food" };
    static char labels[GIVE_ROWS][80];
    static const char* rows[GIVE_ROWS];
    static Icon icons[GIVE_ROWS];
    for (int i = 0; i < give_count; i++) {
        int kind = give_kind[i], item = give_item[i];
        snprintf(labels[i], sizeof(labels[i]), "%-9s %-28s %s", KINDS[kind], give_name(kind, item),
                 give_have(kind, item) ? "have" : "");
        rows[i] = labels[i];
        icons[i] = kind == GIVE_ABILITY ? icon_for_ability(item)
                 : kind == GIVE_WEAPON  ? icon_for_weapon(item)
                 : kind == GIVE_ARMOR   ? icon_for_armor(item)
                 : kind == GIVE_JEWEL   ? icon_for_jewel(item)
                 : kind == GIVE_ARTIFACT ? icon_for_artifact(item)
                 : kind == GIVE_FOOD     ? icon_for_food((Food)item) : icon_for_technique(item);
    }
    draw_list_screen_icons(r, font, "DEV: GIVE", NULL, 0, rows, icons, give_count, give_selected,
                           "Free. Left/right pages. F4 or ESC closes.");
}

/* Split screen: whether this update is the frame's first on foot, which
   moves the world's own things (main.c sets it). */
static int world_turn = 1;
void station_mode_set_world_turn(int first) { world_turn = first; }

void update_station_mode(const InputState* input) {
    Uint32 now = SDL_GetTicks();
    float dt = (now - last_tick) / 1000.0f;
    if (dt > 0.05f) dt = 0.05f;   // a long stall should not teleport anyone
    last_tick = now;
    gear_check();   // anything worn that was sold or lost is put down

    // Back out of the pause menu: the world goes on for both again.
    if (pause_both_by == session_current() && screen != SCREEN_PAUSE) pause_both_by = -1;
    if (update_fade()) return;
    nap_input = input;
    if (update_nap()) return;
    // A wait asked of the other player, answered.
    {
        int answer = skip_answered();
        if (answer > 0) {
            arrival_kind = ARRIVE_WAIT;
            start_fade("Time passes...");
        } else if (answer < 0) {
            show_notice("Player %d would rather not wait.", 2 - session_current());
        }
    }

    // F2: decorate mode, which stops everything and takes the mouse.
    if (decorate_mode_take_toggle()) {
        if (decorate_mode_is_open()) { decorate_mode_close(); people_set_editing(0); }
        else if (screen == SCREEN_NONE && !station_map_is_cave() && !home_deco_is_open()) { people_set_editing(1); decorate_mode_open(); }
    }
    if (decorate_mode_is_open()) {
        decorate_mode_update();
        return;
    }

    // A home's catalog open: it has the mouse, and the game waits.
    {
        int deco = home_deco_update();
        if (deco == 2) { people_set_editing(0); save_write(); }
        if (deco) return;   // the frame it closed too: its Esc is not the pause menu's
    }

    // DEBUG: F4 hands you anything: gear, artifacts, abilities.
    if (input->debug_give) {
        if (screen == SCREEN_DEV_GIVE) close_screens();
        else if (screen == SCREEN_NONE) { build_give(); screen = SCREEN_DEV_GIVE; }
    }

    // DEBUG: F3 opens the world view over everything; it takes the input.
    if (input->debug_view) debug_view_toggle();
    if (debug_view_open()) {
        debug_view_update(input);
        return;
    }

    /* People about their day; still while the game waits on you, and in a
       fight. Split screen: each station's once a frame, whoever is on it
       (people.c); the stories' extras once a frame, in the first update. */
    if (screen != SCREEN_PAUSE && screen != SCREEN_FIGHT && !station_map_is_cave())
        people_motion_update(dt, player.x, player.y, talk_person());
    if (world_turn) story_tick(dt);   // a story's extras, off and gone

    // A passenger at your heels; trouble waiting where a job takes you.
    if (!station_map_is_cave() && screen != SCREEN_FIGHT) {
        char said[200];
        job_on_station(station_map_current(), player.x, player.y, said, sizeof(said));
        if (said[0]) { show_notice("%s", said); save_write(); }
        if (screen == SCREEN_NONE) spring_ambush();
    }
    {
        const char* failed = job_take_failed_notice();
        if (failed) show_notice("%s", failed);
    }

    // A refiner on this station finishing: said once, wherever you are on it.
    if (!station_map_is_cave()) {
        int st = station_map_current(), done = refine_take_finished(st);
        if (done >= 0) {
            const Building* bd = station_map_building_in(st, done);
            show_notice("The ore refiner in %s is done: %d units ready.",
                        bd ? geo_district(bd->district)->name : "the exchange", refine_ready(st, done));
        }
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

        case SCREEN_INVENTORY: {
            int changed = 0, look = 0;
            if (!inventory_update(input, &changed, &look)) screen = SCREEN_PAUSE;
            if (look) { screen = SCREEN_OUTFIT; outfit_open(); }
            if (changed) save_write();
            const char* said = inventory_message();
            if (said) show_notice("%s", said);
            return;
        }

        case SCREEN_OUTFIT: {
            int changed = 0;
            if (!outfit_update(input, &changed)) screen = SCREEN_INVENTORY;   // back to the list
            if (changed) save_write();
            const char* said = outfit_message();
            if (said) show_notice("%s", said);
            return;
        }

        case SCREEN_BARTER: {
            BarterAct act = barter_update(input);
            const char* said = barter_message();
            if (said) show_notice("%s", said);
            if (act == BARTER_DEAL) save_write();
            else if (act == BARTER_CLOSE) close_screens();
            else if (act == BARTER_FIT) { fitting_open(); fitting_return = SCREEN_BARTER; screen = SCREEN_FITTING; }
            else if (act == BARTER_STORY) shelf_story(open_building);
            return;
        }

        case SCREEN_LOOT: {
            int acted = input->menu_confirm;
            if (!loot_update(input)) { screen = SCREEN_NONE; loot_clear(); acted = 1; }
            const char* said = loot_message();
            if (said) show_notice("%s", said);
            if (acted) save_write();   // what you took, kept
            return;
        }
        case SCREEN_POST:
            if (input->menu_cancel) {
                if (post_reading >= 0) { post_reading = -1; return; }   // back to the list
                close_screens();
                return;
            }
            update_post(input);
            return;
        case SCREEN_ASCENSION:
            if (input->menu_cancel || input->menu_confirm) { close_screens(); return; }
            return;
        case SCREEN_BROKER:
            if (input->menu_cancel) { close_screens(); return; }
            update_broker(input);
            return;

        case SCREEN_ORDER:
            if (input->menu_cancel) { close_screens(); return; }
            update_order(input);
            return;

        case SCREEN_TRAINING:
            if (input->menu_cancel) { screen = SCREEN_TALK; return; }   // back to talking
            update_training(input);
            return;

        case SCREEN_DEV_GIVE:
            if (input->menu_cancel) { close_screens(); return; }
            update_give(input);
            return;

        case SCREEN_BOARD:
            if (input->menu_cancel) { close_screens(); return; }
            update_board(input);
            return;

        case SCREEN_ACROSS:
            update_across(input);
            return;

        case SCREEN_JOBS:
            if (!journal_update(input)) screen = SCREEN_PAUSE;
            return;

        case SCREEN_WAIT:
            if (input->menu_cancel) { screen = SCREEN_PAUSE; return; }
            update_wait(input);
            return;

        case SCREEN_JOIN:
            update_join(input);
            return;

        case SCREEN_REFINER:
            if (input->menu_cancel) { screen = SCREEN_NONE; return; }
            update_refiner(input);
            return;

        case SCREEN_HOSTEL:
            if (input->menu_cancel) { screen = SCREEN_NONE; return; }
            update_hostel(input);
            return;

        case SCREEN_HOME: {
            HomeAct act = home_view_update(input);
            const char* said = home_view_message();
            if (said) show_notice("%s", said);
            if (act == HOME_ACT_CHANGED) save_write();
            else if (act == HOME_ACT_BOUGHT) { screen = SCREEN_NONE; save_write(); }
            else if (act == HOME_ACT_SLEEP) { screen = SCREEN_NONE; sleep_until_morning(); }
            else if (act == HOME_ACT_CLOSE) screen = SCREEN_NONE;
            return;
        }

        case SCREEN_FITTING: {
            int changed = 0;
            if (!fitting_update(input, &changed)) {   // back to the hangar or the outfitter
                screen = fitting_return;
                if (screen == SCREEN_BARTER) barter_refresh();
            }
            if (changed) save_write();
            const char* said = fitting_message();
            if (said) show_notice("%s", said);
            return;
        }

        case SCREEN_PAUSE:
            update_pause(input);
            return;

        case SCREEN_TALK:
            if (input->menu_cancel && !story_scene_walking()) { close_screens(); return; }
            update_talk(input, dt);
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
        case DEST_SHIPYARD:  update_shipyard_panel(input);  break;
        case DEST_HANGAR:    update_hangar_panel(input);    break;
        case DEST_LOUNGE:    update_lounge_panel(input);    break;

        default:
            if (open_dest == DEST_TRADER || office_faction(open_dest) >= 0) update_mission_panel(input);
            break;
    }

    // Step back from the counter. Checked last so a screen gets first refusal
    // on the press -- and never while a prompt is waiting on an answer.
    // Whatever was bought or taken on is banked as you turn away.
    if (screen == SCREEN_SHOP && input->menu_cancel) {
        close_screens();
        save_write();
    }
}

/* ---- drawing ---- */

// What the player would use by pressing interact right now, or 0.
static int describe_ahead(char* out, size_t size) {
    if (player.moving) return 0;

    int fx, fy;
    piece_ahead(&fx, &fy);

    int other = other_player_at(fx, fy);
    if (other >= 0) {
        if (ride_with == other) snprintf(out, size, "Fly your own ship");
        else                    snprintf(out, size, "Ride with player %d", other + 1);
        return 1;
    }

    int berth = bay_berth_at(fx, fy);
    if (berth >= 0) {
        BerthShip ship;
        bay_berth(berth, &ship);
        if (ship.kind == BERTH_EMPTY) return 0;
        if (ship.kind == BERTH_YOURS) snprintf(out, size, "Board your %s", ship.label + 5);
        else                          snprintf(out, size, "%s", ship.label);
        return 1;
    }

    if (facing_cave_exit(fx, fy)) {
        snprintf(out, size, "Back to your ship");
        return 1;
    }

    int refiner = station_map_refiner_at(fx, fy);
    if (refiner >= 0) {
        int st = station_map_current(), left = refine_waiting(st, refiner), ready = refine_ready(st, refiner);
        if (left > 0)       snprintf(out, size, "Ore Refiner (working: %d to go)", left);
        else if (ready > 0) snprintf(out, size, "Ore Refiner (done: %d ready)", ready);
        else                snprintf(out, size, "Ore Refiner");
        return 1;
    }

    {
        int home = -1;
        if (home_use_ahead(fx, fy, &home) != HOME_USE_BUY && describe_home(fx, fy, out, size)) return 1;
    }
    if (cat_ahead(fx, fy)) {
        snprintf(out, size, "Pet the cat");
        return 1;
    }
    if (is_trash_bin(fx, fy)) {
        snprintf(out, size, "Search the trash can");
        return 1;
    }
    int pile = scrap_facing(fx, fy);
    if (pile >= 0) {
        if (scrap_full(pile, clock_day())) snprintf(out, size, "Search the %s", scrap_noun(pile));
        else                               snprintf(out, size, "%s (empty)", scrap_noun(pile));
        return 1;
    }
    if (people_at(station_map_current(), fx, fy) < 0 && hostel_bed_at(fx, fy)) {
        snprintf(out, size, "Rent a bed");
        return 1;
    }

    int person = people_at(station_map_current(), fx, fy);
    if (person >= 0) {
        const Person* p = people_get(person);
        if (station_map_kind(fx, fy) == TILE_BED)
            snprintf(out, size, "%s (asleep)", p->name);
        else
            snprintf(out, size, "Talk to %s", p->name);
        return 1;
    }

    StationDest dest = station_map_dest(fx, fy);
    int across = person_across(fx, fy);
    if (dest != DEST_NONE && across >= 0) {
        snprintf(out, size, "%s / talk to %s", geo_place_name(station_map_district_at(fx, fy), dest), people_get(across)->name);
        return 1;
    }
    if (dest != DEST_NONE && counter_closed(fx, fy, across)) {
        snprintf(out, size, "%s (closed)", geo_place_name(station_map_district_at(fx, fy), dest));
        return 1;
    }
    if (dest != DEST_NONE) {
        snprintf(out, size, "%s", geo_place_name(station_map_district_at(fx, fy), dest));
        return 1;
    }
    if (across >= 0) {
        snprintf(out, size, "Talk to %s", people_get(across)->name);
        return 1;
    }
    return describe_home(fx, fy, out, size);   // empty quarters, for sale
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
            snprintf(inside, sizeof(inside), "%s", geo_place_name(bd->district, bd->dest));
        } else if (bd->kind == BUILDING_FOR_SALE || bd->kind == BUILDING_HOME) {
            const Home* hm = home_get(home_of_building(station_map_current(), b));
            snprintf(inside, sizeof(inside), "%s", hm && hm->owned ? "Your quarters" : "Empty quarters, for sale");
        } else if (bd->kind == BUILDING_HOSTEL) {
            snprintf(inside, sizeof(inside), "Hostel");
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
    snprintf(title, sizeof(title), "%s", p->name);   // what they do, they tell you if they like (talk.c)

    char wrapped[7][96];
    char quoted[540];
    typer_sync();
    if (talk_reply_narration())
        snprintf(quoted, sizeof(quoted), "%s", typed_text);
    else if (talk_reply_speaker()[0])
        snprintf(quoted, sizeof(quoted), "%s: \"%s\"", talk_reply_speaker(), typed_text);
    else
        snprintf(quoted, sizeof(quoted), "\"%s\"", typed_text);
    int lines = wrap(quoted, wrapped, 7, 60);   // the whole line, so it doesn't reflow as it types
    // Cut it back to what is typed so far (the quote mark opening it comes at once).
    // Whatever opens it (a quote mark, or who's speaking) comes at once.
    int left = (int)typed_shown + (int)(strlen(quoted) - strlen(typed_text)) - (talk_reply_narration() ? 0 : 1);
    if (!typer_busy()) left = 1 << 20;
    for (int i = 0; i < lines; i++) {
        int n = (int)strlen(wrapped[i]);
        if (left < n) wrapped[i][left < 0 ? 0 : left] = '\0';
        left -= n + 1;   // and the space the wrap took out
    }
    const char* intro[7];
    for (int i = 0; i < lines; i++) intro[i] = wrapped[i];

    const char* options[TALK_MAX_OPTIONS];
    int count = talk_option_count();
    if (count > TALK_MAX_OPTIONS) count = TALK_MAX_OPTIONS;
    unsigned char mission[TALK_MAX_OPTIONS];
    for (int i = 0; i < count; i++) {
        options[i] = talk_option(i);
        mission[i] = (unsigned char)talk_option_is_mission(i);
    }

    draw_dialog_screen(r, font, title, intro, lines, options, mission, count, talk_selected);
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

/* Standing reference beside a counter: what you owe and what you carry, and
   under them the ship preview. Down the left on the whole width; in a narrow
   view, under the counter's panel, the preview beside them. */
static void draw_shop_column(SDL_Renderer* r, TTF_Font* font) {
    int x = STATION_COLUMN_X, y = STATION_PANEL_Y + TTF_FontHeight(font) + 34;
    if (ui_narrow()) {
        x = STATION_PAD;
        y = ui_panel_bottom() + 24;
    } else {
        draw_text(r, font, here_name(open_dest), STATION_COLUMN_X, STATION_PANEL_Y, SKIN_ACCENT, 0);
    }
    int after_contracts = draw_station_contracts(r, font, x, y, STATION_COLUMN_W);
    int after_hold = draw_station_hold(r, font, x, after_contracts + 24, STATION_COLUMN_W);
    preview_x = ui_narrow() ? x + STATION_COLUMN_W + 24 : STATION_COLUMN_X;
    preview_top = ui_narrow() ? y : after_hold + 24;
}

static void draw_shop(SDL_Renderer* r, TTF_Font* font) {
    if (!ui_narrow()) draw_shop_column(r, font);

    int preview = 0, preview_row = 0, own_hull = 0;
    switch (open_dest) {
        case DEST_SHIPYARD:
            draw_hangar_screen(r, font, "SHIPYARD", shipyard_selected);
            preview = 1; preview_row = shipyard_selected;
            break;
        case DEST_HANGAR:
            draw_fleet_screen(r, font, hangar_selected);
            preview = 1; preview_row = hangar_selected;
            own_hull = 1;
            break;
        case DEST_LOUNGE:
            draw_bar(r, font);
            break;
        default:
            if (open_dest == DEST_TRADER) {
                draw_mission_board(r, font, "ORE EXCHANGE", "Refined ore, bought by the unit.", board_selected);
            } else if (office_faction(open_dest) >= 0) {
                char title[64];
                if (dev_desk)
                    snprintf(title, sizeof(title), "PORT DEVELOPMENT - %s", people_get(dev_desk_person)->name);
                else {
                    snprintf(title, sizeof(title), "%s", here_name(open_dest));
                    for (char* c = title; *c; c++) *c = (char)toupper((unsigned char)*c);
                }
                draw_mission_board(r, font, title, mission_faction_blurb(board_tab), board_selected);
            }
            break;
    }
    if (ui_narrow()) draw_shop_column(r, font);
    if (preview) draw_row_preview(r, preview_row, own_hull);
}

void draw_station_mode(SDL_Renderer* renderer, TTF_Font* font) {
    SDL_SetRenderDrawColor(renderer, 8, 8, 12, 255);
    SDL_RenderClear(renderer);

    // Talking: the view moves up only as far as it takes to keep you and
    // them clear of the dialogue box, and only ever further up while it
    // lasts, so it doesn't bob from line to line.
    if (screen == SCREEN_TALK && talk_frames++ > 0) {   // the box is this talk's from the second frame
        int cx, cy, ty = player.y;
        station_draw_camera(&cx, &cy);
        cy += lift - station_draw_lift_now();   // where it's going, not where it's got to
        if (talk_person() >= 0) {
            int ox, oy;
            people_tile(talk_person(), &ox, &oy);
            if (oy > ty) ty = oy;
        }
        int feet = (ty + 1) * TILE_SCREEN - cy + 12;   // the lower of the two, a little margin
        if (feet > ui_dialog_top()) lift += feet - ui_dialog_top();
    } else if (screen != SCREEN_TALK) {
        lift = 0;
        talk_frames = 0;
    }
    station_draw_set_lift(lift);
    {   // Split screen: the other player, if they are about on this map too.
        int me = session_current(), map = station_map_current(), n = 0;
        static Walker other_walk[SESSION_PLAYERS];
        static Appearance other_look[SESSION_PLAYERS];
        static int other_bed[SESSION_PLAYERS];
        for (int who = 0; who < session_players(); who++) {
            if (who == me || !*(int*)session_var_for(who, &on_deck)) continue;
            if (station_map_current_for(who) != map) continue;
            other_walk[n] = *(Walker*)session_var_for(who, &player);
            other_look[n] = *(Appearance*)session_var_for(who, &world.player.look);
            other_bed[n] = station_draw_player_in_bed_for(who);
            n++;
        }
        station_draw_set_others(other_walk, other_look, other_bed, n);
    }
    station_draw_world(renderer, font, &player);
    if (decorate_mode_is_open()) {
        decorate_mode_draw(renderer, font);
        return;
    }
    if (home_deco_is_open()) {
        home_deco_draw(renderer, font);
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
        char flight[40];
        snprintf(flight, sizeof(flight), "Flight computer: %s", flight_model_name());
        const char* coop = session_players() < 2 ? "Player 2: join"
                         : pause_both_by >= 0    ? "Pause both: on" : "Pause both: off";
        const char* options[PAUSE_OPTION_COUNT] = { "Resume", "Wait", "Inventory", "Journal", "Character", flight,
                                                    "Flight controls", coop,
                                                    session_current() > 0 ? "Leave" : "Exit Game" };
        static const Icon icons[PAUSE_OPTION_COUNT] = { ICON_RESUME, ICON_RELOAD, ICON_BAG, ICON_NOTEPAD, ICON_HELMET,
                                                        ICON_ROCKET, ICON_SETTINGS, ICON_HELMET, ICON_EXIT };
        draw_pause_menu(renderer, font, options, icons, PAUSE_OPTION_COUNT, pause_selected);
        controls_menu_draw(renderer, font);
    } else if (screen == SCREEN_NONE) {
        if (!nap_active()) draw_usable_marks(renderer);
        station_draw_top_bar(renderer, font, location);
        char prompt[96];
        if (!nap_active() && describe_ahead(prompt, sizeof(prompt)))
            station_draw_prompt(renderer, font, prompt, VIEW_HEIGHT - 140);
    } else {
        // Not in a conversation: there the faces are the point (emote.h).
        if (screen != SCREEN_TALK) station_draw_dim(renderer);
        station_draw_top_bar(renderer, font, location);
        switch (screen) {
            case SCREEN_SHOP:   draw_shop(renderer, font);   break;
            case SCREEN_TALK:   if (!story_scene_walking()) draw_talk(renderer, font); break;
            case SCREEN_TRAVEL: draw_travel(renderer, font); break;
            case SCREEN_COUNTER: draw_counter(renderer, font); break;
            case SCREEN_CHARACTER: draw_character(renderer, font); break;
            case SCREEN_INVENTORY: inventory_draw(renderer, font); break;
            case SCREEN_OUTFIT:    outfit_draw(renderer, font); break;
            case SCREEN_BARTER: {
                char title[96];
                snprintf(title, sizeof(title), "%s", here_name(open_dest));
                for (char* c = title; *c; c++) *c = (char)toupper((unsigned char)*c);
                barter_draw(renderer, font, title);
                break;
            }
            case SCREEN_LOOT:   loot_draw(renderer, font); break;
            case SCREEN_POST:   draw_post(renderer, font); break;
            case SCREEN_ASCENSION: draw_ascension(renderer, font); break;
            case SCREEN_BROKER: draw_broker(renderer, font); break;
            case SCREEN_ORDER:  draw_order(renderer, font); break;
            case SCREEN_TRAINING: draw_training(renderer, font); break;
            case SCREEN_DEV_GIVE: draw_give(renderer, font); break;
            case SCREEN_BOARD:  draw_board(renderer, font);  break;
            case SCREEN_ACROSS: draw_across(renderer, font); break;
            case SCREEN_JOBS:   journal_draw(renderer, font); break;
            case SCREEN_WAIT:   draw_wait(renderer, font);   break;
            case SCREEN_JOIN:   draw_join(renderer, font);   break;
            case SCREEN_REFINER: draw_refiner(renderer, font); break;
            case SCREEN_HOSTEL:  draw_hostel(renderer, font); break;
            case SCREEN_HOME:    home_view_draw(renderer, font); break;
            case SCREEN_FITTING: fitting_draw(renderer, font); break;
            default: break;
        }
        char back[24];
        snprintf(back, sizeof(back), "%s  back", back_key());
        station_draw_hint(renderer, font, back);
    }

    if (notice[0] && !SDL_TICKS_PASSED(SDL_GetTicks(), notice_until))
        station_draw_prompt(renderer, font, notice, VIEW_HEIGHT - 220);

    draw_nap(renderer, font);

    // Fast travel: black over everything, with where you are going on it
    // while it is dark enough to read.
    int alpha = fade_alpha();
    if (alpha > 0) {
        SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, (Uint8)alpha);
        SDL_RenderFillRect(renderer, &all);
        retro_veil(renderer);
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

/* Split screen: all of the above is one player's -- the screen they have
   open, its cursors and lists, where they stand, their fades, naps and
   notices (session.h). */
SESSION_STATE(station_mode,
    SESSION_VAR(across_cursor)
    SESSION_VAR(across_person)
    SESSION_VAR(across_dest)
    SESSION_VAR(across_building)
    SESSION_VAR(across_district)
    SESSION_VAR(board_rows)
    SESSION_VAR(board_row_count)
    SESSION_VAR(board_cursor)
    SESSION_VAR(board_district)
    SESSION_VAR(fight_view)
    SESSION_VAR(wait_queued)
    SESSION_VAR(fight_selected)
    SESSION_VAR(fight_cursor_x)
    SESSION_VAR(fight_cursor_y)
    SESSION_VAR(fight_target)
    SESSION_VAR(fight_ability)
    SESSION_VAR(fight_tech)
    SESSION_VAR(fight_food)
    SESSION_VAR(fight_action)
    SESSION_VAR(regen_from)
    SESSION_VAR(order_selected)
    SESSION_VAR(training_selected)
    SESSION_VAR(fitting_return)
    SESSION_VAR(counter_kind)
    SESSION_VAR(counter_artifact)
    SESSION_VAR(counter_label)
    SESSION_VAR(counter_count)
    SESSION_VAR(counter_selected)
    SESSION_VAR(counter_dest)
    SESSION_VAR(counter_building)
    SESSION_VAR(pause_selected)
    SESSION_VAR(pause_from)
    SESSION_VAR(quit_requested)
    SESSION_VAR(player)
    SESSION_VAR(last_tick)
    SESSION_VAR(screen)
    SESSION_VAR(open_dest)
    SESSION_VAR(open_building)
    SESSION_VAR(board_selected)
    SESSION_VAR(board_tab)
    SESSION_VAR(dev_desk)
    SESSION_VAR(dev_desk_person)
    SESSION_VAR(hangar_selected)
    SESSION_VAR(shipyard_selected)
    SESSION_VAR(bar_selected)
    SESSION_VAR(launch_requested)
    SESSION_VAR(talk_selected)
    SESSION_VAR(typed_text)
    SESSION_VAR(late_who)
    SESSION_VAR(late_mood)
    SESSION_VAR(travel)
    SESSION_VAR(travel_count)
    SESSION_VAR(travel_selected)
    SESSION_VAR(travel_via)
    SESSION_VAR(wait_minutes)
    SESSION_VAR(wait_selected)
    SESSION_VAR(fade)
    SESSION_VAR(fade_started)
    SESSION_VAR(arrival_kind)
    SESSION_VAR(arrival_travel)
    SESSION_VAR(arrival_station)
    SESSION_VAR(arrival_minutes)
    SESSION_VAR(fade_caption)
    SESSION_VAR(notice)
    SESSION_VAR(notice_until)
    SESSION_VAR(nap_back_x)
    SESSION_VAR(nap_back_y)
    SESSION_VAR(nap_face)
    SESSION_VAR(post_selected)
    SESSION_VAR(post_reading)
    SESSION_VAR(broker_selected)
    SESSION_VAR(preview_top)
    SESSION_VAR(preview_x)
    SESSION_VAR(typed_shown)
    SESSION_VAR(typed_clicks)
    SESSION_VAR(refiner_building)
    SESSION_VAR(refiner_selected)
    SESSION_VAR(refiner_kind)
    SESSION_VAR(refiner_ore)
    SESSION_VAR(refiner_count)
    SESSION_VAR(refiner_label)
    SESSION_VAR(hostel_selected)
    SESSION_VAR(nap)
    SESSION_VAR(nap_started)
    SESSION_VAR(nap_bed_x)
    SESSION_VAR(nap_bed_y)
    SESSION_VAR(sprint_steps)
    SESSION_VAR(lift)
    SESSION_VAR(talk_frames)
    SESSION_VAR(on_deck) SESSION_VAR(ride_with) SESSION_VAR(join_count) SESSION_VAR(join_selected) SESSION_VAR(join_slots)
    SESSION_VAR(join_requested) SESSION_VAR(leave_requested) SESSION_VAR(give_kind)
    SESSION_VAR(give_item)
    SESSION_VAR(give_count)
    SESSION_VAR(give_selected))

/* DEV: a tour of the screens, for checking how each lays out (split screen's
   narrow views, docs/coop-plan.md step 2). Step `i` closes whatever is open
   and opens one screen as the player would, from where they stand on the
   current station. Returns 0 once past the last, and names the step in
   `label`. Used by test programs, not the game. */
int station_mode_dev_tour(int i, char* label, int label_size) {
    close_screens();
    int n = 0;
    #define TOUR(name, ...) if (i == n++) { snprintf(label, label_size, "%s", name); __VA_ARGS__; return 1; }
    TOUR("none", (void)0)
    TOUR("pause", pause_selected = 0; pause_from = SCREEN_NONE; screen = SCREEN_PAUSE)
    TOUR("inventory", open_inventory())
    TOUR("character", screen = SCREEN_CHARACTER)
    TOUR("journal", screen = SCREEN_JOBS; journal_open())
    TOUR("wait", wait_selected = 0; screen = SCREEN_WAIT)
    TOUR("journal_tasks", screen = SCREEN_JOBS; journal_open();
         InputState right; memset(&right, 0, sizeof right); right.menu_right = 1; journal_update(&right))
    TOUR("controls", pause_selected = 0; pause_from = SCREEN_NONE; screen = SCREEN_PAUSE; controls_menu_open())
    TOUR("order", order_selected = 0; screen = SCREEN_ORDER)
    TOUR("training", training_selected = 0; screen = SCREEN_TRAINING)
    TOUR("fitting", fitting_open(); fitting_return = SCREEN_SHOP; screen = SCREEN_FITTING)
    TOUR("outfit", screen = SCREEN_OUTFIT; outfit_open())
    TOUR("home_bed", home_view_open(HOME_VIEW_BED, 0); screen = SCREEN_HOME)
    TOUR("home_chest", home_view_open(HOME_VIEW_CHEST, 0); screen = SCREEN_HOME)
    TOUR("home_buy", home_view_open(HOME_VIEW_BUY, 0); screen = SCREEN_HOME)
    TOUR("hostel", hostel_selected = 0; screen = SCREEN_HOSTEL)
    TOUR("broker", broker_selected = 0; screen = SCREEN_BROKER)
    TOUR("ascension", screen = SCREEN_ASCENSION)
    TOUR("dev_give", build_give(); screen = SCREEN_DEV_GIVE)
    // Every counter on the station, one of each kind.
    int seen = 0;
    for (int b = 0; b < station_map_building_count(); b++) {
        const Building* bd = station_map_building(b);
        if (bd->kind != BUILDING_SHOP || bd->dest < 0 || bd->dest >= 32 || (seen & (1 << bd->dest))) continue;
        seen |= 1 << bd->dest;
        TOUR(here_name(bd->dest), use_dest(bd->dest, bd->district, b))
    }
    // Talking: whoever is first in the list on this station.
    for (int p = 0; p < people_count(); p++) {
        const Person* who = people_get(p);
        if (!who || who->station != station_map_current()) continue;
        TOUR("talk", open_talk(p))
        break;
    }
    // A fight: you, set down a step or two from the first foe on this station.
    for (int f = 0; f < foe_count(); f++) {
        const Foe* foe = foe_get(f);
        if (!foe->alive || foe->station != station_map_current()) continue;
        int placed = 0;
        for (int d = 2; d <= 4 && !placed; d++)
            for (int k = 0; k < 4 && !placed; k++) {
                int x = foe->x + (k == 0 ? d : k == 1 ? -d : 0), y = foe->y + (k == 2 ? d : k == 3 ? -d : 0);
                if (!station_map_walkable(x, y) || !combat_line_of_sight(foe->x, foe->y, x, y)) continue;
                player.x = x;
                player.y = y;
                placed = 1;
            }
        if (!placed) continue;
        TOUR("fight", if (combat_try_start(player.x, player.y, player.facing)) {
                 screen = SCREEN_FIGHT; fight_view = FIGHT_VIEW_MENU; wait_queued = 0; fight_selected = FIGHT_ACTION; })
        break;
    }
    #undef TOUR
    return 0;
}
