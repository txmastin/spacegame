#include "fp_view.h"
#include "station_map.h"
#include "station_draw.h"
#include "deck_art.h"
#include "foe.h"
#include "combat.h"
#include "vfx.h"
#include "view.h"
#include "camera.h"
#include "ui.h"
#include "retro.h"
#include "people.h"
#include "clock.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- the measures ---- */

#define COARSE      3        // screen pixels to one of the view's
#define ART         16       // art pixels to a tile, and to a unit of height
#define WALL_H      2.4f     // how high the walls stand, in tiles
#define EYE_H       1.32f    // and your eye
#define SPRITE_ART  20.0f    // art pixels to a tile, standing things: people about 1.6 tall
#define FOG_FAR     17.0f    // tiles: about as far as the lamps reach
#define CAVE_FOG    10.0f    // and in a cave, by what you carry
#define NEAR_CLIP   0.12f
#define FRONT_AT    2.0f     // how far ahead your own blows and casts are shown
#define COLUMNS     4096     // the walls round you, a ray each this many to the turn

/* ---- what is baked from a floor, once ---- */

#define BAKE_SLOTS  2        // split screen: two floors at once
#define PIECE_MAX   1600
#define PIECE_W     64       // a standing piece's cell, art pixels
#define PIECE_H     80
#define PAGE        2048
#define PAGE_H      4096

typedef struct { float x, y; int cx, cy; float ax; } Piece;

typedef struct {
    int map;
    unsigned serial;
    int used;                // frame it was last wanted, to pick one to reuse
    int w, h;                // tiles
    Uint32* floor;           // w*ART by h*ART, the deck from above, the walls' fronts too
    short* face_x;           // each solid tile: the column of wall front it shows, or -1
    short* face_y;           //   and that front's upper row
    int cave;
    Uint32 ceil[ART * ART];
    Uint32 wall[2][ART * 2 * ART];   // a run of wall front, two rows tall: two middles
    Uint32 gate[2][ART * 2 * ART];   // a way out: a lift door in it, or (a cave) its arch's two columns
    float fog;               // how far you can see: a cave has only the light you carry
    SDL_Texture* page;       // the standing pieces
    Uint32* page_pix;        // the same, read back: PAGE wide, page_rows down
    int page_rows;
    Piece pieces[PIECE_MAX];
    int piece_count;
} Bake;

static Bake bakes[BAKE_SLOTS] = { { .map = -1 }, { .map = -1 } };
static SDL_Renderer* baked_for = NULL;
static int frame_no = 0;

/* ---- the picture ---- */

static SDL_Texture* scene = NULL;   // the picture, cast and drawn here
static SDL_Texture* cells = NULL;   // this frame's sprites, drawn by their own code, then read back
static Uint32* cell_pix = NULL;     // CELLS_W wide, read back down to cell_rows
static int cell_rows = 0;
static int pic_w = 0, pic_h = 0;
static Uint32* pix = NULL;
static float* zbuf = NULL;          // how far along each pixel's ray its nearest thing is
static int premultiplied = 0;
#define CELLS_W 1024

/* The eye, as of the last view drawn (the overlay projects by it): where
   it is, the level way it looks (dir) and its right, and in 3D the way it
   looks (fwd) and its up, tilted by the pitch. Heights are z, up. */
static float eye_x, eye_y, dir_x, dir_y, right_x, right_y, focal;
static float pitch_c, pitch_s;      // cos and sin of the pitch
static float fwd_x, fwd_y, fwd_z, up_x, up_y, up_z;

static void free_bake(Bake* b) {
    free(b->floor);
    free(b->face_x);
    free(b->face_y);
    free(b->page_pix);
    if (b->page) SDL_DestroyTexture(b->page);
    memset(b, 0, sizeof(*b));
    b->map = -1;
}

// A page drawn on clear: laid on premultiplied, so its edges come out right.
static SDL_Texture* make_page(SDL_Renderer* r, int w, int h) {
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if (!t) return NULL;
    SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
    SDL_BlendMode pre = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                                                   SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ONE,
                                                   SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    premultiplied = SDL_SetTextureBlendMode(t, pre) == 0;
    if (!premultiplied) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}

static void clear_target(SDL_Renderer* r) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}

// A cursed cave's pools are open water, at the ground; anywhere else nothing is solid rock.
static int solid_at(int x, int y) {
    TileKind k = station_map_kind(x, y);
    return k == TILE_WALL || k == TILE_FACE || (k == TILE_VOID && !station_map_is_cave());
}

// A way out in the wall: 1 or 2 for which of its columns, else 0.
static int gate_at(int x, int y) {
    int ex, ey;
    if (station_map_cave_exit(&ex, &ey))
        return (x == ex || x == ex + 1) && (y == ey || y == ey + 1) ? 1 + (x - ex) : 0;
    int pi = station_map_portal_at(x, y);
    if (pi < 0) return 0;
    const StationPortal* p = station_map_portal_in(station_map_current(), pi);
    return p && p->kind != PORTAL_HATCH && p->kind != PORTAL_TELEPORT && p->kind != PORTAL_HELM && p->kind != PORTAL_SEAT;
}

/* Everything of the floor drawn by the deck's own code at a quarter scale
   -- one screen pixel to an art pixel -- into `scratch`, and read back. */
static void bake_floor(SDL_Renderer* r, SDL_Texture* scratch, Bake* b) {
    const int CH = 1024 / ART;   // tiles a side, a chunk
    b->floor = calloc((size_t)b->w * ART * b->h * ART, sizeof(Uint32));
    Uint32* buf = malloc(1024 * 1024 * sizeof(Uint32));
    if (!b->floor || !buf) { free(buf); return; }
    for (int y0 = 0; y0 < b->h; y0 += CH)
        for (int x0 = 0; x0 < b->w; x0 += CH) {
            SDL_SetRenderTarget(r, scratch);
            clear_target(r);
            SDL_RenderSetScale(r, 1.0f / TILE_SCALE, 1.0f / TILE_SCALE);
            int x1 = x0 + CH - 1, y1 = y0 + CH - 1;
            for (int y = y0; y <= y1 && y < b->h; y++)
                for (int x = x0; x <= x1 && x < b->w; x++) {
                    /* Everything, the walls' fronts too: they are read back for
                       the walls. A doorway through a front is walked through, so
                       its deck is the deck in front of it. */
                    int row = station_map_face_row(x, y);
                    int ty = station_map_kind(x, y) == TILE_DOOR && row && !station_map_is_cave() ? y + 3 - row : y;
                    deck_art_tile(r, x, ty, (x - x0) * TILE_SCREEN, (y - y0) * TILE_SCREEN);
                }
            deck_art_marks(r, x0, y0, x1, y1, x0 * TILE_SCREEN, y0 * TILE_SCREEN);
            if (!station_map_is_away())   // the shops' plates, by their doors
                station_draw_placards_at(r, x0 * TILE_SCREEN, y0 * TILE_SCREEN, 1024 * TILE_SCALE, 1024 * TILE_SCALE);
            SDL_RenderSetScale(r, 1.0f, 1.0f);
            SDL_Rect all = { 0, 0, 1024, 1024 };
            if (SDL_RenderReadPixels(r, &all, SDL_PIXELFORMAT_ARGB8888, buf, 1024 * 4) != 0) continue;
            int fw = b->w * ART;
            for (int py = 0; py < 1024 && y0 * ART + py < b->h * ART; py++)
                for (int px = 0; px < 1024 && x0 * ART + px < fw; px++)
                    b->floor[(y0 * ART + py) * fw + x0 * ART + px] = buf[py * 1024 + px] | 0xFF000000u;
        }
    free(buf);
}

// A small piece drawn by `draw` into the corner of scratch, read into `out`.
static void bake_small(SDL_Renderer* r, SDL_Texture* scratch, Uint32* out, int w, int h,
                       void (*draw)(SDL_Renderer*, int, int, int), int x, int y) {
    SDL_SetRenderTarget(r, scratch);
    clear_target(r);
    SDL_RenderSetScale(r, 1.0f / TILE_SCALE, 1.0f / TILE_SCALE);
    draw(r, x, y, 0);
    SDL_RenderSetScale(r, 1.0f, 1.0f);
    SDL_Rect area = { 0, 0, w, h };
    SDL_RenderReadPixels(r, &area, SDL_PIXELFORMAT_ARGB8888, out, w * 4);
    for (int i = 0; i < w * h; i++) out[i] |= 0xFF000000u;
}

static int sample_x, sample_y;   // a wall front of the floor's, for its style
static void draw_wall_m(SDL_Renderer* r, int x, int y, int v) {
    (void)v;
    deck_art_wall_face(r, x, y, 1, 0, 0, 0);
    deck_art_wall_face(r, x, y, 2, 0, 0, TILE_SCREEN);
}
static void draw_wall_m2(SDL_Renderer* r, int x, int y, int v) {
    (void)v;
    deck_art_wall_face(r, x, y, 1, 1, 0, 0);
    deck_art_wall_face(r, x, y, 2, 1, 0, TILE_SCREEN);
}
static void draw_gate(SDL_Renderer* r, int x, int y, int v) {
    draw_wall_m(r, x, y, v);
    deck_art_gate_face(r, x, y, 1, 0, 0);
    deck_art_gate_face(r, x, y, 2, 0, TILE_SCREEN);
}
static void draw_ceil(SDL_Renderer* r, int x, int y, int v) { (void)v; deck_art_ceiling(r, x, y, 0, 0); }

/* A cave's own pieces, as its tiles draw them: a column of wall front (its
   two rows), the same at the way out with the arch over it, and a stretch of
   rock top for the roof. */
static void draw_tile_front(SDL_Renderer* r, int x, int y, int v) {
    (void)v;
    deck_art_tile(r, x, y, 0, 0);
    deck_art_tile(r, x, y + 1, 0, TILE_SCREEN);
}
// The arch reaches up over the wall's top too: all three rows of it, from the top.
static void draw_arch(SDL_Renderer* r, int x, int y, int v) {
    (void)v;
    deck_art_tile(r, x, y - 1, 0, 0);
    deck_art_tile(r, x, y, 0, TILE_SCREEN);
    deck_art_tile(r, x, y + 1, 0, 2 * TILE_SCREEN);
    deck_art_marks(r, x - 1, y - 2, x + 1, y + 1, x * TILE_SCREEN, (y - 1) * TILE_SCREEN);
}

// The arch's three rows, squeezed into a wall's two.
static void bake_arch(SDL_Renderer* r, SDL_Texture* scratch, Uint32* out, int x, int y) {
    Uint32 tall[ART * 3 * ART];
    bake_small(r, scratch, tall, ART, 3 * ART, draw_arch, x, y);
    for (int v = 0; v < 2 * ART; v++)
        for (int u = 0; u < ART; u++) out[v * ART + u] = tall[(v * 3 / 2) * ART + u];
}
static void draw_tile(SDL_Renderer* r, int x, int y, int v) { (void)v; deck_art_tile(r, x, y, 0, 0); }

static int is_kind(int x, int y, TileKind k) { return station_map_kind(x, y) == k; }

static void bake_cave(SDL_Renderer* r, SDL_Texture* scratch, Bake* b) {
    // Two columns of front, apart, for the walls; plain middles where there are.
    int found = 0, fx[2] = { -1, -1 }, fy[2] = { 0, 0 }, ex, ey;
    if (!station_map_cave_exit(&ex, &ey)) ex = ey = -10;
    for (int y = 0; y < b->h && found < 2; y++)
        for (int x = 0; x < b->w && found < 2; x++) {
            if (!is_kind(x, y, TILE_FACE) || station_map_face_row(x, y) != 1 || !is_kind(x, y + 1, TILE_FACE)) continue;
            if (!is_kind(x - 1, y, TILE_FACE) || !is_kind(x + 1, y, TILE_FACE)) continue;
            if (abs(x - ex) <= 2 && abs(y - ey) <= 1) continue;
            if (found == 1 && abs(x - fx[0]) < 3 && y == fy[0]) continue;
            fx[found] = x; fy[found] = y; found++;
        }
    if (found == 0) { fx[0] = ex; fy[0] = ey; }
    if (found < 2) { fx[1] = fx[0]; fy[1] = fy[0]; }
    bake_small(r, scratch, b->wall[0], ART, 2 * ART, draw_tile_front, fx[0], fy[0]);
    bake_small(r, scratch, b->wall[1], ART, 2 * ART, draw_tile_front, fx[1], fy[1]);
    if (ex >= 0) {
        bake_arch(r, scratch, b->gate[0], ex, ey);
        bake_arch(r, scratch, b->gate[1], ex + 1, ey);
    } else {
        memcpy(b->gate[0], b->wall[0], sizeof(b->gate[0]));
        memcpy(b->gate[1], b->wall[0], sizeof(b->gate[1]));
    }
    // The roof: rock top, from a stretch of it the tiles draw (near open ground, no front below).
    for (int y = 0; y < b->h; y++)
        for (int x = 0; x < b->w; x++) {
            if (!is_kind(x, y, TILE_WALL) || !is_kind(x, y + 1, TILE_WALL) || !is_kind(x, y + 2, TILE_WALL) ||
                !is_kind(x, y + 3, TILE_WALL) || !is_kind(x, y + 4, TILE_FACE)) continue;
            bake_small(r, scratch, b->ceil, ART, ART, draw_tile, x, y);
            if (b->ceil[(ART / 2) * ART + ART / 2] & 0x00FFFFFFu) return;
        }
}

/* Which wall front a solid tile shows: its own, if it is one; the one at
   the foot of its wall, if it is a wall's top; else the nearest along the
   row that has one (the sides and backs of walls have no art of their own). */
static int own_front(int x, int y) {
    for (int k = 0; k <= 8; k++) {
        TileKind t = station_map_kind(x, y + k);
        if (t == TILE_FACE || (t == TILE_DOOR && station_map_face_row(x, y + k))) {
            int row = station_map_face_row(x, y + k);
            int top = y + k - (row > 1 ? row - 1 : 0);
            return station_map_face_row(x, top) == 1 ? top : -1;
        }
        if (t != TILE_WALL && t != TILE_VOID) return -1;
    }
    return -1;
}

static void find_fronts(Bake* b) {
    size_t n = (size_t)b->w * b->h;
    b->face_x = malloc(n * sizeof(short));
    b->face_y = malloc(n * sizeof(short));
    if (!b->face_x || !b->face_y) { free(b->face_x); free(b->face_y); b->face_x = b->face_y = NULL; return; }
    for (int y = 0; y < b->h; y++)
        for (int x = 0; x < b->w; x++) {
            int i = y * b->w + x;
            b->face_x[i] = b->face_y[i] = -1;
            if (!solid_at(x, y)) continue;
            for (int d = 0; d <= 4; d++) {
                int got = -1, gx = x;
                for (int side = -1; side <= 1 && got < 0; side += 2) {
                    gx = x + d * side;
                    if (gx < 0 || gx >= b->w) continue;
                    got = own_front(gx, y);
                    if (d == 0) break;
                }
                if (got >= 0) { b->face_x[i] = (short)gx; b->face_y[i] = (short)got; break; }
            }
        }
}

// The standing pieces, each into its own cell, at the same quarter scale.
static void bake_pieces(SDL_Renderer* r, Bake* b) {
    b->page = make_page(r, PAGE, PAGE_H);
    if (!b->page) return;
    SDL_SetRenderTarget(r, b->page);
    clear_target(r);
    int cx = 0, cy = 0;
    for (int y = 0; y < b->h; y++)
        for (int x = 0; x < b->w; x++) {
            int wide;
            if (!deck_art_has_standing(x, y, &wide) || b->piece_count >= PIECE_MAX) continue;
            if (cx + PIECE_W > PAGE) { cx = 0; cy += PIECE_H; }
            if (cy + PIECE_H > PAGE_H) return;
            Piece* p = &b->pieces[b->piece_count++];
            p->x = x + wide * 0.5f;
            p->y = y + 0.5f;
            p->cx = cx; p->cy = cy;
            p->ax = 16.0f + wide * 8.0f;
            SDL_RenderSetScale(r, 1.0f / TILE_SCALE, 1.0f / TILE_SCALE);
            SDL_Rect clip = { cx * TILE_SCALE, cy * TILE_SCALE, PIECE_W * TILE_SCALE, PIECE_H * TILE_SCALE };
            SDL_RenderSetClipRect(r, &clip);
            deck_art_standing(r, x, y, x * TILE_SCREEN - (cx + 16) * TILE_SCALE, y * TILE_SCREEN - (cy + 48) * TILE_SCALE);
            SDL_RenderSetClipRect(r, NULL);
            SDL_RenderSetScale(r, 1.0f, 1.0f);
            cx += PIECE_W;
        }
}

// What has been drawn into the top `rows` of a page, back in memory.
static Uint32* read_page(SDL_Renderer* r, SDL_Texture* page, int w, int rows) {
    if (rows <= 0) return NULL;
    Uint32* out = malloc((size_t)w * rows * sizeof(Uint32));
    if (!out) return NULL;
    SDL_SetRenderTarget(r, page);
    SDL_Rect area = { 0, 0, w, rows };
    if (SDL_RenderReadPixels(r, &area, SDL_PIXELFORMAT_ARGB8888, out, w * 4) != 0) { free(out); return NULL; }
    return out;
}

static Bake* bake_for(SDL_Renderer* r) {
    if (baked_for != r) {   // a new renderer took the old textures with it
        for (int i = 0; i < BAKE_SLOTS; i++) { bakes[i].page = NULL; free_bake(&bakes[i]); }
        scene = cells = NULL;
        pic_w = pic_h = 0;
        baked_for = r;
    }
    int map = station_map_current();
    unsigned serial = station_map_made_serial(map);
    for (int i = 0; i < BAKE_SLOTS; i++)
        if (bakes[i].map == map && bakes[i].serial == serial) { bakes[i].used = frame_no; return &bakes[i]; }
    Bake* b = &bakes[0];
    for (int i = 1; i < BAKE_SLOTS; i++) if (bakes[i].used < b->used) b = &bakes[i];
    free_bake(b);
    b->map = map;
    b->serial = serial;
    b->used = frame_no;
    b->w = station_map_width();
    b->h = station_map_height();

    SDL_Texture* was = SDL_GetRenderTarget(r);
    SDL_Texture* scratch = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 1024, 1024);
    if (scratch) {
        bake_floor(r, scratch, b);
        sample_x = sample_y = -1;
        for (int y = 0; y < b->h && sample_x < 0; y++)
            for (int x = 0; x < b->w && sample_x < 0; x++)
                if (station_map_kind(x, y) == TILE_FACE) { sample_x = x; sample_y = y; }
        if (sample_x < 0) sample_x = sample_y = 0;
        b->fog = FOG_FAR;
        b->cave = station_map_is_cave();
        if (b->cave) {
            b->fog = CAVE_FOG;
            bake_cave(r, scratch, b);
        } else {
            bake_small(r, scratch, b->wall[0], ART, 2 * ART, draw_wall_m, sample_x, sample_y);
            bake_small(r, scratch, b->wall[1], ART, 2 * ART, draw_wall_m2, sample_x, sample_y);
            bake_small(r, scratch, b->gate[0], ART, 2 * ART, draw_gate, sample_x, sample_y);
            memcpy(b->gate[1], b->gate[0], sizeof(b->gate[1]));
            bake_small(r, scratch, b->ceil, ART, ART, draw_ceil, sample_x, sample_y);
        }
        SDL_DestroyTexture(scratch);
    }
    find_fronts(b);
    bake_pieces(r, b);
    if (b->page && b->piece_count) {
        const Piece* last = &b->pieces[b->piece_count - 1];
        b->page_rows = last->cy + PIECE_H;
        b->page_pix = read_page(r, b->page, PAGE, b->page_rows);
        if (!b->page_pix) b->piece_count = 0;
    }
    SDL_SetRenderTarget(r, was);
    return b;
}

/* ---- casting ---- */

static float fog_now = FOG_FAR;
static float light_top = 1.0f;   // the lights down at night
static int light_of(float d) {
    float l = 1.12f - d / fog_now;
    if (l < 0.10f) l = 0.10f;
    if (l > 1.0f) l = 1.0f;
    return (int)(l * light_top * 256.0f);
}

static Uint32 shade(Uint32 c, int l) {
    Uint32 rb = ((c & 0x00FF00FFu) * (Uint32)l >> 8) & 0x00FF00FFu;
    Uint32 g = ((c & 0x0000FF00u) * (Uint32)l >> 8) & 0x0000FF00u;
    return 0xFF000000u | rb | g;
}

static int ensure_picture(SDL_Renderer* r) {
    int w = VIEW_WIDTH / COARSE, h = VIEW_HEIGHT / COARSE;
    if (w == pic_w && h == pic_h && scene && cells) return 1;
    if (scene) SDL_DestroyTexture(scene);
    if (!cells) cells = make_page(r, CELLS_W, CELLS_W);
    free(pix); free(zbuf);
    scene = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
    pix = malloc((size_t)w * h * sizeof(Uint32));
    zbuf = malloc((size_t)w * h * sizeof(float));
    if (!scene || !cells || !pix || !zbuf) { pic_w = pic_h = 0; return 0; }
    SDL_SetTextureScaleMode(scene, SDL_ScaleModeNearest);
    pic_w = w; pic_h = h;
    return 1;
}

/* The walls all the way round, a ray each way along the deck: how far, and
   what is struck there. Each pixel's own ray then needs only its way round
   and how steeply it climbs or falls. */
typedef struct { float dist; short fx, fy; unsigned char u, gate, side, var; } Column;
static Column columns[COLUMNS];

static void cast_round(const Bake* b) {
    for (int i = 0; i < COLUMNS; i++) {
        float a = (i + 0.5f) * (6.2831853f / COLUMNS);
        float rx = cosf(a), ry = sinf(a);
        int mx = (int)floorf(eye_x), my = (int)floorf(eye_y);
        float ddx = rx == 0.0f ? 1e30f : fabsf(1.0f / rx), ddy = ry == 0.0f ? 1e30f : fabsf(1.0f / ry);
        int stx = rx < 0 ? -1 : 1, sty = ry < 0 ? -1 : 1;
        float sdx = rx < 0 ? (eye_x - mx) * ddx : (mx + 1.0f - eye_x) * ddx;
        float sdy = ry < 0 ? (eye_y - my) * ddy : (my + 1.0f - eye_y) * ddy;
        int side = 0, hit = 0;
        for (int n = 0; n < 128 && !hit; n++) {
            if (sdx < sdy) { sdx += ddx; mx += stx; side = 0; }
            else           { sdy += ddy; my += sty; side = 1; }
            hit = solid_at(mx, my);
        }
        Column* c = &columns[i];
        if (!hit) { c->dist = 1e30f; continue; }
        float d = side == 0 ? sdx - ddx : sdy - ddy;   // along a ray of length 1: the distance itself
        float wx = side == 0 ? eye_y + d * ry : eye_x + d * rx;
        wx -= floorf(wx);
        int u = (int)(wx * ART);
        if (u > ART - 1) u = ART - 1;
        // Left to right as you see it: east along a front seen from the south.
        if ((side == 0 && rx < 0) || (side == 1 && ry > 0)) u = ART - 1 - u;
        c->dist = d > 0.01f ? d : 0.01f;
        c->u = (unsigned char)u;
        c->side = (unsigned char)side;
        c->gate = b->cave ? (unsigned char)gate_at(mx, my) : 0;
        c->fx = c->fy = -1;
        if (b->face_x && mx >= 0 && my >= 0 && mx < b->w && my < b->h) {
            c->fx = b->face_x[my * b->w + mx];
            c->fy = b->face_y[my * b->w + mx];
        }
        c->var = (unsigned char)((side == 0 ? my : mx) & 1);
    }
}

// atan2, close enough to pick one of COLUMNS rays (about 1e-5 out).
static float fast_atan2(float y, float x) {
    float ax = fabsf(x), ay = fabsf(y);
    float mn = ax < ay ? ax : ay, mx = ax < ay ? ay : ax;
    if (mx < 1e-20f) return 0.0f;
    float a = mn / mx, s = a * a;
    float r = ((((-0.0134804f * s + 0.0574773f) * s - 0.1212391f) * s + 0.1956359f) * s - 0.3329946f) * s * a + a;
    if (ay > ax) r = 1.5707963f - r;
    if (x < 0) r = 3.1415927f - r;
    return y < 0 ? -r : r;
}

/* Each pixel: its ray is fwd + right * a + up * b. Along the deck that goes
   (fwd's level part) * (cos p - b sin p) + right * a, climbing sin p + b cos p
   for each step of the ray. The deck, the ceiling or the wall round that way:
   whichever it meets first. */
static void cast(const Bake* b) {
    int W = pic_w, H = pic_h, fw = b->w * ART, fh = b->h * ART;
    float yaw = atan2f(dir_y, dir_x);
    cast_round(b);
    for (int y = 0; y < H; y++) {
        float bb = (H * 0.5f - (y + 0.5f)) / focal;
        float f = pitch_c - bb * pitch_s;      // how much of the ray goes ahead, level
        float rz = pitch_s + bb * pitch_c;     // and how much it climbs
        Uint32* row = pix + y * W;
        float* zrow = zbuf + y * W;
        for (int x = 0; x < W; x++) {
            float a = (x + 0.5f - W * 0.5f) / focal;
            float hx = dir_x * f + right_x * a, hy = dir_y * f + right_y * a;   // the level part
            float L = sqrtf(hx * hx + hy * hy);
            float ang = yaw + fast_atan2(a, f);
            int ci = (int)(ang * (COLUMNS / 6.2831853f) + COLUMNS * 4.0f) & (COLUMNS - 1);
            const Column* c = &columns[ci];
            float wall_s = L > 1e-6f ? c->dist / L : 1e30f;   // how far along the ray the wall is
            Uint32 col;
            float s;
            if (rz < 0.0f && -EYE_H / rz < wall_s) {
                s = -EYE_H / rz;
                float fx = (eye_x + hx * s) * ART, fy = (eye_y + hy * s) * ART;
                int tx = (int)fx, ty = (int)fy;
                col = (fx >= 0 && fy >= 0 && tx < fw && ty < fh && b->floor) ? b->floor[ty * fw + tx] : 0xFF101014u;
                col = shade(col, light_of(s * L));
            } else if (rz > 0.0f && (WALL_H - EYE_H) / rz < wall_s) {
                s = (WALL_H - EYE_H) / rz;
                int tx = (int)((eye_x + hx * s) * ART + 65536.0f), ty = (int)((eye_y + hy * s) * ART + 65536.0f);
                col = shade(b->ceil[(ty & (ART - 1)) * ART + (tx & (ART - 1))], light_of(s * L) * 3 / 4);
            } else if (wall_s < 1e29f) {
                s = wall_s;
                float h = EYE_H + rz * s;
                int v = (int)((WALL_H - h) / WALL_H * 2 * ART);
                if (v < 0) v = 0;
                if (v > 2 * ART - 1) v = 2 * ART - 1;
                int l = light_of(c->dist);
                if (c->side) l = l * 13 / 16;
                if (!c->gate && c->fy >= 0 && b->floor)
                    col = b->floor[(c->fy * ART + v) * fw + c->fx * ART + c->u];
                else
                    col = (c->gate ? b->gate[c->gate - 1] : b->wall[c->var])[v * ART + c->u];
                col = shade(col, l);
            } else {
                s = 1e30f;
                col = 0xFF000000u;
            }
            row[x] = col;
            zrow[x] = s;
        }
    }
}

/* ---- sprites ---- */

typedef struct {
    const Uint32* pixels;    // its page, read back
    int stride;
    int cx, cy, cw, ch;      // its cell
    float ax, ay;            // the cell's point that stands at...
    float x, y, h;           // ...this spot, this high
    float depth;
    int facing_eye;          // turned full to the eye (an effect), not standing upright
    int front;               // close in front of you: over everything
    int lie;                 // SPRITE_STAND, or set in the deck's way: a door's panel, a ship's plane
    float unit_u, unit_v;    // art pixels to a tile, across and up its art
} Sprite;

enum { SPRITE_STAND, SPRITE_WALL, SPRITE_FLAT };   // turned to you; across the deck east-west, upright; flat, a little up

#define SPRITE_MAX 1200
static Sprite sprites[SPRITE_MAX];
static int sprite_count;

static Sprite* add_sprite(const Uint32* pixels, int stride, int cx, int cy, int cw, int ch, float ax, float ay,
                          float x, float y, float h) {
    if (sprite_count >= SPRITE_MAX || !pixels) return NULL;
    float rx = x - eye_x, ry = y - eye_y;
    float d = hypotf(rx, ry);
    if (d > FOG_FAR * 1.6f) return NULL;
    // Behind you, whichever way you look up or down: not drawn.
    float rz = h + ch / SPRITE_ART * 0.5f - EYE_H;
    float reach = (cw > ch ? cw : ch) / SPRITE_ART;
    if (rx * fwd_x + ry * fwd_y + rz * fwd_z < -reach) return NULL;
    Sprite* s = &sprites[sprite_count++];
    *s = (Sprite){ pixels, stride, cx, cy, cw, ch, ax, ay, x, y, h, d, 0, 0, SPRITE_STAND, SPRITE_ART, SPRITE_ART };
    return s;
}

// Which of its sides something facing `f` has toward you, seen from the eye.
static Facing seen_side(Facing f, float x, float y) {
    float vx = x - eye_x, vy = y - eye_y;
    float hx = f == FACE_RIGHT ? 1.0f : f == FACE_LEFT ? -1.0f : 0.0f;
    float hy = f == FACE_DOWN ? 1.0f : f == FACE_UP ? -1.0f : 0.0f;
    float along = hx * vx + hy * vy, across = hx * -vy + hy * vx;   // away from you; to your right
    if (fabsf(along) >= fabsf(across)) return along > 0.0f ? FACE_UP : FACE_DOWN;
    return across > 0.0f ? FACE_RIGHT : FACE_LEFT;
}

#define CELL_W 48
#define CELL_H 64
static int cell_x, cell_y, cell_row_h;

// Room for one more of this frame's cells. 0 when the page is full.
static int next_cell(int w, int h, int* cx, int* cy) {
    if (cell_x + w > CELLS_W) { cell_x = 0; cell_y += cell_row_h; cell_row_h = 0; }
    if (cell_y + h > CELLS_W || w > CELLS_W) return 0;
    *cx = cell_x; *cy = cell_y;
    cell_x += w;
    if (h > cell_row_h) cell_row_h = h;
    return 1;
}

static void begin_cell(SDL_Renderer* r, int cx, int cy, int w, int h) {
    SDL_RenderSetScale(r, 1.0f / TILE_SCALE, 1.0f / TILE_SCALE);
    SDL_Rect clip = { cx * TILE_SCALE, cy * TILE_SCALE, w * TILE_SCALE, h * TILE_SCALE };
    SDL_RenderSetClipRect(r, &clip);
}

static void end_cell(SDL_Renderer* r) {
    SDL_RenderSetClipRect(r, NULL);
    SDL_RenderSetScale(r, 1.0f, 1.0f);
}

typedef struct { int cx, cy, cw, ch; float ax, ay, x, y, h; int facing_eye, front, lie; float unit_u, unit_v; int sit; } Pending;

static void gather(SDL_Renderer* r, const Bake* b, const Walker* others, const Appearance* looks, int n) {
    sprite_count = 0;
    for (int i = 0; i < b->piece_count; i++) {
        const Piece* p = &b->pieces[i];
        add_sprite(b->page_pix, PAGE, p->cx, p->cy, PIECE_W, PIECE_H, p->ax, 64.0f, p->x, p->y, 0.0f);
    }

    // This frame's: foes, the other player, and effects, each drawn by its own code.
    static Pending pend[SPRITE_MAX];
    int np = 0;
    SDL_SetRenderTarget(r, cells);
    clear_target(r);
    cell_x = cell_y = cell_row_h = 0;
    for (int i = 0; i < foe_count() && np < SPRITE_MAX; i++) {
        float tx, ty;
        Facing facing;
        int down, cx, cy;
        if (!station_draw_foe_spot(i, &tx, &ty, &facing, &down)) continue;
        float wx = tx + 0.5f, wy = ty + 0.5f;
        if (hypotf(wx - eye_x, wy - eye_y) > FOG_FAR * 1.6f) continue;
        if (!next_cell(CELL_W, CELL_H, &cx, &cy)) break;
        begin_cell(r, cx, cy, CELL_W, CELL_H);
        station_draw_foe_at(r, i, (int)(tx + 0.5f), (int)(ty + 0.5f), (cx + 16) * TILE_SCALE, (cy + 44) * TILE_SCALE,
                            seen_side(facing, wx, wy), down);
        end_cell(r);
        pend[np++] = (Pending){ cx, cy, CELL_W, CELL_H, 24.0f, 60.0f, wx, wy, 0.0f, 0, 0, 0, SPRITE_ART, SPRITE_ART, 0 };
    }
    /* The doors in sight, as they stand now: a panel flush with the wall's
       front, shut or sliding. A wide way in has none. */
    int ex = (int)eye_x, ey = (int)eye_y, far = (int)fog_now + 2;
    for (int y = ey - far; y <= ey + far && np < SPRITE_MAX; y++)
        for (int x = ex - far; x <= ex + far && np < SPRITE_MAX; x++) {
            if (station_map_kind(x, y) != TILE_DOOR || station_map_face_row(x, y) != 1) continue;
            int cx, cy;
            if (!next_cell(ART, 2 * ART, &cx, &cy)) break;
            begin_cell(r, cx, cy, ART, 2 * ART);
            int any = deck_art_door_look(r, x, y, cx * TILE_SCALE, cy * TILE_SCALE);
            end_cell(r);
            if (!any) { cell_x -= ART; continue; }
            pend[np++] = (Pending){ cx, cy, ART, 2 * ART, ART * 0.5f, 2.0f * ART, x + 0.5f, y + 2.0f, 0.0f, 0, 0,
                                    SPRITE_WALL, (float)ART, 2.0f * ART / WALL_H, 0 };
        }
    // The ships on the bay's pads, stood up on them as space shows them, as big as the bay has them.
    for (int berth = 0; !station_map_is_away() && berth < station_map_berth_count() && np < SPRITE_MAX; berth++) {
        int x0, y0, x1, y1, cx, cy;
        float tall = 0.0f;
        if (!station_draw_berth_ship(r, berth, 0, 0, 0, &x0, &y0, &x1, &y1, NULL)) continue;
        float mx = (x0 + x1 + 1) * 0.5f, my = (y0 + y1 + 1) * 0.5f;
        if (hypotf(mx - eye_x, my - eye_y) > FOG_FAR * 1.6f) continue;
        int side = (x1 - x0 > y1 - y0 ? x1 - x0 : y1 - y0) + 3;   // its longer way, and room for the art's overhang
        int w = side * ART, h = side * ART;
        if (!next_cell(w, h, &cx, &cy)) continue;
        begin_cell(r, cx, cy, w, h);
        station_draw_berth_ship(r, berth, 2, (cx + w * 0.5f) * TILE_SCALE, (cy + h * 0.5f) * TILE_SCALE, &x0, &y0, &x1, &y1, &tall);
        end_cell(r);
        // Its hull's foot just off the deck: found in the art once it is read back (sit).
        (void)tall;
        pend[np++] = (Pending){ cx, cy, w, h, w * 0.5f, h * 0.5f, mx, my, 0.15f, 0, 0, SPRITE_STAND, (float)ART, (float)ART, 1 };
    }
    static const SDL_Color PLAIN = { 255, 255, 255, 255 };
    // Anyone about: up and about, or abed.
    int here = station_map_current();
    for (int i = 0; i < people_count() && np < SPRITE_MAX; i++) {
        if (people_get(i)->station != here) continue;
        float fx, fy;
        Facing facing;
        int moving, tx, ty, cx, cy;
        if (!people_draw_spot(i, &fx, &fy, &facing, &moving)) continue;
        float wx = fx + 0.5f, wy = fy + 0.5f;
        if (hypotf(wx - eye_x, wy - eye_y) > FOG_FAR * 1.6f) continue;
        if (!next_cell(CELL_W, CELL_H, &cx, &cy)) break;
        Appearance look = deck_art_person_appearance(i);
        people_tile(i, &tx, &ty);
        begin_cell(r, cx, cy, CELL_W, CELL_H);
        int abed = !moving && station_map_kind(tx, ty) == TILE_BED;
        if (abed) deck_art_sleeper(r, (cx + 16) * TILE_SCALE, (cy + 44) * TILE_SCALE, &look);
        else      deck_art_character_posed(r, (cx + 16) * TILE_SCALE, (cy + 44) * TILE_SCALE, &look,
                                           seen_side(facing, wx, wy), moving, (Uint32)i * 211u, PLAIN, 0, 0, 0);
        end_cell(r);
        pend[np++] = (Pending){ cx, cy, CELL_W, CELL_H, 24.0f, 60.0f, wx, wy, abed ? 0.45f : 0.0f, 0, 0, 0, SPRITE_ART, SPRITE_ART, 0 };
    }
    for (int k = 0; k < n && np < SPRITE_MAX; k++) {
        float ox, oy;
        int cx, cy;
        walker_position(&others[k], &ox, &oy);
        float wx = ox + 0.5f, wy = oy + 0.5f;
        if (!next_cell(CELL_W, CELL_H, &cx, &cy)) break;
        begin_cell(r, cx, cy, CELL_W, CELL_H);
        deck_art_character(r, (cx + 16) * TILE_SCALE, (cy + 44) * TILE_SCALE, &looks[k],
                           seen_side(others[k].facing, wx, wy), others[k].moving, 977u, PLAIN);
        end_cell(r);
        pend[np++] = (Pending){ cx, cy, CELL_W, CELL_H, 24.0f, 60.0f, wx, wy, 0.0f, 0, 0, 0, SPRITE_ART, SPRITE_ART, 0 };
    }
    for (int i = 0; i < VFX_MAX && np < SPRITE_MAX; i++) {
        float x, y, z, reach;
        int cx, cy;
        if (!vfx_where(VFX_DECK, i, &x, &y, &z, &reach)) continue;
        if (!next_cell(64, 64, &cx, &cy)) break;
        begin_cell(r, cx, cy, 64, 64);
        // Its point at the cell's middle: a point lands at (x - ox) * unit.
        vfx_draw_one(r, VFX_DECK, i, x - (cx + 32) / (float)ART, y - (cy + 32) / (float)ART, (float)TILE_SCREEN, 0.0f);
        end_cell(r);
        /* Deck effects sit a little up the body from the tile's foot: chest
           high. Your own -- on you, or just out in front -- go out ahead, the
           way you strike (level, whichever way you look), over everything. */
        float wx = x, wy = y + 0.15f, h = 0.9f;
        float rx = wx - eye_x, ry = wy - eye_y;
        float ahead = rx * dir_x + ry * dir_y, across = rx * right_x + ry * right_y;
        int mine = hypotf(rx, ry) < 1.3f && ahead > -0.6f;
        if (mine) {   // out along the way you look, under the sight
            if (across > 0.3f) across = 0.3f;
            if (across < -0.3f) across = -0.3f;
            wx = eye_x + fwd_x * FRONT_AT + right_x * across;
            wy = eye_y + fwd_y * FRONT_AT + right_y * across;
            h = EYE_H + fwd_z * FRONT_AT;
            if (h < 0.15f) h = 0.15f;
            if (h > WALL_H - 0.15f) h = WALL_H - 0.15f;
        }
        pend[np++] = (Pending){ cx, cy, 64, 64, 32.0f, 32.0f, wx, wy, h, 1, mine, 0, SPRITE_ART, SPRITE_ART, 0 };
    }
    free(cell_pix);
    cell_rows = np ? cell_y + cell_row_h : 0;
    cell_pix = read_page(r, cells, CELLS_W, cell_rows);
    for (int i = 0; i < np; i++) {
        Pending* p = &pend[i];
        // Stood on its lowest drawn row, not the cell's (art with a margin round it).
        for (int y = p->ch - 1; p->sit && cell_pix && y >= 0; y--) {
            const Uint32* row = cell_pix + (size_t)(p->cy + y) * CELLS_W + p->cx;
            int any = 0;
            for (int x = 0; x < p->cw && !any; x++) any = (row[x] >> 24) >= 128;
            if (any) { p->ay = (float)(y + 1); break; }
        }
        Sprite* s = add_sprite(cell_pix, CELLS_W, p->cx, p->cy, p->cw, p->ch, p->ax, p->ay, p->x, p->y, p->h);
        if (s) { s->facing_eye = p->facing_eye; s->front = p->front; s->lie = p->lie; s->unit_u = p->unit_u; s->unit_v = p->unit_v; }
    }
}

static int far_first(const void* a, const void* b) {
    const Sprite* sa = a; const Sprite* sb = b;
    if (sa->front != sb->front) return sa->front - sb->front;   // yours last, over all
    return (sa->depth < sb->depth) - (sa->depth > sb->depth);
}

// A screen spot of a point in the world, and how far ahead of the eye it is. 0 behind.
static int to_screen(float x, float y, float z, float* sx, float* sy, float* ahead) {
    float rx = x - eye_x, ry = y - eye_y, rz = z - EYE_H;
    float d = rx * fwd_x + ry * fwd_y + rz * fwd_z;
    if (d < NEAR_CLIP) return 0;
    float cx = rx * right_x + ry * right_y;
    float cy = rx * up_x + ry * up_y + rz * up_z;
    *sx = pic_w * 0.5f + focal * cx / d;
    *sy = pic_h * 0.5f - focal * cy / d;
    if (ahead) *ahead = d;
    return 1;
}

/* A sprite into the picture: each pixel it might cover, its own ray met
   with the sprite's plane -- standing upright and turned to you, or (an
   effect) square to the way you look -- and the art there, if nearer than
   what is already drawn. */
static int eye_h_above(float h) { return EYE_H > h; }

static void draw_sprite(const Sprite* s) {
    int W = pic_w, H = pic_h;
    float wpx = s->cw / s->unit_u, hpx = s->ch / s->unit_v;   // its cell, in tiles
    float ox = s->x, oy = s->y, oz = s->h;   // the anchor
    // The plane's two ways: across it (u) and up it (v), and its facing (n).
    float ux, uy, uz, vx, vy, vz, nx, ny, nz;
    if (s->lie == SPRITE_WALL) {   // across the deck, upright, seen from either side
        ux = 1.0f; uy = 0.0f; uz = 0.0f;
        vx = 0.0f; vy = 0.0f; vz = 1.0f;
        float side = eye_y > oy ? 1.0f : -1.0f;
        nx = 0.0f; ny = side; nz = 0.0f;
    } else if (s->lie == SPRITE_FLAT) {   // lying on the deck, its art's top to the north, seen from above
        ux = 1.0f; uy = 0.0f; uz = 0.0f;
        vx = 0.0f; vy = -1.0f; vz = 0.0f;
        nx = 0.0f; ny = 0.0f; nz = eye_h_above(oz) ? 1.0f : -1.0f;
    } else if (s->facing_eye) {
        ux = right_x; uy = right_y; uz = 0.0f;
        vx = up_x; vy = up_y; vz = up_z;
        nx = -fwd_x; ny = -fwd_y; nz = -fwd_z;
    } else {
        float dx = ox - eye_x, dy = oy - eye_y, d = hypotf(dx, dy);
        if (d < 1e-3f) return;
        dx /= d; dy /= d;
        ux = -dy; uy = dx; uz = 0.0f;
        vx = 0.0f; vy = 0.0f; vz = 1.0f;
        nx = -dx; ny = -dy; nz = 0.0f;
    }
    // Its corners on screen, for the box to look in.
    float u0 = -s->ax / s->unit_u, u1 = u0 + wpx, v1 = s->ay / s->unit_v, v0 = v1 - hpx;
    /* Its corners in the eye's own terms (across, up, ahead), the part
       behind the eye cut off, then onto the screen. */
    float cam[4][3], clip[8][3];
    static const int ORDER[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (int k = 0; k < 4; k++) {
        float cu = ORDER[k][0] ? u1 : u0, cv = ORDER[k][1] ? v1 : v0;
        float rx = ox + ux * cu + vx * cv - eye_x, ry = oy + uy * cu + vy * cv - eye_y, rz = oz + uz * cu + vz * cv - EYE_H;
        cam[k][0] = rx * right_x + ry * right_y;
        cam[k][1] = rx * up_x + ry * up_y + rz * up_z;
        cam[k][2] = rx * fwd_x + ry * fwd_y + rz * fwd_z;
    }
    int nc = 0;
    for (int k = 0; k < 4; k++) {
        const float* p = cam[k];
        const float* q = cam[(k + 1) & 3];
        int pin = p[2] >= NEAR_CLIP, qin = q[2] >= NEAR_CLIP;
        if (pin) { clip[nc][0] = p[0]; clip[nc][1] = p[1]; clip[nc][2] = p[2]; nc++; }
        if (pin != qin) {
            float t = (NEAR_CLIP - p[2]) / (q[2] - p[2]);
            for (int j = 0; j < 3; j++) clip[nc][j] = p[j] + (q[j] - p[j]) * t;
            nc++;
        }
    }
    if (nc == 0) return;
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    for (int k = 0; k < nc; k++) {
        float sx = W * 0.5f + focal * clip[k][0] / clip[k][2], sy = H * 0.5f - focal * clip[k][1] / clip[k][2];
        if (sx < minx) minx = sx;
        if (sx > maxx) maxx = sx;
        if (sy < miny) miny = sy;
        if (sy > maxy) maxy = sy;
    }
    int x0 = (int)floorf(minx), x1 = (int)ceilf(maxx), y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W) x1 = W;
    if (y1 > H) y1 = H;
    if (x0 >= x1 || y0 >= y1) return;
    float px0 = ox - eye_x, py0 = oy - eye_y, pz0 = oz - EYE_H;
    float num = px0 * nx + py0 * ny + pz0 * nz;   // (anchor - eye) . n
    int l = light_of(s->depth);
    for (int y = y0; y < y1; y++) {
        float bb = (H * 0.5f - (y + 0.5f)) / focal;
        for (int x = x0; x < x1; x++) {
            float a = (x + 0.5f - W * 0.5f) / focal;
            float rx = fwd_x + right_x * a + up_x * bb, ry = fwd_y + right_y * a + up_y * bb, rz = fwd_z + up_z * bb;
            float den = rx * nx + ry * ny + rz * nz;
            if (den > -1e-6f) continue;   // edge on, or from behind
            float t = num / den;
            if (t <= 0.0f) continue;
            if (!s->front && t >= zbuf[y * W + x]) continue;
            float hx = rx * t - px0, hy = ry * t - py0, hz = rz * t - pz0;   // from the anchor, on the plane
            float lu = hx * ux + hy * uy + hz * uz, lv = hx * vx + hy * vy + hz * vz;
            float fax = s->ax + lu * s->unit_u, fay = s->ay - lv * s->unit_v;
            if (fax < 0.0f || fay < 0.0f) continue;
            int ax = (int)fax, ay = (int)fay;
            if (ax >= s->cw || ay >= s->ch) continue;
            Uint32 c = s->pixels[(s->cy + ay) * s->stride + s->cx + ax];
            unsigned alpha = c >> 24;
            if (alpha < 8) continue;
            Uint32* d = &pix[y * W + x];
            c = shade(c, l);   // colour already times its alpha (drawn on clear)
            if (alpha >= 250) {
                *d = c;
            } else {
                unsigned keep = 255 - alpha;
                Uint32 rb = (((*d & 0x00FF00FFu) * keep) >> 8) & 0x00FF00FFu;
                Uint32 g = (((*d & 0x0000FF00u) * keep) >> 8) & 0x0000FF00u;
                Uint32 sum_rb = (c & 0x00FF00FFu) + rb, sum_g = (c & 0x0000FF00u) + g;
                if (sum_rb & 0x0000FF00u) sum_rb |= 0x000000FFu;   // (saturate, roughly)
                if (sum_rb & 0x01000000u) sum_rb |= 0x00FF0000u;
                if (sum_g & 0x00FF0000u) sum_g = 0x0000FF00u;
                *d = 0xFF000000u | (sum_rb & 0x00FF00FFu) | (sum_g & 0x0000FF00u);
            }
            if (alpha >= 128 && !s->front) zbuf[y * W + x] = t;
        }
    }
}

void fp_view_draw(SDL_Renderer* r, float x, float y, float yaw, float pitch,
                  const Walker* others, const Appearance* looks, int other_count) {
    frame_no++;
    Bake* b = bake_for(r);
    if (!ensure_picture(r)) return;
    fog_now = b->fog > 0.0f ? b->fog : FOG_FAR;
    light_top = !b->cave && clock_is_night() ? 0.55f : 1.0f;
    if (pitch > FP_PITCH_MAX) pitch = FP_PITCH_MAX;
    if (pitch < -FP_PITCH_MAX) pitch = -FP_PITCH_MAX;
    eye_x = x + 0.5f; eye_y = y + 0.5f;
    dir_x = cosf(yaw); dir_y = sinf(yaw);
    right_x = -dir_y; right_y = dir_x;
    pitch_c = cosf(pitch); pitch_s = sinf(pitch);
    fwd_x = dir_x * pitch_c; fwd_y = dir_y * pitch_c; fwd_z = pitch_s;
    up_x = -dir_x * pitch_s; up_y = -dir_y * pitch_s; up_z = pitch_c;
    focal = (pic_w * 0.5f) / tanf(FP_FOV * 0.5f);

    // Doors and the like move for whoever is near, as the deck has them.
    deck_art_doors_begin();
    deck_art_doors_near(x, y);
    for (int k = 0; k < other_count; k++) {
        float ox, oy;
        walker_position(&others[k], &ox, &oy);
        deck_art_doors_near(ox, oy);
    }
    int here = station_map_current();
    for (int i = 0; i < people_count(); i++) {
        if (people_get(i)->station != here) continue;
        int tx, ty;
        people_tile(i, &tx, &ty);
        deck_art_doors_near((float)tx, (float)ty);
    }
    for (int i = 0; i < foe_count(); i++) {
        float tx, ty;
        Facing facing;
        int down;
        if (station_draw_foe_spot(i, &tx, &ty, &facing, &down) && !down) deck_art_doors_near(tx, ty);
    }
    deck_art_doors_step(SDL_GetTicks());

    SDL_Texture* was = SDL_GetRenderTarget(r);
    cast(b);
    gather(r, b, others, looks, other_count);
    qsort(sprites, (size_t)sprite_count, sizeof(Sprite), far_first);
    for (int i = 0; i < sprite_count; i++) draw_sprite(&sprites[i]);
    SDL_UpdateTexture(scene, NULL, pix, pic_w * (int)sizeof(Uint32));

    SDL_SetRenderTarget(r, was ? was : view_target());
    SDL_SetTextureBlendMode(scene, SDL_BLENDMODE_NONE);
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_RenderCopy(r, scene, NULL, &all);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    retro_scene(!b->cave && clock_is_night() ? RETRO_DECK_NIGHT : RETRO_NONE);   // the filter only by night, on foot
}

// Forget what was baked: the deck has been changed (decorating).
void fp_view_forget(void) {
    for (int i = 0; i < BAKE_SLOTS; i++) free_bake(&bakes[i]);
}

/* ---- over it ---- */

// A spot on the deck, `h` up, onto the screen (its pixels). 0 if it is behind you.
static int project(float x, float y, float h, float* sx, float* sy, float* depth) {
    if (!to_screen(x, y, h, sx, sy, depth)) return 0;
    *sx *= COARSE;
    *sy *= COARSE;
    if (depth) *depth = hypotf(x - eye_x, y - eye_y);
    return 1;
}
// In sight: nothing solid between the eye and there.
static int seen(float x, float y) {
    float dx = x - eye_x, dy = y - eye_y;
    int n = (int)(hypotf(dx, dy) / 0.2f);
    for (int i = 1; i < n; i++) {
        float t = (float)i / n;
        if (solid_at((int)floorf(eye_x + dx * t), (int)floorf(eye_y + dy * t))) return 0;
    }
    return 1;
}

static void bar(SDL_Renderer* r, float cx, float y, float w, float h, float frac, SDL_Color fg) {
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    SDL_FRect back = { cx - w / 2, y, w, h };
    SDL_SetRenderDrawColor(r, 20, 20, 24, 200);
    SDL_RenderFillRectF(r, &back);
    SDL_FRect front = { cx - w / 2, y, w * frac, h };
    SDL_SetRenderDrawColor(r, fg.r, fg.g, fg.b, fg.a);
    SDL_RenderFillRectF(r, &front);
}

static void fight_marks(SDL_Renderer* r, TTF_Font* font) {
    for (int i = 1; i < combat_fighter_count(); i++) {
        const Fighter* f = combat_fighter(i);
        if (f->gone || f->down != DOWN_NOT) continue;
        float x = f->px + 0.5f, y = f->py + 0.5f, sx, sy, d;
        int tall = f->foe < 0 || !foe_def((FoeKind)foe_get(f->foe)->kind)->small;
        if (!project(x, y, tall ? 1.85f : 0.95f, &sx, &sy, &d) || !seen(x, y)) continue;
        float w = 60.0f * 4.0f / (d + 3.0f) + 20.0f;
        SDL_Color red = f->foe < 0 ? (SDL_Color){ 110, 220, 120, 255 } : (SDL_Color){ 230, 80, 70, 255 };
        bar(r, sx, sy - 10, w, 6, (float)f->health / f->health_max, red);
        if (f->state == FIGHTER_WINDUP && f->busy_full > 0.0f) {
            Uint8 pulse = (Uint8)(200 + 55 * sinf(SDL_GetTicks() / 50.0f));
            bar(r, sx, sy - 2, w, 5, 1.0f - f->busy / f->busy_full, (SDL_Color){ 255, (Uint8)(pulse / 3), 40, 255 });
        }
    }
    for (int i = 0; i < combat_effect_count(); i++) {
        const Effect* e = combat_effect(i);
        float k = 1.0f - e->age / e->life;
        if (e->kind == FX_SHOT) {
            float ax, ay, bx, by;
            float x0 = e->x0 + 0.5f, y0 = e->y0 + 0.5f, x1 = e->x1 + 0.5f, y1 = e->y1 + 0.5f;
            // Cut where it passes behind you.
            float d0 = (x0 - eye_x) * dir_x + (y0 - eye_y) * dir_y, d1 = (x1 - eye_x) * dir_x + (y1 - eye_y) * dir_y;
            if (d0 < NEAR_CLIP && d1 < NEAR_CLIP) continue;
            if (d0 < NEAR_CLIP) { float t = (NEAR_CLIP - d0) / (d1 - d0); x0 += (x1 - x0) * t; y0 += (y1 - y0) * t; }
            if (d1 < NEAR_CLIP) { float t = (NEAR_CLIP - d1) / (d0 - d1); x1 += (x0 - x1) * t; y1 += (y0 - y1) * t; }
            if (!project(x0, y0, 0.95f, &ax, &ay, NULL) || !project(x1, y1, 0.95f, &bx, &by, NULL)) continue;
            SDL_SetRenderDrawColor(r, e->r, e->g, e->b, (Uint8)(180 * k));
            for (int o = -1; o <= 1; o++) SDL_RenderDrawLineF(r, ax, ay + o, bx, by + o);
        } else if (e->kind == FX_TEXT) {
            float x = e->x0 + 0.5f, y = e->y0 + 0.5f, sx, sy;
            if (!project(x, y, 1.9f + e->age * 0.6f, &sx, &sy, NULL) || !seen(x, y)) continue;
            int tw = 0, th = 0;
            TTF_SizeText(font, e->text, &tw, &th);
            draw_text(r, font, e->text, (int)sx - tw / 2, (int)sy - th, (SDL_Color){ e->r, e->g, e->b, 255 }, 0);
        }
    }
}

// The way about: the floor round you from above, the way you look up it.
static void little_map(SDL_Renderer* r) {
    const int R = 14, S = 6;
    int size = (2 * R + 1) * S;
    int x0 = VIEW_WIDTH - size - 20, y0 = 74;
    SDL_Rect back = { x0 - 4, y0 - 4, size + 8, size + 8 };
    SDL_SetRenderDrawColor(r, 8, 10, 14, 170);
    SDL_RenderFillRect(r, &back);
    int ex = (int)floorf(eye_x), ey = (int)floorf(eye_y), st = station_map_current();
    for (int y = -R; y <= R; y++)
        for (int x = -R; x <= R; x++) {
            int tx = ex + x, ty = ey + y;
            TileKind k = station_map_kind(tx, ty);
            if (k == TILE_VOID) continue;
            SDL_Rect cell = { x0 + (x + R) * S, y0 + (y + R) * S, S, S };
            int pi = station_map_portal_at(tx, ty);
            if (pi >= 0)                                SDL_SetRenderDrawColor(r, 240, 200, 70, 230);
            else if (k == TILE_WALL || k == TILE_FACE) SDL_SetRenderDrawColor(r, 92, 100, 118, 220);
            else if (!station_map_passable(tx, ty))    SDL_SetRenderDrawColor(r, 60, 62, 70, 200);
            else                                        SDL_SetRenderDrawColor(r, 30, 34, 42, 200);
            SDL_RenderFillRect(r, &cell);
        }
    for (int i = 0; i < foe_count(); i++) {
        float tx, ty;
        Facing f;
        int down;
        if (foe_get(i)->station != st || !station_draw_foe_spot(i, &tx, &ty, &f, &down) || down) continue;
        int dx = (int)floorf(tx + 0.5f) - ex, dy = (int)floorf(ty + 0.5f) - ey;
        if (abs(dx) > R || abs(dy) > R || !seen(tx + 0.5f, ty + 0.5f)) continue;
        SDL_Rect dot = { x0 + (dx + R) * S, y0 + (dy + R) * S, S, S };
        SDL_SetRenderDrawColor(r, 235, 70, 60, 255);
        SDL_RenderFillRect(r, &dot);
    }
    // You, and the way you look.
    float cx = x0 + (eye_x - ex + R) * S, cy = y0 + (eye_y - ey + R) * S;
    SDL_SetRenderDrawColor(r, 120, 240, 160, 255);
    SDL_RenderDrawLineF(r, cx, cy, cx + dir_x * S * 2.5f, cy + dir_y * S * 2.5f);
    SDL_FRect me = { cx - 2, cy - 2, 5, 5 };
    SDL_RenderFillRectF(r, &me);
}

// A spot on the deck onto the screen, if it is in view and in sight.
static int project_seen(float x, float y, float h, float* sx, float* sy) {
    return project(x, y, h, sx, sy, NULL) && *sx > -64 && *sx < VIEW_WIDTH + 64 && *sy > -64 &&
           *sy < VIEW_HEIGHT + 64 && seen(x, y);
}

void fp_view_overlay(SDL_Renderer* r, TTF_Font* font, int in_fight) {
    if (!pic_w) return;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    if (in_fight) fight_marks(r, font);
    // What is over you, and signs, and markers for work about the deck.
    station_draw_fp_overlay(r, font, eye_x - 0.5f, eye_y - 0.5f, project_seen);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    // The sight: the middle of the view, wherever you look.
    int cx = VIEW_WIDTH / 2, cy = VIEW_HEIGHT / 2;
    SDL_SetRenderDrawColor(r, 255, 240, 210, 200);
    SDL_Rect a = { cx - 12, cy - 1, 8, 3 }, b2 = { cx + 5, cy - 1, 8, 3 }, c = { cx - 1, cy - 12, 3, 8 }, d = { cx - 1, cy + 5, 3, 8 };
    SDL_RenderFillRect(r, &a); SDL_RenderFillRect(r, &b2); SDL_RenderFillRect(r, &c); SDL_RenderFillRect(r, &d);
    little_map(r);
}
