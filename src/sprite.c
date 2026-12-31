#include <stdio.h>
#include "sprite.h"

#include <SDL_image.h>
#include <math.h>
#include <string.h>

/* Room for every sheet the game can ask for, with slack. Overflowing this used
   to mean rebuilding the texture on every single draw and never freeing it --
   a leak of megabytes a second -- so running out is now refused outright and
   said so, loudly, once. */
#ifndef SPRITE_CACHE_MAX          /* overridable so a test can starve it */
#define SPRITE_CACHE_MAX  4096
#endif
#define SPRITE_PATH_MAX   256

/* Source art is larger than anything is drawn at: the asteroid set is 700px
   square for rocks that reach a hundred pixels on screen. Scaling on load costs
   nothing at run time and takes tens of megabytes off the resident set. */
#define SPRITE_MAX_DIM    320

typedef struct {
    char path[SPRITE_PATH_MAX];
    SDL_Texture* texture;
    int src_w, src_h;     // dimensions the frame layout is written against
} SpriteEntry;

static SpriteEntry cache[SPRITE_CACHE_MAX];
static int cache_count = 0;
static int cache_full_reported = 0;

static int image_ready = 0;

static const SpriteEntry* entry_for(SDL_Texture* texture) {
    for (int i = 0; i < cache_count; i++)
        if (cache[i].texture == texture) return &cache[i];
    return NULL;
}

/* Shrinks an oversized surface so the texture that comes off it is a sensible
   size. Only art that is too big in both directions is touched: a strip of
   frames is wide because it holds a dozen of them, not because each one is
   large, and squeezing that would cost the frames their detail. Returns the
   surface to use, which may be the one passed in. */
static SDL_Surface* fit_to_budget(SDL_Surface* source) {
    int w = source->w, h = source->h;
    if (w <= SPRITE_MAX_DIM || h <= SPRITE_MAX_DIM) return source;

    int longest = (w > h) ? w : h;
    float factor = (float)SPRITE_MAX_DIM / (float)longest;
    int dw = (int)(w * factor + 0.5f), dh = (int)(h * factor + 0.5f);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    SDL_Surface* converted = SDL_ConvertSurfaceFormat(source, SDL_PIXELFORMAT_ARGB8888, 0);
    if (!converted) return source;

    SDL_Surface* smaller = SDL_CreateRGBSurfaceWithFormat(0, dw, dh, 32,
                                                          SDL_PIXELFORMAT_ARGB8888);
    if (!smaller) { SDL_FreeSurface(converted); return source; }

    SDL_SetSurfaceBlendMode(converted, SDL_BLENDMODE_NONE);
    if (SDL_BlitScaled(converted, NULL, smaller, NULL) != 0) {
        SDL_FreeSurface(smaller);
        SDL_FreeSurface(converted);
        return source;
    }

    SDL_FreeSurface(converted);
    SDL_FreeSurface(source);
    return smaller;
}

/* The Kla'ed hulls come painted red; ours are a cold grey. Each red pixel
   becomes a bluish grey of the same brightness, so the shading stays; the
   lights, glass and outlines (no red in them) are left as they are. */
static void cold_grey(SDL_Surface** surface) {
    SDL_Surface* s = SDL_ConvertSurfaceFormat(*surface, SDL_PIXELFORMAT_RGBA32, 0);
    if (!s) return;
    SDL_FreeSurface(*surface);
    *surface = s;
    Uint8* px = (Uint8*)s->pixels;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            Uint8* p = px + y * s->pitch + x * 4;
            if (!p[3]) continue;
            int r = p[0], g = p[1], b = p[2];
            int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
            int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
            // Red: red well ahead of the rest, and properly coloured.
            if (r != hi || hi < 30 || (hi - lo) * 100 < hi * 40 || g > b + 60) continue;
            float v = hi / 255.0f;
            float grey = 30.0f + 205.0f * v * 0.92f;   // as bright as the red was
            p[0] = (Uint8)(grey * 0.86f);
            p[1] = (Uint8)(grey * 0.92f);
            p[2] = (Uint8)(grey > 235.0f ? 255.0f : grey * 1.08f);
        }
}

/* Ship hulls, toned down: the packs are painted bright, and the Belt is a
   worn, workaday place. Colour is taken down by about half and the hull a
   little darker; running lights and glows (bright and coloured) keep more of
   theirs, so they still read. A flashy ship, rare, keeps its paint as it came. */
#define DULL_SATURATION  0.55f
#define DULL_VALUE       0.88f
#define LIGHT_SATURATION 0.75f

static void rgb_to_hsv(float r, float g, float b, float* h, float* s, float* v) {
    float hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = hi - lo;
    *v = hi;
    *s = hi > 0.0f ? d / hi : 0.0f;
    if (d <= 0.0f) { *h = 0.0f; return; }
    if (hi == r)      *h = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (hi == g) *h = (b - r) / d + 2.0f;
    else              *h = (r - g) / d + 4.0f;
    *h /= 6.0f;
}

static void hsv_to_rgb(float h, float s, float v, float* r, float* g, float* b) {
    int i = (int)(h * 6.0f) % 6;
    float f = h * 6.0f - (float)(int)(h * 6.0f), p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
    switch (i) {
        case 0: *r = v; *g = t; *b = p; break;
        case 1: *r = q; *g = v; *b = p; break;
        case 2: *r = p; *g = v; *b = t; break;
        case 3: *r = p; *g = q; *b = v; break;
        case 4: *r = t; *g = p; *b = v; break;
        default: *r = v; *g = p; *b = q; break;
    }
}

static void dull(SDL_Surface** surface) {
    SDL_Surface* s = SDL_ConvertSurfaceFormat(*surface, SDL_PIXELFORMAT_RGBA32, 0);
    if (!s) return;
    SDL_FreeSurface(*surface);
    *surface = s;
    Uint8* px = (Uint8*)s->pixels;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            Uint8* p = px + y * s->pitch + x * 4;
            if (!p[3]) continue;
            float h, sat, v, r, g, b;
            rgb_to_hsv(p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, &h, &sat, &v);
            int light = v > 0.85f && sat > 0.35f;
            sat *= light ? LIGHT_SATURATION : DULL_SATURATION;
            if (!light) v *= DULL_VALUE;
            hsv_to_rgb(h, sat, v, &r, &g, &b);
            p[0] = (Uint8)(r * 255.0f + 0.5f);
            p[1] = (Uint8)(g * 255.0f + 0.5f);
            p[2] = (Uint8)(b * 255.0f + 0.5f);
        }
}

// A hull, or a hull firing or coming apart: the sheets that repaint it.
static int is_hull_art(const char* path) {
    if (!strstr(path, "Foozle_2DS001")) return 0;
    return strstr(path, "Kla'ed/Base/") || strstr(path, "Designs - Base/") ||
           strstr(path, "/Weapons/PNGs/") || strstr(path, "/Destruction/PNGs/");
}

static int is_klaed_hull_art(const char* path) {
    return strstr(path, "Kla'ed/Base/") || strstr(path, "Kla'ed/Weapons/") ||
           strstr(path, "Kla'ed/Destruction/");
}

#define FLASHY "flashy:"

const char* sprite_flashy(const char* path) {
    static char ring[8][SPRITE_PATH_MAX];
    static int next = 0;
    if (!path) return NULL;
    char* out = ring[next];
    next = (next + 1) % 8;
    snprintf(out, SPRITE_PATH_MAX, FLASHY "%s", path);
    return out;
}

SDL_Texture* sprite_load(SDL_Renderer* renderer, const char* path) {
    if (!path) return NULL;

    for (int i = 0; i < cache_count; i++)
        if (!strcmp(cache[i].path, path)) return cache[i].texture;

    /* No room left. Building the texture anyway would leak it, so refuse and
       let the caller fall back to the shape it drew before there was art. */
    if (cache_count >= SPRITE_CACHE_MAX) {
        if (!cache_full_reported) {
            SDL_Log("sprite: cache full at %d sheets; %s and any others will "
                    "fall back to plain shapes", SPRITE_CACHE_MAX, path);
            cache_full_reported = 1;
        }
        return NULL;
    }

    if (!image_ready) {
        IMG_Init(IMG_INIT_PNG);
        image_ready = 1;
    }

    SDL_Texture* texture = NULL;
    int src_w = 0, src_h = 0;

    // A flashy ship's hull: the same file, its paint left as it came.
    int flashy = !strncmp(path, FLASHY, strlen(FLASHY));
    const char* file = flashy ? path + strlen(FLASHY) : path;
    SDL_Surface* surface = IMG_Load(file);
    if (surface && !flashy && is_hull_art(file)) {
        if (is_klaed_hull_art(file)) cold_grey(&surface);
        dull(&surface);
    }
    if (surface) {
        src_w = surface->w;
        src_h = surface->h;

        surface = fit_to_budget(surface);
        texture = SDL_CreateTextureFromSurface(renderer, surface);
        SDL_FreeSurface(surface);
        if (texture) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    } else {
        SDL_Log("sprite: could not load %s (%s)", path, IMG_GetError());
    }

    // Cached either way: a missing file should be reported once, not every frame.
    SpriteEntry* slot = &cache[cache_count++];
    snprintf(slot->path, sizeof(slot->path), "%s", path);
    slot->texture = texture;
    slot->src_w = src_w;
    slot->src_h = src_h;
    return texture;
}

int sprite_frame_at(Uint32 now, Uint32 since, int frames, int frame_ms) {
    if (frames <= 1 || frame_ms <= 0) return 0;
    return (int)(((now - since) / (Uint32)frame_ms) % (Uint32)frames);
}

void sprite_draw_frame(SDL_Renderer* renderer, SDL_Texture* texture,
                       int frame_w, int frame_h, int frame,
                       float cx, float cy, float scale, float angle,
                       SDL_Color color) {
    sprite_draw_frame_tail(renderer, texture, frame_w, frame_h, frame,
                           cx, cy, scale, angle, color, 1.0f);
}

void sprite_draw_frame_tail(SDL_Renderer* renderer, SDL_Texture* texture,
                            int frame_w, int frame_h, int frame,
                            float cx, float cy, float scale, float angle,
                            SDL_Color color, float keep) {
    if (!texture || keep <= 0.0f) return;
    if (keep > 1.0f) keep = 1.0f;

    /* Frame layouts are written against the file on disk. A sheet that was
       scaled down on load still divides the same way, so the sizes come from
       what was loaded rather than from the texture as it now stands. */
    int w = 0, h = 0;
    const SpriteEntry* entry = entry_for(texture);
    if (entry && entry->src_w > 0) {
        w = entry->src_w;
        h = entry->src_h;
    } else if (SDL_QueryTexture(texture, NULL, NULL, &w, &h) != 0) {
        return;
    }
    if (frame_w <= 0 || frame_h <= 0) { frame_w = w; frame_h = h; }

    int columns = w / frame_w;
    if (columns < 1) columns = 1;
    frame = ((frame % columns) + columns) % columns;

    // The art points up, which is a quarter turn ahead of a zero heading.
    float turn = angle + 1.5707963f;
    float ca = cosf(turn), sa = sinf(turn);
    float hw = frame_w * scale / 2.0f, hh = frame_h * scale / 2.0f;

    float u0 = (float)(frame * frame_w) / (float)w;
    float u1 = (float)((frame + 1) * frame_w) / (float)w;
    float v1 = (float)frame_h / (float)h;

    // Cropping drops the nose end: the top of the art, and the top of the quad.
    float top = hh - 2.0f * hh * keep;
    float v0 = v1 * (1.0f - keep);

    const float lx[4] = { -hw, +hw, +hw, -hw };
    const float ly[4] = { top, top, +hh, +hh };
    const float u[4]  = { u0, u1, u1, u0 };
    const float v[4]  = { v0, v0, v1, v1 };

    SDL_Vertex quad[4];
    for (int i = 0; i < 4; i++) {
        quad[i].position.x  = cx + lx[i] * ca - ly[i] * sa;
        quad[i].position.y  = cy + lx[i] * sa + ly[i] * ca;
        quad[i].tex_coord.x = u[i];
        quad[i].tex_coord.y = v[i];
        quad[i].color = color;
    }
    const int order[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(renderer, texture, quad, 4, order, 6);
}

void sprite_draw(SDL_Renderer* renderer, SDL_Texture* texture,
                 float cx, float cy, float scale, float angle) {
    sprite_draw_frame(renderer, texture, 0, 0, 0, cx, cy, scale, angle,
                      (SDL_Color){ 255, 255, 255, 255 });
}

int sprite_cache_count(void) {
    return cache_count;
}

int sprite_source_size(SDL_Texture* texture, int* w, int* h) {
    const SpriteEntry* entry = entry_for(texture);
    if (!entry || entry->src_w <= 0) {
        if (!texture || SDL_QueryTexture(texture, NULL, NULL, w, h) != 0) return 0;
        return 1;
    }
    if (w) *w = entry->src_w;
    if (h) *h = entry->src_h;
    return 1;
}

void sprite_shutdown(void) {
    for (int i = 0; i < cache_count; i++)
        if (cache[i].texture) SDL_DestroyTexture(cache[i].texture);
    memset(cache, 0, sizeof(cache));
    cache_count = 0;
    cache_full_reported = 0;

    if (image_ready) {
        IMG_Quit();
        image_ready = 0;
    }
}

void sprite_draw_region(SDL_Renderer* renderer, SDL_Texture* texture, SDL_Rect src,
                        float cx, float cy, float scale, float angle, SDL_Color color) {
    int w = 0, h = 0;
    if (!texture || !sprite_source_size(texture, &w, &h) || w <= 0 || h <= 0) return;
    float turn = angle + 1.5707963f;
    float ca = cosf(turn), sa = sinf(turn);
    float hw = src.w * scale / 2.0f, hh = src.h * scale / 2.0f;
    float u0 = (float)src.x / w, u1 = (float)(src.x + src.w) / w;
    float v0 = (float)src.y / h, v1 = (float)(src.y + src.h) / h;
    const float lx[4] = { -hw, +hw, +hw, -hw };
    const float ly[4] = { -hh, -hh, +hh, +hh };
    const float u[4]  = { u0, u1, u1, u0 };
    const float v[4]  = { v0, v0, v1, v1 };
    SDL_Vertex quad[4];
    for (int i = 0; i < 4; i++) {
        quad[i].position.x  = cx + lx[i] * ca - ly[i] * sa;
        quad[i].position.y  = cy + lx[i] * sa + ly[i] * ca;
        quad[i].tex_coord.x = u[i];
        quad[i].tex_coord.y = v[i];
        quad[i].color = color;
    }
    const int order[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(renderer, texture, quad, 4, order, 6);
}
