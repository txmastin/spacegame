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

    SDL_Surface* surface = IMG_Load(path);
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
