#ifndef DIFFICULTY_H
#define DIFFICULTY_H

#include <SDL2/SDL.h>

// Threat is a property of place, not of time played. The space around the port
// is quiet; the further out you fly the more pirates work the area -- and the
// richer the rock gets. Docking is therefore always a retreat to safety.

// Level 0 is home space: everything inside THREAT_SAFE_RADIUS plus one band.
// No pirate ever spawns there -- it is where the civilian miners work. Each
// level above is one more THREAT_DISTANCE_PER_LEVEL further out.
#define DIFFICULTY_MIN_LEVEL        0
#define DIFFICULTY_MAX_LEVEL       12
#define THREAT_SAFE_RADIUS     1200.0f
#define THREAT_DISTANCE_PER_LEVEL 5500.0f

void difficulty_init(void);

// Threat at an arbitrary range from the port. Pure: used for the player, and
// for deciding how rich a rock is where it sits.
int difficulty_level_at(float distance_from_station);

// The player's current range, refreshed each frame while flying.
void  difficulty_set_player_distance(float distance);
float difficulty_player_distance(void);
int   difficulty_level(void);

// How long between enemy spawns, and how many may be alive at once.
Uint32 difficulty_spawn_interval_ms(void);
int    difficulty_max_enemies(void);

// Share of the maximum asteroid field to keep populated, 0..1. Peaks in the
// mid belt and thins out both toward the port and into deep space.
float difficulty_asteroid_density_at(int level);
float difficulty_asteroid_density(void);

// Range still to cover before the next level. 0 once maxed.
float difficulty_distance_to_next_level(void);

#endif // DIFFICULTY_H
