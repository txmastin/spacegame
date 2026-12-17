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
#include "clock.h"

#include <SDL.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

/* On foot. You walk a station's decks tile by tile; facing a counter or a
   person and pressing interact opens a screen over the room. The shop screens
   are the ones the station always had; conversations and travel are new. */

typedef enum {
    SCREEN_NONE,     // walking
    SCREEN_SHOP,     // one of the counters, see open_dest
    SCREEN_TALK,
    SCREEN_TRAVEL
} Screen;

static Walker player;
static Uint32 last_tick = 0;

static Screen screen = SCREEN_NONE;
static StationDest open_dest = DEST_NONE;
static int open_building = -1;   // the bar whose roster is open

static int board_selected = 0;
static MissionFaction board_tab = MFACTION_DEVELOPMENT;   /* the leftmost tab */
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

/* A line shown for a few seconds, e.g. "Not enough credits." */
static char notice[96];
static Uint32 notice_until = 0;

static void show_notice(const char* text) {
    snprintf(notice, sizeof(notice), "%s", text);
    notice_until = SDL_GetTicks() + 2500;
}

int station_take_launch_request(void) {
    int requested = launch_requested;
    launch_requested = 0;
    return requested;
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
    Facing facing = FACE_DOWN;
    if (station_map_kind(x, y - 1) == TILE_COUNTER) facing = FACE_UP;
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
    // Whether you docked or were towed in, you step off in the hangar.
    station_map_set_current(world.player.station);
    world.player.visited |= 1u << world.player.station;
    place_at_arrival(geo_port_district(world.player.station), DEST_HANGAR);
    last_tick = SDL_GetTicks();

    close_screens();
    launch_requested = 0;

    contracts_build(board_tab);
    board_selected = contracts_first_selectable();

    hangar_build_loadout();
    hangar_selected = hangar_default_row();
    hangar_build_store();
    outfitter_selected = hangar_first_selectable();
    hangar_build_shipyard();
    shipyard_selected = hangar_first_selectable();
}

void station_mode_restore(void) {
    station_mode_reset();

    // Put them back where the save left them, if that spot still makes sense
    // on this map; otherwise the hangar it is.
    PlayerRecord* p = &world.player;
    if (p->foot_valid && station_map_walkable(p->foot_x, p->foot_y)) {
        walker_place(&player, p->foot_x, p->foot_y, p->foot_facing);
        remember_position();
    }
}

/* ---- shop screens ---- */

// Rebuilds the open screen's contents, so it is never empty or stale.
static void refresh_panel(void) {
    switch (open_dest) {
        case DEST_MISSIONS:  contracts_build(board_tab); break;
        case DEST_OUTFITTER: hangar_build_store();       break;
        case DEST_SHIPYARD:  hangar_build_shipyard();    break;
        case DEST_HANGAR:    hangar_build_loadout();     break;
        case DEST_LOUNGE:    lounge_build(station_map_current(), open_building); break;
        default: break;
    }
}

// Opens a screen with its cursor somewhere sensible. The rows can change
// between visits, so an old cursor might point past the end.
static void open_shop(StationDest dest, int building) {
    screen = SCREEN_SHOP;
    open_dest = dest;
    open_building = building;
    refresh_panel();
    board_selected = contracts_first_selectable();
    lounge_selected = lounge_first_selectable();
    if (dest == DEST_OUTFITTER)     outfitter_selected = hangar_first_selectable();
    else if (dest == DEST_SHIPYARD) shipyard_selected = hangar_first_selectable();
    else                            hangar_selected = hangar_default_row();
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
    if (input->menu_left || input->menu_right) {
        int step = input->menu_right ? 1 : -1;
        board_tab = (MissionFaction)((board_tab + step + MFACTION_COUNT) % MFACTION_COUNT);
        contracts_build(board_tab);
        board_selected = contracts_first_selectable();
        return;
    }

    contracts_build(board_tab);   // deliveries and purchases reflow immediately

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
            // The trip happens off screen: time passes and you step off at
            // the far port's hangar.
            int to, minutes;
            hangar_last_course(&to, &minutes);
            clock_advance(minutes);
            world.player.station = to;
            station_mode_reset();
            save_write();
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
    close_screens();
    station_map_set_current(o->station);
    place_at_arrival(o->district, o->via);
    save_write();
}

/* ---- walking ---- */

// Reduces the stick or keys to one of four directions, or none. The larger
// axis wins, so a slightly diagonal stick still walks in a straight line.
static void walk_direction(const InputState* input, int* dx, int* dy) {
    const float deadzone = 0.4f;
    float mx = input->move_x, my = input->move_y;
    *dx = *dy = 0;

    if (fabsf(mx) < deadzone && fabsf(my) < deadzone) return;
    if (fabsf(mx) >= fabsf(my)) *dx = (mx > 0) ? 1 : -1;
    else                        *dy = (my > 0) ? 1 : -1;
}

// Uses whatever is in front of the player, if anything.
static void interact_ahead(void) {
    int fx, fy;
    walker_facing_tile(&player, &fx, &fy);

    int person = people_at(station_map_current(), fx, fy);
    if (person >= 0) {
        if (station_map_kind(fx, fy) == TILE_BED) {
            show_notice("They are asleep.");
            return;
        }
        open_talk(person);
        return;
    }

    // Past a counter to the keeper behind it, if there is one.
    StationDest dest = station_map_dest(fx, fy);
    if (dest == DEST_NONE) return;

    if (dest == DEST_TRAM || dest == DEST_SHUTTLE)
        open_travel(dest, station_map_district_at(fx, fy));
    else
        open_shop(dest, station_map_building_at(fx, fy));
}

static void update_walking(const InputState* input, float dt) {
    // Finish the current step before acting, so you use what you arrive at.
    if (!player.moving && (input->interact || input->menu_confirm)) {
        interact_ahead();
        return;
    }

    int dx, dy;
    walk_direction(input, &dx, &dy);
    walker_update(&player, dx, dy, input->sprint, dt);
    if (!player.moving) remember_position();
}

void update_station_mode(const InputState* input) {
    Uint32 now = SDL_GetTicks();
    float dt = (now - last_tick) / 1000.0f;
    if (dt > 0.05f) dt = 0.05f;   // a long stall should not teleport anyone
    last_tick = now;

    switch (screen) {
        case SCREEN_NONE:
            update_walking(input, dt);
            return;

        case SCREEN_TALK:
            if (input->menu_cancel) { close_screens(); return; }
            update_talk(input);
            return;

        case SCREEN_TRAVEL:
            if (input->menu_cancel) { close_screens(); return; }
            update_travel(input);
            return;

        case SCREEN_SHOP:
            break;
    }

    refresh_panel();

    switch (open_dest) {
        case DEST_MISSIONS:  update_mission_panel(input);   break;
        case DEST_OUTFITTER: update_outfitter_panel(input); break;
        case DEST_SHIPYARD:  update_shipyard_panel(input);  break;
        case DEST_HANGAR:    update_hangar_panel(input);    break;
        case DEST_LOUNGE:    update_lounge_panel(input);    break;

        case DEST_TRADER:
            if (input->menu_confirm) cargo_sell_all();
            break;

        default: break;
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

    int person = people_at(station_map_current(), fx, fy);
    if (person >= 0) {
        const Person* p = people_get(person);
        if (station_map_kind(fx, fy) == TILE_BED)
            snprintf(out, size, "%s (asleep)", p->name);
        else
            snprintf(out, size, "E  Talk to %s, %s", p->name, p->title);
        return 1;
    }

    StationDest dest = station_map_dest(fx, fy);
    if (dest != DEST_NONE) {
        snprintf(out, size, "E  %s", station_dest_name(dest));
        return 1;
    }
    return 0;
}

// "Kestrel Port · The Hub · Ore Trader"
static void describe_location(char* out, size_t size) {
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
        case DEST_MISSIONS:
            draw_mission_board(r, font, board_tab, board_selected);
            break;
        case DEST_OUTFITTER:
            draw_hangar_screen(r, font, "SHIP OUTFITTER", outfitter_selected);
            if (install_prompt_item >= 0)
                draw_install_prompt(r, font, ship_store_get(install_prompt_item)->name,
                                    install_yes);
            break;
        case DEST_SHIPYARD:
            draw_hangar_screen(r, font, "SHIPYARD", shipyard_selected);
            break;
        case DEST_TRADER:
            draw_trader_screen(r, font);
            break;
        case DEST_HANGAR:
            draw_fleet_screen(r, font, hangar_selected);
            break;
        case DEST_LOUNGE:
            draw_lounge_screen(r, font, lounge_selected);
            break;
        default: break;
    }
}

void draw_station_mode(SDL_Renderer* renderer, TTF_Font* font) {
    SDL_SetRenderDrawColor(renderer, 8, 8, 12, 255);
    SDL_RenderClear(renderer);

    station_draw_world(renderer, font, &player);

    char location[160];
    describe_location(location, sizeof(location));

    if (screen == SCREEN_NONE) {
        station_draw_top_bar(renderer, font, location);
        char prompt[96];
        if (describe_ahead(prompt, sizeof(prompt)))
            station_draw_prompt(renderer, font, prompt, VIEW_HEIGHT - 140);
        station_draw_hint(renderer, font, "WASD move   SHIFT run   E use");
    } else {
        station_draw_dim(renderer);
        station_draw_top_bar(renderer, font, location);
        switch (screen) {
            case SCREEN_SHOP:   draw_shop(renderer, font);   break;
            case SCREEN_TALK:   draw_talk(renderer, font);   break;
            case SCREEN_TRAVEL: draw_travel(renderer, font); break;
            default: break;
        }
        station_draw_hint(renderer, font, "ESC  back");
    }

    if (notice[0] && !SDL_TICKS_PASSED(SDL_GetTicks(), notice_until))
        station_draw_prompt(renderer, font, notice, VIEW_HEIGHT - 220);
}
