#include "decor.h"

#include <string.h>

static const PropDef CATALOG[] = {
    { "", 0, 0, 0, 0, PLACE_FLOOR, GLOW_NONE },   // id 0: nothing
#include "decor_catalog.inc"
    /* The furniture the map is built with: beds, the bar's small tables.
       Listed so a moved one keeps its look, and so more can be put down. */
    { "bed_blue",          20, 38, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "bed_green",         20, 38, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "bed_red",           20, 38, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "bed_amber",         20, 38, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "bed_violet",        20, 38, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "table_round_small", 22, 26, 0, 0, PLACE_FLOOR, GLOW_NONE },
    /* Built into a wall's front rather than hung on it: the tileset's two-row
       pieces, tileset/tiles/<name>_0.png over <name>_1.png. Last, so they
       are easy to tell apart (decor_is_wall_tile). */
    { "viewport",        16, 32, 0, 0, PLACE_WALL, GLOW_NONE },
    { "viewport_planet", 16, 32, 0, 0, PLACE_WALL, GLOW_NONE },
    { "viewport_earth",  16, 32, 0, 0, PLACE_WALL, GLOW_NONE },
    { "vent_wall",       16, 32, 0, 0, PLACE_WALL, GLOW_NONE },
    { "screen_text",     16, 32, 0, 0, PLACE_WALL, GLOW_SCREEN },
    { "screen_map",      16, 32, 0, 0, PLACE_WALL, GLOW_SCREEN },
    { "screen_graph",    16, 32, 0, 0, PLACE_WALL, GLOW_SCREEN },
    { "airlock",         16, 32, 0, 0, PLACE_WALL, GLOW_NONE },
    /* The caves' own, cut from assets/Cave_Classic.png (CAVE_RECTS). */
    { "cave_pebbles",    16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_pebbles_2",  16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_boulder",    16, 16, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cave_boulder_2",  16, 16, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cave_flagstone",  16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_flagstone_2",16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_grate",      16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_grate_2",    16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_cage",       16, 16, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cave_cage_2",     16, 16, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cave_rock_block", 32, 32, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cave_slab",       32, 32, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cave_skull",      16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_ribs",       16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_bones",      16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_bones_2",    16, 16, 0, 0, PLACE_DECAL, GLOW_NONE },
    { "cave_stalagmite", 16, 16, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cave_pillar",     16, 64, 0, 0, PLACE_FLOOR, GLOW_NONE },
    /* The cursed caves' growths, from assets/cursed_land (CURSED_SOURCES). */
    { "cursed_rock",        29, 29, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_rock_big",    38, 39, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_rock_eyes",   32, 30, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_eye_plant",   31, 40, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_many_eyes",   28, 40, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_tubes",       27, 34, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_spike_plant", 33, 60, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_meat_flower", 41, 38, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_tentacles",   51, 56, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_pustules",    30, 28, 0, 0, PLACE_FLOOR, GLOW_NONE },
    { "cursed_bones",       30, 23, 0, 0, PLACE_DECAL, GLOW_NONE },
};
#define CATALOG_COUNT ((int)(sizeof(CATALOG) / sizeof(CATALOG[0])))
/* Prop ids are two bytes on the map, with 0 none and PROP_COVERED the top. */
typedef char catalog_fits[(CATALOG_COUNT - 1 < PROP_COVERED) ? 1 : -1];
#define CURSED_PIECES 11
#define CAVE_PIECES   18
#define WALL_TILES     8

/* Each cursed piece's own file in assets/cursed_land/PNG/Objects_separetely/,
   and where its art starts in that file's padded canvas. Catalogue order.
   NB: prop ids are a byte, and these take the catalogue to 254, the last. */
static const struct { const char* file; unsigned char x, y; } CURSED_SOURCES[CURSED_PIECES] = {
    { "Rock1_shadow1_4.png", 1, 1 },
    { "Rock1_shadow1_3.png", 13, 12 },
    { "Rock_eyes_shadow1_3.png", 0, 1 },
    { "Eye_plant_shadow1_3.png", 16, 12 },
    { "Many_eyes_plant_shadow1_3.png", 18, 12 },
    { "Tubular_plant_shadow1_1.png", 18, 15 },
    { "Spike_plant_shadow1_4.png", 15, 2 },
    { "Meat_flower_shadow1_3.png", 11, 13 },
    { "Tentacle_plant_shadow1_3.png", 6, 4 },
    { "Pustules_shadow1_2.png", 1, 2 },
    { "Bones_shadow1_7.png", 1, 4 },
};

// Where each cave piece is on the sheet, in 16-pixel tiles, in catalogue order.
static const unsigned char CAVE_RECTS[CAVE_PIECES][2] = {
    { 20, 0 }, { 21, 0 }, { 20, 1 }, { 21, 1 }, { 20, 2 }, { 21, 2 }, { 20, 3 }, { 21, 3 },
    { 20, 4 }, { 21, 4 }, { 20, 5 }, { 20, 7 }, { 18, 7 }, { 19, 7 }, { 18, 8 }, { 19, 8 },
    { 17, 8 }, { 19, 0 },
};

int decor_is_wall_tile(int id) {
    int first = CATALOG_COUNT - CURSED_PIECES - CAVE_PIECES - WALL_TILES;
    return id >= first && id < first + WALL_TILES;
}

int decor_cave_rect(int id, int* x, int* y) {
    int first = CATALOG_COUNT - CURSED_PIECES - CAVE_PIECES;
    if (id < first || id >= first + CAVE_PIECES) return 0;
    *x = CAVE_RECTS[id - first][0] * 16;
    *y = CAVE_RECTS[id - first][1] * 16;
    return 1;
}

int decor_count(void) { return CATALOG_COUNT - 1; }

const PropDef* decor_prop(int id) {
    if (id <= 0 || id >= CATALOG_COUNT) return NULL;
    return &CATALOG[id];
}

/* Pieces the game knows by another name than their art's file: { name, file }.
   A layout saved under the old name still finds the piece. */
static const char* const RENAMED[][2] = {
    { "refiner", "centrifuge" },
};
#define RENAMED_COUNT (int)(sizeof(RENAMED) / sizeof(RENAMED[0]))

const char* decor_art_file(const PropDef* p) {
    for (int i = 0; i < RENAMED_COUNT; i++) if (!strcmp(p->name, RENAMED[i][0])) return RENAMED[i][1];
    return p->name;
}

int decor_find(const char* name) {
    for (int i = 0; i < RENAMED_COUNT; i++) if (!strcmp(name, RENAMED[i][1])) name = RENAMED[i][0];
    for (int i = 1; i < CATALOG_COUNT; i++)
        if (!strcmp(CATALOG[i].name, name)) return i;
    return 0;
}

// Wide enough to cover the art, give or take a few pixels' overhang.
int decor_tiles_wide(int id) {
    const PropDef* p = decor_prop(id);
    if (!p || p->place == PLACE_WALL || p->place == PLACE_TOP || p->place == PLACE_AIR) return 1;
    int t = (p->w + 6) / 16;
    return t < 1 ? 1 : t;
}

/* What each kind of room holds. EDGE pieces go against the walls, MIDDLE ones
   stand free where a room has space, WALL ones hang on the walls, DECALs mark
   the deck and TOPs sit on tables and counters. Names are the pack's. */
typedef struct {
    const char* lists[LIST_KINDS];
    int density;
} ThemeDef;

static const ThemeDef THEMES[THEME_COUNT] = {
    [THEME_BAR] = { {
        "arcade arcade_on vending_machine vending_off food_dispenser water_cooler sofa lamp_floor guitar "
        "aquarium robot_butler space_cat cat_bed plant_pot trash_bin stool_metal coffee_brew",
        "table_mess table_mess_empty coffee_table",
        "poster_planet poster_ship clock_wall wall_shelf viewport_stars sign_exit",
        "rug_round",
        "mug plate_stack" }, 70 },
    [THEME_SHIPYARD] = { {
        "tool_bench robot_arm robot_arm_work welding_sparks loader_mech hand_cart cable_spool toolbox gas_blue "
        "gas_red gas_yellow gas_green generator generator_on battery_pack pallet drone_cargo crate_long",
        "robot_arm_work welding_sparks",
        "wall_pipes gauge_panel gauge_live sign_hazard fuse_box poster_safety extinguisher",
        "oil_stain cable_floor floor_decal_arrow",
        "datapad papers" }, 75 },
    [THEME_OUTFITTER] = { {
        "tool_bench eva_suit suit_locker locker_row battery_pack computer_tower computer_on console_small "
        "crate_med toolbox cable_spool welding_sparks",
        "",
        "helmet_shelf wall_shelf poster_ship gauge_panel keypad",
        "oil_stain floor_number",
        "datapad" }, 55 },
    [THEME_EXCHANGE] = { {
        "crate_blue crate_green crate_orange crate_large crate_stack crate_long container cargo_net pallet "
        "hand_cart scanner_arch centrifuge_spin centrifuge_spin lab_bench ration_crate barrel_grey",
        "",
        "whiteboard sign_deck_1 clock_wall gauge_panel",
        "floor_decal_arrow floor_number",
        "beaker_set microscope papers datapad" }, 55 },
    [THEME_AUTHORITY] = { {
        "console_nav console_nav_on console_comms console_comms_on console_weapons console_weapons_on "
        "console_wide console_wide_on console_alert console_alarm desk_terminal chair_crew chair_captain "
        "chair_crew_up chair_captain_up "
        "weapon_rack locker_row turret_dormant pilot_yoke star_map_table",
        "star_map_table holo_table holo_ship holo_planet",
        "radar_wall wall_screen_map intercom keypad sign_deck_2 alarm_beacon",
        "floor_number",
        "datapad papers" }, 85 },
    [THEME_HELION] = { {
        "lab_bench computer_tower computer_on server_rack server_rack_off specimen_brain specimen_embryo "
        "specimen_tentacle specimen_brain_live specimen_embryo_live containment_egg centrifuge_spin desk_terminal "
        "console_science console_science_on hologram_person desk_small chair_pilot chair_pilot_up grow_rack",
        "holo_table holo_planet star_map_table",
        "xray_wall whiteboard poster_planet",
        "",
        "microscope beaker_set datapad" }, 85 },
    [THEME_ARMORY] = { {
        "weapon_rack locker_red suit_locker eva_suit turret_dormant crate_red gas_red barrel_grey console_weapons "
        "console_weapons_on",
        "",
        "helmet_shelf sign_hazard extinguisher keypad first_aid",
        "",
        "" }, 60 },
    [THEME_BACKROOM] = { {
        "barrel_toxic containment_egg specimen_tentacle specimen_tentacle_live cryo_pod_red cryo_pod_alarm "
        "crate_stack crate_red robot_butler privacy_screen lamp_floor sofa",
        "",
        "pipe_h_rust alarm_beacon pipe_v_rust poster_safety",
        "oil_stain cable_floor",
        "papers" }, 60 },
    [THEME_HOME] = { {
        "bed_double bunk_stack wardrobe nightstand lamp_floor sofa toilet bath_shower sink_clean kitchen_counter "
        "kitchen_sink stove stove_cooking fridge desk_small chair_amber privacy_screen laundry_bin trash_bin "
        "guitar bookshelf coffee_machine coffee_brew cat_bed space_cat_sleep plant_pot plant_tree "
        "planter_herbs planter_berries water_cooler",
        "",
        "poster_planet poster_ship poster_hydro clock_wall wall_shelf intercom",
        "rug_round",
        "mug datapad papers watering_can plate_stack" }, 70 },
    [THEME_FOR_SALE] = { {
        "crate_small crate_med laundry_bin trash_bin",
        "", "", "oil_stain", "" }, 25 },
    [THEME_STORAGE] = { {
        "crate_blue crate_green crate_orange crate_red crate_small crate_med crate_large crate_stack crate_long "
        "barrel_blue barrel_grey barrel_fuel barrel_toxic ration_crate pallet container cargo_net hand_cart "
        "drone_cargo loader_mech",
        "crate_large crate_stack",
        "sign_deck_3 sign_hazard extinguisher",
        "floor_number oil_stain",
        "" }, 75 },
    [THEME_HYDRO] = { {
        "grow_rack hydro_tank hydro_tank_live planter_lettuce planter_tomato planter_peppers planter_herbs "
        "planter_berries seed_trays mushroom_bed compost_bin bio_bin alien_plant sprout_bloom plant_alien "
        "plant_alien_tree water_tank",
        "planter_lettuce planter_tomato planter_peppers",
        "poster_hydro pipe_h valve_wheel",
        "",
        "watering_can" }, 90 },
    [THEME_ENGINE] = { {
        "turbine_fan generator generator_on coolant_tank coolant_bubbling steam_vent pipe_leak valve_wheel "
        "water_tank recycler battery_pack gas_blue gas_yellow",
        "reactor_core",
        "pipe_h pipe_v pipe_elbow wall_pipes gauge_live gauge_panel fuse_box sign_hazard",
        "warning_strip cable_floor oil_stain",
        "" }, 85 },
    [THEME_MEDBAY] = { {
        "med_bed med_cabinet iv_stand stretcher wheelchair cryo_pod cryo_pod_open cryo_pod_live scanner_arch "
        "sink_clean bio_bin surgery_table",
        "surgery_table",
        "heart_monitor xray_wall first_aid",
        "",
        "" }, 85 },
    [THEME_LAB] = { {
        "lab_bench centrifuge_spin specimen_brain specimen_brain_live specimen_embryo specimen_embryo_live "
        "containment_egg computer_tower server_rack console_science console_science_on desk_terminal",
        "holo_table",
        "whiteboard xray_wall",
        "",
        "microscope beaker_set" }, 85 },
    [THEME_GALLEY] = { {
        "kitchen_counter kitchen_sink stove_cooking food_dispenser fridge coffee_brew water_cooler trash_bin "
        "stool_metal mushroom_bed seed_trays",
        "table_mess table_mess_empty",
        "clock_wall poster_safety wall_shelf",
        "",
        "plate_stack mug" }, 65 },
    [THEME_SERVERS] = { {
        "server_rack server_rack_off computer_tower computer_on console_small cable_spool robot_sweeper",
        "server_rack",
        "fuse_box gauge_live sign_deck_1",
        "cable_floor",
        "" }, 75 },
    [THEME_STREET] = { {
        "bench trash_bin recycler vending_machine vending_off water_cooler lamp_floor plant_pot plant_tree "
        "food_dispenser robot_sweeper",
        "",
        "poster_planet poster_ship poster_safety poster_hydro sign_deck_1 sign_deck_2 sign_deck_3 sign_exit "
        "clock_wall intercom extinguisher fuse_box",
        "floor_decal_arrow robot_drone",
        "" }, 14 },
    [THEME_PLAZA] = { {
        "bench lamp_floor railing railing_short plant_tree planter_tomato planter_peppers",
        "teleporter_pad holo_planet holo_ship hologram_person aquarium",
        "", "", "" }, 20 },
    [THEME_TUNNEL] = { {
        "crate_small barrel_grey barrel_blue pipe_leak steam_vent valve_wheel cable_spool toolbox robot_sweeper "
        "battery_pack railing_side",
        "",
        "pipe_h pipe_h_rust pipe_v pipe_v_rust pipe_elbow wall_pipes fuse_box gauge_panel sign_exit sign_deck_1 "
        "sign_deck_2 sign_deck_3",
        "oil_stain cable_floor warning_strip",
        "" }, 15 },   // half what it was: room to get past
    [THEME_BAY] = { {
        "fuel_pump loader_mech drone_cargo hand_cart barrel_fuel gas_blue gas_red gas_yellow gas_green cargo_net "
        "container pallet crate_long crate_large turret_dormant robot_arm railing console_wide console_wide_on "
        "star_map_table reactor_core console_comms_on",
        "",
        "sign_hazard alarm_beacon extinguisher sign_exit pipe_h_rust",
        "oil_stain floor_number floor_decal_arrow warning_strip robot_drone",
        "" }, 45 },
    [THEME_BRIDGE] = { {
        "console_comms_on console_weapons_on console_science_on console_small desk_terminal computer_on "
        "locker_row server_rack console_wide_on",
        "holo_table star_map_table holo_ship holo_planet",
        "radar_wall wall_screen_map viewport_stars intercom gauge_live alarm_beacon",
        "floor_number",
        "datapad" }, 60 },
};

#define LIST_MAX 40
static unsigned short lists[THEME_COUNT][LIST_KINDS][LIST_MAX];
static int list_size[THEME_COUNT][LIST_KINDS];
static int built = 0;

static void build(void) {
    built = 1;
    for (int t = 0; t < THEME_COUNT; t++)
        for (int l = 0; l < LIST_KINDS; l++) {
            const char* s = THEMES[t].lists[l];
            list_size[t][l] = 0;
            while (s && *s) {
                while (*s == ' ') s++;
                char name[40];
                int n = 0;
                while (*s && *s != ' ' && n < 39) name[n++] = *s++;
                name[n] = '\0';
                int id = n ? decor_find(name) : 0;
                if (id && list_size[t][l] < LIST_MAX) lists[t][l][list_size[t][l]++] = (unsigned short)id;
            }
        }
}

int decor_theme_list_size(Theme theme, ThemeList list) {
    if (!built) build();
    if (theme <= THEME_NONE || theme >= THEME_COUNT) return 0;
    return list_size[theme][list];
}

int decor_theme_pick(Theme theme, ThemeList list, unsigned pick) {
    int n = decor_theme_list_size(theme, list);
    return n ? lists[theme][list][pick % (unsigned)n] : 0;
}

int decor_theme_density(Theme theme) {
    if (theme <= THEME_NONE || theme >= THEME_COUNT) return 0;
    return THEMES[theme].density;
}

int decor_cursed_source(int id, const char** file, int* x, int* y) {
    int first = CATALOG_COUNT - CURSED_PIECES;
    if (id < first || id >= CATALOG_COUNT) return 0;
    *file = CURSED_SOURCES[id - first].file;
    *x = CURSED_SOURCES[id - first].x;
    *y = CURSED_SOURCES[id - first].y;
    return 1;
}
