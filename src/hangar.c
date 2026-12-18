#include "stock.h"
#include "hangar.h"
#include "world.h"
#include "station.h"
#include <math.h>
#include "ship.h"
#include "credits.h"
#include "cargo.h"
#include "input.h"

#include <stdio.h>
#include <string.h>

static HangarRow rows[HANGAR_MAX_ROWS];
static int row_count = 0;

// Maps a row back to what it acts on, parallel to `rows`.
static int row_slot_index[HANGAR_MAX_ROWS];   // hardpoint index, or -1
static int row_is_repair[HANGAR_MAX_ROWS];
static int row_is_launch[HANGAR_MAX_ROWS];
static int row_course[HANGAR_MAX_ROWS];       // destination station, or -1
static int last_course = -1;
static int row_hull_index[HANGAR_MAX_ROWS];
static int last_purchase = -1;
static int row_aux_index[HANGAR_MAX_ROWS];    // aux slot index, or -1
static int row_store_index[HANGAR_MAX_ROWS];  // store index, or -1

// Which control fires each hardpoint, named for whatever device is plugged in.
static const char* hardpoint_control_name(int index) {
    static const char* PAD[HARDPOINT_MAX]   = { "R2", "L2", "R1", "L1" };
    static const char* KEYS[HARDPOINT_MAX]  = { "LMB", "RMB", "Q", "R" };

    if (index < 0 || index >= HARDPOINT_MAX) return "?";
    return input_controller_connected() ? PAD[index] : KEYS[index];
}

static Icon module_icon(ModuleType m) {
    switch (m) {
        case MODULE_MINING_LASER: return ICON_PICKAXE;
        case MODULE_CANNON:       return ICON_AMMO;
        default:                  return ICON_NONE;
    }
}

static Icon aux_icon(AuxType a) {
    switch (a) {
        case AUX_AUTO_MINER:  return ICON_GEARS;
        case AUX_AUTO_LIMPET: return ICON_DISH;
        case AUX_AMMO_FAB:    return ICON_GEAR_BOX;
        case AUX_SHIELD:      return ICON_SHIELD;
        default:              return ICON_NONE;
    }
}

static Icon store_icon(const StoreItem* item) {
    switch (item->kind) {
        case STORE_MODULE: return module_icon(item->module);
        case STORE_AUX:    return aux_icon(item->aux);
        case STORE_AMMO:   return ICON_AMMO_BOX;
    }
    return ICON_NONE;
}

static HangarRow* push_row(HangarRowKind kind, int selectable) {
    if (row_count >= HANGAR_MAX_ROWS) return NULL;

    HangarRow* row = &rows[row_count];
    memset(row, 0, sizeof(*row));
    row->kind = kind;
    row->selectable = selectable;

    row_slot_index[row_count]  = -1;
    row_aux_index[row_count]   = -1;
    row_store_index[row_count] = -1;
    row_is_repair[row_count]   = 0;
    row_is_launch[row_count]   = 0;
    row_course[row_count]      = -1;
    row_hull_index[row_count]  = -1;
    row_count++;
    return row;
}

// Your own ship is quicker than the shuttle: an hour per 3000 units.
static int course_minutes(int to) {
    float dx = station_x(to) - station_x(world.player.station);
    float dy = station_y(to) - station_y(world.player.station);
    return (int)(sqrtf(dx * dx + dy * dy) / 50.0f);
}

void hangar_build_loadout(void) {
    row_count = 0;

    if (!ship_is_owned()) {
        HangarRow* header = push_row(HANGAR_ROW_HEADER, 0);
        snprintf(header->label, sizeof(header->label), "NO SHIP");

        HangarRow* claim = push_row(HANGAR_ROW_CLAIM, 1);
        if (!claim) return;
        snprintf(claim->label, sizeof(claim->label), "Claim starter ship");
        claim->icon = ICON_ROCKET;
        snprintf(claim->value, sizeof(claim->value), "FREE");
        return;
    }

    const Ship* ship = ship_get();

    // The tab strip above names the hull, so this only has to caption the slots.
    HangarRow* header = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(header->label, sizeof(header->label), "%s", ship_class_name());

    int cost = ship_repair_cost();
    HangarRow* hull = push_row(HANGAR_ROW_REPAIR, cost > 0);
    if (!hull) return;
    snprintf(hull->label, sizeof(hull->label), "Hull");
    hull->icon = ICON_REPAIR;
    snprintf(hull->value, sizeof(hull->value), "%d/%d", ship_hull(), ship_max_hull());
    if (cost > 0) {
        snprintf(hull->status, sizeof(hull->status), "REPAIR %d cr", cost);
        hull->affordable = credits_get() >= cost;
        hull->selectable = hull->affordable;
    } else {
        snprintf(hull->status, sizeof(hull->status), "intact");
    }
    row_is_repair[row_count - 1] = 1;

    HangarRow* ammo = push_row(HANGAR_ROW_INFO, 0);
    if (!ammo) return;
    snprintf(ammo->label, sizeof(ammo->label), "Ammo");
    ammo->icon = ICON_AMMO;
    snprintf(ammo->value, sizeof(ammo->value), "%d", ship_ammo());

    HangarRow* hold = push_row(HANGAR_ROW_INFO, 0);
    if (!hold) return;
    snprintf(hold->label, sizeof(hold->label), "Hold");
    hold->icon = ICON_BAG;
    snprintf(hold->value, sizeof(hold->value), "%du (%d cr)", cargo_units(), cargo_value());

    HangarRow* fitted = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(fitted->label, sizeof(fitted->label), "FITTED");

    for (int i = 0; i < ship_hardpoint_count(); i++) {
        HangarRow* row = push_row(HANGAR_ROW_SLOT, 1);
        if (!row) return;
        snprintf(row->label, sizeof(row->label), "Hardpoint %d (%s)",
                 i + 1, hardpoint_control_name(i));
        snprintf(row->value, sizeof(row->value), "%s", module_name(ship->hardpoint[i]));
        row->icon = module_icon(ship->hardpoint[i]);
        row_slot_index[row_count - 1] = i;
    }

    for (int i = 0; i < ship_aux_slot_count(); i++) {
        HangarRow* row = push_row(HANGAR_ROW_SLOT, 1);
        if (!row) return;
        snprintf(row->label, sizeof(row->label), "Auxiliary %d", i + 1);
        snprintf(row->value, sizeof(row->value), "%s",
                 aux_name(ship->aux[i], ship->aux_level[i]));
        row->icon = aux_icon(ship->aux[i]);
        row_aux_index[row_count - 1] = i;
    }

    HangarRow* gap = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(gap->label, sizeof(gap->label), " ");

    HangarRow* launch = push_row(HANGAR_ROW_LAUNCH, 1);
    if (!launch) return;
    snprintf(launch->label, sizeof(launch->label), "LAUNCH");
    launch->icon = ICON_ROCKET;
    row_is_launch[row_count - 1] = 1;

    // Skipping the trip: any other port you have docked at before, as long as
    // it is still there. Time passes as if you had flown it.
    if (!ship_is_owned()) return;
    for (int s = 0; s < station_count(); s++) {
        if (s == world.player.station || !station_is_alive(s)) continue;
        if (!(world.player.visited & (1u << s))) continue;

        HangarRow* course = push_row(HANGAR_ROW_LAUNCH, 1);
        if (!course) return;
        snprintf(course->label, sizeof(course->label), "SET COURSE: %s", station_name(s));
        course->icon = ICON_DISH;
        snprintf(course->value, sizeof(course->value), "%d h", course_minutes(s) / 60);
        row_course[row_count - 1] = s;
    }
}

void hangar_last_course(int* station, int* minutes) {
    *station = last_course;
    *minutes = (last_course >= 0) ? course_minutes(last_course) : 0;
}

void hangar_build_store(void) {
    row_count = 0;

    HangarRow* header = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(header->label, sizeof(header->label), "FOR SALE");

    for (int i = 0; i < ship_store_count(); i++) {
        const StoreItem* item = ship_store_get(i);
        if (!stock_part(stock_district(), item->name)) continue;   // not carried here
        int owned = ship_store_is_owned(i);

        HangarRow* row = push_row(HANGAR_ROW_STORE, !owned);
        if (!row) return;
        snprintf(row->label, sizeof(row->label), "%s", item->name);
        row->icon = store_icon(item);
        snprintf(row->value, sizeof(row->value), "%d cr", item->price);
        snprintf(row->status, sizeof(row->status), "%s", owned ? "OWNED" : "");
        row->owned = owned;
        row->affordable = credits_get() >= item->price;
        row_store_index[row_count - 1] = i;
    }
}

void hangar_build_shipyard(void) {
    row_count = 0;

    HangarRow* header = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(header->label, sizeof(header->label), "SHIPS FOR SALE");

    int room = ship_fleet_count() < FLEET_MAX;

    for (int i = 0; i < shipyard_count(); i++) {
        const ShipClassDef* def = shipyard_get(i);
        if (!stock_ship(stock_district(), def->name)) continue;   // built elsewhere
        int price = shipyard_price(i);

        HangarRow* row = push_row(HANGAR_ROW_HULL, room && credits_get() >= price);
        if (!row) return;

        snprintf(row->label, sizeof(row->label), "%s", def->name);
        row->icon = ICON_ROCKET;
        snprintf(row->value, sizeof(row->value), "%d cr", price);
        // Hulls are not one-per-customer: the numbers are what you compare.
        snprintf(row->status, sizeof(row->status), "%dhp %da  %d hull",
                 def->hardpoints, def->aux_slots, def->max_hull);
        row->affordable = credits_get() >= price;
        row_hull_index[row_count - 1] = i;
    }

    HangarRow* owned = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(owned->label, sizeof(owned->label), "FLEET  %d/%d",
             ship_fleet_count(), FLEET_MAX);

    for (int i = 0; i < ship_fleet_count(); i++) {
        HangarRow* row = push_row(HANGAR_ROW_INFO, 0);
        if (!row) return;
        const Ship* s = ship_fleet_get(i);
        snprintf(row->label, sizeof(row->label), "%s", ship_fleet_name(i));
        row->icon = ICON_ROCKET;
        snprintf(row->value, sizeof(row->value), "%d/%d hull", s->hull, s->max_hull);
        if (i == ship_fleet_active())
            snprintf(row->status, sizeof(row->status), "ACTIVE");
    }
}

int hangar_last_purchase(void) {
    return last_purchase;
}

int hangar_row_count(void) {
    return row_count;
}

const HangarRow* hangar_get_row(int index) {
    if (index < 0 || index >= row_count) return NULL;
    return &rows[index];
}

HangarAction hangar_activate(int index) {
    if (index < 0 || index >= row_count) return HANGAR_ACTION_NONE;

    HangarAction action = HANGAR_ACTION_NONE;
    int store_view = 0;

    if (row_course[index] >= 0) {
        last_course = row_course[index];
        return HANGAR_ACTION_COURSE;
    }
    if (row_is_launch[index]) {
        return ship_is_owned() ? HANGAR_ACTION_LAUNCH : HANGAR_ACTION_NONE;
    }
    else if (row_slot_index[index] >= 0) {
        if (ship_cycle_hardpoint(row_slot_index[index])) action = HANGAR_ACTION_CHANGED;
    }
    else if (row_aux_index[index] >= 0) {
        if (ship_cycle_aux(row_aux_index[index])) action = HANGAR_ACTION_CHANGED;
    }
    else if (row_store_index[index] >= 0) {
        store_view = 1;
        int slot = row_store_index[index];
        if (ship_store_buy(slot)) {
            last_purchase = slot;
            // Only worth asking if the part could actually go on right now.
            action = ship_can_install(ship_store_get(slot))
                   ? HANGAR_ACTION_BOUGHT : HANGAR_ACTION_CHANGED;
        }
    }
    else if (row_is_repair[index]) {
        if (ship_repair() > 0) action = HANGAR_ACTION_CHANGED;
    }
    else if (row_hull_index[index] >= 0) {
        if (shipyard_buy(row_hull_index[index])) action = HANGAR_ACTION_HULL;
        hangar_build_shipyard();
        return action;
    }
    else if (rows[index].kind == HANGAR_ROW_CLAIM) {
        ship_claim_base();
        action = HANGAR_ACTION_CHANGED;
    }

    // Labels and affordability shift the moment anything changes.
    if (store_view) hangar_build_store();
    else            hangar_build_loadout();
    return action;
}

int hangar_next_selectable(int index, int dir) {
    if (row_count == 0) return 0;

    for (int step = 1; step <= row_count; step++) {
        int candidate = (index + dir * step) % row_count;
        if (candidate < 0) candidate += row_count;
        if (rows[candidate].selectable) return candidate;
    }
    return index;
}

int hangar_first_selectable(void) {
    for (int i = 0; i < row_count; i++)
        if (rows[i].selectable) return i;
    return 0;
}

int hangar_default_row(void) {
    // Most visits to the hangar end in flying out again, so start on LAUNCH.
    for (int i = 0; i < row_count; i++)
        if (row_is_launch[i] && rows[i].selectable) return i;
    return hangar_first_selectable();
}
