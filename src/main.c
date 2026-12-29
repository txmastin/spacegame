#include "session.h"
#include <SDL2/SDL.h>
#include <SDL_ttf.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "decorate_mode.h"
#include "cave.h"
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

    #define SPLIT_BAR 6   // px: the black bar between split views
    int split_test = 0;   // DEV (F9): see the drawing below

    Uint32 last_time = SDL_GetTicks();
    Uint32 clock_last = last_time;   // the game clock's own: start of the last frame

    while (running) {
        SDL_Event event;

        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = 0;
            input_handle_event(&event);
            if (current_mode == MODE_MENU) start_menu_handle_event(&event);
            if (current_mode == MODE_STATION) decorate_mode_handle_event(&event);
            if (current_mode == MODE_STATION) home_deco_handle_event(&event);
        }

        /* Flying, the mouse is the stick: held to the window and read as
           movement. Anywhere else, or paused, it is a pointer again. */
        {
            SDL_bool capture = (current_mode == MODE_SPACE && !space_mode_is_paused() &&
                                !player.destroyed) ? SDL_TRUE : SDL_FALSE;
            if (SDL_GetRelativeMouseMode() != capture) SDL_SetRelativeMouseMode(capture);
            input_set_flying(capture == SDL_TRUE);
        }
        input_update();
        // DEV (F9): with the split test on, a second controller can join as
        // player 2 by pressing A or Start (docs/coop-plan.md, step 3).
        if (input_players() > 1 && !input_controller_connected_for(1)) input_claim_pad(1);
        /* DEV (F9): player 2, joined, plays on foot in a session of their own
           (session.h), starting as a copy of player 1 where they stand. In
           space their half still shows player 1's: flying apart is step 6. */
        static int p2_live = 0;
        if (!input_controller_connected_for(1) || current_mode != MODE_STATION) p2_live = 0;
        else if (!p2_live) { session_copy_current(1); p2_live = 1; }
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

        
        /* The frame in three parts: the mode in play is updated, then drawn,
           then whatever it asked for (a launch, a dock, a load) is done. Drawing
           is kept apart so a frame can be drawn more than once. */
        StartChoice choice = START_NOTHING;
        SpaceAction action = SPACE_ACTION_NONE;
        GameMode drawn = current_mode;
        /* Flying: the hull is gone. It comes apart for a moment on screen before
           the tow: a blast where it was, and the field going on without you.
           With every port gone there is nothing to return to, so the run simply
           never ends. That is the whole joke. */
        static Uint32 wrecked_at = 0;
        int wreck_showing = 0, wreck_towed = 0;

        /* DEV (F9): split screen with one player, the same view drawn twice side
           by side, to see what a half's layout and a second view cost. The
           mouse stays with the left one. Delete with the co-op work's real
           split (docs/coop-plan.md, step 1). */
        {
            static int f9_down = 0;
            int down = SDL_GetKeyboardState(NULL)[SDL_SCANCODE_F9];
            if (down && !f9_down) {
                split_test = !split_test;
                SDL_Log("DEV: split screen test %s", split_test ? "on" : "off");
                input_set_players(split_test ? 2 : 1);
            }
            f9_down = down;
        }
        // The player's update, at the size of their view (view.h).
        view_set_size(split_test ? SCREEN_WIDTH / 2 : SCREEN_WIDTH, SCREEN_HEIGHT);
        if (current_mode == MODE_MENU) {
            choice = start_menu_update(input);
        } else if (current_mode == MODE_STATION) {
            update_station_mode(input);
            if (p2_live) {   // DEV: player 2's own update, on their own controller
                session_use(1);
                update_station_mode(input_get_for(1));
                session_use(0);
            }
        } else if (current_mode == MODE_SPACE) {
            if (player.destroyed && station_any_alive() && wrecked_at == 0) {
                wrecked_at = SDL_GetTicks() | 1;
                if (ship_is_owned())   // your hull breaking up, as its yard drew it
                    shipfx_wreck(ship_look_hull(ship_look_of(ship_get()))->path, 0,
                                 player.x + player.width / 2.0f, player.y + player.height / 2.0f, player.z,
                                 0.0f, 0.0f, 0.0f, player.angle);
                vfx_height(player.z, 0.0f);
                vfx_blast(VFX_SPACE, player.x + player.width / 2.0f, player.y + player.height / 2.0f,
                          0.0f, 0.0f, 1.0f);
            }
            if (player.destroyed && station_any_alive() && SDL_GetTicks() - wrecked_at < 1800)
                wreck_showing = 1;
            else if (player.destroyed && station_any_alive())
                wreck_towed = 1;
            else
                action = update_space_mode(&player, input);
        }

        view_window_size();

        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);

        int view_count = split_test ? 2 : 1;
        Uint64 draw_from = SDL_GetPerformanceCounter();
        view_frame_begin();
        // TRYING OUT: the whole frame through the retro filter (F7), anywhere.
        // Once for the whole window, however many views are on it.
        int retro = retro_begin(renderer);
        for (int v = 0; v < view_count; v++) {
            SDL_Rect area = view_count == 1 ? (SDL_Rect){ 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT }
                                            : (SDL_Rect){ v * SCREEN_WIDTH / 2, 0, SCREEN_WIDTH / 2, SCREEN_HEIGHT };
            view_begin(renderer, v, area, v == 0);
            int own = v == 1 && p2_live && drawn == MODE_STATION;   // DEV: player 2's own view
            if (own) session_use(1);
            if (drawn == MODE_MENU) {
                start_menu_draw(renderer, font);
            } else if (drawn == MODE_STATION) {
                draw_station_mode(renderer, font);
            } else if (drawn == MODE_SPACE) {
                if (!retro) pixelgrid_begin(renderer);   // TRYING OUT (F6): the frame on a coarse pixel grid
                if (wreck_showing)    space_mode_draw_wreck(&player, renderer, font);
                else if (!wreck_towed) draw_space_mode(&player, renderer, font);
                if (!retro) pixelgrid_end(renderer, font);
            }
            if (own) session_use(0);
            if (v == 1 && !p2_live) {   // DEV: the split test's second player, joining or joined
                const char* says = input_controller_connected_for(1) ? "Player 2: on foot only, for now"
                                                                     : "Player 2: press A on a controller";
                int tw = 0, th = 0;
                TTF_SizeText(font, says, &tw, &th);
                SDL_Rect back = { VIEW_WIDTH / 2 - tw / 2 - 24, VIEW_HEIGHT / 2 - th / 2 - 14, tw + 48, th + 28 };
                skin_panel(renderer, back, SKIN_CARD, 235);
                draw_text(renderer, font, says, back.x + 24, back.y + 14, SKIN_ACCENT, 0);
            }
            view_end(renderer);
        }
        retro_end(renderer, font);
        /* Split: a thin black bar down the middle, so the two halves read
           as two screens. Drawn last, over the filtered frame, so it stays
           sharp and black. */
        if (view_count > 1) {
            SDL_Rect bar = { SCREEN_WIDTH / 2 - SPLIT_BAR / 2, 0, SPLIT_BAR, SCREEN_HEIGHT };
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderFillRect(renderer, &bar);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        }
        if (split_test) {   // DEV: what drawing the frame costs, every 2 s
            static double spent = 0.0;
            static int frames = 0;
            static Uint32 since = 0;
            spent += (double)(SDL_GetPerformanceCounter() - draw_from) * 1000.0 / (double)SDL_GetPerformanceFrequency();
            frames++;
            if (!since) since = SDL_GetTicks();
            if (SDL_GetTicks() - since >= 2000) {
                SDL_Log("DEV: split test, drawing %.2f ms a frame (%d frames)", spent / frames, frames);
                spent = 0.0; frames = 0; since = SDL_GetTicks();
            }
        }

        if (current_mode == MODE_MENU) {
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
            if (wreck_towed) {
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
            } else if (action == SPACE_ACTION_REDOCK) {
                // Word of the run starts at the port you came home to.
                int home = world.player.station;
                daily_report_kills(home, player.pirates_eliminated);
                daily_report_crime(home, bounty_get() - bounty_at_launch);

                // Nothing is paid for docking: contracts are turned in at the desks.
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

        SDL_RenderPresent(renderer);
        // The song for where you are: walking about on an asteroid, or anywhere
        // else in the game (stations, and flying, till space has its own).
        // A fight has its own song, wherever it is.
        if ((current_mode == MODE_STATION && combat_active()) ||
            (current_mode == MODE_SPACE && space_mode_in_combat()))
            music_play_combat();
        else if (current_mode == MODE_STATION && station_map_is_cave())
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

