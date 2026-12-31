#include "vfx.h"
#include <SDL2/SDL_image.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// VFX_MAX is in vfx.h
#define VFX_COLUMNS    8          // every grid sheet in the pack
#define VFX_BASE_SCALE 2.0f       // art pixels to screen pixels

typedef struct {
    const char* id;           // <family>/<effect>
    int   w, h;               // one cell
    int   frames, frame_ms;
    int   loop;
    float ax, ay;             // the anchor in the cell: where (x, y) lands
    int   directed;           // turns to its angle (the art points along +x
                              // unless native_facing says otherwise)
    float scale;              // on top of the base
    int   first;              // the frame it starts on, past any the game has no use for
} VfxDef;

/* Anchors are the pack's pivots, except where that pivot is the ground under
   a blast: in space, and over someone's head, the middle of the blast is
   what should sit on the spot. */
static const VfxDef DEFS[VFX_COUNT] = {
    [VFX_MUZZLE]          = { "scifi/muzzle-flash",       40,  28, 10, 60, 0,   3, 15, 1, 1.0f },
    [VFX_BULLET_HIT]      = { "scifi/bullet-impact",      56,  48, 13, 60, 0,  42, 26, 1, 1.0f },
    [VFX_LASER_HIT]       = { "scifi/laser-impact",       80,  56, 18, 60, 0,  64, 30, 1, 0.8f },
    [VFX_PLASMA_HIT]      = { "scifi/plasma-impact",      88,  64, 18, 60, 0,  54, 32, 1, 0.8f },
    [VFX_SHIELD_HIT]      = { "scifi/shield-hit",         88,  64, 12, 60, 0,  44, 57, 1, 1.0f },
    [VFX_HIT_SPARK]       = { "impacts/hit-spark",        64,  64,  8, 80, 0,  32, 32, 0, 0.8f },
    [VFX_CLASH]           = { "impacts/clash-sparks",     64,  64, 10, 60, 0,  32, 32, 0, 1.0f },
    [VFX_METAL_CLANG]     = { "impacts/metal-clang",      58,  44, 13, 60, 0,  24, 26, 1, 1.0f },
    [VFX_EXPLOSION]       = { "explosions/big-explosion",128, 128, 18, 70, 0,  64, 82, 0, 1.0f },
    [VFX_EXPLOSION_SMALL] = { "explosions/small-explosion",64, 64, 14, 60, 0,  32, 40, 0, 1.0f },
    [VFX_SPACE_BLAST]     = { "explosions/implosion",      96, 96, 28, 50, 0,  48, 48, 0, 1.4f },
    [VFX_MECH_EXPLOSION]  = { "scifi/mech-explosion",    120, 128, 19, 70, 0,  60, 96, 0, 1.0f },
    [VFX_ROCK_SHATTER]    = { "impacts/rock-shatter",     64,  56, 18, 60, 0,  30, 34, 0, 1.0f },
    [VFX_MINING_CHIP]     = { "crafting/mining-chip",     48,  44, 14, 60, 0,  24, 30, 0, 1.0f },
    [VFX_GEM_PICKUP]      = { "ui/gem-pickup",            40,  48, 15, 60, 0,  20, 32, 0, 1.0f },
    // Its first frame is a cracked shield badge: start on the burst.
    [VFX_ROCK_SHARDS]     = { "impacts/armor-break-shards", 64, 64, 11, 65, 0, 32, 30, 0, 1.0f, 1 },
    [VFX_COIN_PICKUP]     = { "ui/coin-pickup",           32,  32, 10, 60, 0,  16, 16, 0, 1.0f },
    [VFX_PUNCH]           = { "impacts/punch-hit",        48,  40, 11, 60, 0,  17, 21, 1, 1.0f },
    [VFX_DAGGER_SLASH]    = { "melee/dagger-slash",       48,  40,  7, 60, 0,  22, 20, 1, 1.2f },
    [VFX_SPIN_SLASH]      = { "melee/spin-slash",        120,  72, 14, 60, 0,  60, 34, 0, 1.0f },
    [VFX_HAMMER]          = { "melee/hammer-smash",       84,  56, 15, 60, 0,  44, 44, 0, 1.0f },
    [VFX_CLAW]            = { "melee/dual-claw-rend",     80,  64, 10, 65, 0,  40, 32, 1, 0.8f },
    [VFX_QUICK_SLASH]     = { "melee/quickdraw-slash",   104,  64, 11, 70, 0,  52, 32, 1, 0.8f },
    [VFX_ARC]             = { "lightning/arc-discharge", 100,  66, 14, 60, 0,  50, 36, 1, 1.0f },
    [VFX_SHOTGUN]         = { "scifi/shotgun-blast",      72,  44, 15, 60, 0,   3, 25, 1, 1.0f },
    [VFX_DEATH_POOF]      = { "impacts/death-poof",       48,  48, 13, 70, 0,  24, 28, 0, 1.2f },
    [VFX_KNOCKOUT]        = { "impacts/knockout-blast",  112,  96, 11, 65, 0,  56, 48, 0, 0.8f },
    [VFX_CRIT]            = { "impacts/crit-hit",         96,  80, 11, 70, 0,  48, 40, 0, 0.8f },
    [VFX_CAST_LIGHTNING]  = { "lightning/lightning-cast",  64,  64, 15, 60, 0,  32, 32, 0, 0.8f },
    [VFX_BOLT_LIGHTNING]  = { "projectiles/lightning-bolt-flight", 72, 32, 10, 60, 1, 58, 16, 1, 1.0f },
    [VFX_LIGHTNING_HIT]   = { "projectiles/lightning-bolt-impact", 64, 64, 12, 60, 0, 42, 32, 1, 1.0f },
    [VFX_CAST_FIRE]       = { "fire/fire-cast",            64,  64, 15, 60, 0,  32, 38, 0, 0.8f },
    [VFX_BOLT_FIRE]       = { "projectiles/fireball-flight", 72, 32,  6, 70, 1,  58, 16, 1, 1.0f },
    [VFX_FIRE_HIT]        = { "projectiles/fireball-impact", 64, 56, 13, 70, 0,  42, 32, 1, 1.0f },
    [VFX_CAST_HOLY]       = { "holy/holy-cast",            64,  64, 16, 60, 0,  32, 28, 0, 0.8f },
    [VFX_HEAL]            = { "holy/holy-heal",            64,  96, 21, 80, 0,  32, 86, 0, 1.0f },
    [VFX_CAST_SHADOW]     = { "shadow/shadow-cast",        64,  64, 13, 70, 0,  32, 36, 0, 0.8f },
    [VFX_CURSE]           = { "shadow/curse",              96, 112, 28, 80, 0,  48, 66, 0, 0.8f },
    [VFX_FEAR_WISP]       = { "shadow/ghost-wisp",         48,  48, 16, 75, 1,  24, 30, 0, 1.0f },
    [VFX_AFRAID]          = { "status/confused",           50,  52, 16, 75, 1,  25, 48, 0, 1.0f },
    [VFX_CAST_ARCANE]     = { "arcane/arcane-cast",        64,  64, 13, 70, 0,  32, 34, 0, 0.8f },
    [VFX_AIR_BURST]       = { "wind/air-burst",           112,  74, 17, 60, 0,   8, 44, 1, 0.8f },
    [VFX_SLAM]            = { "impacts/wall-bounce-slam",  64,  80, 10, 65, 0,  52, 40, 1, 1.0f },
    [VFX_FIZZLE]          = { "crafting/craft-fail-puff",  48,  52, 16, 75, 0,  24, 38, 0, 1.0f },
    [VFX_STUN_STARS]      = { "status/stun-stars",        48,  32, 16, 75, 1,  24, 16, 0, 1.0f },
    [VFX_LEVEL_UP]        = { "ui/level-up",              64,  96, 20, 70, 0,  32, 88, 0, 1.0f },
    [VFX_ALERT]           = { "emotes/alert-exclaim",     36,  36, 13, 70, 0,  18, 32, 0, 1.0f },
    [VFX_WARP]            = { "scifi/warp-jump",          64,  96, 13, 60, 0,  32, 88, 0, 1.0f },
    [VFX_SHIELD_GAIN]     = { "ui/shield-gain",           64,  64, 13, 70, 0,  32, 32, 0, 1.0f },
    // Ship weapons and gear. Pivots that sit on the ground under the art are
    // moved to its middle: there is no ground in space.
    [VFX_TRACER]          = { "scifi/bullet-tracer",       56,  16,  8, 60, 1,  46,  8, 1, 0.8f },
    [VFX_PLASMA_BOLT]     = { "scifi/plasma-bolt-flight",  72,  28,  8, 60, 1,  65, 14, 1, 0.8f },
    [VFX_RAILGUN]         = { "scifi/railgun-shot",       160,  32, 15, 40, 0,   9, 16, 1, 1.0f },
    [VFX_ROCKET_EXHAUST]  = { "scifi/rocket-exhaust",      96,  40,  8, 60, 1,  90, 20, 1, 0.5f },
    [VFX_DRONE_THRUST]    = { "scifi/drone-thruster",      24,  40, 12, 60, 1,  12,  9, 1, 0.6f },
    [VFX_EMP_PULSE]       = { "scifi/emp-pulse",          120, 120, 14, 60, 0,  60, 60, 0, 1.0f },
    [VFX_ENERGY_SHIELD]   = { "scifi/energy-shield",       88,  64, 16, 75, 1,  44, 34, 0, 1.0f },
    [VFX_CLOAK]           = { "scifi/cloak-shimmer",       48,  72, 24, 70, 1,  24, 38, 0, 1.0f },
    [VFX_TELEPORT]        = { "scifi/teleport-beam",       48,  72, 13, 60, 0,  24, 40, 0, 1.0f },
    // The warp's second half only: the flash and its ring, without the figure.
    [VFX_DOCK_FLASH]      = { "scifi/warp-jump",           64,  96, 13, 70, 0,  32, 62, 0, 2.2f, 6 },
    [VFX_X_SLASH]         = { "melee/x-slash", 80, 80, 11, 65, 0, 40, 40, 1, 1.0f },
    [VFX_RAPIER]          = { "melee/rapier-flurry", 64, 48, 16, 60, 0, 6, 24, 1, 1.0f },
    [VFX_AXE_SMEAR]       = { "melee/axe-smear", 128, 104, 9, 80, 0, 66, 50, 1, 0.8f },
    [VFX_BLADE_BEAM]      = { "melee/blade-beam-slash", 96, 64, 11, 65, 0, 48, 32, 1, 1.0f },
    [VFX_CLEAVE]          = { "melee/heavy-cleave", 96, 80, 14, 70, 0, 46, 46, 0, 1.0f },
    [VFX_GREATSWORD]      = { "melee/greatsword-sweep", 104, 64, 15, 70, 0, 52, 34, 1, 1.0f },
    [VFX_PUNCH_RING]      = { "impacts/heavy-punch-ring", 80, 64, 9, 60, 0, 18, 32, 1, 1.0f },
    [VFX_PALM]            = { "melee/palm-strike-burst", 80, 64, 10, 65, 0, 22, 32, 1, 1.0f },
    [VFX_POMMEL]          = { "melee/pommel-stun", 64, 64, 11, 65, 0, 32, 32, 0, 1.0f },
    [VFX_GROUND_SLAM]     = { "impacts/ground-slam", 128, 64, 19, 70, 0, 64, 44, 0, 1.0f },
    [VFX_LASER_SWORD]     = { "scifi/laser-sword-slash", 96, 80, 10, 60, 0, 48, 37, 1, 1.0f },
    [VFX_SHADOW_CLAW]     = { "melee/shadow-claw", 56, 56, 12, 50, 0, 28, 28, 1, 1.0f },
    [VFX_SWORD_COMBO]     = { "melee/sword-combo", 104, 64, 14, 70, 0, 52, 30, 1, 1.0f },
    [VFX_SPEAR]           = { "melee/spear-thrust", 72, 32, 10, 60, 0, 12, 16, 1, 1.0f },
    [VFX_BACKSTAB]        = { "melee/backstab-flash", 64, 64, 10, 65, 0, 32, 32, 0, 1.0f },
    [VFX_UPPERCUT]        = { "melee/uppercut", 48, 76, 10, 60, 0, 24, 62, 0, 1.0f },
    [VFX_LAUNCHER]        = { "impacts/launcher-burst", 64, 80, 10, 65, 0, 32, 66, 0, 1.0f },
    [VFX_GUARD_CRUSH]     = { "impacts/guard-crush-shatter", 80, 80, 11, 60, 0, 40, 40, 0, 1.0f },
    [VFX_BLOOD_SLASH]     = { "shadow/blood-slash", 80, 80, 15, 65, 0, 40, 42, 1, 1.0f },
    [VFX_FLURRY]          = { "melee/flurry-strikes", 80, 64, 13, 60, 0, 32, 32, 1, 1.0f },
    [VFX_COUNTER]         = { "impacts/counter-hit-burst", 96, 96, 10, 65, 0, 48, 48, 0, 0.8f },
    [VFX_KICK]            = { "melee/kick-arc", 80, 64, 10, 65, 0, 40, 34, 1, 1.0f },
    [VFX_LANCE]           = { "melee/lance-charge-cone", 96, 48, 12, 60, 0, 48, 24, 1, 1.0f },
    [VFX_CRATER]          = { "impacts/crater-impact", 96, 64, 17, 70, 0, 48, 40, 0, 1.0f },
    [VFX_GLINT]           = { "melee/weapon-charge-glint", 64, 64, 12, 65, 0, 32, 32, 0, 1.0f },
    [VFX_IAIJUTSU]        = { "melee/iaijutsu-sheathe-flash", 96, 48, 12, 70, 0, 48, 24, 1, 1.0f },
    [VFX_STAGGER]         = { "impacts/stagger-flash", 64, 64, 10, 65, 0, 32, 32, 0, 1.0f },
    [VFX_MAGIC_HIT]       = { "impacts/magic-hit", 48, 48, 14, 60, 0, 24, 24, 0, 1.0f },
    [VFX_BLEEDING]        = { "status/bleeding", 40, 56, 20, 80, 1, 20, 49, 0, 1.0f },
    [VFX_SLOWED]          = { "status/slowed", 48, 56, 16, 80, 1, 24, 50, 0, 1.0f },
    [VFX_BURNING]         = { "status/burning-aura", 48, 64, 12, 75, 1, 24, 54, 0, 1.0f },
    [VFX_REGEN]           = { "holy/regen-aura", 48, 64, 16, 80, 1, 24, 57, 0, 1.0f },
    [VFX_AEGIS]           = { "holy/aegis-ward", 64, 64, 20, 75, 1, 32, 33, 0, 1.0f },
    [VFX_CHARMED]         = { "status/charm-hearts", 40, 40, 20, 80, 1, 20, 23, 0, 1.0f },
    [VFX_BERSERK]         = { "status/berserk", 56, 64, 16, 70, 1, 28, 61, 0, 1.0f },
    [VFX_CAST_ICE]        = { "ice/ice-cast", 64, 64, 16, 60, 0, 32, 28, 0, 0.8f },
    [VFX_BOLT_ICE]        = { "projectiles/ice-shard-flight", 68, 32, 6, 70, 1, 50, 16, 1, 1.0f },
    [VFX_ICE_HIT]         = { "projectiles/ice-shard-impact", 70, 66, 14, 70, 0, 48, 31, 1, 1.0f },
    [VFX_BOLT_ARCANE]     = { "projectiles/arcane-bolt-flight", 68, 32, 8, 60, 1, 50, 16, 1, 1.0f },
    [VFX_ARCANE_HIT]      = { "projectiles/arcane-bolt-impact", 66, 64, 15, 60, 0, 40, 32, 1, 1.0f },
    [VFX_FIRE_NOVA]       = { "explosions/fire-nova", 96, 64, 19, 60, 0, 48, 44, 0, 1.0f },
    [VFX_CLEANSE]         = { "holy/cleanse-wave", 96, 64, 16, 70, 0, 48, 39, 0, 1.0f },
    [VFX_SPIRIT_MEND]     = { "holy/spirit-mend", 64, 64, 19, 70, 0, 32, 54, 0, 1.0f },
    [VFX_ENRAGE]          = { "telegraphs/enrage-flare", 64, 64, 12, 75, 0, 32, 54, 0, 1.0f },
    [VFX_BLINK_OUT]       = { "arcane/blink-out", 64, 80, 19, 60, 0, 32, 72, 0, 1.0f },
    [VFX_BLINK_IN]        = { "arcane/teleport-in", 40, 64, 19, 60, 0, 20, 57, 0, 1.0f },
    [VFX_LOOT_GLINT]      = { "ui/treasure-glint", 48, 48, 16, 75, 1, 24, 24, 0, 1.0f },
    [VFX_TIDAL_WAVE]      = { "water/tidal-wave", 96, 56, 20, 70, 0, 48, 47, 1, 1.0f },
    [VFX_WATER_PRISON]    = { "water/water-prison-bubble", 64, 64, 16, 75, 1, 32, 32, 0, 1.0f },
    [VFX_CAST_WATER]      = { "water/water-cast", 64, 64, 13, 70, 0, 32, 28, 0, 0.8f },
    [VFX_VINE_SNARE]      = { "nature/vine-snare", 56, 56, 19, 70, 1, 28, 46, 0, 1.0f },
    [VFX_POISON_CLOUD]    = { "nature/poison-cloud", 64, 48, 24, 80, 1, 32, 45, 0, 1.0f },
    [VFX_CAST_NATURE]     = { "nature/nature-cast", 64, 64, 13, 70, 0, 32, 36, 0, 0.8f },
    [VFX_HOLY_SMITE]      = { "holy/holy-smite", 80, 120, 14, 80, 0, 40, 108, 0, 1.0f },
    [VFX_SOUL_DRAIN]      = { "shadow/soul-drain", 96, 48, 23, 65, 0, 0, 24, 1, 1.0f },
    [VFX_SHADOW_STEP]     = { "shadow/shadow-step", 96, 60, 22, 70, 0, 48, 50, 0, 1.0f },
    [VFX_GALE]            = { "wind/gale-tunnel", 128, 48, 24, 60, 0, 64, 24, 1, 1.0f },
    [VFX_FROST_NOVA]      = { "ice/frost-nova", 120, 76, 18, 80, 0, 60, 50, 0, 1.0f },
    [VFX_FROZEN]          = { "status/frozen-chill", 40, 48, 14, 70, 1, 20, 42, 0, 1.0f },
    [VFX_THUNDERCLAP]     = { "lightning/thunderclap", 128, 112, 11, 60, 0, 64, 72, 0, 1.0f },
    [VFX_GRAVITY_WELL]    = { "arcane/gravity-well", 112, 100, 24, 70, 0, 56, 50, 0, 1.0f },
    [VFX_POISONED]        = { "status/poisoned", 64, 80, 18, 80, 1, 32, 72, 0, 1.0f },
    [VFX_BLINK_DASH]      = { "arcane/blink-dash", 128, 48, 22, 60, 0, 64, 24, 1, 1.0f },
    [VFX_SCANNER]         = { "scifi/scanner-sweep",      104,  64, 24, 70, 1,  52, 30, 0, 1.0f },
    [VFX_HOLOGRAM]        = { "scifi/hologram-glitch",     48,  64, 16, 75, 1,  24, 34, 0, 1.0f },
    [VFX_LASER_BEAM]      = { "scifi/laser-beam",         128,  24,  8, 40, 1,  12, 12, 1, 1.0f },
    [VFX_CLUSTER_BOMB]    = { "explosions/cluster-bomb",  176, 136, 31, 50, 0,  88, 72, 0, 1.0f },
    [VFX_SHRAPNEL]        = { "explosions/shrapnel-blast", 112, 112, 19, 50, 0,  56, 60, 0, 1.0f },
    [VFX_IMPLOSION]       = { "explosions/implosion",      96,  96, 28, 45, 0,  48, 48, 0, 1.0f },
    [VFX_LIGHTNING_BLAST] = { "explosions/lightning-explosion", 112, 112, 15, 55, 0, 56, 56, 0, 1.0f },
    [VFX_BARREL_BLAST]    = { "explosions/barrel-explosion", 128, 128, 23, 50, 0,  64, 70, 0, 1.0f },
    [VFX_CHAIN_LIGHTNING] = { "lightning/chain-lightning", 180,  72, 14, 45, 0,  10, 40, 1, 1.0f },
    [VFX_EMP_RING]        = { "lightning/emp-shock-ring",  96,  64, 16, 60, 0,  48, 36, 0, 1.0f },
    [VFX_STATIC_BURST]    = { "lightning/static-burst",   112, 112, 13, 60, 0,  56, 58, 0, 1.0f },
    [VFX_BALL_LIGHTNING]  = { "lightning/ball-lightning",  96,  48, 20, 40, 0,   0, 24, 1, 1.0f },
    [VFX_OVERCHARGE]      = { "lightning/overcharge-aura", 64,  64, 16, 65, 1,  32, 34, 0, 1.0f },
    [VFX_STORM_FIELD]     = { "lightning/storm-field",    124, 129, 24, 60, 1,  62, 66, 0, 1.0f },
    // The soot burst past its flash: a round dark puff that reads from any side.
    [VFX_DAMAGE_SMOKE]    = { "smoke/soot-burst",          74,  62, 13, 80, 0,  34, 33, 0, 1.0f, 3 },
    [VFX_SOOT_BURST]      = { "smoke/soot-burst",          74,  62, 13, 70, 0,  19, 33, 1, 1.0f },
    [VFX_GUN_SMOKE]       = { "smoke/gunpowder-smoke",     64,  56, 15, 60, 0,  10, 30, 1, 1.0f },
    [VFX_SMOKE_SCREEN]    = { "smoke/smoke-screen",       168,  84, 22, 80, 0,  84, 50, 0, 1.0f },
    [VFX_ASH_DRIFT]       = { "smoke/ash-drift",          128, 128, 64, 70, 1,  64, 64, 0, 1.0f },
    [VFX_SPEED_LINES]     = { "movement/speed-lines",      78,  56, 12, 50, 1,  39, 28, 1, 1.0f },
    [VFX_SHOCKWAVE]       = { "impacts/shockwave-ring",   120,  52, 16, 50, 0,  60, 30, 0, 1.0f },
    [VFX_WIRE_SPARKS]     = { "ambient/broken-wire-sparks", 40, 56, 20, 70, 1,  20, 20, 0, 1.0f },
};

typedef struct {
    int      live;
    Vfx      kind;
    float    x, y, vx, vy, angle, scale;
    float    z, vz;           // height in space (deck effects stay at 0)
    int      life_ms;         // a loop's end, else 0 to play once (or forever)
    Uint32   start;
    SDL_Color tint;
    int      anchor;          // whose it is, going where they go (vfx_follow); -1 none
    float    off_x, off_y;    // from them
} Instance;

static int (*anchor_where)(int id, float* x, float* y) = NULL;
static int pending_anchor = -1;
void vfx_set_anchors(int (*where)(int id, float* x, float* y)) { anchor_where = where; }
void vfx_follow(int id) { pending_anchor = id; }

// Where it is now: with whoever it belongs to, if they are still about.
static void follow(Instance* in) {
    float ax, ay;
    if (in->anchor < 0 || !anchor_where || !anchor_where(in->anchor, &ax, &ay)) return;
    in->x = ax + in->off_x;
    in->y = ay + in->off_y;
}

// The way a directed effect points as drawn, where that is not +x.
static float native_facing(Vfx kind) {
    if (kind == VFX_SHIELD_HIT) return -1.5707963f;    // the dome bulges up
    if (kind == VFX_DRONE_THRUST) return 1.5707963f;   // the flame hangs down
    return 0.0f;
}

static Instance pool[VFX_LAYER_COUNT][VFX_MAX];
static float pending_z = 0.0f, pending_vz = 0.0f;

void vfx_height(float z, float vz) { pending_z = z; pending_vz = vz; }
static SDL_Texture* sheets[VFX_COUNT];
static int tried[VFX_COUNT];
static SDL_Renderer* owner = NULL;

static SDL_Texture* sheet(SDL_Renderer* r, Vfx kind) {
    if (owner != r) {                 // a new renderer: the old textures are gone
        for (int i = 0; i < VFX_COUNT; i++) { sheets[i] = NULL; tried[i] = 0; }
        owner = r;
    }
    if (!tried[kind]) {
        tried[kind] = 1;
        char path[160];
        snprintf(path, sizeof(path), "assets/vfx/effects/%s/lit/grid/sprite-sheet.png", DEFS[kind].id);
        sheets[kind] = IMG_LoadTexture(r, path);
        if (sheets[kind]) {
            SDL_SetTextureBlendMode(sheets[kind], SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(sheets[kind], SDL_ScaleModeNearest);
        } else {
            SDL_Log("vfx: no %s (%s)", path, IMG_GetError());
        }
    }
    return sheets[kind];
}

static Instance* place(VfxLayer layer, Vfx kind, float x, float y, float angle,
                       float scale, Uint32 delay_ms, SDL_Color tint) {
    if (layer < 0 || layer >= VFX_LAYER_COUNT || kind < 0 || kind >= VFX_COUNT) return NULL;
    Uint32 now = SDL_GetTicks();

    // A free slot, or else the one furthest along.
    Instance* slot = NULL;
    int oldest = -1;
    for (int i = 0; i < VFX_MAX; i++) {
        Instance* in = &pool[layer][i];
        if (!in->live) { slot = in; break; }
        int age = (int)(now - in->start);
        if (age > oldest) { slot = in; oldest = age; }
    }
    if (!slot) slot = &pool[layer][0];

    slot->live = 1;
    slot->kind = kind;
    slot->x = x; slot->y = y;
    slot->vx = slot->vy = 0.0f;
    slot->z = pending_z; slot->vz = pending_vz;
    pending_z = pending_vz = 0.0f;   // one spawn's worth
    slot->life_ms = 0;
    slot->angle = angle;
    slot->scale = scale > 0.0f ? scale : 1.0f;
    slot->start = now + delay_ms;
    slot->tint = tint;
    slot->anchor = -1;
    float ax, ay;
    if (pending_anchor >= 0 && anchor_where && anchor_where(pending_anchor, &ax, &ay)) {
        slot->anchor = pending_anchor;
        slot->off_x = x - ax;
        slot->off_y = y - ay;
    }
    pending_anchor = -1;   // one spawn's worth
    return slot;
}

static const SDL_Color WHITE = { 255, 255, 255, 255 };

void vfx_spawn_tinted(VfxLayer layer, Vfx kind, float x, float y, float angle,
                      float scale, Uint32 delay_ms, SDL_Color tint) {
    place(layer, kind, x, y, angle, scale, delay_ms, tint);
}

void vfx_spawn(VfxLayer layer, Vfx kind, float x, float y, float angle,
               float scale, Uint32 delay_ms) {
    place(layer, kind, x, y, angle, scale, delay_ms, WHITE);
}

static Uint32 bolt(VfxLayer layer, Vfx kind, float x0, float y0, float x1, float y1,
                   float speed, float scale, Uint32 delay_ms, SDL_Color tint);

Uint32 vfx_spawn_bolt(VfxLayer layer, Vfx kind, float x0, float y0, float x1, float y1,
                      float speed, float scale) {
    return bolt(layer, kind, x0, y0, x1, y1, speed, scale, 0, WHITE);
}

Uint32 vfx_spawn_bolt_tinted(VfxLayer layer, Vfx kind, float x0, float y0, float x1, float y1,
                             float speed, float scale, Uint32 delay_ms, SDL_Color tint) {
    return bolt(layer, kind, x0, y0, x1, y1, speed, scale, delay_ms, tint);
}

void vfx_hold(VfxLayer layer, Vfx kind, int anchor, float off_x, float off_y, float scale, Uint32 ms) {
    if (layer < 0 || layer >= VFX_LAYER_COUNT || kind < 0 || kind >= VFX_COUNT) return;
    Uint32 now = SDL_GetTicks();
    for (int i = 0; i < VFX_MAX; i++) {
        Instance* in = &pool[layer][i];
        if (in->live && in->kind == kind && in->anchor == anchor && anchor >= 0) {
            in->life_ms = (int)(now - in->start + ms);
            in->scale = scale;
            in->off_x = off_x; in->off_y = off_y;
            return;
        }
    }
    float ax, ay;
    if (anchor < 0 || !anchor_where || !anchor_where(anchor, &ax, &ay)) return;
    pending_anchor = anchor;
    // Each starts somewhere in its loop, so a row of them doesn't pulse as one.
    Instance* in = place(layer, kind, ax + off_x, ay + off_y, 0.0f, scale, 0, WHITE);
    if (in) { in->start -= (Uint32)(rand() % 600); in->life_ms = (int)(now - in->start + ms); }
}

static Uint32 bolt(VfxLayer layer, Vfx kind, float x0, float y0, float x1, float y1,
                   float speed, float scale, Uint32 delay_ms, SDL_Color tint) {
    float dx = x1 - x0, dy = y1 - y0;
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < 0.01f || speed <= 0.0f) return 0;
    Uint32 ms = (Uint32)(dist / speed * 1000.0f);
    if (ms < 1) ms = 1;
    Instance* in = place(layer, kind, x0, y0, atan2f(dy, dx), scale, delay_ms, tint);
    if (in) {
        in->vx = dx / dist * speed;
        in->vy = dy / dist * speed;
        in->life_ms = (int)ms;
    }
    return ms;
}

void vfx_blast(VfxLayer layer, float x, float y, float vx, float vy, float size) {
    float z = pending_z, vz = pending_vz;
    if (layer == VFX_SPACE) {
        /* Out in space a blast goes every way at once: the round one, and a
           couple of smaller ones going off just after, round about it. */
        vfx_spawn_moving(layer, VFX_SPACE_BLAST, x, y, vx, vy, 0.0f, size);
        for (int i = 0; i < 2; i++) {
            float a = (float)(rand() % 628) / 100.0f, d = (16.0f + rand() % 18) * size;
            vfx_height(z + ((rand() % 21) - 10) * size, vz);
            Instance* in = place(layer, VFX_SPACE_BLAST, x + cosf(a) * d, y + sinf(a) * d,
                                 0.0f, 0.5f * size, 160 + (Uint32)(i * 180), WHITE);
            if (in) { in->vx = vx; in->vy = vy; }
        }
        pending_z = pending_vz = 0.0f;
        return;
    }
    vfx_spawn_moving(layer, VFX_EXPLOSION, x, y, vx, vy, 0.0f, size);
    for (int i = 0; i < 3; i++) {
        float a = (float)(rand() % 628) / 100.0f, d = (18.0f + rand() % 20) * size;
        vfx_height(z + ((rand() % 21) - 10) * size, vz);
        Instance* in = place(layer, VFX_EXPLOSION_SMALL, x + cosf(a) * d, y + sinf(a) * d,
                             0.0f, 0.6f * size, 120 + (Uint32)(i * 140), WHITE);
        if (in) { in->vx = vx; in->vy = vy; }
    }
    pending_z = pending_vz = 0.0f;
}

void vfx_spawn_moving(VfxLayer layer, Vfx kind, float x, float y, float vx, float vy,
                      float angle, float scale) {
    Instance* in = place(layer, kind, x, y, angle, scale, 0, WHITE);
    if (in) { in->vx = vx; in->vy = vy; }
}

// One cell, its anchor at (sx, sy), turned by `angle` about the anchor, and
// mirrored first (about the anchor) across its own upright (flip_x) or level.
static void draw_cell_flipped(SDL_Renderer* r, Vfx kind, int frame, float sx, float sy,
                              float angle, float scale, SDL_Color tint, int flip_x, int flip_y) {
    SDL_Texture* tex = sheet(r, kind);
    if (!tex) return;
    const VfxDef* d = &DEFS[kind];
    int tw = 0, th = 0;
    if (SDL_QueryTexture(tex, NULL, NULL, &tw, &th) != 0 || tw <= 0 || th <= 0) return;

    float k = VFX_BASE_SCALE * d->scale * scale;
    int col = frame % VFX_COLUMNS, row = frame / VFX_COLUMNS;
    float u0 = (float)(col * d->w) / tw, u1 = (float)((col + 1) * d->w) / tw;
    float v0 = (float)(row * d->h) / th, v1 = (float)((row + 1) * d->h) / th;

    // Corners relative to the anchor, in screen pixels before turning.
    float lx[4] = { -d->ax, d->w - d->ax, d->w - d->ax, -d->ax };
    float ly[4] = { -d->ay, -d->ay, d->h - d->ay, d->h - d->ay };
    float u[4]  = { u0, u1, u1, u0 };
    float v[4]  = { v0, v0, v1, v1 };
    float ca = cosf(angle), sa = sinf(angle);

    /* Textured triangles, not SDL_RenderCopyEx: the GL backend drops turned
       copies into a target texture, and space is drawn into one. */
    SDL_Vertex quad[4];
    for (int i = 0; i < 4; i++) {
        float px = lx[i] * k * (flip_x ? -1.0f : 1.0f), py = ly[i] * k * (flip_y ? -1.0f : 1.0f);
        quad[i].position.x = sx + px * ca - py * sa;
        quad[i].position.y = sy + px * sa + py * ca;
        quad[i].tex_coord.x = u[i];
        quad[i].tex_coord.y = v[i];
        quad[i].color = tint;
    }
    static const int order[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(r, tex, quad, 4, order, 6);
}

static void draw_cell(SDL_Renderer* r, Vfx kind, int frame, float sx, float sy,
                      float angle, float scale, SDL_Color tint) {
    draw_cell_flipped(r, kind, frame, sx, sy, angle, scale, tint, 0, 0);
}

void vfx_draw(SDL_Renderer* r, VfxLayer layer, float ox, float oy, float unit, float turn) {
    if (layer < 0 || layer >= VFX_LAYER_COUNT) return;
    for (int i = 0; i < VFX_MAX; i++) vfx_draw_one(r, layer, i, ox, oy, unit, turn);
}

void vfx_draw_one(SDL_Renderer* r, VfxLayer layer, int i, float ox, float oy, float unit, float turn) {
    if (layer < 0 || layer >= VFX_LAYER_COUNT || i < 0 || i >= VFX_MAX) return;
    Uint32 now = SDL_GetTicks();
    {
        Instance* in = &pool[layer][i];
        if (!in->live) return;
        int elapsed = (int)(now - in->start);
        if (elapsed < 0) return;                      // not yet
        const VfxDef* d = &DEFS[in->kind];
        if (in->life_ms > 0 && elapsed >= in->life_ms) { in->live = 0; return; }
        int frame = d->first + elapsed / d->frame_ms;
        if (frame >= d->frames) {
            if (!d->loop) { in->live = 0; return; }
            frame = d->first + (frame - d->first) % (d->frames - d->first);
        }
        // Directed effects keep their heading; the rest stand up on screen.
        float angle = d->directed ? in->angle - native_facing(in->kind) : -turn;
        /* On the deck, art with a way it faces is mirrored rather than stood
           on its head: a directed effect going left keeps its top up, and the
           rest (a hammer, a spin) turn to face left or right, up or down, by
           the angle they were given (0, the default, leaves them be). */
        int flip_x = 0, flip_y = 0;
        if (layer == VFX_DECK) {
            float c = cosf(in->angle), sn = sinf(in->angle);
            if (d->directed) flip_y = c < -0.01f;
            else {
                flip_x = c < -0.3f;
                flip_y = sn < -0.7f;
            }
        }
        follow(in);
        float x = in->x + in->vx * elapsed / 1000.0f;
        float y = in->y + in->vy * elapsed / 1000.0f;
        draw_cell_flipped(r, in->kind, frame, (x - ox) * unit, (y - oy) * unit,
                          angle, in->scale, in->tint, flip_x, flip_y);
    }
}

int vfx_heading(VfxLayer layer, int i, float* angle) {
    if (layer < 0 || layer >= VFX_LAYER_COUNT || i < 0 || i >= VFX_MAX) return 0;
    const Instance* in = &pool[layer][i];
    if (!in->live || !DEFS[in->kind].directed) return 0;
    *angle = in->angle;   // drawn turned so its art points this way
    return 1;
}

int vfx_where(VfxLayer layer, int i, float* x, float* y, float* z, float* reach) {
    if (layer < 0 || layer >= VFX_LAYER_COUNT || i < 0 || i >= VFX_MAX) return 0;
    Instance* in = &pool[layer][i];
    if (!in->live) return 0;
    int elapsed = (int)(SDL_GetTicks() - in->start);
    if (elapsed < 0) return 0;
    const VfxDef* d = &DEFS[in->kind];
    follow(in);
    *x = in->x + in->vx * elapsed / 1000.0f;
    *y = in->y + in->vy * elapsed / 1000.0f;
    *z = in->z + in->vz * elapsed / 1000.0f;
    float side = (float)(d->w > d->h ? d->w : d->h) * d->scale * in->scale;
    *reach = side * 0.75f + 4.0f;
    return 1;
}

void vfx_draw_loop(SDL_Renderer* r, Vfx kind, float sx, float sy, float scale, Uint32 phase_ms) {
    if (kind < 0 || kind >= VFX_COUNT) return;
    const VfxDef* d = &DEFS[kind];
    int frame = (int)(((SDL_GetTicks() + phase_ms) / (Uint32)d->frame_ms) % (Uint32)d->frames);
    draw_cell(r, kind, frame, sx, sy, 0.0f, scale, WHITE);
}

void vfx_spawn_for(VfxLayer layer, Vfx kind, float x, float y, float angle,
                   float scale, Uint32 life_ms) {
    Instance* in = place(layer, kind, x, y, angle, scale, 0, WHITE);
    if (in) in->life_ms = (int)(life_ms ? life_ms : 1);
}

Uint32 vfx_length_ms(Vfx kind) {
    if (kind < 0 || kind >= VFX_COUNT) return 0;
    return (Uint32)((DEFS[kind].frames - DEFS[kind].first) * DEFS[kind].frame_ms);
}

int vfx_draw_at(SDL_Renderer* r, Vfx kind, float sx, float sy, float angle,
                float scale, Uint32 age_ms, SDL_Color tint) {
    if (kind < 0 || kind >= VFX_COUNT) return 0;
    const VfxDef* d = &DEFS[kind];
    int span = d->frames - d->first;
    int step = (int)(age_ms / (Uint32)d->frame_ms);
    if (step >= span) {
        if (!d->loop) return 0;
        step %= span;
    }
    float a = d->directed ? angle - native_facing(kind) : angle;
    draw_cell(r, kind, d->first + step, sx, sy, a, scale, tint);
    return 1;
}

void vfx_clear(VfxLayer layer) {
    if (layer < 0 || layer >= VFX_LAYER_COUNT) return;
    for (int i = 0; i < VFX_MAX; i++) pool[layer][i].live = 0;
}

void vfx_shutdown(void) {
    for (int i = 0; i < VFX_COUNT; i++) {
        if (sheets[i]) SDL_DestroyTexture(sheets[i]);
        sheets[i] = NULL;
        tried[i] = 0;
    }
    owner = NULL;
    for (int l = 0; l < VFX_LAYER_COUNT; l++) vfx_clear(l);
}
