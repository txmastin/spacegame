#include "session.h"
#include "station_mode.h"
#include "rest.h"
#include "ship_wear.h"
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
#include "deck_art.h"
#include "station_map.h"
#include "station.h"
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
#include "deep.h"
#include "fp_view.h"
#include "stock.h"
#include "clock.h"
#include "flight.h"
#include "settings_menu.h"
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
#include "quick.h"
#include "abilities_menu.h"
#include "scrap.h"
#include "home.h"
#include "home_view.h"
#include "barter.h"
#include "journal_view.h"
#include "retro.h"
#include "view.h"
#include "online.h"
#include <math.h>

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
    SCREEN_ABILITIES, // special attacks and psionics, and the quick slots: from the pause menu
    SCREEN_BARTER,    // trading at the outfitter or the armory (barter.c)
    SCREEN_POST,      // the Post Office: your letters and packages
    SCREEN_ASCENSION, // the Center of Ascension and Declination
    SCREEN_BROKER,    // the Commodity Broker: goods on paper, prices wandering
    SCREEN_ORDER,     // an Order hall's teacher: psionic abilities
    SCREEN_TRAINING,  // a mercenary teaching special attacks, from talking
    SCREEN_DEV_GIVE,  // DEBUG: F4, any item or ability, free
    SCREEN_BOARD,     // the contract board: local work
    SCREEN_JOBS,      // the journal: your jobs to tick off, and the diary
    SCREEN_JOIN,      // split screen: which save player 2 brings in
    SCREEN_REFINER,   // an ore trader's refiner: load raw ore, collect refined
    SCREEN_HOSTEL,    // a hostel bed: rent it for the night
    SCREEN_FITTING,   // the hull laid out, parts going on and off (fitting.c)
    SCREEN_ACROSS,    // at a staffed counter: do business, or talk
    SCREEN_HOME,      // a home's chest, its bed, or buying it (home_view.c)
    SCREEN_VERSUS     // versus: which of your ships you take in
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

/* A fight's own controls: fighting, picking who a spell goes to, or eating. */
static FightView fight_view = FIGHT_VIEW_PLAY;
static int fight_food = 0;              // index into what you carry

/* Walking about: blows and spells at nothing, or at a foe who hasn't seen
   you yet (that starts the fight, and yours lands first). */
enum { ACT_NONE, ACT_ATTACK, ACT_SPECIAL, ACT_SPELL };
static int   foot_queued = ACT_NONE;    // pressed mid-step: done when it ends
static int   foot_cast = -1;            // a spell coming together walking about (Ability), or -1
static float foot_cast_left = 0.0f;     //   and how long before it goes
/* The blow goes as the attack is let go: a tap, the ordinary one; held
   this long first, the heavy blow (the sprite shakes once it's charged,
   station_draw), for the weapon's most damage. */
#define HEAVY_CHARGE_SECONDS 0.8f
enum { BLOW_NONE, BLOW_LIGHT, BLOW_HEAVY };
static float charge_held = 0.0f;         // seconds the attack has been held down
static int   charge_pressed = 0;         // ...since a press seen here (not one carried in from a menu)
static Uint32 charge_seen = 0;           // when it was last looked at (a screen away drops it)

// The blow let go this frame, if any.
static int charge_step(const InputState* input, float dt) {
    Uint32 now = SDL_GetTicks();
    if (now - charge_seen > 150) { charge_held = 0.0f; charge_pressed = 0; }
    charge_seen = now;
    if (input->attack || input->clicked) { charge_pressed = 1; charge_held = 0.0f; }
    if (input->attack_held && charge_pressed) {
        charge_held += dt;
        station_draw_set_charged(charge_held >= HEAVY_CHARGE_SECONDS);
        return BLOW_NONE;
    }
    int blow = !charge_pressed ? BLOW_NONE : charge_held >= HEAVY_CHARGE_SECONDS ? BLOW_HEAVY : BLOW_LIGHT;
    charge_held = 0.0f;
    charge_pressed = 0;
    station_draw_set_charged(0);
    return blow;
}
static float foot_ready_in = 0.0f;      // seconds before the next
static int   eat_open = 0;              // walking about: the list of things to eat is up
static int   dial_open = 0, dial_pick = 0;   // the quick-slot dial, held up (input's, kept for drawing)
/* Twin-stick aim: the right stick while it is pushed, else the mouse once
   it has moved (player 1's), else none: the way you face. */
static int    mouse_aims = 0;            // the mouse has moved on foot: it aims
static int    last_mouse_x = -1, last_mouse_y = -1;
static Uint32 mouse_moved_at = 0;        // walking about, facing follows a mouse in use
static int    aim_on = 0;
static float  aim_angle = 0.0f;

/* On foot you see from above, or in first person (fp_view.h), as you
   choose: V or the right stick pressed in, anywhere, walking or fighting.
   In first person you look along fp_yaw, turned by the right stick or the
   mouse, and walk and aim by it. */
#define FP_TURN_SPEED 3.2f      // radians a second, the stick hard over
#define FP_MOUSE_TURN 0.0032f   // radians a pixel
static float  fp_yaw = 0.0f;
static float  fp_pitch = 0.0f;  // radians up; down below 0
#define FP_PITCH_SPEED 2.4f     // radians a second, the stick hard over
#define FP_MOUSE_PITCH 0.0032f  // radians a pixel
static int    fp_map = -1;      // the floor fp_yaw was set for
static int    fp_on = 0;        // first person, by choice (from above to start with)

static const Walker* fp_others = NULL;   // the other players about, as of this frame's drawing
static const Appearance* fp_looks = NULL;
static int fp_other_count = 0;
static int nap_active(void);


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

static const char* tech_refusal(TechCheck c) {
    switch (c) {
        case TECH_UNKNOWN:   return "You don't know that one.";
        case TECH_NOT_NOW:   return "Not yet.";
        case TECH_TIRED:     return "Too tired.";
        case TECH_NO_GUN:    return "That needs a gun in hand.";
        case TECH_NO_TARGET: return "Nobody in front of you.";
        default:             return "";
    }
}

static const char* cast_refusal(CastCheck c, Ability a) {
    static char needs[96];
    switch (c) {
        case CAST_UNSKILLED: {
            char what[64];
            ability_needs(a, what, sizeof(what));
            snprintf(needs, sizeof(needs), "%s needs %s.", ability_def(a)->name, what);
            return needs;
        }
        case CAST_UNKNOWN:   return "You don't know that one.";
        case CAST_USED:      return "Not yet.";
        case CAST_NO_PSI:    return "Not enough psi.";
        case CAST_UNHURT:    return "You're not hurt.";
        default:             return "";
    }
}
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
enum { PAUSE_RESUME, PAUSE_INVENTORY, PAUSE_ABILITIES, PAUSE_JOBS, PAUSE_CHARACTER, PAUSE_FLIGHT, PAUSE_CONTROLS,
       PAUSE_COOP, PAUSE_SAVE, PAUSE_EXIT, PAUSE_OPTION_COUNT };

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
        if (info[s].used && info[s].compatible && s != save_current_slot() && !save_slot_visiting(s))
            join_slots[join_count++] = s;
    join_selected = 0;
}
static int pause_selected = 0;
static int pause_from = 0;   // the screen under the pause menu (a Screen)
static int quit_requested = 0;

static Walker player;
static Uint32 last_tick = 0;

static Screen screen = SCREEN_NONE;

static int first_person(void) { return fp_on && !decorate_mode_is_open() && !home_deco_is_open(); }

// The view turned by this frame's input; on a new floor, the way you face.
static void fp_turn(const InputState* input, float dt) {
    if (input->toggle_view) fp_on = !fp_on;
    if (!first_person()) { fp_map = -1; return; }
    if (station_map_current() != fp_map) {
        fp_map = station_map_current();
        fp_yaw = combat_facing_angle(player.facing);
        fp_pitch = 0.0f;
    }
    if (input->aim_active) fp_pitch -= input->aim_y * FP_PITCH_SPEED * dt;
    fp_pitch -= input->look_dy * FP_MOUSE_PITCH;
    if (fp_pitch > FP_PITCH_MAX) fp_pitch = FP_PITCH_MAX;
    if (fp_pitch < -FP_PITCH_MAX) fp_pitch = -FP_PITCH_MAX;
    if (input->aim_active) fp_yaw += input->aim_x * FP_TURN_SPEED * dt;
    fp_yaw += input->look_dx * FP_MOUSE_TURN;
    fp_yaw = remainderf(fp_yaw, 6.2831853f);
}

// The way held, turned from "ahead, to the side" to the deck's way round.
static void fp_turn_move(float* mx, float* my) {
    if (!first_person()) return;
    float ahead = -*my, side = *mx, c = cosf(fp_yaw), s = sinf(fp_yaw);
    *mx = c * ahead - s * side;
    *my = s * ahead + c * side;
}

int station_mode_wants_mouse(void) {
    return first_person() && (screen == SCREEN_NONE || screen == SCREEN_FIGHT) && !nap_active();
}
static StationDest open_dest = DEST_NONE;
static int open_building = -1;   // the bar whose roster is open

static int board_selected = 0;
static MissionFaction board_tab = MFACTION_DEVELOPMENT;   /* whose office is open */
static int dev_desk = 0;           // the shop screen is Port Development's liaison's list
static int dev_desk_person = -1;   // who: people_development_contact
static int hangar_selected = 0;
static int shipyard_selected = 0;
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
typedef enum { ARRIVE_TRAVEL, ARRIVE_KNOCKED_OUT, ARRIVE_COLLAPSE } ArrivalKind;
static int dropped_tonight = 0;   // fell asleep on your feet (ARRIVE_COLLAPSE), or out cold, this night

static FadePhase   fade = FADE_NONE;
static Uint32      fade_started = 0;
static ArrivalKind arrival_kind;
static TravelOption arrival_travel;           // ARRIVE_TRAVEL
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
// Aboard a ship (see "aboard a ship" below): 0 not; 1 your own ship, docked; 2 a ship out flying.
static int aboard = 0;
static int helm_requested = 0;
/* Who sits where, out flying (main.c says, each frame): the ship's map and
   the chair, -1 the helm or a passenger seat by number. Everyone's, not
   anyone's session: it is how the others are seen in them. */
static int seated_map[SESSION_PLAYERS] = { -1, -1, -1, -1 }, seated_at[SESSION_PLAYERS];
static int helm_taken_by(int map);
void station_mode_set_seated(int who, int map, int chair) {
    if (who < 0 || who >= SESSION_PLAYERS) return;
    seated_map[who] = map;
    seated_at[who] = chair;
}
int station_mode_seated_of(int who, int* chair) {
    *chair = -1;
    if (who < 0 || who >= SESSION_PLAYERS) return -1;
    *chair = seated_at[who];
    return seated_map[who];
}
// Mending a broken panel aboard (ship_wear.h): which, and how far along (0..1).
static int repair_spot = -1;
static float repair_progress = 0.0f;
#define REPAIR_SECONDS 3.0f
static int pad_spot(int* x, int* y, Facing* face);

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
    // Down in the underway: a save puts you back at the door you went in by.
    int dx, dy, dface;
    if (deep_entry_spot(&dx, &dy, &dface)) {
        world.player.foot_x = dx;
        world.player.foot_y = dy;
        world.player.foot_facing = (Facing)dface;
        world.player.foot_valid = 1;
        return;
    }
    // Aboard your ship at its pad: a save puts you back beside her.
    int px, py;
    Facing pface;
    if (aboard == 1 && pad_spot(&px, &py, &pface)) {
        world.player.foot_x = px;
        world.player.foot_y = py;
        world.player.foot_facing = pface;
        world.player.foot_valid = 1;
        return;
    }
    if (aboard) return;   // out flying: nothing of it is kept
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

/* A new character: in their own room on this station, the starter
   quarters, beside the bed if there's floor there (else anywhere inside). */
void station_mode_start_at_home(void) {
    int st = world.player.station;
    for (int i = 0; i < home_count(); i++) {
        const Home* h = home_get(i);
        if (!h->owned || h->station != st) continue;
        const Building* b = station_map_building_in(st, h->building);
        if (!b) continue;
        int fx = -1, fy = -1;
        static const int DX[4] = { 0, 1, -1, 0 }, DY[4] = { 1, 0, 0, -1 };
        for (int y = b->y0 + 1; y < b->y1 && fx < 0; y++)
            for (int x = b->x0 + 1; x < b->x1 && fx < 0; x++) {
                int ax, ay, id = station_map_decor_at(x, y, DECOR_PROP, &ax, &ay);
                if (id <= 0) id = station_map_prop(x, y);
                if (id <= 0 || !home_piece_is_bed(id)) continue;
                for (int k = 0; k < 4 && fx < 0; k++)
                    if (station_map_walkable(x + DX[k], y + DY[k]) &&
                        station_map_building_at(x + DX[k], y + DY[k]) == h->building) { fx = x + DX[k]; fy = y + DY[k]; }
            }
        for (int y = b->y0 + 1; y < b->y1 && fx < 0; y++)
            for (int x = b->x0 + 1; x < b->x1 && fx < 0; x++)
                if (station_map_walkable(x, y)) { fx = x; fy = y; }
        if (fx < 0) continue;
        walker_place(&player, fx, fy, FACE_DOWN);
        remember_position();
        return;
    }
}

void station_mode_reset(void) {
    nap_cancel();
    aboard = 0;
    helm_requested = 0;
    // Back at a port, however you got here: any cave is behind you.
    if (cave_is_inside()) cave_leave();
    deep_drop();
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
    if (dest == DEST_ARMORY || dest == DEST_OUTFITTER || dest == DEST_LOUNGE) {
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
    if (station_map_is_away()) return;
    for (int y = player.y - USABLE_REACH; y <= player.y + USABLE_REACH; y++)
        for (int x = player.x - USABLE_REACH; x <= player.x + USABLE_REACH; x++) {
            int usable = is_trash_bin(x, y) || station_map_refiner_at(x, y) >= 0 || station_map_versus_at(x, y) ||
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
        int hull = chosen && chosen->kind == HANGAR_ROW_HULL, claim = chosen && chosen->kind == HANGAR_ROW_CLAIM;
        HangarAction act = hangar_activate(shipyard_selected);
        if (act != HANGAR_ACTION_HULL && hull) {
            if (ship_fleet_count() >= FLEET_MAX) show_notice("Your fleet is full: %d hulls.", FLEET_MAX);
            else                                 show_notice("Not enough credits.");
        }
        if (claim && act == HANGAR_ACTION_CLAIMED) {
            if (credits_get() < 0)   // nothing else to fly, and short: the yard lent it
                show_notice("The yard lends you the claim. You owe %d cr: what you earn pays it off.", -credits_get());
            else
                show_notice("Claim paid: %d cr. The ship is patched up and waiting in your hangar.", hangar_last_claim_paid());
            save_write();
        } else if (claim) show_notice("Not enough credits for the claim.");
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
        if (action == HANGAR_ACTION_LAUNCH && ship_flight_problem()) {
            show_notice("%s", ship_flight_problem());
            return;
        }
        if (action == HANGAR_ACTION_LAUNCH)
            launch_requested = 1;
        if (action == HANGAR_ACTION_BOARD) {
            station_mode_make_ship();
            station_mode_board_ship(STATION_MAP_SHIP + session_current(), 0);
            return;
        }
        if (action == HANGAR_ACTION_CUSTOMIZE) {
            station_mode_make_ship();
            station_mode_board_ship(STATION_MAP_SHIP + session_current(), 0);
            people_set_editing(1);
            home_deco_open_ship(player.x, player.y);
            return;
        }

        const HangarRow* row = hangar_get_row(hangar_selected);
        if (!row || !row->selectable)
            hangar_selected = hangar_next_selectable(hangar_selected, +1);
    }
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
    fight_view = FIGHT_VIEW_PLAY;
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
    if (settings_menu_is_open()) { settings_menu_update(input); return; }   // its own Esc and B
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
        case PAUSE_INVENTORY: open_inventory();                          break;
        case PAUSE_ABILITIES: screen = SCREEN_ABILITIES; abilities_menu_open(); break;
        case PAUSE_JOBS:   screen = SCREEN_JOBS; journal_open();         break;
        case PAUSE_FLIGHT: flight_next_model();                          break;
        case PAUSE_CONTROLS: settings_menu_open();                       break;
        case PAUSE_COOP:
            if (session_current() != 0 || session_present(1)) {   // stop the world for everyone, or start it again
                pause_both_by = pause_both_by < 0 ? session_current() : -1;
                break;
            }
            if (station_map_is_away()) { show_notice("Back at a port first."); break; }
            if (pause_from == SCREEN_FIGHT) { show_notice("Not in the middle of a fight."); break; }
            open_join();
            if (join_count == 0) { show_notice("No other saves to bring in."); break; }
            screen = SCREEN_JOIN;
            break;
        case PAUSE_SAVE:
            /* Saved now, by hand: the world (and anyone playing here), or
               online as a guest your own character to your own slot. */
            if (pause_from == SCREEN_FIGHT || combat_active()) { show_notice("Not in the middle of a fight."); break; }
            if (save_blocked() == SAVE_BLOCKED_FLYING) { show_notice("Can't save while out flying. Dock first."); break; }
            if (save_blocked() == SAVE_BLOCKED_MATCH)  { show_notice("Can't save during a match."); break; }
            if (save_write()) show_notice(online_guest() ? "Your character is saved." : "Game saved.");
            else show_notice("The save couldn't be written.");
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

/* A spot in this station's medbay to wake up in: beside a medical bed,
   else anywhere in the room. 0 if the station has none. */
static int medbay_spot(int* ox, int* oy) {
    int w = station_map_width(), h = station_map_height(), found = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (station_map_theme(x, y) != THEME_MEDBAY || !station_map_walkable(x, y)) continue;
            if (!found) { *ox = x; *oy = y; found = 1; }
            static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
            for (int k = 0; k < 4; k++) {
                int ax, ay, id = station_map_decor_at(x + DX[k], y + DY[k], DECOR_PROP, &ax, &ay);
                if (id <= 0) id = station_map_prop(x + DX[k], y + DY[k]);
                const PropDef* p = decor_prop(id);
                if (p && (!strcmp(p->name, "med_bed") || !strcmp(p->name, "stretcher"))) { *ox = x; *oy = y; return 1; }
            }
        }
    return found;
}

// The move itself, made while the screen is black.
static int minutes_to_morning(void);
static int ship_bed_at(int x, int y);
static void nap_in_bed_asleep(int bed_x, int bed_y, int back_x, int back_y);

/* Aboard a ship: its bed (the top of it, as drawn), and a floor tile
   beside it to get up onto. 0 if it has none. */
static int bed_aboard(int* bx, int* by, int* ox, int* oy) {
    int w = station_map_width(), h = station_map_height();
    static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, DY[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (!ship_bed_at(x, y)) continue;
            int ax = x, ay = y;
            if (station_map_decor_at(x, y, DECOR_PROP, &ax, &ay) < 0) { ax = x; ay = y; }
            for (int k = 0; k < 8; k++)
                if (station_map_walkable(x + DX[k], y + DY[k])) {
                    *bx = ax; *by = ay; *ox = x + DX[k]; *oy = y + DY[k];
                    return 1;
                }
        }
    return 0;
}

static void arrive(void) {
    if (arrival_kind == ARRIVE_TRAVEL) {
        close_screens();
        station_map_set_current(arrival_travel.station);
        place_at_arrival(arrival_travel.district, arrival_travel.via);
    } else if (arrival_kind == ARRIVE_COLLAPSE) {
        /* Asleep on your feet (rest.h): you wake where you dropped, in the
           morning, lighter in the pocket and worn out. With others playing
           the clock is everyone's: main moves it once all are down. */
        close_screens();
        int bx, by, ox, oy;
        if (station_map_is_ship()) {
            /* Aboard: a ship has a bed. You wake in it, rested, nothing
               lost -- a proper night's sleep (the nap runs the rest). */
            rest_slept();
            world.player.health = stat_health_max();
            if (session_players() < 2) { clock_advance(minutes_to_morning()); people_motion_reset(); }
            regen_from = world.time.minutes;
            if (bed_aboard(&bx, &by, &ox, &oy)) nap_in_bed_asleep(bx, by, ox, oy);
            else show_notice("You wake where you nodded off, rested.");
            save_write();
            return;
        }
        int lost = rest_collapse();
        if (session_players() < 2) { clock_advance(minutes_to_morning()); people_motion_reset(); }
        regen_from = world.time.minutes;
        if (lost > 0) show_notice("You wake where you fell, %d cr lighter. You're worn out till you sleep properly.", lost);
        else          show_notice("You wake where you fell, worn out till you sleep properly.");
    } else if (arrival_kind == ARRIVE_KNOCKED_OUT) {
        // Somebody drags you to the medbay of the nearest port, wherever
        // you went down. Your pockets get lighter on the way, and the day
        // moves on without you.
        int lost = credits_get() > 0 ? credits_get() / 4 : 0;   // nothing to take from a debt
        credits_spend(lost);
        // Split screen: the other plays on, so the clock can't jump for you.
        if (session_players() < 2) clock_advance(6 * 60);
        world.player.health = stat_health_max() / 2;
        if (cave_is_inside()) {   // out in the belt: the port nearest the rock
            int near = station_nearest(world.cave.x, world.cave.y);
            if (near >= 0) world.player.station = near;
        }
        station_mode_reset();
        int mx, my;
        const char* where = "in the hangar";
        if (medbay_spot(&mx, &my)) {
            walker_place(&player, mx, my, FACE_DOWN);
            remember_position();
            where = "in the medbay";
        }
        regen_from = world.time.minutes;
        if (rest_stage() == REST_ASLEEP) dropped_tonight = 1;   // out cold is night enough: not asleep on your feet on top
        if (lost > 0) show_notice("You come to %s, %d cr lighter.", where, lost);
        else          show_notice("You come to %s.", where);
    }
    save_write();
}

// Runs the fade. Returns 1 while it is still going, so nothing else moves.
static int update_fade(void) {
    if (fade == FADE_NONE) return 0;

    Uint32 elapsed = SDL_GetTicks() - fade_started;
    if (fade == FADE_OUT && elapsed >= FADE_OUT_MS) {
        // Asleep on your feet with others playing: dark till the clock reaches morning (main moves it).
        if (arrival_kind == ARRIVE_COLLAPSE && rest_stage() == REST_ASLEEP && session_players() > 1 &&
            !station_map_is_ship()) return 1;   // aboard, the bed's nap waits for morning instead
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
/* A versus challenge goes the same way (SKIP_VERSUS), but one yes is enough,
   from anyone: they are who it is against. Everyone else saying no is a no. */
enum { SKIP_NONE, SKIP_WAIT, SKIP_SLEEP, SKIP_VERSUS };
static int  skip_by = -1, skip_kind = SKIP_NONE, skip_answer = 0;   // answer: 1 yes, -1 no
static int  skip_yes[SESSION_PLAYERS], skip_no_by = -1;   // who has said yes; who said no
static int  skip_no[SESSION_PLAYERS], skip_with = -1;     // versus: who said no, and who took it on
static Uint32 skip_since = 0;
static char skip_what[64];
#define VERSUS_ASK_MS 30000   // a challenge nobody takes up lapses

// Asks the other player; 1 if there is nobody to ask (go ahead now).
static int ask_skip(int kind, const char* what) {
    if (session_players() < 2) return 1;
    skip_by = session_current();
    skip_kind = kind;
    skip_answer = 0;
    memset(skip_yes, 0, sizeof(skip_yes));
    memset(skip_no, 0, sizeof(skip_no));
    skip_no_by = -1;
    skip_with = -1;
    skip_since = SDL_GetTicks();
    snprintf(skip_what, sizeof(skip_what), "%s", what);
    // Online, as a guest: the host puts it to everyone, and says how it went.
    if (online_guest()) online_guest_vote_start(kind, kind == SKIP_VERSUS ? station_versus_ship(skip_by) : 0, what);
    return 0;
}
// The answer to this player's question: 1 yes, -1 no, 0 none yet (or none asked).
static int skip_answered(void) {
    if (skip_by != session_current() || skip_kind == SKIP_VERSUS) return 0;
    int a = skip_answer;
    if (a) { skip_by = -1; skip_kind = SKIP_NONE; skip_answer = 0; }
    return a;
}
static void skip_withdraw(void) {
    if (skip_by == session_current()) {
        skip_by = -1; skip_kind = SKIP_NONE; skip_answer = 0;
        if (online_guest()) online_guest_vote_start(SKIP_NONE, 0, "");
    }
}

int station_skip_asked_by(void) { return skip_answer ? -1 : skip_by; }
const char* station_skip_question(void) { return skip_what; }
// Everyone else has to say yes; one no is enough to stop it.
void station_skip_answer_by(int who, int yes) {
    if (skip_by < 0 || skip_answer || who == skip_by || who < 0 || who >= SESSION_PLAYERS) return;
    if (skip_kind == SKIP_VERSUS) {
        if (yes) { skip_answer = 1; skip_with = who; return; }
        skip_no[who] = 1;
        skip_no_by = who;
        station_skip_recount();
        return;
    }
    if (!yes) { skip_answer = -1; skip_no_by = who; return; }
    skip_yes[who] = 1;
    station_skip_recount();
}
// Anyone still to answer gone (they left): it may be settled now.
void station_skip_recount(void) {
    if (skip_by < 0 || skip_answer) return;
    if (skip_kind == SKIP_VERSUS) {   // a no once nobody is left who might say yes
        for (int w = 0; w < SESSION_PLAYERS; w++)
            if (w != skip_by && session_present(w) && !skip_no[w]) return;
        skip_answer = -1;
        return;
    }
    for (int w = 0; w < SESSION_PLAYERS; w++)
        if (w != skip_by && session_present(w) && !skip_yes[w]) return;
    skip_answer = 1;
}
int station_skip_waiting_on(int who) {
    return skip_by >= 0 && !skip_answer && who != skip_by && session_present(who) && !skip_yes[who] &&
           !(skip_kind == SKIP_VERSUS && skip_no[who]);
}

/* A challenge taken up: the challenger and who took it on, once (main.c
   starts the match). On the host, or alone; a guest's comes here too. */
int station_versus_take(int* a, int* b) {
    if (skip_kind != SKIP_VERSUS || skip_by < 0) return 0;
    if (!skip_answer && SDL_GetTicks() - skip_since > VERSUS_ASK_MS && !online_guest()) {
        skip_answer = -1;
        skip_no_by = -1;
    }
    if (skip_answer != 1 || online_guest()) return 0;
    *a = skip_by;
    *b = skip_with;
    station_skip_drop();
    return 1;
}
int station_versus_asked(void) { return skip_kind == SKIP_VERSUS && skip_by == session_current() && !skip_answer; }
void station_skip_drop(void) { skip_by = -1; skip_kind = SKIP_NONE; skip_answer = 0; }

/* ---- versus: which of your ships you take in ---- */

/* Picked as you challenge, or as you say yes to one. A fleet slot plus one
   (0: none picked, the one you fly); everyone's, not one player's, so the
   host reads them all as the match starts. */
static int versus_ship_of[SESSION_PLAYERS];
static void send_challenge(void);
enum { VS_PICK_SHIP, VS_PICK_UNARMED };
static int vs_pick = VS_PICK_SHIP, vs_answering = 0, vs_cursor = 0, vs_slot = -1;
static int vs_slots[FLEET_MAX], vs_slot_count = 0;

int station_versus_ship(int who) {
    return who >= 0 && who < SESSION_PLAYERS ? versus_ship_of[who] - 1 : -1;
}
void station_versus_set_ship(int who, int slot) {
    if (who >= 0 && who < SESSION_PLAYERS) versus_ship_of[who] = slot >= 0 && slot < FLEET_MAX ? slot + 1 : 0;
}
int station_skip_is_versus(void) { return skip_kind == SKIP_VERSUS; }
int station_mode_versus_picking(int who) { return *(Screen*)session_var_for(who, &screen) == SCREEN_VERSUS; }

// A gun on any hardpoint (the mining laser mines: it is no gun).
static int slot_has_guns(int slot) {
    const Ship* s = &world.ships.fleet[slot];
    for (int i = 0; i < s->hardpoint_count; i++)
        if (s->hardpoint[i].type && s->hardpoint[i].type != MODULE_MINING_LASER) return 1;
    return 0;
}

// Still a question to say yes to (it may have been taken back, or lapsed).
static int vs_still_asked(void) {
    int me = session_current();
    return online_guest() ? online_guest_vote_question() != NULL : station_skip_waiting_on(me);
}

// The ship settled on: the challenge goes out, or the yes.
static void vs_done(void) {
    int me = session_current();
    screen = SCREEN_NONE;
    if (!vs_answering) {
        memset(versus_ship_of, 0, sizeof(versus_ship_of));   // a new match: nobody else has picked yet
        station_versus_set_ship(me, vs_slot);
        send_challenge();
        return;
    }
    if (!vs_still_asked()) { show_notice("The challenge is off."); return; }
    station_versus_set_ship(me, vs_slot);
    if (online_guest()) online_guest_vote_answer_ship(vs_slot);
    else station_skip_answer_by(me, 1);
}

// The ship looked at: fine with guns, else asked first.
static void vs_choose(int slot) {
    vs_slot = slot;
    if (slot_has_guns(slot)) { vs_done(); return; }
    vs_pick = VS_PICK_UNARMED;
    vs_cursor = 0;
    screen = SCREEN_VERSUS;
}

static void versus_pick_open(int answering) {
    vs_answering = answering;
    vs_slot_count = 0;
    vs_cursor = 0;
    for (int i = 0; i < FLEET_MAX; i++) {
        if (world.ships.fleet[i].owned != SHIP_FLYABLE) continue;
        if (i == world.ships.active) vs_cursor = vs_slot_count;
        vs_slots[vs_slot_count++] = i;
    }
    if (!vs_slot_count) { show_notice("You have no ship to fly."); return; }
    if (vs_slot_count == 1) { vs_choose(vs_slots[0]); return; }   // nothing to choose between
    vs_pick = VS_PICK_SHIP;
    screen = SCREEN_VERSUS;
}
void station_mode_versus_accept(void) { versus_pick_open(1); }

static void update_versus_pick(const InputState* input) {
    if (vs_answering && !vs_still_asked()) { screen = SCREEN_NONE; show_notice("The challenge is off."); return; }
    int rows = vs_pick == VS_PICK_SHIP ? vs_slot_count + 1 : 2;   // the ships and Back; Yes and No
    if (input->menu_up)   vs_cursor = (vs_cursor + rows - 1) % rows;
    if (input->menu_down) vs_cursor = (vs_cursor + 1) % rows;
    if (input->menu_jump > 0 && input->menu_jump <= rows) vs_cursor = input->menu_jump - 1;
    if (input->menu_cancel) {
        // Back from the question to the ships (if there was a choice); else out, the challenge still to answer.
        if (vs_pick == VS_PICK_UNARMED && vs_slot_count > 1) { vs_pick = VS_PICK_SHIP; vs_cursor = 0; return; }
        screen = SCREEN_NONE;
        return;
    }
    if (!input->menu_confirm) return;
    if (vs_pick == VS_PICK_SHIP) {
        if (vs_cursor >= vs_slot_count) { screen = SCREEN_NONE; return; }
        vs_choose(vs_slots[vs_cursor]);
        return;
    }
    if (vs_cursor == 0) vs_done();
    else if (vs_slot_count > 1) { vs_pick = VS_PICK_SHIP; vs_cursor = 0; }
    else screen = SCREEN_NONE;
}

static void draw_versus_pick(SDL_Renderer* r, TTF_Font* font) {
    if (vs_pick == VS_PICK_UNARMED) {
        const char* rows[2] = { "Yes", "No" };
        const char* intro[1] = { "No hardpoints installed. Continue?" };
        draw_list_screen(r, font, "VERSUS", intro, 1, rows, 2, vs_cursor, "Esc  back");
        return;
    }
    static char names[FLEET_MAX][96];
    const char* rows[FLEET_MAX + 1];
    for (int k = 0; k < vs_slot_count; k++) {
        int slot = vs_slots[k];
        snprintf(names[k], sizeof(names[k]), "%s%s%s", ship_fleet_name(k),
                 slot == world.ships.active ? "   (flying now)" : "", slot_has_guns(slot) ? "" : "   no guns");
        rows[k] = names[k];
    }
    rows[vs_slot_count] = "Back";
    const char* intro[1] = { vs_answering ? "Which ship do you take into the match?" : "Which ship do you take into the match? The challenge goes out once you pick." };
    draw_list_screen(r, font, "VERSUS", intro, 1, rows, vs_slot_count + 1, vs_cursor, "Esc  back");
}

/* The versus sim: put a match to everyone else playing, or take the
   challenge back. The match itself is main.c's, once someone says yes. */
static void use_versus_sim(void) {
    if (station_versus_asked()) {
        skip_withdraw();
        show_notice("Challenge withdrawn.");
        return;
    }
    if (session_players() < 2) { show_notice("Versus needs someone else playing: nobody to challenge."); return; }
    if (skip_by >= 0) { show_notice("Someone is waiting on an answer already."); return; }
    versus_pick_open(0);   // which ship first; the challenge goes out once it is picked
}

// Your ship picked: the challenge out with it.
static void send_challenge(void) {
    if (skip_by >= 0) { show_notice("Someone is waiting on an answer already."); return; }
    char line[64];
    snprintf(line, sizeof(line), "%.20s " VERSUS_QUESTION_MARK ", first to 3.", world.player.name);
    ask_skip(SKIP_VERSUS, line);
    show_notice("Challenge sent. Waiting for an answer...");
}

// A challenge of yours turned down (or let lapse): said, and put away.
static void versus_declined(void) {
    if (skip_kind != SKIP_VERSUS || skip_by != session_current() || skip_answer >= 0) return;
    if (skip_no_by >= 0 && session_players() == 2) show_notice("Player %d would rather not.", online_player_number(skip_no_by));
    else show_notice("Nobody's up for a match right now.");
    station_skip_drop();
}

/* Online, on the host: an online guest asks to sleep or wait (their session
   current), and it is put to everyone here. On a yes the clock moves here;
   their game is told the answer (station_mode_remote_vote) and goes on with
   its own night or wait. */
static int remote_kind[SESSION_PLAYERS], remote_minutes[SESSION_PLAYERS], remote_settled[SESSION_PLAYERS];
void station_mode_remote_ask(int kind, int minutes, const char* what) {
    int me = session_current();
    (void)what;
    if (kind == SKIP_NONE) {   // they got up again
        skip_withdraw();
        remote_kind[me] = 0;
        return;
    }
    if (kind != SKIP_WAIT && kind != SKIP_SLEEP && kind != SKIP_VERSUS) return;
    char line[64];
    if (kind == SKIP_VERSUS) {
        snprintf(line, sizeof(line), "%.20s " VERSUS_QUESTION_MARK ", first to 3.", world.player.name);
        memset(versus_ship_of, 0, sizeof(versus_ship_of));   // a new match: nobody else has picked yet
        station_versus_set_ship(me, minutes);                 // theirs came with it
    }
    else if (kind == SKIP_SLEEP) snprintf(line, sizeof(line), "%s wants to sleep till morning.", world.player.name);
    else snprintf(line, sizeof(line), "%s wants to wait %dh %02dm.", world.player.name, minutes / 60, minutes % 60);
    remote_kind[me] = kind;
    remote_minutes[me] = minutes < 0 ? 0 : minutes > MINUTES_PER_DAY ? MINUTES_PER_DAY : minutes;
    remote_settled[me] = ask_skip(kind, line);   // nobody else to ask: yes now
}
int station_mode_remote_vote(void) {
    int me = session_current();
    if (!remote_kind[me]) return 0;
    if (remote_kind[me] == SKIP_VERSUS) {
        // A yes starts the match (main.c, station_versus_take): only a no goes back.
        int no = remote_settled[me];   // nobody to ask
        if (skip_kind == SKIP_VERSUS && skip_by == me) {
            if (skip_answer >= 0) return 0;
            station_skip_drop();
            no = 1;
        }
        remote_kind[me] = remote_settled[me] = 0;   // else taken up, or taken back
        return no ? -1 : 0;
    }
    int a = remote_settled[me] ? 1 : skip_answered();
    if (!a) return 0;
    if (a > 0) {
        clock_advance(remote_kind[me] == SKIP_SLEEP ? minutes_to_morning() : remote_minutes[me]);
        people_motion_reset();
    }
    remote_kind[me] = remote_settled[me] = 0;
    return a;
}

// Online, as a guest: the host's answer to the question this player put.
void station_mode_vote_result(int answer) {
    if (skip_by < 0 || skip_answer) return;
    skip_answer = answer > 0 ? 1 : -1;
    if (answer <= 0) skip_no_by = skip_kind == SKIP_VERSUS ? -1 : 1;   // a challenge: whoever, all of them
}

static const InputState* nap_input;   // this frame's, for getting up while asking
#define NAP_IN_MS     450
#define NAP_DARK_MS   1100
#define NAP_DREAM_MS  2600
#define NAP_LIGHT_MS  1200
#define NAP_OUT_MS    450

static NapPhase nap = NAP_NONE;
static Uint32   nap_started = 0;
static int      nap_bed_x, nap_bed_y;
static int      nap_camp = 0;      // bedded down on a camp kit, not in a bed: it is used up by morning
static int      nap_forced = 0;    // two in the morning came while lying there: asleep now, nobody asked

static int nap_active(void) { return nap != NAP_NONE; }

static void nap_cancel(void) {
    nap = NAP_NONE;
    nap_camp = nap_forced = 0;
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
    player.free = 0;
    player.from_x = player.x;
    player.from_y = player.y;
    player.x = ax;
    player.y = ay;
    player.progress = 0.0f;
    player.moving = 1;
    nap_camp = nap_forced = 0;
    nap_phase(NAP_IN);
}

/* Put to bed asleep (fallen asleep aboard: ARRIVE_COLLAPSE): in it, dark,
   dreaming till the morning, then up beside it as from any night's sleep. */
static void nap_in_bed_asleep(int bed_x, int bed_y, int back_x, int back_y) {
    nap_bed_x = bed_x; nap_bed_y = bed_y;
    nap_back_x = back_x; nap_back_y = back_y;
    nap_face = FACE_DOWN;
    walker_place(&player, bed_x, bed_y, FACE_DOWN);
    station_draw_player_in_bed(1);
    nap_camp = 0;
    nap_forced = 1;
    nap_phase(NAP_DREAM);
}

// A camp kit: down where you stand, for the night.
static void camp_here(void) {
    nap_bed_x = nap_back_x = player.x;
    nap_bed_y = nap_back_y = player.y;
    nap_face = player.facing;
    player.free = 0;
    player.from_x = player.x;
    player.from_y = player.y;
    player.progress = 0.0f;
    player.moving = 0;
    nap_forced = 0;
    nap_camp = 1;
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
                station_draw_player_in_bed(nap_camp ? 2 : 1);   // a camp kit: a bedroll on the floor
                char what[64];
                snprintf(what, sizeof(what), "Player %d wants to sleep till morning.", online_player_number(session_current()));
                // Past two with others playing: asleep at once, everyone's night (main moves the clock).
                if (rest_stage() == REST_ASLEEP && session_players() > 1) { nap_forced = 1; nap_phase(NAP_DARK); }
                else nap_phase(ask_skip(SKIP_SLEEP, what) ? NAP_DARK : NAP_ASKING);
            }
            break;
        case NAP_ASKING: {   // lying there, the clock running, till the other says
            int answer = skip_answered();
            if (answer > 0) { nap_phase(NAP_DARK); break; }
            if (answer < 0 || (nap_input && nap_input->menu_cancel)) {
                skip_withdraw();
                if (answer < 0) show_notice("Player %d isn't ready to sleep.", online_player_number(skip_no_by));
                nap_phase(NAP_LIGHT);
                nap_started = SDL_GetTicks() - NAP_LIGHT_MS;   // up at once: it never got dark
            }
            break;
        }
        case NAP_DARK:
            if (elapsed >= NAP_DARK_MS) {
                // The night itself, while it's dark (unless it's everyone's, past two: main's).
                if (!(nap_forced && session_players() > 1)) clock_advance(minutes_to_morning());
                world.player.health = stat_health_max();
                rest_slept();   // slept properly: no longer worn out
                if (nap_camp) bag_remove(BAG_KIT, KIT_CAMP, GRADE_STANDARD, 1);
                people_motion_reset();
                nap_phase(NAP_DREAM);
            }
            break;
        case NAP_DREAM:
            if (elapsed >= NAP_DREAM_MS && rest_stage() != REST_ASLEEP) nap_phase(NAP_LIGHT);   // the night's over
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
                if (nap_camp) show_notice("You sleep rough, but well enough. The camp kit is spent.");
                else show_notice("You sleep until morning and wake rested.");
                nap_camp = nap_forced = 0;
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
    if (combat_active() || online_guest()) return;   // the host's to spring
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

/* The way you hold, any way at all: the stick's tilt past a small dead zone
   (scaled so a slight push is a slow walk), or the keys, or the D-pad, which
   wins while held. Up to 1 long. */
static void walk_direction(const InputState* input, float* mx, float* my) {
    const float deadzone = 0.22f;
    *mx = *my = 0.0f;
    if (input->dpad_x || input->dpad_y) {
        *mx = (float)input->dpad_x; *my = (float)input->dpad_y;
    } else {
        float x = input->move_x, y = input->move_y, len = sqrtf(x * x + y * y);
        if (len < deadzone) return;
        float k = (len > 1.0f ? 1.0f : (len - deadzone) / (1.0f - deadzone)) / len;
        // Keys give full tilt at once.
        if (fabsf(x) == 1.0f || fabsf(y) == 1.0f) k = 1.0f / len;
        *mx = x * k; *my = y * k;
    }
    float len = sqrtf(*mx * *mx + *my * *my);
    if (len > 1.0f) { *mx /= len; *my /= len; }
}

// Where you are exactly, in tiles.
static void player_spot(float* x, float* y) { walker_position(&player, x, y); }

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

/* The ways through on this map (station_map.h portals): a district's closed
   door into the underway, and on its floors the doors, hatches and pads.
   What facing one says, and going through it. */
static const StationPortal* portal_ahead(int fx, int fy) {
    int i = station_map_portal_at(fx, fy);
    return i >= 0 ? station_map_portal_in(station_map_current(), i) : NULL;
}

static void describe_portal(const StationPortal* p, char* out, size_t size) {
    int west, east;
    switch (p->kind) {
        case PORTAL_GATE:
            station_map_passage_ends_in(station_map_current(), p->passage, &west, &east);
            snprintf(out, size, "Into the %s, toward %s", station_map_passage_name_in(station_map_current(), p->passage),
                     geo_district(p->side == 0 ? east : west)->name);
            return;
        case PORTAL_EXIT: {
            int st = deep_station_of_map(station_map_current());
            station_map_passage_ends_in(st, deep_passage(), &west, &east);
            snprintf(out, size, "Out to %s", geo_district(p->side == 0 ? west : east)->name);
            return;
        }
        case PORTAL_UP:       snprintf(out, size, "Climb up to level %d", deep_floor() - 1); return;
        case PORTAL_HATCH:    snprintf(out, size, "Down the hatch to level %d", deep_floor() + 1); return;
        case PORTAL_TELEPORT: snprintf(out, size, "Teleporter back to level 1"); return;
        case PORTAL_HELM:
            if (helm_taken_by(station_map_current()) >= 0)
                snprintf(out, size, "Player %d has the helm", online_player_number(helm_taken_by(station_map_current())));
            else if (station_map_current() != STATION_MAP_SHIP + session_current())
                snprintf(out, size, "Take the helm of player %d's ship", online_player_number(station_map_current() - STATION_MAP_SHIP));
            else snprintf(out, size, aboard == 2 ? "Take the helm" : "Take the helm and launch");
            return;
        case PORTAL_SEAT:
            if (station_map_current() != STATION_MAP_SHIP + session_current() || aboard == 2) snprintf(out, size, "Sit down (passenger)");
            else snprintf(out, size, "Passenger seat");
            return;
        case PORTAL_AIRLOCK:  snprintf(out, size, aboard == 2 ? "Airlock (sealed in flight)" : "Out to the hangar"); return;
    }
}

static void arrive_through(int x, int y, int face, const char* where) {
    close_screens();
    nap_cancel();
    on_deck = 1;
    foot_queued = ACT_NONE;
    walker_place(&player, x, y, (Facing)face);
    remember_position();
    last_tick = SDL_GetTicks();
    if (where && where[0]) show_notice("%s", where);
}

/* Online, a guest: a way down the host is still opening (deep.c asks it),
   tried again till it is open. */
static const StationPortal* portal_waiting = NULL;
static Uint32 portal_until = 0, portal_tried = 0;

static void take_helm(void);
static void leave_by_airlock(void);
static void use_portal(const StationPortal* p) {
    int x, y, face;
    char why[96] = "", where[96] = "";
    switch (p->kind) {
        case PORTAL_GATE:
            if (!deep_enter(station_map_current(), p->passage, p->side, &x, &y, &face, why, sizeof(why))) {
                if (why[0]) show_notice("%s", why);
                if (deep_asking()) portal_waiting = p;
                return;
            }
            break;
        case PORTAL_EXIT:
            if (!deep_leave(p->side, &x, &y, &face)) return;
            arrive_through(x, y, face, station_map_area_name(x, y));
            return;
        case PORTAL_UP:
            if (!deep_up(&x, &y, &face)) return;
            break;
        case PORTAL_HATCH:
            if (!deep_down(&x, &y, &face, why, sizeof(why))) {
                if (why[0]) show_notice("%s", why);
                if (deep_asking()) portal_waiting = p;
                return;
            }
            break;
        case PORTAL_TELEPORT:
            if (!deep_teleport(&x, &y, &face)) return;
            break;
        case PORTAL_HELM:
            take_helm();
            return;
        case PORTAL_SEAT:
            // Someone else's ship, out there: sit, and ride along looking out ahead (main.c).
            if (station_map_current() != STATION_MAP_SHIP + session_current()) {
                if (aboard == 2) helm_requested = 1;
                else show_notice("Sit tight: you go along when they launch.");
                return;
            }
            // Your own, out there: sit and look out ahead, nobody at the helm (main.c).
            if (aboard == 2) { helm_requested = 3; return; }
            show_notice("A seat for a passenger. Yours is at the helm.");
            return;
        case PORTAL_AIRLOCK:
            leave_by_airlock();
            return;
    }
    deep_describe(where, sizeof(where));
    arrive_through(x, y, face, where);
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

/* Another player's ship, boarded at its pad: main.c takes you in (it is
   made in their session). Aboard it docked, you go along when they launch.
   0 none, else their seat + 1. */
static int board_requested = 0;
int station_take_board_request(void) { int b = board_requested - 1; board_requested = 0; return b; }

// Aboard the other player's ship as it launches: off the deck, nothing open.
void station_mode_board_other(void) {
    close_screens();
    nap_cancel();
    board_requested = 0;
    on_deck = 0;
    launch_requested = 0;
}

// Aboard someone's ship docked, as it launches: in flight now, the airlock sealed.
void station_mode_now_in_flight(void) { if (aboard) aboard = 2; }

/* ---- aboard a ship ----

   Your own ship's inside (station_map.h), boarded from the hangar, or got up
   into from the helm while she flies on (main.c keeps her flying); or the
   ship of whoever you ride with. Its pilot's chair flies her; its airlock,
   docked, is the way back out to the pad. */

int station_mode_aboard(void) { return aboard; }
int station_take_helm_request(void) { int r = helm_requested; helm_requested = 0; return r; }

// Your ship's inside, made afresh (it is always the same for the same hull).
void station_mode_make_ship(void) {
    const Ship* sh = ship_get();
    unsigned seed = sh ? (unsigned)sh->ship_class * 7919u + (unsigned)sh->style * 104729u : 1u;
    seed += (unsigned)(ship_fleet_active() + 1) * 31u;
    int hit = ship_class_def(sh ? sh->ship_class : SHIP_CLASS_SCOUT)->hit_size;   // the class's own art size
    int map = STATION_MAP_SHIP + session_current();
    station_map_generate_ship(map, hit, seed);
    // As every new one of the hull starts, if decorate mode has furnished it (its helm too)...
    station_map_ship_layout_load(map, ship_class_def(sh ? sh->ship_class : SHIP_CLASS_SCOUT)->name);
    // ...then as you left her, if she is the hull it was done in.
    int slot = world.ships.active;
    if (sh && slot >= 0 && slot < FLEET_MAX) {
        const ShipDecor* d = &world.ship_decor.ship[slot];
        if (d->hull == sh->ship_class + 1 && d->style == sh->style && d->count > 0)
            station_map_ship_write(map, d->pieces, d->count > SHIP_DECOR_PIECES ? SHIP_DECOR_PIECES : d->count);
    }
    // An Ore Refiner fitted: its machine aboard, spinning while there is raw ore in the hold (deck_art.c).
    if (ship_is_owned() && ship_aux_level(AUX_REFINER) > 0) station_map_ship_add_piece(map, "refiner");
    else station_map_ship_remove_piece(map, "refiner");
}

void station_mode_dev_ship(int ship_class) {
    static int from_map = -1;
    static Walker was;
    if (ship_class < 0) {
        if (from_map >= 0) { station_map_set_current(from_map); player = was; }
        from_map = -1;
        return;
    }
    if (from_map < 0) { from_map = station_map_current(); was = player; }
    const ShipClassDef* def = ship_class_def((ShipClass)ship_class);
    station_map_generate_ship(STATION_MAP_DEV_SHIP, def->hit_size, (unsigned)ship_class * 7919u + 1u);
    station_map_ship_layout_load(STATION_MAP_DEV_SHIP, def->name);
    station_map_set_current(STATION_MAP_DEV_SHIP);
    // Stood at the airlock, out of the way.
    const StationPortal* p = station_map_find_portal(STATION_MAP_DEV_SHIP, PORTAL_AIRLOCK, -1, -1);
    walker_place(&player, p ? p->front_x : 2, p ? p->front_y : 2, FACE_RIGHT);
}

void station_mode_board_ship(int map, int in_flight) {
    close_screens();
    nap_cancel();
    if (cave_is_inside() && !in_flight) cave_leave();
    station_map_set_current(map);
    on_deck = 1;
    foot_queued = ACT_NONE;
    aboard = in_flight ? 2 : 1;
    launch_requested = helm_requested = 0;
    // Up from the helm, or a passenger from their seat; docked, in at the airlock.
    int mine = map == STATION_MAP_SHIP + session_current();
    // in_flight 2: up from a passenger's seat in your own.
    const StationPortal* p = station_map_find_portal(map, !in_flight ? PORTAL_AIRLOCK : mine && in_flight != 2 ? PORTAL_HELM : PORTAL_SEAT, -1, -1);
    if (!p && in_flight) p = station_map_find_portal(map, PORTAL_HELM, -1, -1);
    int x = 2, y = 2;
    Facing face = FACE_DOWN;
    if (p) { x = p->front_x; y = p->front_y; face = in_flight ? FACE_DOWN : FACE_RIGHT; }
    walker_place(&player, x, y, face);
    if (!in_flight) remember_position();
    last_tick = SDL_GetTicks();
    if (in_flight && map != STATION_MAP_SHIP + session_current()) show_notice("Up from your seat, to walk about the ship.");
}

// Where you step off by your ship's pad, on the station: what a save keeps while you are aboard her docked.
static int pad_spot(int* x, int* y, Facing* face) {
    int was = station_map_current(), ok = 0;
    int whose = was >= STATION_MAP_SHIP && was < STATION_MAP_SHIP + STATION_MAP_SHIPS ? was - STATION_MAP_SHIP : session_current();
    station_map_set_current(world.player.station);
    int berth = whose == session_current() ? bay_berth_of_fleet(ship_fleet_active()) : bay_berth_of_player(whose);
    if (berth >= 0) {
        int toward;
        station_map_berth_front(berth, x, y, &toward);
        *face = toward < 0 ? FACE_UP : FACE_DOWN;
        ok = station_map_walkable(*x, *y);
    }
    station_map_set_current(was);
    return ok;
}

// Someone else is at this map's helm (seat number, or -1 if nobody).
static int helm_taken_by(int map) {
    for (int who = 0; who < SESSION_PLAYERS; who++)
        if (who != session_current() && seated_map[who] == map && seated_at[who] < 0) return who;
    return -1;
}

static void take_helm(void) {
    int map = station_map_current(), by = helm_taken_by(map);
    if (aboard == 2 && by >= 0) { show_notice("Player %d has the helm.", online_player_number(by)); return; }
    if (map != STATION_MAP_SHIP + session_current()) {
        if (aboard == 2) helm_requested = 2;   // main.c: flying their ship for them
        else show_notice("Their ship: they take it out. You go along if you're aboard when they do.");
        return;
    }
    if (aboard == 2) { helm_requested = 1; return; }   // main.c: back to flying
    if (ship_flight_problem()) { show_notice("%s", ship_flight_problem()); return; }
    aboard = 0;
    launch_requested = 1;
}

static void leave_by_airlock(void) {
    if (aboard == 2) { show_notice("Nothing out there but vacuum. Take the helm to fly."); return; }
    int x, y;
    Facing face;
    int ok = pad_spot(&x, &y, &face);
    aboard = 0;
    station_map_set_current(world.player.station);
    if (ok) {
        walker_place(&player, x, y, face);
        remember_position();
    } else {
        place_at_arrival(geo_port_district(world.player.station), DEST_HANGAR);
    }
    last_tick = SDL_GetTicks();
}

// A bed or a bunk aboard, at (x, y): somewhere to sleep.
static int ship_bed_at(int x, int y) {
    if (!station_map_is_ship()) return 0;
    int ax, ay, id = station_map_decor_at(x, y, DECOR_PROP, &ax, &ay);
    if (id <= 0) id = station_map_prop(x, y);
    const PropDef* p = decor_prop(id);
    return p && (!strncmp(p->name, "bed_", 4) || !strncmp(p->name, "bunk", 4) || !strcmp(p->name, "med_bed"));
}

static void interact_ahead(void) {
    int fx, fy;
    piece_ahead(&fx, &fy);

    if (facing_cave_exit(fx, fy)) {
        launch_requested = 1;   // back aboard, and off
        return;
    }

    const StationPortal* portal = portal_ahead(fx, fy);
    if (portal) {
        use_portal(portal);
        return;
    }

    if (ship_bed_at(fx, fy)) {
        sleep_until_morning();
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
        } else if (ship.kind == BERTH_CREW && ship.active) {
            board_requested = ship.owner + 1;   // main.c: in, in their session's ship
        } else if (ship.kind == BERTH_CREW) {
            show_notice("%s: not the one they fly.", ship.label);
        } else if (ship.kind == BERTH_VISITOR) {
            show_notice("%s. Not yours.", ship.label);
        }
        return;
    }

    if (station_map_versus_at(fx, fy)) {
        use_versus_sim();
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

    // The fallen: what they had on them.
    int body = loot_body_at(fx, fy);
    if (body < 0) body = loot_body_at(player.x, player.y);
    if (body >= 0) {
        char found[200];
        if (loot_search_body(body, found, sizeof(found)) > 0) save_write();
        show_notice("%s", found);
        return;
    }

    // A stocked container: salvage, if nobody's been through it lately.
    int pile = scrap_facing(fx, fy);
    if (pile >= 0) {
        char found[256];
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

static int act_on_foot(const InputState* input, float dt);

/* A broken panel ahead, aboard a ship: hold interact at it and the bar fills
   till it is mended; let go and it starts again. 1 while you are at it. */
static int repair_step(const InputState* input, float dt) {
    int fx, fy, spot = -1, seat = station_map_current() - STATION_MAP_SHIP;
    if (station_map_is_ship()) {
        piece_ahead(&fx, &fy);
        spot = ship_wear_spot_at(seat, fx, fy);
    }
    if (spot < 0 || !input->interact_held) {
        repair_spot = -1;
        repair_progress = 0.0f;
        return 0;
    }
    if (spot != repair_spot) { repair_spot = spot; repair_progress = 0.0f; }
    repair_progress += dt / REPAIR_SECONDS;
    if (repair_progress < 1.0f) return 1;
    ShipSystem sys[SHIP_WEAR_SPOTS];
    int xs[SHIP_WEAR_SPOTS], ys[SHIP_WEAR_SPOTS];
    ship_wear_spots(seat, xs, ys, NULL, sys, SHIP_WEAR_SPOTS);
    ship_wear_repair(seat, spot);
    if (online_guest()) online_guest_repair(seat, spot);   // out flying, the host keeps the hull: told too
    repair_spot = -1;
    repair_progress = 0.0f;
    char what[32];
    snprintf(what, sizeof(what), "%s", ship_wear_system_name(sys[spot]));
    what[0] = (char)toupper((unsigned char)what[0]);
    show_notice("%s back online.", what);
    return 1;
}

int station_mode_repairing(int* x, int* y, float* progress) {
    if (repair_spot < 0) return 0;
    int xs[SHIP_WEAR_SPOTS], ys[SHIP_WEAR_SPOTS];
    int n = ship_wear_spots(station_map_current() - STATION_MAP_SHIP, xs, ys, NULL, NULL, SHIP_WEAR_SPOTS);
    if (repair_spot >= n) return 0;
    *x = xs[repair_spot]; *y = ys[repair_spot]; *progress = repair_progress;
    return 1;
}

static void update_walking(const InputState* input, float dt) {
    if (portal_waiting) {
        Uint32 now = SDL_GetTicks();
        if (!portal_until) portal_until = now + 4000;
        if (now > portal_until) {
            show_notice("Sealed from the other side. Someone's down another way.");
            portal_waiting = NULL;
            portal_until = 0;
        } else if (now - portal_tried >= 150) {
            portal_tried = now;
            const StationPortal* p = portal_waiting;
            portal_waiting = NULL;
            use_portal(p);
            if (!portal_waiting) portal_until = 0;   // through, or refused outright
        }
        if (portal_waiting) return;   // standing at it while it opens
    }
    fp_turn(input, dt);
    if (first_person()) player.facing = combat_facing_of_angle(fp_yaw);
    if (repair_step(input, dt)) return;
    if (input->interact || input->menu_confirm) {
        interact_ahead();
        return;
    }
    if (act_on_foot(input, dt)) return;

    float mx, my;
    walk_direction(input, &mx, &my);
    fp_turn_move(&mx, &my);
    int was_x = player.x, was_y = player.y;
    /* Your Move (gear.h: what you carry, your armor, your gear) sets your
       pace, here as in a fight: the same speed either way. */
    // Out of a fight, running costs nothing: fatigue is for fighting (update_fight).
    int run = input->sprint;
    float pace = (run ? WALKER_SPRINT_SPEED : WALKER_SPEED) * (float)gear_move_range() / 3.0f;
    walker_glide(&player, mx, my, pace, dt, station_map_walkable);
    if (first_person()) player.facing = combat_facing_of_angle(fp_yaw);
    /* You face where you aim while you are aiming: the stick pushed, or the
       mouse lately moved. Otherwise the way you walk (and so what E uses). */
    if (aim_on && (input->aim_active || SDL_GetTicks() - mouse_moved_at < 1200u))
        player.facing = combat_facing_of_angle(aim_angle);
    remember_position();

    // Running trains athletics, a little.
    if (run && (player.x != was_x || player.y != was_y) && ++sprint_steps >= 25) {
        sprint_steps = 0;
        skill_use(SKILL_ATHLETICS);
    }

    // Something hostile noticing you starts a fight right where you are.
    float px, py;
    player_spot(&px, &py);
    if (!online_guest() && combat_try_start(px, py, player.facing)) {
        screen = SCREEN_FIGHT;
        fight_view = FIGHT_VIEW_PLAY;
        foot_queued = ACT_NONE;
        foot_cast = -1;   // broken off: you are set upon
    }
}

/* ---- fights ---- */

static void sync_walker_to_fight(void) {
    const Fighter* you = combat_fighter(0);
    if (!you) return;
    walker_set_free(&player, you->px, you->py);
    player.moving = you->walking;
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
        won += loot_take_back();   // they get up again, with their things, and pay up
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
                show_notice("%s", job_ready_line());
            else if (won > 0) show_notice("The fight is over. +%d cr", won);
            else              show_notice("The fight is over.");
            if (won > 0) {
                credits_add(won);
                // What they had on them, in a little shower over your head.
                for (int i = 0; i < 4; i++)
                    vfx_spawn(VFX_DECK, VFX_COIN_PICKUP, player.x + 0.5f + (i - 1.5f) * 0.25f,
                              player.y - 0.2f - (i % 2) * 0.2f, 0.0f, 1.0f, (Uint32)i * 90u);
            }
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

/* ---- aiming ---- */

// Reads this frame's aim into aim_on and aim_angle.
static void read_aim(const InputState* input) {
    aim_on = 0;
    if (first_person()) { aim_on = 1; aim_angle = fp_yaw; return; }   // where you look
    if (input->aim_active) {
        mouse_aims = 0;
        aim_on = 1;
        aim_angle = atan2f(input->aim_y, input->aim_x);
        return;
    }
    if (session_current() != 0) return;   // the mouse is player 1's
    if (input->mouse_x != last_mouse_x || input->mouse_y != last_mouse_y) {
        if (last_mouse_x >= 0) { mouse_aims = 1; mouse_moved_at = SDL_GetTicks(); }
        last_mouse_x = input->mouse_x;
        last_mouse_y = input->mouse_y;
    }
    if (!mouse_aims) return;
    // The pointer, in this view's own terms.
    int mx = input->mouse_x, my = input->mouse_y;
    SDL_Rect area;
    if (view_merged()) {}   // one view over the whole window: the pointer as it is
    else if (view_frame_area(0, &area) && area.w > 0 && area.h > 0) {
        mx = (mx - area.x) * VIEW_WIDTH / area.w;
        my = (my - area.y) * VIEW_HEIGHT / area.h;
    }
    float px, py;
    walker_position(&player, &px, &py);
    int sx, sy;
    station_draw_tile_to_screen(px, py, &sx, &sy);
    float dx = mx - (sx + TILE_SCREEN * 0.5f), dy = my - (sy + TILE_SCREEN * 0.35f);
    if (dx * dx + dy * dy < 9.0f) return;   // right on top of you: the way you face
    aim_on = 1;
    aim_angle = atan2f(dy, dx);
}

// The angle a blow or a spell goes at: the aim, else the way you face.
static float aim_now(void) { return aim_on ? aim_angle : combat_facing_angle(player.facing); }

/* ---- blows and spells walking about ---- */

/* Online, a guest's game: what the fight is opened with, for the host to do
   once it has started it (fight_with). */
static int opener_kind = 0, opener_arg = 0;
static void open_with(int kind, int arg) { opener_kind = kind; opener_arg = arg; }

static void fight_with(int foe) {
    float px, py;
    player_spot(&px, &py);
    if (online_guest()) {   // the host's to run: it starts it, with what you opened with
        combat_ask_start(foe, px, py, player.facing, opener_kind, opener_arg);
        opener_kind = 0;
        foot_ready_in = 0.3f;
        return;
    }
    if (!combat_start_with(foe, px, py, player.facing)) return;
    screen = SCREEN_FIGHT;
    fight_view = FIGHT_VIEW_PLAY;
    foot_queued = ACT_NONE;
    combat_player_aim(aim_on, aim_angle);
}

// The spell ready, out of a fight: at the first foe down the line (that
// starts the fight), else at nothing, or on yourself.
/* It comes together in your hands first, walking or not (as in a fight),
   and goes when it is ready: cast_on_foot_now, the way you face by then. */
static void cast_on_foot_now(Ability a);
static void cast_on_foot(Ability a) {
    int cost = ability_cost(a);
    float px, py;
    player_spot(&px, &py);
    if (foot_cast >= 0) return;
    if (!ability_skilled(a)) { show_notice("%s", cast_refusal(CAST_UNSKILLED, a)); return; }
    if ((a == ABILITY_MEND || a == ABILITY_RESTORE || a == ABILITY_REGENERATE) && world.player.health >= stat_health_max()) {
        show_notice("You're not hurt.");
        return;
    }
    if (a == ABILITY_WARD) { show_notice("Nothing to ward off out here."); return; }
    if (combat_player_psi() < cost) { show_notice("Not enough psi."); return; }
    if (!ability_winds_up(a)) {
        // No wind-up: it goes now.
        foot_ready_in = 0.2f;
        cast_on_foot_now(a);
        return;
    }
    foot_cast = a;
    foot_cast_left = COMBAT_CAST_SECONDS;
    foot_ready_in = COMBAT_CAST_SECONDS + 0.2f;
    fight_draw_free_charge(a, px, py);
}

static void cast_on_foot_now(Ability a) {
    const AbilityDef* d = ability_def(a);
    int cost = ability_cost(a);
    float ang = aim_now(), px, py;
    player_spot(&px, &py);
    if (combat_player_psi() < cost) { show_notice("Not enough psi."); return; }
    // At someone, or fire round you with someone close: the fight starts with it.
    int round_you = a == ABILITY_FIRE_NOVA || a == ABILITY_FROST_NOVA || a == ABILITY_THUNDERCLAP;
    int ahead = a == ABILITY_TIDAL_WAVE ? 5 : a == ABILITY_GALE ? 4 : 0;
    int foe = d->aim == AIM_FOE ? combat_foe_in_line(COMBAT_FLY_RANGE, px, py, ang)
            : round_you ? combat_foe_near(px, py, 2.2f)
            : ahead ? combat_foe_in_line(ahead, px, py, ang) : -1;
    if (foe >= 0) {
        open_with(COMBAT_ASK_CAST_NOW, a);
        fight_with(foe);
        if (screen == SCREEN_FIGHT && combat_can_cast(a) == CAST_OK) combat_player_cast_now(a);
        return;
    }
    combat_spend_psi(cost);
    if (d->aim == AIM_SELF) {
        // Walking about there's no hurry: Regenerate's healing all comes now.
        if (a == ABILITY_MEND || a == ABILITY_RESTORE || a == ABILITY_REGENERATE) {
            int heal = ability_roll(a), max = stat_health_max();
            if (heal > max - world.player.health) heal = max - world.player.health;
            world.player.health += heal;
            show_notice("%s: +%d health", d->name, heal);
        } else if (a == ABILITY_CLEANSE) {
            show_notice("%s: +%d fatigue", d->name, combat_gain_fatigue(ability_roll(a)));
        }
        fight_draw_free_cast(a, px, py, px, py);
        return;
    }
    if (ahead) {
        // Nobody there: it goes all the same.
        fight_draw_free_cast(a, px, py, px + cosf(ang) * (float)ahead, py + sinf(ang) * (float)ahead);
        return;
    }
    if (d->aim == AIM_WAY) {
        // Blink: out the way you face, as far as it goes before something solid.
        float go = 0.0f, reach = (float)ability_roll(a);
        while (go + 0.1f <= reach) {
            float nx = px + cosf(ang) * (go + 0.1f), ny = py + sinf(ang) * (go + 0.1f);
            if (!walker_fits(nx, ny, nx, ny, station_map_walkable)) break;
            go += 0.1f;
        }
        if (go < 0.5f) { show_notice("No room to blink."); return; }
        float nx = px + cosf(ang) * go, ny = py + sinf(ang) * go;
        walker_set_free(&player, nx, ny);
        fight_draw_free_blink(px, py, nx, ny);
        return;
    }
    float ex, ey;
    combat_line_end(px, py, ang, COMBAT_FLY_RANGE, &ex, &ey);
    fight_draw_free_cast(a, px, py, ex, ey);
}

/* A blow, a special or a spell walking about, mid-step or not. Returns 1 if
   it started a fight (the rest of the frame is the fight's). */
static int act_on_foot(const InputState* input, float dt) {
    read_aim(input);
    if (foot_ready_in > 0.0f) foot_ready_in -= dt;
    // A spell come together: it goes now, the way you face.
    if (foot_cast >= 0 && (foot_cast_left -= dt) <= 0.0f) {
        Ability a = (Ability)foot_cast;
        foot_cast = -1;
        cast_on_foot_now(a);
        if (screen == SCREEN_FIGHT) return 1;
    }
    // A charged blow let go: at a foe in reach, it opens the fight with it; else a swing at the air.
    int blow = charge_step(input, dt);
    if (blow == BLOW_HEAVY) {
        Weapon w = gear_weapon();
        float ang = aim_now(), px, py;
        player_spot(&px, &py);
        if (aim_on) player.facing = combat_facing_of_angle(ang);
        int foe = combat_foe_in_reach(w, px, py, ang);
        if (foe >= 0) {
            open_with(COMBAT_ASK_ATTACK, 1);
            fight_with(foe);
            if (screen == SCREEN_FIGHT) combat_player_heavy();
            return 1;
        }
        if (combat_spend_fatigue(2 * ATTACK_FATIGUE)) fight_draw_free_swing(w, px, py, ang);
        else show_notice("Too tired.");
        foot_ready_in = 0.5f;
        return 0;
    }
    int act = blow == BLOW_LIGHT ? ACT_ATTACK : input->special ? ACT_SPECIAL
            : (input->spell || input->right_clicked) ? ACT_SPELL : ACT_NONE;
    // Pressed a moment early, it goes when it can; much earlier, it's dropped.
    if (act != ACT_NONE && foot_ready_in < 0.15f) foot_queued = act;
    if (foot_queued == ACT_NONE || foot_ready_in > 0.0f) return 0;
    act = foot_queued;
    foot_queued = ACT_NONE;
    Weapon w = gear_weapon();
    float ang = aim_now(), px, py;
    player_spot(&px, &py);
    if (aim_on) player.facing = combat_facing_of_angle(ang);

    if (act == ACT_ATTACK) {
        int foe = combat_foe_in_reach(w, px, py, ang);
        if (foe >= 0) {
            open_with(COMBAT_ASK_ATTACK, 0);
            fight_with(foe);
            if (screen == SCREEN_FIGHT) combat_player_attack();
            return 1;
        }
        if (!combat_spend_fatigue(ATTACK_FATIGUE)) { show_notice("Too tired."); return 0; }
        fight_draw_free_swing(w, px, py, ang);
        foot_ready_in = 0.5f;
        return 0;
    }

    if (act == ACT_SPECIAL) {
        Technique t = technique_ready();
        if (t == TECH_COUNT) { show_notice("No special attack learned. Mercenaries teach them."); return 0; }
        const TechniqueDef* d = technique_def(t);
        if (d->needs_synergy && !technique_synergy(t)) { show_notice("That needs a gun in hand."); return 0; }
        if (combat_player_fatigue() < d->cost) { show_notice("Too tired."); return 0; }
        int with = technique_synergy(t);
        int foe = d->aim == TECH_AIM_LINE   ? combat_foe_in_line(3 + with, px, py, ang)
                : d->aim == TECH_AIM_AROUND ? combat_foe_near(px, py, with ? 2.2f : 1.5f)
                : combat_foe_in_reach(d->aim == TECH_AIM_CLOSE ? WEAPON_FISTS : w, px, py, ang);
        if (foe >= 0) {
            open_with(COMBAT_ASK_TECH, t);
            fight_with(foe);
            if (screen == SCREEN_FIGHT && combat_can_use(t) == TECH_OK) combat_player_technique(t);
            return 1;
        }
        combat_spend_fatigue(d->cost);
        fight_draw_free_tech(t, w, with, px, py, ang);
        show_notice("%s", d->name);
        foot_ready_in = 0.6f;
        return 0;
    }

    Ability a = ability_ready();
    if (a == ABILITY_COUNT) { show_notice("No psionics learned. The Order teaches them."); return 0; }
    cast_on_foot(a);
    return screen == SCREEN_FIGHT;
}

/* What each button does, for the bar along the bottom. */
static void action_keys(char* out, size_t size, int in_fight) {
    int p = pad();
    size_t at = (size_t)snprintf(out, size, "%s attack", p ? "R2" : "F");
    Technique t = technique_ready();
    if (t != TECH_COUNT && at < size)
        at += (size_t)snprintf(out + at, size - at, "   %s %s %d", p ? "L2" : "Q", technique_def(t)->name, technique_def(t)->cost);
    Ability a = ability_ready();
    if (a != ABILITY_COUNT && at < size)
        at += (size_t)snprintf(out + at, size - at, "   %s %s %d", p ? "R1" : "R", ability_def(a)->name, ability_cost(a));
    (void)in_fight;   // eating is any time now
    if (!p && at < size) at += (size_t)snprintf(out + at, size - at, "   Tab eat");
    if (at < size) snprintf(out + at, size - at, "   %s quick", p ? "hold L1" : "1-0");
}

static void update_fight(const InputState* input, float dt) {
    // The world pauses with you; in the food list, ESC only backs out.
    if (input->pause && fight_view == FIGHT_VIEW_PLAY) {
        combat_player_steer(0.0f, 0.0f, 0);
        pause_from = SCREEN_FIGHT;
        pause_selected = PAUSE_RESUME;
        screen = SCREEN_PAUSE;
        return;
    }

    combat_update(dt);
    sync_walker_to_fight();
    if (combat_result() != COMBAT_ONGOING) {
        fight_view = FIGHT_VIEW_PLAY;
        finish_fight();
        return;
    }
    const Fighter* you = combat_fighter(0);
    if (!you || you->down != DOWN_NOT) { combat_player_steer(0.0f, 0.0f, 0); return; }

    if (fight_view == FIGHT_VIEW_ITEMS) {
        Food have[FOOD_COUNT];
        int n = carried_food(have);
        if (input->menu_cancel || input->items || n == 0) {
            combat_player_choose(0);
            fight_view = FIGHT_VIEW_PLAY;
            return;
        }
        if (fight_food >= n) fight_food = 0;
        fight_food = grid_step(fight_food, n, input);
        if (input->menu_jump > 0 && input->menu_jump <= n) fight_food = input->menu_jump - 1;
        if (!input->menu_confirm) return;
        Food f = have[fight_food];
        if (!combat_food_helps(f)) { show_notice("You don't need that right now."); return; }
        combat_player_eat(f);
        fight_view = FIGHT_VIEW_PLAY;
        return;
    }

    fp_turn(input, dt);
    read_aim(input);
    combat_player_aim(aim_on, aim_angle);
    float mx, my;
    walk_direction(input, &mx, &my);
    fp_turn_move(&mx, &my);
    combat_player_steer(mx, my, input->sprint);
    // Let go: a tap's blow, or the heavy one held for.
    int blow = charge_step(input, dt);
    if (blow == BLOW_LIGHT) combat_player_attack();
    else if (blow == BLOW_HEAVY && !combat_player_heavy()) show_notice("Not yet: still recovering.");
    if (input->special) {
        Technique t = technique_ready();
        TechCheck c = t == TECH_COUNT ? TECH_UNKNOWN : combat_can_use(t);
        if (t == TECH_COUNT) show_notice("No special attack learned. Mercenaries teach them.");
        else if (c == TECH_OK) combat_player_technique(t);
        else if (c != TECH_NOT_NOW) show_notice("%s", tech_refusal(c));
    }
    if (input->spell || input->right_clicked) {
        Ability a = ability_ready();
        CastCheck c = a == ABILITY_COUNT ? CAST_UNKNOWN : combat_can_cast(a);
        if (a == ABILITY_COUNT) show_notice("No psionics learned. The Order teaches them.");
        else if (c == CAST_OK) combat_player_cast(a);
        else if (c != CAST_USED) show_notice("%s", cast_refusal(c, a));
    }
    if (input->items) {
        if (food_carried_total() == 0) show_notice("Nothing to eat or drink.");
        else if (combat_player_free()) {
            combat_player_steer(0.0f, 0.0f, 0);
            combat_player_choose(1);
            fight_view = FIGHT_VIEW_ITEMS;
            fight_food = 0;
        }
    }
}

// What you carry to eat or drink, to pick from: in a fight, or walking about (eat_open).
static void draw_food_list(SDL_Renderer* r, TTF_Font* font) {
    char status[192];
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
    snprintf(status, sizeof(status), "%s   %s back", what, back_key());
    fight_draw_grid(r, font, rows, pics, ok, count, FIGHT_LIST_COLUMNS, fight_food < count ? fight_food : 0, status);
}

/* Walking about, Tab or LB: something to eat or drink, there and then.
   Returns 1 while the list is up (you stand still for it). */
static int update_eat_list(const InputState* input) {
    if (!eat_open) return 0;
    Food have[FOOD_COUNT];
    int n = carried_food(have);
    if (input->menu_cancel || input->items || n == 0) { eat_open = 0; return 1; }
    if (fight_food >= n) fight_food = 0;
    fight_food = grid_step(fight_food, n, input);
    if (input->menu_jump > 0 && input->menu_jump <= n) fight_food = input->menu_jump - 1;
    if (!input->menu_confirm) return 1;
    char said[96];
    if (!combat_eat_walking(have[fight_food], said, sizeof(said))) { show_notice("You don't need that right now."); return 1; }
    show_notice("%s", said);
    save_write();
    eat_open = 0;
    return 1;
}

/* A quick slot used (0-9): its spell or special as if its own button were
   pressed (it becomes the one ready), or its food eaten there and then. */
static void use_quick(int s, InputState* q) {
    int i, kind = quick_get(s, &i);
    // Off the dial a spell or special is only made ready; a number key uses it too.
    int dialed = q->quick_dialed;
    switch (kind) {
        case QUICK_SPELL:
            ability_make_ready((Ability)i);
            if (dialed) show_notice("%s ready.", ability_def((Ability)i)->name);
            else q->spell = 1;
            break;
        case QUICK_SPECIAL:
            technique_make_ready((Technique)i);
            if (dialed) show_notice("%s ready.", technique_def((Technique)i)->name);
            else q->special = 1;
            break;
        case QUICK_EAT:
            if (!food_carried((Food)i)) { show_notice("No %s left.", food_def((Food)i)->name); break; }
            if (!combat_food_helps((Food)i)) { show_notice("You don't need that right now."); break; }
            if (screen == SCREEN_FIGHT) {
                if (combat_player_free()) combat_player_eat((Food)i);
            } else {
                char said[96];
                if (combat_eat_walking((Food)i, said, sizeof(said))) { show_notice("%s", said); save_write(); }
            }
            break;
        default: show_notice("Quick slot %d is empty. Set it in the inventory.", (s + 1) % 10); break;
    }
}

/* Drawing on foot comes in parts, so two players together can share one
   view of the deck (main.c): the world once, what each of them has out on
   it (their aim, their fight), then each one's own bars and menus on their
   half. Alone, or split, it's all of it. */
enum { PART_ALL, PART_WORLD, PART_OVERLAY, PART_UI };
static int part = PART_ALL;
#define DRAW_WORLD (part != PART_UI)
#define DRAW_UI    (part == PART_ALL || part == PART_UI)

static void draw_fight(SDL_Renderer* r, TTF_Font* font) {
    if (first_person()) { if (DRAW_UI) { fight_draw_play_new(); fp_view_overlay(r, font, 1); } }
    else if (part == PART_OVERLAY && combat_same_fight(0)) {
        // The fight is player 1's too, already drawn: only where this one aims.
        const Fighter* me = combat_fighter(0);
        if (me && me->down == DOWN_NOT && fight_view == FIGHT_VIEW_PLAY)
            fight_draw_aim(r, me->weapon, me->x, me->y, combat_player_aim_angle());
    }
    else if (DRAW_WORLD) fight_draw_overlay(r, font, fight_view);
    if (!DRAW_UI) return;

    const Fighter* you = combat_fighter(0);
    char keys[160] = "";
    if (fight_view == FIGHT_VIEW_PLAY) action_keys(keys, sizeof(keys), 1);
    if (you) fight_draw_hud(r, font, you->health, you->health_max, you->fatigue, you->fatigue_max,
                            you->psi, you->psi_max, keys);

    if (fight_view == FIGHT_VIEW_ITEMS) draw_food_list(r, font);
}

// Walking about: where you aim, and fatigue and psi while they come back.
static void draw_on_foot(SDL_Renderer* r, TTF_Font* font) {
    if (DRAW_WORLD && aim_on && !first_person()) fight_draw_aim(r, gear_weapon(), player.x, player.y, aim_angle);   // the sight shows it there
    if ((part == PART_ALL || part == PART_WORLD) && !first_person()) fight_draw_drop_icons(r);
    if (!DRAW_UI) return;
    int fat = combat_player_fatigue(), fat_max = combat_player_fatigue_max();
    int psi = combat_player_psi(), psi_max = combat_player_psi_max();
    if (fat < fat_max || psi < psi_max)
        fight_draw_hud(r, font, world.player.health, stat_health_max(), fat, fat_max, psi, psi_max, "");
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
    if (rest_exhausted()) {   // fell asleep on your feet (rest.h)
        icons[n] = ICON_HEART;
        snprintf(lines[n++], 80, "Worn out: fatigue and psi come back slowly till you sleep");
    }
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

// What the teachers have: every ability but the recordings, in order. Returns how many.
static int order_stock(Ability out[ABILITY_COUNT]) {
    int n = 0;
    for (int a = 0; a < ABILITY_COUNT; a++)
        if (!ability_def((Ability)a)->recording) out[n++] = (Ability)a;
    return n;
}

static void update_order(const InputState* input) {
    Ability stock[ABILITY_COUNT];
    int n = order_stock(stock);
    if (order_selected >= n) order_selected = 0;
    if (input->menu_up)   order_selected = (order_selected - 1 + n) % n;
    if (input->menu_down) order_selected = (order_selected + 1) % n;
    if (!input->menu_confirm) return;
    Ability a = stock[order_selected];
    if (ability_known(a))     show_notice("You already know %s.", ability_def(a)->name);
    else if (ability_buy(a))  show_notice("You learned %s. It costs psi to use in a fight.", ability_def(a)->name);
    else                      show_notice("Not enough credits.");
}

static void draw_order(SDL_Renderer* r, TTF_Font* font) {
    static const char* const SKILL_SHORT[] = { "elemental", "healing", "illusion", "kinesis" };
    static char labels[ABILITY_COUNT][112];
    const char* rows[ABILITY_COUNT];
    Icon icons[ABILITY_COUNT];
    Ability stock[ABILITY_COUNT];
    int n = order_stock(stock);
    if (order_selected >= n) order_selected = 0;
    for (int i = 0; i < n; i++) {
        Ability a = stock[i];
        const AbilityDef* d = ability_def(a);
        char price[16];
        snprintf(price, sizeof(price), "%d cr", d->price);
        // A narrow view leaves the blurb out of the row: the chosen one's is above.
        if (ui_narrow())
            snprintf(labels[i], sizeof(labels[i]), "%-15s %-9s %2d psi  %7s", d->name,
                     SKILL_SHORT[d->skill - SKILL_ELEMENTAL], ability_cost(a),
                     ability_known(a) ? "known" : price);
        else
            snprintf(labels[i], sizeof(labels[i]), "%-15s %-9s %2d psi  %-40s %7s", d->name,
                     SKILL_SHORT[d->skill - SKILL_ELEMENTAL], ability_cost(a), d->blurb,
                     ability_known(a) ? "known" : price);
        rows[i] = labels[i];
        icons[i] = icon_for_ability(a);
    }
    char title[96], footer[96];
    snprintf(title, sizeof(title), "Order Hall - %s", station_map_area_name(player.x, player.y));
    snprintf(footer, sizeof(footer), "You have %d cr. Psi refills after every fight; yours is %d.",
             credits_get(), stat_psi_max());
    // The chosen one: what it does, and what it takes to cast.
    static char about[200];
    {
        Ability a = stock[order_selected];
        char needs[64];
        ability_needs(a, needs, sizeof(needs));
        int have = skill_level(ability_def(a)->skill);
        if (ability_skilled(a)) snprintf(about, sizeof(about), "%s  %s.", ability_def(a)->blurb, needs);
        else snprintf(about, sizeof(about), "%s  %s: yours is %d, not yet.", ability_def(a)->blurb, needs, have);
    }
    const char* intro[2] = { "\"Anyone can learn. Few practise. Practice is what makes it cheap.\"", about };
    draw_list_screen_icons(r, font, title, intro, 2, rows, icons, n, order_selected, footer);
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
    ship_wear_sync(NULL);   // a yard's repairs mend her panels too

    // Back out of the pause menu: the world goes on for both again.
    if (pause_both_by == session_current() && screen != SCREEN_PAUSE) pause_both_by = -1;
    if (update_fade()) return;
    /* Staying up (rest.h): told when you're tired, and at two asleep where
       you stand -- once any fight is over. In bed waiting on the others,
       asleep in it now. */
    {
        const char* w = rest_warning();
        if (w) show_notice("%s", w);
        if (rest_stage() != REST_ASLEEP) dropped_tonight = 0;
        else if (nap == NAP_ASKING) { skip_withdraw(); nap_forced = 1; nap_phase(NAP_DARK); }
        else if (!nap_active() && !dropped_tonight && screen != SCREEN_FIGHT && !combat_active()) {
            dropped_tonight = 1;
            close_screens();
            arrival_kind = ARRIVE_COLLAPSE;
            start_fade(station_map_is_ship() ? "You stumble to your bunk..." : "You can't keep your eyes open...");
            return;
        }
    }
    nap_input = input;
    if (update_nap()) return;
    skip_answered();   // an old question settled (a sleep's is the nap's, while it runs)
    versus_declined();

    // F2: decorate mode, which stops everything and takes the mouse.
    if (decorate_mode_take_toggle()) {
        if (decorate_mode_is_open()) { decorate_mode_close(); people_set_editing(0); }
        else if (screen == SCREEN_NONE && !station_map_is_away() && !home_deco_is_open()) { people_set_editing(1); decorate_mode_open(); }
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
    if (screen != SCREEN_PAUSE && screen != SCREEN_FIGHT && !station_map_is_away())
        people_motion_update(dt, player.x, player.y, talk_person());
    if (world_turn) story_tick(dt);   // a story's extras, off and gone

    // A passenger at your heels; trouble waiting where a job takes you.
    if (!station_map_is_away() && screen != SCREEN_FIGHT) {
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
    if (!station_map_is_away()) {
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

    {   // your effects go with you, and a spell in your hands turns with you
        float px, py;
        walker_position(&player, &px, &py);
        fight_draw_you_at(px, py, aim_on ? aim_angle : combat_facing_angle(player.facing));
        fight_draw_drops();   // what the fallen left, glinting where it lies
        // Walk over it to pick it up, in a fight or out of one.
        char said[96];
        if (!station_mode_is_paused() && (screen == SCREEN_NONE || screen == SCREEN_FIGHT)) {
            if (loot_pick_up(px, py, said, sizeof(said)) > 0) save_write();
            if (said[0]) show_notice("%s", said);
        }
    }
    // Fatigue and psi come back on every screen but the pause menu (a fight keeps its own).
    if (!station_mode_is_paused()) combat_tick_at(SDL_GetTicks());

    // Quick slots: anything newly learned gets one; the dial shows while LB is held.
    quick_sync();
    dial_open = input->dial_open && (screen == SCREEN_NONE || screen == SCREEN_FIGHT ||
                                     screen == SCREEN_INVENTORY || screen == SCREEN_ABILITIES);
    dial_pick = input->dial_pick;
    // Online, a guest: a fight the host's game has started with you in it.
    if (combat_mirror() && combat_active() && combat_result() == COMBAT_ONGOING && screen != SCREEN_FIGHT &&
        !(screen == SCREEN_PAUSE && pause_from == SCREEN_FIGHT)) {
        if (screen == SCREEN_PAUSE) pause_from = SCREEN_FIGHT;
        else { close_screens(); eat_open = 0; screen = SCREEN_FIGHT; }
        fight_view = FIGHT_VIEW_PLAY;
        foot_queued = ACT_NONE;
        foot_cast = -1;
        portal_waiting = NULL;
    }

    InputState quick_in;
    if (input->quick && !station_mode_is_paused() && !eat_open && fight_view == FIGHT_VIEW_PLAY &&
        (screen == SCREEN_NONE || screen == SCREEN_FIGHT)) {
        quick_in = *input;
        use_quick(input->quick - 1, &quick_in);
        input = &quick_in;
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
            if (update_eat_list(input)) return;
            if (input->items) {
                // Something to eat or drink, any time, not just in a fight.
                if (food_carried_total() == 0) show_notice("Nothing to eat or drink.");
                else { eat_open = 1; fight_food = 0; }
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
            { float fx_, fy_; player_spot(&fx_, &fy_); inventory_set_feet(fx_, fy_); }
            if (!inventory_update(input, &changed, &look)) screen = SCREEN_PAUSE;
            if (inventory_take_camp()) {
                if (pause_from == SCREEN_FIGHT || combat_active()) show_notice("Not in the middle of a fight.");
                else if (!station_map_walkable(player.x, player.y)) show_notice("No room to bed down here.");
                else { screen = SCREEN_NONE; camp_here(); return; }
            }
            if (look) { screen = SCREEN_OUTFIT; outfit_open(); }
            if (changed) save_write();
            const char* said = inventory_message();
            if (said) show_notice("%s", said);
            return;
        }

        case SCREEN_ABILITIES: {
            int changed = 0;
            if (!abilities_menu_update(input, &changed)) screen = SCREEN_PAUSE;
            if (changed) save_write();
            const char* said = abilities_menu_message();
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
            else if (act == BARTER_DEAL_CLOSE) { save_write(); close_screens(); }
            else if (act == BARTER_CLOSE) close_screens();
            else if (act == BARTER_FIT) { fitting_open(); fitting_return = SCREEN_BARTER; screen = SCREEN_FITTING; }
            else if (act == BARTER_STORY) shelf_story(open_building);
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

        case SCREEN_VERSUS:
            update_versus_pick(input);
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

    int fx, fy;
    piece_ahead(&fx, &fy);

    if (station_map_is_ship()) {
        int seat = station_map_current() - STATION_MAP_SHIP, spot = ship_wear_spot_at(seat, fx, fy);
        if (spot >= 0) {
            ShipSystem sys[SHIP_WEAR_SPOTS];
            int xs[SHIP_WEAR_SPOTS], ys[SHIP_WEAR_SPOTS];
            ship_wear_spots(seat, xs, ys, NULL, sys, SHIP_WEAR_SPOTS);
            snprintf(out, size, "Hold to repair (%s)", ship_wear_system_name(sys[spot]));
            return 1;
        }
    }

    int berth = bay_berth_at(fx, fy);
    if (berth >= 0) {
        BerthShip ship;
        bay_berth(berth, &ship);
        if (ship.kind == BERTH_EMPTY) return 0;
        if (ship.kind == BERTH_YOURS) snprintf(out, size, "Board your %s", ship.label + 5);
        else if (ship.kind == BERTH_CREW && ship.active) snprintf(out, size, "Board %s", ship.label);
        else                          snprintf(out, size, "%s", ship.label);
        return 1;
    }

    if (facing_cave_exit(fx, fy)) {
        snprintf(out, size, "Back to your ship");
        return 1;
    }

    const StationPortal* portal = portal_ahead(fx, fy);
    if (portal) {
        describe_portal(portal, out, size);
        return 1;
    }
    if (ship_bed_at(fx, fy)) {
        snprintf(out, size, "Sleep till morning");
        return 1;
    }

    if (station_map_versus_at(fx, fy)) {
        snprintf(out, size, station_versus_asked() ? "Versus sim: withdraw your challenge"
                                                   : "Versus sim: challenge someone (first to 3)");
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
    {
        int body = loot_body_at(fx, fy);
        if (body < 0) body = loot_body_at(player.x, player.y);
        if (body >= 0) {
            const char* who = foe_def((FoeKind)foe_get(loot_body_foe(body))->kind)->name;
            snprintf(out, size, "Search the %c%s", tolower((unsigned char)who[0]), who + 1);
            return 1;
        }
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
    if (station_map_is_ship()) {
        int whose = station_map_current() - STATION_MAP_SHIP;
        if (whose == session_current()) snprintf(out, size, "Aboard your %s", ship_class_name());
        else                            snprintf(out, size, "Aboard player %d's ship", online_player_number(whose));
        return;
    }
    if (station_map_is_cave()) {
        snprintf(out, size, station_map_cave_cursed() ? "An alien asteroid" : "A hollow asteroid");
        return;
    }
    if (station_map_is_deep()) {
        char where[96];
        deep_describe(where, sizeof(where));
        snprintf(out, size, "%s - %s", geo_station(world.player.station)->name, where);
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

static void draw_station_ui(SDL_Renderer* renderer, TTF_Font* font);

/* Online: another player as their own game has them -- on this deck or not,
   where, facing which way, walking or still -- drawn and walked round here
   like anyone (online.c). */
void station_mode_puppet(int who, int map, float x, float y, int facing, int moving, int deck) {
    *(int*)session_var_for(who, &on_deck) = deck;
    station_map_set_current_for(who, map);
    deep_set_floor_for(who, map);
    cave_puppet(who, map == STATION_MAP_CAVE);
    Walker* w = session_var_for(who, &player);
    walker_set_free(w, x, y);
    w->facing = (Facing)facing;
    w->moving = moving;
}

/* The host, for an online guest's seat (their session current): what the
   world does round them. Their station's people go about their day, foes
   notice them (`walking`: no menu up on their screen), and a fight they are
   in moves on; once it is decided it is let go a moment later, so their game
   hears how it ended first. */
static float remote_over[SESSION_PLAYERS];
void station_mode_remote_step(float dt, int walking) {
    int me = session_current();
    if (!on_deck) return;
    if (!station_map_is_away() && !combat_active()) people_motion_update(dt, player.x, player.y, -1);
    if (combat_active()) {
        combat_update(dt);
        if (combat_result() != COMBAT_ONGOING) {
            remote_over[me] += dt;
            if (remote_over[me] >= 0.25f) { combat_end(); remote_over[me] = 0.0f; }
        } else remote_over[me] = 0.0f;
        return;
    }
    remote_over[me] = 0.0f;
    if (walking) {
        float px, py;
        player_spot(&px, &py);
        combat_try_start(px, py, player.facing);
    }
}

// Free for a foe to set on: walking about, nothing open (a guest's game says, for the host).
int station_mode_free_to_fight(void) {
    return on_deck && screen == SCREEN_NONE && fade == FADE_NONE && !nap_active() && !eat_open;
}

void station_mode_notice(const char* text) { show_notice("%s", text); }

// This player's own, for sending: 0 if they aren't on a deck just now.
int station_mode_avatar(int* map, float* x, float* y, int* facing, int* moving) {
    *map = station_map_current();
    walker_position(&player, x, y);
    *facing = player.facing;
    *moving = player.moving;
    return on_deck;
}

int station_mode_merge_spot(float* x, float* y) {
    if (!on_deck || fp_on || decorate_mode_is_open() || home_deco_is_open() || nap_active() ||
        fade != FADE_NONE || screen == SCREEN_TALK) return 0;
    walker_position(&player, x, y);
    return 1;
}

/* One view for two: the quick-slot dial round you, where you stand in it,
   not in the middle of your half. */
static void draw_dial_on_you(SDL_Renderer* renderer) {
    if (!dial_open || !station_draw_shared()) return;
    float px, py;
    int cx, cy;
    walker_position(&player, &px, &py);
    station_draw_camera(&cx, &cy);
    abilities_draw_dial_at(renderer, dial_pick, (int)((px + 0.5f) * TILE_SCREEN) - cx, (int)((py + 0.5f) * TILE_SCREEN) - cy);
}

void draw_station_mode_world(SDL_Renderer* renderer, TTF_Font* font) {
    part = PART_WORLD;
    draw_station_mode(renderer, font);
    part = PART_ALL;
}

void draw_station_mode_overlay(SDL_Renderer* renderer, TTF_Font* font) {
    part = PART_OVERLAY;
    station_draw_follow(&player);   // the shared view's corner, as player 1's
    if (screen == SCREEN_FIGHT || (screen == SCREEN_PAUSE && pause_from == SCREEN_FIGHT)) draw_fight(renderer, font);
    else if (screen == SCREEN_NONE) { draw_usable_marks(renderer); draw_on_foot(renderer, font); }
    draw_dial_on_you(renderer);
    part = PART_ALL;
}

void draw_station_mode_ui(SDL_Renderer* renderer, TTF_Font* font) {
    part = PART_UI;
    draw_station_ui(renderer, font);
    part = PART_ALL;
}

void draw_station_mode(SDL_Renderer* renderer, TTF_Font* font) {
    deck_art_set_in_flight(station_map_is_ship() ? (aboard == 2 ? 2 : 1) : 0);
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
        for (int who = 0; who < SESSION_PLAYERS; who++) {
        if (!session_present(who)) continue;
            if (who == me || !*(int*)session_var_for(who, &on_deck)) continue;
            if (station_map_current_for(who) != map) continue;
            other_walk[n] = *(Walker*)session_var_for(who, &player);
            other_look[n] = *(Appearance*)session_var_for(who, &world.player.look);
            other_bed[n] = station_draw_player_in_bed_for(who);
            n++;
        }
        // Whoever is flying this ship, or riding in it: in their chair, facing ahead.
        for (int who = 0; who < SESSION_PLAYERS && n < SESSION_PLAYERS; who++) {
            if (who == me || !session_present(who) || seated_map[who] != map || map < STATION_MAP_SHIP) continue;
            const StationPortal* chair = NULL;
            int seen = 0;
            for (int i = 0; i < station_map_portal_count_in(map) && !chair; i++) {
                const StationPortal* p = station_map_portal_in(map, i);
                if (seated_at[who] < 0 && p->kind == PORTAL_HELM) chair = p;
                else if (seated_at[who] >= 0 && p->kind == PORTAL_SEAT && seen++ == seated_at[who]) chair = p;
            }
            if (!chair) continue;
            walker_place(&other_walk[n], chair->x, chair->y, FACE_UP);
            other_look[n] = *(Appearance*)session_var_for(who, &world.player.look);
            other_bed[n] = 0;
            n++;
        }
        station_draw_set_others(other_walk, other_look, other_bed, n);
        fp_others = other_walk; fp_looks = other_look; fp_other_count = n;
    }
    if (first_person()) {
        float px, py;
        walker_position(&player, &px, &py);
        fp_view_draw(renderer, px, py, fp_yaw, fp_pitch, fp_others, fp_looks, fp_other_count);
    } else {
        station_draw_world(renderer, font, &player);
    }
    if (decorate_mode_is_open()) {
        decorate_mode_draw(renderer, font);
        return;
    }
    if (home_deco_is_open()) {
        home_deco_draw(renderer, font);
        return;
    }
    if (part == PART_WORLD) {
        // Shared: what this player has out on the deck; the rest goes on their half.
        if (screen == SCREEN_FIGHT || (screen == SCREEN_PAUSE && pause_from == SCREEN_FIGHT)) draw_fight(renderer, font);
        else if (screen == SCREEN_NONE) { draw_usable_marks(renderer); draw_on_foot(renderer, font); }
        draw_dial_on_you(renderer);
        return;
    }
    draw_station_ui(renderer, font);
}

static void draw_station_ui(SDL_Renderer* renderer, TTF_Font* font) {
    char location[160];
    describe_location(location, sizeof(location));

    if (screen == SCREEN_FIGHT) {
        station_draw_top_bar(renderer, font, location);
        draw_fight(renderer, font);
    } else if (screen == SCREEN_PAUSE) {
        if (part == PART_ALL && pause_from == SCREEN_FIGHT && !first_person()) fight_draw_overlay(renderer, font, FIGHT_VIEW_PLAY);
        station_draw_top_bar(renderer, font, location);
        char flight[40];
        snprintf(flight, sizeof(flight), "Flight computer: %s", flight_model_name());
        const char* coop = session_current() == 0 && !session_present(1) ? "Player 2: join"
                         : pause_both_by >= 0 ? "Pause both: on" : "Pause both: off";
        const char* options[PAUSE_OPTION_COUNT] = { "Resume", "Inventory", "Abilities", "Journal", "Character", flight,
                                                    "Settings", coop, "Save",
                                                    session_current() > 0 ? "Leave" : "Exit Game" };
        static const Icon icons[PAUSE_OPTION_COUNT] = { ICON_RESUME, ICON_BAG, ICON_MAGIC, ICON_NOTEPAD, ICON_HELMET,
                                                        ICON_ROCKET, ICON_SETTINGS, ICON_HELMET, ICON_CHECK, ICON_EXIT };
        draw_pause_menu(renderer, font, options, icons, PAUSE_OPTION_COUNT, pause_selected);
        settings_menu_draw(renderer, font);
    } else if (screen == SCREEN_NONE) {
        if (first_person()) fp_view_overlay(renderer, font, 0);
        else if (!nap_active() && part == PART_ALL) draw_usable_marks(renderer);
        station_draw_top_bar(renderer, font, location);
        char prompt[96];
        if (!nap_active() && describe_ahead(prompt, sizeof(prompt)))
            station_draw_prompt(renderer, font, prompt, VIEW_HEIGHT - 140);
        if (!nap_active()) draw_on_foot(renderer, font);
        if (eat_open) draw_food_list(renderer, font);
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
            case SCREEN_ABILITIES: abilities_menu_draw(renderer, font); break;
            case SCREEN_BARTER: {
                char title[96];
                if (open_dest == DEST_LOUNGE)   // the bar by its own name
                    snprintf(title, sizeof(title), "%s%s", food_bar_name(stock_district()),
                             food_bar_all_night(stock_district()) ? "  (open all night)" : "");
                else snprintf(title, sizeof(title), "%s", here_name(open_dest));
                for (char* c = title; *c; c++) *c = (char)toupper((unsigned char)*c);
                barter_draw(renderer, font, title);
                break;
            }
            case SCREEN_POST:   draw_post(renderer, font); break;
            case SCREEN_ASCENSION: draw_ascension(renderer, font); break;
            case SCREEN_BROKER: draw_broker(renderer, font); break;
            case SCREEN_ORDER:  draw_order(renderer, font); break;
            case SCREEN_TRAINING: draw_training(renderer, font); break;
            case SCREEN_DEV_GIVE: draw_give(renderer, font); break;
            case SCREEN_BOARD:  draw_board(renderer, font);  break;
            case SCREEN_ACROSS: draw_across(renderer, font); break;
            case SCREEN_JOBS:   journal_draw(renderer, font); break;
            case SCREEN_JOIN:   draw_join(renderer, font);   break;
            case SCREEN_REFINER: draw_refiner(renderer, font); break;
            case SCREEN_HOSTEL:  draw_hostel(renderer, font); break;
            case SCREEN_VERSUS:  draw_versus_pick(renderer, font); break;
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
    if (dial_open && !station_draw_shared()) abilities_draw_dial(renderer, dial_pick);   // shared: on you (draw_dial_on_you)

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
    SESSION_VAR(fight_food)
    SESSION_VAR(foot_queued)
    SESSION_VAR(foot_ready_in) SESSION_VAR(charge_held) SESSION_VAR(charge_seen) SESSION_VAR(charge_pressed)
    SESSION_VAR(foot_cast)
    SESSION_VAR(eat_open) SESSION_VAR(dial_open) SESSION_VAR(dial_pick)
    SESSION_VAR(foot_cast_left)
    SESSION_VAR(mouse_aims)
    SESSION_VAR(last_mouse_x)
    SESSION_VAR(last_mouse_y)
    SESSION_VAR(mouse_moved_at)
    SESSION_VAR(aim_on)
    SESSION_VAR(aim_angle)
    SESSION_VAR(fp_yaw)
    SESSION_VAR(fp_pitch)
    SESSION_VAR(fp_map)
    SESSION_VAR(fp_on)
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
    SESSION_VAR(launch_requested)
    SESSION_VAR(aboard) SESSION_VAR(repair_spot) SESSION_VAR(repair_progress)
    SESSION_VAR(helm_requested)
    SESSION_VAR(talk_selected)
    SESSION_VAR(typed_text)
    SESSION_VAR(late_who)
    SESSION_VAR(late_mood)
    SESSION_VAR(travel)
    SESSION_VAR(travel_count)
    SESSION_VAR(travel_selected)
    SESSION_VAR(travel_via)
    SESSION_VAR(fade)
    SESSION_VAR(fade_started)
    SESSION_VAR(arrival_kind)
    SESSION_VAR(arrival_travel)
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
    SESSION_VAR(vs_pick) SESSION_VAR(vs_answering) SESSION_VAR(vs_cursor) SESSION_VAR(vs_slot)
    SESSION_VAR(vs_slots) SESSION_VAR(vs_slot_count)
    SESSION_VAR(nap)
    SESSION_VAR(nap_started)
    SESSION_VAR(nap_bed_x)
    SESSION_VAR(nap_bed_y) SESSION_VAR(nap_camp) SESSION_VAR(nap_forced) SESSION_VAR(dropped_tonight)
    SESSION_VAR(sprint_steps)
    SESSION_VAR(lift)
    SESSION_VAR(talk_frames)
    SESSION_VAR(on_deck) SESSION_VAR(board_requested) SESSION_VAR(join_count) SESSION_VAR(join_selected) SESSION_VAR(join_slots)
    SESSION_VAR(join_requested) SESSION_VAR(leave_requested) SESSION_VAR(give_kind)
    SESSION_VAR(give_item)
    SESSION_VAR(give_count)
    SESSION_VAR(give_selected))

/* DEV: a tour of the screens, for checking how each lays out (split screen's
   narrow views, docs/coop-plan.md step 2). Step `i` closes whatever is open
   and opens one screen as the player would, from where they stand on the
   current station. Returns 0 once past the last, and names the step in
   `label`. Used by test programs, not the game. */
void station_mode_dev_where(int* x, int* y, int* moving) { *x = player.x; *y = player.y; *moving = player.moving; }
void station_mode_dev_spot(float* x, float* y) { walker_position(&player, x, y); }
void station_mode_dev_look(float yaw) { fp_yaw = yaw; fp_map = station_map_current(); }
void station_mode_dev_put(int x, int y) { walker_place(&player, x, y, player.facing); }

int station_mode_dev_tour(int i, char* label, int label_size) {
    close_screens();
    int n = 0;
    #define TOUR(name, ...) if (i == n++) { snprintf(label, label_size, "%s", name); __VA_ARGS__; return 1; }
    TOUR("none", (void)0)
    TOUR("pause", pause_selected = 0; pause_from = SCREEN_NONE; screen = SCREEN_PAUSE)
    TOUR("inventory", open_inventory())
    TOUR("character", screen = SCREEN_CHARACTER)
    TOUR("journal", screen = SCREEN_JOBS; journal_open())
    TOUR("journal_tasks", screen = SCREEN_JOBS; journal_open();
         InputState right; memset(&right, 0, sizeof right); right.menu_right = 1; journal_update(&right))
    TOUR("settings", pause_selected = 0; pause_from = SCREEN_NONE; screen = SCREEN_PAUSE; settings_menu_open())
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
    // In front of a station's first underway door, facing it.
    TOUR("underway_door", {
        const StationPortal* g = station_map_find_portal(station_map_current(), PORTAL_GATE, 0, 0);
        if (g) { walker_place(&player, g->front_x, g->front_y, (Facing)g->face); remember_position(); }
    })
    // Each of the five underways' first floor, by station and passage.
    for (int st = 0, k = 0; st < GEO_STATION_COUNT; st++)
        for (int pass = 0; pass < station_map_passage_count_in(st); pass++, k++) {
            char name[32];
            snprintf(name, sizeof(name), "underway_%d", k);
            TOUR(name, {
                int x, y, face; char why[96];
                deep_drop();
                if (deep_enter(st, pass, 0, &x, &y, &face, why, sizeof(why))) {
                    walker_place(&player, x, y, (Facing)face);
                    on_deck = 1;
                }
            })
        }
    // Down there: in front of the hatch, the teleporter, the way up, the far door.
    TOUR("underway_hatch", {
        const StationPortal* g = station_map_find_portal(station_map_current(), PORTAL_HATCH, -1, -1);
        if (g) walker_place(&player, g->front_x, g->front_y, (Facing)g->face);
    })
    TOUR("underway_teleport", {
        const StationPortal* g = station_map_find_portal(station_map_current(), PORTAL_TELEPORT, -1, -1);
        if (g) walker_place(&player, g->front_x, g->front_y, (Facing)g->face);
    })
    TOUR("underway_up", {
        const StationPortal* g = station_map_find_portal(station_map_current(), PORTAL_UP, -1, -1);
        if (g) walker_place(&player, g->front_x, g->front_y, (Facing)g->face);
    })
    TOUR("underway_far_door", {
        const StationPortal* g = station_map_find_portal(station_map_current(), PORTAL_EXIT, -1, 1);
        if (g) walker_place(&player, g->front_x, g->front_y, (Facing)g->face);
    })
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
                 screen = SCREEN_FIGHT; fight_view = FIGHT_VIEW_PLAY; })
        break;
    }
    #undef TOUR
    return 0;
}
