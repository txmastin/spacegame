#include "space_mode.h"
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
#include "bounty.h"
#include "cave.h"
#include "vfx.h"

static Asteroid asteroids[ASTEROID_COUNT];
static Enemy enemies[ENEMY_COUNT];
static Projectile projectiles[MAX_PROJECTILES] = {0};
static Fragment fragments[FRAGMENT_MAX_COUNT];
static Rover rovers[ROVER_MAX_DRONES];
static NpcMiner npc_miners[NPC_MAX_MINERS];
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
enum { PAUSE_RESUME, PAUSE_JOURNAL, PAUSE_FLIGHT, PAUSE_CAMERA, PAUSE_EXIT, PAUSE_OPTION_COUNT };
static int reading_journal = 0;   // the journal is open over the pause menu

static char pause_flight_label[40];
static char pause_camera_label[40];

static void build_pause_options(const char* labels[PAUSE_OPTION_COUNT]) {
    snprintf(pause_flight_label, sizeof(pause_flight_label),
             "Controls: %s", flight_model_name());
    snprintf(pause_camera_label, sizeof(pause_camera_label),
             "Camera: %s", camera_is_pinned() ? "Pinned" : "Fixed");

    labels[PAUSE_RESUME] = "Resume";
    labels[PAUSE_JOURNAL] = "Journal";
    labels[PAUSE_FLIGHT] = pause_flight_label;
    labels[PAUSE_CAMERA] = pause_camera_label;
    labels[PAUSE_EXIT]   = "Exit Game";
}

void start_space_mode() {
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


void init_space_mode(PlayerShip* player) {
    arms_reset();      // cooldowns and anything still running end with the last flight
    shipfx_clear();
    // A Dreadnought is a bigger target than a Scout, so the box comes from the
    // hull being flown rather than being the same 25x15 for everyone.
    int hit = ship_hit_size();

    // Out of whichever port you are docked at, or off the rock you were in.
    float port_x = station_x(world.player.station);
    float port_y = station_y(world.player.station);
    if (cave_is_inside()) {
        port_x = world.cave.x;
        port_y = world.cave.y - STATION_LAUNCH_OFFSET + CAVE_RADIUS + 120.0f;
        cave_leave();
    }

    *player = (PlayerShip){
        .width = hit, .height = hit,
        // Undocked and clear of the ring, with the port still in view behind.
        .x = port_x - hit / 2.0f,
        .y = port_y + STATION_LAUNCH_OFFSET - hit / 2.0f,
        .vx = 0, .vy = 0, .ax = 0, .ay = 0,
        .thrust = 0.1f,
        .damping = 0.95f,
        // Nose pointed away from the port. Under the Newtonian model the
        // heading decides where a burn takes you, so it has to start sane;
        // the arcade model overwrites it from the aim device immediately.
        .angle = 1.5707963f,   /* +Y, straight out of the dock */
        .spin = 0.0f,
        .pirates_eliminated = 0,
        .destroyed = 0,
        .mining_manual = 0,
        .mining_auto = ship_mining_is_automatic(),
        .mining_range = ship_mining_range()
    };

    camera_reset(port_x, port_y + STATION_LAUNCH_OFFSET);

    // Clear the field: enemies and shots from the last trip must not survive it.
    SDL_memset(enemies, 0, sizeof(enemies));
    SDL_memset(projectiles, 0, sizeof(projectiles));
    fragments_reset(fragments, FRAGMENT_MAX_COUNT);
    fabricator_reset();
    rovers_reset(rovers, ROVER_MAX_DRONES);
    npc_reset(npc_miners, NPC_MAX_MINERS);
    last_enemy_spawn_time = SDL_GetTicks();
    last_police_spawn_time = SDL_GetTicks();

    // Scatter the field around where the ship actually appears, not around
    // the station it launches from, or the opening view is off-centre.
    // Clear the whole array first: the opening field only fills part of it now,
    // and anything left behind would still read as a live rock.
    SDL_memset(asteroids, 0, sizeof(asteroids));

    int opening = (int)(ASTEROID_COUNT *
                        difficulty_asteroid_density_at(
                            difficulty_level_at(STATION_LAUNCH_OFFSET)) + 0.5f);
    spawn_asteroids(asteroids, opening, port_x, port_y + STATION_LAUNCH_OFFSET);
    spawn_stars(stars, STAR_COUNT);
    spawn_streak_stars(streak_stars, STREAK_STAR_COUNT);
}

/* The world, turned with the camera when it is pinned: everything up to the
   hull bars and the HUD, which stay square to the screen. A wrecked ship is
   not drawn; its explosion is. */
static void draw_world(SDL_Renderer* renderer, const PlayerShip* player, int beam) {
    world_pass_begin(renderer, player->angle);
    draw_stars(renderer, stars, STAR_COUNT);
    draw_streak_stars(renderer, streak_stars, STREAK_STAR_COUNT);
    draw_station(renderer, player);
    draw_cave_site(renderer, player);
    if (!player->destroyed) draw_player_ship(renderer, player);
    draw_asteroids(renderer, asteroids, ASTEROID_COUNT);
    draw_npc_miners(renderer, npc_miners, NPC_MAX_MINERS, asteroids, ASTEROID_COUNT);
    draw_fragments(renderer, fragments, FRAGMENT_MAX_COUNT, SDL_GetTicks());
    draw_rovers(renderer, rovers, ROVER_MAX_DRONES, ship_rover_drones());
    draw_enemies(renderer, enemies, ENEMY_COUNT);
    shipfx_draw_wrecks(renderer, camera_x(), camera_y());
    draw_projectiles(renderer, projectiles, MAX_PROJECTILES);
    if (beam && !player->destroyed)
        draw_mining_beam(renderer, player, asteroids, ASTEROID_COUNT, enemies, ENEMY_COUNT);
    if (!player->destroyed)
        draw_weapon_beam(renderer, player, asteroids, ASTEROID_COUNT, enemies, ENEMY_COUNT);
    vfx_draw(renderer, VFX_SPACE, camera_x(), camera_y(), 1.0f, world_pass_turn());
    arms_draw_world(renderer, player, enemies, ENEMY_COUNT, input_get()->boost);
    world_pass_end(renderer);
}

void space_mode_draw_wreck(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font) {
    update_asteroids(asteroids, ASTEROID_COUNT, player->x, player->y);
    draw_world(renderer, player, 0);
    draw_ui_box(renderer, font, player);
}

SpaceAction update_space_mode(PlayerShip* player, SDL_Renderer* renderer,
                              const InputState* input, TTF_Font* font) {
    SpaceAction action = SPACE_ACTION_NONE;

    if (paused && reading_journal) {
        // Esc or B back to the menu, not out of it.
        if (!journal_update(input) || input->pause) reading_journal = 0;
        draw_world(renderer, player, 0);
        journal_draw(renderer, font);
        return action;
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
                case PAUSE_JOURNAL: reading_journal = 1; journal_open(); break;
                case PAUSE_FLIGHT:
                    // Cycle the flight model in place. The heading survives, so
                    // whichever way the ship is pointing it stays pointing.
                    flight_next_model();
                    player->spin = 0.0f;   // no leftover rotation in any of them
                    break;
                case PAUSE_CAMERA:
                    camera_set_pinned(!camera_is_pinned());
                    break;
                case PAUSE_EXIT: action = SPACE_ACTION_EXIT; break;
                default: break;
            }
        }

        // Redraw the frozen scene, then the menu over it.
        draw_world(renderer, player, 0);

        draw_player_status(renderer, player, SDL_GetTicks());
        int ui_bottom = draw_ui_box(renderer, font, player);
        int mission_bottom = draw_mission_panel(renderer, font, 10, ui_bottom + 10);
        draw_cargo_panel(renderer, font, 10, mission_bottom + 10);
        const char* pause_options[PAUSE_OPTION_COUNT];
        build_pause_options(pause_options);
        static const Icon pause_icons[PAUSE_OPTION_COUNT] = { ICON_RESUME, ICON_NOTEPAD, ICON_ROCKET, ICON_SETTINGS, ICON_EXIT };
        draw_pause_menu(renderer, font, pause_options, pause_icons, PAUSE_OPTION_COUNT, pause_selected);
        return action;
    }

    if (input->toggle_contracts) ui_toggle_contracts_panel();
    if (input->toggle_hold)      ui_toggle_hold_panel();

    // Docking: fly into any port's ring and use the interact control. That
    // port is where you will step off.
    int dock = station_dock_target(player);
    if (dock >= 0 && input->interact) {
        world.player.station = dock;
        action = SPACE_ACTION_REDOCK;
    } else if (input->interact &&
               cave_landing_here(player->x + player->width / 2.0f, player->y + player->height / 2.0f)) {
        action = SPACE_ACTION_LAND;
    }

    /* Now and then the field turns up a hollow rock somewhere ahead -- if
       you have a scanner running to pick it out. Without one a hollow rock
       is just a rock: none are found, and one found before is lost track of. */
    if (ship_aux_level(AUX_SCANNER) > 0) {
        if (cave_space_update(player->x + player->width / 2.0f, player->y + player->height / 2.0f,
                              player->vx, player->vy, SDL_GetTicks()))
            cave_found_until = SDL_GetTicks() + 4500;
    } else if (world.cave.active && !cave_is_inside()) {
        world.cave.active = 0;
    }

    // Threat is where you are, not how long you have played: the range to
    // the nearest port, living or not.
    difficulty_set_player_distance(station_range_from(player->x + player->width / 2.0f,
                                                      player->y + player->height / 2.0f));

    // Aim follows whichever device was used last. A centred stick holds the last
    // heading rather than snapping back, so the ship never drifts its aim. The
    // hull always sits at the middle of the screen, so the mouse aims against
    // the screen centre rather than the ship's world position.
    // Under the Newtonian model the hull has its own heading: it is turned with
    // the rudder in move_player_ship_newtonian and never snapped to a device.
    // The arcade model normally points the nose wherever the player is aiming,
    // but not with the camera pinned -- snapping the nose there would fling the
    // whole view around, so it steers at a rate instead, without the momentum.
    if (!flight_is_newtonian()) {
        if (camera_is_pinned()) {
            turn_player_ship(player, input->turn);
        } else if (input->aim_source == AIM_SOURCE_STICK) {   /* twin-stick aim */
            if (input->aim_active)
                player->angle = atan2f(input->aim_y, input->aim_x);
        } else {
            player->angle = atan2f(input->mouse_y - VIEW_HEIGHT / 2.0f,
                                   input->mouse_x - VIEW_WIDTH / 2.0f);
        }
    }

    // Fire the hardpoints. Slot 0 is the left mouse button, slot 1 the right.
    // The guns and launchers are arms.c's; the two lasers are run here.
    // A beam laser fires a burst on the trigger, then has to recharge.
    static const Uint32 BURST_MS[4]    = { 0, 300, 320, 340 };
    static const Uint32 RECHARGE_MS[4] = { 0, 700, 730, 760 };
    static Uint32 burst_end[HARDPOINT_MAX], ready_at[HARDPOINT_MAX];
    Uint32 now = SDL_GetTicks();
    player->beam_firing = 0;
    player->beam_size = 0;
    const Ship* ship = ship_get();

    player->mining_manual = 0;   // set below only while the trigger is held
    player->mining_auto = ship_mining_is_automatic();
    player->mining_range = ship_mining_range();
    player->mining_size = ship_module_size(MODULE_MINING_LASER);

    for (int i = 0; i < ship_hardpoint_count(); i++) {
        if (!ship->hardpoint[i].on) continue;
        int size = ship->hardpoint[i].size & 3;

        if (ship->hardpoint[i].type == MODULE_BEAM_LASER) {
            if (input->hardpoint[i] && now >= ready_at[i]) {
                burst_end[i] = now + BURST_MS[size];
                ready_at[i] = burst_end[i] + RECHARGE_MS[size];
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
                // Always available by hand, even with an auto-miner running.
                player->mining_manual = 1;
                break;

            default:
                break;
        }
    }
    // Everything else on the hardpoints, and the ability keys. A on a pad
    // docks when there is a port to dock at, so it waits its turn then.
    arms_fire(player, input, projectiles, MAX_PROJECTILES, enemies, ENEMY_COUNT,
              npc_miners, NPC_MAX_MINERS, input->interact);

    // Enemy spawn logic
    int enemies_alive = 0;
    for (int i = 0; i < ENEMY_COUNT; i++)
        if (enemies[i].alive) enemies_alive++;

    if (now - last_enemy_spawn_time > difficulty_spawn_interval_ms() &&
        enemies_alive < difficulty_max_enemies()) {
        for (int i = 0; i < ENEMY_COUNT; i++) {
            if (!enemies[i].alive) {
                spawn_enemy(&enemies[i]);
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

        if (m->holed_up) continue;   // not flying: dug in, on foot (cave.h)

        float dx = m->x - (player->x + player->width / 2.0f);
        float dy = m->y - (player->y + player->height / 2.0f);
        if (dx * dx + dy * dy > BOUNTY_SPAWN_RANGE * BOUNTY_SPAWN_RANGE) continue;

        // A free slot, or else the rank-and-file pirate furthest away makes room.
        int slot = -1;
        float worst = -1.0f;
        for (int i = 0; i < ENEMY_COUNT; i++) {
            if (!enemies[i].alive) { slot = i; break; }
            if (enemies[i].bounty_id || enemies[i].faction != FACTION_PIRATE) continue;
            float ex = enemies[i].x - player->x, ey = enemies[i].y - player->y;
            float d = ex * ex + ey * ey;
            if (d > worst) { worst = d; slot = i; }
        }
        if (slot >= 0) spawn_bounty(&enemies[slot], m);
    }

    // The law answers your bounty, setting out from the port.
    Uint32 police_interval = bounty_police_interval_ms();
    if (police_interval > 0 && now - last_police_spawn_time > police_interval) {
        int police_alive = 0;
        for (int i = 0; i < ENEMY_COUNT; i++)
            if (enemies[i].alive && enemies[i].faction == FACTION_POLICE) police_alive++;

        if (police_alive < bounty_police_cap()) {
            for (int i = 0; i < ENEMY_COUNT; i++) {
                if (enemies[i].alive) continue;
                spawn_police(&enemies[i],
                             player->x + player->width / 2.0f,
                             player->y + player->height / 2.0f);
                last_police_spawn_time = now;
                break;
            }
        }
    }

    // Stick up is negative Y, and forward is up. A pinned camera turns the
    // screen axes with the view, so every model flies ship-local under one --
    // otherwise the stick would change its mind each time the ship came round.
    float forward = -input->move_y, strafe = input->move_x;

    // The thrusters fitted, against the hull's mass.
    player->thrust = ship_acceleration();

    if (flight_is_newtonian()) {
        move_player_ship_newtonian(player, forward, strafe,
                                   input->turn, input->boost, input->brake);
    } else if (flight_is_simple()) {
        // The stick names a cruise speed; the hull eases in and out of it.
        float dir_x = input->move_x, dir_y = input->move_y;
        if (camera_is_pinned())
            ship_local_axes(player, forward, strafe, &dir_x, &dir_y);
        move_player_ship_simple(player, dir_x, dir_y, input->boost);
    } else if (camera_is_pinned()) {
        // Hybrid keeps its momentum; only the axes it burns along change. The
        // rudder above already set the heading, so this adds no torque.
        move_player_ship_newtonian(player, forward, strafe,
                                   0.0f, input->boost, input->brake);
    } else {
        move_player_ship(player, input->move_x, input->move_y,
                         input->boost, input->brake);
    }

    /* What the thrusters did, in the hull's own axes, so the right jets show:
       the push this frame, the turn, and on the brake whatever opposes the drift. */
    {
        static float last_angle = 0.0f;
        float da = player->angle - last_angle;
        while (da >  3.1415927f) da -= 6.2831853f;
        while (da < -3.1415927f) da += 6.2831853f;
        last_angle = player->angle;

        float nx = cosf(player->angle), ny = sinf(player->angle);
        float k = player->thrust > 0.0001f ? player->thrust : 1.0f;
        float fwd  = (player->ax * nx + player->ay * ny) / k;
        float side = (player->ax * -ny + player->ay * nx) / k;
        float turn = flight_is_newtonian() ? input->turn : da * 40.0f;
        if (input->brake) {
            float vf = player->vx * nx + player->vy * ny, vs = player->vx * -ny + player->vy * nx;
            float speed = sqrtf(vf * vf + vs * vs);
            if (speed > 0.05f) { fwd -= vf / speed; side -= vs / speed; }
            if (fabsf(player->spin) > 0.002f) turn -= player->spin > 0 ? 1.0f : -1.0f;
        }
        #define JET_CLAMP(v) ((v) > 1.0f ? 1.0f : (v) < -1.0f ? -1.0f : (v))
        player->jet_fwd = JET_CLAMP(fwd);
        player->jet_side = JET_CLAMP(side);
        player->jet_turn = JET_CLAMP(turn);
        #undef JET_CLAMP
    }
    camera_center_on(player->x + player->width / 2.0f,
                     player->y + player->height / 2.0f);

    float focus_x = player->x + player->width / 2.0f;
    float focus_y = player->y + player->height / 2.0f;

    // Keep the field populated to whatever this part of space supports. Empty
    // slots are refilled immediately, so the field can never be outrun; the
    // target itself is what thins out as you leave the belt.
    int target_rocks = (int)(ASTEROID_COUNT * difficulty_asteroid_density() + 0.5f);
    int alive_rocks = 0;
    for (int i = 0; i < ASTEROID_COUNT; i++)
        if (asteroids[i].alive) alive_rocks++;

    for (int i = 0; i < ASTEROID_COUNT && alive_rocks < target_rocks; i++) {
        if (asteroids[i].alive) continue;
        spawn_asteroid(&asteroids[i], focus_x, focus_y, player->vx, player->vy);
        alive_rocks++;
    }
    update_enemies(enemies, ENEMY_COUNT, player, projectiles, MAX_PROJECTILES);
    update_projectiles(projectiles, MAX_PROJECTILES, focus_x, focus_y);
    arms_update(player, projectiles, MAX_PROJECTILES, enemies, ENEMY_COUNT);
    handle_collisions(player, projectiles, MAX_PROJECTILES, asteroids, ASTEROID_COUNT,
                      enemies, ENEMY_COUNT, fragments, FRAGMENT_MAX_COUNT,
                      npc_miners, NPC_MAX_MINERS, difficulty_level(), now);
    fragments_update(fragments, FRAGMENT_MAX_COUNT, player, now);
    fabricator_update(now);
    ship_update_shield(now);
    npc_update(npc_miners, NPC_MAX_MINERS, asteroids, ASTEROID_COUNT,
               focus_x, focus_y, difficulty_level(), now);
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
    update_asteroids(asteroids, ASTEROID_COUNT, focus_x, focus_y);

    // Everything from here to world_pass_end is the world, and turns with the
    // camera when it is pinned. The hull bars and the HUD come after, so they
    // stay square to the screen.
    draw_world(renderer, player, 1);

    draw_player_status(renderer, player, now);
    int ui_bottom = draw_ui_box(renderer, font, player);
    int mission_bottom = draw_mission_panel(renderer, font, 10, ui_bottom + 10);
    draw_cargo_panel(renderer, font, 10, mission_bottom + 10);
    draw_station_marker(renderer, font, player);
    arms_draw_sensors(renderer, font, player, enemies, ENEMY_COUNT);
    arms_draw_bar(renderer, font);

    if (!SDL_TICKS_PASSED(SDL_GetTicks(), cave_found_until)) {
        const char* line = world.cave.cursed ? "SENSORS: HOLLOW ASTEROID - ALIEN ORGANISM, UNKNOWN BIOLOGY"
                                             : "SENSORS: HOLLOW ASTEROID, SIGNS OF LIFE";
        int tw = 0, th = 0;
        TTF_SizeText(font, line, &tw, &th);
        draw_text(renderer, font, line, (VIEW_WIDTH - tw) / 2, VIEW_HEIGHT / 4 - 40,
                  world.cave.cursed ? (SDL_Color){ 200, 120, 255, 255 } : (SDL_Color){ 120, 230, 255, 255 }, 0);
    }

    if (recovered >= 0 && !SDL_TICKS_PASSED(SDL_GetTicks(), recovered_until)) {
        char line[96];
        snprintf(line, sizeof(line), "RECOVERED: %s", artifact_def(recovered)->name);
        int tw = 0, th = 0;
        TTF_SizeText(font, line, &tw, &th);
        draw_text(renderer, font, line, (VIEW_WIDTH - tw) / 2, VIEW_HEIGHT / 4,
                  (SDL_Color){ 255, 215, 120, 255 }, 0);
    }

    return action;
}

