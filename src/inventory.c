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
#include "ui.h"

#include <stdio.h>
#include <string.h>

typedef enum { ROW_HEAD, ROW_LOOK, ROW_WEAPON, ROW_ARMOR, ROW_JEWEL, ROW_FOOD, ROW_ARTIFACT, ROW_PARCEL, ROW_STORY } RowKind;

#define ROWS_MAX 96
typedef struct { RowKind kind; int id; Icon icon; char label[112]; } Row;
static Row rows[ROWS_MAX];
static int row_count = 0;
static int selected = 1;
static char message[160];
static int has_message = 0;

static void say(const char* text) {
    snprintf(message, sizeof(message), "%s", text);
    has_message = 1;
}

const char* inventory_message(void) {
    if (!has_message) return NULL;
    has_message = 0;
    return message;
}

static Row* add(RowKind kind, int id, Icon icon) {
    if (row_count >= ROWS_MAX) return NULL;
    Row* r = &rows[row_count++];
    r->kind = kind; r->id = id; r->icon = icon; r->label[0] = '\0';
    return r;
}

static void head(const char* text) {
    Row* r = add(ROW_HEAD, -1, ICON_NONE);
    if (r) snprintf(r->label, sizeof(r->label), "%s", text);
}

static void build(void) {
    row_count = 0;
    Row* r = add(ROW_LOOK, -1, ICON_VEST);
    if (r) snprintf(r->label, sizeof(r->label), "Look yourself over (what you have on)");

    head("WEAPONS");
    for (int w = WEAPON_FISTS + 1; w < WEAPON_COUNT; w++) {
        if (!gear_owns_weapon((Weapon)w) || !(r = add(ROW_WEAPON, w, icon_for_weapon(w)))) continue;
        const WeaponDef* d = weapon_def((Weapon)w);
        char stat[16];
        snprintf(stat, sizeof(stat), "%d-%d dmg", d->damage_min, d->damage_max);
        snprintf(r->label, sizeof(r->label), "%-28s %-10s %s", d->name, stat, gear_weapon() == (Weapon)w ? "in hand" : "");
    }
    head("ARMOR");
    int any = 0;
    for (int a = ARMOR_NONE + 1; a < ARMOR_COUNT; a++) {
        if (!gear_owns_armor((Armor)a) || !(r = add(ROW_ARMOR, a, icon_for_armor(a)))) continue;
        const ArmorDef* d = armor_def((Armor)a);
        char stat[16];
        snprintf(stat, sizeof(stat), "-%d a hit", d->protection);
        snprintf(r->label, sizeof(r->label), "%-28s %-10s %s", d->name, stat, gear_armor() == (Armor)a ? "worn" : "");
        any = 1;
    }
    if (!any) row_count--;   // no heading over nothing
    any = 0;
    head("JEWELRY");
    for (int j = 0; j < JEWEL_COUNT; j++) {
        if (!gear_owns_jewel((Jewel)j) || !(r = add(ROW_JEWEL, j, icon_for_jewel(j)))) continue;
        snprintf(r->label, sizeof(r->label), "%-28s %-10s %s", jewel_def((Jewel)j)->name, "",
                 gear_wearing_jewel((Jewel)j) ? "worn" : "");
        any = 1;
    }
    if (!any) row_count--;
    any = 0;
    head("FOOD AND DRINK");
    for (int f = 0; f < FOOD_COUNT; f++) {
        int n = food_carried((Food)f);
        if (n <= 0 || !(r = add(ROW_FOOD, f, food_def((Food)f)->drink ? ICON_POTION : ICON_DISH))) continue;
        char stat[16];
        snprintf(stat, sizeof(stat), "x%d", n);
        snprintf(r->label, sizeof(r->label), "%-28s %s", food_def((Food)f)->name, stat);
        any = 1;
    }
    if (!any) row_count--;
    any = 0;
    head("ARTIFACTS");
    int held[ARTIFACT_COUNT];
    int n = artifact_carried(held, ARTIFACT_COUNT);
    for (int i = 0; i < n; i++) {
        if (artifact_is_gear(held[i]) || !(r = add(ROW_ARTIFACT, held[i], icon_for_artifact(held[i])))) continue;
        snprintf(r->label, sizeof(r->label), "%s", artifact_def(held[i])->name);
        any = 1;
    }
    if (!any) row_count--;
    any = 0;
    head("CARRYING FOR SOMEONE");
    for (int j = 0; j < job_count(); j++) {
        const Job* job = job_get(j);
        int carrying = (job->kind == JOB_DELIVER && job->state == JOB_ACTIVE) ||
                       (job->kind == JOB_FETCH && job->state == JOB_READY);
        if (!carrying || !(r = add(ROW_PARCEL, j, ICON_BAG))) continue;
        const Person* to = people_get(job->kind == JOB_DELIVER ? job->other : job->giver);
        char item[40];
        snprintf(item, sizeof(item), "%s", job->item);
        if (item[0] >= 'a' && item[0] <= 'z') item[0] = (char)(item[0] - 'a' + 'A');
        if (job->twist == TWIST_NIGHT_DROP) snprintf(r->label, sizeof(r->label), "%-28s %-10s for the drop", item, "");
        else snprintf(r->label, sizeof(r->label), "%-28s %-10s for %s", item, "", to ? to->name : "someone");
        any = 1;
    }
    // And for a written quest (story.h).
    char what[6][40], whom[6][32];
    int k = story_carrying(what, whom, 6);
    for (int i = 0; i < k; i++) {
        if (!(r = add(ROW_STORY, i, ICON_BAG))) continue;
        snprintf(r->label, sizeof(r->label), "%-28.39s %-10s for %.31s", what[i], "", whom[i]);
        any = 1;
    }
    if (!any) row_count--;
}

// The line about the chosen row, over the list.
static void describe(const Row* r, char* out, int size) {
    out[0] = '\0';
    if (!r) return;
    switch (r->kind) {
        case ROW_LOOK:
            snprintf(out, (size_t)size, "You, in outline: the weapon in your hand, your armor, your jewelry.");
            break;
        case ROW_WEAPON: {
            const WeaponDef* d = weapon_def((Weapon)r->id);
            snprintf(out, (size_t)size, "%s: %d to %d damage, reach %d. Uses %s.%s", d->name, d->damage_min,
                     d->damage_max, d->range, skill_name(d->skill), d->knocks_out ? " Knocks out rather than kills." : "");
            break;
        }
        case ROW_ARMOR: {
            const ArmorDef* d = armor_def((Armor)r->id);
            snprintf(out, (size_t)size, "%s: takes %d off every hit. %s armor.", d->name, d->protection,
                     d->heavy ? "Heavy" : "Light");
            break;
        }
        case ROW_JEWEL: {
            char gifts[96];
            gear_jewel_describe((Jewel)r->id, gifts, sizeof(gifts));
            snprintf(out, (size_t)size, "%s: %s Two can be worn at once.", jewel_def((Jewel)r->id)->name, gifts);
            break;
        }
        case ROW_FOOD: {
            char effect[96];
            food_effect_text((Food)r->id, effect, sizeof(effect));
            snprintf(out, (size_t)size, "%s: %s Eat or drink it in a fight, from Items.", food_def((Food)r->id)->name, effect);
            break;
        }
        case ROW_ARTIFACT: {
            const ArtifactDef* d = artifact_def(r->id);
            snprintf(out, (size_t)size, "%s. %s", d->name, d->about);
            break;
        }
        case ROW_PARCEL: {
            char next[160];
            job_next_step(r->id, next, sizeof(next));
            snprintf(out, (size_t)size, "Not yours. %s", next);
            break;
        }
        case ROW_STORY:
            snprintf(out, (size_t)size, "Not yours. The journal's tasks say where it goes.");
            break;
        default: break;
    }
}

void inventory_open(void) {
    build();
    selected = row_count > 1 ? 2 : 0;   // the first thing you hold
    while (selected < row_count && rows[selected].kind == ROW_HEAD) selected++;
    if (selected >= row_count) selected = 0;
}

static void step(int dir) {
    for (int k = 0; k < row_count; k++) {
        selected = (selected + dir + row_count) % row_count;
        if (rows[selected].kind != ROW_HEAD) return;
    }
}

int inventory_update(const InputState* input, int* changed, int* look) {
    *changed = 0;
    *look = 0;
    build();
    if (selected >= row_count) selected = row_count - 1;
    if (input->menu_cancel) return 0;
    if (input->menu_up)   step(-1);
    if (input->menu_down) step(1);
    if (!input->menu_confirm) return 1;

    const Row* r = &rows[selected];
    char line[160];
    switch (r->kind) {
        case ROW_LOOK:
            *look = 1;
            break;
        case ROW_WEAPON:
            if (gear_weapon() == (Weapon)r->id) {
                gear_equip_weapon(WEAPON_FISTS);
                snprintf(line, sizeof(line), "You put away the %s.", weapon_def((Weapon)r->id)->name);
            } else {
                gear_equip_weapon((Weapon)r->id);
                snprintf(line, sizeof(line), "You take up the %s.", weapon_def((Weapon)r->id)->name);
            }
            say(line);
            *changed = 1;
            break;
        case ROW_ARMOR:
            if (gear_armor() == (Armor)r->id) {
                gear_equip_armor(ARMOR_NONE);
                snprintf(line, sizeof(line), "You take off the %s.", armor_def((Armor)r->id)->name);
            } else {
                gear_equip_armor((Armor)r->id);
                snprintf(line, sizeof(line), "You put on the %s.", armor_def((Armor)r->id)->name);
            }
            say(line);
            *changed = 1;
            break;
        case ROW_JEWEL: {
            int was = gear_wearing_jewel((Jewel)r->id);
            Jewel off = gear_toggle_jewel((Jewel)r->id);
            if (was) snprintf(line, sizeof(line), "You take off the %s.", jewel_def((Jewel)r->id)->name);
            else if (off < JEWEL_COUNT && off != (Jewel)r->id)
                snprintf(line, sizeof(line), "You put on the %s, and take off the %s.", jewel_def((Jewel)r->id)->name,
                         jewel_def(off)->name);
            else snprintf(line, sizeof(line), "You put on the %s.", jewel_def((Jewel)r->id)->name);
            say(line);
            *changed = 1;
            break;
        }
        case ROW_FOOD:
            say("Save it for a fight: Items, when it's your turn.");
            break;
        default:
            break;
    }
    return 1;
}

void inventory_draw(SDL_Renderer* r, TTF_Font* font) {
    build();
    if (selected >= row_count) selected = row_count - 1;
    const char* lines[ROWS_MAX];
    Icon icons[ROWS_MAX];
    for (int i = 0; i < row_count; i++) { lines[i] = rows[i].label; icons[i] = rows[i].icon; }
    char title[64], about[240], wrapped[2][130];
    snprintf(title, sizeof(title), "INVENTORY   %d cr", credits_get());
    describe(&rows[selected], about, sizeof(about));
    // Two lines at most, broken at a space.
    int n = 0;
    const char* p = about;
    while (*p && n < 2) {
        int len = (int)strlen(p), cut = len;
        if (len > 100) { cut = 100; while (cut > 0 && p[cut] != ' ') cut--; if (cut == 0) cut = 100; }
        snprintf(wrapped[n++], sizeof(wrapped[0]), "%.*s", cut, p);
        p += cut;
        while (*p == ' ') p++;
    }
    const char* intro[2] = { wrapped[0], wrapped[1] };
    draw_list_screen_icons(r, font, title, intro, n, lines, icons, row_count, selected,
                           "Enter  take up / put on / take off      Esc  back");
}
