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
    VFX_SPACE_BLAST,     // a blast in open space: a flash, a ring and debris, all round
    VFX_MECH_EXPLOSION,
    VFX_ROCK_SHATTER,
    VFX_ROCK_SHARDS,     // a ring of shards flying out: for a top-down view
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
    VFX_FEAR_WISP,         // a slow shadow, drifting out (fear)
    VFX_AFRAID,            // loops
    VFX_CAST_ARCANE,
    VFX_AIR_BURST,         // a shove along its angle
    VFX_SLAM,
    VFX_FIZZLE,
    // Ship weapons and gear (arms.c)
    VFX_TRACER,            // an autocannon round, along its angle (loops)
    VFX_PLASMA_BOLT,       // a plasma bolt in flight (loops)
    VFX_RAILGUN,           // the slug's streak, out along the angle
    VFX_ROCKET_EXHAUST,    // behind a rocket, the anchor at its tail (loops)
    VFX_DRONE_THRUST,      // under a drone, flame along the angle (loops)
    VFX_EMP_PULSE,
    VFX_ENERGY_SHIELD,     // loops
    VFX_CLOAK,             // loops
    VFX_TELEPORT,
    VFX_SCANNER,           // loops
    VFX_HOLOGRAM,          // loops
    VFX_LASER_BEAM,        // a point-defence zap, out along the angle (loops)
    VFX_CLUSTER_BOMB,
    VFX_SHRAPNEL,
    VFX_IMPLOSION,
    VFX_LIGHTNING_BLAST,
    VFX_BARREL_BLAST,
    VFX_CHAIN_LIGHTNING,   // out along the angle
    VFX_EMP_RING,
    VFX_STATIC_BURST,
    VFX_BALL_LIGHTNING,    // out along the angle
    VFX_OVERCHARGE,        // loops
    VFX_STORM_FIELD,       // loops
    VFX_DAMAGE_SMOKE,      // a dark puff off a damaged hull: left where it is made
    VFX_SOOT_BURST,        // along the angle
    VFX_GUN_SMOKE,         // along the angle
    VFX_SMOKE_SCREEN,
    VFX_ASH_DRIFT,         // loops
    VFX_SPEED_LINES,       // along the angle (loops)
    VFX_SHOCKWAVE,
    VFX_WIRE_SPARKS,       // loops
    VFX_DOCK_FLASH,        // a ship blinking into or out of a port's traffic: the warp's flash and ring
    // Fights: each weapon, special attack and spell its own (fight_draw.c).
    VFX_X_SLASH,
    VFX_RAPIER,
    VFX_AXE_SMEAR,
    VFX_BLADE_BEAM,
    VFX_CLEAVE,
    VFX_GREATSWORD,
    VFX_PUNCH_RING,
    VFX_PALM,
    VFX_POMMEL,
    VFX_GROUND_SLAM,
    VFX_LASER_SWORD,
    VFX_SHADOW_CLAW,
    VFX_SWORD_COMBO,
    VFX_SPEAR,
    VFX_BACKSTAB,
    VFX_UPPERCUT,
    VFX_LAUNCHER,
    VFX_GUARD_CRUSH,
    VFX_BLOOD_SLASH,
    VFX_FLURRY,
    VFX_COUNTER,
    VFX_KICK,
    VFX_LANCE,
    VFX_CRATER,
    VFX_GLINT,
    VFX_IAIJUTSU,
    VFX_STAGGER,
    VFX_MAGIC_HIT,
    VFX_BLEEDING,
    VFX_SLOWED,
    VFX_BURNING,
    VFX_REGEN,
    VFX_AEGIS,
    VFX_CHARMED,
    VFX_BERSERK,
    VFX_CAST_ICE,
    VFX_BOLT_ICE,
    VFX_ICE_HIT,
    VFX_BOLT_ARCANE,
    VFX_ARCANE_HIT,
    VFX_FIRE_NOVA,
    VFX_CLEANSE,
    VFX_SPIRIT_MEND,
    VFX_ENRAGE,
    VFX_BLINK_OUT,
    VFX_BLINK_IN,
    VFX_BLINK_DASH,
    VFX_LOOT_GLINT,        // loops: something on the floor worth picking up
    // The later spells (psionics.h).
    VFX_TIDAL_WAVE,
    VFX_WATER_PRISON,
    VFX_CAST_WATER,
    VFX_VINE_SNARE,
    VFX_POISON_CLOUD,
    VFX_CAST_NATURE,
    VFX_HOLY_SMITE,
    VFX_SOUL_DRAIN,
    VFX_SHADOW_STEP,
    VFX_GALE,
    VFX_FROST_NOVA,
    VFX_FROZEN,
    VFX_THUNDERCLAP,
    VFX_GRAVITY_WELL,
    VFX_POISONED,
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

/* A looping effect that plays for `life_ms` and is gone. */
void vfx_spawn_for(VfxLayer layer, Vfx kind, float x, float y, float angle,
                   float scale, Uint32 life_ms);

/* One cell of an effect that follows something about (a rocket's exhaust, the
   shimmer round a cloaked hull), drawn straight to (sx, sy) as it stands
   `age_ms` in. A loop wraps; anything else returns 0 once it has finished. */
int vfx_draw_at(SDL_Renderer* r, Vfx kind, float sx, float sy, float angle,
                float scale, Uint32 age_ms, SDL_Color tint);

// How long an effect takes to play through once, in ms.
Uint32 vfx_length_ms(Vfx kind);

/* A bolt flying from (x0, y0) to (x1, y1) at `speed` units a second, gone
   when it gets there. Returns how long that takes in ms, for timing what it
   sets off at the far end. */
Uint32 vfx_spawn_bolt(VfxLayer layer, Vfx kind, float x0, float y0, float x1, float y1,
                      float speed, float scale);
// The same, coloured (the art multiplied by it), and setting off after delay_ms.
Uint32 vfx_spawn_bolt_tinted(VfxLayer layer, Vfx kind, float x0, float y0, float x1, float y1,
                             float speed, float scale, Uint32 delay_ms, SDL_Color tint);
/* A loop kept going on someone (an anchor, as vfx_follow's) for as long as
   something lasts: call it every frame; it plays on `ms` past the last call.
   One per kind and anchor; off_x, off_y from the anchor's spot. */
void vfx_hold(VfxLayer layer, Vfx kind, int anchor, float off_x, float off_y, float scale, Uint32 ms);

// A hull coming apart: a big blast drifting with the wreck, a few late ones round it.
void vfx_blast(VfxLayer layer, float x, float y, float vx, float vy, float size);

// Space moves things a fixed amount a frame; this is that, a second.
#define VFX_PER_FRAME 60.0f

/* Draws a layer: a point (x, y) lands at ((x - ox) * unit, (y - oy) * unit).
   `turn` is how far the view has turned the layer; effects that should stand
   upright on screen are turned back by it. */
void vfx_draw(SDL_Renderer* r, VfxLayer layer, float ox, float oy, float unit, float turn);
#define VFX_MAX 384    // live effects per layer
// One effect of a layer, and where it is and how far it can spread (3D view).
void vfx_draw_one(SDL_Renderer* r, VfxLayer layer, int i, float ox, float oy, float unit, float turn);
int  vfx_where(VfxLayer layer, int i, float* x, float* y, float* z, float* reach);
/* Effects that go where someone goes: `where` gives anchor `id`'s spot now
   (0 if it has none: the effect stays where it last was), and vfx_follow
   ties the next effect spawned to an anchor, keeping its offset from it. */
void vfx_set_anchors(int (*where)(int id, float* x, float* y));
void vfx_follow(int id);
// 1 if the effect points a way (a muzzle flash, a bolt), which it puts in `angle`.
int  vfx_heading(VfxLayer layer, int i, float* angle);
/* Space is 3D: the height (and climb, units a second) the next effect spawned
   starts at. Used up by that one spawn (a blast's whole cluster), so anything
   that does not set it is at 0. */
void vfx_height(float z, float vz);

// One frame of a looping effect, straight to the screen, for something that
// lasts as long as a state does (stunned, say). `phase_ms` staggers copies.
void vfx_draw_loop(SDL_Renderer* r, Vfx kind, float sx, float sy, float scale, Uint32 phase_ms);

void vfx_clear(VfxLayer layer);
void vfx_shutdown(void);

#endif
