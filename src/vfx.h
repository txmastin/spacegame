#ifndef VFX_H
#define VFX_H

#include <SDL2/SDL.h>

/* Effects that play for a moment where something happened: a muzzle flash, a
   hit, an explosion. Art from the PVFX Foundry pack (CC0), in
   assets/vfx/effects/<family>/<effect>/lit/grid/.

   Each effect lives on a layer, in that layer's own units: pixels of the
   world in space, tiles on a deck. Whoever draws the layer says where those
   units land on screen. */

typedef enum {
    VFX_MUZZLE,          // points along its angle
    VFX_BULLET_HIT,      // the shot travels along the angle into the point
    VFX_LASER_HIT,
    VFX_PLASMA_HIT,
    VFX_SHIELD_HIT,      // a dome facing along the angle
    VFX_HIT_SPARK,
    VFX_CLASH,
    VFX_METAL_CLANG,
    VFX_EXPLOSION,
    VFX_EXPLOSION_SMALL,
    VFX_MECH_EXPLOSION,
    VFX_ROCK_SHATTER,
    VFX_MINING_CHIP,
    VFX_GEM_PICKUP,
    VFX_COIN_PICKUP,
    VFX_PUNCH,
    VFX_DAGGER_SLASH,
    VFX_SPIN_SLASH,
    VFX_HAMMER,
    VFX_CLAW,
    VFX_QUICK_SLASH,
    VFX_ARC,             // electric arc along the angle
    VFX_SHOTGUN,         // a blast out along the angle
    VFX_DEATH_POOF,
    VFX_KNOCKOUT,
    VFX_CRIT,
    VFX_STUN_STARS,      // loops
    VFX_LEVEL_UP,
    VFX_ALERT,
    VFX_WARP,
    VFX_SHIELD_GAIN,
    // Psionics
    VFX_CAST_LIGHTNING,
    VFX_BOLT_LIGHTNING,    // flies along its angle (vfx_spawn_bolt)
    VFX_LIGHTNING_HIT,
    VFX_CAST_FIRE,
    VFX_BOLT_FIRE,
    VFX_FIRE_HIT,
    VFX_CAST_HOLY,
    VFX_HEAL,
    VFX_CAST_SHADOW,
    VFX_CURSE,
    VFX_AFRAID,            // loops
    VFX_CAST_ARCANE,
    VFX_AIR_BURST,         // a shove along its angle
    VFX_SLAM,
    VFX_FIZZLE,
    VFX_COUNT
} Vfx;

typedef enum { VFX_SPACE, VFX_DECK, VFX_LAYER_COUNT } VfxLayer;

/* Starts an effect at (x, y) in the layer's units. `angle` is in radians,
   clockwise from +x like every heading in the game; effects without a
   direction ignore it. `scale` multiplies the effect's usual size, and
   `delay_ms` holds it back, for a string of blasts. */
void vfx_spawn(VfxLayer layer, Vfx kind, float x, float y, float angle,
               float scale, Uint32 delay_ms);
void vfx_spawn_tinted(VfxLayer layer, Vfx kind, float x, float y, float angle,
                      float scale, Uint32 delay_ms, SDL_Color tint);
/* One that drifts as it plays, (vx, vy) units a second: a muzzle flash
   keeps up with the gun, a wreck's blast with the wreck. */
void vfx_spawn_moving(VfxLayer layer, Vfx kind, float x, float y, float vx, float vy,
                      float angle, float scale);

/* A bolt flying from (x0, y0) to (x1, y1) at `speed` units a second, gone
   when it gets there. Returns how long that takes in ms, for timing what it
   sets off at the far end. */
Uint32 vfx_spawn_bolt(VfxLayer layer, Vfx kind, float x0, float y0, float x1, float y1,
                      float speed, float scale);

// A hull coming apart: a big blast drifting with the wreck, a few late ones round it.
void vfx_blast(VfxLayer layer, float x, float y, float vx, float vy, float size);

// Space moves things a fixed amount a frame; this is that, a second.
#define VFX_PER_FRAME 60.0f

/* Draws a layer: a point (x, y) lands at ((x - ox) * unit, (y - oy) * unit).
   `turn` is how far the view has turned the layer; effects that should stand
   upright on screen are turned back by it. */
void vfx_draw(SDL_Renderer* r, VfxLayer layer, float ox, float oy, float unit, float turn);

// One frame of a looping effect, straight to the screen, for something that
// lasts as long as a state does (stunned, say). `phase_ms` staggers copies.
void vfx_draw_loop(SDL_Renderer* r, Vfx kind, float sx, float sy, float scale, Uint32 phase_ms);

void vfx_clear(VfxLayer layer);
void vfx_shutdown(void);

#endif
