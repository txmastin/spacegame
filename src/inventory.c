#include "session.h"
#include "inventory.h"
#include "story.h"
#include "gear.h"
#include "food.h"
#include "artifact.h"
#include "job.h"
#include "people.h"
#include "geo.h"
#include "credits.h"
#include "skills.h"
#include "icons.h"
#include "skin.h"
#include "tap.h"
#include "ui.h"
#include "camera.h"
#include "deck_art.h"
#include "world.h"
#include "retro.h"
#include "technique.h"
#include "psionics.h"
#include "quick.h"
#include "combat.h"
#include "loot.h"

#include <stdio.h>
#include <string.h>

/* The inventory, laid out the way the old RPGs did it: you on the left, with
   what you have in hand and on you in slots round the figure; everything you
   carry on the right as a grid of icons under tabs; the one the cursor is on
   described in a box beside it; and how much you are carrying against how
   much you can, under the figure.

   One cursor moves over all of it: up from the top of the grid onto the tabs
   (left and right there change tab), left from the grid's first column onto
   the slots, and back. A click jumps it straight to anything. */

/* ---- what is shown ---- */

typedef enum { E_WEAPON, E_ARMOR, E_JEWEL, E_FOOD, E_SALVAGE, E_ARTIFACT, E_PARCEL, E_STORY, E_TECH, E_SPELL, E_KIT } EntryKind;

// Special attacks and psionics have their own screen now (abilities_menu.c).
typedef enum { TAB_ALL, TAB_WEAPONS, TAB_ARMOR, TAB_JEWELRY, TAB_FOOD, TAB_SALVAGE, TAB_OTHER, TAB_COUNT } Tab;
static const char* const TAB_NAMES[TAB_COUNT] = { "ALL", "WEAPONS", "ARMOR", "JEWELRY", "FOOD", "SALVAGE", "OTHER" };

typedef struct {
    EntryKind kind;
    int  type;          // Weapon, Armor, Jewel, Food, Salvage, artifact, job, story index
    int  grade;         // Grade; artifacts and the rest: Standard
    int  count;
    int  artifact;      // one of a kind
    int  equipped;      // in hand, or worn
    Icon icon;
    char name[64];
} Entry;

#define ENTRY_MAX 160
static Entry entries[ENTRY_MAX];
static int entry_count = 0;

static Tab tab = TAB_ALL;

enum { SLOT_WEAPON, SLOT_ARMOR, SLOT_JEWEL_1, SLOT_JEWEL_2, SLOT_COUNT };
static const char* const SLOT_NAMES[SLOT_COUNT] = { "WEAPON", "ARMOR", "JEWELRY", "JEWELRY" };

typedef enum { FOCUS_TABS, FOCUS_SLOTS, FOCUS_GRID } Focus;
static Focus focus = FOCUS_GRID;
static int slot = SLOT_WEAPON;
static int cell = 0;
static int scroll_row = 0;

static char message[160];
static int has_message = 0;

static void say(const char* text) {
    snprintf(message, sizeof(message), "%s", text);
    has_message = 1;
}

static int camp_asked = 0;
int inventory_take_camp(void) { int c = camp_asked; camp_asked = 0; return c; }

const char* inventory_message(void) {
    if (!has_message) return NULL;
    has_message = 0;
    return message;
}

static int in_tab(EntryKind k) {
    switch (tab) {
        case TAB_ALL:     return k != E_TECH && k != E_SPELL;   // things you carry
        case TAB_WEAPONS: return k == E_WEAPON;
        case TAB_ARMOR:   return k == E_ARMOR;
        case TAB_JEWELRY: return k == E_JEWEL;
        case TAB_FOOD:    return k == E_FOOD;
        case TAB_SALVAGE: return k == E_SALVAGE;
        case TAB_OTHER:   return k == E_ARTIFACT || k == E_PARCEL || k == E_STORY || k == E_KIT;
        default:          return 0;
    }
}

static Entry* add(EntryKind kind, int type, Icon icon) {
    if (entry_count >= ENTRY_MAX || !in_tab(kind)) return NULL;
    Entry* e = &entries[entry_count++];
    memset(e, 0, sizeof(*e));
    e->kind = kind; e->type = type; e->icon = icon; e->grade = GRADE_STANDARD; e->count = 1;
    return e;
}

static void build(void) {
    entry_count = 0;
    Entry* e;
    // Weapons: the bag's, by grade, then the artifacts you carry.
    for (int i = 0; i < BAG_MAX; i++) {
        const BagItem* it = bag_item(i);
        if (!it || it->kind != BAG_WEAPON) continue;
        if (!(e = add(E_WEAPON, it->type, icon_for_weapon(it->type)))) continue;
        e->grade = it->grade; e->count = it->count;
        e->equipped = gear_weapon() == (Weapon)it->type && gear_weapon_grade() == (Grade)it->grade;
        gear_item_name(BAG_WEAPON, it->type, (Grade)it->grade, e->name, sizeof(e->name));
    }
    for (int w = 0; w < WEAPON_COUNT; w++) {
        if (!weapon_def((Weapon)w)->artifact || !gear_owns_weapon((Weapon)w)) continue;
        if (!(e = add(E_WEAPON, w, icon_for_weapon(w)))) continue;
        e->artifact = 1;
        e->equipped = gear_weapon() == (Weapon)w;
        snprintf(e->name, sizeof(e->name), "%s", weapon_def((Weapon)w)->name);
    }
    for (int i = 0; i < BAG_MAX; i++) {
        const BagItem* it = bag_item(i);
        if (!it || it->kind != BAG_ARMOR) continue;
        if (!(e = add(E_ARMOR, it->type, icon_for_armor(it->type)))) continue;
        e->grade = it->grade; e->count = it->count;
        e->equipped = gear_armor() == (Armor)it->type && gear_armor_grade() == (Grade)it->grade;
        gear_item_name(BAG_ARMOR, it->type, (Grade)it->grade, e->name, sizeof(e->name));
    }
    for (int a = 1; a < ARMOR_COUNT; a++) {
        if (!armor_def((Armor)a)->artifact || !gear_owns_armor((Armor)a)) continue;
        if (!(e = add(E_ARMOR, a, icon_for_armor(a)))) continue;
        e->artifact = 1;
        e->equipped = gear_armor() == (Armor)a;
        snprintf(e->name, sizeof(e->name), "%s", armor_def((Armor)a)->name);
    }
    for (int j = 0; j < JEWEL_COUNT; j++) {
        if (!gear_owns_jewel((Jewel)j) || !(e = add(E_JEWEL, j, icon_for_jewel(j)))) continue;
        e->artifact = jewel_def((Jewel)j)->artifact != NULL;
        e->equipped = gear_wearing_jewel((Jewel)j);
        snprintf(e->name, sizeof(e->name), "%s", jewel_def((Jewel)j)->name);
    }
    for (int f = 0; f < FOOD_COUNT; f++) {
        int n = food_carried((Food)f);
        if (n <= 0 || !(e = add(E_FOOD, f, food_def((Food)f)->drink ? ICON_POTION : ICON_DISH))) continue;
        e->count = n;
        snprintf(e->name, sizeof(e->name), "%s", food_def((Food)f)->name);
    }
    for (int i = 0; i < BAG_MAX; i++) {
        const BagItem* it = bag_item(i);
        if (!it || it->kind != BAG_SALVAGE) continue;
        if (!(e = add(E_SALVAGE, it->type, salvage_def((Salvage)it->type)->tier >= 4 ? ICON_GEAR_BOX : ICON_GEARS)))
            continue;
        e->count = it->count;
        snprintf(e->name, sizeof(e->name), "%s", salvage_def((Salvage)it->type)->name);
    }
    for (int i = 0; i < BAG_MAX; i++) {
        const BagItem* it = bag_item(i);
        if (!it || it->kind != BAG_KIT || !(e = add(E_KIT, it->type, ICON_CHEST))) continue;
        e->count = it->count;
        gear_item_name(BAG_KIT, it->type, GRADE_STANDARD, e->name, sizeof(e->name));
    }
    int held[ARTIFACT_COUNT];
    int n = artifact_carried(held, ARTIFACT_COUNT);
    for (int i = 0; i < n; i++) {
        if (artifact_is_gear(held[i]) || !(e = add(E_ARTIFACT, held[i], icon_for_artifact(held[i])))) continue;
        e->artifact = 1;
        snprintf(e->name, sizeof(e->name), "%s", artifact_def(held[i])->name);
    }
    for (int j = 0; j < job_count(); j++) {
        const Job* job = job_get(j);
        int carrying = (job->kind == JOB_DELIVER && job->state == JOB_ACTIVE) ||
                       ((job->kind == JOB_FETCH || job->kind == JOB_RECOVER) && job->state == JOB_READY);
        if (!carrying || !(e = add(E_PARCEL, j, ICON_BAG))) continue;
        snprintf(e->name, sizeof(e->name), "%s", job->item);
        if (e->name[0] >= 'a' && e->name[0] <= 'z') e->name[0] = (char)(e->name[0] - 'a' + 'A');
    }
    char what[6][40], whom[6][32];
    int k = story_carrying(what, whom, 6);
    for (int i = 0; i < k; i++) {
        if (!(e = add(E_STORY, i, ICON_PAPER))) continue;
        snprintf(e->name, sizeof(e->name), "%.39s", what[i]);
    }
    if (cell >= entry_count) cell = entry_count ? entry_count - 1 : 0;
}

/* ---- layout ---- */

/* A narrow view (split screen) has room for the grid or the figure, not
   both side by side: it shows the figure while you are on what you have on,
   and the grid, its cells smaller, the rest of the time. Same columns, so
   moving round it is the same. */
#define GRID_X     (ui_narrow() ? 40 : 660)
#define GRID_Y     214
#define CELL       (ui_narrow() ? 80 : 104)
#define CELL_GAP   (ui_narrow() ? 8 : 10)
#define GRID_COLS  10
#define GRID_ROWS  7
#define TAB_Y      130

static SDL_Rect cell_rect(int i) {
    int row = i / GRID_COLS - scroll_row, col = i % GRID_COLS;
    return (SDL_Rect){ GRID_X + col * (CELL + CELL_GAP), GRID_Y + row * (CELL + CELL_GAP), CELL, CELL };
}

static SDL_Rect tab_rect(int t) {
    // Across the grid's width, however many there are.
    int pitch = (GRID_COLS * (CELL + CELL_GAP) - CELL_GAP + 6) / TAB_COUNT;
    return (SDL_Rect){ GRID_X + t * pitch, TAB_Y, pitch - 6, 56 };
}

// Round the figure: jewelry high, weapon and armor lower, either side.
static SDL_Rect slot_rect(int s) {
    static const SDL_Point AT[SLOT_COUNT] = { { 40, 470 }, { 428, 470 }, { 40, 250 }, { 428, 250 } };
    return (SDL_Rect){ AT[s].x, AT[s].y, 168, 150 };
}

static void keep_cell_visible(void) {
    int row = cell / GRID_COLS;
    if (row < scroll_row) scroll_row = row;
    if (row >= scroll_row + GRID_ROWS) scroll_row = row - GRID_ROWS + 1;
    if (scroll_row < 0) scroll_row = 0;
}

/* ---- fonts and colours ---- */

static TTF_Font* font_sized(int size) {
    static TTF_Font* fonts[4];
    static int tried[4];
    int k = size <= 16 ? 0 : size <= 18 ? 1 : size <= 22 ? 2 : 3;
    if (!tried[k]) { tried[k] = 1; fonts[k] = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", size); }
    return fonts[k];
}

static const SDL_Color TEAL  = { 220, 232, 255, 255 };   // SKIN_ACCENT's blue-white, as was its teal
static const SDL_Color WHITE = { 235, 240, 245, 255 };
static const SDL_Color DIM   = { 120, 135, 145, 255 };
static const SDL_Color GOLD  = { 240, 200, 80, 255 };
static const SDL_Color AMBER = { 255, 170, 60, 255 };
static const SDL_Color RED   = { 255, 90, 80, 255 };

static SDL_Color grade_color(Grade g) {
    switch (g) {
        case GRADE_SCRAP:     return (SDL_Color){ 150, 150, 150, 255 };
        case GRADE_FINE:      return (SDL_Color){ 120, 230, 120, 255 };
        case GRADE_MILITARY:  return (SDL_Color){ 110, 170, 255, 255 };
        case GRADE_PROTOTYPE: return (SDL_Color){ 220, 140, 255, 255 };
        default:              return WHITE;
    }
}

static SDL_Color entry_color(const Entry* e) {
    if (e->artifact) return GOLD;
    if (e->kind == E_WEAPON || e->kind == E_ARMOR) return grade_color((Grade)e->grade);
    if (e->kind == E_SALVAGE) {
        static const SDL_Color BY_TIER[6] = { { 0 }, { 170, 170, 170, 255 }, { 235, 240, 245, 255 },
                                              { 120, 230, 120, 255 }, { 110, 170, 255, 255 }, { 220, 140, 255, 255 } };
        return BY_TIER[salvage_def((Salvage)e->type)->tier];
    }
    return WHITE;
}

/* ---- describing an entry ---- */

static float entry_weight(const Entry* e) {
    switch (e->kind) {
        case E_WEAPON:  return weapon_def((Weapon)e->type)->weight;
        case E_ARMOR:   return armor_def((Armor)e->type)->weight;
        case E_SALVAGE: return salvage_def((Salvage)e->type)->weight;
        case E_FOOD:    return 0.3f;
        case E_KIT:     return CAMP_KIT_WEIGHT;
        default:        return 0.0f;
    }
}

static int entry_value(const Entry* e) {
    BagItem it = { 0 };
    switch (e->kind) {
        case E_WEAPON:   if (e->artifact) return 0; it = (BagItem){ BAG_WEAPON, (unsigned char)e->type, (unsigned char)e->grade, 1 }; break;
        case E_ARMOR:    if (e->artifact) return 0; it = (BagItem){ BAG_ARMOR, (unsigned char)e->type, (unsigned char)e->grade, 1 }; break;
        case E_SALVAGE:  return salvage_def((Salvage)e->type)->value;
        case E_ARTIFACT: return artifact_def(e->type)->value;
        default:         return 0;
    }
    return gear_sell_value(&it);
}

// Up to 8 lines about the entry, the first its name.
static int describe(const Entry* e, char lines[8][112], SDL_Color colors[8]) {
    int n = 0;
    for (int i = 0; i < 8; i++) colors[i] = WHITE;
    #define LINE(c, ...) do { if (n < 8) { snprintf(lines[n], 112, __VA_ARGS__); colors[n++] = (c); } } while (0)
    LINE(entry_color(e), "%s", e->name);
    switch (e->kind) {
        case E_WEAPON: {
            const WeaponDef* d = weapon_def((Weapon)e->type);
            static const char* const SHAPES[] = { "jab", "sweep", "shot" };
            int lo, hi;
            gear_damage((Weapon)e->type, (Grade)e->grade, &lo, &hi);
            if (e->artifact) LINE(GOLD, "Artifact: one of a kind");
            else             LINE(grade_color((Grade)e->grade), "Grade: %s", grade_name((Grade)e->grade));
            LINE(WHITE, "Damage %d-%d   %s, reach %d, %s", lo, hi, SHAPES[d->shape], d->range, weapon_pace_name((Weapon)e->type));
            LINE(DIM, "Uses %s%s", skill_name(d->skill), d->knocks_out ? ". Knocks out" : "");
            break;
        }
        case E_ARMOR: {
            const ArmorDef* d = armor_def((Armor)e->type);
            if (e->artifact) LINE(GOLD, "Artifact: one of a kind");
            else             LINE(grade_color((Grade)e->grade), "Grade: %s", grade_name((Grade)e->grade));
            LINE(WHITE, "Cuts every hit by %d%%", (int)(armor_cut(gear_armor_protection((Armor)e->type, (Grade)e->grade)) * 100.0f + 0.5f));
            LINE(DIM, "%s armor (%s)", d->heavy ? "Heavy" : "Light", skill_name(d->skill));
            break;
        }
        case E_JEWEL: {
            char gifts[96];
            gear_jewel_describe((Jewel)e->type, gifts, sizeof(gifts));
            LINE(WHITE, "%s", gifts);
            LINE(DIM, "Two can be worn at once");
            break;
        }
        case E_FOOD: {
            char effect[112];
            food_effect_text((Food)e->type, effect, sizeof(effect));
            LINE(WHITE, "%.100s", effect);
            {
                int s = quick_slot_of(QUICK_EAT, e->type);
                if (s >= 0) LINE(DIM, "Enter: eat or drink it   Quick slot %d", (s + 1) % 10);
                else        LINE(DIM, "Enter: eat or drink it   1-0: a quick slot");
            }
            break;
        }
        case E_SALVAGE: {
            const SalvageDef* d = salvage_def((Salvage)e->type);
            // The blurb, broken over two lines.
            const char* p = d->about;
            for (int k = 0; k < 2 && *p; k++) {
                int len = (int)strlen(p), cut = len > 44 ? 44 : len;
                if (cut < len) { while (cut > 0 && p[cut] != ' ') cut--; if (!cut) cut = 44; }
                LINE(DIM, "%.*s", cut, p);
                p += cut;
                while (*p == ' ') p++;
            }
            LINE(WHITE, "Salvage, tier %d", d->tier);
            break;
        }
        case E_KIT:
            LINE(DIM, "Bedroll and a little stove. One use.");
            LINE(WHITE, "A proper night's sleep wherever you are");
            LINE(DIM, "Enter: bed down here");
            break;
        case E_ARTIFACT:
            LINE(GOLD, "Artifact");
            break;
        case E_PARCEL: {
            char next[112];
            job_next_step(e->type, next, sizeof(next));
            LINE(DIM, "Not yours. %.100s", next);
            break;
        }
        case E_STORY:
            LINE(DIM, "Not yours. The journal says where it goes");
            break;
        case E_TECH: {
            const TechniqueDef* d = technique_def((Technique)e->type);
            LINE(WHITE, "%s", d->blurb);
            LINE(GOLD, "%s", d->with);
            LINE(TEAL, "Special attack, %d fatigue", d->cost);
            LINE(DIM, "%s", e->equipped ? "Ready: Q, or L2 on a controller" : "Enter: make it the one ready");
            break;
        }
        case E_SPELL: {
            const AbilityDef* d = ability_def((Ability)e->type);
            LINE(WHITE, "%s", d->blurb);
            LINE(TEAL, "%s, %d psi", skill_name(d->skill), ability_cost((Ability)e->type));
            LINE(DIM, "%s", e->equipped ? "Ready: R or right click, or R1" : "Enter: make it the one ready");
            break;
        }
    }
    float kg = entry_weight(e);
    int value = entry_value(e);
    if (kg > 0.0f || value > 0) {
        char wt[32] = "", vl[40] = "";
        if (kg > 0.0f) snprintf(wt, sizeof(wt), "Weight %.1f kg", kg);
        if (value > 0) snprintf(vl, sizeof(vl), "%sValue %d cr", wt[0] ? "   " : "", value);
        LINE(TEAL, "%s%s", wt, vl);
    }
    if (e->count > 1) LINE(DIM, "You have %d", e->count);
    if (!e->artifact && (e->kind == E_WEAPON || e->kind == E_ARMOR || e->kind == E_SALVAGE || e->kind == E_FOOD) && n < 8)
        LINE(DIM, "G, or X on a pad: put it down");
    #undef LINE
    return n;
}

/* ---- acting ---- */

static void use_entry(const Entry* e, int* changed) {
    char line[160];
    switch (e->kind) {
        case E_WEAPON:
            if (e->equipped) {
                gear_equip_weapon(WEAPON_FISTS);
                snprintf(line, sizeof(line), "You put away the %s.", e->name);
            } else {
                gear_equip_weapon_graded((Weapon)e->type, (Grade)e->grade);
                snprintf(line, sizeof(line), "You take up the %s.", e->name);
            }
            say(line);
            *changed = 1;
            break;
        case E_ARMOR:
            if (e->equipped) {
                gear_equip_armor(ARMOR_NONE);
                snprintf(line, sizeof(line), "You take off the %s.", e->name);
            } else {
                gear_equip_armor_graded((Armor)e->type, (Grade)e->grade);
                snprintf(line, sizeof(line), "You put on the %s.", e->name);
            }
            say(line);
            *changed = 1;
            break;
        case E_JEWEL: {
            int was = gear_wearing_jewel((Jewel)e->type);
            Jewel off = gear_toggle_jewel((Jewel)e->type);
            if (was) snprintf(line, sizeof(line), "You take off the %s.", e->name);
            else if (off < JEWEL_COUNT && off != (Jewel)e->type)
                snprintf(line, sizeof(line), "You put on the %s, and take off the %s.", e->name, jewel_def(off)->name);
            else snprintf(line, sizeof(line), "You put on the %s.", e->name);
            say(line);
            *changed = 1;
            break;
        }
        case E_FOOD: {
            char said[96];
            if (combat_eat_walking((Food)e->type, said, sizeof(said))) { say(said); *changed = 1; }
            else say("You don't need that right now.");
            break;
        }
        case E_TECH:
            technique_make_ready((Technique)e->type);
            snprintf(line, sizeof(line), "%s is ready.", e->name);
            say(line);
            *changed = 1;
            break;
        case E_SPELL:
            ability_make_ready((Ability)e->type);
            snprintf(line, sizeof(line), "%s is ready.", e->name);
            say(line);
            *changed = 1;
            break;
        case E_SALVAGE:
            say("Salvage: sell it at an armory or a trader.");
            break;
        case E_KIT:
            camp_asked = 1;   // the station's to do: it closes this and beds you down (inventory_take_camp)
            break;
        default:
            break;
    }
}

// Confirm on a slot: whatever is there comes off.
static void clear_slot(int s, int* changed) {
    char line[160];
    switch (s) {
        case SLOT_WEAPON:
            if (gear_weapon() == WEAPON_FISTS) return;
            snprintf(line, sizeof(line), "You put away the %s.", weapon_def(gear_weapon())->name);
            gear_equip_weapon(WEAPON_FISTS);
            break;
        case SLOT_ARMOR:
            if (gear_armor() == ARMOR_NONE) return;
            snprintf(line, sizeof(line), "You take off the %s.", armor_def(gear_armor())->name);
            gear_equip_armor(ARMOR_NONE);
            break;
        default: {
            Jewel j = gear_jewel(s - SLOT_JEWEL_1);
            if (j == JEWEL_COUNT) return;
            snprintf(line, sizeof(line), "You take off the %s.", jewel_def(j)->name);
            gear_take_off_jewel(s - SLOT_JEWEL_1);
            break;
        }
    }
    say(line);
    *changed = 1;
}

/* ---- moving the cursor ---- */

// Pointer indices: the tabs, then the slots, then the cells.
#define TAP_SLOTS TAB_COUNT
#define TAP_CELLS (TAB_COUNT + SLOT_COUNT)

static void jump_to(int index) {
    if (index < TAP_SLOTS) {
        focus = FOCUS_TABS;
        if ((Tab)index != tab) { tab = (Tab)index; cell = 0; scroll_row = 0; }
    } else if (index < TAP_CELLS) {
        focus = FOCUS_SLOTS;
        slot = index - TAP_SLOTS;
    } else {
        focus = FOCUS_GRID;
        cell = index - TAP_CELLS;
    }
}

static void change_tab(int dir) {
    tab = (Tab)((tab + dir + TAB_COUNT) % TAB_COUNT);
    cell = 0;
    scroll_row = 0;
    build();
}

static void move(const InputState* input) {
    switch (focus) {
        case FOCUS_TABS:
            if (input->menu_left)  change_tab(-1);
            if (input->menu_right) change_tab(1);
            if (input->menu_down && entry_count) { focus = FOCUS_GRID; cell = 0; }
            break;
        case FOCUS_SLOTS:
            // Two columns of two: jewelry above, weapon and armor below.
            if (input->menu_up   && slot <= SLOT_ARMOR) slot += 2;
            else if (input->menu_down && slot >= SLOT_JEWEL_1) slot -= 2;
            else if (input->menu_left && (slot == SLOT_ARMOR || slot == SLOT_JEWEL_2)) slot--;
            else if (input->menu_right) {
                if (slot == SLOT_WEAPON || slot == SLOT_JEWEL_1) slot++;
                else if (entry_count) { focus = FOCUS_GRID; cell = (slot == SLOT_JEWEL_2 ? 0 : GRID_COLS); }
            }
            break;
        case FOCUS_GRID: {
            int col = cell % GRID_COLS;
            if (input->menu_left) {
                if (col == 0) { focus = FOCUS_SLOTS; slot = (cell / GRID_COLS - scroll_row) < 2 ? SLOT_JEWEL_2 : SLOT_ARMOR; }
                else cell--;
            }
            if (input->menu_right && col + 1 < GRID_COLS && cell + 1 < entry_count) cell++;
            if (input->menu_up) {
                if (cell < GRID_COLS) focus = FOCUS_TABS;
                else cell -= GRID_COLS;
            }
            if (input->menu_down && cell + GRID_COLS < entry_count) cell += GRID_COLS;
            else if (input->menu_down && cell / GRID_COLS < (entry_count - 1) / GRID_COLS) cell = entry_count - 1;
            break;
        }
    }
    if (cell >= entry_count) cell = entry_count ? entry_count - 1 : 0;
    if (focus == FOCUS_GRID && !entry_count) focus = FOCUS_TABS;
    keep_cell_visible();
}

static float feet_x, feet_y;
void inventory_set_feet(float x, float y) { feet_x = x; feet_y = y; }

// Down on the floor where you stand: one of it (all of a stack of salvage or food).
static void drop_entry(const Entry* e, int* changed) {
    char line[160];
    int kind = e->kind == E_WEAPON ? BAG_WEAPON : e->kind == E_ARMOR ? BAG_ARMOR
             : e->kind == E_SALVAGE ? BAG_SALVAGE : e->kind == E_FOOD ? LOOT_FOOD : -1;
    if (kind < 0 || e->artifact) { say("You'd better hold on to that."); return; }
    int n = (kind == BAG_SALVAGE || kind == LOOT_FOOD) ? e->count : 1;
    if (n > 255) n = 255;
    if (!loot_put_down(kind, e->type, (Grade)e->grade, n, feet_x, feet_y)) return;
    if (n > 1) snprintf(line, sizeof(line), "You put down %d x %s.", n, e->name);
    else       snprintf(line, sizeof(line), "You put down the %s.", e->name);
    say(line);
    *changed = 1;
}

void inventory_open(void) {
    tab = TAB_ALL;
    cell = 0;
    scroll_row = 0;
    build();
    focus = entry_count ? FOCUS_GRID : FOCUS_SLOTS;
    slot = SLOT_WEAPON;
}

int inventory_update(const InputState* input, int* changed, int* look) {
    *changed = 0;
    *look = 0;
    build();
    if (input->menu_cancel) return 0;
    if (input->menu_jump) jump_to(input->menu_jump - 1);
    else move(input);
    build();
    if (input->drop && focus == FOCUS_GRID && cell < entry_count) { drop_entry(&entries[cell], changed); build(); }
    // A number key, or LB's dial, on something to eat: it goes in that quick slot.
    if (input->quick && focus == FOCUS_GRID && cell < entry_count && entries[cell].kind == E_FOOD) {
        int s = input->quick - 1, i;
        char line[120];
        if (quick_get(s, &i) == QUICK_EAT && i == entries[cell].type) {
            quick_clear(s);
            snprintf(line, sizeof(line), "%s taken out of quick slot %d.", entries[cell].name, (s + 1) % 10);
        } else {
            quick_set(s, QUICK_EAT, entries[cell].type);
            snprintf(line, sizeof(line), "%s in quick slot %d.", entries[cell].name, (s + 1) % 10);
        }
        say(line);
        *changed = 1;
    }
    if (!input->menu_confirm) return 1;

    if (focus == FOCUS_SLOTS) clear_slot(slot, changed);
    else if (focus == FOCUS_GRID && cell < entry_count) use_entry(&entries[cell], changed);
    build();
    return 1;
}

/* ---- drawing ---- */

// Your figure, the art the deck draws you with, cached until you change how you look.
static SDL_Texture* figure_art(SDL_Renderer* r, int* w, int* h) {
    static Appearance known;
    static int have = 0, tw = 0, th = 0;
    static SDL_Texture* texture = NULL;
    const Appearance* look = &world.player.look;
    if (!have || memcmp(&known, look, sizeof(known)) != 0) {
        known = *look;
        have = 1;
        if (texture) { SDL_DestroyTexture(texture); texture = NULL; }
        SDL_Surface* px = deck_art_character_still(look);
        if (px) {
            texture = SDL_CreateTextureFromSurface(r, px);
            if (texture) SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
            tw = px->w; th = px->h;
            SDL_FreeSurface(px);
        }
    }
    *w = tw; *h = th;
    return texture;
}

static void text_centered(SDL_Renderer* r, TTF_Font* f, const char* s, int cx, int y, SDL_Color c) {
    draw_text(r, f, s, cx - ui_text_width(f, s) / 2, y, c, 0);
}

static void draw_slot(SDL_Renderer* r, int s) {
    TTF_Font* small = font_sized(16);
    TTF_Font* mid = font_sized(18);
    SDL_Rect box = slot_rect(s);
    Icon icon = ICON_NONE;
    char name[64] = "";
    SDL_Color color = WHITE;
    switch (s) {
        case SLOT_WEAPON:
            if (gear_weapon() != WEAPON_FISTS) {
                icon = icon_for_weapon(gear_weapon());
                gear_item_name(BAG_WEAPON, gear_weapon(), gear_weapon_grade(), name, sizeof(name));
                color = weapon_def(gear_weapon())->artifact ? GOLD : grade_color(gear_weapon_grade());
            }
            break;
        case SLOT_ARMOR:
            if (gear_armor() != ARMOR_NONE) {
                icon = icon_for_armor(gear_armor());
                gear_item_name(BAG_ARMOR, gear_armor(), gear_armor_grade(), name, sizeof(name));
                color = armor_def(gear_armor())->artifact ? GOLD : grade_color(gear_armor_grade());
            }
            break;
        default: {
            Jewel j = gear_jewel(s - SLOT_JEWEL_1);
            if (j != JEWEL_COUNT) {
                icon = icon_for_jewel(j);
                snprintf(name, sizeof(name), "%s", jewel_def(j)->name);
                color = jewel_def(j)->artifact ? GOLD : WHITE;
            }
            break;
        }
    }
    skin_panel(r, box, SKIN_CARD, icon != ICON_NONE ? 235 : 150);
    if (focus == FOCUS_SLOTS && slot == s) skin_chosen_edge(r, box);
    text_centered(r, small, SLOT_NAMES[s], box.x + box.w / 2, box.y + 8, DIM);
    if (icon == ICON_NONE) {
        text_centered(r, mid, s == SLOT_WEAPON ? "fists" : "empty", box.x + box.w / 2, box.y + 64, DIM);
        return;
    }
    skin_icon(r, icon, box.x + box.w / 2 - 28, box.y + 34, 56, color);
    // The name under it, cut to the box.
    char cut[64];
    snprintf(cut, sizeof(cut), "%s", name);
    for (int k = (int)strlen(cut); k > 0 && ui_text_width(small, cut) > box.w - 10; k--) cut[k - 1] = '\0';
    text_centered(r, small, cut, box.x + box.w / 2, box.y + 104, color);
}

static void draw_doll(SDL_Renderer* r, TTF_Font* font) {
    TTF_Font* small = font_sized(17) ? font_sized(17) : font;
    SDL_Rect panel = { 28, 110, 580, 900 };
    skin_panel(r, panel, SKIN_CARD, 200);
    draw_text(r, font, world.player.name[0] ? world.player.name : "YOU", 48, 128, TEAL, 0);

    // You, as the deck draws you, as big as fits between the slots.
    int aw = 0, ah = 0;
    SDL_Texture* art = figure_art(r, &aw, &ah);
    if (art && aw > 0 && ah > 0) {
        float scale = 440.0f / (float)ah;
        if (aw * scale > 200.0f) scale = 200.0f / (float)aw;
        SDL_FRect dst = { 318 - aw * scale / 2, 640 - ah * scale, aw * scale, ah * scale };
        SDL_RenderCopyF(r, art, NULL, &dst);
    }
    for (int s = 0; s < SLOT_COUNT; s++) draw_slot(r, s);

    // What it adds up to.
    char line[96];
    int y = 680;
    snprintf(line, sizeof(line), "Protection %d (%d%% off)    Move %d", gear_protection(),
             (int)(armor_cut(gear_protection()) * 100.0f + 0.5f), gear_move_range());
    draw_text(r, font, line, 48, y, WHITE, 0);
    y += 40;
    snprintf(line, sizeof(line), "Health %d/%d   Psi %d   Fatigue %d", world.player.health, stat_health_max(),
             stat_psi_max(), stat_fatigue_max());
    draw_text(r, small, line, 48, y, DIM, 0);
    y += 44;

    // Weight against what you can carry, the bar turning as you go over.
    float load = gear_load(), cap = gear_capacity();
    int over = gear_overloaded();
    SDL_Color bar = over == 2 ? RED : over == 1 ? AMBER : (SDL_Color){ 120, 240, 220, 255 };   // the bar stays teal
    snprintf(line, sizeof(line), "Carrying %.1f / %.0f kg", load, cap);
    draw_text(r, small, line, 48, y, bar, 0);
    y += 28;
    skin_bar(r, (SDL_Rect){ 48, y, 540, 22 }, cap > 0 ? load / cap : 0.0f, bar);
    y += 34;
    if (over) draw_text(r, small, over == 2 ? "Far too heavy: you can barely move in a fight."
                                            : "Overloaded: a step slower in a fight.", 48, y, bar, 0);
    y += 40;
    snprintf(line, sizeof(line), "%d cr", credits_get());
    skin_icon(r, ICON_CREDITS, 48, y, 26, GOLD);
    draw_text(r, font, line, 84, y, GOLD, 0);
}

static void draw_tabs(SDL_Renderer* r) {
    TTF_Font* f = font_sized(18);
    for (int t = 0; t < TAB_COUNT; t++) {
        SDL_Rect box = tab_rect(t);
        int on = (Tab)t == tab;
        skin_panel(r, box, SKIN_CARD, on ? 245 : 140);
        if (on && focus == FOCUS_TABS) skin_chosen_edge(r, box);
        text_centered(r, f, TAB_NAMES[t], box.x + box.w / 2, box.y + 18, on ? TEAL : DIM);
        tap_item(box, t);
    }
}

static void draw_grid(SDL_Renderer* r) {
    TTF_Font* small = font_sized(16);
    SDL_Rect area = { GRID_X - 16, GRID_Y - 16, GRID_COLS * (CELL + CELL_GAP) + 22, GRID_ROWS * (CELL + CELL_GAP) + 22 };
    skin_panel(r, area, SKIN_CARD, 170);
    if (!entry_count) {
        draw_text(r, font_sized(20), "Nothing here.", GRID_X + 10, GRID_Y + 20, DIM, 0);
        return;
    }
    for (int i = scroll_row * GRID_COLS; i < entry_count && i < (scroll_row + GRID_ROWS) * GRID_COLS; i++) {
        const Entry* e = &entries[i];
        SDL_Rect box = cell_rect(i);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, 10, 22, 30, 220);
        SDL_RenderFillRect(r, &box);
        SDL_Color c = entry_color(e);
        // A thin edge in the grade's colour; gold and thicker for what is in use.
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 110);
        SDL_RenderDrawRect(r, &box);
        if (e->equipped) {
            SDL_SetRenderDrawColor(r, GOLD.r, GOLD.g, GOLD.b, 255);
            for (int k = 0; k < 3; k++) {
                SDL_Rect in = { box.x + k, box.y + k, box.w - 2 * k, box.h - 2 * k };
                SDL_RenderDrawRect(r, &in);
            }
        }
        int icon = CELL * 68 / 104;   // 68 in a whole-width cell
        skin_icon(r, e->icon, box.x + (CELL - icon) / 2, box.y + CELL * 14 / 104, icon, c);
        if (e->count > 1) {
            char n[12];
            snprintf(n, sizeof(n), "%d", e->count);
            draw_text(r, small, n, box.x + box.w - 8 - ui_text_width(small, n), box.y + box.h - 24, WHITE, 0);
        }
        if (focus == FOCUS_GRID && i == cell) skin_chosen_edge(r, box);
        tap_item(box, TAP_CELLS + i);
    }
    // More above or below.
    if (scroll_row > 0) text_centered(r, small, "more above", GRID_X + area.w / 2 - 16, GRID_Y - 14, DIM);
    if ((scroll_row + GRID_ROWS) * GRID_COLS < entry_count)
        text_centered(r, small, "more below", GRID_X + area.w / 2 - 16, area.y + area.h - 22, DIM);
}

// The box about whatever the cursor is on, beside it.
static void draw_tooltip(SDL_Renderer* r) {
    if (focus != FOCUS_GRID || cell >= entry_count) return;
    TTF_Font* title = font_sized(22);
    TTF_Font* body = font_sized(18);
    char lines[8][112];
    SDL_Color colors[8];
    int n = describe(&entries[cell], lines, colors);
    int w = 0;
    for (int i = 0; i < n; i++) {
        int lw = ui_text_width(i ? body : title, lines[i]);
        if (lw > w) w = lw;
    }
    w += 36;
    int h = 24 + TTF_FontHeight(title) + 10 + (n - 1) * (TTF_FontHeight(body) + 6) + 14;
    SDL_Rect at = cell_rect(cell);
    int x = at.x + at.w + 12, y = at.y;
    if (x + w > VIEW_WIDTH - 12) x = at.x - w - 12;
    if (y + h > VIEW_HEIGHT - 60) y = VIEW_HEIGHT - 60 - h;
    SDL_Rect box = { x, y, w, h };
    skin_panel(r, box, SKIN_CARD, 250);
    int ty = y + 14;
    draw_text(r, title, lines[0], x + 18, ty, colors[0], 0);
    ty += TTF_FontHeight(title) + 10;
    for (int i = 1; i < n; i++) {
        draw_text(r, body, lines[i], x + 18, ty, colors[i], 0);
        ty += TTF_FontHeight(body) + 6;
    }
}

void inventory_draw(SDL_Renderer* r, TTF_Font* font) {
    build();
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 4, 10, 14, 235);
    SDL_RenderFillRect(r, NULL);
    retro_veil(r);
    draw_text(r, font, "INVENTORY", 40, 40, TEAL, 0);

    int index = focus == FOCUS_TABS ? (int)tab : focus == FOCUS_SLOTS ? TAP_SLOTS + slot : TAP_CELLS + cell;
    tap_group(index, TAP_FREE, 1, 1);
    int narrow = ui_narrow();
    if (!narrow || focus == FOCUS_SLOTS) {
        draw_doll(r, font);
        for (int s = 0; s < SLOT_COUNT; s++) tap_item(slot_rect(s), TAP_SLOTS + s);
    }
    if (!narrow || focus != FOCUS_SLOTS) {
        draw_tabs(r);
        draw_grid(r);
        draw_tooltip(r);
    }
    if (narrow && focus != FOCUS_SLOTS) {
        // The figure's page has the weight and the purse: here, a line of them.
        char line[96];
        TTF_Font* small = font_sized(18) ? font_sized(18) : font;
        snprintf(line, sizeof(line), "Carrying %.1f / %.0f kg    %d cr", gear_load(), gear_capacity(), credits_get());
        draw_text(r, small, line, VIEW_WIDTH - 40 - ui_text_width(small, line), 46, gear_overloaded() ? AMBER : DIM, 0);
    }

    const char* hint = focus == FOCUS_TABS  ? "Left/Right  change tab      Down  items      Esc  back"
                     : focus == FOCUS_SLOTS ? "Enter  take it off      Right  items      Esc  back"
                     : narrow ? "Enter  use / put on    Up  tabs    Left  what you have on    Esc  back"
                     : "Enter  use / take up / put on      Up  tabs      Left  what you have on      Esc  back";
    draw_text(r, font_sized(18), hint, 40, VIEW_HEIGHT - 56, DIM, 0);
}

/* Split screen: one player's inventory screen: its list, tab, cursor and message (session.h). */
SESSION_STATE(inventory,
    SESSION_VAR(entries) SESSION_VAR(entry_count) SESSION_VAR(tab) SESSION_VAR(focus)
    SESSION_VAR(slot) SESSION_VAR(cell) SESSION_VAR(scroll_row) SESSION_VAR(message)
    SESSION_VAR(has_message) SESSION_VAR(camp_asked))
