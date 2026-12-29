#include "session.h"
#include "loot.h"
#include "foe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static BagItem pile[LOOT_MAX];
static int pile_count = 0;

void loot_clear(void) { pile_count = 0; }
const BagItem* loot_item(int i) { return (i >= 0 && i < pile_count) ? &pile[i] : NULL; }

// Into the bag; 0 if it had no room for another kind of thing.
int loot_take(int i) {
    if (i < 0 || i >= pile_count) return 0;
    if (!bag_add(pile[i].kind, pile[i].type, (Grade)pile[i].grade, pile[i].count)) return 0;
    for (int k = i; k + 1 < pile_count; k++) pile[k] = pile[k + 1];
    pile_count--;
    return 1;
}
int  loot_count(void) { return pile_count; }

static void put(int kind, int type, Grade g, int n) {
    if (kind == BAG_SALVAGE) g = GRADE_STANDARD;
    for (int i = 0; i < pile_count; i++)
        if (pile[i].kind == kind && pile[i].type == type && pile[i].grade == g) {
            int c = pile[i].count + n;
            pile[i].count = (unsigned char)(c > 255 ? 255 : c);
            return;
        }
    if (pile_count >= LOOT_MAX) return;
    pile[pile_count++] = (BagItem){ (unsigned char)kind, (unsigned char)type, (unsigned char)g, (unsigned char)n };
}

static int chance(int percent) { return rand() % 100 < percent; }

void loot_from_foe(int index) {
    const Foe* foe = foe_get(index);
    if (!foe) return;
    FoeKind kind = (FoeKind)foe->kind;
    const FoeDef* d = foe_def(kind);
    if (kind == FOE_VERMIN) return;   // nothing worth carrying off a rat

    if (foe_is_robot(kind)) {
        // A machine comes apart: a piece or two of its own tier.
        int n = 1 + rand() % 2;
        for (int i = 0; i < n; i++) put(BAG_SALVAGE, salvage_roll(d->tier), GRADE_STANDARD, 1);
        return;
    }
    // A person: what they fought with, and in, sometimes; a bit of tech, sometimes.
    Weapon w; Grade wg; Armor a; Grade ag;
    foe_gear(index, &w, &wg, &a, &ag);
    int weapon_odds = d->tier >= 4 ? 70 : d->tier >= 3 ? 50 : 40;
    int armor_odds  = d->tier >= 4 ? 50 : d->tier >= 3 ? 35 : 25;
    if (!weapon_def(w)->artifact && weapon_def(w)->price > 0 && chance(weapon_odds)) put(BAG_WEAPON, w, wg, 1);
    if (a != ARMOR_NONE && !armor_def(a)->artifact && chance(armor_odds)) put(BAG_ARMOR, a, ag, 1);
    if (chance(20 + d->tier * 10)) put(BAG_SALVAGE, salvage_roll(d->tier), GRADE_STANDARD, 1);
}

/* Split screen: each player's spoils from their last fight (session.h). */
SESSION_STATE(loot, SESSION_VAR(pile) SESSION_VAR(pile_count))
