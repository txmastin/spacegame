#include "home.h"
#include "world.h"
#include "decor.h"
#include "credits.h"
#include "clock.h"

#include <stdio.h>
#include <string.h>

#define R (&world.homes)

/* ---- what the pieces are for ---- */

static int named(int id, const char* name) {
    const PropDef* p = decor_prop(id);
    return p && !strcmp(p->name, name);
}

static int starts(int id, const char* prefix) {
    const PropDef* p = decor_prop(id);
    return p && !strncmp(p->name, prefix, strlen(prefix));
}

int home_piece_is_bed(int id) {
    return starts(id, "bed_") || named(id, "bunk_stack");
}

int home_piece_is_storage(int id) {
    static const char* const STORAGE[] = {
        "crate_small", "crate_red", "crate_blue", "crate_green", "crate_orange", "crate_med", "ration_crate",
        "locker_blue", "locker_grey", "locker_red", "locker_row", "wardrobe", "nightstand", "suit_locker",
    };
    for (size_t i = 0; i < sizeof(STORAGE) / sizeof(STORAGE[0]); i++)
        if (named(id, STORAGE[i])) return 1;
    return 0;
}

int home_catalog_id(void) {
    static int id = -1;
    if (id < 0) id = decor_find("datapad");
    return id;
}

int home_piece_is_catalog(int id) { return id > 0 && id == home_catalog_id(); }

/* ---- the records ---- */

int home_count(void) { return R->count; }

const Home* home_get(int i) { return i >= 0 && i < R->count ? &R->homes[i] : NULL; }

int home_of_building(int station, int building) {
    for (int i = 0; i < R->count; i++)
        if (R->homes[i].station == station && R->homes[i].building == building) return i;
    return -1;
}

int home_at(int station, int x, int y) {
    for (int i = 0; i < R->count; i++) {
        const Home* h = &R->homes[i];
        if (h->station == station && station_map_property_inside(station, h->building, x, y)) return i;
    }
    return -1;
}

static int is_property(int station, int building) {
    for (int k = 0; k < station_map_property_count(station); k++)
        if (station_map_property_building(station, k) == building) return 1;
    return 0;
}

int home_is_starter(int i) {
    const Home* h = home_get(i);
    if (!h) return 0;
    const Building* b = station_map_building_in(h->station, h->building);
    return b && b->kind == BUILDING_HOME;
}

int home_price(int i) {
    const Home* h = home_get(i);
    if (!h || home_is_starter(i)) return 0;
    const Building* b = station_map_building_in(h->station, h->building);
    if (!b) return 0;
    // By its floor: what you can stand on, under the north wall's front.
    int tiles = (b->x1 - b->x0 - 1) * (b->y1 - b->y0 - 3);
    int price = (tiles * 200 + 250) / 500 * 500;
    return price < 5000 ? 5000 : price;
}

const char* home_label(int i) {
    const Home* h = home_get(i);
    if (!h) return "";
    return h->owned ? "Your quarters" : "Empty quarters";
}

void home_capture(int i) {
    Home* h = (Home*)home_get(i);
    if (!h) return;
    h->piece_count = (short)station_map_property_read(h->station, h->building, h->pieces, HOME_PIECES);
    h->furnished = 1;
}

void home_sync(void) {
    if (R->count < 0 || R->count > HOME_MAX) R->count = 0;
    for (int s = 0; s < GEO_STATION_COUNT; s++)
        for (int k = 0; k < station_map_property_count(s); k++) {
            int b = station_map_property_building(s, k);
            if (home_of_building(s, b) >= 0 || R->count >= HOME_MAX) continue;
            Home* h = &R->homes[R->count++];
            memset(h, 0, sizeof(*h));
            h->station = (signed char)s;
            h->building = (short)b;
            h->owned = (unsigned char)home_is_starter(R->count - 1);
        }
    // The maps are shared by every world in a session: each home back to how
    // it was built, then this world's furniture over the ones it owns.
    for (int i = 0; i < R->count; i++) {
        Home* h = &R->homes[i];
        if (!is_property(h->station, h->building)) continue;
        station_map_property_reset(h->station, h->building);
        if (!h->owned) continue;
        if (!h->furnished) home_capture(i);
        else station_map_property_write(h->station, h->building, h->pieces, h->piece_count);
    }
}

// Somewhere for the catalog in a home just bought: on a table of its own if
// one fits, else on the deck.
static void give_catalog(int i) {
    const Home* h = home_get(i);
    for (int k = 0; k < h->piece_count; k++)
        if (!strcmp(h->pieces[k].name, "datapad")) return;
    if (station_map_current() != h->station) return;
    const Building* b = station_map_building(h->building);
    int table = decor_find("table_round_small"), pad = home_catalog_id();
    for (int pass = 0; pass < 2; pass++)
        for (int y = b->y0 + 3; y < b->y1; y++)
            for (int x = b->x0 + 1; x < b->x1; x++) {
                if (pass == 0) {
                    if (station_map_decor_fits(DECOR_PROP, table, 0, 0, TILE_TABLE, x, y) != 1) continue;
                    if (!station_map_decor_put(DECOR_PROP, table, 0, 0, TILE_TABLE, x, y)) continue;
                    if (!station_map_decor_put(DECOR_TOP, pad, 0, 0, 0, x, y)) {
                        station_map_decor_remove(DECOR_PROP, x, y);
                        continue;
                    }
                    return;
                }
                if (station_map_kind(x, y) == TILE_FLOOR && station_map_decor_put(DECOR_TOP, pad, 0, 0, 0, x, y)) return;
            }
}

int home_buy(int i) {
    Home* h = (Home*)home_get(i);
    if (!h || h->owned) return 0;
    if (!credits_spend(home_price(i))) return 0;
    h->owned = 1;
    give_catalog(i);
    home_capture(i);
    return 1;
}

int home_storage_count(int i) {
    const Home* h = home_get(i);
    if (!h) return 0;
    int n = 0;
    for (int k = 0; k < h->piece_count; k++)
        if (h->pieces[k].layer == DECOR_PROP && home_piece_is_storage(decor_find(h->pieces[k].name))) n++;
    return n;
}

/* ---- the catalog ---- */

static const char* const FURNITURE[] = {
    // To sleep in, and to keep things in.
    "bed_amber", "bed_blue", "bed_green", "bed_red", "bed_violet", "bed_double", "bunk_stack",
    "crate_small", "crate_red", "crate_blue", "crate_green", "crate_orange", "ration_crate",
    "locker_blue", "locker_grey", "locker_red", "wardrobe", "nightstand", "suit_locker",
    // To sit at.
    "sofa", "chair_amber", "chair_crew", "stool_metal", "coffee_table", "table_round_small",
    "desk_small", "desk_terminal", "bench",
    // To cook and wash.
    "fridge", "stove", "kitchen_counter", "kitchen_sink", "sink_clean", "coffee_machine", "coffee_brew",
    "water_cooler", "food_dispenser", "toilet", "bath_shower",
    // For the fun of it.
    "guitar", "bookshelf", "arcade", "arcade_on", "aquarium", "holo_planet", "space_cat", "space_cat_sleep",
    "cat_bed", "lamp_floor", "privacy_screen", "robot_butler", "robot_sweeper",
    "plant_pot", "plant_tree", "plant_alien", "plant_alien_tree", "alien_plant", "planter_herbs",
    "planter_berries", "sprout_bloom", "hydro_tank_live",
    // On the walls, the deck and the tables.
    "poster_planet", "poster_ship", "poster_hydro", "clock_wall", "wall_shelf", "intercom", "viewport_stars",
    "wall_screen_map", "radar_wall", "whiteboard", "helmet_shelf",
    "rug_round",
    "mug", "papers", "plate_stack", "watering_can", "microscope", "beaker_set",
};
#define FURNITURE_COUNT ((int)(sizeof(FURNITURE) / sizeof(FURNITURE[0])))

static void roll_over(void) {
    int day = clock_day();
    if (R->stock_day == day) return;
    R->stock_day = day;
    memset(R->sold, 0, sizeof(R->sold));
}

// Today's five, all different: the same for the whole day, wherever you look.
static int todays(int slot) {
    int picks[HOME_STOCK], n = 0;
    unsigned h = (unsigned)clock_day() * 2654435761u + 0x5eedu;
    while (n < HOME_STOCK) {
        h = h * 1103515245u + 12345u;
        int k = (int)((h >> 8) % (unsigned)FURNITURE_COUNT), seen = 0;
        for (int j = 0; j < n; j++) if (picks[j] == k) seen = 1;
        if (!seen) picks[n++] = k;
    }
    return picks[slot];
}

int home_stock(int slot) {
    if (slot < 0 || slot >= HOME_STOCK) return 0;
    return decor_find(FURNITURE[todays(slot)]);
}

int home_stock_sold(int slot) {
    roll_over();
    return slot >= 0 && slot < HOME_STOCK && R->sold[slot];
}

void home_stock_take(int slot) {
    roll_over();
    if (slot >= 0 && slot < HOME_STOCK) R->sold[slot] = 1;
}

void home_stock_return(int slot) {
    roll_over();
    if (slot >= 0 && slot < HOME_STOCK) R->sold[slot] = 0;
}

// By how much of it there is, and more if it moves or lights up.
int furniture_price(int id) {
    const PropDef* p = decor_prop(id);
    if (!p) return 20;   // the dice's own crate or table
    int price = 15 + p->w * p->h / 6;
    if (p->frames) price = price * 3 / 2;
    else if (p->glow != GLOW_NONE) price = price * 5 / 4;
    return (price + 4) / 5 * 5;
}

int furniture_resale(int id) {
    if (home_piece_is_catalog(id)) return 0;
    return furniture_price(id) / 2;
}

/* ---- the chest ---- */

int home_chest_count(int i) {
    const Home* h = home_get(i);
    return h ? h->chest_count : 0;
}

const BagItem* home_chest_item(int i, int k) {
    const Home* h = home_get(i);
    if (!h || k < 0 || k >= h->chest_count) return NULL;
    return &h->chest[k];
}

int home_chest_put(int i, int bag_index, int n) {
    Home* h = (Home*)home_get(i);
    const BagItem* it = bag_item(bag_index);
    if (!h || !it || n <= 0) return 0;
    BagItem copy = *it;
    int k = 0;
    while (k < h->chest_count && !(h->chest[k].kind == copy.kind && h->chest[k].type == copy.type &&
                                   h->chest[k].grade == copy.grade && h->chest[k].count < 255)) k++;
    if (k == h->chest_count) {
        if (h->chest_count >= HOME_CHEST) return 0;
        h->chest[k] = copy;
        h->chest[k].count = 0;
        h->chest_count++;
    }
    int room = 255 - h->chest[k].count;
    if (n > room) n = room;
    n = bag_remove(copy.kind, copy.type, (Grade)copy.grade, n);
    h->chest[k].count = (unsigned char)(h->chest[k].count + n);
    if (h->chest[k].count == 0) {   // nothing came: no empty entry left behind
        memmove(&h->chest[k], &h->chest[k + 1], sizeof(BagItem) * (size_t)(h->chest_count - k - 1));
        h->chest_count--;
    }
    return n;
}

int home_chest_take(int i, int k, int n) {
    Home* h = (Home*)home_get(i);
    if (!h || k < 0 || k >= h->chest_count || n <= 0) return 0;
    BagItem* it = &h->chest[k];
    if (n > it->count) n = it->count;
    if (!bag_add(it->kind, it->type, (Grade)it->grade, n)) return 0;
    it->count = (unsigned char)(it->count - n);
    if (it->count == 0) {
        memmove(it, it + 1, sizeof(BagItem) * (size_t)(h->chest_count - k - 1));
        h->chest_count--;
    }
    return n;
}
