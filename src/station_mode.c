#include "station_mode.h"
#include "ui.h"
#include "mission.h"
#include "hangar.h"
#include "lounge.h"
#include "contracts.h"
#include "ship.h"
#include "input.h"
#include "credits.h"
#include "cargo.h"
#include "bounty.h"

#include <SDL.h>
#include <stdio.h>

/* The station is a menu, not a place. Destinations run down the left as tabs;
   the selected one fills the panel to their right. */
typedef enum {
    TAB_MISSIONS,
    TAB_SHIPYARD,
    TAB_OUTFITTER,
    TAB_TRADER,
    TAB_LOUNGE,
    TAB_HANGAR,
    TAB_COUNT
} StationTab;

static const char* const TAB_NAMES[TAB_COUNT] = {
    "Mission Board",
    "Shipyard",
    "Ship Outfitter",
    "Ore Trader",
    "Lounge",
    "Hangar"
};

static StationTab tab = TAB_MISSIONS;

/* Focus is either on the tab column or inside the open panel. Keeping them
   separate means a panel can use left/right for its own purposes. */
static int focus_on_tabs = 1;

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

int station_take_launch_request(void) {
    int requested = launch_requested;
    launch_requested = 0;
    return requested;
}

int station_board_is_open(void) {
    return !focus_on_tabs;
}

void station_mode_reset(void) {
    tab = TAB_MISSIONS;
    focus_on_tabs = 1;
    launch_requested = 0;

    install_prompt_item = -1;

    contracts_build(board_tab);
    board_selected = contracts_first_selectable();

    hangar_build_loadout();
    hangar_selected = hangar_default_row();
    hangar_build_store();
    outfitter_selected = hangar_first_selectable();
    hangar_build_shipyard();
    shipyard_selected = hangar_first_selectable();

    lounge_build();
    lounge_selected = lounge_first_selectable();
}

int station_current_tab(void) { return (int)tab; }
int station_tab_count(void)   { return TAB_COUNT; }

const char* station_tab_name(int index) {
    if (index < 0 || index >= TAB_COUNT) return "";
    return TAB_NAMES[index];
}

// Rebuilds the highlighted destination's contents. Run every frame, whether or
// not the focus is inside it, so simply moving down the list previews each
// panel rather than showing an empty or stale one.
static void refresh_panel(void) {
    switch (tab) {
        case TAB_MISSIONS:  contracts_build(board_tab); break;
        case TAB_OUTFITTER: hangar_build_store();       break;
        case TAB_SHIPYARD:  hangar_build_shipyard();    break;
        case TAB_HANGAR:    hangar_build_loadout();     break;
        case TAB_LOUNGE:    lounge_build();             break;
        default: break;
    }
}

// Puts the cursor somewhere sensible for the destination now highlighted.
static void reset_panel_cursor(void) {
    refresh_panel();
    board_selected = contracts_first_selectable();
    lounge_selected = lounge_first_selectable();
    if (tab == TAB_OUTFITTER)     outfitter_selected = hangar_first_selectable();
    else if (tab == TAB_SHIPYARD) shipyard_selected = hangar_first_selectable();
    else                          hangar_selected = hangar_default_row();
}

static void update_tab_column(const InputState* input) {
    if (input->menu_up) {
        tab = (StationTab)((tab - 1 + TAB_COUNT) % TAB_COUNT);
        reset_panel_cursor();
    }
    if (input->menu_down) {
        tab = (StationTab)((tab + 1) % TAB_COUNT);
        reset_panel_cursor();
    }

    // Right works as well as confirm, so the column reads as a drill-down.
    // Re-anchor on the way in: the panel may have fewer rows than it did last
    // time, leaving the old cursor pointing past the end.
    if (input->menu_confirm || input->menu_right) {
        reset_panel_cursor();
        focus_on_tabs = 0;
    }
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
        if (hangar_activate(hangar_selected) == HANGAR_ACTION_LAUNCH)
            launch_requested = 1;

        const HangarRow* row = hangar_get_row(hangar_selected);
        if (!row || !row->selectable)
            hangar_selected = hangar_next_selectable(hangar_selected, +1);
    }
}

// The lounge: the people aboard. Clicking through them is all it does so far.
static void update_lounge_panel(const InputState* input) {
    lounge_build();

    if (input->menu_up)   lounge_selected = lounge_next_selectable(lounge_selected, -1);
    if (input->menu_down) lounge_selected = lounge_next_selectable(lounge_selected, +1);

    if (input->menu_confirm) lounge_activate(lounge_selected);
}

void update_station_mode(const InputState* input) {
    refresh_panel();   // the preview must be live even while browsing the list

    if (focus_on_tabs) {
        update_tab_column(input);
        return;
    }

    switch (tab) {
        case TAB_MISSIONS:  update_mission_panel(input);   break;
        case TAB_OUTFITTER: update_outfitter_panel(input); break;
        case TAB_SHIPYARD:  update_shipyard_panel(input);  break;
        case TAB_HANGAR:    update_hangar_panel(input);    break;
        case TAB_LOUNGE:    update_lounge_panel(input);    break;

        case TAB_TRADER:
            if (input->menu_confirm) cargo_sell_all();
            break;

        default: break;
    }

    // Back out to the destination list. Checked last so a panel gets first
    // refusal on the press -- and never while a prompt is waiting on an answer.
    if (input->menu_cancel && install_prompt_item < 0) focus_on_tabs = 1;
}

void draw_station_mode(SDL_Renderer* renderer, TTF_Font* font) {
    SDL_SetRenderDrawColor(renderer, 18, 18, 24, 255);
    SDL_RenderClear(renderer);

    SDL_Color white = { 255, 255, 255, 255 };

    char status[96];
    snprintf(status, sizeof(status), "%d cr    HOLD %du (%d cr)",
             credits_get(), cargo_units(), cargo_value());
    draw_text(renderer, font, status, STATION_COLUMN_X, 40, white, 0);

    if (bounty_get() > 0) {
        char warrant[48];
        SDL_Color red = { 220, 90, 90, 255 };
        snprintf(warrant, sizeof(warrant), "WANTED  %d cr", bounty_get());
        draw_text(renderer, font, warrant, STATION_COLUMN_X + 420, 40, red, 0);
    }

    draw_station_tabs(renderer, font, TAB_NAMES, TAB_COUNT, tab, focus_on_tabs);

    // Standing reference under the destination list: what you owe and what you
    // are carrying, visible from every tab.
    int row_height = TTF_FontHeight(font) + STATION_PAD * 2;
    int below_tabs = STATION_PANEL_Y +
                     row_height * TAB_COUNT + STATION_ROW_GAP * (TAB_COUNT - 1) + 34;

    int after_contracts = draw_station_contracts(renderer, font, STATION_COLUMN_X,
                                                 below_tabs, STATION_COLUMN_W);
    draw_station_hold(renderer, font, STATION_COLUMN_X,
                      after_contracts + 24, STATION_COLUMN_W);

    // While browsing the list a panel is a preview, so it shows its contents
    // without a row cursor; -1 simply matches no row.
    int board_cursor  = focus_on_tabs ? -1 : board_selected;
    int hangar_cursor = focus_on_tabs ? -1 : hangar_selected;

    switch (tab) {
        case TAB_MISSIONS:
            draw_mission_board(renderer, font, board_tab, board_cursor);
            break;
        case TAB_OUTFITTER:
            draw_hangar_screen(renderer, font, "SHIP OUTFITTER",
                               focus_on_tabs ? -1 : outfitter_selected);
            if (install_prompt_item >= 0)
                draw_install_prompt(renderer, font,
                                    ship_store_get(install_prompt_item)->name,
                                    install_yes);
            break;
        case TAB_SHIPYARD:
            draw_hangar_screen(renderer, font, "SHIPYARD",
                               focus_on_tabs ? -1 : shipyard_selected);
            break;
        case TAB_TRADER:
            draw_trader_screen(renderer, font);
            break;
        case TAB_HANGAR:
            draw_fleet_screen(renderer, font, hangar_cursor);
            break;
        case TAB_LOUNGE:
            draw_lounge_screen(renderer, font, focus_on_tabs ? -1 : lounge_selected);
            break;
        default: break;
    }
}
