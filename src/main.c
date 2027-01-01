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
#include "arms.h"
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
#include "display.h"
#include "fp_view.h"
#include "online.h"
#include "rest.h"
#include "intro.h"
#include "net.h"
#include "rewind.h"
#include "lock.h"
#include "bay.h"
#include "collision.h"
#include "ship_wear.h"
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
    memset(&world.ship_decor, 0, sizeof(world.ship_decor));   // every ship as its yard made it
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
    // Your ships' furniture is your own, from your own slot (the host never needs it).
    memset(&world.ship_decor, 0, sizeof(world.ship_decor));
    save_read_ship_decor(online_guest_slot(), &world.ship_decor);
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
    /* Out flying, but up from the helm (or a passenger's seat) and walking
       about inside the ship: on foot (MODE_STATION), on the ship's map. A
       pilot's ship flies on without them, on `held`: no hands on anything,
       but the throttle lever where it was. */
    int         aboard;
    InputState  held;
    /* At the helm of someone else's ship (`riding` is whose): its owner up
       and about inside, its flight is theirs to fly, on `drive` (their hands
       on it this frame). */
    int         driving;
    InputState  drive;
    /* The remote turret: this ship has one with a weapon in it (seen in the
       owner's last update); and, at one, where its gunner is aiming -- held
       in the world's own terms, so the ship turning under it doesn't move it,
       kept to the half of the sky above the hull. */
    int         turrets;        // a bit for each turret armed and on (ship.h TURRET_MAX)
    Vec3        turret_dir;
    Vec3        turret_up;      // the gunner's view's up, carried along with the aim (no flip straight up)
    int         turret_aimed;   // turret_dir set since they sat down
    int         turret_at;      // which turret they're at (their chair), -1 for none
    int         turret_fire;    // an online guest's trigger on it (their game says)
    int         chair;          // the passenger chair they're in out there, counted per ship (-1)
    /* In a passenger's seat of their own ship, out there: nobody at the
       helm (it flies on as with the owner up and about, on `held`), the
       view out ahead, and getting up is all that's theirs. */
    int         own_seat;
} Seat;

#define SPLIT_BAR 2   // px: the black bar between split views


static Seat seat[SESSION_PLAYERS] = { [0].used = 1 };
static int  seats = 1;   // players in the game

/* Each ship's gunners, by turret: whoever sits in passenger chair k is at
   turret k (main's chairs go in seat order, as these do), or -1. An online
   guest's aim is their game's: it comes with where they sit. */
static int gunner_of[SESSION_PLAYERS][TURRET_MAX];

/* The turret's reach: the hemisphere above the hull. An aim that falls out
   of it (the ship rolled under it) comes to the nearest edge. */
static Vec3 turret_keep(const PlayerShip* ship, Vec3 dir) {
    const float EDGE = 0.03f;   // just over the horizon
    float h = v3dot(dir, ship->up);
    if (h < EDGE) dir = v3add(dir, v3scale(ship->up, EDGE - h));
    return v3norm(dir);
}

/* The gunners, found and their aim moved, before anyone's ship flies: the
   stick (or the mouse) swings it about the gunner's own view, at the same
   speed wherever it points. The view's up goes along with the aim, so
   nothing flips looking straight up; away from straight up it rolls slowly
   back level with the hull. */
static void turret_gunners(float dt) {
    int chairs[SESSION_PLAYERS] = { 0 };
    for (int p = 0; p < SESSION_PLAYERS; p++) for (int t = 0; t < TURRET_MAX; t++) gunner_of[p][t] = -1;
    if (dt > 0.05f) dt = 0.05f;
    for (int k = 0; k < SESSION_PLAYERS; k++) {
        Seat* g = &seat[k];
        g->turret_at = -1;
        g->chair = -1;
        if (!g->used || g->mode != MODE_SPACE) { g->turret_aimed = 0; continue; }
        int p = g->own_seat ? k : g->riding >= 0 && !g->driving ? g->riding : -1;
        int chair = p >= 0 ? chairs[p]++ : -1;
        if (p >= 0 && k == 0 && online_guest() && online_guest_chair() >= 0) chair = online_guest_chair();   // the host counts them all
        g->chair = chair;
        if (p < 0 || chair >= TURRET_MAX || !(seat[p].turrets & (1 << chair))) { g->turret_aimed = 0; continue; }
        gunner_of[p][chair] = k;
        g->turret_at = chair;
        if (g->remote) continue;   // aimed in their own game
        const PlayerShip* ship = &seat[p].ship;
        if (!g->turret_aimed) {   // sat down: up and ahead to start
            g->turret_dir = v3norm(v3add(ship->fwd, v3scale(ship->up, 0.35f)));
            g->turret_up = ship->up;
            g->turret_aimed = 1;
        }
        const InputState* in = input_get_for(k);
        Vec3 f = g->turret_dir;
        Vec3 up = v3sub(g->turret_up, v3scale(f, v3dot(g->turret_up, f)));
        if (v3len(up) < 1e-3f) up = v3sub(ship->fwd, v3scale(f, v3dot(ship->fwd, f)));
        up = v3norm(up);
        // Level again, slowly, wherever the hull's up shows clearly across the view.
        Vec3 level = v3sub(ship->up, v3scale(f, v3dot(ship->up, f)));
        if (v3len(level) > 0.3f) {
            level = v3norm(level);
            float roll = atan2f(v3dot(v3cross(up, level), f), v3dot(up, level));
            float most = 1.5f * dt;
            roll = roll > most ? most : roll < -most ? -most : roll;
            Vec3 side = v3cross(f, up);   // up turned a quarter about the aim
            up = v3norm(v3add(v3scale(up, cosf(roll)), v3scale(side, sinf(roll))));
        }
        Vec3 right = v3norm(v3cross(up, f));
        float across = in->yaw * 1.6f * dt + in->look_dx * 0.0016f;
        float lift = in->pitch * 1.6f * dt - in->look_dy * 0.0016f;
        g->turret_dir = turret_keep(ship, v3add(f, v3add(v3scale(right, across), v3scale(up, lift))));
        Vec3 nf = g->turret_dir;
        Vec3 nu = v3sub(up, v3scale(nf, v3dot(up, nf)));
        g->turret_up = v3len(nu) > 1e-3f ? v3norm(nu) : up;
    }
}

// Seat i's turrets, for its ship's update this frame: each its gunner's hands, or nobody's.
static void turret_for(int i) {
    for (int t = 0; t < TURRET_MAX; t++) {
        int k = gunner_of[i][t];
        if (k < 0) { arms_set_gunner(t, NULL); continue; }
        const InputState* in = input_get_for(k);
        int fire = seat[k].remote ? seat[k].turret_fire
                                  : in->hardpoint[0] || in->hardpoint[1] || in->hardpoint[2] || in->hardpoint[3];
        ArmsGunner g = { 1, seat[k].turret_dir, fire };
        arms_set_gunner(t, &g);
    }
}
/* Seats 0 and 1 are at the screen (player 1, and the couch's player 2);
   2 and 3 are online guests, whose views are drawn off it. Any can be empty
   but player 1's. */
#define FOR_SEATS(i) for (int i = 0; i < SESSION_PLAYERS; i++) if (seat[i].used)
static int local_seats(void) { return seat[1].used ? 2 : 1; }
// Out there: flying, or walking about inside a ship that is.
static int out_there(int i) { return seat[i].mode == MODE_SPACE || seat[i].aboard; }
// A ship out there with nobody at its helm, or someone: one of the ships in the field.
static int ship_out(int i) { return out_there(i) && seat[i].riding < 0; }
// At a helm this frame, their own or (driving) someone else's, and it still in one piece.
static int flies(int i) {
    const Seat* st = &seat[i];
    if (st->mode != MODE_SPACE) return 0;
    if (st->riding < 0) return !st->ship.destroyed;
    return st->driving && !seat[st->riding].ship.destroyed;
}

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
static int    versus = 0, versus_score[2], versus_winner = -1;   // 1 from the start menu, 2 from a station's sim
static Uint32 versus_over_at = 0;
static float  arena_x, arena_y;
static int    versus_who[2] = { 0, 1 };   // the two seats in it (scores and winner count by these)

static int versus_side(int i) {
    if (!versus) return -1;
    return versus_who[0] == i ? 0 : versus_who[1] == i ? 1 : -1;
}

// Someone else's match on: no going out to the field meanwhile.
static int versus_closed_to(int i) {
    if (versus == 2 && versus_side(i) < 0) return 1;
    OnlineVersus o;
    return i == 0 && online_guest_versus(&o) && !o.mine;
}

/* From a station's sim (versus 2): two of the players, in their own ships,
   while anyone else goes on as ever. Nothing of it is kept: their hulls,
   rounds and panels come back as they were, and nothing is saved meanwhile. */
typedef struct { FleetRecord ships; ShipDecorRecord decor; } VersusKeep;
static VersusKeep versus_keep[2];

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
    for (int k = 0; k < 2; k++) {
        int i = versus_who[k];
        session_use(i);
        Ship* sh = ship_get();
        if (sh) { sh->hull = ship_max_hull(); sh->shield = ship_shield_capacity(); }
        ship_add_ammo(ship_ammo_capacity() - ship_ammo());
        if (sh) for (int o = 0; o < ORDNANCE_COUNT; o++) sh->ordnance[o] = ship_ordnance_capacity(o);
        ship_wear_sync(NULL);   // whole again: every panel too
        seat[i].wrecked_at = 0;
        seat[i].wreck_showing = seat[i].wreck_towed = 0;
        seat[i].action = SPACE_ACTION_NONE;
        float x = arena_x + (k ? VERSUS_GAP : -VERSUS_GAP) / 2.0f, angle = k ? 3.14159265f : 0.0f;
        space_mode_versus_place(&seat[i].ship, x, arena_y, angle);
        lock_set_player(versus_who[1 - k]);   // each life starts with the other in your sights
        rewind_forget(i);
        if (seat[i].remote) online_host_versus_place(i, x, arena_y, angle);   // their game puts them there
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
    versus_who[0] = 0; versus_who[1] = 1;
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
    for (int k = 0; k < 2; k++) {
        Seat* st = &seat[versus_who[k]];
        if (st->remote && online_host_take_forfeit(versus_who[k])) st->action = SPACE_ACTION_EXIT;
        if (st->action != SPACE_ACTION_EXIT) continue;
        if (versus == 1) return 1;
        // From a station's sim, Exit is giving up: the other wins it.
        st->action = SPACE_ACTION_NONE;
        if (!versus_over_at) {
            versus_winner = 1 - k;
            versus_over_at = SDL_GetTicks() | 1;
        }
    }
    if (versus_over_at) return SDL_GetTicks() - versus_over_at > VERSUS_OVER_MS;
    int lost = -1;
    for (int k = 0; k < 2; k++) if (seat[versus_who[k]].wreck_towed) lost = k;
    if (lost < 0) return 0;
    int scorer = 1 - lost;
    if (++versus_score[scorer] >= VERSUS_WINS) {
        versus_winner = scorer;
        versus_over_at = SDL_GetTicks() | 1;
        seat[versus_who[lost]].wreck_towed = 0;
        seat[versus_who[lost]].wreck_showing = 1;   // the wreck stays up under the result
        return 0;
    }
    versus_round();
    return 0;
}

/* Online versus, on the host: a guest's shot is judged against its target
   where the guest saw it -- the target's place a round trip ago, no more
   than REWIND_MAX_MS back (beyond that the guest just has to lead more). */
#define REWIND_MAX_MS 300
static int rewind_for(int target, int shooter, float* x, float* y, float* z) {
    if (shooter < 0 || shooter >= SESSION_PLAYERS || !seat[shooter].remote) return 0;
    int lag = online_host_view_lag(shooter);
    if (lag <= 0) return 0;
    if (lag > REWIND_MAX_MS) lag = REWIND_MAX_MS;
    return rewind_pose(target, SDL_GetTicks() - (Uint32)lag, x, y, z);
}

// Said to a player, wherever they play (here, or their own game online).
static void say_to(int i, const char* text) {
    if (seat[i].remote) { online_host_tell(i, text); return; }
    int was = session_current();
    session_use(i);
    station_mode_notice(text);
    session_use(was);
}

/* A challenge from a station's sim taken up: seats a and b out to the arena,
   in their own ships, or told why not. */
static void start_world_versus(int a, int b) {
    int pair[2] = { a, b };
    char why[96] = "";
    if (a < 0 || b < 0 || a == b || !seat[a].used || !seat[b].used) return;
    FOR_SEATS(k)
        if (!why[0] && out_there(k))
            snprintf(why, sizeof(why), "Not while anyone's out flying: versus needs the field to itself.");
    for (int k = 0; k < 2 && !why[0]; k++) {
        session_use(pair[k]);
        if (seat[pair[k]].mode != MODE_STATION || station_map_is_away())
            snprintf(why, sizeof(why), "Player %d has to be aboard the station for that.", online_player_number(pair[k]));
        else if (station_versus_ship(pair[k]) >= 0 ? world.ships.fleet[station_versus_ship(pair[k])].owned != SHIP_FLYABLE : !ship_is_owned())
            snprintf(why, sizeof(why), "Player %d has no ship to fly.", online_player_number(pair[k]));
        // No guns is theirs to choose (they were asked as they picked it).
    }
    session_use(0);
    if (why[0]) { say_to(a, why); say_to(b, why); return; }

    versus = 2;
    versus_who[0] = a; versus_who[1] = b;
    versus_score[0] = versus_score[1] = 0;
    versus_winner = -1;
    versus_over_at = 0;
    save_set_writing(0);
    for (int k = 0; k < 2; k++) {
        int i = pair[k];
        session_use(i);
        versus_keep[k].ships = world.ships;
        versus_keep[k].decor = world.ship_decor;
        if (station_versus_ship(i) >= 0) world.ships.active = station_versus_ship(i);   // the ship they picked (back as it was after)
        if (seat[i].remote) continue;   // their own game takes them out (online_host_versus); the host follows
        combat_end();
        station_mode_board_other();
        start_space_mode();
        init_space_mode(&seat[i].ship);
        seat[i].mode = MODE_SPACE;
        seat[i].aboard = seat[i].driving = 0;
        seat[i].bounty_at_launch = bounty_get();
    }
    session_use(0);
    for (int k = 0; k < 2; k++) station_versus_set_ship(pair[k], -1);   // used: the next match is picked afresh
    space_mode_drop_field();
    space_mode_set_versus(2);
    pick_arena();
    online_host_versus(1, versus_who, versus_score, -1);
    versus_round();
    SDL_Log("Versus: player %d against player %d, first to %d", a + 1, b + 1, VERSUS_WINS);
}

/* Online, as a guest in a match of the host's: out to the arena, each round's
   start where the host says, and home again as you were. */
static VersusKeep guest_keep;
static int guest_in_versus = 0;
static void guest_versus_events(void) {
    float x, y, angle;
    int ev;
    while ((ev = online_guest_versus_event(&x, &y, &angle)) != VERSUS_EVENT_NONE) {
        Seat* st = &seat[0];
        session_use(0);
        if (ev == VERSUS_EVENT_START && !guest_in_versus) {
            guest_in_versus = 1;
            station_skip_drop();   // your challenge (or the answer to theirs) is done with
            guest_keep.ships = world.ships;
            guest_keep.decor = world.ship_decor;
            {   // the ship you picked, as the host has it too (back as it was after)
                int s = station_versus_ship(0);
                if (s >= 0 && world.ships.fleet[s].owned == SHIP_FLYABLE) world.ships.active = s;
                station_versus_set_ship(0, -1);   // used: the next match is picked afresh
            }
            save_set_writing(0);
            combat_end();
            station_mode_board_other();
            start_space_mode();
            init_space_mode(&st->ship);
            st->mode = MODE_SPACE;
            st->aboard = st->driving = 0;
            st->riding = -1;
            space_mode_set_versus(2);

        } else if (ev == VERSUS_EVENT_PLACE && guest_in_versus) {
            space_mode_versus_place(&st->ship, x, y, angle);
            /* Whole again, as the host has made it (versus_round); its word saying
               so comes a moment later, and till then a panel still down from
               before (the sensors) would lose the lock the round starts with. */
            {
                Ship* sh = ship_get();
                sh->hull = ship_max_hull();
                sh->shield = ship_shield_capacity();
                for (int p = 0; p < SHIP_WEAR_SPOTS; p++) ship_wear_repair(0, p);
            }
            { OnlineVersus o; if (online_guest_versus(&o) && o.foe >= 0) lock_set_player(o.foe); }
            st->wrecked_at = 0;
            st->wreck_showing = st->wreck_towed = 0;
            vfx_clear(VFX_SPACE);
        } else if (ev == VERSUS_EVENT_END && guest_in_versus) {
            guest_in_versus = 0;
            space_mode_set_versus(0);
            world.ships = guest_keep.ships;
            world.ship_decor = guest_keep.decor;
            if (st->aboard) station_mode_board_other();
            st->aboard = st->driving = 0;
            st->wrecked_at = 0;
            st->wreck_showing = st->wreck_towed = 0;
            st->mode = MODE_STATION;
            vfx_clear(VFX_SPACE);
            station_mode_reset();
            save_set_writing(1);
            save_write();
        }
    }
}

// The match from a sim over: both back on the station as they were.
static void end_world_versus(void) {
    space_mode_set_versus(0);
    space_mode_drop_field();
    vfx_clear(VFX_SPACE);
    versus = 0;
    online_host_versus(0, NULL, NULL, -1);
    save_set_writing(1);
    for (int k = 0; k < 2; k++) {
        int i = versus_who[k];
        if (!seat[i].used) continue;
        session_use(i);
        world.ships = versus_keep[k].ships;
        world.ship_decor = versus_keep[k].decor;
        rewind_forget(i);
        if (seat[i].remote) continue;   // their game brings them in (and the host follows)
        if (seat[i].aboard) station_mode_board_other();
        seat[i].aboard = seat[i].driving = 0;
        seat[i].wrecked_at = 0;
        seat[i].wreck_showing = seat[i].wreck_towed = 0;
        seat[i].mode = MODE_STATION;
        station_mode_reset();
        save_write();
    }
    session_use(0);
}

/* Passengers of seat `pilot` get off with them, in their own sessions:
   docked (at the pilot's port), down into the cave they landed on, or
   towed in after a wreck (or the pilot gone). */
enum { OFF_DOCK, OFF_LAND, OFF_TOW };
static void riders_off(int pilot, int how, float x, float y) {
    int port = *(int*)session_var_for(pilot, &world.player.station);
    int was = session_current();
    FOR_SEATS(k) {
        if (seat[k].riding != pilot || seat[k].remote) continue;   // an online guest's own game takes them off
        session_use(k);
        seat[k].riding = -1;
        seat[k].mode = MODE_STATION;
        seat[k].aboard = 0;
        seat[k].driving = 0;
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

/* Hosting: where each online guest is in a ship, as their game says --
   aboard someone's (walking about in it, sat, at its helm), or in their own
   (walking about inside, or in its passenger seat) -- so the ships here fly
   and fire as theirs do. Before the turrets are given out. */
static void remote_crew(void) {
    FOR_SEATS(i) {
        Seat* st = &seat[i];
        if (!st->remote) continue;
        OnlineRide r;
        int have = online_host_ride(i, &r);
        int p = have && r.pilot >= 0 && r.pilot != i && seat[r.pilot].used && ship_out(r.pilot) ? r.pilot : -1;
        if (p >= 0) {
            if (st->riding != p) {
                session_use(i);
                combat_end();
                start_space_mode();
                session_use(0);
            }
            st->riding = p;
            st->aboard = r.aboard;
            st->mode = r.aboard ? MODE_STATION : MODE_SPACE;
            st->driving = r.driving && !r.aboard;
            st->own_seat = 0;
            if (st->driving) st->drive = r.hands;
            else memset(&st->drive, 0, sizeof(st->drive));
        } else {
            if (st->riding >= 0) {   // off it: walking, as their game has them
                st->riding = -1;
                st->driving = 0;
                st->aboard = 0;
                st->mode = MODE_STATION;
                session_use(i);
                station_mode_reset();
                session_use(0);
            }
            int own = st->mode == MODE_SPACE;
            st->aboard = own && have && r.aboard;
            st->own_seat = own && have && r.own_seat && !r.aboard;
        }
        st->turret_dir = have ? r.turret_dir : v3(0.0f, 0.0f, 1.0f);
        st->turret_fire = have && r.turret_fire;
        st->turret_aimed = 1;
        // Their ship's turrets, as fitted (their records here come with their character).
        session_use(i);
        st->turrets = 0;
        for (int t = 0; t < TURRET_MAX; t++) if (ship_turret_gun(t)) st->turrets |= 1 << t;
        session_use(0);
    }
}

/* Seat `pilot`'s ship out from its pad: anyone here walking about inside it
   goes along (an online guest's own game takes them). */
static void carry_aboard(int pilot) {
    int was = session_current();
    FOR_SEATS(k) {
        if (k == pilot || seat[k].mode != MODE_STATION || seat[k].aboard || seat[k].remote) continue;
        session_use(k);
        if (station_map_current() == STATION_MAP_SHIP + pilot) {
            station_mode_now_in_flight();
            seat[k].riding = pilot;
            seat[k].aboard = 1;
        }
    }
    session_use(was);
}

/* As a guest: the others' ships out there, as seats of their own here that
   nobody plays (not `used`: out flying or not, where, wrecked, their turrets
   armed), so you can be aboard one the way you would be on the couch; and
   you, aboard one as it goes out, or comes in. */
static InputState guest_drive;   // someone else at your ship's helm (online_guest_driven)
static int guest_driven = 0;
static void guest_crew(void) {
    if (!online_guest()) { guest_driven = 0; return; }
    for (int w = 1; w < SESSION_PLAYERS; w++) {
        Seat* ph = &seat[w];
        if (ph->used) continue;
        int look, out = session_present(w) && online_guest_other_flying(w, &ph->ship, &look);
        ph->mode = out ? MODE_SPACE : MODE_STATION;
        ph->riding = -1;
        ph->aboard = ph->own_seat = ph->driving = 0;
        ph->wreck_showing = out && online_guest_other_wrecked(w);
        ph->wreck_towed = 0;
        ph->turrets = 0;
        if (out) {
            session_use(w);
            for (int t = 0; t < TURRET_MAX; t++) if (ship_turret_gun(t)) ph->turrets |= 1 << t;
            session_use(0);
        }
    }
    guest_driven = online_guest_driven(&guest_drive);
    Seat* st = &seat[0];
    session_use(0);
    // Joined while the host flew: aboard theirs, in a passenger's seat.
    int w = online_guest_take_joined_ride();
    if (w > 0 && st->riding < 0 && st->mode == MODE_STATION && !st->aboard) {
        start_space_mode();
        st->riding = w;
        st->mode = MODE_SPACE;
    }
    // Aboard someone's ship at its pad as it goes: along, walking about inside.
    if (st->riding < 0 && st->mode == MODE_STATION && !st->aboard && station_mode_aboard()) {
        int whose = station_map_current() - STATION_MAP_SHIP;
        if (whose > 0 && whose < SESSION_PLAYERS && !seat[whose].used && seat[whose].mode == MODE_SPACE) {
            station_mode_now_in_flight();
            st->riding = whose;
            st->aboard = 1;
        }
    }
    // The ship you're in come in, or gone: off with it.
    if (st->riding > 0 && !seat[st->riding].used && seat[st->riding].mode != MODE_SPACE) {
        int whose = st->riding;
        const PlayerShip* sh = &seat[whose].ship;
        int how = !online_guest_other_wrecked(whose) && online_guest_other_map(whose) == STATION_MAP_CAVE ? OFF_LAND : OFF_TOW;
        if (st->aboard) station_mode_board_other();
        riders_off(whose, how, sh->x + sh->width / 2.0f, sh->y + sh->height / 2.0f);
    }
}

// Hosting: each online guest out there told what they see from, their chair, and anyone flying their ship.
static void remote_crew_out(void) {
    FOR_SEATS(i) {
        const Seat* st = &seat[i];
        if (!st->remote) continue;
        const PlayerShip* view = st->riding >= 0 ? &seat[st->riding].ship : NULL;
        int driver = -1;
        if (st->riding < 0 && ship_out(i))
            FOR_SEATS(k) if (k != i && seat[k].riding == i && seat[k].driving && seat[k].mode == MODE_SPACE) driver = k;
        online_host_crew(i, view, st->mode == MODE_SPACE ? st->chair : -1, driver >= 0 ? &seat[driver].drive : NULL);
    }
}

// A visitor goes home: their character back to their own slot, as they stand.
static void end_world_versus(void);
static void leave_player(int who) {
    if (who <= 0 || who >= SESSION_PLAYERS || !seat[who].used) return;
    if (versus == 2 && versus_side(who) >= 0) {   // gone mid-match: it's over, nobody's
        say_to(versus_who[1 - versus_side(who)], "Your opponent left: the match is off.");
        end_world_versus();
    }
    // Anyone aboard their ship: towed in with it gone.
    if (ship_out(who))
        riders_off(who, OFF_TOW, seat[who].ship.x + seat[who].ship.width / 2.0f, seat[who].ship.y + seat[who].ship.height / 2.0f);
    session_use(who);
    int docked = seat[who].mode == MODE_STATION && !seat[who].aboard;   // a passenger in flight is not banked either
    combat_end();   // out of any fight (the others' go on)
    if (cave_is_inside()) cave_leave();
    deep_drop();
    if (station_skip_asked_by() == who) station_skip_drop();   // their question goes with them
    session_use(0);
    if (docked) save_write_guest_for(who);   // a run in flight is not banked, as for anyone
    save_end_guest(who);
    session_reset(who);
    seat[who] = (Seat){ .riding = -1 };
    save_hold(who, 0);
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

        // Walking about inside a ship out there: back to the helm (or your seat) is back to flying.
        if (st->aboard) {
            int helm = station_take_helm_request();   // 1: your helm, or a passenger's seat; 2: someone else's helm; 3: your own passenger seat
            if (helm == 3) {
                station_mode_board_other();
                start_space_mode();
                st->aboard = 0;
                st->own_seat = 1;
                st->mode = MODE_SPACE;
                input_consume_edges();
                return 0;
            }
            if (helm) {
                station_mode_board_other();   // off the deck, nothing open
                if (st->riding < 0) start_space_mode();
                st->aboard = 0;
                st->driving = helm == 2 && st->riding >= 0;
                memset(&st->drive, 0, sizeof(st->drive));
                st->mode = MODE_SPACE;
                input_consume_edges();
            }
            return 0;
        }

        // Another player's ship, boarded at its pad: in, as it was made in their session.
        int board = station_take_board_request();
        if (board >= 0 && board != i && (seat[board].used || online_guest()) && !out_there(board)) {
            session_use(board);
            if (!station_map_ship_made(STATION_MAP_SHIP + board)) station_mode_make_ship();
            session_use(i);
            station_mode_board_ship(STATION_MAP_SHIP + board, 0);
        }

        // Walking into the hangar is the only way out to space now.
        if (station_take_launch_request()) {
            if (versus_closed_to(i)) {
                station_mode_notice("A versus match is on: the field is closed till it's done.");
                return 0;
            }
            start_space_mode();
            init_space_mode(&st->ship);
            st->bounty_at_launch = bounty_get();
            st->mode = MODE_SPACE;
            // Anyone aboard your ship at its pad goes along, walking about inside as it flies.
            carry_aboard(i);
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
        if (!out_there(st->riding)) { st->riding = -1; return 0; }   // shouldn't be: off with the pilot
        if (st->action == SPACE_ACTION_ABOARD) {
            // Up from your seat, into the pilot's ship as it is (made in their session, theirs).
            int pilot = st->riding;
            session_use(pilot);
            if (!station_map_ship_made(STATION_MAP_SHIP + pilot)) station_mode_make_ship();
            session_use(i);
            station_mode_board_ship(STATION_MAP_SHIP + pilot, 1);
            st->mode = MODE_STATION;
            st->aboard = 1;
            st->driving = 0;
            input_consume_edges();
        }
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
        // Online, as a guest, the contracts and the board are the host's (everyone's).
        if (seats == 1 && !online_guest()) mission_abandon_all();
        int lost_slot = world.ships.active;
        ship_destroy();
        if (!online_guest()) mission_board_generate();
        station_mode_reset();
        // Insured: what it takes to have it back, at any shipyard.
        {
            char line[120];
            int w = lost_slot >= 0 && lost_slot < FLEET_MAX && world.ships.fleet[lost_slot].owned == SHIP_WRECKED ? lost_slot : -1;
            if (w >= 0) snprintf(line, sizeof(line), "Towed in. Your ship is a wreck: claim the insurance at any shipyard, %d cr.",
                                 ship_insurance_cost(w));
            else        snprintf(line, sizeof(line), "Towed in.");
            station_mode_notice(line);
        }
        st->mode = MODE_STATION;
        riders_off(i, OFF_TOW, wx, wy);
        save_write();
    } else if (st->action == SPACE_ACTION_REDOCK) {
        // Word of the run starts at the port you came home to.
        int home = world.player.station;
        if (!online_guest()) {
            daily_report_kills(home, ship->pirates_eliminated);
            daily_report_crime(home, bounty_get() - st->bounty_at_launch);
            // Nothing is paid for docking: contracts are turned in at the desks.
            mission_board_generate();
        }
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
    } else if (st->action == SPACE_ACTION_ABOARD) {
        /* Up from the helm (or your own passenger seat): it flies on, as it
           was going, while you walk about inside (its flight goes on in the
           update, unpiloted). */
        int to_bed = space_mode_take_bedtime();   // off to the bunk: she waits, the throttle off
        if (!st->own_seat) {
            memset(&st->held, 0, sizeof(st->held));
            st->held.throttle = to_bed ? 0.0f : input_get_for(i)->throttle;
        }
        station_mode_make_ship();
        station_mode_board_ship(STATION_MAP_SHIP + i, st->own_seat ? 2 : 1);
        st->own_seat = 0;
        st->mode = MODE_STATION;
        st->aboard = 1;
        input_consume_edges();
    } else if (st->action == SPACE_ACTION_EXIT && guest_in_versus) {
        online_guest_forfeit();   // a match of the host's given up: they say when it's over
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
    else if (!in_menu && v == 0 && online_guest_vote_question()) {
        snprintf(line, sizeof(line), "%s  Yes: confirm   No: back", online_guest_vote_question());
        says = line;
    }
    else if (!in_menu && pause_both >= 0 && pause_both != v) {
        snprintf(line, sizeof(line), "Paused by player %d", online_player_number(pause_both));
        says = line;
    }
    // A match of yours: here (or hosted here), or the host's, online.
    int side = versus_side(v), mine = 0, theirs = 0, over = 0, won = 0, in_match = 0;
    OnlineVersus o;
    if (versus && side >= 0) {
        in_match = 1;
        mine = versus_score[side]; theirs = versus_score[1 - side];
        over = versus_over_at != 0; won = versus_winner == side;
    } else if (v == 0 && online_guest_versus(&o) && o.mine) {
        in_match = 1;
        mine = o.me_score; theirs = o.them_score;
        over = o.winner >= 0; won = o.winner == 0;
    }
    if (!in_menu && in_match) {
        // The score, top middle, yours first.
        char score[48];
        snprintf(score, sizeof(score), "You %d   Them %d   (first to %d)", mine, theirs, VERSUS_WINS);
        int tw = 0, th = 0;
        TTF_SizeText(font, score, &tw, &th);
        draw_text(renderer, font, score, VIEW_WIDTH / 2 - tw / 2, 80, SKIN_ACCENT, 0);
        if (over && !says) {
            snprintf(line, sizeof(line), won ? "You win, %d to %d" : "You lose, %d to %d", mine, theirs);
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

/* Joining someone's game: "Connecting..." until their world has come, or
   why not. Returns 1 when it is here to load; 0 (after showing why) if not. */
static int wait_for_host(SDL_Renderer* renderer, TTF_Font* font, const char* where) {
    Uint32 failed_at = 0;
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            display_fix_event(&e);
            if (e.type == SDL_QUIT) { SDL_PushEvent(&e); return 0; }   // and on to the main loop, which quits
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
        display_present(renderer);
        SDL_Delay(16);
    }
}

/* host, host:port, [v6] or [v6]:port: an IPv6 address alone is all colons,
   so only a single colon is a port. */
static void parse_address(const char* text, char* host, size_t size, int* port) {
    snprintf(host, size, "%s", text);
    *port = NET_PORT_DEFAULT;
    char* colon = strrchr(host, ':');
    if (colon && colon == strchr(host, ':')) { *port = atoi(colon + 1); *colon = 0; }
    if (host[0] == '[') {
        memmove(host, host + 1, strlen(host));
        char* close = strchr(host, ']');
        if (close) { if (close[1] == ':') *port = atoi(close + 2); *close = 0; }
    }
}

// Into someone's game, bringing save slot `slot`: 1 once their world is loaded and you are in it.
static int join_online(SDL_Renderer* renderer, TTF_Font* font, const char* host, int port, const char* code, int slot) {
    char where[160];
    snprintf(where, sizeof(where), "%s port %d", host, port);
    int seat_no;
    const World* hw;
    if (online_join(host, port, code, slot) && wait_for_host(renderer, font, where) &&
        (hw = online_join_world(&seat_no)) != NULL) {
        save_use_slot(slot);
        load_host_world(hw);
        online_join_playing();
        seat[0].mode = MODE_STATION;
        seat[0].riding = -1;
        SDL_Log("Online: joined %s as player %d", where, seat_no + 1);
        return 1;
    }
    online_guest_leave();
    return 0;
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
        SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    /* Presented in step with the display, or the picture tears as it scrolls.
       The game moves a step a frame, so that is right as it stands only on a
       display of about 60 Hz: anything faster, or no vsync at all, and the
       loop below keeps time itself. */
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    display_init(window, renderer);   // settings.txt: windowed, fullscreen or borderless, and how big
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
    collision_set_rewind(rewind_for);   // online versus: shots judged as the shooter saw them
    /* Online, from the command line for now:
         --host [port] [password]      open this game to guests (no password: anyone)
         --join host[:port] password [n] join someone's, bringing save slot n (1 on)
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
            parse_address(argv[++a], join_host, sizeof(join_host), &join_port);
            if (a + 1 < argc && argv[a + 1][0] != '-') join_code = argv[++a];
            if (a + 1 < argc && isdigit((unsigned char)argv[a + 1][0])) join_slot = atoi(argv[++a]) - 1;
        }
    }
    if (host_port) {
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
    if (join_host[0] && join_online(renderer, font, join_host, join_port, join_code, join_slot)) {
        in_menu = 0;
        music_play_game(1500);
    }
    int running = 1;

    Uint32 last_time = SDL_GetTicks();
    Uint32 clock_last = last_time;   // the game clock's own: start of the last frame

    while (running) {
        SDL_Event event;

        while (SDL_PollEvent(&event)) {
            display_fix_event(&event);
            if (event.type == SDL_QUIT) running = 0;
            // The window changed mode and the drawing surfaces were lost with it: bake again what was baked.
            if (event.type == SDL_RENDER_TARGETS_RESET || event.type == SDL_RENDER_DEVICE_RESET) fp_view_forget();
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
            SDL_bool capture = ((!in_menu && flies(0) && !space_mode_is_paused()) || looking) ? SDL_TRUE : SDL_FALSE;
            if (SDL_GetRelativeMouseMode() != capture) SDL_SetRelativeMouseMode(capture);
            input_set_flying(capture == SDL_TRUE && !looking);   // looking about on foot is not flying
            if (seat[1].used) {
                session_use(1);
                input_set_flying_for(1, flies(1) && !space_mode_is_paused());
                session_use(0);
            }
        }
        input_update();
        online_host_frame();
        // As a guest: your ship, if you are flying it (what you fly and press goes to the host).
        online_guest_set_ship(!in_menu && ship_out(0) ? &seat[0].ship : NULL,
                              guest_driven && (seat[0].aboard || seat[0].own_seat) ? &guest_drive
                              : seat[0].aboard || seat[0].own_seat ? &seat[0].held : NULL);
        {   // where you are in a ship (yours or someone's), your hands at its helm, and at its turret
            const InputState* gin = input_get_for(0);
            const Seat* g = &seat[0];
            OnlineCrewSelf c = { .pilot = -1 };
            if (!in_menu) {
                c.pilot = g->riding;
                c.aboard = g->aboard;
                c.driving = g->driving;
                c.own_seat = g->own_seat;
                c.hands = g->drive;
                c.turret_dir = g->turret_dir;
                c.turret_fire = g->turret_at >= 0 &&
                                (gin->hardpoint[0] || gin->hardpoint[1] || gin->hardpoint[2] || gin->hardpoint[3]);
            }
            online_guest_set_crew(&c);
        }
        online_guest_frame();
        if (!in_menu && online_guest()) guest_versus_events();
        if (!in_menu && online_join_state() == ONLINE_FAILED) {
            // The host is gone: your character as it stands, and back to the menu.
            SDL_Log("Online: %s", online_join_error());
            if (guest_in_versus) {   // mid-match: your ship as it was before it
                guest_in_versus = 0;
                space_mode_set_versus(0);
                world.ships = guest_keep.ships;
                world.ship_decor = guest_keep.decor;
                save_set_writing(1);
            }
            save_write();
            save_set_online_guest(-1);
            online_guest_leave();
            seat[0].riding = -1;   // off anyone's ship: theirs is gone with the host
            seat[0].driving = 0;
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
        /* Past two in the morning with others playing (rest.h): each falls
           asleep where they are (their own game's doing), and once nobody is
           still in a fight the clock goes on to morning for everyone, a few
           seconds on so all are down first. Alone, the one asleep moves it. */
        if (!in_menu && !online_guest() && session_players() > 1) {
            static Uint32 lights_out = 0;
            int busy = 0;
            if (rest_stage() == REST_ASLEEP) {
                FOR_SEATS(i) {
                    session_use(i);
                    if (combat_active() || (seat[i].mode == MODE_SPACE && space_mode_in_combat())) busy = 1;
                }
                session_use(0);
            }
            if (rest_stage() != REST_ASLEEP || busy) lights_out = 0;
            else if (!lights_out) lights_out = SDL_GetTicks() | 1;
            else if (SDL_GetTicks() - lights_out > 3500) {
                clock_advance(rest_minutes_to_morning());
                people_motion_reset();
                lights_out = 0;
            }
        }
        if (!in_menu && !online_guest()) refine_update();   // the refiners work on the clock
        // ...and each player's ship's own, in their session (a guest's notes only: the host's works it).
        FOR_SEATS(i) { session_use(i); refine_update_ship(!in_menu && !online_guest()); }
        session_use(0);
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
            if (!intro_active()) choice = start_menu_update(input_get());
        } else {
            int world_turn = 1;   // the first player on foot moves the world's own things
            online_host_apply();    // online guests where their games say
            online_guest_apply();   // and, as a guest, everyone else
            remote_crew();          // ...and where they are in the ships
            guest_crew();           // as a guest: the others' ships, and you aboard one
            turret_gunners(frame_seconds);
            FOR_SEATS(i) {
                Seat* st = &seat[i];
                turret_for(i);   // whoever's at this ship's turret
                st->action = SPACE_ACTION_NONE;
                st->wreck_showing = st->wreck_towed = 0;
                if (st->remote) {
                    /* Their own game runs them; the world round them is run here.
                       Out or in as their game says: their launch, their docking
                       (or landing, or tow) are their game's. */
                    int fly = online_host_seat_flying(i);
                    session_use(i);
                    if (st->riding >= 0) {
                        // Aboard someone's ship (remote_crew): walking about in it, as their game says, or sat.
                        if (st->mode == MODE_STATION)
                            station_mode_remote_step(frame_seconds > 0.05f ? 0.05f : frame_seconds, 0);
                        session_use(0);
                        continue;
                    }
                    if (fly == 1 && st->mode == MODE_STATION) {
                        combat_end();
                        start_space_mode();
                        init_space_mode(&st->ship);
                        st->mode = MODE_SPACE;
                        carry_aboard(i);
                    } else if (fly == 0 && st->mode == MODE_SPACE) {
                        // In (docked, down on a rock, or towed): anyone aboard from here goes with them.
                        float cx = st->ship.x + st->ship.width / 2.0f, cy = st->ship.y + st->ship.height / 2.0f;
                        int how = !st->ship.destroyed && online_host_avatar_map(i) == STATION_MAP_CAVE ? OFF_LAND : OFF_TOW;
                        st->mode = MODE_STATION;
                        st->aboard = st->own_seat = 0;
                        station_mode_reset();
                        riders_off(i, how, cx, cy);
                    }
                    if (st->mode == MODE_STATION) {
                        station_mode_remote_step(frame_seconds > 0.05f ? 0.05f : frame_seconds, online_host_seat_free(i));
                    } else if (st->ship.destroyed && versus_side(i) >= 0) {
                        // Lost in a match: up for a moment, then the point (versus_after_update).
                        if (!st->wrecked_at) {
                            st->wrecked_at = SDL_GetTicks() | 1;
                            vfx_height(st->ship.z, 0.0f);
                            vfx_blast(VFX_SPACE, st->ship.x + st->ship.width / 2.0f, st->ship.y + st->ship.height / 2.0f,
                                      0.0f, 0.0f, 1.0f);
                        }
                        if (versus_over_at) st->wreck_showing = 1;
                        else if (SDL_GetTicks() - st->wrecked_at >= 1800) st->wreck_towed = 1;
                    } else if (!st->ship.destroyed) {
                        // Their ship, flown here as they fly it: what it fires and what it mines are the host's.
                        InputState rin;
                        if (online_host_flight(i, &rin, &st->ship)) {
                            view_set_size(SCREEN_WIDTH, SCREEN_HEIGHT);
                            space_mode_flown_afar(1);
                            update_space_mode(&st->ship, &rin);
                            space_mode_flown_afar(0);
                            online_host_ship_pose(i, &st->ship);
                        }
                    }
                    session_use(0);
                    continue;
                }
                // Everything stopped by the other: only they move, in their pause menu.
                if (pause_both >= 0 && pause_both != i) continue;
                // The other wants to sleep or wait: this player's yes or no, and
                // that press is spent on it.
                // A yes to a challenge picks your ship first (station_mode), and that says the yes.
                if (seats > 1 && station_skip_waiting_on(i) && !station_mode_versus_picking(i)) {
                    const InputState* in = input_get_for(i);
                    if (in->menu_confirm && station_skip_is_versus() && st->mode == MODE_STATION) {
                        session_use(i);
                        station_mode_versus_accept();
                        session_use(0);
                        input_consume_edges_for(i);
                    } else if (in->menu_confirm || in->menu_cancel) {
                        station_skip_answer_by(i, in->menu_confirm);
                        input_consume_edges_for(i);
                    }
                }
                // Online, as a guest: someone's question from the host's game.
                if (i == 0 && online_guest_vote_question() && !station_mode_versus_picking(0)) {
                    const InputState* in = input_get_for(0);
                    if (in->menu_confirm && online_guest_vote_is_versus() && st->mode == MODE_STATION) {
                        session_use(0);
                        station_mode_versus_accept();
                        input_consume_edges_for(0);
                    } else if (in->menu_confirm || in->menu_cancel) {
                        online_guest_vote_answer(in->menu_confirm);
                        input_consume_edges_for(0);
                    }
                }
                session_use(i);
                st->turrets = 0;
                for (int t = 0; t < TURRET_MAX; t++) if (ship_turret_gun(t)) st->turrets |= 1 << t;
                view_set_size(i < 2 ? view_w : SCREEN_WIDTH, SCREEN_HEIGHT);
                const InputState* in = input_get_for(i);
                // Inside a ship that comes apart round you: out to see it go, and the tow.
                if (st->aboard && st->riding < 0 && st->ship.destroyed) {
                    station_mode_board_other();
                    st->aboard = 0;
                    st->mode = MODE_SPACE;
                }
                if (st->own_seat && (st->mode != MODE_SPACE || st->riding >= 0 || st->ship.destroyed)) st->own_seat = 0;
                save_hold(i, st->aboard);
                if (st->mode == MODE_STATION) {
                    station_mode_set_world_turn(world_turn);
                    world_turn = 0;
                    update_station_mode(in);
                    if (st->aboard && st->riding < 0) {
                        int driver = -1;
                        FOR_SEATS(k) if (k != i && seat[k].riding == i && seat[k].driving && seat[k].mode == MODE_SPACE) driver = k;
                        SpaceAction a;
                        if (driver >= 0) {
                            // Someone else at the helm: their hands on it.
                            a = update_space_mode(&st->ship, &seat[driver].drive);
                        } else if (i == 0 && guest_driven) {
                            a = update_space_mode(&st->ship, &guest_drive);   // online, someone of another game's
                        } else {
                            // The ship's flight, with nobody at the helm.
                            space_mode_set_unpiloted(1);
                            a = update_space_mode(&st->ship, &st->held);
                            space_mode_set_unpiloted(0);
                        }
                        if (a == SPACE_ACTION_REDOCK || a == SPACE_ACTION_LAND) {
                            // In (a docking approach run its course), or down: the owner too,
                            // and everyone off together (seat_after_update).
                            station_mode_board_other();
                            st->aboard = 0;
                            st->mode = MODE_SPACE;
                            st->action = a;
                        }
                    }
                } else if (st->mode == MODE_SPACE && st->own_seat && !st->ship.destroyed) {
                    // In your own passenger seat: the ship as with nobody at the helm (or whoever's taken it).
                    int driver = -1;
                    FOR_SEATS(k) if (k != i && seat[k].riding == i && seat[k].driving && seat[k].mode == MODE_SPACE) driver = k;
                    SpaceAction a;
                    if (driver >= 0) a = update_space_mode(&st->ship, &seat[driver].drive);
                    else if (i == 0 && guest_driven) a = update_space_mode(&st->ship, &guest_drive);
                    else {
                        space_mode_set_unpiloted(1);
                        a = update_space_mode(&st->ship, &st->held);
                        space_mode_set_unpiloted(0);
                    }
                    SpaceAction mine = update_space_passenger(in);
                    st->action = a != SPACE_ACTION_NONE ? a : mine;
                    if (st->action == SPACE_ACTION_REDOCK || st->action == SPACE_ACTION_LAND) st->own_seat = 0;
                } else if (st->mode == MODE_SPACE && st->riding >= 0) {
                    st->action = update_space_passenger(in);
                    if (st->driving) {
                        // What they fly with goes to the ship (the owner's update, above, next frame).
                        if (space_mode_is_paused()) memset(&st->drive, 0, sizeof(st->drive));
                        else st->drive = *in;
                        st->drive.pause = 0;
                        st->drive.toggle_view = 0;   // getting up is their own (update_space_passenger)
                    }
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
                    if ((versus && versus_over_at && ship->destroyed) || (guest_in_versus && ship->destroyed))
                        st->wreck_showing = 1;   // a match's: the next round (or the end) comes, not a tow
                    else if (ship->destroyed && station_any_alive() && SDL_GetTicks() - st->wrecked_at < 1800)
                        st->wreck_showing = 1;
                    else if (ship->destroyed && station_any_alive())
                        st->wreck_towed = 1;
                    else if (space_mode_rest(ship))   // past two: up from the helm, to the bunk
                        st->action = SPACE_ACTION_ABOARD;
                    else
                        st->action = update_space_mode(ship, in);
                }
                session_use(0);
            }
            {   // Every ship out there (wrecks too: their guest is told), for the guests.
                PlayerShip* out[SESSION_PLAYERS];
                int out_who[SESSION_PLAYERS], n = 0;
                FOR_SEATS(i)
                    if (ship_out(i)) { out[n] = &seat[i].ship; out_who[n] = i; n++; }
                online_host_set_ships(out, out_who, n);
                // And where each was this frame, for judging a far-off player's shots later.
                Uint32 now = SDL_GetTicks();
                for (int k = 0; k < n; k++)
                    rewind_record(out_who[k], now, out[k]->x + out[k]->width / 2.0f,
                                  out[k]->y + out[k]->height / 2.0f, out[k]->z);
            }
            remote_crew_out();
            online_host_send();   // everyone's whereabouts, to the guests
            online_guest_send();  // and, as a guest, what you did
            // The field out there, once, round every ship still flying. A guest's is the host's.
            if (online_guest()) {
                if (ship_out(0) && pause_both < 0) online_guest_space(&seat[0].ship, -1);
                else if (seat[0].riding > 0 && !seat[seat[0].riding].used && pause_both < 0) {
                    int w = seat[0].riding;   // aboard someone's: the field round theirs
                    session_use(w);
                    online_guest_space(&seat[w].ship, w);
                    session_use(0);
                }
            } else if (pause_both < 0) {
                PlayerShip* flying[SESSION_PLAYERS];
                int who[SESSION_PLAYERS], n = 0;
                FOR_SEATS(i)
                    if (ship_out(i) && !seat[i].ship.destroyed) {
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
        // Whose ship is off its pad in the hangar (bay.h): out there, with them.
        for (int i = 0; i < SESSION_PLAYERS; i++)
            bay_set_out(i, (seat[i].used || online_guest()) && out_there(i) && seat[i].riding < 0);
        // Who sits where, out flying: seen in their chairs by anyone walking about inside.
        {
            int riders[SESSION_PLAYERS] = { 0 };
            for (int i = 0; i < SESSION_PLAYERS; i++) {
                const Seat* st = &seat[i];
                if (!st->used && online_guest() && i > 0) {   // someone of another game: where the host has them
                    int chair, map = online_guest_other_seated(i, &chair);
                    station_mode_set_seated(i, map, chair);
                    continue;
                }
                if (!st->used || st->mode != MODE_SPACE || st->aboard) { station_mode_set_seated(i, -1, 0); continue; }
                if (st->riding < 0 && st->own_seat && !st->ship.destroyed) station_mode_set_seated(i, STATION_MAP_SHIP + i, riders[i]++);
                else if (st->riding < 0) station_mode_set_seated(i, st->ship.destroyed ? -1 : STATION_MAP_SHIP + i, -1);
                else if (st->driving) station_mode_set_seated(i, STATION_MAP_SHIP + st->riding, -1);
                else station_mode_set_seated(i, STATION_MAP_SHIP + st->riding, riders[st->riding]++);
            }
        }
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
                if (intro_active()) intro_draw(renderer, font);
                else start_menu_draw(renderer, font);
            } else if (st->mode == MODE_STATION) {
                draw_station_mode(renderer, font);
            } else if (st->mode == MODE_SPACE) {
                // A passenger sees what the pilot sees, then their own menu over it.
                int pilot = st->riding >= 0 ? st->riding : v;
                const Seat* ps = &seat[pilot];
                if (pilot != v) session_use(pilot);
                if (!retro) pixelgrid_begin(renderer);   // TRYING OUT (F6): the frame on a coarse pixel grid
                // At its turret: the turret's own view, out where it points.
                int gunning = st->turret_at >= 0 && gunner_of[pilot][st->turret_at] == v && (pilot != v || st->own_seat);
                if (ps->wreck_showing)    space_mode_draw_wreck(&ps->ship, renderer, font);
                else if (ps->wreck_towed) {}
                else if (gunning)         space_mode_draw_turret_view(&ps->ship, renderer, font, st->turret_dir, st->turret_up, st->turret_at);
                else                      draw_space_mode(&ps->ship, renderer, font);
                space_mode_passenger_gunner(gunning && !ps->wreck_showing);
                if (!retro) pixelgrid_end(renderer, font);
                if (pilot != v || st->own_seat) {
                    session_use(v);
                    space_mode_passenger_at_helm(st->driving);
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
            snprintf(line, sizeof(line), "Online: port %d  %s  guests %d", online_host_port(),
                     online_host_code()[0] ? "password set" : "no password", online_host_guests());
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
            if (choice == START_HOST) {
                save_use_slot(start_menu_slot());
                if (load_world()) {
                    in_menu = 0; seat[0].mode = MODE_STATION; seat[0].riding = -1;
                    char said[120];
                    if (online_hosting() || online_host_open(start_menu_host_port(), start_menu_host_password()))
                        snprintf(said, sizeof(said), "Open to guests on port %d, %s.", online_host_port(),
                                 online_host_code()[0] ? "with your password" : "no password");
                    else
                        snprintf(said, sizeof(said), "Port %d won't open: it may be in use. Playing alone.", start_menu_host_port());
                    session_use(0);
                    station_mode_notice(said);
                }
            }
            if (choice == START_JOIN) {
                char host[128];
                int port;
                parse_address(start_menu_join_address(), host, sizeof(host), &port);
                if (join_online(renderer, font, host, port, start_menu_join_code(), start_menu_slot())) in_menu = 0;
                else start_menu_open();   // back to the menu, the reason shown before
            }
            if (choice == START_NEW) {
                save_use_slot(start_menu_slot());
                new_world(start_menu_name(), start_menu_look());
                station_mode_reset();
                station_mode_start_at_home();   // waking in your room
                save_write();
                intro_start();   // the welcome first, over the menu's song; the game after (below)
            }
            // The welcome run its course (or skipped): into your room.
            if (intro_active() && !intro_update(input_get())) {
                in_menu = 0;
                seat[0].mode = MODE_STATION;
                seat[0].riding = -1;
            }
            // The confirm press is spent here, not on whatever is in front of you.
            if (!in_menu) {
                input_consume_edges();
                music_play_game(1500);   // the menu's song fades, the game's comes in
            }
        } else if (versus == 1) {
            if (versus_after_update()) {
                end_versus();
                in_menu = 1;
                start_menu_open();
                music_play_menu();
            }
        } else {
            // Versus from a station's sim: a challenge taken up, the match's points, its end.
            {
                int a, b;
                if (!versus && station_versus_take(&a, &b)) start_world_versus(a, b);
                if (versus == 2 && versus_after_update()) end_world_versus();
                online_host_versus(versus == 2, versus_who, versus_score, versus_winner);
            }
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
                    int docked = seat[0].mode == MODE_STATION && !seat[0].aboard;
                    if (free < 0) online_host_refuse(j.id, "The game is full.");
                    else if (!docked && (!ship_out(0) || versus))
                        online_host_refuse(j.id, "The host is out flying: try again once they've docked.");
                    else {   // docked: in their hangar; out flying: aboard their ship
                        join_remote(free, &j);
                        online_host_seat(j.id, free, docked ? -1 : 0);
                    }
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
            FOR_SEATS(i) if (out_there(i)) anyone_out = 1;
            if (!anyone_out && space_mode_field_live()) space_mode_drop_field();
        }

        display_present(renderer);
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
                else if (seat[i].mode == MODE_STATION && station_map_is_away() && !station_map_is_ship()) cave = 1;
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

