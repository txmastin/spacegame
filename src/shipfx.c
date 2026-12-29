#include "shipfx.h"
#include "sprite.h"
#include "pixel.h"
#include "vfx.h"
#include <stdio.h>
#include <string.h>

/* ---------- finding the sheets ---------- */

#define SHEET_PATH 256
#define HULLS_MAX  64

typedef struct {
    char path[SHEET_PATH];   // "" when the hull has none
    int  frame, frames, frame_ms;
    int  measured;
} HullSheet;

typedef struct {
    char hull[SHEET_PATH];
    HullSheet firing, wreck;
} HullFx;

static HullFx known[HULLS_MAX];
static int known_count = 0;

static int exists(const char* path) {
    SDL_RWops* f = SDL_RWFromFile(path, "rb");
    if (!f) return 0;
    SDL_RWclose(f);
    return 1;
}

/* From ".../<Pack>/Base/PNGs/Kla'ed - Scout - Base.png" (or the other packs'
   "Designs - Base"): the pack's folder, its file prefix and the hull's name. */
static int split_hull(const char* hull, char* dir, char* prefix, char* name) {
    const char* cut = strstr(hull, "/Designs - Base/PNGs/");
    if (!cut) cut = strstr(hull, "/Base/PNGs/");
    if (!cut) return 0;
    snprintf(dir, SHEET_PATH, "%.*s", (int)(cut - hull), hull);
    const char* file = strrchr(hull, '/') + 1;
    const char* dash = strstr(file, " - ");
    if (!dash) return 0;
    snprintf(prefix, 64, "%.*s", (int)(dash - file), file);
    const char* rest = dash + 3;
    const char* end = strstr(rest, " - Base.png");
    if (!end) end = strstr(rest, ".png");
    if (!end) return 0;
    snprintf(name, 64, "%.*s", (int)(end - rest), rest);
    return 1;
}

static void find(HullFx* fx) {
    char dir[SHEET_PATH], prefix[64], name[64], path[SHEET_PATH * 2];
    fx->firing.path[0] = fx->wreck.path[0] = '\0';
    if (!split_hull(fx->hull, dir, prefix, name)) return;

    snprintf(path, sizeof(path), "%s/Weapons/PNGs/%s - %s - Weapons.png", dir, prefix, name);
    if (exists(path)) snprintf(fx->firing.path, SHEET_PATH, "%.255s", path);

    // The packs name their wrecks three ways, spaces and all.
    static const char* const WRECK[] = {
        "%s/Destruction/PNGs/%s - %s - Destruction.png",
        "%s/Destruction/PNGs/%s - %s -  Destruction.png",
        "%s/Destruction/PNGs/%s - %s  -  Destruction.png",
        "%s/Destruction/PNGs/%s - %s.png",
    };
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof(path), WRECK[i], dir, prefix, name);
        if (exists(path)) { snprintf(fx->wreck.path, SHEET_PATH, "%.255s", path); break; }
    }
}

static HullFx* fx_of(const char* hull) {
    if (!hull) return NULL;
    for (int i = 0; i < known_count; i++)
        if (!strcmp(known[i].hull, hull)) return &known[i];
    if (known_count >= HULLS_MAX) return NULL;
    HullFx* fx = &known[known_count++];
    memset(fx, 0, sizeof(*fx));
    snprintf(fx->hull, SHEET_PATH, "%s", hull);
    find(fx);
    return fx;
}

/* Square frames in a row. The firing run plays in about half a second, the
   break-up in about a second, however many frames each was drawn with. */
static SDL_Texture* sheet(SDL_Renderer* r, HullSheet* s, int flashy, Uint32 cycle_ms) {
    if (!s->path[0]) return NULL;
    SDL_Texture* t = sprite_load(r, flashy ? sprite_flashy(s->path) : s->path);
    if (!t) return NULL;
    if (!s->measured) {
        int w = 0, h = 0;
        SDL_QueryTexture(t, NULL, NULL, &w, &h);
        s->measured = 1;
        s->frame = h > 0 ? h : 64;
        s->frames = h > 0 ? w / h : 1;
        if (s->frames < 1) s->frames = 1;
        int ms = (int)cycle_ms / s->frames;
        s->frame_ms = ms < 16 ? 16 : ms > 90 ? 90 : ms;
    }
    return t;
}

int shipfx_draw_firing(SDL_Renderer* r, const char* hull_path, int flashy,
                       float sx, float sy, float scale, float angle, Uint32 since_ms,
                       SDL_Color tint) {
    HullFx* fx = fx_of(hull_path);
    if (!fx) return 0;
    SDL_Texture* t = sheet(r, &fx->firing, flashy, 480);
    if (!t) return 0;
    int frame = (int)(since_ms / (Uint32)fx->firing.frame_ms);
    if (frame >= fx->firing.frames) return 0;
    sprite_draw_frame(r, t, fx->firing.frame, fx->firing.frame, frame, sx, sy, scale, angle, tint);
    return 1;
}

/* ---------- wrecks ---------- */

#define WRECKS_MAX SHIPFX_WRECKS_MAX

typedef struct {
    int    live;
    HullFx* fx;
    int    flashy;
    float  x, y, vx, vy, angle;
    Uint32 start;
    float  z, vz;
} Wreck;

static Wreck wrecks[WRECKS_MAX];

void shipfx_wreck(const char* hull_path, int flashy, float x, float y, float z,
                  float vx, float vy, float vz, float angle) {
    HullFx* fx = fx_of(hull_path);
    if (!fx || !fx->wreck.path[0]) return;
    Wreck* slot = &wrecks[0];
    for (int i = 0; i < WRECKS_MAX; i++) {
        if (!wrecks[i].live) { slot = &wrecks[i]; break; }
        if (wrecks[i].start < slot->start) slot = &wrecks[i];
    }
    *slot = (Wreck){ 1, fx, flashy, x, y, vx, vy, angle, SDL_GetTicks(), z, vz };
    // What is left of it, hanging in the dark a while after.
    vfx_height(z, 0.0f);
    vfx_spawn_for(VFX_SPACE, VFX_ASH_DRIFT, x, y, 0.0f, 0.45f, 2600);
}

void shipfx_draw_wrecks(SDL_Renderer* r, float ox, float oy) {
    for (int i = 0; i < WRECKS_MAX; i++) shipfx_draw_wreck(r, i, ox, oy);
}

int shipfx_wreck_where(int i, float* x, float* y, float* z, float* reach) {
    if (i < 0 || i >= WRECKS_MAX || !wrecks[i].live) return 0;
    const Wreck* w = &wrecks[i];
    float frames_gone = (SDL_GetTicks() - w->start) * 60.0f / 1000.0f;
    *x = w->x + w->vx * frames_gone;
    *y = w->y + w->vy * frames_gone;
    *z = w->z + w->vz * frames_gone;
    *reach = w->fx->wreck.frame * PIXEL_SCALE * 0.75f + 4.0f;
    return 1;
}

void shipfx_draw_wreck(SDL_Renderer* r, int i, float ox, float oy) {
    Uint32 now = SDL_GetTicks();
    if (i < 0 || i >= WRECKS_MAX) return;
    {
        Wreck* w = &wrecks[i];
        if (!w->live) return;
        SDL_Texture* t = sheet(r, &w->fx->wreck, w->flashy, 1000);
        if (!t) { w->live = 0; return; }
        Uint32 age = now - w->start;
        int frame = (int)(age / (Uint32)w->fx->wreck.frame_ms);
        if (frame >= w->fx->wreck.frames) { w->live = 0; return; }
        float frames_gone = age * 60.0f / 1000.0f;   // space moves a fixed amount a frame
        float x = w->x + w->vx * frames_gone - ox, y = w->y + w->vy * frames_gone - oy;
        sprite_draw_frame(r, t, w->fx->wreck.frame, w->fx->wreck.frame, frame, x, y,
                          PIXEL_SCALE, w->angle, (SDL_Color){ 255, 255, 255, 255 });
    }
}

void shipfx_clear(void) {
    memset(wrecks, 0, sizeof(wrecks));
}
