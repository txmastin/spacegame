#ifndef FOOD_H
#define FOOD_H

/* Food and drink: bought at a bar, carried, and eaten or
   drunk in a fight (the Items order) to get back health, fatigue or psi.
   Each bar keeps its own menu. No graphics here. */

typedef enum {
    FOOD_WATER,
    FOOD_COFFEE,
    FOOD_RATION_BAR,
    FOOD_NOODLES,
    FOOD_STEW,
    FOOD_STOUT,
    FOOD_PROTEIN_GEL,
    FOOD_GIN,
    FOOD_TEA,
    FOOD_TONIC,
    FOOD_EEL,
    FOOD_CORDIAL,
    FOOD_COUNT
} Food;

#define FOOD_CARRY_MAX 9   // of any one thing

typedef struct {
    const char* name;
    int         drink;          // a drink rather than food (its icon)
    int         price;
    int         health, fatigue, psi;
    const char* blurb;
} FoodDef;

const FoodDef* food_def(Food f);

// What the bar in this district serves, in menu order. Returns how many.
int food_menu(int district, Food out[], int max);
// The bar's name.
const char* food_bar_name(int district);
// Whether it never closes: its keeper works through the night.
int food_bar_all_night(int district);

int  food_carried(Food f);
int  food_carried_total(void);
// Pays and pockets one. 1 on success; 0 if too poor or full of it.
int  food_buy(Food f);
// Takes one out of your pockets. 1 if you had one.
int  food_take(Food f);
void food_give(Food f);          // for the dev give screen

// "+10 health +4 fatigue"
void food_effect_text(Food f, char* out, int size);

#endif
