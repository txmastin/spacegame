#include "session.h"
#include "fabricator.h"
#include "ship.h"
#include "cargo.h"

#define FAB_MAX_LEVEL 3

// Seconds between smelts, and rounds produced per iron unit, by mark.
static const Uint32 FAB_INTERVAL_MS[FAB_MAX_LEVEL + 1] = { 0, 2000, 1100, 800 };
static const int    FAB_ROUNDS[FAB_MAX_LEVEL + 1]      = { 0,    3,    5,   7 };

static Uint32 last_smelt = 0;

void fabricator_reset(void) {
    last_smelt = 0;
}

void fabricator_update(Uint32 now) {
    int level = ship_fabricator_level();
    if (level <= 0) return;
    if (level > FAB_MAX_LEVEL) level = FAB_MAX_LEVEL;

    if (now - last_smelt < FAB_INTERVAL_MS[level]) return;
    last_smelt = now;

    if (ship_ammo() >= ship_ammo_capacity()) return;
    // Raw iron first: it is smelting anyway. Refined will do.
    if (cargo_take_raw(ORE_IRON, 1) < 1 && cargo_take(ORE_IRON, 1) < 1) return;

    ship_add_ammo(FAB_ROUNDS[level]);
}

/* Split screen: one player's ship's fabricator clock (session.h). */
SESSION_STATE(fabricator,
    SESSION_VAR(last_smelt))
