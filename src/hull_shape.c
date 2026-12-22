#include "hull_shape.h"
#include "ship.h"

#include <SDL_image.h>
#include <stdio.h>
#include <string.h>

#define SHAPES_MAX 40

typedef struct { int tried; char key[192]; HullShape shape; char engine[192]; } Slot;
static Slot slots[SHAPES_MAX];
static int slot_count = 0;

static SDL_Surface* load_rgba(const char* path) {
    SDL_Surface* raw = path ? IMG_Load(path) : NULL;
    if (!raw) return NULL;
    SDL_Surface* s = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(raw);
    return s;
}

// Where the flame lies in any frame of the engine sheet, and which frames are fullest.
static void read_engine(HullShape* h, const char* path) {
    SDL_Surface* s = load_rgba(path);
    if (!s) return;
    int frames = s->w / h->fw;
    int x0 = h->fw, y0 = h->fh, x1 = -1, y1 = -1;
    int lit[64] = { 0 };
    SDL_LockSurface(s);
    for (int y = 0; y < s->h && y < h->fh; y++) {
        Uint8* row = (Uint8*)s->pixels + y * s->pitch;
        for (int x = 0; x < s->w; x++) {
            if (row[x * 4 + 3] < 40) continue;
            int fx = x % h->fw;
            if (x / h->fw < 64) lit[x / h->fw]++;
            if (fx < x0) x0 = fx;
            if (fx > x1) x1 = fx;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    SDL_UnlockSurface(s);
    SDL_FreeSurface(s);
    if (x1 < x0 || frames < 1) return;
    h->engine_path = path;
    h->engine_frames = frames;
    h->flame = (SDL_Rect){ x0, y0, x1 - x0 + 1, y1 - y0 + 1 };
    // Some frames are the flame guttering, near empty: a jet uses the fullest.
    int best = 0, next = -1;
    for (int f = 1; f < frames && f < 64; f++) if (lit[f] > lit[best]) best = f;
    for (int f = 0; f < frames && f < 64; f++)
        if (f != best && (next < 0 || lit[f] > lit[next])) next = f;
    h->full_frames[0] = best;
    h->full_frames[1] = next < 0 ? best : next;
}

// Takes the surface (RGBA32) and keeps it as the white silhouette, or frees it.
static void read_hull(HullShape* h, SDL_Surface* s, int fw, int fh) {
    if (!s) return;
    h->fw = fw > 0 && fw < s->w ? fw : s->w;
    h->fh = fh > 0 && fh < s->h ? fh : s->h;
    h->solid = SDL_calloc((size_t)(h->fw * h->fh), 1);
    h->x0 = h->fw; h->y0 = h->fh; h->x1 = h->y1 = -1;
    SDL_LockSurface(s);
    for (int y = 0; y < s->h; y++) {
        Uint8* row = (Uint8*)s->pixels + y * s->pitch;
        for (int x = 0; x < s->w; x++) {
            Uint8* px = row + x * 4;
            if (x < h->fw && y < h->fh && px[3] > 60) {
                h->solid[y * h->fw + x] = 1;
                if (x < h->x0) h->x0 = x;
                if (x > h->x1) h->x1 = x;
                if (y < h->y0) h->y0 = y;
                if (y > h->y1) h->y1 = y;
            }
            px[0] = px[1] = px[2] = 255;   // keep the shape, lose the colour
        }
    }
    // Gaps between plates, closed in by the hull all round, count as hull: the
    // outline is the ship's outer edge. Whatever open space can't reach the
    // frame's border is such a gap.
    int n = h->fw * h->fh;
    unsigned char* outside = SDL_calloc((size_t)n, 1);
    int* stack = SDL_malloc(sizeof(int) * (size_t)(4 * n + 2 * (h->fw + h->fh)));   // each pixel once per neighbour
    int top = 0;
    for (int x = 0; x < h->fw; x++) { stack[top++] = x; stack[top++] = (h->fh - 1) * h->fw + x; }
    for (int y = 0; y < h->fh; y++) { stack[top++] = y * h->fw; stack[top++] = y * h->fw + h->fw - 1; }
    while (top > 0) {
        int i = stack[--top];
        if (i < 0 || i >= n || outside[i] || h->solid[i]) continue;
        outside[i] = 1;
        int x = i % h->fw, y = i / h->fw;
        if (x > 0)         stack[top++] = i - 1;
        if (x < h->fw - 1) stack[top++] = i + 1;
        if (y > 0)         stack[top++] = i - h->fw;
        if (y < h->fh - 1) stack[top++] = i + h->fw;
    }
    for (int i = 0; i < n; i++) {
        if (h->solid[i] || outside[i]) continue;
        h->solid[i] = 1;
        Uint8* px = (Uint8*)s->pixels + (i / h->fw) * s->pitch + (i % h->fw) * 4;
        px[3] = 255;
    }
    SDL_free(stack);
    SDL_free(outside);
    SDL_UnlockSurface(s);
    if (h->x1 < h->x0) { SDL_free(h->solid); h->solid = NULL; SDL_FreeSurface(s); return; }
    h->white = s;
}

static Slot* slot_for(const char* key) {
    for (int i = 0; i < slot_count; i++) if (!strcmp(slots[i].key, key)) return &slots[i];
    if (slot_count >= SHAPES_MAX) return NULL;
    Slot* slot = &slots[slot_count++];
    snprintf(slot->key, sizeof(slot->key), "%s", key);
    return slot;
}

static HullShape* finish(SDL_Renderer* r, Slot* slot) {
    HullShape* h = &slot->shape;
    if (!h->solid) return NULL;
    if (r && !h->silhouette && h->white) {
        h->silhouette = SDL_CreateTextureFromSurface(r, h->white);
        if (h->silhouette) {
            SDL_SetTextureBlendMode(h->silhouette, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(h->silhouette, SDL_ScaleModeNearest);
        }
    }
    return h;
}

HullShape* hull_shape_for(SDL_Renderer* r, const char* hull_path, int fw, int fh,
                          const char* engine_path) {
    if (!hull_path) return NULL;
    Slot* slot = slot_for(hull_path);
    if (!slot) return NULL;
    if (!slot->tried) {
        slot->tried = 1;
        read_hull(&slot->shape, load_rgba(hull_path), fw, fh);
        if (slot->shape.solid && engine_path) {
            snprintf(slot->engine, sizeof(slot->engine), "%s", engine_path);
            read_engine(&slot->shape, slot->engine);
        }
    }
    return finish(r, slot);
}

HullShape* hull_shape_of_pixels(SDL_Renderer* r, const char* key, SDL_Surface* pixels) {
    if (!key) return NULL;
    Slot* slot = slot_for(key);
    if (!slot) return NULL;
    if (!slot->tried && pixels) {
        slot->tried = 1;
        read_hull(&slot->shape, SDL_ConvertSurfaceFormat(pixels, SDL_PIXELFORMAT_RGBA32, 0), 0, 0);
    }
    return finish(r, slot);
}

HullShape* hull_shape(SDL_Renderer* r, int look) {
    if (look < 0 || look >= SHIP_LOOK_COUNT) return NULL;
    const SpriteSheet* hull = ship_look_hull(look);
    return hull_shape_for(r, hull->path, hull->frame_w, hull->frame_h, ship_look_engine(look));
}

int hull_shape_solid(const HullShape* h, int x, int y) {
    return h && x >= 0 && y >= 0 && x < h->fw && y < h->fh && h->solid[y * h->fw + x];
}

void hull_shape_point(const HullShape* h, float u, float v, float* ox, float* oy) {
    float tx = h->x0 + u * (h->x1 - h->x0), ty = h->y0 + v * (h->y1 - h->y0);
    float best = 1e9f, bx = tx, by = ty;
    for (int y = h->y0; y <= h->y1; y++)
        for (int x = h->x0; x <= h->x1; x++) {
            if (!h->solid[y * h->fw + x]) continue;
            float d = (x - tx) * (x - tx) + (y - ty) * (y - ty);
            if (d < best) { best = d; bx = (float)x; by = (float)y; }
        }
    *ox = bx + 0.5f - h->fw / 2.0f;
    *oy = by + 0.5f - h->fh / 2.0f;
}
