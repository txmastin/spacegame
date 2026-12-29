#include "damage.h"

#include <math.h>

int damage_take(int* shield, int* hull, int amount, DamageKind kind) {
    if (amount <= 0) return 0;
    float vs_shield = kind == DAMAGE_ENERGY ? DAMAGE_ENERGY_VS_SHIELD : DAMAGE_BALLISTIC_VS_SHIELD;
    float vs_hull   = kind == DAMAGE_ENERGY ? DAMAGE_ENERGY_VS_HULL   : DAMAGE_BALLISTIC_VS_HULL;
    float left = (float)amount;   // of the hit, in its own terms
    int took = 0;
    if (*shield > 0) {
        took = 1;
        float bite = left * vs_shield;
        if (bite <= (float)*shield) {
            *shield -= (int)ceilf(bite);
            if (*shield < 0) *shield = 0;
            return took;
        }
        left -= (float)*shield / vs_shield;   // what the shield soaked, in the hit's terms
        *shield = 0;
    }
    int bite = (int)lroundf(left * vs_hull);
    if (bite < 1) bite = 1;
    *hull -= bite;
    return took;
}

void damage_regen(int* shield, int max_shield, Uint32 hit_at, Uint32* tick_at, Uint32 now) {
    if (*shield >= max_shield) { *shield = max_shield; return; }
    if (now - hit_at < NPC_SHIELD_DELAY_MS) return;
    if (now - *tick_at < NPC_SHIELD_REGEN_MS) return;
    *tick_at = now;
    (*shield)++;
}
