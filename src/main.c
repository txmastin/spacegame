#include <SDL2/SDL.h>
#include <SDL_ttf.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "decorate_mode.h"
#include "cave.h"
#include "game_mode.h"
#include "station_mode.h"
#include "space_mode.h"
#include "entity.h"
#include "input.h"
#include "render.h"
#include "sprite.h"
#include "skin.h"
#include "vfx.h"
#include "shipfx.h"
#include "camera.h"
#include "cargo.h"
#include "bounty.h"
#include "reputation.h"
#include "station.h"
#include "station_map.h"
#include "save.h"
#include "world.h"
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
static int load_world(void) {
    new_world("", appearance_plain(LOOK_PILOT));
    if (!save_load()) return 0;
    SDL_Log("Loaded %s", save_path());

    // A save from partway through development can lack whole systems.
    // Fill in anything missing rather than throw the save away.
    if (world.foe_count == 0) foes_generate();
    if (world.player.skill[0] == 0) skills_init();
    if (world.player.weapons_owned == 0) gear_init();
    if (world.player.health <= 0) world.player.health = 1;
    people_apply_layout();   // the shared layout says where people keep to
    station_mode_restore();
    return 1;
}

int main(int argc, char** argv) {
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
    if (TTF_Init() < 0) {
        fprintf(stderr, "TTF_Init failed: %s\n", TTF_GetError());
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow("Kepler Belt",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        VIEW_WIDTH, VIEW_HEIGHT, SDL_WINDOW_SHOWN);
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
    (void)argc; (void)argv;

    // Start at the menu: continue a character, or make a new one, to its song.
    music_init();
    start_menu_open();
    music_play_menu();
    GameMode current_mode = MODE_MENU;
    int running = 1;

    // Mode-specific state
    PlayerShip player;
    int bounty_at_launch = 0;
    // init_space_mode(&player);  // initializes asteroids, enemies, player, etc.

    Uint32 last_time = SDL_GetTicks();
    Uint32 clock_last = last_time;   // the game clock's own: start of the last frame

    while (running) {
        SDL_Event event;

        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = 0;
            input_handle_event(&event);
            if (current_mode == MODE_MENU) start_menu_handle_event(&event);
            if (current_mode == MODE_STATION) decorate_mode_handle_event(&event);
        }

        input_update();
        const InputState* input = input_get();

        // One clock for both modes. A long stall (a dragged window) is not
        // counted, so the world never lurches forward by hours.
        // Measured start to start: last_time is reset after the frame's pacing
        // delay, so it would leave out nearly the whole frame.
        Uint32 frame_start = SDL_GetTicks();
        float frame_seconds = (frame_start - clock_last) / 1000.0f;
        clock_last = frame_start;
        int paused = current_mode == MODE_MENU    ? 1
                   : current_mode == MODE_STATION ? station_mode_is_paused()
                                                  : space_mode_is_paused();
        if (!paused) clock_tick(frame_seconds > 0.25f ? 0.25f : frame_seconds);
        if (current_mode != MODE_MENU) refine_update();   // the refiners work on the clock
        if (current_mode != MODE_MENU) daily_catch_up();   // nothing happens until midnight

        // DEBUG: instant cash for trying out equipment. Delete this block, the
        // `debug_credits` field, and its bindings in input.c when done testing.
        if (input->debug_credits && current_mode != MODE_MENU) {
            credits_add(DEBUG_CREDIT_GRANT);
            SDL_Log("DEBUG: +%d credits (balance %d)", DEBUG_CREDIT_GRANT, credits_get());
        }

        
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);

        if (current_mode == MODE_MENU) {
            StartChoice choice = start_menu_update(input);
            start_menu_draw(renderer, font);
            if (choice == START_QUIT) running = 0;
            if (choice == START_CONTINUE) {
                save_use_slot(start_menu_slot());
                if (load_world()) current_mode = MODE_STATION;
            }
            if (choice == START_NEW) {
                save_use_slot(start_menu_slot());
                new_world(start_menu_name(), start_menu_look());
                station_mode_reset();
                save_write();
                current_mode = MODE_STATION;
            }
            // The confirm press is spent here, not on whatever is in front of you.
            if (current_mode != MODE_MENU) {
                input_consume_edges();
                music_play_game(1500);   // the menu's song fades, the game's comes in
            }
        } else if (current_mode == MODE_STATION) {
            update_station_mode(input);
            draw_station_mode(renderer, font);

            if (station_take_quit_request()) running = 0;

            // Walking into the hangar is the only way out to space now.
            if (station_take_launch_request()) {
                start_space_mode();
                init_space_mode(&player);
                bounty_at_launch = bounty_get();
                current_mode = MODE_SPACE;
                // The interact press is spent here, so space mode does not read
                // it again as a docking request on the same frame.
                input_consume_edges();
            }
        } else if (current_mode == MODE_SPACE) {
            // With every port gone there is nothing to return to, so the run
            // simply never ends. That is the whole joke.
            /* The hull is gone. It comes apart for a moment on screen before
               the tow: a blast where it was, and the field going on without
               you. */
            static Uint32 wrecked_at = 0;
            if (player.destroyed && station_any_alive() && wrecked_at == 0) {
                wrecked_at = SDL_GetTicks() | 1;
                if (ship_is_owned())   // your hull breaking up, as its yard drew it
                    shipfx_wreck(ship_look_hull(ship_look_of(ship_get()))->path, 0,
                                 player.x + player.width / 2.0f, player.y + player.height / 2.0f,
                                 0.0f, 0.0f, player.angle);
                vfx_blast(VFX_SPACE, player.x + player.width / 2.0f, player.y + player.height / 2.0f,
                          0.0f, 0.0f, 1.0f);
            }
            if (player.destroyed && station_any_alive() && SDL_GetTicks() - wrecked_at < 1800) {
                space_mode_draw_wreck(&player, renderer, font);
            } else if (player.destroyed && station_any_alive()) {
                // Ship destroyed: contracts and hull are both forfeit. You are
                // towed to the nearest port still standing.
                wrecked_at = 0;
                vfx_clear(VFX_SPACE);
                float wx = player.x + player.width / 2.0f;
                float wy = player.y + player.height / 2.0f;
                world.player.station = station_nearest(wx, wy);
                mission_abandon_all();
                ship_destroy();
                mission_board_generate();
                station_mode_reset();
                current_mode = MODE_STATION;
                save_write();
            }
            else {
                SpaceAction action = update_space_mode(&player, renderer, input, font);
                if (action == SPACE_ACTION_REDOCK) {
                    // Word of the run starts at the port you came home to.
                    int home = world.player.station;
                    int done[MFACTION_COUNT] = { 0 };
                    for (int m = 0; m < world.missions.active_count; m++)
                        if (world.missions.active[m].complete) done[world.missions.active[m].faction]++;
                    for (int f = 0; f < MFACTION_COUNT; f++)
                        daily_report_contracts(home, f, done[f]);
                    daily_report_kills(home, player.pirates_eliminated);
                    daily_report_crime(home, bounty_get() - bounty_at_launch);

                    mission_turn_in_completed();
                    mission_board_generate();
                    station_mode_reset();
                    current_mode = MODE_STATION;
                    save_write();
                } else if (action == SPACE_ACTION_LAND) {
                    // Down onto the rock and in, on foot.
                    cave_land(player.x + player.width / 2.0f, player.y + player.height / 2.0f);
                    station_mode_enter_cave();
                    current_mode = MODE_STATION;
                    input_consume_edges();
                    save_write();
                } else if (action == SPACE_ACTION_EXIT) {
                    running = 0;
                }
            }
        }

        SDL_RenderPresent(renderer);
        // The song for where you are: walking about on an asteroid, or anywhere
        // else in the game (stations, and flying, till space has its own).
        if (current_mode == MODE_STATION && station_map_is_cave())
            music_play_asteroid(1500);
        else if (current_mode == MODE_STATION || current_mode == MODE_SPACE)
            music_play_game(1500);
        music_update();
        tap_frame_end();   // what was drawn is what a click lands on

        Uint32 frame_time = SDL_GetTicks() - last_time;
        if (pace_frames && frame_time < 16) SDL_Delay(16 - frame_time);
        last_time = SDL_GetTicks();
    }

    // Docked is the only safe place to stop; a run in flight is not banked.
    if (current_mode == MODE_STATION) save_write();

    input_shutdown();
    render_shutdown();          // the pinned camera's offscreen target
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

