#include "vfx.h"
#include <SDL2/SDL_image.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define VFX_MAX        160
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
    [VFX_MECH_EXPLOSION]  = { "scifi/mech-explosion",    120, 128, 19, 70, 0,  60, 96, 0, 1.0f },
    [VFX_ROCK_SHATTER]    = { "impacts/rock-shatter",     64,  56, 18, 60, 0,  30, 34, 0, 1.0f },
    [VFX_MINING_CHIP]     = { "crafting/mining-chip",     48,  44, 14, 60, 0,  24, 30, 0, 1.0f },
    [VFX_GEM_PICKUP]      = { "ui/gem-pickup",            40,  48, 15, 60, 0,  20, 32, 0, 1.0f },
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
};

typedef struct {
    int      live;
    Vfx      kind;
    float    x, y, vx, vy, angle, scale;
    int      life_ms;         // a loop's end, else 0 to play once (or forever)
    Uint32   start;
    SDL_Color tint;
} Instance;

// The way a directed effect points as drawn, where that is not +x.
static float native_facing(Vfx kind) {
    return kind == VFX_SHIELD_HIT ? -1.5707963f : 0.0f;   // the dome bulges up
}

static Instance pool[VFX_LAYER_COUNT][VFX_MAX];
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
    slot->life_ms = 0;
    slot->angle = angle;
    slot->scale = scale > 0.0f ? scale : 1.0f;
    slot->start = now + delay_ms;
    slot->tint = tint;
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

Uint32 vfx_spawn_bolt(VfxLayer layer, Vfx kind, float x0, float y0, float x1, float y1,
                      float speed, float scale) {
    float dx = x1 - x0, dy = y1 - y0;
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < 0.01f || speed <= 0.0f) return 0;
    Uint32 ms = (Uint32)(dist / speed * 1000.0f);
    if (ms < 1) ms = 1;
    Instance* in = place(layer, kind, x0, y0, atan2f(dy, dx), scale, 0, WHITE);
    if (in) {
        in->vx = dx / dist * speed;
        in->vy = dy / dist * speed;
        in->life_ms = (int)ms;
    }
    return ms;
}

void vfx_blast(VfxLayer layer, float x, float y, float vx, float vy, float size) {
    vfx_spawn_moving(layer, VFX_EXPLOSION, x, y, vx, vy, 0.0f, size);
    for (int i = 0; i < 3; i++) {
        float a = (float)(rand() % 628) / 100.0f, d = (18.0f + rand() % 20) * size;
        Instance* in = place(layer, VFX_EXPLOSION_SMALL, x + cosf(a) * d, y + sinf(a) * d,
                             0.0f, 0.6f * size, 120 + (Uint32)(i * 140), WHITE);
        if (in) { in->vx = vx; in->vy = vy; }
    }
}

void vfx_spawn_moving(VfxLayer layer, Vfx kind, float x, float y, float vx, float vy,
                      float angle, float scale) {
    Instance* in = place(layer, kind, x, y, angle, scale, 0, WHITE);
    if (in) { in->vx = vx; in->vy = vy; }
}

// One cell, its anchor at (sx, sy), turned by `angle` about the anchor.
static void draw_cell(SDL_Renderer* r, Vfx kind, int frame, float sx, float sy,
                      float angle, float scale, SDL_Color tint) {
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
        float px = lx[i] * k, py = ly[i] * k;
        quad[i].position.x = sx + px * ca - py * sa;
        quad[i].position.y = sy + px * sa + py * ca;
        quad[i].tex_coord.x = u[i];
        quad[i].tex_coord.y = v[i];
        quad[i].color = tint;
    }
    static const int order[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(r, tex, quad, 4, order, 6);
}

void vfx_draw(SDL_Renderer* r, VfxLayer layer, float ox, float oy, float unit, float turn) {
    if (layer < 0 || layer >= VFX_LAYER_COUNT) return;
    Uint32 now = SDL_GetTicks();

    for (int i = 0; i < VFX_MAX; i++) {
        Instance* in = &pool[layer][i];
        if (!in->live) continue;
        int elapsed = (int)(now - in->start);
        if (elapsed < 0) continue;                    // not yet
        const VfxDef* d = &DEFS[in->kind];
        if (in->life_ms > 0 && elapsed >= in->life_ms) { in->live = 0; continue; }
        int frame = elapsed / d->frame_ms;
        if (frame >= d->frames) {
            if (!d->loop) { in->live = 0; continue; }
            frame %= d->frames;
        }
        // Directed effects keep their heading; the rest stand up on screen.
        float angle = d->directed ? in->angle - native_facing(in->kind) : -turn;
        float x = in->x + in->vx * elapsed / 1000.0f;
        float y = in->y + in->vy * elapsed / 1000.0f;
        draw_cell(r, in->kind, frame, (x - ox) * unit, (y - oy) * unit,
                  angle, in->scale, in->tint);
    }
}

void vfx_draw_loop(SDL_Renderer* r, Vfx kind, float sx, float sy, float scale, Uint32 phase_ms) {
    if (kind < 0 || kind >= VFX_COUNT) return;
    const VfxDef* d = &DEFS[kind];
    int frame = (int)(((SDL_GetTicks() + phase_ms) / (Uint32)d->frame_ms) % (Uint32)d->frames);
    draw_cell(r, kind, frame, sx, sy, 0.0f, scale, WHITE);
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
