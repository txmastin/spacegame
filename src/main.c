#include "session.h"
#include <SDL2/SDL.h>
#include <SDL_ttf.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "decorate_mode.h"
#include "cave.h"
#include "deep.h"
#include "game_mode.h"
#include "station_mode.h"
#include "combat.h"
#include "space_mode.h"
#include "entity.h"
#include "input.h"
#include "render.h"
#include "pixelgrid.h"
#include "retro.h"
#include "view3d.h"
#include "cockpit.h"
#include "sprite.h"
#include "skin.h"
#include "ui.h"
#include "vfx.h"
#include "shipfx.h"
#include "camera.h"
#include "cargo.h"
#include "bounty.h"
#include "reputation.h"
#include "station.h"
#include "station_map.h"
#include "station_draw.h"
#include "save.h"
#include "world.h"
#include "scrap.h"
#include "people.h"
#include "clock.h"
#include "daily.h"
#include "foe.h"
#include "skills.h"
#include "gear.h"
#include <string.h>
#include "mission.h"
#include "credits.h"
#include "ship.h"
#include "difficulty.h"
#include "start_menu.h"
#include "music.h"
#include "tap.h"
#include "refine.h"
#include "story.h"
#include "home.h"
#include "home_view.h"
#include "view.h"
#include "online.h"
#include "net.h"
#include <ctype.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#define DEBUG_CREDIT_GRANT 10000   // DEBUG: handed out by Select / F1

// A whole new world: everything rebuilt from scratch.
static void new_world(const char* name, Appearance look) {
    credits_init(0);
    cargo_init();
    bounty_init();
    reputation_init();
    station_init();
    difficulty_init();
    ship_init();
    missions_init();
    station_map_init();
    people_generate();
    story_init();   // the written quests' people, picked from those just made
    foes_generate();
    memset(&world.scrap, 0, sizeof(world.scrap));
    scrap_generate();   // junk in the passages to pick through
    memset(&world.homes, 0, sizeof(world.homes));
    home_sync();        // the starter quarters, yours
    skills_init();
    gear_init();
    clock_start();
    refine_init();
    daily_start((unsigned)time(NULL));   // each new game unfolds its own way
    broker_init((unsigned)time(NULL) * 2654435761u);
    memset(&world.mail, 0, sizeof(world.mail));
    world.player.station = 0;
    snprintf(world.player.name, sizeof(world.player.name), "%s", name);
    world.player.look = look;
}

// The chosen slot's save over a fresh world. Returns 0 if it would not load.
static void after_world_loaded(void);
static int load_world(void) {
    new_world("", appearance_plain(LOOK_PILOT));
    if (!save_load()) return 0;
    SDL_Log("Loaded %s", save_path());
    after_world_loaded();
    return 1;
}

static void after_world_loaded(void) {
    // A save from partway through development can lack whole systems.
    // Fill in anything missing rather than throw the save away.
    if (world.foe_count == 0) foes_generate();
    if (world.player.skill[0] == 0) skills_init();
    if (world.player.weapons_owned == 0) gear_init();
    if (world.player.health <= 0) world.player.health = 1;
    people_apply_layout();   // the shared layout says where people keep to
    deep_after_load();       // no underway floors, nor anything left in the old tunnels
    station_mode_restore();
}

/* Online, as a guest: the host's world, with your own character in it,
   stepping off in the hangar of the host's station. Only your character is
   ever saved, back to your own slot. */
static void load_host_world(const World* w) {
    int station = w->player.station;
    new_world("", appearance_plain(LOOK_PILOT));
    save_load_world_from(w);
    after_world_loaded();
    online_join_character(&world.player, &world.ships, &world.quick);
    world.player.station = station;
    world.player.visited |= 1u << station;
    world.cave.inside = 0;
    ship_after_load();
    gear_after_load(WORLD_VERSION);
    save_set_online_guest(online_guest_slot());
    station_mode_reset();
}

/* Split screen: each player's seat at the game -- where they are (on foot or
   flying), their ship out there, and its wreck. Player 1 is seat 0. */
typedef struct {
    GameMode    mode;            // MODE_STATION or MODE_SPACE
    PlayerShip  ship;
    int         bounty_at_launch;
    Uint32      wrecked_at;
    int         wreck_showing, wreck_towed;
    SpaceAction action;          // what their flight asked for this frame
    int         riding;          // a passenger: the seat whose ship they are aboard, else -1
    int         used;            // someone is in this seat
    int         remote;          // an online guest: their own game moves them (online.c)
} Seat;

#define SPLIT_BAR 2   // px: the black bar between split views

static Seat seat[SESSION_PLAYERS] = { [0].used = 1 };
static int  seats = 1;   // players in the game
/* Seats 0 and 1 are at the screen (player 1, and the couch's player 2);
   2 and 3 are online guests, whose views are drawn off it. Any can be empty
   but player 1's. */
#define FOR_SEATS(i) for (int i = 0; i < SESSION_PLAYERS; i++) if (seat[i].used)
static int local_seats(void) { return seat[1].used ? 2 : 1; }

static void seat_taken(int who, int on) {
    seat[who].used = on;
    session_set_present(who, on);
    seats = 0;
    for (int i = 0; i < SESSION_PLAYERS; i++) seats += seat[i].used;
    if (who == 1) input_set_players(on ? 2 : 1);
    station_mode_clear_pause_both();
}

/* The two players on foot together, close enough: one view between them
   instead of two halves. Wider apart than the window allows, it splits
   again; it only comes back together a good way inside that, so it doesn't
   flicker at the edge. */
static int   together = 0;
static float together_x, together_y;   // the tile between them

static void update_together(void) {
    int was = together;
    together = 0;
    if (!seat[1].used || seat[0].mode != MODE_STATION || seat[1].mode != MODE_STATION) return;
    if (station_map_current_for(0) != station_map_current_for(1)) return;
    float x[2], y[2];
    for (int i = 0; i < 2; i++) {
        session_use(i);
        int ok = station_mode_merge_spot(&x[i], &y[i]);
        session_use(0);
        if (!ok) return;
    }
    // How far apart, in screen pixels, against the whole window (with room for the bars).
    float dx = fabsf(x[0] - x[1]) * TILE_SCREEN, dy = fabsf(y[0] - y[1]) * TILE_SCREEN;
    float keep_w = SCREEN_WIDTH - 2 * 140, keep_h = SCREEN_HEIGHT - 2 * 170;   // stay together inside this
    float join_w = SCREEN_WIDTH - 2 * 360, join_h = SCREEN_HEIGHT - 2 * 300;   // come together inside this
    together = was ? (dx < keep_w && dy < keep_h) : (dx < join_w && dy < join_h);
    together_x = (x[0] + x[1]) * 0.5f;
    together_y = (y[0] + y[1]) * 0.5f;
}

// Whether seat i has their pause menu up (in their session).
static int seat_paused(int i) {
    session_use(i);
    int p = seat[i].mode == MODE_STATION ? station_mode_is_paused() : space_mode_is_paused();
    session_use(0);
    return p;
}

/* Someone joins (player 2 at the screen, or an online guest), from a save
   slot of theirs, while player 1 is docked: they come aboard on player 1's
   station, in its hangar, with their own ship. */
static void join_player(int who, int slot) {
    if (who <= 0 || who >= SESSION_PLAYERS || seat[who].used || seat[0].mode != MODE_STATION) return;
    session_reset(who);   // a clean session: nothing left of whoever was here last
    if (!save_load_guest(slot, who)) { SDL_Log("Player %d could not load slot %d", who + 1, slot + 1); return; }
    int station = *(int*)session_var_for(0, &world.player.station);
    session_use(who);
    world.player.station = station;
    world.player.visited |= 1u << station;
    station_mode_reset();   // in the hangar, by their ship
    session_use(0);
    seat[who] = (Seat){ .mode = MODE_STATION, .riding = -1 };
    seat_taken(who, 1);
    SDL_Log("Player %d joins from slot %d", who + 1, slot + 1);
}

/* An online guest, with the character they brought, into seat `who`: on
   player 1's station, in its hangar. Their own game runs them; here they
   are walked as it says (online_host_apply). */
static void join_remote(int who, const OnlineJoin* j) {
    session_reset(who);
    int station = *(int*)session_var_for(0, &world.player.station);
    session_use(who);
    world.player = j->player;
    world.ships = j->ships;
    world.quick = j->quick;
    world.player.station = station;
    world.player.visited |= 1u << station;
    world.cave.inside = 0;
    ship_after_load();
    gear_after_load(WORLD_VERSION);
    station_mode_reset();
    session_use(0);
    seat[who] = (Seat){ .mode = MODE_STATION, .riding = -1, .remote = 1 };
    seat_taken(who, 1);
    SDL_Log("Player %d (%s) joins online", who + 1, j->player.name);
}

/* Someone joins while player 1 flies: aboard player 1's ship, as a
   passenger. Their station, for the record, is the nearest port. */
static void join_player_flying(int who, int slot) {
    if (who <= 0 || who >= SESSION_PLAYERS || seat[who].used || seat[0].mode != MODE_SPACE || seat[0].riding >= 0) return;
    session_reset(who);
    if (!save_load_guest(slot, who)) { SDL_Log("Player %d could not load slot %d", who + 1, slot + 1); return; }
    const PlayerShip* ship = &seat[0].ship;
    int near = station_nearest(ship->x + ship->width / 2.0f, ship->y + ship->height / 2.0f);
    session_use(who);
    if (near >= 0) world.player.station = near;
    start_space_mode();
    session_use(0);
    seat[who] = (Seat){ .mode = MODE_SPACE, .riding = 0 };
    seat_taken(who, 1);
    SDL_Log("Player %d joins from slot %d, aboard player 1's ship", who + 1, slot + 1);
}

/* Versus: two players from the start menu, ship against ship. A world is
   made up for the match and nothing of it is kept: both fly the starter
   hull, out away from the ports, with nobody else coming. A ship lost is a
   point to the other; first to VERSUS_WINS. */
#define VERSUS_WINS 3
#define VERSUS_GAP  1600.0f      // between the two at the start of a round
#define VERSUS_OVER_MS 4000      // the winner's name up, then back to the menu
static int    versus = 0, versus_score[2], versus_winner = -1;
static Uint32 versus_over_at = 0;
static float  arena_x, arena_y;

// Out where the ports are furthest off, a good way from home.
static void pick_arena(void) {
    float best = -1.0f;
    for (int k = 0; k < 16; k++) {
        float a = k * 6.2831853f / 16.0f;
        float x = station_x(0) + cosf(a) * 9000.0f, y = station_y(0) + sinf(a) * 9000.0f;
        float near = 1e30f;
        for (int st = 0; st < GEO_STATION_COUNT; st++) {
            float dx = station_x(st) - x, dy = station_y(st) - y;
            if (dx * dx + dy * dy < near) near = dx * dx + dy * dy;
        }
        if (near > best) { best = near; arena_x = x; arena_y = y; }
    }
}

// Both whole again, armed, facing each other across the gap.
static void versus_round(void) {
    for (int i = 0; i < 2; i++) {
        session_use(i);
        Ship* sh = ship_get();
        if (sh) { sh->hull = ship_max_hull(); sh->shield = ship_shield_capacity(); }
        ship_add_ammo(ship_ammo_capacity() - ship_ammo());
        seat[i].wrecked_at = 0;
        seat[i].wreck_showing = seat[i].wreck_towed = 0;
        seat[i].action = SPACE_ACTION_NONE;
        space_mode_versus_place(&seat[i].ship, arena_x + (i ? VERSUS_GAP : -VERSUS_GAP) / 2.0f, arena_y,
                                i ? 3.14159265f : 0.0f);
    }
    session_use(0);
    vfx_clear(VFX_SPACE);
    space_mode_clear_shots();
}

/* The starter hull carries no gun: a cannon on every hardpoint, from the
   outfitter's own list, paid for out of a purse made for it. */
static void arm_for_versus(void) {
    for (int i = 0; i < ship_store_count(); i++) {
        const StoreItem* item = ship_store_get(i);
        if (item->kind != STORE_PART || item->part.type != MODULE_CANNON) continue;
        for (int n = 0; n < 4; n++) {   // as many as there are hardpoints it fits
            credits_add(item->price);
            if (!ship_store_buy(i) || !ship_install(item)) break;
        }
    }
    credits_init(0);
    ship_add_ammo(ship_ammo_capacity() - ship_ammo());
}

static void start_versus(void) {
    save_set_writing(0);
    session_use(0);
    new_world("Player 1", appearance_plain(LOOK_PILOT));
    arm_for_versus();
    session_copy_current(1);
    session_use(1);
    snprintf(world.player.name, sizeof(world.player.name), "Player 2");
    session_use(0);
    space_mode_drop_field();
    space_mode_set_versus(1);
    for (int i = 0; i < 2; i++) {
        session_use(i);
        seat[i] = (Seat){ .mode = MODE_SPACE, .riding = -1, .used = 1 };
        start_space_mode();
        init_space_mode(&seat[i].ship);
    }
    session_use(0);
    seat_taken(1, 1);
    pick_arena();
    versus = 1;
    versus_score[0] = versus_score[1] = 0;
    versus_winner = -1;
    versus_over_at = 0;
    versus_round();
    SDL_Log("Versus: first to %d", VERSUS_WINS);
}

// Back to the start menu: both players' state as it was before the match.
static void end_versus(void) {
    space_mode_set_versus(0);
    space_mode_drop_field();
    vfx_clear(VFX_SPACE);
    session_use(1);
    session_reset(0);
    session_use(0);
    session_reset(1);
    seat[0] = (Seat){ .mode = MODE_STATION, .riding = -1, .used = 1 };
    seat[1] = (Seat){ .mode = MODE_STATION, .riding = -1 };
    seat_taken(1, 0);
    save_set_writing(1);
    versus = 0;
}

/* After each seat's update, in versus: a lost ship scores for the other once
   its wreck has been seen; a match won, or Exit from either pause menu, ends
   it. Returns 1 when the match is over. */
static int versus_after_update(void) {
    for (int i = 0; i < 2; i++) if (seat[i].action == SPACE_ACTION_EXIT) return 1;
    if (versus_over_at) return SDL_GetTicks() - versus_over_at > VERSUS_OVER_MS;
    int lost = -1;
    for (int i = 0; i < 2; i++) if (seat[i].wreck_towed) lost = i;
    if (lost < 0) return 0;
    int scorer = 1 - lost;
    if (++versus_score[scorer] >= VERSUS_WINS) {
        versus_winner = scorer;
        versus_over_at = SDL_GetTicks() | 1;
        seat[lost].wreck_towed = 0;
        seat[lost].wreck_showing = 1;   // the wreck stays up under the result
        return 0;
    }
    versus_round();
    return 0;
}

/* Passengers of seat `pilot` get off with them, in their own sessions:
   docked (at the pilot's port), down into the cave they landed on, or
   towed in after a wreck (or the pilot gone). */
enum { OFF_DOCK, OFF_LAND, OFF_TOW };
static void riders_off(int pilot, int how, float x, float y) {
    int port = *(int*)session_var_for(pilot, &world.player.station);
    int was = session_current();
    FOR_SEATS(k) {
        if (seat[k].riding != pilot) continue;
        session_use(k);
        seat[k].riding = -1;
        seat[k].mode = MODE_STATION;
        if (how == OFF_LAND) {
            cave_land(x, y);   // into the one the pilot is in
            station_mode_enter_cave();
        } else {
            world.player.station = how == OFF_DOCK ? port : station_nearest(x, y);
            station_mode_reset();
        }
        session_use(was);
    }
}

// A visitor goes home: their character back to their own slot, as they stand.
static void leave_player(int who) {
    if (who <= 0 || who >= SESSION_PLAYERS || !seat[who].used) return;
    // Anyone aboard their ship: towed in with it gone.
    if (seat[who].mode == MODE_SPACE && seat[who].riding < 0)
        riders_off(who, OFF_TOW, seat[who].ship.x + seat[who].ship.width / 2.0f, seat[who].ship.y + seat[who].ship.height / 2.0f);
    session_use(who);
    int docked = seat[who].mode == MODE_STATION;   // a passenger in flight is not banked either
    combat_end();   // out of any fight (the others' go on)
    if (cave_is_inside()) cave_leave();
    deep_drop();
    if (station_skip_asked_by() == who) station_skip_drop();   // their question goes with them
    session_use(0);
    if (docked) save_write_guest_for(who);   // a run in flight is not banked, as for anyone
    save_end_guest(who);
    session_reset(who);
    seat[who] = (Seat){ .riding = -1 };
    seat_taken(who, 0);
    station_skip_recount();   // they may have been the last to answer
    SDL_Log("Player %d leaves", who + 1);
}

/* What seat i's frame asked for: a launch, a dock, a landing, a wreck, a quit.
   Runs in their session. Returns 1 if player 2 is leaving. */
static int seat_after_update(int i, int* running) {
    Seat* st = &seat[i];
    if (st->mode == MODE_STATION) {
        if (station_take_quit_request()) *running = 0;
        if (station_take_leave_request()) return 1;

        // Walking into the hangar is the only way out to space now.
        if (station_take_launch_request()) {
            start_space_mode();
            init_space_mode(&st->ship);
            st->bounty_at_launch = bounty_get();
            st->mode = MODE_SPACE;
            // Whoever said they'd ride with you, on this station with you, comes aboard.
            int map = station_map_current();
            FOR_SEATS(k) {
                if (k == i || seat[k].mode != MODE_STATION) continue;
                session_use(k);
                if (station_mode_ride_with() == i && station_map_current() == map && !station_map_is_away()) {
                    station_mode_board_other();
                    start_space_mode();
                    seat[k].mode = MODE_SPACE;
                    seat[k].riding = i;
                }
                session_use(i);
            }
            // The interact press is spent here, so space mode does not read
            // it again as a docking request on the same frame.
            input_consume_edges();
        }
        return 0;
    }
    if (st->riding >= 0) {   // a passenger: only their pause menu is theirs
        if (st->action == SPACE_ACTION_EXIT) {
            if (i > 0) return 1;
            *running = 0;
        }
        if (seat[st->riding].mode != MODE_SPACE) st->riding = -1;   // shouldn't be: off with the pilot
        return 0;
    }
    PlayerShip* ship = &st->ship;
    int alone_out = 1;   // the only ship out there
    FOR_SEATS(k) if (k != i && seat[k].mode == MODE_SPACE) alone_out = 0;
    if (st->wreck_towed) {
        // Ship destroyed: contracts and hull are both forfeit. You are
        // towed to the nearest port still standing. Together, the
        // contracts are both of yours, and stay.
        st->wrecked_at = 0;
        if (alone_out) vfx_clear(VFX_SPACE);
        float wx = ship->x + ship->width / 2.0f;
        float wy = ship->y + ship->height / 2.0f;
        world.player.station = station_nearest(wx, wy);
        if (seats == 1) mission_abandon_all();
        ship_destroy();
        mission_board_generate();
        station_mode_reset();
        st->mode = MODE_STATION;
        riders_off(i, OFF_TOW, wx, wy);
        save_write();
    } else if (st->action == SPACE_ACTION_REDOCK) {
        // Word of the run starts at the port you came home to.
        int home = world.player.station;
        daily_report_kills(home, ship->pirates_eliminated);
        daily_report_crime(home, bounty_get() - st->bounty_at_launch);

        // Nothing is paid for docking: contracts are turned in at the desks.
        mission_board_generate();
        station_mode_reset();
        st->mode = MODE_STATION;
        riders_off(i, OFF_DOCK, 0.0f, 0.0f);
        save_write();
    } else if (st->action == SPACE_ACTION_LAND) {
        // Down onto the rock and in, on foot.
        float lx = ship->x + ship->width / 2.0f, ly = ship->y + ship->height / 2.0f;
        cave_land(lx, ly);
        station_mode_enter_cave();
        st->mode = MODE_STATION;
        input_consume_edges();
        riders_off(i, OFF_LAND, lx, ly);
        save_write();
    } else if (st->action == SPACE_ACTION_EXIT) {
        if (i > 0) return 1;   // player 2's "exit" is going home
        *running = 0;
    }
    return 0;
}

/* Over a player's view: what they are waiting on (the other's question, a
   pause), and the versus score. */
static void draw_waiting_on(SDL_Renderer* renderer, TTF_Font* font, int v, int in_menu, int pause_both) {
    // Over a player's view: what they are waiting on.
    const char* says = NULL;
    char line[160];
    if (!in_menu && v == 1 && !input_controller_connected_for(1)) says = "Player 2: press A on a controller";
    else if (!in_menu && seats > 1 && station_skip_waiting_on(v)) {
        snprintf(line, sizeof(line), "%s  Yes: confirm   No: back", station_skip_question());
        says = line;
    }
    else if (!in_menu && pause_both >= 0 && pause_both != v) {
        snprintf(line, sizeof(line), "Paused by player %d", pause_both + 1);
        says = line;
    }
    if (!in_menu && versus) {
        // The score, top middle, yours first.
        char score[48];
        snprintf(score, sizeof(score), "You %d   Them %d   (first to %d)", versus_score[v],
                 versus_score[1 - v], VERSUS_WINS);
        int tw = 0, th = 0;
        TTF_SizeText(font, score, &tw, &th);
        draw_text(renderer, font, score, VIEW_WIDTH / 2 - tw / 2, 80, SKIN_ACCENT, 0);
        if (versus_over_at && !says) {
            if (versus_winner == v)
                snprintf(line, sizeof(line), "You win, %d to %d", versus_score[v], versus_score[1 - v]);
            else
                snprintf(line, sizeof(line), "Player %d wins, %d to %d", versus_winner + 1,
                         versus_score[versus_winner], versus_score[v]);
            says = line;
        }
    }
    if (says) {
        int tw = 0, th = 0;
        TTF_SizeText(font, says, &tw, &th);
        SDL_Rect back = { VIEW_WIDTH / 2 - tw / 2 - 24, VIEW_HEIGHT / 2 - th / 2 - 14, tw + 48, th + 28 };
        skin_panel(renderer, back, SKIN_CARD, 235);
        draw_text(renderer, font, says, back.x + 24, back.y + 14, SKIN_ACCENT, 0);
    }
}

/* Every path is from the game's own folder (assets/...). Started from
   elsewhere -- a shortcut, a file manager, another directory -- go there:
   the exe's own folder, or up from it to the one with the assets (the repo's
   build/win64/game.exe plays from the repo as it is). */
static int assets_here(void) {
    FILE* f = fopen("assets/fonts/VCR_OSD_MONO_1.001.ttf", "rb");
    if (f) fclose(f);
    return f != NULL;
}
static int go_to(const char* dir) {
#ifdef _WIN32
    return _chdir(dir) == 0;
#else
    return chdir(dir) == 0;
#endif
}
static void find_game_folder(void) {
    if (assets_here()) return;
    char* base = SDL_GetBasePath();
    if (!base) return;
    if (go_to(base) && !assets_here() && go_to("..") && !assets_here() && go_to("..") && !assets_here())
        SDL_Log("No assets found near %s", base);
    SDL_free(base);
}

/* Online: a code for guests to give, easy to read out (no 0/O, 1/I). */
static void make_code(char* out, size_t size) {
    static const char LETTERS[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    size_t n = size - 1 < 6 ? size - 1 : 6;
    for (size_t i = 0; i < n; i++) out[i] = LETTERS[(unsigned)rand() % (sizeof(LETTERS) - 1)];
    out[n] = 0;
}

/* Joining someone's game: "Connecting..." until their world has come, or
   why not. Returns 1 when it is here to load; 0 (after showing why) if not. */
static int wait_for_host(SDL_Renderer* renderer, TTF_Font* font, const char* where) {
    Uint32 failed_at = 0;
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) return 0;
            if (failed_at && (e.type == SDL_KEYDOWN || e.type == SDL_CONTROLLERBUTTONDOWN)) return 0;
            input_handle_event(&e);
        }
        online_guest_frame();
        int st = online_join_state();
        if (st == ONLINE_READY) return 1;
        if (st == ONLINE_FAILED && !failed_at) failed_at = SDL_GetTicks();
        if (failed_at && SDL_GetTicks() - failed_at > 15000) return 0;
        char line[200];
        if (st == ONLINE_FAILED) snprintf(line, sizeof(line), "%s  (any key)", online_join_error());
        else snprintf(line, sizeof(line), "%s %s...", st == ONLINE_WAITING ? "Joining" : "Connecting to", where);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        int tw = 0, th = 0;
        TTF_SizeText(font, line, &tw, &th);
        draw_text(renderer, font, line, (SCREEN_WIDTH - tw) / 2, (SCREEN_HEIGHT - th) / 2, (SDL_Color){ 220, 232, 255, 255 }, 0);
        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }
}

int main(int argc, char** argv) {
    find_game_folder();
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
    if (TTF_Init() < 0) {
        fprintf(stderr, "TTF_Init failed: %s\n", TTF_GetError());
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow("Kepler Belt",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_SHOWN);
    /* Presented in step with the display, or the picture tears as it scrolls.
       The game moves a step a frame, so that is right as it stands only on a
       display of about 60 Hz: anything faster, or no vsync at all, and the
       loop below keeps time itself. */
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    int pace_frames = 1;
    {
        SDL_RendererInfo info;
        SDL_DisplayMode mode;
        int vsync = SDL_GetRendererInfo(renderer, &info) == 0 && (info.flags & SDL_RENDERER_PRESENTVSYNC);
        int hz = SDL_GetWindowDisplayMode(window, &mode) == 0 ? mode.refresh_rate : 0;
        pace_frames = !vsync || hz <= 0 || hz > 75;
    }

    TTF_Font* font = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", 24);
    if (!font) {
        fprintf(stderr, "Failed to load font: %s\n", TTF_GetError());
        return 1;
    }

    srand((unsigned)time(NULL));
    input_init();
    /* Online, from the command line for now:
         --host [port] [code]          open this game to guests
         --join host[:port] code [n]   join someone's, bringing save slot n (1 on)
         --load n                      straight into save slot n, past the menu */
    int host_port = 0;
    char host_code[16] = "";
    char join_host[128] = "";
    int join_port = NET_PORT_DEFAULT, join_slot = 0, load_slot = -1;
    const char* join_code = "";
    for (int a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--host")) {
            host_port = NET_PORT_DEFAULT;
            if (a + 1 < argc && isdigit((unsigned char)argv[a + 1][0])) host_port = atoi(argv[++a]);
            if (a + 1 < argc && argv[a + 1][0] != '-') snprintf(host_code, sizeof(host_code), "%s", argv[++a]);
        } else if (!strcmp(argv[a], "--load") && a + 1 < argc) {
            load_slot = atoi(argv[++a]) - 1;
        } else if (!strcmp(argv[a], "--join") && a + 1 < argc) {
            snprintf(join_host, sizeof(join_host), "%s", argv[++a]);
            // host:port, but an IPv6 address is all colons: only one colon is a port.
            char* colon = strrchr(join_host, ':');
            if (colon && colon == strchr(join_host, ':')) { join_port = atoi(colon + 1); *colon = 0; }
            if (join_host[0] == '[') {   // [v6]:port
                memmove(join_host, join_host + 1, strlen(join_host));
                char* close = strchr(join_host, ']');
                if (close) { if (close[1] == ':') join_port = atoi(close + 2); *close = 0; }
            }
            if (a + 1 < argc && argv[a + 1][0] != '-') join_code = argv[++a];
            if (a + 1 < argc && isdigit((unsigned char)argv[a + 1][0])) join_slot = atoi(argv[++a]) - 1;
        }
    }
    if (host_port) {
        if (!host_code[0]) make_code(host_code, sizeof(host_code));
        if (!online_host_open(host_port, host_code)) SDL_Log("Online: port %d won't open", host_port);
    }

    // Start at the menu: continue a character, or make a new one, to its song.
    music_init();
    start_menu_open();
    music_play_menu();
    int in_menu = 1;
    for (int i = 0; i < SESSION_PLAYERS; i++) seat[i].riding = -1;
    if (load_slot >= 0 && !join_host[0]) {
        save_use_slot(load_slot);
        if (load_world()) {
            in_menu = 0;
            seat[0].mode = MODE_STATION;
            seat[0].riding = -1;
            music_play_game(1500);
        } else {
            SDL_Log("Slot %d won't load", load_slot + 1);
        }
    }
    if (join_host[0]) {
        char where[160];
        snprintf(where, sizeof(where), "%s port %d", join_host, join_port);
        int seat_no;
        const World* hw;
        if (online_join(join_host, join_port, join_code, join_slot) && wait_for_host(renderer, font, where) &&
            (hw = online_join_world(&seat_no)) != NULL) {
            save_use_slot(join_slot);
            load_host_world(hw);
            online_join_playing();
            in_menu = 0;
            seat[0].mode = MODE_STATION;
            seat[0].riding = -1;
            music_play_game(1500);
            SDL_Log("Online: joined %s as player %d", where, seat_no + 1);
        } else {
            online_guest_leave();
        }
    }
    int running = 1;

    Uint32 last_time = SDL_GetTicks();
    Uint32 clock_last = last_time;   // the game clock's own: start of the last frame

    while (running) {
        SDL_Event event;

        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = 0;
            input_handle_event(&event);
            if (in_menu) start_menu_handle_event(&event);
            if (!in_menu && seat[0].mode == MODE_STATION) decorate_mode_handle_event(&event);
            if (!in_menu && seat[0].mode == MODE_STATION) home_deco_handle_event(&event);
        }

        /* Flying, the mouse is the stick: held to the window and read as
           movement. Anywhere else, or paused, it is a pointer again. The
           mouse is player 1's. */
        {
            int looking = 0;
            if (!in_menu && seat[0].mode == MODE_STATION) {
                int was = session_current();
                session_use(0);
                looking = station_mode_wants_mouse();
                session_use(was);
            }
            SDL_bool capture = ((!in_menu && seat[0].mode == MODE_SPACE && seat[0].riding < 0 && !space_mode_is_paused() &&
                                 !seat[0].ship.destroyed) || looking) ? SDL_TRUE : SDL_FALSE;
            if (SDL_GetRelativeMouseMode() != capture) SDL_SetRelativeMouseMode(capture);
            input_set_flying(capture == SDL_TRUE && !looking);   // looking about on foot is not flying
            if (seat[1].used) {
                session_use(1);
                input_set_flying_for(1, seat[1].mode == MODE_SPACE && seat[1].riding < 0 &&
                                        !space_mode_is_paused() && !seat[1].ship.destroyed);
                session_use(0);
            }
        }
        input_update();
        online_host_frame();
        online_guest_frame();
        if (!in_menu && online_join_state() == ONLINE_FAILED) {
            // The host is gone: your character as it stands, and back to the menu.
            SDL_Log("Online: %s", online_join_error());
            save_write();
            save_set_online_guest(-1);
            online_guest_leave();
            in_menu = 1;
            start_menu_open();
            music_play_menu();
        }
        // Player 2 in, without a controller yet: the first free one to press A or Start is theirs.
        if (seat[1].used && !input_controller_connected_for(1)) input_claim_pad(1);
        people_motion_frame();   // the frame's count, for moving each station's people once
        combat_frame();          // and each fight on foot

        // One clock for both modes. A long stall (a dragged window) is not
        // counted, so the world never lurches forward by hours.
        // Measured start to start: last_time is reset after the frame's pacing
        // delay, so it would leave out nearly the whole frame.
        Uint32 frame_start = SDL_GetTicks();
        float frame_seconds = (frame_start - clock_last) / 1000.0f;
        clock_last = frame_start;
        // Alone, your pause stops the clock; together only "pause both" does.
        int pause_both = seats > 1 ? station_mode_pause_both() : -1;
        if (pause_both >= 0 && !seat_paused(pause_both)) { station_mode_clear_pause_both(); pause_both = -1; }
        int paused = in_menu      ? 1
                   : seats > 1    ? pause_both >= 0
                                  : seat_paused(0);
        // A guest's clock is the host's (online.c); the world's goings-on are the host's to run.
        if (!paused && !online_guest()) clock_tick(frame_seconds > 0.25f ? 0.25f : frame_seconds);
        if (!in_menu && !online_guest()) refine_update();   // the refiners work on the clock
        if (!in_menu && !online_guest()) daily_catch_up();   // nothing happens until midnight

        // DEBUG: instant cash for trying out equipment. Delete this block, the
        // `debug_credits` field, and its bindings in input.c when done testing.
        if (input_get()->debug_credits && !in_menu) {
            credits_add(DEBUG_CREDIT_GRANT);
            SDL_Log("DEBUG: +%d credits (balance %d)", DEBUG_CREDIT_GRANT, credits_get());
        }

        /* The frame in three parts: each player's mode is updated, then drawn,
           then whatever it asked for (a launch, a dock, a load) is done. Drawing
           is kept apart so a frame can be drawn more than once. Each player's
           update and drawing run in their own session (session.h), at the size
           of their own view (view.h). */
        StartChoice choice = START_NOTHING;
        int view_w = local_seats() > 1 ? SCREEN_WIDTH / 2 : SCREEN_WIDTH;   // at the screen; online, the whole
        if (in_menu) {
            choice = start_menu_update(input_get());
        } else {
            int world_turn = 1;   // the first player on foot moves the world's own things
            online_host_apply();    // online guests where their games say
            online_guest_apply();   // and, as a guest, everyone else
            FOR_SEATS(i) {
                Seat* st = &seat[i];
                st->action = SPACE_ACTION_NONE;
                st->wreck_showing = st->wreck_towed = 0;
                if (st->remote) continue;   // their own game runs them
                // Everything stopped by the other: only they move, in their pause menu.
                if (pause_both >= 0 && pause_both != i) continue;
                // The other wants to sleep or wait: this player's yes or no, and
                // that press is spent on it.
                if (seats > 1 && station_skip_waiting_on(i)) {
                    const InputState* in = input_get_for(i);
                    if (in->menu_confirm || in->menu_cancel) {
                        station_skip_answer_by(i, in->menu_confirm);
                        input_consume_edges_for(i);
                    }
                }
                session_use(i);
                view_set_size(i < 2 ? view_w : SCREEN_WIDTH, SCREEN_HEIGHT);
                const InputState* in = input_get_for(i);
                if (st->mode == MODE_STATION) {
                    station_mode_set_world_turn(world_turn);
                    world_turn = 0;
                    update_station_mode(in);
                } else if (st->mode == MODE_SPACE && st->riding >= 0) {
                    st->action = update_space_passenger(in);
                } else if (st->mode == MODE_SPACE) {
                    /* Flying: the hull is gone. It comes apart for a moment on
                       screen before the tow: a blast where it was, and the field
                       going on without you. With every port gone there is
                       nothing to return to, so the run simply never ends. That
                       is the whole joke. */
                    PlayerShip* ship = &st->ship;
                    if (ship->destroyed && station_any_alive() && st->wrecked_at == 0) {
                        st->wrecked_at = SDL_GetTicks() | 1;
                        if (ship_is_owned())   // your hull breaking up, as its yard drew it
                            shipfx_wreck(ship_look_hull(ship_look_of(ship_get()))->path, 0,
                                         ship->x + ship->width / 2.0f, ship->y + ship->height / 2.0f, ship->z,
                                         0.0f, 0.0f, 0.0f, ship->angle);
                        vfx_height(ship->z, 0.0f);
                        vfx_blast(VFX_SPACE, ship->x + ship->width / 2.0f, ship->y + ship->height / 2.0f,
                                  0.0f, 0.0f, 1.0f);
                    }
                    if (versus && versus_over_at && ship->destroyed)
                        st->wreck_showing = 1;
                    else if (ship->destroyed && station_any_alive() && SDL_GetTicks() - st->wrecked_at < 1800)
                        st->wreck_showing = 1;
                    else if (ship->destroyed && station_any_alive())
                        st->wreck_towed = 1;
                    else
                        st->action = update_space_mode(ship, in);
                }
                session_use(0);
            }
            online_host_send();   // everyone's whereabouts, to the guests
            // The field out there, once, round every ship still flying.
            if (pause_both < 0) {
                PlayerShip* flying[SESSION_PLAYERS];
                int who[SESSION_PLAYERS], n = 0;
                FOR_SEATS(i)
                    if (seat[i].mode == MODE_SPACE && seat[i].riding < 0 && !seat[i].ship.destroyed) {
                        flying[n] = &seat[i].ship; who[n] = i; n++;
                    }
                if (n > 0) space_mode_update_field(flying, who, n);
            }
        }
        view_window_size();

        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);

        if (!in_menu) update_together(); else together = 0;
        view_set_merged(together);
        station_draw_share_camera(together, together_x, together_y);
        int view_count = in_menu ? 1 : local_seats();   // the online seats' views are drawn off the screen
        view_frame_begin();
        // TRYING OUT: the whole frame through the retro filter (F7), anywhere.
        // Once for the whole window, however many views are on it.
        int retro = retro_begin(renderer);
        if (together) {
            // One view of the deck for both, then each one's bars and menus on their half.
            view_begin(renderer, 0, (SDL_Rect){ 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT }, 1);
            draw_station_mode_world(renderer, font);
            session_use(1);
            draw_station_mode_overlay(renderer, font);
            session_use(0);
            view_end(renderer);
            for (int v = 0; v < 2; v++) {
                view_begin_over(renderer, v, (SDL_Rect){ v * SCREEN_WIDTH / 2, 0, SCREEN_WIDTH / 2, SCREEN_HEIGHT }, v == 0);
                session_use(v);
                draw_station_mode_ui(renderer, font);
                draw_waiting_on(renderer, font, v, 0, pause_both);
                session_use(0);
                view_end(renderer);
            }
            view_count = 0;   // drawn
        }
        for (int v = 0; v < view_count; v++) {
            SDL_Rect area = view_count == 1 ? (SDL_Rect){ 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT }
                                            : (SDL_Rect){ v * SCREEN_WIDTH / 2, 0, SCREEN_WIDTH / 2, SCREEN_HEIGHT };
            view_begin(renderer, v, area, v == 0);
            session_use(v);
            Seat* st = &seat[v];
            if (in_menu) {
                start_menu_draw(renderer, font);
            } else if (st->mode == MODE_STATION) {
                draw_station_mode(renderer, font);
            } else if (st->mode == MODE_SPACE) {
                // A passenger sees what the pilot sees, then their own menu over it.
                int pilot = st->riding >= 0 ? st->riding : v;
                const Seat* ps = &seat[pilot];
                if (pilot != v) session_use(pilot);
                if (!retro) pixelgrid_begin(renderer);   // TRYING OUT (F6): the frame on a coarse pixel grid
                if (ps->wreck_showing)    space_mode_draw_wreck(&ps->ship, renderer, font);
                else if (!ps->wreck_towed) draw_space_mode(&ps->ship, renderer, font);
                if (!retro) pixelgrid_end(renderer, font);
                if (pilot != v) {
                    session_use(v);
                    draw_space_passenger(renderer, font, pilot);
                }
            }
            draw_waiting_on(renderer, font, v, in_menu, pause_both);
            session_use(0);
            view_end(renderer);
        }
        retro_end(renderer, font);
        if (online_hosting()) {
            // Open to guests: what they need to join, small, bottom right.
            char line[96];
            snprintf(line, sizeof(line), "Online: port %d  code %s  guests %d", online_host_port(), online_host_code(),
                     online_host_guests());
            int tw = 0, th = 0;
            TTF_SizeText(font, line, &tw, &th);
            draw_text(renderer, font, line, SCREEN_WIDTH - tw - 16, SCREEN_HEIGHT - th - 10, (SDL_Color){ 150, 150, 160, 255 }, 0);
        }
        /* Split: a thin black bar down the middle, so the two halves read
           as two screens. Drawn last, over the filtered frame, so it stays
           sharp and black. */
        if (view_count > 1 && !together) {
            SDL_Rect bar = { SCREEN_WIDTH / 2 - SPLIT_BAR / 2, 0, SPLIT_BAR, SCREEN_HEIGHT };
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderFillRect(renderer, &bar);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        }

        if (in_menu) {
            if (choice == START_QUIT) running = 0;
            if (choice == START_CONTINUE) {
                save_use_slot(start_menu_slot());
                if (load_world()) { in_menu = 0; seat[0].mode = MODE_STATION; seat[0].riding = -1; }
            }
            if (choice == START_VERSUS) {
                start_versus();
                in_menu = 0;
            }
            if (choice == START_NEW) {
                save_use_slot(start_menu_slot());
                new_world(start_menu_name(), start_menu_look());
                station_mode_reset();
                save_write();
                in_menu = 0;
                seat[0].mode = MODE_STATION;
                seat[0].riding = -1;
            }
            // The confirm press is spent here, not on whatever is in front of you.
            if (!in_menu) {
                input_consume_edges();
                music_play_game(1500);   // the menu's song fades, the game's comes in
            }
        } else if (versus) {
            if (versus_after_update()) {
                end_versus();
                in_menu = 1;
                start_menu_open();
                music_play_menu();
            }
        } else {
            for (int i = 0; i < SESSION_PLAYERS && running; i++) {
                if (!seat[i].used || seat[i].remote) continue;
                session_use(i);
                int leaving = seat_after_update(i, &running);
                session_use(0);
                if (leaving) leave_player(i);
            }
            if (running) {
                // Online guests asking in, and those gone.
                OnlineJoin j;
                while (online_host_take_join(&j)) {
                    int free = -1;
                    for (int s = 2; s < SESSION_PLAYERS && free < 0; s++) if (!seat[s].used) free = s;
                    if (seat[0].mode != MODE_STATION) online_host_refuse(j.id, "The host is out flying: try again once they've docked.");
                    else if (free < 0) online_host_refuse(j.id, "The game is full.");
                    else { join_remote(free, &j); online_host_seat(j.id, free); }
                }
                int gone;
                while ((gone = online_host_take_leave()) >= 0) leave_player(gone);
                // Player 1 asking a second player in.
                int slot = station_take_join_request();
                if (slot >= 0) join_player(1, slot);
                slot = space_take_join_request();
                if (slot >= 0) join_player_flying(1, slot);
            }
            // Nobody flying: the field goes, and the next launch makes a new one.
            int anyone_out = 0;
            FOR_SEATS(i) if (seat[i].mode == MODE_SPACE) anyone_out = 1;
            if (!anyone_out && space_mode_field_live()) space_mode_drop_field();
        }

        SDL_RenderPresent(renderer);
        /* The song for the room: down the underways, the fight's song, all
           the time, fights or none; else the asteroid's, if anyone is walking
           about on one (its fights leave it be too); else a fight's, wherever
           either of you is in one; else the game's (stations, and flying,
           till space has its own). */
        if (!in_menu) {
            int fight = 0, cave = 0, deep = 0;
            FOR_SEATS(i) {
                session_use(i);
                if ((seat[i].mode == MODE_STATION && combat_active()) ||
                    (seat[i].mode == MODE_SPACE && seat[i].riding < 0 && space_mode_in_combat())) fight = 1;
                if (seat[i].mode == MODE_STATION && station_map_is_deep()) deep = 1;
                else if (seat[i].mode == MODE_STATION && station_map_is_away()) cave = 1;
                session_use(0);
            }
            if (deep)       music_play_underway(1500);
            else if (cave)  music_play_asteroid(1500);
            else if (fight) music_play_combat();
            else            music_play_game(1500);
        }
        music_update();
        tap_frame_end();   // what was drawn is what a click lands on

        Uint32 frame_time = SDL_GetTicks() - last_time;
        if (pace_frames && frame_time < 16) SDL_Delay(16 - frame_time);
        last_time = SDL_GetTicks();
    }

    // Docked is the only safe place to stop; a run in flight is not banked.
    // Player 2's character goes home with it, as they stand.
    if (!in_menu && seat[0].mode == MODE_STATION) save_write();
    else if (!in_menu && seats > 1) save_write_guest();

    online_shutdown();
    input_shutdown();
    view_shutdown();
    render_shutdown();          // the pinned camera's offscreen target
    view3d_shutdown();      // and the 3D view's atlas
    cockpit_shutdown();
    skin_shutdown();
    vfx_shutdown();
    sprite_shutdown();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    TTF_CloseFont(font);
    music_shutdown();
    TTF_Quit();
    SDL_Quit();
    return 0;
}

