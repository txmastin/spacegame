#include "session.h"
#include "stock.h"
#include "contracts.h"
#include "cargo.h"
#include "reputation.h"
#include "bounty.h"
#include "credits.h"
#include "daily.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

static ContractRow rows[CONTRACT_MAX_ROWS];
static int row_count = 0;

// Maps a row back to what it acts on, parallel to `rows`.
static int row_active_index[CONTRACT_MAX_ROWS];   // index into the active list
static int row_offer_index[CONTRACT_MAX_ROWS];    // index into the board
static int row_is_bounty[CONTRACT_MAX_ROWS];
static int row_is_sale[CONTRACT_MAX_ROWS];
static int row_is_turn_in[CONTRACT_MAX_ROWS];
static int built_sells_ore = 0;   // what the last build was for, to rebuild alike
static int built_exchange = 0;

static ContractRow* push_row(ContractRowKind kind, int selectable) {
    if (row_count >= CONTRACT_MAX_ROWS) return NULL;

    ContractRow* row = &rows[row_count];
    memset(row, 0, sizeof(*row));
    row->kind = kind;
    row->selectable = selectable;

    row_active_index[row_count] = -1;
    row_offer_index[row_count]  = -1;
    row_is_bounty[row_count]    = 0;
    row_is_sale[row_count]      = 0;
    row_is_turn_in[row_count]   = 0;
    row_count++;
    return row;
}

// The exchange's selling row: the whole hold's refined ore, at its price.
static void push_sale(void) {
    int value = cargo_value();
    // Refined ore only: raw has to go through a refiner first.
    int refined = cargo_refined_units(), raw = cargo_raw_units();
    ContractRow* sale = push_row(CONTRACT_ROW_SELL, refined > 0);
    if (!sale) return;
    snprintf(sale->label, sizeof(sale->label), "Sell refined ore (%d units)", refined);
    snprintf(sale->value, sizeof(sale->value), "%d cr", value);
    snprintf(sale->status, sizeof(sale->status), "%s",
             refined > 0 ? "SELL" : raw > 0 ? "refine it first" : "hold empty");
    sale->affordable = 1;
    sale->icon = ICON_CREDITS;
    row_is_sale[row_count - 1] = 1;
}

void contracts_build_exchange(void) {
    row_count = 0;
    built_exchange = 1;
    built_sells_ore = 1;
    ContractRow* head = push_row(CONTRACT_ROW_HEADER, 0);
    if (head) snprintf(head->label, sizeof(head->label), "Refined ore bought here, by the unit.");
    push_sale();
}

void contracts_build(MissionFaction faction, int sells_ore) {
    row_count = 0;
    built_sells_ore = sells_ore;
    built_exchange = 0;

    ContractRow* offers = push_row(CONTRACT_ROW_HEADER, 0);
    if (mission_faction_is_open(faction))
        snprintf(offers->label, sizeof(offers->label), "Reputation: %d (%s)",
                 reputation_get(faction), reputation_rank_name(faction));
    else
        // The only desk with nothing to list.
        snprintf(offers->label, sizeof(offers->label), "Nothing posted. Nobody meets your eye.");

    // Contracts you hold are listed in the station's own panel, so the board
    // only shows what you can act on here: anything ready to hand over to this
    // desk right now.
    for (int i = 0; i < mission_active_count(); i++) {
        const Mission* m = mission_active_get(i);
        if (m->faction != faction) continue;

        int ready = mission_deliverable(i);
        // Raw ore of the kind they want counts for nothing yet: say so.
        int raw = (m->type == MISSION_MINE && !m->complete) ? cargo_raw(m->ore) : 0;
        if (ready <= 0 && raw <= 0) continue;

        ContractRow* row = push_row(CONTRACT_ROW_ACTIVE, ready > 0);
        if (!row) return;

        char desc[64];
        mission_describe(m, desc, sizeof(desc));
        snprintf(row->label, sizeof(row->label), "%s", desc);
        snprintf(row->value, sizeof(row->value), "%d/%d", m->progress, m->target);
        if (ready > 0) snprintf(row->status, sizeof(row->status), "DELIVER %d", ready);
        else           snprintf(row->status, sizeof(row->status), "%d raw: refine", raw);
        row->tinted = 1;
        row->ore = m->ore;
        row->icon = icon_for_mission(m->type);
        row_active_index[row_count - 1] = i;
    }

    // The exchange buys whatever is left in the hold.
    if (sells_ore) push_sale();

    // Finished pirate work is paid at the Port Authority, any port's desk.
    int bounty_pay_due = 0;
    int bounties = faction == MFACTION_PORT_AUTHORITY ? mission_bounties_ready(&bounty_pay_due) : 0;
    if (bounties > 0) {
        ContractRow* turn = push_row(CONTRACT_ROW_TURN_IN, 1);
        if (!turn) return;
        snprintf(turn->label, sizeof(turn->label), "Turn in bounties (%d)", bounties);
        snprintf(turn->value, sizeof(turn->value), "%d cr", bounty_pay_due);
        snprintf(turn->status, sizeof(turn->status), "COLLECT");
        turn->affordable = 1;
        turn->icon = ICON_CREDITS;
        row_is_turn_in[row_count - 1] = 1;
    }

    // The Port Authority holds the warrant, so this is where it is settled.
    if (faction == MFACTION_PORT_AUTHORITY && bounty_pay_cost() > 0) {
        int owed = bounty_pay_cost();
        ContractRow* fine = push_row(CONTRACT_ROW_BOUNTY, 0);
        if (!fine) return;

        snprintf(fine->label, sizeof(fine->label), "Outstanding bounty");
        snprintf(fine->value, sizeof(fine->value), "%d cr", owed);
        snprintf(fine->status, sizeof(fine->status), "SETTLE");
        fine->icon = ICON_POLICE;
        fine->affordable = credits_get() >= owed;
        fine->selectable = fine->affordable;
        row_is_bounty[row_count - 1] = 1;
    }

    int district = stock_district();   // this office's own board
    for (int i = 0; i < mission_board_count(district, faction); i++) {
        const Mission* m = mission_board_get(district, faction, i);
        int room = mission_active_count() < MAX_ACTIVE_MISSIONS;

        ContractRow* row = push_row(CONTRACT_ROW_OFFER, !m->taken && room);
        if (!row) return;

        char desc[64];
        mission_describe(m, desc, sizeof(desc));
        row->icon = icon_for_mission(m->type);
        snprintf(row->label, sizeof(row->label), "%s", desc);
        if (m->faction != MFACTION_DEVELOPMENT) snprintf(row->value, sizeof(row->value), "D%d  %6d cr", m->difficulty, m->reward);
        else               snprintf(row->value, sizeof(row->value), "D%d  +%d standing", m->difficulty,
                                    reputation_award_for(m->difficulty));
        if (m->taken) snprintf(row->status, sizeof(row->status), "ACCEPTED");
        else if (!room) snprintf(row->status, sizeof(row->status), "no room");

        if (m->type == MISSION_MINE) {
            row->tinted = 1;
            row->ore = m->ore;
        }
        row_offer_index[row_count - 1] = i;
    }
}

int contracts_row_count(void) {
    return row_count;
}

const ContractRow* contracts_get_row(int index) {
    if (index < 0 || index >= row_count) return NULL;
    return &rows[index];
}

int contracts_activate(MissionFaction faction, int index) {
    if (index < 0 || index >= row_count) return 0;

    int changed = 0;
    if (row_is_turn_in[index]) {
        int count = mission_bounties_ready(NULL);
        changed = mission_turn_in_completed() > 0;
        daily_report_contracts(world.player.station, MFACTION_PORT_AUTHORITY, count);
    } else if (row_is_bounty[index])
        changed = bounty_pay() > 0;
    else if (row_is_sale[index])
        changed = cargo_sell_all() > 0;
    else if (row_active_index[index] >= 0)
        changed = mission_deliver(row_active_index[index]) > 0;
    else if (row_offer_index[index] >= 0)
        changed = mission_accept(stock_district(), faction, row_offer_index[index]);

    // Accepting or delivering reflows the list.
    if (built_exchange) contracts_build_exchange();
    else                contracts_build(faction, built_sells_ore);
    return changed;
}

int contracts_next_selectable(int index, int dir) {
    if (row_count == 0) return 0;

    for (int step = 1; step <= row_count; step++) {
        int candidate = (index + dir * step) % row_count;
        if (candidate < 0) candidate += row_count;
        if (rows[candidate].selectable) return candidate;
    }
    return index;
}

int contracts_first_selectable(void) {
    for (int i = 0; i < row_count; i++)
        if (rows[i].selectable) return i;
    return 0;
}

/* Split screen: one player's contract rows, as last built for the board they have open (session.h). */
SESSION_STATE(contracts,
    SESSION_VAR(rows) SESSION_VAR(row_count) SESSION_VAR(row_active_index)
    SESSION_VAR(row_offer_index) SESSION_VAR(row_is_bounty) SESSION_VAR(row_is_sale)
    SESSION_VAR(row_is_turn_in) SESSION_VAR(built_sells_ore) SESSION_VAR(built_exchange))
