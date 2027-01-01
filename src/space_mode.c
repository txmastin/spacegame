#include <stdio.h>
#include "online.h"
#include "session.h"
#include "space_mode.h"
#include "ship_wear.h"
#include "comms.h"
#include "combat.h"
#include "journal_view.h"
#include "anim.h"
#include "render.h"
#include "spawn.h"
#include "projectile.h"
#include "collision.h"
#include "ui.h"
#include "ship.h"
#include "arms.h"
#include "shipfx.h"
#include "difficulty.h"
#include "fragment.h"
#include "rover.h"
#include "camera.h"
#include "flight.h"
#include "fleetart.h"
#include "cargo.h"
#include "fabricator.h"
#include "station.h"
#include "world.h"
#include "artifact.h"
#include "npc.h"
#include "traffic.h"
#include "docking.h"
#include "bounty.h"
#include "cave.h"
#include "vfx.h"
#include "view3d.h"
#include "cockpit.h"
#include "settings_menu.h"
#include "lock.h"
#include "heat.h"
#include "field.h"
#include "rest.h"
#include "clock.h"
#include "save.h"
#include "station_mode.h"
#include "anim.h"

static TTF_Font* cockpit_font = NULL;   // the HUD's, for the dashboard readouts

static Asteroid asteroids[ASTEROID_COUNT];
static Enemy enemies[ENEMY_COUNT];
static Projectile projectiles[MAX_PROJECTILES] = {0};
static Fragment fragments[FRAGMENT_MAX_COUNT];
static Rover rovers[ROVER_MAX_DRONES];
/* The civilians: the prospectors, and after them the traffic on the lanes
   (traffic.h), as hulls the guns and beams and the lock all know. */
#define CIVILIANS (NPC_MAX_MINERS + TRAFFIC_MAX)
static NpcMiner npc_miners[CIVILIANS];
static Star stars[STAR_COUNT];
static StreakStar streak_stars[STREAK_STAR_COUNT];

static Uint32 last_enemy_spawn_time = 0;
static Uint32 last_police_spawn_time = 0;

/* Pause state. Time spent in the menu must not accrue toward difficulty. */
static int paused = 0;
static Uint32 pause_started_at = 0;
static int pause_selected = 0;

/* The middle option names the model it will switch to, so the label is built
   per frame rather than being a fixed string. */
enum { PAUSE_RESUME, PAUSE_HELM, PAUSE_JOURNAL, PAUSE_FLIGHT, PAUSE_CONTROLS, PAUSE_COOP, PAUSE_EXIT, PAUSE_OPTION_COUNT };

/* Split screen: player 1, alone, can bring a second player in mid-flight,
   aboard as a passenger: a list of the other saves, over the pause menu
   (main.c does the joining). Together, the same place stops the world. */
static int joining = 0, join_slots[SAVE_SLOTS], join_count = 0, join_selected = 0, join_requested = -1;
int space_take_join_request(void) { int s = join_requested; join_requested = -1; return s; }
static int reading_journal = 0;   // the journal is open over the pause menu

static char pause_flight_label[40];
static int pause_passenger = 0;   // the menu up is a passenger's

/* A line across the view for a moment: why you can't get up from the helm. */
static char   said_line[80];
static Uint32 said_until = 0;
static void say(const char* line) {
    comms_say(line, (SDL_Color){ 255, 200, 140, 255 });   // into the comms panel (comms.h)
    snprintf(said_line, sizeof(said_line), "%s", line);
    said_until = SDL_GetTicks() + 3000;
}

static int unpiloted = 0;
void space_mode_set_unpiloted(int on) { unpiloted = on; }

/* Up from the helm (or a passenger's seat), if it's safe to: not in a fight,
   not on a port's approach, not in versus. */
static int versus;
// Up from the helm (or a passenger's seat): always, wherever, whatever is going on.
static int can_leave_seat(void) { return 1; }

static void build_pause_options(const char* labels[PAUSE_OPTION_COUNT]) {
    snprintf(pause_flight_label, sizeof(pause_flight_label),
             "Flight computer: %s", flight_model_name());

    labels[PAUSE_RESUME] = "Resume";
    labels[PAUSE_HELM] = pause_passenger ? "Walk about the ship" : "Leave the helm";
    labels[PAUSE_JOURNAL] = "Journal";
    labels[PAUSE_FLIGHT] = pause_flight_label;
    labels[PAUSE_CONTROLS] = "Settings";
    labels[PAUSE_COOP] = session_current() == 0 && !session_present(1) ? "Player 2: join"
                       : station_mode_pause_both() >= 0 ? "Pause both: on" : "Pause both: off";
    labels[PAUSE_EXIT]   = versus == 2 ? "Forfeit the match"   // a match from a station's sim (main.c)
                         : session_current() > 0 ? "Leave" : "Exit Game";   // player 2 goes home
}

void start_space_mode() {
    lock_clear();
    docking_reset();
    heat_reset();
    paused = 0;
    pause_started_at = 0;
    pause_selected = 0;
    reading_journal = 0;
}

// Sensors picking up a hollow asteroid: said for a moment when one turns up.
static Uint32 cave_found_until = 0;

static int    recovered = -1;
static Uint32 recovered_until = 0;

void space_mode_artifact_recovered(int artifact) {
    if (artifact < 0) return;
    recovered = artifact;
    recovered_until = SDL_GetTicks() + 5000;
    char line[96];
    snprintf(line, sizeof(line), "RECOVERED: %s", artifact_def(artifact)->name);
    comms_say(line, (SDL_Color){ 255, 215, 120, 255 });
}

int space_mode_is_paused(void) {
    return paused;
}

static void set_paused(int value) {
    if (value == paused) return;

    if (value) {
        pause_started_at = SDL_GetTicks();
    }
    paused = value;
    pause_selected = 0;
}


/* Split screen: the field is built when the first ship launches and kept
   while anyone is out there (field.h); space_mode_drop_field when the last
   one is in. */
static int field_live = 0;
// Every ship out there, as the last field update had them: for drawing.
static PlayerShip* flying[FIELD_SHIPS];
static int flying_look[FIELD_SHIPS], flying_who[FIELD_SHIPS], flying_count = 0;
static int versus = 0;   // see space_mode_set_versus (declared above, for can_leave_seat)
/* Online, a guest's game (online.c): the field is the host's. Its rocks,
   ships and shots come in from the host; in between they drift on as they
   were going. Your own ship is your own to fly. */
static int mirror = 0;
static int afar = 0;   // this frame's ship is an online guest's, flown on the host (main.c)
void space_mode_flown_afar(int on) { afar = on; }

/* The lock's list of the other players' ships, for whoever is up (lock.h). */
static void lock_others_for(const PlayerShip* player) {
    const PlayerShip* ships[FIELD_SHIPS];
    int who[FIELD_SHIPS], n = 0;
    for (int i = 0; i < flying_count; i++)
        if (flying[i] != player) { ships[n] = flying[i]; who[n] = flying_who[i]; n++; }
    lock_set_others(ships, who, n, versus);
}
void space_mode_drop_field(void) { field_live = 0; }
int  space_mode_field_live(void) { return field_live; }

/* Which way a port sends you out: each its own heading, a tilt out of the
   plane the ports lie in, and a roll, so no two launches look alike. */
static void launch_facing(int station, Vec3* fwd, Vec3* up, float* heading) {
    static const float HEADING[GEO_STATION_COUNT] = { 1.5707963f, -0.35f, 3.6f };
    static const float PITCH[GEO_STATION_COUNT]   = { 0.30f, -0.45f, 0.62f };
    static const float ROLL[GEO_STATION_COUNT]    = { -0.25f, 0.50f, 0.15f };
    int i = station >= 0 && station < GEO_STATION_COUNT ? station : 0;
    float a = HEADING[i], p = PITCH[i], r = ROLL[i];
    Vec3 f = v3(cosf(p) * cosf(a), cosf(p) * sinf(a), sinf(p));
    Vec3 u0 = v3(-sinf(p) * cosf(a), -sinf(p) * sinf(a), cosf(p));   // straight up from it, unrolled
    Vec3 side = v3cross(f, u0);
    *fwd = f;
    *up = v3norm(v3add(v3scale(u0, cosf(r)), v3scale(side, sinf(r))));
    *heading = a;
}

void init_space_mode(PlayerShip* player) {
    arms_reset();      // cooldowns and anything still running end with the last flight
    int fresh = !field_live;   // the first out: a new field round them
    if (fresh) shipfx_clear();
    // A Dreadnought is a bigger target than a Scout, so the box comes from the
    // hull being flown rather than being the same 25x15 for everyone.
    int hit = ship_hit_size();

    // Out of whichever port you are docked at, or off the rock you were in.
    float port_x = station_x(world.player.station);
    float port_y = station_y(world.player.station);
    Vec3 fwd, up;
    float heading;
    launch_facing(world.player.station, &fwd, &up, &heading);
    if (cave_is_inside()) {
        fwd = v3(0.0f, 1.0f, 0.0f); up = v3(0.0f, 0.0f, 1.0f); heading = 1.5707963f;   // straight up out of the rock
        port_x = world.cave.x;
        port_y = world.cave.y - STATION_LAUNCH_OFFSET + CAVE_RADIUS + 120.0f;
        cave_leave();
    }

    *player = (PlayerShip){
        .width = hit, .height = hit,
        // Undocked and clear of the ring, with the port still in view behind.
        .x = port_x + fwd.x * STATION_LAUNCH_OFFSET - hit / 2.0f,
        .y = port_y + fwd.y * STATION_LAUNCH_OFFSET - hit / 2.0f,
        .z = fwd.z * STATION_LAUNCH_OFFSET,
        .vx = 0, .vy = 0, .ax = 0, .ay = 0,
        .thrust = 0.1f,
        .damping = 0.95f,
        // Nose pointed straight out of the dock, the port behind you.
        .fwd = fwd, .up = up,
        .angle = heading,
        .spin = 0.0f,
        .pirates_eliminated = 0,
        .destroyed = 0,
        .mining_manual = 0,
        .mining_auto = ship_mining_is_automatic(),
        .mining_range = ship_mining_range()
    };

    float out_x = port_x + fwd.x * STATION_LAUNCH_OFFSET, out_y = port_y + fwd.y * STATION_LAUNCH_OFFSET;
    camera_reset(out_x, out_y);

    fabricator_reset();
    rovers_reset(rovers, ROVER_MAX_DRONES);
    last_enemy_spawn_time = SDL_GetTicks();
    last_police_spawn_time = SDL_GetTicks();
    spawn_stars(stars, STAR_COUNT);
    spawn_streak_stars(streak_stars, STREAK_STAR_COUNT);
    if (!fresh) return;   // out into the field the other is flying in
    field_live = 1;
    if (mirror) {   // the host's field comes in round you
        SDL_memset(enemies, 0, sizeof(enemies));
        SDL_memset(projectiles, 0, sizeof(projectiles));
        SDL_memset(asteroids, 0, sizeof(asteroids));
        fragments_reset(fragments, FRAGMENT_MAX_COUNT);
        npc_reset(npc_miners, CIVILIANS);
        lock_set_prospectors(npc_miners, CIVILIANS);
        return;
    }

    // Clear the field: enemies and shots from the last trip must not survive it.
    SDL_memset(enemies, 0, sizeof(enemies));
    SDL_memset(projectiles, 0, sizeof(projectiles));
    fragments_reset(fragments, FRAGMENT_MAX_COUNT);
    npc_reset(npc_miners, CIVILIANS);
    lock_set_prospectors(npc_miners, CIVILIANS);

    // Scatter the field around where the ship actually appears, not around
    // the station it launches from, or the opening view is off-centre.
    // Clear the whole array first: the opening field only fills part of it now,
    // and anything left behind would still read as a live rock.
    SDL_memset(asteroids, 0, sizeof(asteroids));

    int opening = (int)(spawn_rock_target() *
                        difficulty_asteroid_density_at(
                            difficulty_level_at(STATION_LAUNCH_OFFSET)) + 0.5f);
    if (opening > ASTEROID_COUNT) opening = ASTEROID_COUNT;
    spawn_asteroids(asteroids, opening, out_x, out_y, player->z);
}

/* The world from the cockpit, and the cockpit round it. */
/* A hit, felt: the edges of the view glow and fade, red when the hull takes
   it, blue when the shield does. Each hit starts it again. */
#define HIT_FLASH_MS    380
#define HIT_FLASH_DEPTH 170.0f   // how far in from the edge it reaches

static void edge_glow(SDL_Renderer* r, SDL_Color c, float strength) {
    const float W = VIEW_WIDTH, H = VIEW_HEIGHT, d = HIT_FLASH_DEPTH;
    SDL_Color on = c, off = c;
    on.a = (Uint8)(c.a * strength);
    off.a = 0;
    // Each side a band, solid at the edge and clear inside it.
    const float bands[4][8] = {
        { 0, 0, W, 0, W, d, 0, d },           // top: outer pair, then inner
        { 0, H, W, H, W, H - d, 0, H - d },   // bottom
        { 0, 0, 0, H, d, H, d, 0 },           // left
        { W, 0, W, H, W - d, H, W - d, 0 },   // right
    };
    static const int order[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    for (int b = 0; b < 4; b++) {
        SDL_Vertex v[4];
        for (int k = 0; k < 4; k++) {
            v[k].position.x = bands[b][k * 2];
            v[k].position.y = bands[b][k * 2 + 1];
            v[k].color = k < 2 ? on : off;
            v[k].tex_coord.x = v[k].tex_coord.y = 0;
        }
        SDL_RenderGeometry(r, NULL, v, 4, order, 6);
    }
}

static void draw_hit_flash(SDL_Renderer* r, Uint32 now) {
    Uint32 hits[2] = { ship_last_shield_hit(), ship_last_hull_hit() };
    const SDL_Color colors[2] = { { 80, 160, 255, 150 }, { 255, 40, 30, 170 } };
    for (int i = 0; i < 2; i++) {
        if (!hits[i] || now - hits[i] >= HIT_FLASH_MS) continue;
        float t = 1.0f - (float)(now - hits[i]) / HIT_FLASH_MS;
        edge_glow(r, colors[i], t * t);   // quick to come, quicker to go
    }
}

static void draw_world(SDL_Renderer* renderer, const PlayerShip* player, int beam) {
    camera_set_eye(player->x + player->width / 2.0f, player->y + player->height / 2.0f, player->z,
                   player->fwd, player->up);
    View3dScene scene = {
        player, asteroids, ASTEROID_COUNT, enemies, ENEMY_COUNT, npc_miners, CIVILIANS,
        fragments, FRAGMENT_MAX_COUNT, rovers, ROVER_MAX_DRONES, ship_rover_drones(),
        projectiles, MAX_PROJECTILES, beam, input_get_for(session_current())->boost,
        NULL, NULL, 0
    };
    // Split screen: everyone else out there (as space_mode_update_field last had them).
    const PlayerShip* others[FIELD_SHIPS];
    int looks[FIELD_SHIPS], n = 0;
    for (int i = 0; i < flying_count; i++)
        if (flying[i] != player) { others[n] = flying[i]; looks[n] = flying_look[i]; n++; }
    scene.others = others; scene.other_looks = looks; scene.other_count = n;
    lock_others_for(player);
    view3d_draw_world(renderer, &scene);
    docking_draw(renderer);   // the approach's gates, over the world and under the dash
    cockpit_draw(renderer, cockpit_font, &scene);
}

void space_mode_draw_wreck(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font) {
    cockpit_font = font;
    // The field going on without you; with someone else flying it already is.
    int others = 0;
    for (int i = 0; i < flying_count; i++) if (flying[i] != player && !flying[i]->destroyed) others = 1;
    if (!others) update_asteroids(asteroids, ASTEROID_COUNT, player->x, player->y, player->z);
    draw_world(renderer, player, 0);
}

/* Whether there's a fight on, for the music. It starts when you hurt a
   hostile ship -- a pirate turning up far off is no fight yet -- and it is
   over once none has been within COMBAT_CLEAR, and you have hit nothing,
   for a little while (so one looping round on a pass doesn't end it). */
#define COMBAT_CLEAR    3500.0f
#define COMBAT_LINGER_MS 6000u
static int in_combat = 0;
static Uint32 combat_seen_at = 0;
// Each beam laser's burst and recharge, by hardpoint (update_combat).
static Uint32 burst_end[HARDPOINT_MAX], ready_at[HARDPOINT_MAX];

static void update_combat(const PlayerShip* player) {
    float px = player->x + player->width / 2.0f, py = player->y + player->height / 2.0f, pz = player->z;
    float nearest2 = 1e30f;
    for (int i = 0; i < ENEMY_COUNT; i++) {
        if (!enemies[i].alive) continue;
        float dx = enemies[i].x - px, dy = enemies[i].y - py, dz = enemies[i].z - pz;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < nearest2) nearest2 = d2;
    }
    Uint32 now = SDL_GetTicks(), hurt = collision_enemy_hurt_at();
    if (hurt && now - hurt < 500u) { in_combat = 1; combat_seen_at = now; }
    if (in_combat && nearest2 < COMBAT_CLEAR * COMBAT_CLEAR) combat_seen_at = now;
    if (in_combat && now - combat_seen_at > COMBAT_LINGER_MS) in_combat = 0;
}

int space_mode_in_combat(void) { return in_combat; }

/* Staying up too late at the helm (rest.h): the warnings, and at two --
   once nobody is shooting at you -- up from the seat to the bunk (the
   station side puts you to bed, asleep: a ship has a bed, so no penalty).
   The ship is stopped first, so she waits for you. An online guest's own
   game does it (the host's copy of their flight leaves it be). */
static int bedtime = 0;   // the ABOARD that follows is for bed: the helm let go with the throttle off
int space_mode_rest(PlayerShip* player) {
    if (versus || player->destroyed || afar) return 0;
    const char* w = rest_warning();
    if (w) say(w);
    if (rest_stage() != REST_ASLEEP || in_combat || docking_active() || !can_leave_seat()) return 0;
    player->vx = player->vy = player->vz = 0.0f;
    player->rot.x = player->rot.y = player->rot.z = 0.0f;
    lock_clear();
    bedtime = 1;
    return 1;
}
int space_mode_take_bedtime(void) { int b = bedtime; bedtime = 0; return b; }

static void open_join(void) {
    SaveInfo info[SAVE_SLOTS];
    save_list(info);
    join_count = 0;
    for (int s = 0; s < SAVE_SLOTS; s++)
        if (info[s].used && info[s].compatible && s != save_current_slot() && !save_slot_visiting(s))
            join_slots[join_count++] = s;
    join_selected = 0;
}

/* The pause menu and what opens from it. Returns 1 if it had the frame. */
static int update_pause_menu(PlayerShip* player, const InputState* input, SpaceAction* action) {
    if (paused && joining) {
        if (input->menu_cancel || input->pause) { joining = 0; return 1; }
        if (input->menu_up)   join_selected = (join_selected - 1 + join_count) % join_count;
        if (input->menu_down) join_selected = (join_selected + 1) % join_count;
        if (input->menu_confirm) { join_requested = join_slots[join_selected]; joining = 0; set_paused(0); }
        return 1;
    }
    if (paused && reading_journal) {
        // Esc or B back to the menu, not out of it.
        if (!journal_update(input) || input->pause) reading_journal = 0;
        return 1;
    }

    if (paused && settings_menu_is_open()) {
        settings_menu_update(input);   // Esc and B close it, not the pause menu
        return 1;
    }

    if (input->pause)
        set_paused(!paused);

    if (paused) {
        // B backs out too. ESC raises both `pause` and `menu_cancel`, and the
        // toggle above already handled it, so ignore cancel on that frame.
        if (input->menu_cancel && !input->pause)
            set_paused(0);

        if (input->menu_up)
            pause_selected = (pause_selected - 1 + PAUSE_OPTION_COUNT) % PAUSE_OPTION_COUNT;
        if (input->menu_down)
            pause_selected = (pause_selected + 1) % PAUSE_OPTION_COUNT;

        if (input->menu_confirm) {
            switch (pause_selected) {
                case PAUSE_RESUME: set_paused(0); break;
                case PAUSE_HELM:
                    if (can_leave_seat()) { set_paused(0); *action = SPACE_ACTION_ABOARD; }
                    else set_paused(0);
                    break;
                case PAUSE_JOURNAL: reading_journal = 1; journal_open(); break;
                case PAUSE_FLIGHT:
                    // Cycle the flight model in place. The attitude survives, so
                    // whichever way the ship is pointing it stays pointing.
                    flight_next_model();
                    if (player) {
                        player->spin = 0.0f;
                        player->rot = v3(0.0f, 0.0f, 0.0f);   // no leftover turn either way
                    }
                    break;
                case PAUSE_COOP:
                    if (session_current() != 0 || session_present(1)) {
                        station_mode_set_pause_both(station_mode_pause_both() >= 0 ? -1 : session_current());
                        break;
                    }
                    open_join();
                    if (join_count > 0) joining = 1;
                    break;
                case PAUSE_CONTROLS: settings_menu_open(); break;
                case PAUSE_EXIT: *action = SPACE_ACTION_EXIT; break;
                default: break;
            }
        }

        return 1;
    }
    return 0;
}

/* Split screen: a passenger, aboard the other player's ship. Their view is
   the pilot's (main.c draws it in the pilot's session); all they have of
   their own is the pause menu. */
SpaceAction update_space_passenger(const InputState* input) {
    SpaceAction action = SPACE_ACTION_NONE;
    pause_passenger = 1;
    if (!update_pause_menu(NULL, input, &action)) {
        combat_tick_at(SDL_GetTicks());   // fatigue and psi come back aboard
        if (input->toggle_view && can_leave_seat()) action = SPACE_ACTION_ABOARD;
    }
    return action;
}

SpaceAction update_space_mode(PlayerShip* player, const InputState* input) {
    SpaceAction action = SPACE_ACTION_NONE;
    update_combat(player);

    // Hull lost: something inside gives way (ship_wear.h).
    {
        ShipSystem broke;
        int engines_were = ship_wear_online(SYS_ENGINES);
        if (ship_wear_sync(&broke) && !player->destroyed) {
            char line[80];
            snprintf(line, sizeof(line), "Damage below decks: %s offline", ship_wear_system_name(broke));
            say(line);
        }
        // The engines going: a kick as they cut, and nothing to stop the spin.
        if (engines_were && !ship_wear_online(SYS_ENGINES) && !player->destroyed) {
            player->rot.x += ((rand() % 200) - 100) / 100.0f * PLAYER_TURN_THRUST * 18.0f;
            player->rot.y += ((rand() % 200) - 100) / 100.0f * PLAYER_TURN_THRUST * 18.0f;
            player->rot.z += ((rand() % 200) - 100) / 100.0f * PLAYER_ROLL_THRUST * 12.0f;
        }
        if (!ship_wear_online(SYS_SENSORS)) lock_clear();
    }
    /* What is down takes its controls with it (ship_wear.h): engines, no
       burn or turn at all; hardpoints, no trigger. Read from here on. */
    InputState dead;
    int engines = ship_wear_online(SYS_ENGINES), hardpoints = ship_wear_online(SYS_WEAPONS);
    if (!engines || !hardpoints) {
        dead = *input;
        if (!engines) {
            dead.pitch = dead.yaw = dead.roll = 0.0f;
            dead.look_dx = dead.look_dy = 0.0f;
            dead.fly_forward = dead.fly_strafe = dead.lift = dead.throttle = 0.0f;
            dead.boost = dead.brake = 0;
        }
        if (!hardpoints) {
            for (int k = 0; k < HARDPOINT_MAX; k++) {
                if (input->hardpoint[k] && SDL_TICKS_PASSED(SDL_GetTicks(), said_until - 2600)) say("Hardpoints offline");
                dead.hardpoint[k] = 0;
            }
        }
        input = &dead;
    }

    pause_passenger = 0;
    if (!unpiloted && update_pause_menu(player, input, &action)) return action;
    combat_tick_at(SDL_GetTicks());   // fatigue and psi come back while you fly
    // V, or the right stick pressed in: up from the helm, to walk about inside.
    if (!unpiloted && input->toggle_view && !player->destroyed && can_leave_seat()) return SPACE_ACTION_ABOARD;

    if (input->toggle_contracts) ui_toggle_contracts_panel();
    if (input->toggle_hold)      ui_toggle_hold_panel();

    /* Docking: ask a port in reach with the interact control, and it lays out
       its approach (docking.c); through the gates and its field, and that port
       is where you step off. */
    int landing_here = fabsf(player->z) < CAVE_LAND_RANGE &&
                       cave_landing_here(player->x + player->width / 2.0f, player->y + player->height / 2.0f);
    int was_docking = docking_active();
    if (versus) {   // out in the arena: nowhere to put in till the match is done
        if (input->interact && (landing_here || docking_can_request(player) >= 0))
            say("Mid-match: finish it (or forfeit) first");
    } else if (docking_update(player) == DOCKING_DONE) {
        world.player.station = docking_port_done();
        action = SPACE_ACTION_REDOCK;
    } else if (input->interact && !was_docking && !landing_here && docking_can_request(player) >= 0 && !engines) {
        say("Engines offline: no approach without them");
    } else if (input->interact && !was_docking && !landing_here && docking_can_request(player) >= 0) {
        docking_request(player);
    } else if (input->interact && fabsf(player->z) < CAVE_LAND_RANGE &&
               cave_landing_here(player->x + player->width / 2.0f, player->y + player->height / 2.0f)) {
        action = SPACE_ACTION_LAND;
    }

    /* Now and then the field turns up a hollow rock somewhere ahead -- if
       you have a scanner running to pick it out. Without one a hollow rock
       is just a rock: none are found, and one found before is lost track of. */
    if (afar) {
        // An online guest's flight, on the host: their game finds rocks for them (and says so in the world).
    } else if (ship_aux_level(AUX_SCANNER) > 0) {
        if (cave_space_update(player->x + player->width / 2.0f, player->y + player->height / 2.0f,
                              player->vx, player->vy, SDL_GetTicks()))
        {
            cave_found_until = SDL_GetTicks() + 4500;
            comms_say(world.cave.cursed ? "SENSORS: HOLLOW ASTEROID - ALIEN ORGANISM, UNKNOWN BIOLOGY"
                                        : "SENSORS: HOLLOW ASTEROID, SIGNS OF LIFE",
                      world.cave.cursed ? (SDL_Color){ 200, 120, 255, 255 } : (SDL_Color){ 220, 232, 255, 255 });
        }
    } else if (world.cave.active && !cave_anyone_inside()) {
        world.cave.active = 0;
    }

    // Threat is where you are, not how long you have played: the range to
    // the nearest port, living or not.
    difficulty_set_player_distance(station_range_from(player->x + player->width / 2.0f,
                                                      player->y + player->height / 2.0f));

    /* Turn the hull: pitch and yaw on the right stick, the arrows or the
       mouse; roll on the bumpers or Z and X. Either flight model turns at a
       rate, and stops turning when you let go. */
    // How fast is the hull's own (ship_agility): the quickest turns at the full rates.
    float agility = ship_agility();
    if (flight_is_newtonian() || !engines) {   // no engines, no flight computer to stop the spin
        player_turn_newtonian(player, input->pitch, input->yaw, input->roll,
                              -input->look_dy * MOUSE_TORQUE, input->look_dx * MOUSE_TORQUE,
                              input->brake, agility);
    } else {
        player_turn_assisted(player, input->pitch, input->yaw, input->roll,
                             -input->look_dy * MOUSE_TORQUE, input->look_dx * MOUSE_TORQUE,
                             input->brake, agility);
    }

    // Fire the hardpoints. Slot 0 is the left mouse button, slot 1 the right.
    // The guns and launchers are arms.c's; the two lasers are run here.
    // A beam laser fires a burst on the trigger, then has to recharge.
    static const Uint32 BURST_MS[4]    = { 0, 300, 320, 340 };
    static const Uint32 RECHARGE_MS[4] = { 0, 700, 730, 760 };
    Uint32 now = SDL_GetTicks();
    player->beam_firing = 0;
    player->beam_size = 0;
    const Ship* ship = ship_get();

    player->mining_manual = 0;   // set below only while the trigger is held
    player->mining_auto = ship_mining_is_automatic();
    player->mining_range = ship_mining_range();
    player->mining_size = ship_mining_size();

    if (!hardpoints) player->mining_auto = 0;   // nothing on the hardpoints works
    for (int i = 0; i < ship_hardpoint_count(); i++) {
        if (!ship->hardpoint[i].on) continue;
        int size = ship->hardpoint[i].size & 3;

        if (ship->hardpoint[i].type == MODULE_BEAM_LASER) {
            if (input->hardpoint[i] && now >= ready_at[i] && !heat_locked()) {
                burst_end[i] = now + BURST_MS[size];
                ready_at[i] = burst_end[i] + RECHARGE_MS[size];
                heat_add(HEAT_BEAM_BURST);
                arms_fired();
            }
            if (now < burst_end[i]) {   // a burst runs its length, trigger or not
                player->beam_firing = 1;
                if (size > player->beam_size) player->beam_size = size;
            }
            continue;
        }
        if (!input->hardpoint[i]) continue;

        switch (ship->hardpoint[i].type) {
            case MODULE_MINING_LASER:
                // Always available by hand, even with an auto-miner running --
                // unless the energy weapons have overheated and are venting.
                if (!heat_locked()) player->mining_manual = 1;
                break;

            default:
                break;
        }
    }
    // Held, the mining laser heats the energy bar (once, however many are fitted).
    if (player->mining_manual) heat_add(HEAT_MINING_PER_SEC / 60.0f);
    heat_update();

    // Everything else on the hardpoints, and the ability keys. A on a pad
    // docks when there is a port to dock at, so it waits its turn then.
    traffic_put_hulls(&npc_miners[NPC_MAX_MINERS]);   // where the traffic is, for this frame's shooting
    lock_others_for(player);
    if (input->target && !ship_wear_online(SYS_SENSORS)) say("Sensors offline: no lock");
    else if (input->target) lock_pick(player, asteroids, ASTEROID_COUNT, enemies, ENEMY_COUNT);
    // Online, as a guest: the host's game fires them, and its shots come back in the field.
    if (!mirror) {
        arms_fire(player, input, projectiles, MAX_PROJECTILES, enemies, ENEMY_COUNT,
                  npc_miners, CIVILIANS, input->interact);
        // The remote turret: its gunner's, or on its own (a hardpoint too: down with the rest).
        if (hardpoints) arms_turret(player, projectiles, MAX_PROJECTILES, enemies, ENEMY_COUNT, npc_miners, CIVILIANS);
    }

    // Thrust along the hull's own axes (binds.h has what drives each).
    float forward = input->fly_forward, strafe = input->fly_strafe, lift = input->lift;
    /* A throttle lever: Newtonian, it is how hard the main engine burns, on
       top of the stick. Assisted, it asks the flight computer for a speed. */
    if (flight_is_newtonian()) {
        forward += input->throttle;
        if (forward > 1.0f) forward = 1.0f;
        if (forward < -1.0f) forward = -1.0f;
    }

    // The thrusters fitted, against the hull's mass.
    player->thrust = ship_acceleration();
    if (!engines) player->thrust = 0.0f;   // a panel aft is down: nothing burns

    /* Nobody at the helm, it is as if the stick were let go: with the flight
       computer on it brakes to a stop (or holds what a throttle lever is set
       to); off, the ship coasts on as it was going. */
    if (flight_is_newtonian() || !engines)
        player_move_newtonian(player, forward, strafe, lift, input->boost, input->brake);
    else
        player_move_assisted(player, forward, strafe, lift, input->throttle, input->boost, input->brake);

    /* What the thrusters did, in the hull's own axes, so the right jets show:
       the push this frame, the turn, and on the brake whatever opposes the drift. */
    {
        Vec3 right = player_right(player);
        float k = player->thrust > 0.0001f ? player->thrust : 1.0f;
        Vec3 push = v3(player->ax, player->ay, 0.0f);
        float fwd  = v3dot(push, player->fwd) / k;
        float side = v3dot(push, right) / k;
        float turn = flight_is_newtonian() ? input->yaw : input->yaw + input->look_dx * 0.05f;
        if (input->brake && flight_is_newtonian()) {
            Vec3 vel = v3(player->vx, player->vy, player->vz);
            float speed = v3len(vel);
            if (speed > 0.05f) { fwd -= v3dot(vel, player->fwd) / speed; side -= v3dot(vel, right) / speed; }
        }
        #define JET_CLAMP(v) ((v) > 1.0f ? 1.0f : (v) < -1.0f ? -1.0f : (v))
        player->jet_fwd = JET_CLAMP(fwd);
        player->jet_side = JET_CLAMP(side);
        player->jet_turn = JET_CLAMP(turn);
        #undef JET_CLAMP
    }
    camera_center_on(player->x + player->width / 2.0f,
                     player->y + player->height / 2.0f);

    return action;
}

/* The field, once a frame, after every ship's own update: a pass for each
   ship out there, in its player's session (field.h), so what they shoot and
   what they earn is theirs. Not for a ship that is gone. */
/* Versus: just the two of you out there -- no pirates or police come, and
   your shots hit each other (collision.h). */
void space_mode_set_versus(int on) { versus = on; collision_set_versus(on); }

// Versus, a new round: nothing left in flight from the last.
void space_mode_clear_shots(void) {
    for (int i = 0; i < MAX_PROJECTILES; i++) projectiles[i].alive = 0;
}

void space_mode_versus_place(PlayerShip* player, float x, float y, float angle) {
    player->x = x - player->width / 2.0f;
    player->y = y - player->height / 2.0f;
    player->z = 0.0f;
    player->vx = player->vy = player->vz = player->ax = player->ay = 0.0f;
    player->fwd = v3(cosf(angle), sinf(angle), 0.0f);
    player->up = v3(0.0f, 0.0f, 1.0f);
    player->rot = v3(0.0f, 0.0f, 0.0f);
    player->angle = angle;
    player->spin = 0.0f;
    player->destroyed = 0;
    camera_reset(x, y);
}

static void field_pass_for(PlayerShip* player, int pass, int alone, int first) {
    Uint32 now = SDL_GetTicks();
    // Enemy spawn logic
    // Split screen: each ship is owed its own, counted as the ones nearest it.
    int enemies_alive = 0;
    for (int i = 0; i < ENEMY_COUNT; i++)
        if (enemies[i].alive && (alone || field_nearest(enemies[i].x, enemies[i].y, enemies[i].z) == pass))
            enemies_alive++;

    if (!versus && now - last_enemy_spawn_time > difficulty_spawn_interval_ms() &&
        enemies_alive < difficulty_max_enemies()) {
        for (int i = 0; i < ENEMY_COUNT; i++) {
            if (!enemies[i].alive) {
                spawn_enemy(&enemies[i], player->x + player->width / 2.0f,
                            player->y + player->height / 2.0f, player->z);
                last_enemy_spawn_time = now;
                break;
            }
        }
    }
    

    // Named pirates: out at their lair until you come looking. Once flying,
    // the contract keeps track of where they are, which is where the marker
    // points and where they turn up again if they are lost.
    for (int k = 0; k < mission_active_count(); k++) {
        Mission* m = mission_active_get(k);
        if (!m || m->type != MISSION_BOUNTY || m->complete) continue;

        int found = -1;
        for (int i = 0; i < ENEMY_COUNT; i++)
            if (enemies[i].alive && enemies[i].bounty_id == m->id) { found = i; break; }
        if (found >= 0) {
            m->x = enemies[found].x;
            m->y = enemies[found].y;
            continue;
        }

        if (m->holed_up || versus) continue;   // not flying: dug in, on foot (cave.h)

        float dx = m->x - (player->x + player->width / 2.0f);
        float dy = m->y - (player->y + player->height / 2.0f);
        float dz = 0.0f - player->z;   // the lair is at height 0
        if (dx * dx + dy * dy + dz * dz > BOUNTY_SPAWN_RANGE * BOUNTY_SPAWN_RANGE) continue;

        // A free slot, or else the rank-and-file pirate furthest away makes room.
        int slot = -1;
        float worst = -1.0f;
        for (int i = 0; i < ENEMY_COUNT; i++) {
            if (!enemies[i].alive) { slot = i; break; }
            if (enemies[i].bounty_id || enemies[i].faction != FACTION_PIRATE) continue;
            float d = dist2_3(enemies[i].x, enemies[i].y, enemies[i].z, player->x, player->y, player->z);
            if (d > worst) { worst = d; slot = i; }
        }
        if (slot >= 0) spawn_bounty(&enemies[slot], m);
    }

    // The law answers your bounty, setting out from the port.
    Uint32 police_interval = bounty_police_interval_ms();
    if (!versus && police_interval > 0 && now - last_police_spawn_time > police_interval) {
        int police_alive = 0;
        for (int i = 0; i < ENEMY_COUNT; i++)
            if (enemies[i].alive && enemies[i].faction == FACTION_POLICE) police_alive++;

        if (police_alive < bounty_police_cap()) {
            for (int i = 0; i < ENEMY_COUNT; i++) {
                if (enemies[i].alive) continue;
                spawn_police(&enemies[i],
                             player->x + player->width / 2.0f,
                             player->y + player->height / 2.0f, player->z);
                last_police_spawn_time = now;
                break;
            }
        }
    }

    float focus_x = player->x + player->width / 2.0f;
    float focus_y = player->y + player->height / 2.0f;
    float focus_z = player->z;

    // Keep the field populated to whatever this part of space supports. Empty
    // slots are refilled immediately, so the field can never be outrun; the
    // target itself is what thins out as you leave the belt.
    int target_rocks = (int)(spawn_rock_target() * difficulty_asteroid_density() + 0.5f);
    if (target_rocks > ASTEROID_COUNT) target_rocks = ASTEROID_COUNT;
    // Split screen: rocks round each ship, the room shared out between them.
    if (!alone && target_rocks > ASTEROID_COUNT / field_ship_count()) target_rocks = ASTEROID_COUNT / field_ship_count();
    int alive_rocks = 0;
    for (int i = 0; i < ASTEROID_COUNT; i++)
        if (asteroids[i].alive &&
            (alone || dist2_3(asteroids[i].x, asteroids[i].y, asteroids[i].z, focus_x, focus_y, focus_z) <
                      spawn_rock_despawn() * spawn_rock_despawn()))
            alive_rocks++;

    for (int i = 0; i < ASTEROID_COUNT && alive_rocks < target_rocks; i++) {
        if (asteroids[i].alive) continue;
        spawn_asteroid(&asteroids[i], focus_x, focus_y, focus_z, player->vx, player->vy, player->vz);
        alive_rocks++;
    }
    update_enemies(enemies, ENEMY_COUNT, player, projectiles, MAX_PROJECTILES);
    if (first) update_projectiles(projectiles, MAX_PROJECTILES, focus_x, focus_y, focus_z);
    arms_update(player, projectiles, MAX_PROJECTILES, enemies, ENEMY_COUNT);
    docking_shield(player);   // the ports' shields turn you away unless you have a lane in
    handle_collisions(player, projectiles, MAX_PROJECTILES, asteroids, ASTEROID_COUNT,
                      enemies, ENEMY_COUNT, fragments, FRAGMENT_MAX_COUNT,
                      npc_miners, CIVILIANS, difficulty_level(), now);
    traffic_take_hulls(&npc_miners[NPC_MAX_MINERS]);   // its wounds, and any it lost
    fragments_update(fragments, FRAGMENT_MAX_COUNT, player, now);
    fabricator_update(now);
    ship_update_shield(now);
    if (!first) {   // the rest moves once a frame, in the first pass
        rovers_update(rovers, ROVER_MAX_DRONES, ship_rover_drones(), player,
                      fragments, FRAGMENT_MAX_COUNT, ship_rover_range());
        return;
    }
    npc_update(npc_miners, NPC_MAX_MINERS, asteroids, ASTEROID_COUNT,
               focus_x, focus_y, focus_z, difficulty_level(), now);
    {   // Freighters and shuttles on the lanes, by the clock.
        static Uint32 traffic_last = 0;
        float dt = traffic_last ? (now - traffic_last) / 1000.0f : 0.0f;
        traffic_last = now;
        traffic_update(dt, focus_x, focus_y, focus_z, 6000.0f);
    }
    // Everyone else's thrusters, read off how they moved.
    for (int i = 0; i < ENEMY_COUNT; i++)
        if (enemies[i].alive)
            track_jets(enemies[i].vx, enemies[i].vy, enemies[i].angle, enemies[i].jet_last, enemies[i].jet);
    for (int i = 0; i < NPC_MAX_MINERS; i++)
        if (npc_miners[i].alive)
            track_jets(npc_miners[i].vx, npc_miners[i].vy, npc_miners[i].angle,
                       npc_miners[i].jet_last, npc_miners[i].jet);
    rovers_update(rovers, ROVER_MAX_DRONES, ship_rover_drones(), player,
                   fragments, FRAGMENT_MAX_COUNT, ship_rover_range());
    update_asteroids(asteroids, ASTEROID_COUNT, focus_x, focus_y, focus_z);

}

void space_mode_update_field(PlayerShip* const ships[], const int who[], int n) {
    float pos[FIELD_SHIPS][3];
    if (n > FIELD_SHIPS) n = FIELD_SHIPS;
    flying_count = n < 0 ? 0 : n;
    if (n <= 0) return;
    for (int i = 0; i < n; i++) {
        pos[i][0] = ships[i]->x + ships[i]->width / 2.0f;
        pos[i][1] = ships[i]->y + ships[i]->height / 2.0f;
        pos[i][2] = ships[i]->z;
    }
    field_set_ships(pos, who, n);
    int was = session_current();
    for (int i = 0; i < n; i++) {
        session_use(who[i]);
        flying[i] = ships[i];
        flying_who[i] = who[i];
        flying_look[i] = ship_is_owned() ? ship_look_of(ship_get()) : -1;
        field_set_pass(i);
        collision_set_pass(who[i], i == 0, n == 1);
        field_pass_for(ships[i], i, n == 1, i == 0);
    }
    session_use(was);
    field_set_pass(0);
    collision_set_pass(was, 1, 1);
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
                           "They come aboard as your passenger.");
}

/* Split screen: over the pilot's view, a passenger's own: their pause menu
   and what opens from it, or a line saying whose ship this is. Drawn in the
   passenger's session. */
static int passenger_at_helm = 0;
static int passenger_gunner = 0;   // ...and at its turret (space_mode_passenger_gunner)
void space_mode_passenger_at_helm(int on) { passenger_at_helm = on; }

void draw_space_passenger(SDL_Renderer* renderer, TTF_Font* font, int pilot) {
    cockpit_font = font;
    if (pilot == session_current() && !passenger_gunner) {   // your own ship, from its passenger seat: its menus are drawn already
        if (paused) return;
        const char* line = "Passenger seat: nobody at the helm";
        int tw = 0, th = 0;
        TTF_SizeText(font, line, &tw, &th);
        draw_text(renderer, font, line, (VIEW_WIDTH - tw) / 2, 150, (SDL_Color){ 200, 220, 255, 255 }, 0);
        return;
    }
    if (paused && reading_journal)        { journal_draw(renderer, font); return; }
    if (paused && settings_menu_is_open()) { settings_menu_draw(renderer, font); return; }
    if (paused) {
        const char* pause_options[PAUSE_OPTION_COUNT];
        build_pause_options(pause_options);
        static const Icon pause_icons[PAUSE_OPTION_COUNT] = { ICON_RESUME, ICON_BOOT, ICON_NOTEPAD, ICON_ROCKET,
                                                              ICON_SETTINGS, ICON_HELMET, ICON_EXIT };
        draw_pause_menu(renderer, font, pause_options, pause_icons, PAUSE_OPTION_COUNT, pause_selected);
        return;
    }
    char line[96];
    if (passenger_gunner) return;   // the turret's view says what it is
    const char* name = (const char*)session_var_for(pilot, world.player.name);   // by name: online, the numbers differ game to game
    if (name[0]) snprintf(line, sizeof(line), passenger_at_helm ? "Flying %.40s's ship" : "Aboard %.40s's ship", name);
    else snprintf(line, sizeof(line), passenger_at_helm ? "Flying player %d's ship" : "Aboard player %d's ship", online_player_number(pilot));
    int tw = 0, th = 0;
    TTF_SizeText(font, line, &tw, &th);
    draw_text(renderer, font, line, (VIEW_WIDTH - tw) / 2, 150, (SDL_Color){ 200, 220, 255, 255 }, 0);
}

/* A gunner at the remote turret: the turret's own view, from its mount on
   the spine, out down its aim -- no dash, its own sight, the hostiles
   picked out, and a dial of the hemisphere it can reach with where it's
   pointing on it. Drawn in the pilot's session (main.c). */
void space_mode_passenger_gunner(int on) { passenger_gunner = on; }

static TTF_Font* turret_small_font(void) {
    static TTF_Font* f = NULL;
    static int tried = 0;
    if (!tried) { tried = 1; f = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", 16); }
    return f ? f : cockpit_font;
}

static void draw_ring(SDL_Renderer* r, int cx, int cy, int radius) {
    for (int k = 0; k < 48; k++) {
        float a0 = k / 48.0f * 6.2831853f, a1 = (k + 1) / 48.0f * 6.2831853f;
        SDL_RenderDrawLine(r, cx + (int)(cosf(a0) * radius), cy + (int)(sinf(a0) * radius),
                           cx + (int)(cosf(a1) * radius), cy + (int)(sinf(a1) * radius));
    }
}

void space_mode_draw_turret_view(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font, Vec3 dir, Vec3 view_up, int k) {
    cockpit_font = font;
    Vec3 mid = v3(player->x + player->width / 2.0f, player->y + player->height / 2.0f, player->z);
    Vec3 eye = v3add(mid, v3add(v3scale(player->up, player->height * 0.35f), v3scale(player->fwd, k ? -player->height * 0.3f : 0.0f)));   // its mount (arms.c)
    // Its up: the gunner's own (main.c), squared to the aim.
    Vec3 up = v3sub(view_up, v3scale(dir, v3dot(view_up, dir)));
    if (v3len(up) < 1e-3f) up = v3sub(player->fwd, v3scale(dir, v3dot(player->fwd, dir)));
    up = v3norm(up);
    // camera_set_eye lifts the eye a little for the cockpit seat: here it is the muzzle itself.
    eye = v3sub(eye, v3scale(up, CAMERA_EYE_UP));
    camera_set_eye(eye.x, eye.y, eye.z, dir, up);
    View3dScene scene = {
        player, asteroids, ASTEROID_COUNT, enemies, ENEMY_COUNT, npc_miners, CIVILIANS,
        fragments, FRAGMENT_MAX_COUNT, rovers, ROVER_MAX_DRONES, ship_rover_drones(),
        projectiles, MAX_PROJECTILES, 0, 0, NULL, NULL, 0
    };
    const PlayerShip* others[FIELD_SHIPS];
    int looks[FIELD_SHIPS], n = 0;
    for (int i = 0; i < flying_count; i++)
        if (flying[i] != player) { others[n] = flying[i]; looks[n] = flying_look[i]; n++; }
    scene.others = others; scene.other_looks = looks; scene.other_count = n;
    view3d_draw_world(renderer, &scene);
    draw_hit_flash(renderer, SDL_GetTicks());

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const SDL_Color AMBER = { 255, 190, 90, 255 }, RED = { 255, 90, 70, 255 }, DIMC = { 200, 170, 120, 200 };
    int cx = VIEW_WIDTH / 2, cy = VIEW_HEIGHT / 2;

    // The sight, dead centre: the turret turns, the view with it.
    SDL_SetRenderDrawColor(renderer, AMBER.r, AMBER.g, AMBER.b, 230);
    for (int k = 0; k < 2; k++) {
        int o = 22 - k, g = 9;
        SDL_RenderDrawLine(renderer, cx - o, cy - o, cx - o + g, cy - o); SDL_RenderDrawLine(renderer, cx - o, cy - o, cx - o, cy - o + g);
        SDL_RenderDrawLine(renderer, cx + o, cy - o, cx + o - g, cy - o); SDL_RenderDrawLine(renderer, cx + o, cy - o, cx + o, cy - o + g);
        SDL_RenderDrawLine(renderer, cx - o, cy + o, cx - o + g, cy + o); SDL_RenderDrawLine(renderer, cx - o, cy + o, cx - o, cy + o - g);
        SDL_RenderDrawLine(renderer, cx + o, cy + o, cx + o - g, cy + o); SDL_RenderDrawLine(renderer, cx + o, cy + o, cx + o, cy + o - g);
    }
    SDL_Rect dot = { cx - 2, cy - 2, 4, 4 };
    SDL_RenderFillRect(renderer, &dot);
    SDL_RenderDrawLine(renderer, cx - 60, cy, cx - 34, cy);
    SDL_RenderDrawLine(renderer, cx + 34, cy, cx + 60, cy);

    // The hostiles in view, boxed in red, with how far.
    TTF_Font* small = turret_small_font();
    for (int j = 0; j < ENEMY_COUNT; j++) {
        if (!enemies[j].alive) continue;
        CameraProjection pr;
        if (!camera_project(enemies[j].x, enemies[j].y, enemies[j].z, &pr)) continue;
        if (pr.sx < -40 || pr.sx > VIEW_WIDTH + 40 || pr.sy < -40 || pr.sy > VIEW_HEIGHT + 40) continue;
        int bx = (int)pr.sx, by = (int)pr.sy, h = 16;
        SDL_SetRenderDrawColor(renderer, RED.r, RED.g, RED.b, 220);
        SDL_Rect box = { bx - h, by - h, 2 * h, 2 * h };
        SDL_RenderDrawRect(renderer, &box);
        char d[16];
        snprintf(d, sizeof(d), "%s", ui_distance(v3len(v3sub(v3(enemies[j].x, enemies[j].y, enemies[j].z), eye))));
        draw_text(renderer, small, d, bx + h + 4, by - h, RED, 0);
    }

    // The hemisphere it reaches, seen from above the hull, nose up: the rim
    // is the horizon, the middle straight up. Where it points is the dot.
    int R = 74, gx = VIEW_WIDTH - R - 40, gy = VIEW_HEIGHT - R - 50;
    SDL_Rect back = { gx - R - 14, gy - R - 30, 2 * R + 28, 2 * R + 44 };
    SDL_SetRenderDrawColor(renderer, 10, 12, 16, 170);
    SDL_RenderFillRect(renderer, &back);
    SDL_SetRenderDrawColor(renderer, DIMC.r, DIMC.g, DIMC.b, DIMC.a);
    draw_ring(renderer, gx, gy, R);
    draw_ring(renderer, gx, gy, R / 2);   // 45 degrees up
    SDL_RenderDrawLine(renderer, gx, gy - R, gx, gy + R);
    SDL_RenderDrawLine(renderer, gx - R, gy, gx + R, gy);
    // The nose, at the top of the dial.
    SDL_RenderDrawLine(renderer, gx - 6, gy - R - 2, gx, gy - R - 10);
    SDL_RenderDrawLine(renderer, gx + 6, gy - R - 2, gx, gy - R - 10);
    Vec3 hull_right = v3cross(player->up, player->fwd);
    float ax = v3dot(dir, hull_right), ay = v3dot(dir, player->fwd), az = v3dot(dir, player->up);
    // Equal angles out from the top: how far down from straight up, as a share of 90 degrees.
    float down = acosf(az < -1.0f ? -1.0f : az > 1.0f ? 1.0f : az) / 1.5707963f;
    float flat = sqrtf(ax * ax + ay * ay);
    float px = flat > 1e-4f ? ax / flat : 0.0f, py = flat > 1e-4f ? ay / flat : 0.0f;
    int ddx = gx + (int)(px * down * R), ddy = gy - (int)(py * down * R);
    SDL_SetRenderDrawColor(renderer, AMBER.r, AMBER.g, AMBER.b, 255);
    SDL_Rect aim = { ddx - 4, ddy - 4, 8, 8 };
    SDL_RenderFillRect(renderer, &aim);
    char line[64];
    snprintf(line, sizeof(line), "ELEV %2.0f", 90.0f - down * 90.0f);
    draw_text(renderer, small, line, gx - R - 6, gy - R - 26, AMBER, 0);

    // What's in it, what's left of the hull, and how to work it.
    const Fitted* g = ship_turret_gun(k);
    if (ship_turret_count() > 1) snprintf(line, sizeof(line), "TURRET %d  %s", k + 1, g ? module_name((ModuleType)g->type) : "empty");
    else snprintf(line, sizeof(line), "TURRET  %s", g ? module_name((ModuleType)g->type) : "empty");
    draw_text(renderer, font, line, 40, 40, AMBER, 0);
    if (ship_max_hull() > 0) {
        snprintf(line, sizeof(line), "HULL %d%%", ship_hull() * 100 / ship_max_hull());
        draw_text(renderer, small, line, 40, 76, ship_hull() * 4 < ship_max_hull() ? RED : DIMC, 0);
    }
    if (!paused) {
        const char* hint = "Stick aims, trigger fires. Leave the helm key gets you up.";
        int tw = 0, th = 0;
        TTF_SizeText(small, hint, &tw, &th);
        draw_text(renderer, small, hint, (VIEW_WIDTH - tw) / 2, VIEW_HEIGHT - 44, DIMC, 0);
    }
}

/* The frame as it stands after update_space_mode: drawn on its own, so it can
   be drawn more than once (split screen). */
void draw_space_mode(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font) {
    cockpit_font = font;
    if (paused && reading_journal) {
        draw_world(renderer, player, 0);
        journal_draw(renderer, font);
        return;
    }
    if (paused && settings_menu_is_open()) {
        draw_world(renderer, player, 0);
        settings_menu_draw(renderer, font);
        return;
    }
    if (paused && joining) {
        draw_world(renderer, player, 0);
        draw_join(renderer, font);
        return;
    }
    if (paused) {
        // The frozen scene, then the menu over it.
        draw_world(renderer, player, 0);

        draw_player_status(renderer, player, SDL_GetTicks());
        const char* pause_options[PAUSE_OPTION_COUNT];
        build_pause_options(pause_options);
        static const Icon pause_icons[PAUSE_OPTION_COUNT] = { ICON_RESUME, ICON_BOOT, ICON_NOTEPAD, ICON_ROCKET,
                                                              ICON_SETTINGS, ICON_HELMET, ICON_EXIT };
        draw_pause_menu(renderer, font, pause_options, pause_icons, PAUSE_OPTION_COUNT, pause_selected);
        return;
    }

    Uint32 now = SDL_GetTicks();
    // Everything from here to world_pass_end is the world, and turns with the
    // camera when it is pinned. The hull bars and the HUD come after, so they
    // stay square to the screen.
    draw_world(renderer, player, 1);
    draw_hit_flash(renderer, now);

    // No boxes on the glass: what they said is on the dash's screens now
    // (cockpit.c), and what is out there is marked where it is.
    draw_player_status(renderer, player, now);
    // What has been said to you out here, top left (comms.h).
    if (!player->destroyed) comms_draw(renderer);
    draw_station_marker(renderer, font, player);
    arms_draw_sensors(renderer, font, player, enemies, ENEMY_COUNT);
    arms_draw_bar(renderer, font);

    // (What used to be said across the middle of the canopy is in the comms panel now.)
}

/* Split screen: one player's flight -- their pause menu, notes on screen, combat nearby, gun timers, the stars round them. The field itself (rocks, ships, shots, fragments, drones) is everyone's (session.h). */
SESSION_STATE(space_mode,
    SESSION_VAR(stars) SESSION_VAR(streak_stars) SESSION_VAR(paused)
    SESSION_VAR(pause_started_at) SESSION_VAR(pause_selected) SESSION_VAR(reading_journal)
    SESSION_VAR(pause_flight_label) SESSION_VAR(cave_found_until) SESSION_VAR(recovered)
    SESSION_VAR(recovered_until) SESSION_VAR(said_line) SESSION_VAR(said_until) SESSION_VAR(in_combat) SESSION_VAR(combat_seen_at)
    SESSION_VAR(bedtime)
    SESSION_VAR(burst_end) SESSION_VAR(ready_at)
    SESSION_VAR(joining) SESSION_VAR(join_count) SESSION_VAR(join_selected) SESSION_VAR(join_slots)
    SESSION_VAR(join_requested)
    SESSION_VAR(rovers) SESSION_VAR(last_enemy_spawn_time) SESSION_VAR(last_police_spawn_time))

/* ---- online (online.c) ---- */

void space_mode_set_mirror(int on) { mirror = on; if (on) field_live = 0; }

void space_mode_tables(SpaceTables* t) {
    t->rocks = asteroids;     t->rock_count = ASTEROID_COUNT;
    t->enemies = enemies;     t->enemy_count = ENEMY_COUNT;
    t->shots = projectiles;   t->shot_count = MAX_PROJECTILES;
    t->frags = fragments;     t->frag_count = FRAGMENT_MAX_COUNT;
    t->npcs = npc_miners;     t->npc_count = CIVILIANS;
}

/* A guest's frame out there: everyone else's ships for drawing (yours
   first), and the field drifting on till the host's next word. */
void space_mode_mirror_tick(PlayerShip* mine, PlayerShip* const others[], const int looks[], const int who[], int n) {
    if (!mirror) return;
    if (n > FIELD_SHIPS - 1) n = FIELD_SHIPS - 1;
    flying[0] = mine;
    flying_who[0] = session_current();
    flying_look[0] = ship_is_owned() ? ship_look_of(ship_get()) : -1;
    for (int i = 0; i < n; i++) {
        flying[i + 1] = others[i];
        flying_who[i + 1] = who[i];
        flying_look[i + 1] = looks[i];
    }
    flying_count = n + 1;
    float fx = mine->x + mine->width / 2.0f, fy = mine->y + mine->height / 2.0f, fz = mine->z;
    update_asteroids(asteroids, ASTEROID_COUNT, fx, fy, fz);
    update_projectiles(projectiles, MAX_PROJECTILES, fx, fy, fz);
    for (int i = 0; i < ENEMY_COUNT; i++)
        if (enemies[i].alive) { enemies[i].x += enemies[i].vx; enemies[i].y += enemies[i].vy; enemies[i].z += enemies[i].vz; }
    for (int i = 0; i < CIVILIANS; i++)
        if (npc_miners[i].alive) { npc_miners[i].x += npc_miners[i].vx; npc_miners[i].y += npc_miners[i].vy; npc_miners[i].z += npc_miners[i].vz; }
    for (int i = 0; i < FRAGMENT_MAX_COUNT; i++)
        if (fragments[i].alive) { fragments[i].x += fragments[i].vx; fragments[i].y += fragments[i].vy; fragments[i].z += fragments[i].vz; }
    for (int i = 0; i < ENEMY_COUNT; i++)
        if (enemies[i].alive)
            track_jets(enemies[i].vx, enemies[i].vy, enemies[i].angle, enemies[i].jet_last, enemies[i].jet);
}
