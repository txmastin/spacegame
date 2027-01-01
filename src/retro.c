#include <math.h>
#include "retro.h"
#include "view.h"
#include "camera.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

static int on = 0;   // the filter: off from the start for now, while it needs work (F7 turns it on)
static const int grid = 3;   // screen pixels a side to each of the filter's (2 tried: too slow)
static Uint32 shown = 0;    // when a key last changed it, for the note
static int drawing = 0;     // whether this frame went to the full-size canvas

static SDL_Texture* full = NULL;     // the frame at full size
static SDL_Texture* coarse = NULL;   // one pixel a block, read back
static SDL_Texture* out = NULL;      // filtered, to blow up onto the screen
static int coarse_for = 0;
static SDL_Renderer* owner = NULL;

#define MAX_W (SCREEN_WIDTH / 2)   // room for a grid as fine as 2
#define MAX_H (SCREEN_HEIGHT / 2)
static Uint32 pixels[MAX_W * MAX_H];
static Uint32 frame_px[MAX_W * MAX_H];   // the whole frame, while each view's part is filtered
// The glow, at half the grid: it is soft anyway.
static float  glow_a[(MAX_W / 2 + 1) * (MAX_H / 2 + 1)][3], glow_b[(MAX_W / 2 + 1) * (MAX_H / 2 + 1)][3];

/* LOOK BEGIN -- the look: a palette, and a grade toward a ramp (below). */
/* The palette: a few ramps, each turning as it goes the way light does --
   shadows toward violet-blue, highlights warm -- so everything shares one
   light, and few enough colours that the picture is a statement:
     night    the black of space, blue-violet up to a deep teal
     cyan     the lights: shields, screens, the glow off rock, to white
     ember    heat and danger: blood-dark through red and orange to gold
     skin     faces and hands, dark to fair (wood and leather besides)
     metal    warm neutral greys, for hulls and fittings
     deck     the stations' sage-olive floors and walls
     accents  a magenta and two greens, for what must stand out */
static const Uint8 PALETTE[][3] = {
    // night
    {   4,   3,  10 }, {  14,  12,  30 }, {  26,  26,  58 }, {  38,  50,  92 },
    {  40,  92, 124 },
    // cyan
    {  62, 156, 176 }, { 120, 222, 224 }, { 214, 252, 246 }, { 255, 255, 255 },
    // ember
    {  44,  16,  26 }, {  98,  30,  42 }, { 164,  50,  50 }, { 224,  92,  62 },
    { 248, 152,  72 }, { 255, 214, 132 },
    // skin
    {  70,  40,  36 }, { 116,  70,  54 }, { 168, 110,  80 }, { 214, 156, 118 },
    { 242, 200, 166 },
    // metal
    {  42,  38,  46 }, {  70,  64,  70 }, { 104,  96,  96 }, { 146, 136, 126 },
    { 192, 184, 166 },
    // deck
    {  44,  50,  38 }, {  72,  82,  58 }, { 104, 114,  80 }, { 142, 150, 108 },
    // accents
    { 200,  70, 150 }, {  60, 150,  90 }, { 156, 230, 140 },
};
/* The stations' palette: a soft slate-indigo blue for everything, from
   near black to a pale sky, and against it the colours that must be seen,
   each in three shades so they still model -- red for alarm and hazard,
   green for growing things and go, amber, cyan, magenta -- and skin. */
static const Uint8 STATION_PALETTE[][3] = {
    // blue
    {   4,   5,  14 }, {  10,  14,  36 }, {  18,  28,  64 }, {  30,  46,  98 },
    {  48,  72, 138 }, {  78, 108, 178 }, { 128, 160, 214 }, { 200, 218, 240 },
    // red
    { 110,  10,  24 }, { 210,  24,  40 }, { 255,  90,  90 },
    // green
    {  16,  90,  30 }, {  40, 180,  60 }, { 140, 240,  90 },
    // amber
    { 160,  90,   0 }, { 255, 190,  20 }, { 255, 240, 140 },
    // cyan
    {   0, 120, 150 }, {   0, 220, 240 },
    // magenta
    { 150,  20, 120 }, { 255,  60, 190 },
    // orange, white
    { 230, 100,  20 }, { 255, 255, 255 },
    // skin
    {  70,  40,  36 }, { 116,  70,  54 }, { 168, 110,  80 }, { 214, 156, 118 },
    { 242, 200, 166 },
};
/* The grade: before a colour is matched to the palette it is pulled `grade`
   of the way toward a ramp -- a gradient, dark to light, read at the
   colour's own lightness -- so the whole deck is cast in one light. What
   glows in its own colour (chroma past keep_from, wholly by keep_to) keeps
   it, as neon does in the dark. Browns and sands -- warm, earthy hues, what
   floors are made of -- must be stronger colours to keep theirs (warm_from,
   warm_to); skin keeps skin_keep of itself. Then whatever has colour gets
   more of it: chroma times sat, all but the greys and skin. */
static const Uint8 STATION_RAMP[][3] = {
    { 4, 5, 14 }, { 14, 22, 58 }, { 36, 58, 124 }, { 90, 124, 196 }, { 200, 220, 245 },
};

typedef struct {
    const Uint8 (*palette)[3];
    int count;
    const Uint8 (*ramp)[3];
    int ramp_n;
    float grade, keep_from, keep_to, warm_from, warm_to, skin_keep, sat;
} Look;

#define COUNT_OF(a) ((int)(sizeof(a) / sizeof((a)[0])))
// Space is its own palette as it is; the stations are graded blue.
enum { LOOK_SPACE, LOOK_STATION, LOOK_COUNT };
static const Look LOOKS[LOOK_COUNT] = {
    [LOOK_SPACE]   = { PALETTE, COUNT_OF(PALETTE), NULL, 0, 0, 0, 0, 0, 0, 1, 1 },
    [LOOK_STATION] = { STATION_PALETTE, COUNT_OF(STATION_PALETTE), STATION_RAMP, COUNT_OF(STATION_RAMP),
                       0.70f, 0.05f, 0.11f, 0.12f, 0.20f, 0.75f, 1.4f },
};
/* LOOK END */

// Nearest colour of the palette for each 5-bit-a-channel colour, made once.
static unsigned char nearest[LOOK_COUNT][32][32][32];
static int nearest_ready = 0;

/* A colour as OKLab: lightness, then two axes of hue, laid out so equal
   steps look about equally different. Matching there keeps a colour's own
   hue -- a face stays a face colour -- where plain RGB distance would hand
   a tan the nearest olive. */
static float srgb_to_linear(float c) {
    c /= 255.0f;
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static void oklab(int R, int G, int B, float out[3]) {
    float r = srgb_to_linear((float)R), g = srgb_to_linear((float)G), b = srgb_to_linear((float)B);
    float l = cbrtf(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    float m = cbrtf(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    float s = cbrtf(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    out[0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
    out[1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    out[2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

static float smooth01(float x, float lo, float hi) {
    float t = (x - lo) / (hi - lo);
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * (3.0f - 2.0f * t);
}

/* How much a colour (OKLab) reads as skin: warm hues, from a little red of
   orange to a little yellow, not too grey nor too vivid, neither black nor
   white. Soft at every edge. */
static float skin_weight(const float c[3]) {
    float chroma = sqrtf(c[1] * c[1] + c[2] * c[2]);
    float hue = atan2f(c[2], c[1]) * 57.29578f;   // degrees
    return smooth01(hue, 18.0f, 32.0f) * (1.0f - smooth01(hue, 72.0f, 88.0f)) *
           smooth01(chroma, 0.02f, 0.04f) * (1.0f - smooth01(chroma, 0.15f, 0.20f)) *
           smooth01(c[0], 0.25f, 0.33f) * (1.0f - smooth01(c[0], 0.90f, 0.96f));
}

// The ramp's colour (OKLab) at lightness L.
static void ramp_at(float L, const float ramp[][3], int n, float out[3]) {
    if (L <= ramp[0][0]) { memcpy(out, ramp[0], sizeof(float) * 3); return; }
    for (int k = 1; k < n; k++)
        if (L <= ramp[k][0]) {
            float t = (L - ramp[k - 1][0]) / (ramp[k][0] - ramp[k - 1][0] + 1e-6f);
            for (int j = 0; j < 3; j++) out[j] = ramp[k - 1][j] + (ramp[k][j] - ramp[k - 1][j]) * t;
            return;
        }
    memcpy(out, ramp[n - 1], sizeof(float) * 3);
}

#define MAX_LOOK_COLOURS 64
#define MAX_RAMP 8

static void make_look(int look) {
    const Look* L = &LOOKS[look];
    float pal[MAX_LOOK_COLOURS][3], ramp[MAX_RAMP][3];
    for (int k = 0; k < L->count; k++) oklab(L->palette[k][0], L->palette[k][1], L->palette[k][2], pal[k]);
    for (int k = 0; k < L->ramp_n; k++) oklab(L->ramp[k][0], L->ramp[k][1], L->ramp[k][2], ramp[k]);
    for (int r = 0; r < 32; r++)
        for (int g = 0; g < 32; g++)
            for (int b = 0; b < 32; b++) {
                float c[3];
                oklab(r * 255 / 31, g * 255 / 31, b * 255 / 31, c);
                if (L->grade > 0.0f) {
                    float chroma = sqrtf(c[1] * c[1] + c[2] * c[2]);
                    float hue = atan2f(c[2], c[1]) * 57.29578f;
                    float warm = smooth01(hue, 30.0f, 45.0f) * (1.0f - smooth01(hue, 95.0f, 110.0f));
                    float keep = smooth01(chroma, L->keep_from, L->keep_to) * (1.0f - warm) +
                                 smooth01(chroma, L->warm_from, L->warm_to) * warm;
                    float sk = skin_weight(c) * L->skin_keep;
                    float t = L->grade * (1.0f - (keep > sk ? keep : sk));
                    float to[3];
                    ramp_at(c[0], ramp, L->ramp_n, to);
                    // Its hue from the ramp; its lightness mostly its own.
                    c[0] += (to[0] - c[0]) * t * 0.35f;
                    c[1] += (to[1] - c[1]) * t;
                    c[2] += (to[2] - c[2]) * t;
                }
                if (L->sat != 1.0f) {
                    float chroma = sqrtf(c[1] * c[1] + c[2] * c[2]);
                    float k = 1.0f + (L->sat - 1.0f) * smooth01(chroma, 0.02f, 0.06f) * (1.0f - skin_weight(c));
                    c[1] *= k; c[2] *= k;
                }
                int best = 0;
                float best_d = 1e9f;
                for (int k = 0; k < L->count; k++) {
                    // Hue counts a little more than lightness: better a shade
                    // off than the wrong colour.
                    float dl = c[0] - pal[k][0], da = c[1] - pal[k][1], db = c[2] - pal[k][2];
                    float d = dl * dl + 1.5f * (da * da + db * db);
                    if (d < best_d) { best_d = d; best = k; }
                }
                nearest[look][r][g][b] = (unsigned char)best;
            }
}

static void make_nearest(void) {
    for (int k = 0; k < LOOK_COUNT; k++) make_look(k);
    nearest_ready = 1;
}

void retro_set(int o) { on = o; }
int retro_on(void) { return on; }

static void next_texture(void);
static const char* texture_name(void);
static int note_texture = 0;   // the note says which texture, not on or off

static void keys(void) {
    static int f7 = 0, f8 = 0;
    const Uint8* k = SDL_GetKeyboardState(NULL);
    if (k[SDL_SCANCODE_F7] && !f7) { on = !on; shown = SDL_GetTicks(); note_texture = 0; }
    if (k[SDL_SCANCODE_F8] && !f8) { next_texture(); shown = SDL_GetTicks(); note_texture = 1; }
    f7 = k[SDL_SCANCODE_F7];
    f8 = k[SDL_SCANCODE_F8];
}

/* ---- text, kept sharp ---- */

typedef struct {
    TTF_Font* font;
    char      text[192];
    int       x, y, strike;
    SDL_Color color;
    float     dim;          // how far veils drawn over it since have darkened it
    int       slot;         // the view it was drawn in (view.h)
    int       clipped;
    SDL_Rect  clip;
} Held;

#define HELD_MAX 1500
static Held held[HELD_MAX];
static int held_count = 0;
static int flushing = 0;   // drawing them out at the end: draw_text draws for real

int retro_hold_text(SDL_Renderer* r, TTF_Font* font, const char* text, int x, int y,
                    SDL_Color color, int strike) {
    if (!drawing || flushing || !font || held_count >= HELD_MAX) return 0;
    // Only what goes straight to the frame: not into the 3D view's own cells.
    if (SDL_GetRenderTarget(r) != view_target()) return 0;
    float sx, sy;
    SDL_RenderGetScale(r, &sx, &sy);
    if (sx != 1.0f || sy != 1.0f || strlen(text) >= sizeof(held[0].text)) return 0;
    Held* h = &held[held_count++];
    h->font = font;
    snprintf(h->text, sizeof(h->text), "%s", text);
    // Placed on the whole frame, and kept to its own view (split screen).
    SDL_Rect area = view_area();
    h->x = x + area.x; h->y = y + area.y; h->strike = strike;
    h->color = color;
    h->dim = 1.0f;
    h->slot = view_slot();
    h->clipped = SDL_RenderIsClipEnabled(r);
    if (h->clipped) {
        SDL_Rect c;
        SDL_RenderGetClipRect(r, &c);
        c.x += area.x; c.y += area.y;
        if (!SDL_IntersectRect(&c, &area, &h->clip)) h->clip = (SDL_Rect){ area.x, area.y, 0, 0 };
    } else if (area.w != SCREEN_WIDTH || area.h != SCREEN_HEIGHT) {
        h->clipped = 1;
        h->clip = area;
    }
    return 1;
}

void retro_veil(SDL_Renderer* r) {
    if (!drawing || SDL_GetRenderTarget(r) != view_target()) return;
    Uint8 cr, cg, cb, ca;
    SDL_GetRenderDrawColor(r, &cr, &cg, &cb, &ca);
    float keep = 1.0f - ca / 255.0f;
    int slot = view_slot();   // a veil over one view: that view's text only
    for (int i = 0; i < held_count; i++) if (held[i].slot == slot) held[i].dim *= keep;
}

static void flush_text(SDL_Renderer* r) {
    flushing = 1;
    for (int i = 0; i < held_count; i++) {
        const Held* h = &held[i];
        if (h->dim < 0.04f) continue;   // under a fade to black: gone
        SDL_Color c = { (Uint8)(h->color.r * h->dim), (Uint8)(h->color.g * h->dim),
                        (Uint8)(h->color.b * h->dim), h->color.a };
        if (h->clipped) SDL_RenderSetClipRect(r, &h->clip);
        draw_text(r, h->font, h->text, h->x, h->y, c, h->strike);
        if (h->clipped) SDL_RenderSetClipRect(r, NULL);
    }
    held_count = 0;
    flushing = 0;
}

static void make_blue_noise(void);

static int ready(SDL_Renderer* r) {
    if (owner != r) { full = coarse = out = NULL; coarse_for = 0; owner = r; }
    if (!full) {
        full = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, VIEW_WIDTH, VIEW_HEIGHT);
        if (!full) return 0;
        SDL_SetTextureScaleMode(full, SDL_ScaleModeNearest);
        // Added in, colour only: each pass is one sample of the block.
        SDL_SetTextureBlendMode(full, SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD));
    }
    if (!coarse || coarse_for != grid) {
        if (coarse) SDL_DestroyTexture(coarse);
        if (out) SDL_DestroyTexture(out);
        int w = VIEW_WIDTH / grid, h = VIEW_HEIGHT / grid;
        coarse = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
        out = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        coarse_for = grid;
        if (!coarse || !out) return 0;
        SDL_SetTextureBlendMode(coarse, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(out, SDL_ScaleModeNearest);
        SDL_SetTextureBlendMode(out, SDL_BLENDMODE_NONE);
    }
    if (!nearest_ready) { make_nearest(); make_blue_noise(); }
    return 1;
}

static RetroScene scene = RETRO_PLAIN;        // the part being filtered
static RetroScene scene_of[2] = { RETRO_PLAIN, RETRO_PLAIN };   // each view's (view.h)
void retro_scene(RetroScene s) { scene_of[view_slot()] = s; }

/* The texture of it: how dark the scan lines are (1 as made, 0 none), the
   dither's pattern -- Bayer's ordered grid, or blue noise, a grain with no
   pattern in it to see -- and how hard it nudges, in levels of 255. */
static float scan_k = 1.0f;
static int   dither_blue = 0;   // a Dither below (the name is from when there were two)
static int   dither_amp = 23;
void retro_style(float scan, int blue, int amp) { scan_k = scan; dither_blue = blue; dither_amp = amp; }

/* Blue noise, made once: a 64 by 64 tile, each cell a rank 0..4095, placed
   one by one wherever is emptiest -- farthest, as a soft Gaussian sees it,
   from all placed so far, round the edges too -- so no two near ranks sit
   together and no pattern shows. */
#define BLUE_N 64
static unsigned char blue_noise[BLUE_N][BLUE_N];
static void make_blue_noise(void) {
    static float kernel[BLUE_N][BLUE_N], energy[BLUE_N * BLUE_N];
    static unsigned char taken[BLUE_N * BLUE_N];
    for (int y = 0; y < BLUE_N; y++)
        for (int x = 0; x < BLUE_N; x++) {
            int dx = x < BLUE_N / 2 ? x : x - BLUE_N, dy = y < BLUE_N / 2 ? y : y - BLUE_N;
            kernel[y][x] = expf(-(float)(dx * dx + dy * dy) / (2.0f * 1.9f * 1.9f));
        }
    unsigned seed = 12345u;
    for (int rank = 0; rank < BLUE_N * BLUE_N; rank++) {
        int best = -1;
        float least = 1e30f;
        for (int i = 0; i < BLUE_N * BLUE_N; i++) {
            if (taken[i]) continue;
            seed = seed * 1103515245u + 12345u;
            float e = energy[i] + (float)((seed >> 16) & 255) * 1e-7f;   // ties, broken at random
            if (e < least) { least = e; best = i; }
        }
        taken[best] = 1;
        blue_noise[best / BLUE_N][best % BLUE_N] = (unsigned char)(rank * 256 / (BLUE_N * BLUE_N));
        int bx = best % BLUE_N, by = best / BLUE_N;
        for (int y = 0; y < BLUE_N; y++)
            for (int x = 0; x < BLUE_N; x++)
                energy[y * BLUE_N + x] += kernel[(y - by) & (BLUE_N - 1)][(x - bx) & (BLUE_N - 1)];
    }
}

/* The dithers, each a threshold map: for every pixel a level 0..255 the
   colour is nudged by, above or below the middle.
     Bayer       the ordered 4x4 grid: an even checker of dots
     blue noise  a grain with no pattern in it
     lines       Bayer's levels laid out along the rows: horizontal dashes
     halftone    dots that grow from a centre and clump, like print
     strokes     a diagonal ramp: the shade goes on in slanted brush strokes
     Bayer 8x8   the ordered grid, finer, with more steps between shades */
enum { DITHER_BAYER, DITHER_BLUE, DITHER_LINES, DITHER_HALFTONE, DITHER_STROKES, DITHER_BAYER8 };
static int threshold_at(int x, int y) {
    static const unsigned char BAYER4[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    static const unsigned char LINES[4][4]  = { { 0, 1, 0, 1 }, { 8, 9, 8, 9 }, { 4, 5, 4, 5 }, { 12, 13, 12, 13 } };
    static const unsigned char DOTS[4][4]   = { { 12, 5, 6, 13 }, { 4, 0, 1, 7 }, { 11, 3, 2, 8 }, { 15, 10, 9, 14 } };
    switch (dither_blue) {
        case DITHER_BLUE:     return blue_noise[y & (BLUE_N - 1)][x & (BLUE_N - 1)];
        case DITHER_LINES:    return LINES[y & 3][x & 3] * 16 + 8;
        case DITHER_HALFTONE: return DOTS[y & 3][x & 3] * 16 + 8;
        case DITHER_STROKES:  return (((x + 2 * y) & 15) * 16 + 8);
        case DITHER_BAYER8: {
            // Bayer's 8x8 from its 4x4: four of them, offset by the 2x2's steps.
            static const unsigned char TWO[2][2] = { { 0, 2 }, { 3, 1 } };
            return (4 * BAYER4[y & 3][x & 3] + TWO[(y >> 2) & 1][(x >> 2) & 1]) * 4 + 2;
        }
        case DITHER_BAYER:
        default:              return BAYER4[y & 3][x & 3] * 16 + 8;
    }
}

/* The textures to try, F8 going round them. */
static const struct { const char* name; float scan; int blue, amp; } TEXTURES[] = {
    { "scan lines, grid dither",   1.00f, 0, 23 },
    { "grid dither",               0.00f, 0, 23 },
    { "blue noise",                0.00f, 1, 23 },
    { "blue noise, soft",          0.00f, 1, 14 },
    { "blue noise, soft, faint scan lines", 0.35f, 1, 14 },
    { "blue noise, faint",         0.00f, 1,  8 },
    { "no dither",                 0.00f, 1,  0 },
    { "lines",                     0.00f, 2, 23 },
    { "halftone dots",             0.00f, 3, 23 },
    { "diagonal strokes",          0.00f, 4, 23 },
    { "fine grid (Bayer 8x8)",     0.00f, 5, 23 },
};
#define TEXTURE_COUNT ((int)(sizeof(TEXTURES) / sizeof(TEXTURES[0])))
static int texture = 0;
static void next_texture(void) {
    texture = (texture + 1) % TEXTURE_COUNT;
    retro_style(TEXTURES[texture].scan, TEXTURES[texture].blue, TEXTURES[texture].amp);
}
static const char* texture_name(void) { return TEXTURES[texture].name; }

/* A deck by day is lit: its middle tones lifted along a soft curve
   (DAY_LIFT of the way to 1 - (1 - x)^2), which rolls off before white, so
   the floors and walls are bright and the highlights still don't burn; its
   lamps glow at DAY_GLOW. By night the deck stays dark and its lamps glow
   the more for it, at NIGHT_GLOW. */
#define DAY_LIFT    0.65f
#define DAY_GLOW    0.64f   // 0.85 till toned down by a quarter
#define NIGHT_GLOW  1.575f  // 2.1 till toned down by a quarter
#define STATION_DITHER 0.3f   // the dither's strength on a deck, of space's

int retro_begin(SDL_Renderer* r) {
    keys();
    scene_of[0] = scene_of[1] = RETRO_PLAIN;
    drawing = on && ready(r);
    held_count = 0;
    if (!drawing) { view_set_base(NULL); return 0; }
    // The views (view.h) are drawn onto this, and filtered all at once at the end.
    view_set_base(full);
    SDL_SetRenderTarget(r, full);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    return 1;
}

static void filter(int w, int h);

/* The frame's coarse pixels, filtered a view at a time: each part in its own
   look, its glow and brightness its own. With one view, all of it at once. */
static void filter_views(int w, int h, int k) {
    SDL_Rect parts[2];
    int part_count = 0, slots[2];
    for (int v = 0; v < 2; v++)
        if (view_frame_area(v, &parts[part_count])) slots[part_count++] = v;
    if (part_count == 0 || (part_count == 1 && parts[0].w == SCREEN_WIDTH && parts[0].h == SCREEN_HEIGHT)) {
        scene = scene_of[part_count ? slots[0] : 0];
        filter(w, h);
        return;
    }
    memcpy(frame_px, pixels, sizeof(Uint32) * w * h);
    for (int p = 0; p < part_count; p++) {
        int x0 = parts[p].x / k, y0 = parts[p].y / k;
        int pw = parts[p].w / k, ph = parts[p].h / k;
        if (x0 + pw > w) pw = w - x0;
        if (y0 + ph > h) ph = h - y0;
        if (pw <= 0 || ph <= 0) continue;
        for (int y = 0; y < ph; y++)
            memcpy(&pixels[y * pw], &frame_px[(y0 + y) * w + x0], sizeof(Uint32) * pw);
        scene = scene_of[slots[p]];
        filter(pw, ph);
        for (int y = 0; y < ph; y++)
            memcpy(&frame_px[(y0 + y) * w + x0], &pixels[y * pw], sizeof(Uint32) * pw);
    }
    memcpy(pixels, frame_px, sizeof(Uint32) * w * h);
}

/* ---- the work shared out ----
   The filter goes over every pixel of the frame, and each row (or blur line)
   is its own business: so the rows are shared among a few threads, each
   taking a band of them, and the frame waits for them all. The result is the
   same to the bit as one thread doing all of it. */

#define BANDS_MAX 4   // this thread and up to three more

typedef void (*BandJob)(int band, int from, int to);
static BandJob band_job;
static int band_rows, band_count = 1;
static SDL_sem* band_go[BANDS_MAX];
static SDL_sem* band_done;

static void run_band(int b) {
    band_job(b, band_rows * b / band_count, band_rows * (b + 1) / band_count);
}

static int band_worker(void* arg) {
    int b = (int)(intptr_t)arg;
    for (;;) {
        SDL_SemWait(band_go[b]);
        run_band(b);
        SDL_SemPost(band_done);
    }
    return 0;
}

// The threads, made once. If they can't be, it all runs here instead.
static void start_bands(void) {
    static int started = 0;
    if (started) return;
    started = 1;
    int want = SDL_GetCPUCount();
    if (want > BANDS_MAX) want = BANDS_MAX;
    band_done = SDL_CreateSemaphore(0);
    if (!band_done) return;
    for (int b = 1; b < want; b++) {
        band_go[b] = SDL_CreateSemaphore(0);
        if (!band_go[b]) break;
        SDL_Thread* t = SDL_CreateThread(band_worker, "retro", (void*)(intptr_t)b);
        if (!t) break;
        SDL_DetachThread(t);
        band_count = b + 1;
    }
}

// Runs `job` over `rows` rows, a band per thread, and returns when all are done.
static void share_rows(BandJob job, int rows) {
    band_job = job;
    band_rows = rows;
    for (int b = 1; b < band_count; b++) SDL_SemPost(band_go[b]);
    run_band(0);
    for (int b = 1; b < band_count; b++) SDL_SemWait(band_done);
}

/* A box blur of `src` into `dst`, `R` either side, across or down: a running
   sum, so it costs the same however far it reaches. Lines `from` to `to`. */
static void box_lines(float (*src)[3], float (*dst)[3], int w, int h, int R, int across, int from, int to) {
    int len = across ? w : h, step = across ? 1 : w;
    for (int l = from; l < to; l++) {
        int base = across ? l * w : l;
        float sum[3] = { 0, 0, 0 };
        int n = 0;
        for (int k = 0; k <= R && k < len; k++) {   // the window round the first one
            const float* p = src[base + k * step];
            sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2];
            n++;
        }
        for (int i = 0; i < len; i++) {
            float* o = dst[base + i * step];
            o[0] = sum[0] / n; o[1] = sum[1] / n; o[2] = sum[2] / n;
            int in = i + R + 1, out = i - R;            // the window moves on one
            if (in < len) { const float* p = src[base + in * step]; sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2]; n++; }
            if (out >= 0) { const float* p = src[base + out * step]; sum[0] -= p[0]; sum[1] -= p[1]; sum[2] -= p[2]; n--; }
        }
    }
}

/* What the bands below work from: the frame part being filtered, and the
   tables made for it. */
static int fw, fh, fgw, fgh;
static long lit_of[BANDS_MAX];
static float (*blur_src)[3], (*blur_dst)[3];
static int blur_r, blur_across;
static int lit_level[256];          // a level, lifted and with the gain
static int nudge_k[256];            // the dither's strength at a brightness, fading toward black
static unsigned char level32[256];  // 0..255 to the 32 steps the palette is chosen on
static short tile[64][64];          // every dither repeats within 64 pixels: one tile of it
static Uint32 colour[64];           // the look's palette, packed
static unsigned char (*look_table)[32][32];
static int glow_add[(MAX_W / 2 + 1) * (MAX_H / 2 + 1)][3];   // the glow at its strength, a cell at a time

// The lights: whatever is bright, lifted out (a 2 x 2 block at a time).
static void pick_lights(int band, int from, int to) {
    long lit = 0;
    for (int gy = from; gy < to; gy++)
        for (int gx = 0; gx < fgw; gx++) {
            float sum[3] = { 0, 0, 0 };
            for (int k = 0; k < 4; k++) {
                Uint32 c = pixels[(gy * 2 + (k >> 1)) * fw + gx * 2 + (k & 1)];
                int R = (c >> 16) & 255, G = (c >> 8) & 255, B = c & 255;
                int hi = R > G ? (R > B ? R : B) : (G > B ? G : B);
                lit += R * 3 + G * 6 + B;
                if (hi <= 176) continue;   // only real lights
                float f = (hi - 176) / (79.0f * 255.0f);
                sum[0] += R * f; sum[1] += G * f; sum[2] += B * f;
            }
            float* g = glow_a[gy * fgw + gx];
            g[0] = sum[0] * 0.25f; g[1] = sum[1] * 0.25f; g[2] = sum[2] * 0.25f;
        }
    lit_of[band] = lit;
}

static void blur_band(int band, int from, int to) {
    (void)band;
    box_lines(blur_src, blur_dst, fgw, fgh, blur_r, blur_across, from, to);
}

static void box(float (*src)[3], float (*dst)[3], int R, int across) {
    blur_src = src; blur_dst = dst; blur_r = R; blur_across = across;
    share_rows(blur_band, across ? fgh : fgw);
}

// Each pixel: lifted, the glow added, nudged by the dither, and to the palette.
static void finish_rows(int band, int from, int to) {
    (void)band;
    int w = fw, gw = fgw, gh = fgh;
    unsigned char (*table)[32][32] = look_table;
    for (int y = from; y < to; y++) {
        int gy = y / 2 < gh ? y / 2 : gh - 1;
        const short* trow = tile[y & 63];
        Uint32* row = &pixels[y * w];
        for (int x = 0; x < w; x++) {
            int gx = x / 2 < gw ? x / 2 : gw - 1;
            const int* g = glow_add[gy * gw + gx];
            Uint32 c = row[x];
            int c0 = lit_level[(c >> 16) & 255] + g[0];
            int c1 = lit_level[(c >> 8) & 255]  + g[1];
            int c2 = lit_level[c & 255]         + g[2];
            // The dither's nudge, fading out toward black: empty space stays solid.
            int lum = (c0 * 3 + c1 * 4 + c2 * 2) / 9;
            int d = trow[x & 63] * nudge_k[lum < 255 ? lum : 255] / (256 * 240);
            int v0 = c0 + d, v1 = c1 + d, v2 = c2 + d;
            int q0 = v0 <= 0 ? 0 : v0 >= 255 ? 31 : level32[v0];
            int q1 = v1 <= 0 ? 0 : v1 >= 255 ? 31 : level32[v1];
            int q2 = v2 <= 0 ? 0 : v2 >= 255 ? 31 : level32[v2];
            row[x] = colour[table[q0][q1][q2]];
        }
    }
}

static void filter(int w, int h) {
    start_bands();
    fw = w; fh = h;
    int gw = w / 2, gh = h / 2;
    fgw = gw; fgh = gh;

    // The lights, lifted out and spread into a glow.
    for (int b = 0; b < BANDS_MAX; b++) lit_of[b] = 0;
    share_rows(pick_lights, gh);
    long lit = 0;   // the scene's brightness, all told
    for (int b = 0; b < BANDS_MAX; b++) lit += lit_of[b];
    /* How strong the glow is goes by how dark the scene is: in the dark of
       space the lights are all there is, and bloom full; in a lit deck they
       would only wash it out. The scan lines take a sixth of the light away;
       in the dark a gain gives it back, where in a lit deck it would only
       pale it. */
    float mean = lit / (10.0f * gw * gh * 4);
    float bloom = mean < 30.0f ? 1.0f : mean > 90.0f ? 0.2f : 1.0f - 0.8f * (mean - 30.0f) / 60.0f;
    float glow_k = 520.0f * bloom;
    if (scene == RETRO_DECK_DAY)   glow_k *= DAY_GLOW;
    if (scene == RETRO_DECK_NIGHT) glow_k *= NIGHT_GLOW;
    // Full gain in the dark; a lit deck under it, so its whites sit below the top.
    const int GAIN = 228 + (int)(72.0f * (bloom - 0.2f) / 0.8f);   // of 256
    // The day's lift, as a table: what each level becomes.
    static int lift[256];
    float lift_k = scene == RETRO_DECK_DAY ? DAY_LIFT : 0.0f;
    // The decks have their own look; space, and a cave, keep the plain one.
    int look_id = scene == RETRO_PLAIN ? LOOK_SPACE : LOOK_STATION;
    const Look* look = &LOOKS[look_id];
    look_table = nearest[look_id];
    for (int v = 0; v < 256; v++) {
        float x = v / 255.0f, curve = 1.0f - (1.0f - x) * (1.0f - x);
        lift[v] = (int)(255.0f * (x + lift_k * (curve - x)) + 0.5f);
    }
    int R = 9 / grid + 1;   // the same reach on screen, whatever the grid
    box(glow_a, glow_b, R, 1);
    box(glow_b, glow_a, R, 0);
    box(glow_a, glow_b, R, 1);
    box(glow_b, glow_a, R, 0);

    // On a deck the dither is half as strong: the stations' art is busy enough.
    int deck_amp = scene == RETRO_PLAIN ? dither_amp : dither_amp * STATION_DITHER;

    /* What finish_rows works out a pixel at a time, made into tables first: it
       runs some 230,000 times a frame, so every sum taken out of it counts.
       Each gives exactly what the sum did. */
    for (int v = 0; v < 256; v++) lit_level[v] = lift[v] * GAIN >> 8;
    for (int lum = 0; lum < 256; lum++) {
        int amp = lum < 10 ? 0 : lum < 40 ? (lum - 10) * 8 : 240;   // of 240
        nudge_k[lum] = deck_amp * amp;
    }
    for (int v = 0; v < 256; v++) level32[v] = (unsigned char)(v * 31 / 255);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) tile[y][x] = (short)(threshold_at(x, y) * 2 - 255);
    for (int c = 0; c < look->count && c < 64; c++)
        colour[c] = 0xFF000000u | ((Uint32)look->palette[c][0] << 16) | ((Uint32)look->palette[c][1] << 8) | look->palette[c][2];
    for (int c = 0; c < gw * gh; c++)
        for (int k = 0; k < 3; k++) glow_add[c][k] = (int)(glow_a[c][k] * glow_k);

    share_rows(finish_rows, h);
}

void retro_end(SDL_Renderer* r, TTF_Font* font) {
    if (font && shown && SDL_GetTicks() - shown < 2500) {
        char note[96];
        if (note_texture) snprintf(note, sizeof(note), "Texture %d of %d: %s (F8)", texture, TEXTURE_COUNT - 1, texture_name());
        else              snprintf(note, sizeof(note), "Retro filter %s (F7)", on ? "on" : "off");
        if (!drawing) draw_text(r, font, note, 60, 50, (SDL_Color){ 220, 232, 255, 255 }, 0);
        else retro_hold_text(r, font, note, 60, 50, (SDL_Color){ 220, 232, 255, 255 }, 0);
    }
    if (!drawing) return;
    view_set_base(NULL);

    // Views that want none of it are copied over as drawn; if that is all of them, nothing is filtered.
    SDL_Rect bare[2];
    int bare_count = 0, views = 0;
    for (int v = 0; v < 2; v++) {
        SDL_Rect area;
        if (!view_frame_area(v, &area)) continue;
        views++;
        if (scene_of[v] == RETRO_NONE) bare[bare_count++] = area;
    }
    if (views == 0 && scene_of[0] == RETRO_NONE) { bare[0] = (SDL_Rect){ 0, 0, VIEW_WIDTH, VIEW_HEIGHT }; bare_count = views = 1; }
    if (views > 0 && bare_count == views) {
        SDL_SetRenderTarget(r, view_screen());
        SDL_RenderCopy(r, full, NULL, NULL);
        flush_text(r);
        drawing = 0;
        return;
    }

    // The average of each block: k*k samples of it, each at 1/(k*k) strength.
    int k = grid, w = VIEW_WIDTH / k, h = VIEW_HEIGHT / k;
    SDL_SetRenderTarget(r, coarse);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    Uint8 share = (Uint8)(256 / (k * k) > 255 ? 255 : 256 / (k * k));
    SDL_SetTextureColorMod(full, share, share, share);
    for (int dy = 0; dy < k; dy++)
        for (int dx = 0; dx < k; dx++) {
            float ox = ((float)dx - (k - 1) / 2.0f) / (float)k;
            float oy = ((float)dy - (k - 1) / 2.0f) / (float)k;
            SDL_FRect to = { -ox, -oy, (float)w, (float)h };
            SDL_RenderCopyF(r, full, NULL, &to);
        }
    SDL_SetTextureColorMod(full, 255, 255, 255);

    // Read back, filter here, and up again.
    if (SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ARGB8888, pixels, w * 4) == 0) {
        filter_views(w, h, k);
        SDL_UpdateTexture(out, NULL, pixels, w * 4);
    }
    SDL_SetRenderTarget(r, view_screen());
    SDL_RenderCopy(r, out, NULL, NULL);

    // Scan lines: the bottom screen row of each of the grid's rows, darkened.
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    // As dark a share of the light whatever the grid: 120 of 255 on a row of 3.
    SDL_SetRenderDrawColor(r, 0, 0, 0, (Uint8)((360 / k > 200 ? 200 : 360 / k) * scan_k));
    for (int y = k - 1; scan_k > 0.0f && y < VIEW_HEIGHT; y += k) {
        SDL_Rect line = { 0, y, VIEW_WIDTH, k >= 4 ? 2 : 1 };
        SDL_RenderFillRect(r, &line);
    }
    for (int i = 0; i < bare_count; i++) SDL_RenderCopy(r, full, &bare[i], &bare[i]);
    flush_text(r);   // the words, sharp, over it all
    drawing = 0;
}
