#include "food.h"
#include "credits.h"
#include "geo.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

static const FoodDef FOODS[FOOD_COUNT] = {
    //                    name                  drink  cr  hp fat psi
    [FOOD_WATER]       = { "Filtered water",     1,  20,  0,  4,  0, "Tastes of the pipes." },
    [FOOD_COFFEE]      = { "Black coffee",       1,  40,  0,  9,  0, "Keeps you on your feet." },
    [FOOD_RATION_BAR]  = { "Ration bar",         0,  40,  6,  0,  0, "Dense, dry, filling." },
    [FOOD_NOODLES]     = { "Noodle cup",         0,  60, 10,  0,  0, "Hot, salty, quick." },
    [FOOD_STEW]        = { "Spiced stew",        0, 100, 14,  4,  0, "Whatever's in it, it works." },
    [FOOD_STOUT]       = { "Ore-dust stout",     1,  70,  6,  6,  0, "Black, thick, faintly gritty." },
    [FOOD_PROTEIN_GEL] = { "Helion protein gel", 0,  80, 12,  0,  0, "Mint, allegedly." },
    [FOOD_GIN]         = { "Synth gin",          1,  60,  0,  0,  7, "Clears the head, somehow." },
    [FOOD_TEA]         = { "Lantern tea",        1,  80,  0,  2, 10, "The Order's own. Calming." },
    [FOOD_TONIC]       = { "Stim tonic",         1,  90,  0, 15,  0, "Your heart will thank you later." },
    [FOOD_EEL]         = { "Fried void-eel",     0, 140, 18,  0,  0, "Don't ask where they catch it." },
    [FOOD_CORDIAL]     = { "Black cordial",      1, 250, 10, 10, 10, "No label. Works on everything." },
};

/* Each bar by its district's name: what it's called and what it pours. */
static const struct {
    const char* district;
    const char* bar;
    Food        menu[6];
    int         count;
    int         all_night;   // the keeper never goes home
} BARS[] = {
    { "The Hub",      "The Docking Clamp",
      { FOOD_WATER, FOOD_COFFEE, FOOD_RATION_BAR, FOOD_NOODLES, FOOD_GIN }, 5, 0 },
    { "Foundry Row",  "The Slag Heap",
      { FOOD_WATER, FOOD_STOUT, FOOD_STEW, FOOD_TONIC }, 4, 0 },
    { "Far Reach",    "Nobody's",
      { FOOD_GIN, FOOD_TONIC, FOOD_CORDIAL, FOOD_RATION_BAR }, 4, 1 },
    { "Exchange",     "The Ticker",
      { FOOD_COFFEE, FOOD_PROTEIN_GEL, FOOD_NOODLES, FOOD_GIN }, 4, 0 },
    { "Old Spire",    "The Quiet Cup",
      { FOOD_WATER, FOOD_TEA, FOOD_STEW, FOOD_RATION_BAR }, 4, 0 },
    { "Lantern Deck", "The Burnt Fuse",
      { FOOD_COFFEE, FOOD_STOUT, FOOD_TONIC, FOOD_EEL, FOOD_NOODLES }, 5, 0 },
    { "Gate Ward",    "The Seal & Ribbon",
      { FOOD_WATER, FOOD_COFFEE, FOOD_STEW, FOOD_TEA }, 4, 0 },
    { "Drift End",    "The Last Light",
      { FOOD_GIN, FOOD_EEL, FOOD_CORDIAL, FOOD_WATER }, 4, 0 },
};
#define BAR_COUNT ((int)(sizeof(BARS) / sizeof(BARS[0])))

typedef char food_fits[FOOD_COUNT <= (int)sizeof(world.player.food) ? 1 : -1];

const FoodDef* food_def(Food f) {
    if (f < 0 || f >= FOOD_COUNT) f = FOOD_WATER;
    return &FOODS[f];
}

static int bar_of(int district) {
    if (district < 0 || district >= GEO_DISTRICT_COUNT) return -1;
    const char* name = geo_district(district)->name;
    for (int b = 0; b < BAR_COUNT; b++)
        if (!strcmp(BARS[b].district, name)) return b;
    return -1;
}

int food_menu(int district, Food out[], int max) {
    int b = bar_of(district);
    if (b < 0) {
        // A bar nobody wrote a menu for: the basics.
        static const Food BASICS[] = { FOOD_WATER, FOOD_COFFEE, FOOD_RATION_BAR };
        int n = 0;
        for (int i = 0; i < 3 && n < max; i++) out[n++] = BASICS[i];
        return n;
    }
    int n = 0;
    for (int i = 0; i < BARS[b].count && n < max; i++) out[n++] = BARS[b].menu[i];
    return n;
}

int food_bar_all_night(int district) {
    int b = bar_of(district);
    return b >= 0 && BARS[b].all_night;
}

const char* food_bar_name(int district) {
    int b = bar_of(district);
    return b >= 0 ? BARS[b].bar : "The bar";
}

int food_carried(Food f) {
    return (f >= 0 && f < FOOD_COUNT) ? world.player.food[f] : 0;
}

int food_carried_total(void) {
    int n = 0;
    for (int f = 0; f < FOOD_COUNT; f++) n += world.player.food[f];
    return n;
}

int food_buy(Food f) {
    if (f < 0 || f >= FOOD_COUNT || world.player.food[f] >= FOOD_CARRY_MAX) return 0;
    if (!credits_spend(food_def(f)->price)) return 0;
    world.player.food[f]++;
    return 1;
}

int food_take(Food f) {
    if (f < 0 || f >= FOOD_COUNT || world.player.food[f] == 0) return 0;
    world.player.food[f]--;
    return 1;
}

void food_give(Food f) {
    if (f >= 0 && f < FOOD_COUNT) world.player.food[f] = FOOD_CARRY_MAX;
}

void food_effect_text(Food f, char* out, int size) {
    const FoodDef* d = food_def(f);
    int n = 0;
    out[0] = '\0';
    if (d->health)  n += snprintf(out + n, (size_t)(size - n), "%s+%d health", n ? " " : "", d->health);
    if (d->fatigue && n < size) n += snprintf(out + n, (size_t)(size - n), "%s+%d fatigue", n ? " " : "", d->fatigue);
    if (d->psi && n < size)     snprintf(out + n, (size_t)(size - n), "%s+%d psi", n ? " " : "", d->psi);
}
