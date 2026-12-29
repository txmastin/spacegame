#ifndef DAMAGE_H
#define DAMAGE_H

#include <SDL.h>

/* Two kinds of harm. Energy (plasma, ion, waves, arcs, beams) tears through a
   shield and does less once it reaches the hull; ballistic (rounds, rails,
   rockets, bombs) glances off a shield and bites into a hull. */
typedef enum { DAMAGE_BALLISTIC, DAMAGE_ENERGY } DamageKind;

#define DAMAGE_ENERGY_VS_SHIELD    1.5f
#define DAMAGE_ENERGY_VS_HULL      0.75f
#define DAMAGE_BALLISTIC_VS_SHIELD 0.6f
#define DAMAGE_BALLISTIC_VS_HULL   1.25f

/* A hit of `amount` against a shield then a hull. What gets through a shield
   carries on to the hull as what was left of the hit. Returns 1 if the shield
   took any of it (for the ripple). */
int damage_take(int* shield, int* hull, int amount, DamageKind kind);

/* An NPC's shield coming back: after NPC_SHIELD_DELAY_MS without a hit, a
   point every NPC_SHIELD_REGEN_MS. `hit_at` is when it last took a hit. */
#define NPC_SHIELD_DELAY_MS 4000
#define NPC_SHIELD_REGEN_MS 200
void damage_regen(int* shield, int max_shield, Uint32 hit_at, Uint32* tick_at, Uint32 now);

#endif // DAMAGE_H
