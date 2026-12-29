#ifndef VIEW3D_H
#define VIEW3D_H

#include <SDL2/SDL.h>
#include "entity.h"
#include "fragment.h"
#include "rover.h"
#include "npc.h"

/* The cockpit camera's view of space (camera.h): the world seen in
   perspective from the pilot's seat. Each object is drawn by its own
   ordinary 2D code into a cell of an offscreen atlas, then the cells are set
   out on screen far to near, each scaled by its depth and faded with distance:
   sprites standing up to face the camera. The stars are directions, so flying
   never brings them closer; dust drifts by close up, for the sense of motion. */
typedef struct {
    const PlayerShip* player;
    Asteroid*         asteroids;   int asteroid_count;
    const Enemy*      enemies;     int enemy_count;
    const NpcMiner*   miners;      int miner_count;
    const Fragment*   fragments;   int fragment_count;
    const Rover*      rovers;      int rover_count, rovers_active;
    const Projectile* projectiles; int projectile_count;
    int               mining_beam;   // the mining beam is to show this frame
    int               boosting;
    // Split screen: the other players' ships out there, and each one's look
    // (ship.h SHIP_LOOK, -1 for none).
    const PlayerShip* const* others; const int* other_looks; int other_count;
} View3dScene;

void view3d_draw_world(SDL_Renderer* renderer, const View3dScene* scene);
/* Draw the world into `target` (NULL: the window), at `scale` of the screen's
   coordinates -- 1/3 into a third-size texture, for a coarse pixel grid. */
void view3d_set_output(SDL_Texture* target, float scale);
void view3d_shutdown(void);

#endif // VIEW3D_H
