#pragma once
#include <SDL2/SDL.h>
#include <SDL_ttf.h>
#include "entity.h"
#include "input.h"

// What the space mode is asking the main loop to do after a frame.
typedef enum {
    SPACE_ACTION_NONE,
    SPACE_ACTION_REDOCK,   // fly home and hand in finished contracts
    SPACE_ACTION_EXIT,     // quit the game
    SPACE_ACTION_LAND,     // down onto a hollow asteroid (cave.h)
    SPACE_ACTION_ABOARD    // up from the helm, to walk about inside the ship (a passenger: from their seat)
} SpaceAction;

void init_space_mode(PlayerShip* player);
void start_space_mode(void);
SpaceAction update_space_mode(PlayerShip* player, const InputState* input);
// The frame as update_space_mode left it. Can be drawn more than once a frame.
void draw_space_mode(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font);
int space_mode_is_paused(void);
// A hostile ship is close, or was a moment ago: there's a fight on (for the music).
int space_mode_in_combat(void);
/* Past two in the morning at the helm (rest.h): 1 when it's time for bed,
   the ship stopped -- up from the helm (SPACE_ACTION_ABOARD), and the
   station side puts you in the bunk. Only for whoever flies their own ship. */
int space_mode_rest(PlayerShip* player);
// 1 once if that ABOARD is bedtime's: the helm let go with the throttle off.
int space_mode_take_bedtime(void);
// The scene with your ship gone, while it finishes blowing up.
void space_mode_draw_wreck(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font);

// Shows "Recovered: <name>" for a few seconds. -1 does nothing.
void space_mode_artifact_recovered(int artifact);


/* Split screen (field.h): everything out there besides each ship, updated
   once a frame after every ship's update_space_mode, for every ship still
   flying; `who` is each one's player. The field stays while anyone flies:
   drop it once the last ship is in, and the next launch makes a new one. */
void space_mode_update_field(PlayerShip* const ships[], const int who[], int n);
void space_mode_drop_field(void);
int  space_mode_field_live(void);

/* Split screen: a passenger aboard the other player's ship -- their own
   pause menu, and drawn over the pilot's view (pilot: whose ship). */
SpaceAction update_space_passenger(const InputState* input);
/* The remote turret's own view, for its gunner, out down `dir` (main.c,
   in the pilot's session); passenger_gunner: the passenger about to be
   drawn is at it (no "aboard" line). */
void space_mode_draw_turret_view(const PlayerShip* player, SDL_Renderer* renderer, TTF_Font* font, Vec3 dir, Vec3 up, int k);   // turret k
void space_mode_passenger_gunner(int on);

/* Nobody at the helm (main.c: its pilot is walking about inside): the next
   update_space_mode flies it on its own. It keeps its momentum, Newtonian or
   not, unless a throttle lever had asked the flight computer for a speed,
   which it holds. Nothing is fired, docked or landed. */
void space_mode_set_unpiloted(int on);
void draw_space_passenger(SDL_Renderer* renderer, TTF_Font* font, int pilot);
// Player 1 asked, from the flight pause menu, for a second player to come
// aboard from a save slot (-1: no).
int  space_take_join_request(void);

/* Versus: no pirates or police, and players' shots hit each other.
   versus_place puts a ship at (x, y), still, nose along `angle`. */
void space_mode_set_versus(int on);
void space_mode_versus_place(PlayerShip* player, float x, float y, float angle);
void space_mode_clear_shots(void);/* Online (online.c): a guest's game mirrors the host's field. */
typedef struct {
    Asteroid* rocks;    int rock_count;
    Enemy* enemies;     int enemy_count;
    Projectile* shots;  int shot_count;
    Fragment* frags;    int frag_count;
    NpcMiner* npcs;     int npc_count;
} SpaceTables;
void space_mode_set_mirror(int on);
// On the host: the ship updated next is an online guest's (their game runs its finds).
void space_mode_flown_afar(int on);
void space_mode_tables(SpaceTables* t);
void space_mode_mirror_tick(PlayerShip* mine, PlayerShip* const others[], const int looks[], const int who[], int n);


// The passenger about to be drawn is at the helm, flying someone else's ship (main.c).
void space_mode_passenger_at_helm(int on);
