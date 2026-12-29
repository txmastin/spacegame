#ifndef NPC_H
#define NPC_H

#include "entity.h"
#include "fragment.h"

#define NPC_MAX_MINERS     6
#define NPC_TARGET_MINERS  4    // how many work home space at once

void npc_reset(NpcMiner miners[], int count);

// Takes `damage` on a prospector. It either dies (returning 1) or breaks off
// and defends itself as a hostile ship in `enemies`. Either way it stops being
// a civilian, so a wounded prospector is never left drifting.
int npc_take_damage(NpcMiner* miner, int damage, int kind,
                    Enemy enemies[], int ecount);

// Scatters what a destroyed prospector was carrying. The `_at` form is for a
// prospector that had already turned hostile, and so is no longer an NpcMiner.
void npc_drop_loot(const NpcMiner* miner, Fragment fragments[], int fcount,
                   int threat_level, Uint32 now);
void npc_drop_loot_at(float x, float y, float z, float vx, float vy, float vz,
                      Fragment fragments[], int fcount, int threat_level, Uint32 now);

// Keeps the civilian fleet stocked while the player is in home space, drifts
// them between rocks, and lets them wander off once the player leaves.
void npc_update(NpcMiner miners[], int count,
                const Asteroid asteroids[], int acount,
                float focus_x, float focus_y, float focus_z, int threat_level, Uint32 now);

#endif // NPC_H
