#include "session.h"
#include "stock.h"
#include "hangar.h"
#include "world.h"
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
static int row_is_board[HANGAR_MAX_ROWS];
static int row_is_custom[HANGAR_MAX_ROWS];
static int row_hull_index[HANGAR_MAX_ROWS];
static int row_wreck_slot[HANGAR_MAX_ROWS];   // an insurance claim's fleet slot, or -1
static int last_purchase = -1;
static int row_aux_index[HANGAR_MAX_ROWS];    // aux slot index, or -1
static int row_store_index[HANGAR_MAX_ROWS];  // store index, or -1
static int row_is_fit[HANGAR_MAX_ROWS];

// Which control fires each hardpoint, named for whatever device is plugged in.
const char* hangar_hardpoint_control(int index) {
    static const char* PAD[HARDPOINT_MAX]   = { "R2", "L2", "R1", "L1" };
    static const char* KEYS[HARDPOINT_MAX]  = { "LMB", "RMB", "Q", "R" };

    if (index < 0 || index >= HARDPOINT_MAX) return "?";
    return input_controller_connected() ? PAD[index] : KEYS[index];
}

static Icon module_icon(ModuleType m) {
    switch (m) {
        case MODULE_MINING_LASER: return ICON_PICKAXE;
        case MODULE_CANNON:       return ICON_AMMO;
        case MODULE_BEAM_LASER:   return ICON_SPELL_SPARK;
        case MODULE_AUTOCANNON:   return ICON_SMG;
        case MODULE_FLAK:         return ICON_PISTOL;
        case MODULE_RAILGUN:      return ICON_RIFLE;
        case MODULE_PLASMA:       return ICON_SPELL_FIREBOLT;
        case MODULE_SPINNER:      return ICON_RELOAD;
        case MODULE_WAVE:         return ICON_MAGIC;
        case MODULE_ION:          return ICON_STAR;
        case MODULE_ARC:          return ICON_LIGHTNING;
        case MODULE_ROCKET_POD:   return ICON_ROCKET;
        case MODULE_SEEKER:       return ICON_CROSSHAIR;
        case MODULE_TORPEDO:      return ICON_MEDAL;
        case MODULE_BOMB_RACK:    return ICON_SKULL;
        default:                  return ICON_NONE;
    }
}

static Icon aux_icon(AuxType a) {
    switch (a) {
        case AUX_AUTO_MINER:  return ICON_GEARS;
        case AUX_ROVER: return ICON_DISH;
        case AUX_AMMO_FAB:    return ICON_GEAR_BOX;
        case AUX_SHIELD:      return ICON_SHIELD;
        case AUX_REFINER:     return ICON_RESOURCES;
        case AUX_POINT_DEFENSE: return ICON_CROSSHAIR;
        case AUX_EMP:         return ICON_LIGHTNING;
        case AUX_CLOAK:       return ICON_SPELL_FEAR;
        case AUX_BLINK:       return ICON_MOVE;
        case AUX_SCANNER:     return ICON_INFO;
        case AUX_DECOY:       return ICON_HELMET;
        case AUX_CHAFF:       return ICON_FEATHER;
        case AUX_OVERDRIVE:   return ICON_SPELL_FIREBOLT;
        case AUX_BARRIER:     return ICON_ARMOR_HEAVY;
        case AUX_TURRET:      return ICON_CROSSHAIR;
        default:              return ICON_NONE;
    }
}

Icon hangar_part_icon(PartSpec part) {
    if (part.type == 0) return ICON_NONE;
    switch (part.cls) {
        case SLOT_HARDPOINT: return module_icon((ModuleType)part.type);
        case SLOT_AUX:       return aux_icon((AuxType)part.type);
        case SLOT_POWER:     return ICON_LIGHTNING;
        case SLOT_THRUSTER:  return ICON_ROCKET;
        case SLOT_COMPUTER:  return ICON_SETTINGS;
    }
    return ICON_NONE;
}

static Icon store_icon(const StoreItem* item) {
    return item->kind == STORE_AMMO ? ICON_AMMO_BOX : hangar_part_icon(item->part);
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
    row_is_board[row_count]    = 0;
    row_is_custom[row_count]   = 0;
    row_is_fit[row_count]      = 0;
    row_hull_index[row_count]  = -1;
    row_wreck_slot[row_count]  = -1;
    row_count++;
    return row;
}

void hangar_build_loadout(void) {
    row_count = 0;

    if (!ship_is_owned()) {
        HangarRow* header = push_row(HANGAR_ROW_HEADER, 0);
        snprintf(header->label, sizeof(header->label), "NO SHIP");

        if (ship_wreck_count() > 0) {   // insured: the claim is the shipyard's
            HangarRow* info = push_row(HANGAR_ROW_INFO, 0);
            if (!info) return;
            snprintf(info->label, sizeof(info->label), "Claim the insurance at a shipyard");
            info->icon = ICON_ROCKET;
            return;
        }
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
    for (int k = 0; k < ORDNANCE_COUNT; k++) {
        if (ship_ordnance(k) <= 0) continue;
        HangarRow* ord = push_row(HANGAR_ROW_INFO, 0);
        if (!ord) return;
        snprintf(ord->label, sizeof(ord->label), "%s", ordnance_name(k));
        ord->icon = ICON_AMMO_BOX;
        snprintf(ord->value, sizeof(ord->value), "%d/%d", ship_ordnance(k), ship_ordnance_capacity(k));
    }

    HangarRow* hold = push_row(HANGAR_ROW_INFO, 0);
    if (!hold) return;
    snprintf(hold->label, sizeof(hold->label), "Hold");
    hold->icon = ICON_BAG;
    snprintf(hold->value, sizeof(hold->value), "%d/%du (%d cr)", cargo_units(), ship_hold_capacity(), cargo_value());

    // The parts go on in the fitting view, where the hull is laid out.
    HangarRow* fit = push_row(HANGAR_ROW_FIT, 1);
    if (!fit) return;
    snprintf(fit->label, sizeof(fit->label), "Fit modules");
    fit->icon = ICON_TOOLS;
    snprintf(fit->value, sizeof(fit->value), "%d/%d kW",
             ship_power_draw_of(ship), ship_power_supply_of(ship));
    if (ship_storage_count() > 0)
        snprintf(fit->status, sizeof(fit->status), "%d spare", ship_storage_count());
    row_is_fit[row_count - 1] = 1;

    HangarRow* gap = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(gap->label, sizeof(gap->label), " ");

    HangarRow* board = push_row(HANGAR_ROW_LAUNCH, 1);
    if (!board) return;
    snprintf(board->label, sizeof(board->label), "Go aboard");
    board->icon = ICON_BOOT;
    row_is_board[row_count - 1] = 1;

    HangarRow* custom = push_row(HANGAR_ROW_LAUNCH, 1);
    if (!custom) return;
    snprintf(custom->label, sizeof(custom->label), "Customize ship");
    custom->icon = ICON_TOOLS;
    row_is_custom[row_count - 1] = 1;

    HangarRow* launch = push_row(HANGAR_ROW_LAUNCH, 1);
    if (!launch) return;
    snprintf(launch->label, sizeof(launch->label), "LAUNCH");
    launch->icon = ICON_ROCKET;
    row_is_launch[row_count - 1] = 1;
}

void hangar_build_store(void) {
    row_count = 0;

    // Straight to the fitting view, for rearranging round what you just bought.
    if (ship_is_owned()) {
        HangarRow* fit = push_row(HANGAR_ROW_FIT, 1);
        snprintf(fit->label, sizeof(fit->label), "Fit modules");
        fit->icon = ICON_TOOLS;
        snprintf(fit->value, sizeof(fit->value), "%d/%d kW",
                 ship_power_draw_of(ship_get()), ship_power_supply_of(ship_get()));
        row_is_fit[row_count - 1] = 1;
    }

    HangarRow* header = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(header->label, sizeof(header->label), "FOR SALE");

    for (int i = 0; i < ship_store_count(); i++) {
        const StoreItem* item = ship_store_get(i);
        if (!stock_part(stock_district(), item->name)) continue;   // not carried here
        int spare = ship_store_is_owned(i);

        // Parts are not one-per-customer: buy as many as you have hulls for.
        HangarRow* row = push_row(HANGAR_ROW_STORE, 1);
        if (!row) return;
        snprintf(row->label, sizeof(row->label), "%s", item->name);
        row->icon = store_icon(item);
        snprintf(row->value, sizeof(row->value), "%d cr", item->price);
        if (item->kind == STORE_PART)
            snprintf(row->status, sizeof(row->status), "%2d kW%s", item->part.cls == SLOT_POWER
                     ? part_power_supply(item->part) : part_power_draw(item->part),
                     item->part.cls == SLOT_POWER ? " out" : "");
        if (spare > 0) {
            size_t n = strlen(row->status);
            snprintf(row->status + n, sizeof(row->status) - n, "  %d spare", spare);
        }
        row->affordable = credits_get() >= item->price;
        row_store_index[row_count - 1] = i;
    }
}

void hangar_build_shipyard(void) {
    row_count = 0;

    HangarRow* header = push_row(HANGAR_ROW_HEADER, 0);
    snprintf(header->label, sizeof(header->label), "SHIPS FOR SALE");

    for (int i = 0; i < shipyard_count(); i++) {
        const ShipClassDef* def = shipyard_get(i);
        if (!stock_ship(stock_district(), def->name)) continue;   // built elsewhere
        int price = shipyard_price(i);

        // Always selectable, so you can look it over before you can pay for it.
        HangarRow* row = push_row(HANGAR_ROW_HULL, 1);
        if (!row) return;

        snprintf(row->label, sizeof(row->label), "%s", shipyard_name(i));
        row->icon = ICON_ROCKET;
        snprintf(row->value, sizeof(row->value), "%d cr", price);
        // Hulls are not one-per-customer: the numbers are what you compare.
        snprintf(row->status, sizeof(row->status), "%dhp %da %c  %d hull",
                 def->hardpoints, def->aux_slots, size_letter(def->core_size), def->max_hull);
        row->affordable = credits_get() >= price;
        row_hull_index[row_count - 1] = i;
    }

    // Wrecks: yours again for a tenth of what the hull and its parts cost.
    if (ship_wreck_count() > 0) {
        HangarRow* ins = push_row(HANGAR_ROW_HEADER, 0);
        snprintf(ins->label, sizeof(ins->label), "INSURANCE CLAIMS");
        for (int k = 0; k < ship_wreck_count(); k++) {
            int slot = ship_wreck_slot(k);
            int cost = ship_insurance_cost(slot);
            HangarRow* row = push_row(HANGAR_ROW_CLAIM, 1);
            if (!row) return;
            snprintf(row->label, sizeof(row->label), "%s", ship_class_def(world.ships.fleet[slot].ship_class)->name);
            row->icon = ICON_ROCKET;
            snprintf(row->value, sizeof(row->value), "%d cr", cost);
            snprintf(row->status, sizeof(row->status), "wrecked");
            row->affordable = credits_get() >= cost || ship_fleet_count() == 0;
            row_wreck_slot[row_count - 1] = slot;
        }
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

HangarPreview hangar_row_preview(int index) {
    HangarPreview p = { 0, SHIP_CLASS_SCOUT, MODULE_NONE, AUX_NONE, SIZE_S };
    if (index < 0 || index >= row_count) return p;
    if (ship_is_owned()) p.ship_class = ship_look_of(ship_get());

    if (rows[index].kind == HANGAR_ROW_HULL && row_hull_index[index] >= 0) {
        p.kind = 1;
        p.ship_class = shipyard_look(row_hull_index[index]);   // its class, in its style
    } else if (row_store_index[index] >= 0) {
        const StoreItem* item = ship_store_get(row_store_index[index]);
        if (item->kind == STORE_AMMO && item->ordnance >= 0) {
            // A box of ordnance: shown going out of its launcher.
            static const int LAUNCHER[ORDNANCE_COUNT] = { MODULE_ROCKET_POD, MODULE_TORPEDO, MODULE_BOMB_RACK };
            p.kind = 2;
            p.module = LAUNCHER[item->ordnance];
        } else if (item->kind == STORE_AMMO) {
            p.kind = 4;
            int big = ship_module_size(MODULE_CANNON);
            if (big > 0) p.size = big;
        } else switch (item->part.cls) {
            case SLOT_HARDPOINT: p.kind = 2; p.module = item->part.type; break;
            case SLOT_AUX:       p.kind = 3; p.aux = item->part.type;    break;
            case SLOT_POWER:     p.kind = 5; break;
            case SLOT_THRUSTER:  p.kind = 6; break;
            default:             p.kind = 0; break;   // the flight computer: nothing to show
        }
        if (item->kind == STORE_PART) p.size = item->part.size;
    }
    return p;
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

static int last_claim_paid = -1;
int hangar_last_claim_paid(void) { return last_claim_paid; }

HangarAction hangar_activate(int index) {
    if (index < 0 || index >= row_count) return HANGAR_ACTION_NONE;

    HangarAction action = HANGAR_ACTION_NONE;
    int store_view = 0;

    if (row_is_launch[index]) {
        return ship_is_owned() ? HANGAR_ACTION_LAUNCH : HANGAR_ACTION_NONE;
    }
    if (row_is_board[index]) {
        return ship_is_owned() ? HANGAR_ACTION_BOARD : HANGAR_ACTION_NONE;
    }
    if (row_is_custom[index]) {
        return ship_is_owned() ? HANGAR_ACTION_CUSTOMIZE : HANGAR_ACTION_NONE;
    }
    else if (row_is_fit[index]) {
        return HANGAR_ACTION_FIT;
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
    else if (row_wreck_slot[index] >= 0) {
        last_claim_paid = ship_insurance_claim(row_wreck_slot[index]);
        action = last_claim_paid >= 0 ? HANGAR_ACTION_CLAIMED : HANGAR_ACTION_NONE;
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

/* Split screen: one player's hangar rows, as last built (session.h). */
SESSION_STATE(hangar,
    SESSION_VAR(rows) SESSION_VAR(row_count) SESSION_VAR(row_slot_index) SESSION_VAR(row_is_repair)
    SESSION_VAR(row_is_launch)
    SESSION_VAR(row_hull_index) SESSION_VAR(last_purchase) SESSION_VAR(row_aux_index)
    SESSION_VAR(row_store_index) SESSION_VAR(row_is_fit) SESSION_VAR(row_is_board) SESSION_VAR(row_is_custom))
