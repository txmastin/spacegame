#include "session.h"
#include "deck_art.h"
#include "story.h"
#include "refine.h"
#include "station_draw.h"
#include "station_map.h"
#include "people.h"
#include "sprite.h"
#include "decor.h"
#include "clock.h"

#include <SDL_image.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define PACK  "assets/starship_interiors/"
#define QUARTER (TILE_SCREEN / 4)   // a nudge (station_map.h), on screen
#define CREW  PACK "characters/"

static SDL_Renderer* renderer_seen = NULL;

/* ---- the four palettes ----

   The pack comes in four palettes with the same files in each: the fleet's
   grey, a liner's cream and bronze, a warship's olive, and a rusted hulk.
   Each district is built in one, so the stations do not all look alike. */

enum { PAL_FLEET, PAL_LUXURY, PAL_MILITARY, PAL_DERELICT, PAL_COUNT };
static const char* const PAL_DIRS[PAL_COUNT] = {
    PACK, PACK "variants/luxury/", PACK "variants/military/", PACK "variants/derelict/",
};

// By district, in geo's order: the Hub, Foundry Row, Far Reach, Exchange,
// Old Spire, Lantern Deck, Gate Ward, Drift End.
static const unsigned char DISTRICT_PALETTE[GEO_DISTRICT_COUNT] = {
    PAL_FLEET, PAL_DERELICT, PAL_DERELICT, PAL_LUXURY, PAL_LUXURY, PAL_MILITARY, PAL_MILITARY, PAL_DERELICT,
};

static int palette = PAL_FLEET;   // for whatever is being drawn now

// The five underways' palettes and decks (station_map.h's DEEP_STYLE order).
static const unsigned char DEEP_PALETTE[DEEP_STYLE_COUNT] = {
    PAL_FLEET, PAL_DERELICT, PAL_FLEET, PAL_LUXURY, PAL_MILITARY,
};

static int palette_of(int x, int y) {
    int style = station_map_deep_style();
    if (style >= 0) return DEEP_PALETTE[style];
    int d = station_map_district_at(x, y);
    if (d < 0) {
        // Walls belong to no district: take the nearest floor's.
        for (int r = 1; r <= 2 && d < 0; r++)
            for (int k = 0; k < 4 && d < 0; k++)
                d = station_map_district_at(x + (k == 0 ? r : k == 1 ? -r : 0), y + (k == 2 ? r : k == 3 ? -r : 0));
    }
    return (d >= 0 && d < GEO_DISTRICT_COUNT) ? DISTRICT_PALETTE[d] : PAL_FLEET;
}

/* ---- textures: one table, by path and palette ---- */

/* A picture, and its mirrored and turned copies as they are asked for:
   [orient] by ORIENT_MIRROR and quarter turns (station_map.h). Made from the
   pixels, so drawing never needs the renderer to flip or turn anything. */
typedef struct {
    SDL_Texture* tex; int w, h; int tried;
    char path[160];
    SDL_Texture* turned[8]; int turned_w[8], turned_h[8]; unsigned char turned_tried[8];
} Art;

#define ART_SLOTS 4096
typedef struct { char key[64]; signed char pal; Art art; } ArtSlot;
static ArtSlot art_slots[ART_SLOTS];

static void load(Art* a, const char* path) {
    if (a->tried) return;
    a->tried = 1;
    snprintf(a->path, sizeof(a->path), "%s", path);
    a->tex = sprite_load(renderer_seen, path);
    if (a->tex) sprite_source_size(a->tex, &a->w, &a->h);
}

// `rel` under the pack, in palette `pal`; -1 for the pack's own (glow, crew).
static Art* art_in(int pal, const char* rel) {
    unsigned h = 2166136261u ^ (unsigned)(pal + 7);
    for (const char* c = rel; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
    for (int probe = 0; probe < ART_SLOTS; probe++) {
        ArtSlot* s = &art_slots[(h + (unsigned)probe) % ART_SLOTS];
        if (s->key[0] && s->pal == pal && !strcmp(s->key, rel)) return &s->art;
        if (!s->key[0]) {
            snprintf(s->key, sizeof(s->key), "%s", rel);
            s->pal = (signed char)pal;
            char path[160];
            snprintf(path, sizeof(path), "%s%s", pal >= 0 ? PAL_DIRS[pal] : PACK, rel);
            load(&s->art, path);
            return &s->art;
        }
    }
    static Art none;
    return &none;
}

static Art* art(const char* fmt, ...) {
    char rel[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(rel, sizeof(rel), fmt, ap);
    va_end(ap);
    return art_in(palette, rel);
}

static int in_flight = 0;   // deck_art_set_in_flight

/* The art turned to `orient`, frame by frame for an animation strip of
   `frames`, with its size in art pixels. */
static SDL_Texture* oriented(Art* a, int frames, int orient, int* w, int* h) {
    orient &= 7;
    if (!orient || !a->tex) { *w = a->w; *h = a->h; return a->tex; }
    if (!a->turned_tried[orient]) {
        a->turned_tried[orient] = 1;
        SDL_Surface* raw = IMG_Load(a->path);
        SDL_Surface* src = raw ? SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0) : NULL;
        if (raw) SDL_FreeSurface(raw);
        if (src) {
            if (frames < 1) frames = 1;
            int fw = src->w / frames, fh = src->h, turns = orient >> 1, mirror = orient & 1;
            int ow = (turns & 1) ? fh : fw, oh = (turns & 1) ? fw : fh;
            SDL_Surface* out = SDL_CreateRGBSurfaceWithFormat(0, ow * frames, oh, 32, SDL_PIXELFORMAT_ARGB8888);
            if (out) {
                SDL_LockSurface(src);
                SDL_LockSurface(out);
                for (int f = 0; f < frames; f++)
                    for (int v = 0; v < fh; v++)
                        for (int u = 0; u < fw; u++) {
                            Uint32 px = ((Uint32*)((Uint8*)src->pixels + v * src->pitch))[f * fw + u];
                            int mu = mirror ? fw - 1 - u : u;   // mirrored first, then turned clockwise
                            int dx, dy;
                            switch (turns) {
                                case 1:  dx = fh - 1 - v;  dy = mu;          break;
                                case 2:  dx = fw - 1 - mu; dy = fh - 1 - v;  break;
                                case 3:  dx = v;           dy = fw - 1 - mu; break;
                                default: dx = mu;          dy = v;           break;
                            }
                            ((Uint32*)((Uint8*)out->pixels + dy * out->pitch))[f * ow + dx] = px;
                        }
                SDL_UnlockSurface(out);
                SDL_UnlockSurface(src);
                a->turned[orient] = SDL_CreateTextureFromSurface(renderer_seen, out);
                if (a->turned[orient]) SDL_SetTextureBlendMode(a->turned[orient], SDL_BLENDMODE_BLEND);
                a->turned_w[orient] = out->w;
                a->turned_h[orient] = out->h;
                SDL_FreeSurface(out);
            }
            SDL_FreeSurface(src);
        }
    }
    if (!a->turned[orient]) { *w = a->w; *h = a->h; return a->tex; }
    *w = a->turned_w[orient];
    *h = a->turned_h[orient];
    return a->turned[orient];
}

// Draws art with its top-left at (x, y), at the station's scale.
static void put(SDL_Renderer* r, const Art* a, int x, int y) {
    if (!a->tex) return;
    SDL_Rect dst = { x, y, a->w * TILE_SCALE, a->h * TILE_SCALE };
    SDL_RenderCopy(r, a->tex, NULL, &dst);
}

// Draws art standing on a tile: its bottom edge on the tile's, centred.
/* How the piece being drawn now is drawn: mirrored or not, and for decorate
   mode's ghosts, see-through and tinted. */
static int        draw_orient = 0;   // ORIENT_MIRROR and quarter turns
static Uint8      draw_alpha = 255;
static SDL_Color  draw_tint  = { 255, 255, 255, 255 };
static int        draw_add   = 0;     // laid on as light (additive), for the night's lit machines

static void copy_piece(SDL_Renderer* r, SDL_Texture* tex, const SDL_Rect* src, const SDL_Rect* dst) {
    int modded = draw_alpha != 255 || draw_tint.r != 255 || draw_tint.g != 255 || draw_tint.b != 255;
    if (draw_add) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_ADD);
    if (modded) {
        SDL_SetTextureAlphaMod(tex, draw_alpha);
        SDL_SetTextureColorMod(tex, draw_tint.r, draw_tint.g, draw_tint.b);
    }
    SDL_RenderCopy(r, tex, src, dst);
    if (draw_add) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    if (modded) {
        SDL_SetTextureAlphaMod(tex, 255);
        SDL_SetTextureColorMod(tex, 255, 255, 255);
    }
}

static void stand(SDL_Renderer* r, Art* a, int sx, int sy) {
    if (!a->tex) return;
    int w, h;
    SDL_Texture* tex = oriented(a, 1, draw_orient & ORIENT_MIRROR, &w, &h);
    SDL_Rect dst = { sx + TILE_SCREEN / 2 - w * TILE_SCALE / 2, sy + TILE_SCREEN - h * TILE_SCALE,
                     w * TILE_SCALE, h * TILE_SCALE };
    copy_piece(r, tex, NULL, &dst);
}

static unsigned hash2(int x, int y) {
    unsigned h = (unsigned)x * 0x9E3779B1u ^ (unsigned)y * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
    return h;
}

static const Building* building_of(int x, int y) {
    int b = station_map_building_at(x, y);
    return b >= 0 ? station_map_building(b) : NULL;
}

/* ---- props from the catalogue (decor.h) ---- */

static Art* prop_art(const PropDef* p) {
    return p->frames ? art("animated/%s_strip.png", decor_art_file(p)) : art("props/%s.png", decor_art_file(p));
}

// One prop with the middle of its bottom edge at (cx, bottom), animated if it is.
/* ---- hacked robots (foe.h) ---- */

void deck_art_robot(SDL_Renderer* r, int tx, int ty, int sx, int sy, const char* name,
                    int frames, int frame_ms, Uint32 phase, int mirror, int wrecked) {
    renderer_seen = r;
    int was = palette;
    palette = palette_of(tx, ty);   // the same machines as stand about the deck here
    Art* a = frames > 1 ? art("animated/%s_strip.png", name) : art("props/%s.png", name);
    palette = was;
    if (!a->tex) return;
    if (frames < 1) frames = 1;

    int w, h;
    SDL_Texture* tex = oriented(a, frames, mirror ? ORIENT_MIRROR : 0, &w, &h);
    int fw = w / frames;
    Uint32 now = SDL_GetTicks();
    int frame = (wrecked || frames == 1) ? 0 : sprite_frame_at(now, phase, frames, frame_ms);
    SDL_Rect src = { frame * fw, 0, fw, h };
    SDL_Rect dst = { sx + TILE_SCREEN / 2 - fw * TILE_SCALE / 2, sy + TILE_SCREEN - h * TILE_SCALE,
                     fw * TILE_SCALE, h * TILE_SCALE };

    if (wrecked) {
        // Dead and dark, sagging onto the deck.
        dst.y += TILE_SCALE * 2;
        SDL_SetTextureColorMod(tex, 130, 118, 112);
        SDL_RenderCopy(r, tex, &src, &dst);
        SDL_SetTextureColorMod(tex, 255, 255, 255);
        return;
    }

    // Whatever got into it shows as a red cast.
    SDL_SetTextureColorMod(tex, 255, 150, 140);
    SDL_RenderCopy(r, tex, &src, &dst);
    SDL_SetTextureColorMod(tex, 255, 255, 255);
}

/* ---- caves: assets/Cave_Classic.png, one sheet of 16-pixel tiles ---- */

static Art* cave_sheet(void) {
    static Art sheet;
    load(&sheet, "assets/Cave_Classic.png");
    return &sheet;
}

/* ---- cursed caves: assets/cursed_land, a sheet per kind of thing ---- */

/* Pixel sheets read tile by tile, so loaded exactly as they are: the sprite
   cache shrinks anything big to save memory, which would move every tile. */
static void load_exact(Art* a, const char* path) {
    if (a->tried) return;
    a->tried = 1;
    snprintf(a->path, sizeof(a->path), "%s", path);
    SDL_Surface* s = IMG_Load(path);
    if (!s) { SDL_Log("deck_art: could not load %s (%s)", path, IMG_GetError()); return; }
    a->tex = SDL_CreateTextureFromSurface(renderer_seen, s);
    a->w = s->w;
    a->h = s->h;
    SDL_FreeSurface(s);
    if (a->tex) SDL_SetTextureBlendMode(a->tex, SDL_BLENDMODE_BLEND);
}

enum { CURSED_GROUND, CURSED_COASTS, CURSED_RIPPLES, CURSED_SPOTS, CURSED_DETAILS, CURSED_SHEETS };
static Art* cursed_sheet(int which) {
    static Art sheets[CURSED_SHEETS];
    static const char* const PATHS[CURSED_SHEETS] = {
        "assets/cursed_land/PNG/Ground.png",
        "assets/cursed_land/PNG/Water_coasts.png",                 // 6 frames, 5 rows apart
        "assets/cursed_land/Tiled_files/water_detilazation.png",   // 6 frames, 13 rows apart
        "assets/cursed_land/PNG/spots.png",
        "assets/cursed_land/PNG/details.png",
    };
    load_exact(&sheets[which], PATHS[which]);
    return &sheets[which];
}

static void cursed_part(SDL_Renderer* r, int which, int col, int row, int sx, int sy) {
    Art* sheet = cursed_sheet(which);
    if (!sheet->tex) return;
    SDL_Rect src = { col * 16, row * 16, 16, 16 };
    SDL_Rect dst = { sx, sy, TILE_SCREEN, TILE_SCREEN };
    copy_piece(r, sheet->tex, &src, &dst);
}

// One of the cursed pieces, from its own file (decor_cursed_source).
static Art* cursed_piece_art(const char* file) {
    static Art pieces[16];
    static const char* names[16];
    for (int i = 0; i < 16; i++) {
        if (names[i] == file) return &pieces[i];
        if (!names[i]) {
            char path[160];
            snprintf(path, sizeof(path), "assets/cursed_land/PNG/Objects_separetely/%s", file);
            names[i] = file;
            load_exact(&pieces[i], path);
            return &pieces[i];
        }
    }
    return &pieces[0];
}

// A piece of the cave sheet, `tw` x `th` tiles from tile (col, row), its top-left at (sx, sy).
static void cave_part(SDL_Renderer* r, int col, int row, int tw, int th, int sx, int sy) {
    Art* sheet = cave_sheet();
    if (!sheet->tex) return;
    SDL_Rect src = { col * 16, row * 16, tw * 16, th * 16 };
    SDL_Rect dst = { sx, sy, tw * TILE_SCREEN, th * TILE_SCREEN };
    copy_piece(r, sheet->tex, &src, &dst);
}

static void draw_prop(SDL_Renderer* r, int id, int cx, int bottom, unsigned phase) {
    const PropDef* p = decor_prop(id);
    if (!p) return;
    int cave_x, cave_y;
    const char* cursed_file;
    if (decor_cave_rect(id, &cave_x, &cave_y) || decor_cursed_source(id, &cursed_file, &cave_x, &cave_y)) {
        Art* sheet = decor_cave_rect(id, &cave_x, &cave_y) ? cave_sheet() : cursed_piece_art(cursed_file);
        if (!sheet->tex) return;
        SDL_Rect src = { cave_x, cave_y, p->w, p->h };
        SDL_Rect dst = { cx - p->w * TILE_SCALE / 2, bottom - p->h * TILE_SCALE, p->w * TILE_SCALE, p->h * TILE_SCALE };
        copy_piece(r, sheet->tex, &src, &dst);
        return;
    }
    if (decor_is_wall_tile(id)) {
        // Two of the tileset's tiles, one over the other; these only mirror.
        for (int row = 0; row < 2; row++) {
            Art* t = art("tileset/tiles/%s_%d.png", p->name, row);
            int w, h;
            SDL_Texture* tex = oriented(t, 1, draw_orient & ORIENT_MIRROR, &w, &h);
            if (!tex) continue;
            SDL_Rect dst = { cx - TILE_SCREEN / 2, bottom - (2 - row) * TILE_SCREEN, TILE_SCREEN, TILE_SCREEN };
            copy_piece(r, tex, NULL, &dst);
        }
        return;
    }
    Art* a = prop_art(p);
    int frames = p->frames ? p->frames : 1, w, h;
    SDL_Texture* tex = oriented(a, frames, draw_orient, &w, &h);
    if (!tex) return;
    SDL_Rect src = { 0, 0, w / frames, h };
    if (p->frames) src.x = (int)(((SDL_GetTicks() + phase) / (p->ms ? p->ms : 100)) % p->frames) * src.w;
    SDL_Rect dst = { cx - src.w * TILE_SCALE / 2, bottom - src.h * TILE_SCALE,
                     src.w * TILE_SCALE, src.h * TILE_SCALE };
    copy_piece(r, tex, &src, &dst);
}

// A piece's size in art pixels as it stands, turned or not.
static void turned_size(const PropDef* p, int orient, int* w, int* h) {
    int quarter = (ORIENT_TURNS(orient) & 1) != 0;
    *w = quarter ? p->h : p->w;
    *h = quarter ? p->w : p->h;
}

/* ---- floors ---- */

typedef enum {
    FLOOR_DECK, FLOOR_DECK_DARK, FLOOR_DECK_CLEAN, FLOOR_CORRIDOR, FLOOR_TREAD,
    FLOOR_CARPET, FLOOR_CHECKER, FLOOR_HEX, FLOOR_RUBBER, FLOOR_GRATE, FLOOR_SOIL, FLOOR_KINDS
} Floor;

static const char* const FLOOR_NAMES[FLOOR_KINDS] = {
    "deck", "deck_dark", "deck_clean", "corridor", "tread",
    "carpet", "checker", "hex", "rubber", "grate", "soil",
};

// The back rooms, which belong to nobody, go by what they are.
static Floor theme_floor(int theme) {
    switch (theme) {
        case THEME_STORAGE: return FLOOR_DECK_DARK;
        case THEME_HYDRO:   return FLOOR_SOIL;
        case THEME_ENGINE:  return FLOOR_GRATE;
        case THEME_MEDBAY:  return FLOOR_DECK_CLEAN;
        case THEME_LAB:     return FLOOR_HEX;
        case THEME_GALLEY:  return FLOOR_CHECKER;
        case THEME_SERVERS: return FLOOR_GRATE;
        default:            return FLOOR_DECK;
    }
}

// What the deck is made of here: by what the place is.
static Floor floor_at(int x, int y) {
    static const Floor DEEP_FLOOR[DEEP_STYLE_COUNT] = {
        FLOOR_CORRIDOR, FLOOR_GRATE, FLOOR_TREAD, FLOOR_SOIL, FLOOR_DECK_DARK,
    };
    if (station_map_is_ship()) {   // a ship's inside: by its rooms
        switch (station_map_theme(x, y)) {
            case THEME_BRIDGE: return FLOOR_DECK_CLEAN;
            case THEME_HOME:   return FLOOR_CARPET;
            case THEME_TUNNEL: return FLOOR_CORRIDOR;
            case THEME_ARMORY: return FLOOR_RUBBER;
            default:           return theme_floor(station_map_theme(x, y));
        }
    }
    int style = station_map_deep_style();
    if (style >= 0) {
        // The vaults' freight lanes are marked off in dark deck; the grow
        // decks have walks of rubber across the soil.
        if (style == 2 && x % 10 == 0) return FLOOR_DECK_DARK;
        if (style == 3 && (y % 8 == 0 || x % 14 == 0)) return FLOOR_RUBBER;
        return DEEP_FLOOR[style];
    }
    if (station_map_passage_at_in(station_map_current(), x, y) >= 0) return FLOOR_CORRIDOR;
    const Building* b = building_of(x, y);
    if (!b) {
        int theme = station_map_theme(x, y);
        if (theme >= THEME_FIRST_BACK_ROOM && theme < THEME_FIRST_BACK_ROOM + THEME_BACK_ROOMS)
            return theme_floor(theme);
        return station_map_district_at(x, y) >= 0 ? FLOOR_DECK : FLOOR_DECK_DARK;
    }
    switch (b->kind) {
        case BUILDING_RESIDENCE: return FLOOR_CARPET;
        case BUILDING_HOME:      return FLOOR_CARPET;
        case BUILDING_FOR_SALE:  return FLOOR_DECK_DARK;
        case BUILDING_HOSTEL:    return FLOOR_CARPET;
        case BUILDING_SHOP:
            switch (b->dest) {
                case DEST_LOUNGE:    return FLOOR_CHECKER;
                case DEST_HANGAR:    return FLOOR_TREAD;
                case DEST_SHIPYARD:
                case DEST_OUTFITTER: return FLOOR_TREAD;
                case DEST_ARMORY:    return FLOOR_RUBBER;
                case DEST_TRADER:    return FLOOR_HEX;
                case DEST_AUTHORITY: return FLOOR_RUBBER;
                case DEST_HELION:    return FLOOR_HEX;
                case DEST_BACKROOM:  return FLOOR_GRATE;
                case DEST_ORDER:     return FLOOR_CHECKER;
                default:             return FLOOR_DECK_CLEAN;
            }
    }
    return FLOOR_DECK;
}

static void draw_floor(SDL_Renderer* r, int x, int y, int sx, int sy, Floor f) {
    put(r, art("tileset/tiles/%s_%d.png", FLOOR_NAMES[f], (x & 1) + 2 * (y & 1)), sx, sy);
}

/* Painted on the deck: a mat before a counter, hazard stripes round an engine
   or a bay door. Nine pieces, picked by which neighbours are painted too. */
static void draw_region(SDL_Renderer* r, int x, int y, int sx, int sy) {
    int region = station_map_region(x, y);
    if (!region) return;
    int n = station_map_region(x, y - 1) == region, s = station_map_region(x, y + 1) == region;
    int w = station_map_region(x - 1, y) == region, e = station_map_region(x + 1, y) == region;
    static const char* const PIECE[3][3] = { { "tl", "t", "tr" }, { "l", "c", "r" }, { "bl", "b", "br" } };
    int row = !n ? 0 : !s ? 2 : 1, col = !w ? 0 : !e ? 2 : 1;
    put(r, art("tileset/tiles/%s_%s.png", region == REGION_MAT ? "mat" : "hazard", PIECE[row][col]), sx, sy);
}

/* ---- shadows along walls ---- */

static int solid(TileKind k) { return k == TILE_WALL || k == TILE_FACE; }

static void draw_shadows(SDL_Renderer* r, int x, int y, int sx, int sy) {
    int n = station_map_kind(x, y - 1) == TILE_FACE;
    int w = solid(station_map_kind(x - 1, y)), e = solid(station_map_kind(x + 1, y));
    if (n) put(r, art("tileset/tiles/shadow_n.png"), sx, sy);
    if (w) put(r, art("tileset/tiles/shadow_w.png"), sx, sy);
    if (e) put(r, art("tileset/tiles/shadow_e.png"), sx, sy);
    // Into the corner where a wall's front stops beside you.
    if (!n && !w && station_map_kind(x - 1, y - 1) == TILE_FACE) put(r, art("tileset/tiles/shadow_nw.png"), sx, sy);
    if (!n && !e && station_map_kind(x + 1, y - 1) == TILE_FACE) put(r, art("tileset/tiles/shadow_ne.png"), sx, sy);
}

/* ---- wall tops ---- */

static int is_wall(int x, int y) { return station_map_kind(x, y) == TILE_WALL; }

// Clean rooms are walled in white.
static int white_walls(int x, int y) {
    int theme = station_map_theme(x, y);
    return theme == THEME_HELION || theme == THEME_MEDBAY || theme == THEME_LAB;
}

/* The pack's 47 pieces, named for which neighbours are wall in the order
   n e s w ne se sw nw; a corner counts only where both its sides do. */
static void draw_top(SDL_Renderer* r, int x, int y, int sx, int sy) {
    int n = is_wall(x, y - 1), e = is_wall(x + 1, y), s = is_wall(x, y + 1), w = is_wall(x - 1, y);
    int ne = n && e && is_wall(x + 1, y - 1);
    int se = s && e && is_wall(x + 1, y + 1);
    int sw = s && w && is_wall(x - 1, y + 1);
    int nw = n && w && is_wall(x - 1, y - 1);
    put(r, art("tileset/tiles/top_%s_%d%d%d%d%d%d%d%d.png", white_walls(x, y) ? "white" : "hull",
               n, e, s, w, ne, se, sw, nw), sx, sy);
}

/* ---- wall fronts ---- */

static const char* const FACE_NAMES[FACE_STYLES] = { "bulkhead", "clean", "quarters", "engine", "cargo", "hydro" };
enum { END_L, END_M, END_M2, END_R, END_S, END_KINDS };
static const char* const END_NAMES[END_KINDS] = { "l", "m", "m2", "r", "s" };

static FaceStyle face_style(int x, int y) { return station_map_face_style(x, y); }

// Part of the same run of wall front: another front, or a doorway through it.
static int in_front_run(int x, int y, int row) {
    return station_map_face_row(x, y) == row &&
           (station_map_kind(x, y) == TILE_FACE || station_map_kind(x, y) == TILE_DOOR);
}

static void draw_face(SDL_Renderer* r, int x, int y, int sx, int sy, int row) {
    int left = in_front_run(x - 1, y, row), right = in_front_run(x + 1, y, row);
    int end = (!left && !right) ? END_S : !left ? END_L : !right ? END_R : ((x & 1) ? END_M2 : END_M);
    put(r, art("tileset/tiles/face_%s_%d%s.png", FACE_NAMES[face_style(x, y)], row - 1, END_NAMES[end]), sx, sy);
}

/* ---- landing pads ---- */

static const char* const PAD_NAMES[9] = { "tl", "t", "tr", "l", "c", "r", "bl", "b", "br" };

static void draw_pad(SDL_Renderer* r, int x, int y, int sx, int sy) {
    draw_floor(r, x, y, sx, sy, FLOOR_TREAD);
    int b = station_map_berth_at(x, y);
    if (b < 0) return;
    // Marked out in hazard stripes, round the pad's edge.
    int x0, y0, x1, y1;
    station_map_berth_rect(b, &x0, &y0, &x1, &y1);
    int col = x == x0 ? 0 : x == x1 ? 2 : 1;
    int row = y == y0 ? 0 : y == y1 ? 2 : 1;
    put(r, art("tileset/tiles/hazard_%s.png", PAD_NAMES[row * 3 + col]), sx, sy);
}
/* ---- the tile pass ---- */

// A counter: a worktop with its front toward you, run together with its
// neighbours, and a stripe in the colour of what it is for.
static SDL_Color counter_accent(StationDest dest);

SDL_Color deck_art_dest_color(StationDest dest) {
    return counter_accent(dest);
}

static SDL_Color counter_accent(StationDest dest) {
    switch (dest) {
        case DEST_SHIPYARD:  return (SDL_Color){ 220, 150,  60, 255 };
        case DEST_OUTFITTER: return (SDL_Color){ 160, 170, 190, 255 };
        case DEST_TRADER:    return (SDL_Color){ 230, 200,  80, 255 };
        case DEST_LOUNGE:    return (SDL_Color){ 170, 110,  70, 255 };
        case DEST_HANGAR:    return (SDL_Color){  70, 220, 200, 255 };
        case DEST_TRAM:      return (SDL_Color){ 230,  90,  90, 255 };
        case DEST_POST:      return (SDL_Color){ 230, 170,  80, 255 };
        case DEST_ASCENSION: return (SDL_Color){ 170, 120, 230, 255 };
        case DEST_BROKER:    return (SDL_Color){ 110, 200, 130, 255 };
        case DEST_ARMORY:    return (SDL_Color){ 200,  70,  60, 255 };
        case DEST_AUTHORITY: return (SDL_Color){  90, 140, 230, 255 };
        case DEST_HELION:    return (SDL_Color){ 120, 220, 240, 255 };
        case DEST_BACKROOM:  return (SDL_Color){ 120,  90, 130, 255 };
        case DEST_ORDER:     return (SDL_Color){ 180, 130, 255, 255 };
        default:             return (SDL_Color){ 120, 200, 230, 255 };
    }
}

static void fill(SDL_Renderer* r, int sx, int sy, int ax, int ay, int aw, int ah, SDL_Color c) {
    SDL_Rect rect = { sx + ax * TILE_SCALE, sy + ay * TILE_SCALE, aw * TILE_SCALE, ah * TILE_SCALE };
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(r, &rect);
}

static void draw_counter(SDL_Renderer* r, int x, int y, int sx, int sy) {
    StationDest dest = station_map_dest(x, y);
    int left = station_map_kind(x - 1, y) == TILE_COUNTER && station_map_dest(x - 1, y) == dest;
    int right = station_map_kind(x + 1, y) == TILE_COUNTER && station_map_dest(x + 1, y) == dest;
    int l = left ? 0 : 1, w = 16 - l - (right ? 0 : 1);
    SDL_Color accent = counter_accent(dest);
    fill(r, sx, sy, l, 15, w, 1, (SDL_Color){ 0, 0, 0, 80 });                 // shadow
    fill(r, sx, sy, l, 3, w, 7, (SDL_Color){ 176, 182, 196, 255 });           // worktop
    fill(r, sx, sy, l, 3, w, 1, (SDL_Color){ 214, 220, 232, 255 });
    fill(r, sx, sy, l, 10, w, 5, (SDL_Color){ 88, 94, 110, 255 });            // front
    fill(r, sx, sy, l, 11, w, 1, accent);
    if (!left)  fill(r, sx, sy, 1, 3, 1, 12, (SDL_Color){ 70, 74, 88, 255 });
    if (!right) fill(r, sx, sy, 14, 3, 1, 12, (SDL_Color){ 70, 74, 88, 255 });
}

// The contract board: a corkboard on legs, pinned with notices. Two tiles
// wide; each draws its half.
static void draw_board(SDL_Renderer* r, int x, int y, int sx, int sy) {
    int left = station_map_kind(x - 1, y) != TILE_BOARD;
    int right = station_map_kind(x + 1, y) != TILE_BOARD;
    fill(r, sx, sy, left ? 2 : 0, 13, right ? (left ? 12 : 14) : (left ? 14 : 16), 2, (SDL_Color){ 0, 0, 0, 90 });
    if (left)  fill(r, sx, sy, 3, 9, 2, 5, (SDL_Color){ 70, 74, 88, 255 });
    if (right) fill(r, sx, sy, 11, 9, 2, 5, (SDL_Color){ 70, 74, 88, 255 });
    fill(r, sx, sy, left ? 1 : 0, 0, 16 - (left ? 1 : 0) - (right ? 1 : 0), 10, (SDL_Color){ 96, 102, 118, 255 });
    fill(r, sx, sy, left ? 2 : 0, 1, 16 - (left ? 2 : 0) - (right ? 2 : 0), 8, (SDL_Color){ 168, 128, 84, 255 });
    const int px[2][3] = { { 4, 9, 6 }, { 2, 7, 11 } };
    const int py[2][3] = { { 2, 2, 5 }, { 3, 2, 4 } };
    for (int k = 0; k < 3; k++)
        fill(r, sx, sy, px[left ? 0 : 1][k], py[left ? 0 : 1][k], 3, 3,
             k == 2 ? (SDL_Color){ 240, 220, 150, 255 } : (SDL_Color){ 228, 228, 218, 255 });
    fill(r, sx, sy, px[left ? 0 : 1][0] + 1, py[left ? 0 : 1][0], 1, 1, (SDL_Color){ 200, 50, 50, 255 });
}


/* ---- sliding doors ---- */

#define DOOR_MAX       96
#define DOOR_FRAMES     8      // the strip: shut, then sliding, then wide open
#define DOOR_OPEN_MS  320
#define DOOR_SHUT_MS  480
#define DOOR_REACH_ROWS 2      // the front square above a door's upper row

// The doors that are open or moving; any other door is shut. Each is keyed
// by its upper tile, the one just under the wall's top.
typedef struct { short x, y; float open; int wanted; } Door;
static Door doors[DOOR_MAX];
static int door_count = 0;
static int doors_station = -1;
static Uint32 doors_last = 0;

static Door* door_find(int x, int y, int add) {
    for (int i = 0; i < door_count; i++)
        if (doors[i].x == x && doors[i].y == y) return &doors[i];
    if (!add || door_count >= DOOR_MAX) return NULL;
    Door* d = &doors[door_count++];
    d->x = (short)x; d->y = (short)y; d->open = 0.0f; d->wanted = 0;
    return d;
}

// A doorway with wall front either side (or more doorway, for a wide one):
// one with a door in it.
static int door_side(int x, int y, int row) {
    TileKind k = station_map_kind(x, y);
    return k == TILE_FACE || (k == TILE_DOOR && station_map_face_row(x, y) == row);
}

static int door_framed(int x, int y, int row) {
    return door_side(x - 1, y, row) && door_side(x + 1, y, row);
}

static int door_frame(int x, int top) {
    const Door* d = door_find(x, top, 0);
    if (!d) return 0;
    int f = (int)(d->open * (DOOR_FRAMES - 1) + 0.5f);
    return f < 0 ? 0 : f >= DOOR_FRAMES ? DOOR_FRAMES - 1 : f;
}

/* How a door looks shut, by what is behind it: homes have the blue door,
   back rooms the hazard-striped one, everywhere else the plain slider. The
   wall's own gap above the doorway says whose door it is. */
static const char* door_style(int x, int top) {
    const Building* b = building_of(x, top - 1);
    if (b && (b->kind == BUILDING_RESIDENCE || b->kind == BUILDING_HOME)) return "door_blue";
    int theme = station_map_theme(x, top - 1);
    if ((b && b->dest == DEST_BACKROOM) ||
        (theme >= THEME_FIRST_BACK_ROOM && theme < THEME_FIRST_BACK_ROOM + THEME_BACK_ROOMS))
        return "door_hazard";
    return "door_slide";
}

void deck_art_doors_begin(void) {
    if (doors_station != station_map_current()) {   // another station's doors
        door_count = 0;
        doors_station = station_map_current();
    }
    for (int i = 0; i < door_count; i++) doors[i].wanted = 0;
}

void deck_art_doors_near(float tx, float ty) {
    // Only from the square in front of a door, either side, or from in the
    // doorway itself: its two rows through the wall's front and the gap in
    // the wall's top above them.
    int x = (int)floorf(tx + 0.5f), y = (int)floorf(ty + 0.5f);
    for (int top = y - DOOR_REACH_ROWS; top <= y + DOOR_REACH_ROWS; top++) {
        if (station_map_kind(x, top) != TILE_DOOR || station_map_face_row(x, top) != 1) continue;
        if (y < top - DOOR_REACH_ROWS || y > top + 1 + 1) continue;   // above, or below the front square
        Door* d = door_find(x, top, 1);
        if (d) d->wanted = 1;
    }
}

void deck_art_doors_step(Uint32 now) {
    float dt = doors_last ? (float)(now - doors_last) : 0.0f;
    if (dt > 250.0f) dt = 250.0f;   // a stall does not throw every door open
    doors_last = now;
    for (int i = 0; i < door_count; i++) {
        Door* d = &doors[i];
        if (d->wanted) { d->open += dt / DOOR_OPEN_MS; if (d->open > 1.0f) d->open = 1.0f; }
        else           { d->open -= dt / DOOR_SHUT_MS; if (d->open < 0.0f) d->open = 0.0f; }
    }
    // Shut doors need no keeping.
    for (int i = 0; i < door_count; )
        if (!doors[i].wanted && doors[i].open <= 0.0f) doors[i] = doors[--door_count];
        else i++;
}

/* The door again with its dark opening cut out: the frame, and any panel not
   yet slid away. Drawn over whoever is in the doorway, so they walk between
   the posts rather than over the door. One per palette; the opening's two
   shades are read off the wide-open frame. */
static SDL_Texture* door_front_strip(SDL_Renderer* r, int pal) {
    static SDL_Texture* tex[PAL_COUNT];
    static int tried[PAL_COUNT];
    if (tried[pal]) return tex[pal];
    tried[pal] = 1;
    char path[160];
    snprintf(path, sizeof(path), "%sanimated/door_slide_open_strip.png", PAL_DIRS[pal]);
    SDL_Surface* raw = IMG_Load(path);
    if (!raw) return NULL;
    SDL_Surface* s = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(raw);
    if (!s) return NULL;
    SDL_LockSurface(s);
    Uint32 opening[2];
    for (int k = 0; k < 2; k++)
        opening[k] = ((Uint32*)((Uint8*)s->pixels + (8 + 16 * k) * s->pitch))[(DOOR_FRAMES - 1) * 16 + 8] & 0xFFFFFFu;
    for (int y = 0; y < s->h; y++) {
        Uint32* row = (Uint32*)((Uint8*)s->pixels + y * s->pitch);
        for (int x = 0; x < s->w; x++)
            for (int k = 0; k < 2; k++)
                if ((row[x] & 0xFFFFFFu) == opening[k]) row[x] = 0;
    }
    SDL_UnlockSurface(s);
    tex[pal] = SDL_CreateTextureFromSurface(r, s);
    SDL_FreeSurface(s);
    if (tex[pal]) SDL_SetTextureBlendMode(tex[pal], SDL_BLENDMODE_BLEND);
    return tex[pal];
}

void deck_art_door_fronts_on_row(SDL_Renderer* r, int row, int x0, int x1, int cam_x, int cam_y) {
    for (int x = x0; x <= x1; x++) {
        if (station_map_kind(x, row) != TILE_DOOR || station_map_face_row(x, row) != 2) continue;
        int top = row - 1;
        if (!door_framed(x, top, 1) || !door_framed(x, row, 2)) continue;
        int frame = door_frame(x, top);
        if (frame == 0) continue;   // shut: nobody is in it
        SDL_Texture* tex = door_front_strip(r, palette_of(x, top));
        if (!tex) continue;
        SDL_Rect src = { frame * 16, 0, 16, 32 };
        SDL_Rect dst = { x * TILE_SCREEN - cam_x, top * TILE_SCREEN - cam_y, TILE_SCREEN, TILE_SCREEN * 2 };
        SDL_RenderCopy(r, tex, &src, &dst);
    }
}

static void draw_door(SDL_Renderer* r, int x, int y, int sx, int sy, int row) {
    draw_face(r, x, y, sx, sy, row);
    if (!door_framed(x, y, row)) {
        put(r, art("tileset/tiles/door_open_%d.png", row - 1), sx, sy);   // a wide way in: no door
        return;
    }
    int top = y - (row - 1);
    int frame = door_frame(x, top);
    if (frame == 0) {
        put(r, art("tileset/tiles/%s_%d.png", door_style(x, top), row - 1), sx, sy);
        return;
    }
    Art* slide = art("animated/door_slide_open_strip.png");
    if (!slide->tex) return;
    SDL_Rect src = { frame * 16, (row - 1) * 16, 16, 16 };
    SDL_Rect dst = { sx, sy, TILE_SCREEN, TILE_SCREEN };
    SDL_RenderCopy(r, slide->tex, &src, &dst);
}

/* A cave's tiles. Its rock is drawn dark near the rooms and left black
   further in; its floors come in three families, one a room, each with a
   darker shade scattered through. */
static void cave_tile(SDL_Renderer* r, int x, int y, int sx, int sy) {
    TileKind k = station_map_kind(x, y);
    unsigned h = hash2(x, y);
    if (k == TILE_WALL) {
        int near = 0;
        for (int dy = -2; dy <= 3 && !near; dy++)
            for (int dx = -2; dx <= 2 && !near; dx++)
                if (station_map_kind(x + dx, y + dy) != TILE_WALL) near = 1;
        if (!near) return;
        cave_part(r, 17, h % 6 == 0 ? 2 : 3, 1, 1, sx, sy);
        return;
    }
    if (k == TILE_FACE) {
        int row = station_map_face_row(x, y);
        cave_part(r, 17 + (int)(h & 1), row == 1 ? 4 : 5 + (int)((h >> 3) % 2), 1, 1, sx, sy);
        return;
    }
    // Floor, under whatever stands on it.
    static const int FAMILY_ROW[4] = { 3, 3, 6, 0 };   // dirt, dirt, gravel, cobble
    int family = station_map_theme(x, y);
    if (family < 0 || family > 3) family = 1;
    int col = (h >> 5) % 5 == 0 ? 13 : 11;
    if (family == 3 && (h >> 9) % 7 == 0) col = 15;
    cave_part(r, col, FAMILY_ROW[family], 1, 1, sx, sy);
    draw_shadows(r, x, y, sx, sy);
}

/* A cursed cave's tiles. Its rock is a raised plain of flesh, its wall
   fronts a cliff of veins whose roots trail out over the ground below; the
   ground is scattered with marks, and its pools ripple, their shores too. */
#define CURSED_FRAME_MS 150

// The pool whose shore covers (x, y), if any: its top-left and depth.
static int pool_at(int x, int y, int* px, int* py, int* ph) {
    for (int cy = y; cy >= y - 3; cy--)
        for (int cx = x - 2; cx <= x + 1; cx++) {
            if (station_map_kind(cx, cy) != TILE_VOID) continue;
            if (station_map_kind(cx - 1, cy) == TILE_VOID || station_map_kind(cx, cy - 1) == TILE_VOID) continue;
            int h = station_map_kind(cx, cy + 2) == TILE_VOID ? 3 : 2;
            if (y > cy + h) continue;   // below its shore
            *px = cx; *py = cy; *ph = h;
            return 1;
        }
    return 0;
}

static void cursed_tile(SDL_Renderer* r, int x, int y, int sx, int sy) {
    TileKind k = station_map_kind(x, y);
    unsigned h = hash2(x, y);
    int frame = (int)((SDL_GetTicks() / CURSED_FRAME_MS) % 6u);
    int col = x & 1;   // the cliff's art comes in pairs of columns
    if (k == TILE_WALL) {
        int near = 0;
        for (int dy = -2; dy <= 3 && !near; dy++)
            for (int dx = -2; dx <= 2 && !near; dx++)
                if (station_map_kind(x + dx, y + dy) != TILE_WALL) near = 1;
        if (!near) return;
        // The top two rows of the cliff, then the plain above it.
        if (station_map_kind(x, y + 1) == TILE_FACE)
            cursed_part(r, CURSED_GROUND, col, 11, sx, sy);
        else if (station_map_kind(x, y + 2) == TILE_FACE && station_map_kind(x, y + 1) == TILE_WALL)
            cursed_part(r, CURSED_GROUND, col, 10, sx, sy);
        else if (station_map_kind(x, y + 3) == TILE_FACE)
            cursed_part(r, CURSED_GROUND, col, 9, sx, sy);   // vein tips, leading into the cliff
        else {
            cursed_part(r, CURSED_COASTS, 5, 0, sx, sy);      // the plain, tan
            if (h % 13 == 0) cursed_part(r, CURSED_DETAILS, 3 + (int)((h >> 8) % 3u) * 3, 3 + (int)((h >> 11) % 2u), sx, sy);
        }
        return;
    }
    if (k == TILE_FACE) {
        cursed_part(r, CURSED_GROUND, col, 11 + station_map_face_row(x, y), sx, sy);
        return;
    }

    // Ground, or water.
    int px, py, ph;
    int shore = pool_at(x, y, &px, &py, &ph);
    if (k == TILE_VOID) {
        SDL_SetRenderDrawColor(r, 36, 34, 52, 255);
        SDL_Rect all = { sx, sy, TILE_SCREEN, TILE_SCREEN };
        SDL_RenderFillRect(r, &all);
        cursed_part(r, CURSED_RIPPLES, 1 + (x % 14 + 14) % 14, 1 + (y % 10 + 10) % 10 + 13 * frame, sx, sy);
    }
    if (shore) {
        // The shore's stamp, mauve: a 2x3 pool's from column 5, a 2x2's from 9.
        int col0 = ph == 3 ? 5 : 9;
        cursed_part(r, CURSED_COASTS, col0 + (x - px + 1), 31 + (y - py) + 5 * frame, sx, sy);
    } else if (k != TILE_VOID) {
        cursed_part(r, CURSED_COASTS, 5, 30, sx, sy);   // plain ground
        // Marks: pale spots, and now and then a vein or a star of growth.
        if (h % 9 == 0)
            cursed_part(r, CURSED_SPOTS, (int)((h >> 8) % 14u), (int)((h >> 12) % 4u), sx, sy);
        else if (h % 23 == 1) {
            static const unsigned char MARKS[][2] = {
                { 0, 2 }, { 1, 2 }, { 3, 2 }, { 5, 2 }, { 8, 2 }, { 9, 2 }, { 9, 6 }, { 10, 7 }, { 4, 3 }, { 8, 5 },
            };
            int m = (int)((h >> 8) % (sizeof(MARKS) / sizeof(MARKS[0])));
            cursed_part(r, CURSED_DETAILS, MARKS[m][0], MARKS[m][1], sx, sy);
        }
    }
    // The cliff's edges: its roots trailing out below, its rim along the top.
    if (station_map_kind(x, y - 1) == TILE_FACE && station_map_face_row(x, y - 1) == 2)
        cursed_part(r, CURSED_GROUND, col, 14, sx, sy);
    if (station_map_kind(x, y + 1) == TILE_WALL)
        cursed_part(r, CURSED_GROUND, col, 8, sx, sy);
    if (k != TILE_VOID) draw_shadows(r, x, y, sx, sy);
}

void deck_art_cave_light(SDL_Renderer* r, int cx, int cy) {
    renderer_seen = r;
    Art* a = art_in(-1, "glow/glow_amber_128.png");
    if (!a->tex) return;
    SDL_SetTextureBlendMode(a->tex, SDL_BLENDMODE_ADD);
    SDL_SetTextureAlphaMod(a->tex, 120);
    int w = a->w * TILE_SCALE * 2, h = a->h * TILE_SCALE * 2;
    SDL_Rect dst = { cx - w / 2, cy - h / 2, w, h };
    SDL_RenderCopy(r, a->tex, NULL, &dst);
    SDL_SetTextureAlphaMod(a->tex, 255);
}

// In front of a tram stop: an arrow into each door. (The wall's own art has
// the hazard trim along its foot.)
static void draw_tram_deck(SDL_Renderer* r, int x, int y, int sx, int sy) {
    if (station_map_kind(x, y - 1) == TILE_FACE && station_map_dest(x, y - 1) == DEST_TRAM)
        put(r, art("props/floor_decal_arrow.png"), sx, sy);
}

void deck_art_tile(SDL_Renderer* r, int x, int y, int sx, int sy) {
    renderer_seen = r;
    if (station_map_is_cave()) {
        palette = PAL_FLEET;
        if (station_map_cave_cursed()) cursed_tile(r, x, y, sx, sy);
        else                           cave_tile(r, x, y, sx, sy);
        return;
    }
    TileKind k = station_map_kind(x, y);
    if (k == TILE_VOID) return;
    palette = palette_of(x, y);
    int row = station_map_face_row(x, y);

    /* The ways through (station_map.h portals): a closed hazard door in the
       end wall, or a hatch let into the deck. A teleporter is a prop. */
    int pi = station_map_portal_at(x, y);
    if (pi >= 0) {
        const StationPortal* p = station_map_portal_in(station_map_current(), pi);
        if (p->kind == PORTAL_HATCH) {
            draw_floor(r, x, y, sx, sy, floor_at(x, y));
            int u = x - p->x, v = y - p->y;
            put(r, art("tileset/tiles/grate_%d.png", (u + v * 2) & 3), sx, sy);
            static const char* const RIM[2][2] = { { "tl", "bl" }, { "tr", "br" } };
            put(r, art("tileset/tiles/hazard_%s.png", RIM[u & 1][v & 1]), sx, sy);
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 70);   // a shaft under the grate
            SDL_Rect dark = { sx + (u ? 0 : TILE_SCREEN / 4), sy + (v ? 0 : TILE_SCREEN / 4),
                              TILE_SCREEN * 3 / 4, TILE_SCREEN * 3 / 4 };
            SDL_RenderFillRect(r, &dark);
            return;
        }
        if (p->kind != PORTAL_TELEPORT && p->kind != PORTAL_HELM && p->kind != PORTAL_SEAT) {
            draw_top(r, x, y, sx, sy);
            put(r, art("tileset/tiles/door_hazard_%d.png", (y - p->y) & 1), sx, sy);
            return;
        }
    }

    switch (k) {
        case TILE_WALL:
            draw_top(r, x, y, sx, sy);
            return;

        case TILE_FACE:
            draw_face(r, x, y, sx, sy, row);
            // A tram stop's lift doors, set into the wall.
            if (station_map_dest(x, y) == DEST_TRAM) put(r, art("tileset/tiles/airlock_%d.png", row - 1), sx, sy);
            return;

        case TILE_DOOR:
            if (row) {
                draw_door(r, x, y, sx, sy, row);
            } else {
                draw_floor(r, x, y, sx, sy, floor_at(x, y));
                draw_region(r, x, y, sx, sy);
                draw_shadows(r, x, y, sx, sy);
            }
            return;

        case TILE_PAD:
            draw_pad(r, x, y, sx, sy);
            return;

        default:
            // Floor, and the floor under whatever stands on it.
            draw_floor(r, x, y, sx, sy, floor_at(x, y));
            draw_region(r, x, y, sx, sy);
            draw_shadows(r, x, y, sx, sy);
            draw_tram_deck(r, x, y, sx, sy);
            if (k == TILE_COUNTER) draw_counter(r, x, y, sx, sy);
            if (k == TILE_BOARD)   draw_board(r, x, y, sx, sy);
            return;
    }
}

/* ---- on the walls and the deck: after the tiles, before anyone stands ---- */

// Where a wall piece's bottom edge goes: hung halfway up the wall's two rows,
// a little above the middle. `sy` is the upper row's.
static int wall_bottom(const PropDef* p, int orient, int sy) {
    int w, h;
    turned_size(p, orient, &w, &h);
    int lift = h >= 30 ? 0 : (32 - h) / 2 - 2;
    if (lift < 0) lift = 0;
    return sy + (lift + h) * TILE_SCALE;
}

// A mark on the deck lies flat, its middle on the tile's.
static int decal_bottom(const PropDef* p, int orient, int sy) {
    int w, h;
    turned_size(p, orient, &w, &h);
    return sy + TILE_SCREEN / 2 + h * TILE_SCALE / 2;
}

/* A tram stop's light bars: the pack's warning strip stood on end, its
   lights running down the deck from the foot of the wall at each end of the
   doors. In the deck beside them if there is deck there, else just inside. */
static void tram_lights(SDL_Renderer* r, int x, int y, int cam_x, int cam_y) {
    static int strip = -1;
    if (strip < 0) strip = decor_find("warning_strip");
    if (!strip || station_map_kind(x, y) != TILE_FACE || station_map_face_row(x, y) != 2 ||
        station_map_dest(x, y) != DEST_TRAM)
        return;
    const PropDef* p = decor_prop(strip);
    int bottom = (y + 1) * TILE_SCREEN - cam_y + p->w * TILE_SCALE;   // stood on end: its length down
    for (int side = -1; side <= 1; side += 2) {
        if (station_map_dest(x + side, y) == DEST_TRAM) continue;   // not this end
        int edge = (side < 0 ? x : x + 1) * TILE_SCREEN - cam_x;
        int beside = station_map_passable(x + side, y + 1);
        int cx = beside ? edge + side * 14 : edge - side * 10;
        draw_orient = 1 << 1;   // a quarter turn
        draw_prop(r, strip, cx, bottom, (unsigned)(side + 1) * 370u);
        draw_orient = 0;
    }
}

void deck_art_marks(SDL_Renderer* r, int x0, int y0, int x1, int y1, int cam_x, int cam_y) {
    renderer_seen = r;
    // A cave's way out: the sheet's arch, over the wall's top and both rows of its front.
    int ex, ey;
    if (station_map_cave_exit(&ex, &ey)) {
        if (station_map_cave_cursed()) {
            // A broken stone arch, grown through: the way out (Ruins_3, trimmed).
            Art* arch = cursed_piece_art("Ruins_shadow1_3.png");
            if (arch->tex) {
                SDL_Rect src = { 0, 4, 64, 55 };
                int w = 64 * TILE_SCALE, h = 55 * TILE_SCALE;
                SDL_Rect dst = { (ex + 1) * TILE_SCREEN - w / 2 - cam_x, (ey + 2) * TILE_SCREEN + TILE_SCREEN / 3 - h - cam_y, w, h };
                copy_piece(r, arch->tex, &src, &dst);
            }
        } else {
            cave_part(r, 9, 6, 2, 3, ex * TILE_SCREEN - cam_x, (ey - 1) * TILE_SCREEN - cam_y);
        }
    }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int sx = x * TILE_SCREEN - cam_x, sy = y * TILE_SCREEN - cam_y;
            unsigned phase = hash2(x, y) % 4000u;

            int d = station_map_decal(x, y);
            const PropDef* p = decor_prop(d);
            if (p && p->place != PLACE_AIR) {
                int n = station_map_decor_nudge(x, y, DECOR_DECAL);
                palette = palette_of(x, y);
                draw_orient = station_map_decor_orient(x, y, DECOR_DECAL);
                draw_prop(r, d, sx + TILE_SCREEN / 2 + NUDGE_X(n) * QUARTER,
                          decal_bottom(p, draw_orient, sy) + NUDGE_Y(n) * QUARTER, phase);
            }

            tram_lights(r, x, y, cam_x, cam_y);

            int w = station_map_wall_prop(x, y);
            if (in_flight) {   // a ship's star windows: the stars go by only out flying
                static int still = -1, moving = -1;
                if (still < 0) { still = decor_find("viewport"); moving = decor_find("viewport_stars"); }
                if (in_flight == 2 && w == still && moving > 0) w = moving;
                else if (in_flight == 1 && w == moving && still > 0) w = still;
            }
            p = decor_prop(w);
            if (p && w != PROP_COVERED) {
                int n = station_map_decor_nudge(x, y, DECOR_WALL);
                palette = palette_of(x, y);
                draw_orient = station_map_decor_orient(x, y, DECOR_WALL);
                draw_prop(r, w, sx + TILE_SCREEN / 2 + NUDGE_X(n) * QUARTER,
                          wall_bottom(p, draw_orient, sy) + NUDGE_Y(n) * QUARTER, phase);
            }
            draw_orient = 0;
        }
}

/* ---- furniture ---- */

void deck_art_set_in_flight(int on) { in_flight = on; }

#define PROP_NAMES_MAX 8
typedef struct { const char* names[PROP_NAMES_MAX]; int count; } PropSet;

static const PropSet STORE_CRATES = { { "crate_small", "crate_red", "ration_crate", "barrel_grey", "barrel_blue",
                                        "crate_med", "barrel_fuel", "toolbox" }, 8 };
static const PropSet HOME_CRATES  = { { "locker_grey", "nightstand", "locker_blue", "fridge", "bookshelf" }, 5 };
static const PropSet BEDS         = { { "bed_blue", "bed_green", "bed_red", "bed_amber", "bed_violet" }, 5 };
static const PropSet TABLES       = { { "table_round_small" }, 1 };
static const PropSet PLANTERS     = { { "plant_pot", "plant_tree", "plant_alien", "plant_alien_tree" }, 4 };

static Art* pick(const PropSet* set, int x, int y) {
    return art("props/%s.png", set->names[hash2(x, y) % (unsigned)set->count]);
}

// A plain crate: lockers and the like at home, cargo anywhere else.
static Art* crate_art(int x, int y) {
    const Building* b = building_of(x, y);
    return pick(b && b->kind == BUILDING_RESIDENCE ? &HOME_CRATES : &STORE_CRATES, x, y);
}

// The set the dice pick a standing piece of this kind from, at (x, y).
static const PropSet* dice_set(int kind, int x, int y) {
    switch (kind) {
        case TILE_BED:     return &BEDS;
        case TILE_TABLE:   return &TABLES;
        case TILE_PLANTER: return &PLANTERS;
        default: {
            const Building* b = building_of(x, y);
            return b && b->kind == BUILDING_RESIDENCE ? &HOME_CRATES : &STORE_CRATES;
        }
    }
}

int deck_art_dice_piece(int x, int y) {
    TileKind k = station_map_kind(x, y);
    return decor_find(dice_set(k, x, y)->names[hash2(x, y) % (unsigned)dice_set(k, x, y)->count]);
}


// How far down from its top a piece's surface is, for setting things on it.
static int surface_drop(const char* name) {
    if (!strcmp(name, "table_round_small")) return 10;
    if (!strcmp(name, "coffee_table"))      return 5;
    return 8;
}

/* The screen y of something to set things on at (x, row), and the middle of
   it across in *cx; -1 if there is nothing. */
static int surface_at(int x, int row, int sx, int sy, int* cx) {
    *cx = sx + TILE_SCREEN / 2;
    int id = station_map_prop(x, row);
    TileKind k = station_map_kind(x, row);
    switch (k) {
        case TILE_CRATE: case TILE_TABLE: case TILE_BED: case TILE_PLANTER: {
            if (id == PROP_COVERED) return -1;
            const PropDef* p = decor_prop(id);
            if (p) {
                *cx = sx + decor_tiles_wide(id) * TILE_SCREEN / 2;
                return sy + TILE_SCREEN - (p->h - surface_drop(p->name)) * TILE_SCALE;
            }
            const PropSet* set = dice_set(k, x, row);
            Art* a = pick(set, x, row);
            return sy + TILE_SCREEN - (a->h - surface_drop(set->names[hash2(x, row) % (unsigned)set->count])) * TILE_SCALE;
        }
        case TILE_COUNTER: return sy + 6 * TILE_SCALE;
        case TILE_VOID: case TILE_WALL: case TILE_FACE: return -1;
        default:           return sy + TILE_SCREEN * 3 / 4;   // on the deck itself
    }
}

// One standing piece, anchored at (x, row), and anything on top of it.
static void piece_at(SDL_Renderer* r, int x, int row, int x0, int cam_x, int cam_y) {
    TileKind k = station_map_kind(x, row);
    int sx = x * TILE_SCREEN - cam_x, sy = row * TILE_SCREEN - cam_y;
    palette = palette_of(x, row);
    int id = station_map_prop(x, row);
    if (id == PROP_COVERED) return;
    // An ore refiner, spinning while it has ore to do.
    int refiner = station_map_refiner_at(x, row);
    if (refiner >= 0) {
        static int still = -1, spinning = -1;
        if (still < 0) { still = decor_find("refiner"); spinning = decor_find("centrifuge_spin"); }
        id = refine_waiting(station_map_current(), refiner) > 0 ? spinning : still;
    } else if (station_map_current() >= STATION_MAP_SHIP && station_map_current() < STATION_MAP_SHIP + SESSION_PLAYERS) {
        // A ship's own Ore Refiner: spinning while it works the hold.
        static int still = -1, spinning = -1;
        if (still < 0) { still = decor_find("refiner"); spinning = decor_find("centrifuge_spin"); }
        if (id == still && refine_ship_working(station_map_current() - STATION_MAP_SHIP)) id = spinning;
    }
    if (!id && x < x0) return;
    int nudge = station_map_decor_nudge(x, row, DECOR_PROP);
    sx += NUDGE_X(nudge) * QUARTER;
    sy += NUDGE_Y(nudge) * QUARTER;

    draw_orient = station_map_decor_orient(x, row, DECOR_PROP);
    if (id) {
        int wide = decor_tiles_wide(id);
        draw_prop(r, id, sx + wide * TILE_SCREEN / 2, sy + TILE_SCREEN, hash2(x, row) % 4000u);
    } else {
        switch (k) {
            case TILE_CRATE:   stand(r, crate_art(x, row), sx, sy);        break;
            case TILE_BED:     stand(r, pick(&BEDS, x, row), sx, sy);      break;
            case TILE_TABLE:   stand(r, pick(&TABLES, x, row), sx, sy);    break;
            case TILE_PLANTER: stand(r, pick(&PLANTERS, x, row), sx, sy);  break;
            default: break;
        }
    }
    draw_orient = 0;

    int top = station_map_top(x, row), cx;
    int surface = surface_at(x, row, sx, sy, &cx);
    if (surface < 0) return;
    if (top) {
        int tn = station_map_decor_nudge(x, row, DECOR_TOP);
        draw_orient = station_map_decor_orient(x, row, DECOR_TOP);
        draw_prop(r, top, cx + NUDGE_X(tn) * QUARTER, surface + NUDGE_Y(tn) * QUARTER, 0);
        draw_orient = 0;
    }
}

/* The standing pieces of one row, for drawing among the people on it. A
   piece lying over two rows (a bed) goes in with its head row: whoever
   stands beside that end is drawn over it, as they stand in front. */
void deck_art_props_on_row(SDL_Renderer* r, int row, int x0, int x1, int cam_x, int cam_y) {
    renderer_seen = r;
    for (int x = x0 - 3; x <= x1; x++) {   // wide pieces anchored just out of view still reach in
        if (station_map_piece_rows(x, row) == 1) piece_at(r, x, row, x0, cam_x, cam_y);
        if (station_map_piece_rows(x, row + 1) == 2) piece_at(r, x, row + 1, x0, cam_x, cam_y);
    }
}

/* ---- the first-person view's pieces (fp_view.c) ---- */

int deck_art_has_standing(int x, int y, int* wide) {
    int id = station_map_prop(x, y);
    *wide = 1;
    if (id == PROP_COVERED) return 0;
    TileKind k = station_map_kind(x, y);
    if (id) { *wide = decor_tiles_wide(id); return 1; }
    return station_map_top(x, y) || station_map_refiner_at(x, y) >= 0 ||
           k == TILE_CRATE || k == TILE_BED || k == TILE_TABLE || k == TILE_PLANTER;
}

void deck_art_standing(SDL_Renderer* r, int x, int y, int cam_x, int cam_y) {
    renderer_seen = r;
    piece_at(r, x, y, x, cam_x, cam_y);
}

void deck_art_wall_face(SDL_Renderer* r, int x, int y, int row, int variant, int sx, int sy) {
    renderer_seen = r;
    palette = palette_of(x, y);
    static const int ENDS[4] = { END_M, END_M2, END_L, END_R };
    put(r, art("tileset/tiles/face_%s_%d%s.png", FACE_NAMES[face_style(x, y)], row - 1, END_NAMES[ENDS[variant & 3]]),
        sx, sy);
}

int deck_art_door_look(SDL_Renderer* r, int x, int top, int sx, int sy) {
    renderer_seen = r;
    if (station_map_kind(x, top) != TILE_DOOR || station_map_face_row(x, top) != 1) return 0;
    if (!door_framed(x, top, 1) || !door_framed(x, top + 1, 2)) return 0;   // a wide way in: no door
    palette = palette_of(x, top);
    int frame = door_frame(x, top);
    if (frame == 0) {
        for (int row = 1; row <= 2; row++) {
            draw_face(r, x, top + row - 1, sx, sy + (row - 1) * TILE_SCREEN, row);
            put(r, art("tileset/tiles/%s_%d.png", door_style(x, top), row - 1), sx, sy + (row - 1) * TILE_SCREEN);
        }
        return 1;
    }
    SDL_Texture* tex = door_front_strip(r, palette_of(x, top));
    if (!tex) return 0;
    SDL_Rect src = { frame * 16, 0, 16, 32 };
    SDL_Rect dst = { sx, sy, TILE_SCREEN, TILE_SCREEN * 2 };
    SDL_RenderCopy(r, tex, &src, &dst);
    return 1;
}

void deck_art_gate_face(SDL_Renderer* r, int x, int y, int row, int sx, int sy) {
    renderer_seen = r;
    palette = palette_of(x, y);
    put(r, art("tileset/tiles/airlock_%d.png", row - 1), sx, sy);
}

void deck_art_ceiling(SDL_Renderer* r, int x, int y, int sx, int sy) {
    renderer_seen = r;
    palette = palette_of(x, y);
    put(r, art("tileset/tiles/top_%s_11111111.png", white_walls(x, y) ? "white" : "hull"), sx, sy);
}

/* ---- decorate mode ---- */

// The dice's own standing piece at (x, y): a crate, or a table, bed or planter.
static Art* dice_art(int x, int y) {
    return pick(dice_set(station_map_kind(x, y), x, y), x, y);
}

// Where a piece at anchor (x, y) is drawn: the middle of its bottom edge.
static int piece_spot(int layer, int id, int orient, int nudge, int x, int y, int cam_x, int cam_y,
                      int* cx, int* bottom) {
    int sx = x * TILE_SCREEN - cam_x, sy = y * TILE_SCREEN - cam_y;
    const PropDef* p = decor_prop(id);
    int ok = 1;
    *cx = sx + TILE_SCREEN / 2;
    switch (layer) {
        case DECOR_PROP:
            if (p) *cx = sx + decor_tiles_wide(id) * TILE_SCREEN / 2;
            *bottom = sy + TILE_SCREEN;
            break;
        case DECOR_WALL:
            if (!p) return 0;
            *bottom = wall_bottom(p, orient, sy);
            break;
        case DECOR_DECAL:
            if (!p) return 0;
            *bottom = p->place == PLACE_AIR ? sy - TILE_SCREEN / 2 : decal_bottom(p, orient, sy);
            break;
        case DECOR_TOP: {
            // On whatever stands there, nudged as it is.
            int pn = station_map_decor_nudge(x, y, DECOR_PROP);
            int s = surface_at(x, y, sx + NUDGE_X(pn) * QUARTER, sy + NUDGE_Y(pn) * QUARTER, cx);
            *bottom = s >= 0 ? s : sy + TILE_SCREEN * 3 / 4;
            break;
        }
        default: ok = 0;
    }
    *cx += NUDGE_X(nudge) * QUARTER;
    *bottom += NUDGE_Y(nudge) * QUARTER;
    return ok;
}

static void piece_size(int layer, int id, int orient, int x, int y, int* w, int* h) {
    const PropDef* p = decor_prop(id);
    if (p) {
        turned_size(p, orient, w, h);
        *w *= TILE_SCALE;
        *h *= TILE_SCALE;
        return;
    }
    if (layer == DECOR_PROP) {
        Art* a = dice_art(x, y);
        *w = (a->w ? a->w : 16) * TILE_SCALE;
        *h = (a->h ? a->h : 16) * TILE_SCALE;
        return;
    }
    *w = *h = TILE_SCREEN;
}

void deck_art_piece(SDL_Renderer* r, int layer, int id, int orient, int nudge, int x, int y,
                    int cam_x, int cam_y, Uint8 alpha, SDL_Color tint) {
    renderer_seen = r;
    int cx, bottom;
    if (!piece_spot(layer, id, orient, nudge, x, y, cam_x, cam_y, &cx, &bottom)) return;
    palette = palette_of(x, y);
    draw_orient = orient;
    draw_alpha = alpha;
    draw_tint = tint;
    if (decor_prop(id)) {
        draw_prop(r, id, cx, bottom, 0);
    } else if (layer == DECOR_PROP) {
        stand(r, crate_art(x, y), cx - TILE_SCREEN / 2, bottom - TILE_SCREEN);
    }
    draw_orient = 0;
    draw_alpha = 255;
    draw_tint = (SDL_Color){ 255, 255, 255, 255 };
}

void deck_art_top_on(SDL_Renderer* r, int prop_id, int prop_nudge, int top_id, int top_orient, int top_nudge,
                     int x, int y, int cam_x, int cam_y, Uint8 alpha, SDL_Color tint) {
    const PropDef* p = decor_prop(prop_id);
    if (!p || !decor_prop(top_id)) return;
    int sx = x * TILE_SCREEN - cam_x + NUDGE_X(prop_nudge) * QUARTER;
    int sy = y * TILE_SCREEN - cam_y + NUDGE_Y(prop_nudge) * QUARTER;
    palette = palette_of(x, y);
    draw_orient = top_orient;
    draw_alpha = alpha;
    draw_tint = tint;
    draw_prop(r, top_id, sx + decor_tiles_wide(prop_id) * TILE_SCREEN / 2 + NUDGE_X(top_nudge) * QUARTER,
              sy + TILE_SCREEN - (p->h - surface_drop(p->name)) * TILE_SCALE + NUDGE_Y(top_nudge) * QUARTER, 0);
    draw_orient = 0;
    draw_alpha = 255;
    draw_tint = (SDL_Color){ 255, 255, 255, 255 };
}

void deck_art_piece_bounds(int layer, int id, int orient, int nudge, int x, int y, int cam_x, int cam_y,
                           SDL_Rect* out) {
    int cx, bottom, w, h;
    if (!piece_spot(layer, id, orient, nudge, x, y, cam_x, cam_y, &cx, &bottom)) {
        *out = (SDL_Rect){ x * TILE_SCREEN - cam_x, y * TILE_SCREEN - cam_y, TILE_SCREEN, TILE_SCREEN };
        return;
    }
    piece_size(layer, id, orient, x, y, &w, &h);
    *out = (SDL_Rect){ cx - w / 2, bottom - h, w, h };
}

void deck_art_prop_icon(SDL_Renderer* r, int id, SDL_Rect box) {
    renderer_seen = r;
    const PropDef* p = decor_prop(id);
    if (!p) return;
    palette = PAL_FLEET;
    int cave_x, cave_y;
    const char* cursed_file;
    if (decor_cave_rect(id, &cave_x, &cave_y) || decor_cursed_source(id, &cursed_file, &cave_x, &cave_y)) {
        Art* sheet = decor_cave_rect(id, &cave_x, &cave_y) ? cave_sheet() : cursed_piece_art(cursed_file);
        if (!sheet->tex) return;
        int scale = TILE_SCALE;
        while (scale > 1 && (p->w * scale > box.w || p->h * scale > box.h)) scale--;
        SDL_Rect src = { cave_x, cave_y, p->w, p->h };
        SDL_Rect dst = { box.x + (box.w - p->w * scale) / 2, box.y + (box.h - p->h * scale) / 2, p->w * scale, p->h * scale };
        SDL_RenderCopy(r, sheet->tex, &src, &dst);
        return;
    }
    if (decor_is_wall_tile(id)) {
        int scale = box.h / 32 < TILE_SCALE ? box.h / 32 : TILE_SCALE;
        if (scale < 1) scale = 1;
        for (int row = 0; row < 2; row++) {
            Art* t = art("tileset/tiles/%s_%d.png", p->name, row);
            if (!t->tex) continue;
            SDL_Rect dst = { box.x + (box.w - 16 * scale) / 2, box.y + (box.h - 32 * scale) / 2 + row * 16 * scale,
                             16 * scale, 16 * scale };
            SDL_RenderCopy(r, t->tex, NULL, &dst);
        }
        return;
    }
    Art* a = prop_art(p);
    if (!a->tex) return;
    SDL_Rect src = { 0, 0, p->frames ? a->w / p->frames : a->w, a->h };
    if (p->frames) src.x = (int)((SDL_GetTicks() / (p->ms ? p->ms : 100)) % p->frames) * src.w;
    int scale = TILE_SCALE;
    while (scale > 1 && (src.w * scale > box.w || src.h * scale > box.h)) scale--;
    SDL_Rect dst = { box.x + (box.w - src.w * scale) / 2, box.y + (box.h - src.h * scale) / 2,
                     src.w * scale, src.h * scale };
    SDL_RenderCopy(r, a->tex, &src, &dst);
}

/* ---- light ----

   The pack's light pools, laid over screens, lamps, grow lights and alarms.
   Faint with the lights up, strong once they dim. Drawn after the night. */

static void glow_at(SDL_Renderer* r, int glow, int size, int cx, int cy, Uint8 alpha, float scale) {
    static const char* const NAMES[GLOW_KINDS] = { "", "screen", "amber", "alert", "grow" };
    if (glow <= GLOW_NONE || glow >= GLOW_KINDS) return;
    char rel[48];
    snprintf(rel, sizeof(rel), "glow/glow_%s_%d.png", NAMES[glow], size);
    Art* a = art_in(-1, rel);
    if (!a->tex) return;
    SDL_SetTextureBlendMode(a->tex, SDL_BLENDMODE_ADD);
    SDL_SetTextureAlphaMod(a->tex, alpha);
    int w = (int)(a->w * TILE_SCALE / 2 * scale), h = (int)(a->h * TILE_SCALE / 2 * scale);   // half scale: a pool, not a floodlight
    SDL_Rect dst = { cx - w / 2, cy - h / 2, w, h };
    SDL_RenderCopy(r, a->tex, NULL, &dst);
    SDL_SetTextureAlphaMod(a->tex, 255);
}

#define NIGHT_POOL 3.0f   // how much wider a point light's pool spreads at night
#define NIGHT_LIT  70      // how strongly a glowing machine is lit by its own light at night

/* The lights that are a point -- a bulb, a beacon -- and not a machine that
   glows: at night these get a hot core. And where on the piece the light is,
   as art pixels down from its top (-1: its middle). */
static int point_light(const PropDef* p, int* from_top) {
    static int lamp = -2, beacon = -2;
    if (lamp == -2) { lamp = decor_find("lamp_floor"); beacon = decor_find("alarm_beacon"); }
    const PropDef* lp = lamp >= 0 ? decor_prop(lamp) : NULL, *bp = beacon >= 0 ? decor_prop(beacon) : NULL;
    if (p && p == lp) { *from_top = 4; return 1; }   // the shade, at the top of its pole
    if (p && p == bp) { *from_top = -1; return 1; }
    *from_top = -1;
    return 0;
}

static void glow_for(SDL_Renderer* r, int id, int cx, int cy, Uint8 alpha) {
    const PropDef* p = decor_prop(id);
    if (!p || !p->glow) return;
    // The alarm lights pulse; the rest hold steady.
    if (p->glow == GLOW_ALERT) alpha = (Uint8)(alpha * (0.55f + 0.45f * sinf((float)SDL_GetTicks() / 180.0f)));
    int size = p->w <= 16 ? 32 : p->w < 40 ? 64 : 128;
    if (clock_is_night() && !station_map_is_cave()) {
        /* At night a light is what you see. A bulb: a hot core, bright enough
           for the retro filter to bloom round, in a wide soft pool of its
           colour over the dark deck. A machine that glows is lit by its own
           light instead (deck_art_glows: so is a lamp) and only throws a soft pool, so you
           can still see what it is. */
        int top;
        if (point_light(p, &top)) {
            glow_at(r, p->glow, size, cx, cy, alpha, NIGHT_POOL);
            glow_at(r, p->glow, size, cx, cy, 150, 1.0f);
            glow_at(r, p->glow, size, cx, cy, 255, 0.4f);
        } else {
            float pool = size <= 32 ? 2.2f : size <= 64 ? 1.4f : 1.15f;
            float k = size <= 32 ? 0.6f : 0.4f;   // a big machine has light enough of its own
            glow_at(r, p->glow, size, cx, cy, (Uint8)(alpha * k), pool);
        }
        return;
    }
    glow_at(r, p->glow, size, cx, cy, alpha, 1.0f);
}

// Where a floor piece's light is: its middle, or for a lamp, its shade.
static int light_y(const PropDef* p, int bottom) {
    int top;
    point_light(p, &top);
    return top < 0 ? bottom - p->h * TILE_SCALE / 2 : bottom - p->h * TILE_SCALE + top * TILE_SCALE;
}

void deck_art_glows(SDL_Renderer* r, int x0, int y0, int x1, int y1, int cam_x, int cam_y) {
    int night = clock_is_night() && !station_map_is_cave();
    Uint8 alpha = clock_is_night() ? 200 : 90;
    for (int y = y0; y <= y1 + 1; y++)
        for (int x = x0 - 3; x <= x1; x++) {
            int sx = x * TILE_SCREEN - cam_x, sy = y * TILE_SCREEN - cam_y;
            int id = station_map_prop(x, y), n = station_map_decor_nudge(x, y, DECOR_PROP);
            const PropDef* p = decor_prop(id);
            if (p && id != PROP_COVERED) {
                int cx = sx + decor_tiles_wide(id) * TILE_SCREEN / 2 + NUDGE_X(n) * QUARTER;
                int bottom = sy + TILE_SCREEN + NUDGE_Y(n) * QUARTER;
                glow_for(r, id, cx, light_y(p, bottom), alpha);
                // At night a glowing machine is lit by its own light: its art
                // laid on again as light, so it shows through the dark.
                if (night && p->glow) {
                    palette = palette_of(x, y);
                    draw_orient = station_map_decor_orient(x, y, DECOR_PROP);
                    draw_add = 1;
                    draw_alpha = NIGHT_LIT;
                    draw_prop(r, id, cx, bottom, hash2(x, y) % 4000u);
                    draw_add = 0;
                    draw_alpha = 255;
                    draw_orient = 0;
                }
            }
            int w = station_map_wall_prop(x, y);
            n = station_map_decor_nudge(x, y, DECOR_WALL);
            p = decor_prop(w);
            if (p && w != PROP_COVERED)
                glow_for(r, w, sx + TILE_SCREEN / 2 + NUDGE_X(n) * QUARTER, sy + TILE_SCREEN + NUDGE_Y(n) * QUARTER, alpha);
            int d = station_map_decal(x, y);
            n = station_map_decor_nudge(x, y, DECOR_DECAL);
            if (decor_prop(d))
                glow_for(r, d, sx + TILE_SCREEN / 2 + NUDGE_X(n) * QUARTER, sy + TILE_SCREEN / 2 + NUDGE_Y(n) * QUARTER, alpha);
        }
}

/* ---- in the air: drones drifting over their patch, over everyone ---- */

void deck_art_air(SDL_Renderer* r, int x0, int y0, int x1, int y1, int cam_x, int cam_y) {
    renderer_seen = r;
    float t = (float)SDL_GetTicks();
    for (int y = y0 - 1; y <= y1 + 1; y++)
        for (int x = x0 - 1; x <= x1 + 1; x++) {
            int d = station_map_decal(x, y);
            const PropDef* p = decor_prop(d);
            if (!p || p->place != PLACE_AIR) continue;
            palette = palette_of(x, y);
            draw_orient = station_map_decor_orient(x, y, DECOR_DECAL);
            float ph = (float)(hash2(x, y) % 1000u);
            int ox = (int)(sinf(t / 1900.0f + ph) * TILE_SCREEN * 1.2f);
            int oy = (int)(cosf(t / 1300.0f + ph) * TILE_SCREEN * 0.4f);
            int n = station_map_decor_nudge(x, y, DECOR_DECAL);
            draw_prop(r, d, x * TILE_SCREEN - cam_x + TILE_SCREEN / 2 + ox + NUDGE_X(n) * QUARTER,
                      y * TILE_SCREEN - cam_y - TILE_SCREEN / 2 + oy + NUDGE_Y(n) * QUARTER, (unsigned)ph);
            draw_orient = 0;
        }
}

/* ---- people ----

   Everyone is put together from the pack's crew: they all share one 16 x 32
   template, the head above HEAD_ROWS and the body below, so a head from one
   design sits on another's shoulders. Then the colours: skin moves along the
   pack's skin-tone ramp, and the hair and the outfit are turned round the
   colour wheel. Each strip is built once and kept while it is in use. */

#define HEAD_ROWS 18

static const char* const LOOK_NAMES[LOOK_COUNT] = {
    "pilot", "admiral", "alien_blue", "alien_green", "android", "botanist", "cadet", "captain",
    "cook", "engineer", "mechanic", "medic", "scientist", "security", "spacewalker",
};

/* The pack's skin colours, lightest first. A face uses three neighbours: its
   base and two shades. The ends are added here so the ramp can stretch. */
static const Uint32 SKIN_RAMP[] = {
    0xF8DCC0, 0xE8B68F, 0xC98A66, 0x9C5E48, 0x6B3A32, 0x3A1F23, 0x24141A,
};
#define SKIN_RAMP_LEN ((int)(sizeof(SKIN_RAMP) / sizeof(SKIN_RAMP[0])))

// Where each design's face sits on the ramp (its base colour); 0 for none.
static const int SKIN_BASE[LOOK_COUNT] = {
    1, 2, 0, 0, 0, 3, 1, 2, 2, 3, 2, 1, 2, 3, 2,
};

// Blush and mouth: warm, but not to be recoloured with the hair.
static int is_face_detail(Uint32 rgb) { return rgb == 0xAD615C || rgb == 0xE8604E; }

static int skin_index(Uint32 rgb) {
    for (int i = 0; i < SKIN_RAMP_LEN; i++) if (SKIN_RAMP[i] == rgb) return i;
    return -1;
}

// [look][0 idle / 1 walk][0 down, 1 up, 2 side]: the pack's strips, as pixels.
static SDL_Surface* crew_px[LOOK_COUNT][2][3];
static int crew_px_tried[LOOK_COUNT][2][3];

static SDL_Surface* crew_pixels(int look, int walking, int dir) {
    if (!crew_px_tried[look][walking][dir]) {
        crew_px_tried[look][walking][dir] = 1;
        static const char* const DIRS[3] = { "down", "up", "side" };
        char path[160];
        snprintf(path, sizeof(path), CREW "%s_%s_%s_strip.png", LOOK_NAMES[look],
                 walking ? "walk" : "idle", DIRS[dir]);
        SDL_Surface* loaded = IMG_Load(path);
        if (loaded) {
            crew_px[look][walking][dir] = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_ARGB8888, 0);
            SDL_FreeSurface(loaded);
        } else {
            SDL_Log("deck_art: could not load %s", path);
        }
    }
    return crew_px[look][walking][dir];
}

static Uint32 pixel(const SDL_Surface* s, int x, int y) {
    return ((const Uint32*)((const Uint8*)s->pixels + y * s->pitch))[x];
}

// Turns a colour round the wheel by `turn` 256ths, keeping its lightness.
static Uint32 turn_hue(Uint32 rgb, int turn) {
    float r = ((rgb >> 16) & 255) / 255.0f, g = ((rgb >> 8) & 255) / 255.0f, b = (rgb & 255) / 255.0f;
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn, h = 0.0f;
    if (d > 0.0f) {
        if (mx == r)      h = (g - b) / d;
        else if (mx == g) h = (b - r) / d + 2.0f;
        else              h = (r - g) / d + 4.0f;
    }
    h += turn * 6.0f / 256.0f;
    while (h < 0.0f)   h += 6.0f;
    while (h >= 6.0f)  h -= 6.0f;
    float c = d, x = c * (1.0f - fabsf(fmodf(h, 2.0f) - 1.0f));
    float rr = 0, gg = 0, bb = 0;
    switch ((int)h) {
        case 0: rr = c; gg = x; break;
        case 1: rr = x; gg = c; break;
        case 2: gg = c; bb = x; break;
        case 3: gg = x; bb = c; break;
        case 4: rr = x; bb = c; break;
        default: rr = c; bb = x; break;
    }
    rr += mn; gg += mn; bb += mn;
    return ((Uint32)(rr * 255.0f + 0.5f) << 16) | ((Uint32)(gg * 255.0f + 0.5f) << 8) |
           (Uint32)(bb * 255.0f + 0.5f);
}

// Whether a colour is part of the hair or clothes: coloured, and not an outline.
static int dyeable(Uint32 rgb) {
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    return mx >= 56 && (mx - mn) * 100 >= mx * 20;
}

// Hair gone silver: its colour taken out, and lifted toward white.
static Uint32 silver(Uint32 rgb) {
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    int l = (r * 30 + g * 59 + b * 11) / 100;
    int v = 120 + l * 135 / 255;
    int cool = v + 8 > 255 ? 255 : v + 8;   // a little blue in it
    return ((Uint32)v << 16) | ((Uint32)v << 8) | (Uint32)cool;
}

static Uint32 recolor(Uint32 rgb, int skin_shift, int hue, int silvered) {
    int i = skin_index(rgb);
    if (i >= 0) {
        if (!skin_shift) return rgb;
        i += skin_shift;
        if (i < 0) i = 0;
        if (i >= SKIN_RAMP_LEN) i = SKIN_RAMP_LEN - 1;
        return SKIN_RAMP[i];
    }
    if (silvered && !is_face_detail(rgb) && dyeable(rgb)) return silver(rgb);
    if (hue && !is_face_detail(rgb) && dyeable(rgb)) return turn_hue(rgb, hue);
    return rgb;
}

/* ---- heads and bodies of different kinds ----

   Any head on any body but the android's: the body's bare skin (neck,
   hands) takes the head's, shade for shade, human or alien. The blue
   alien's long hair is painted down over her body's shoulders and back:
   under anyone else's head it comes off (the suit filled in where it
   covered it), and her head on another body brings it along. */

enum { KIND_HUMAN, KIND_BLUE, KIND_GREEN, KIND_ANDROID };
static const Uint32 BLUE_SKIN[]  = { 0x4A64A0, 0x34487E, 0x22305A };
static const Uint32 GREEN_SKIN[] = { 0x66A444, 0x447A40, 0x2C5C34, 0x1C4028 };
static const Uint32 BLUE_HAIR[]  = { 0x4C348E, 0x6A4CB4, 0x9274D4, 0xC4ACF0 };
#define OUTLINE_RGB 0x241C2A
#define FRAME_W 16

static int kind_of_look(int look) {
    return look == LOOK_ALIEN_BLUE ? KIND_BLUE : look == LOOK_ALIEN_GREEN ? KIND_GREEN
         : look == LOOK_ANDROID ? KIND_ANDROID : KIND_HUMAN;
}

static int is_blue_hair(Uint32 rgb) {
    for (int i = 0; i < 4; i++) if (BLUE_HAIR[i] == rgb) return 1;
    return 0;
}

// A body's bare skin: how many shades down from its lightest (or its base), or -99 for none.
static int skin_shade(int look, Uint32 rgb) {
    switch (kind_of_look(look)) {
        case KIND_BLUE:  for (int i = 0; i < 3; i++) if (BLUE_SKIN[i] == rgb) return i; return -99;
        case KIND_GREEN: for (int i = 0; i < 4; i++) if (GREEN_SKIN[i] == rgb) return i;
                         return rgb == 0x44803A ? 1 : -99;
        case KIND_HUMAN: { int i = skin_index(rgb); return i < 0 ? -99 : i - SKIN_BASE[look]; }
        default: return -99;
    }
}

// That shade in the skin of the head's kind; `base` the human ramp's place for shade 0.
static Uint32 skin_in(int look, int base, int shade) {
    const Uint32* ramp = SKIN_RAMP;
    int n = SKIN_RAMP_LEN, at = base + shade;
    if (kind_of_look(look) == KIND_BLUE)  { ramp = BLUE_SKIN;  n = 3; at = shade; }
    if (kind_of_look(look) == KIND_GREEN) { ramp = GREEN_SKIN; n = 4; at = shade; }
    return ramp[at < 0 ? 0 : at >= n ? n - 1 : at];
}

static Uint32 px_at(SDL_Surface* s, int x, int y) { return ((Uint32*)((Uint8*)s->pixels + y * s->pitch))[x]; }
static void   px_set(SDL_Surface* s, int x, int y, Uint32 p) { ((Uint32*)((Uint8*)s->pixels + y * s->pitch))[x] = p; }
static int    solid_at(SDL_Surface* s, int x, int y, int f0) {   // inside this frame, opaque, not outline
    if (x < f0 || x >= f0 + FRAME_W || x >= s->w || y < 0 || y >= s->h) return 0;
    Uint32 p = px_at(s, x, y);
    return (p & 0xFF000000u) && (p & 0xFFFFFF) != OUTLINE_RGB;
}

// One strip for one appearance: dir 0 down, 1 up, 2 right, 3 left (mirrored).
static SDL_Surface* build_strip_pixels(const Appearance* a, int walking, int dir) {
    int src_dir = dir == 3 ? 2 : dir;
    SDL_Surface* body = crew_pixels(a->body, walking, src_dir);
    SDL_Surface* head = crew_pixels(a->head, walking, src_dir);
    if (!body || !head) return NULL;
    int hk = kind_of_look(a->head), bk = kind_of_look(a->body);
    SDL_Surface* blue = hk == KIND_BLUE && bk != KIND_BLUE ? crew_pixels(LOOK_ALIEN_BLUE, walking, src_dir) : NULL;

    SDL_Surface* out = SDL_CreateRGBSurfaceWithFormat(0, body->w, body->h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!out) return NULL;

    int human = hk == KIND_HUMAN && bk == KIND_HUMAN;
    int head_shift = (human && a->skin) ? a->skin - SKIN_BASE[a->head] : 0;
    int skin_base = hk == KIND_HUMAN ? (a->skin ? a->skin : SKIN_BASE[a->head]) : 0;   // where the head's skin sits
    int strip_hair = bk == KIND_BLUE && hk != KIND_BLUE;
    static unsigned char cleared[64][256];   // [y][x]: the blue hair taken off there
    int cw = out->w < 256 ? out->w : 256, any_cleared = 0;

    SDL_LockSurface(body);
    SDL_LockSurface(head);
    if (blue) SDL_LockSurface(blue);
    SDL_LockSurface(out);
    for (int y = 0; y < out->h; y++) {
        int in_head = y < HEAD_ROWS;
        SDL_Surface* from = in_head ? head : body;
        for (int x = 0; x < out->w; x++) {
            if (y < 64 && x < 256) cleared[y][x] = 0;
            int fx = x < from->w ? x : x % from->w;
            Uint32 p = y < from->h ? pixel(from, fx, y) : 0;
            Uint32 alpha = p & 0xFF000000u, rgb = p & 0xFFFFFF;
            if (alpha && in_head) {
                p = alpha | recolor(rgb, head_shift, a->hair_hue, a->flags & APPEAR_SILVER_HAIR);
            } else if (alpha) {
                int shade = skin_shade(a->body, rgb);
                if (strip_hair && is_blue_hair(rgb)) {
                    p = 0;
                    if (y < 64 && x < 256) { cleared[y][x] = 1; any_cleared = 1; }
                } else if (shade != -99)
                    p = alpha | skin_in(a->head, skin_base, shade);   // the head's skin, never dyed with the clothes
                else
                    p = alpha | recolor(rgb, 0, a->outfit_hue, 0);
            }
            px_set(out, x, y, p);
        }
    }

    // Her long hair brought down over another body, with its outline.
    if (blue) {
        for (int y = HEAD_ROWS; y < out->h && y < blue->h; y++)
            for (int x = 0; x < out->w; x++) {
                Uint32 p = pixel(blue, x % blue->w, y);
                if ((p & 0xFF000000u) && is_blue_hair(p & 0xFFFFFF))
                    px_set(out, x, y, p);
            }
        for (int y = HEAD_ROWS; y < out->h && y < blue->h; y++)
            for (int x = 0; x < out->w; x++) {
                Uint32 p = pixel(blue, x % blue->w, y);
                if (!(p & 0xFF000000u) || (p & 0xFFFFFF) != OUTLINE_RGB || (px_at(out, x, y) & 0xFF000000u)) continue;
                int f0 = x / FRAME_W * FRAME_W, by_hair = 0;
                static const int D[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
                for (int k = 0; k < 4; k++) {
                    int nx = x + D[k][0], ny = y + D[k][1];
                    if (nx < f0 || nx >= f0 + FRAME_W || nx >= blue->w || ny < HEAD_ROWS || ny >= blue->h) continue;
                    Uint32 q = pixel(blue, nx, ny);
                    if ((q & 0xFF000000u) && is_blue_hair(q & 0xFFFFFF)) by_hair = 1;
                }
                if (by_hair) px_set(out, x, y, p);
            }
    }

    // Where her hair came off: its outline with nothing of the body beside it
    // goes too; inside the figure the suit's own colour fills in; at the edge, outline.
    if (any_cleared) {
        static const int D[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
        int h = out->h < 64 ? out->h : 64;
        for (int y = HEAD_ROWS; y < h; y++)
            for (int x = 0; x < cw; x++) {
                Uint32 p = px_at(out, x, y);
                if (!(p & 0xFF000000u) || (p & 0xFFFFFF) != OUTLINE_RGB) continue;
                int f0 = x / FRAME_W * FRAME_W, body_near = 0, hair_near = 0;
                for (int k = 0; k < 4; k++) {
                    int nx = x + D[k][0], ny = y + D[k][1];
                    if (solid_at(out, nx, ny, f0)) body_near = 1;
                    if (nx >= f0 && nx < f0 + FRAME_W && nx < cw && ny >= 0 && ny < h && cleared[ny][nx]) hair_near = 1;
                }
                if (!body_near && hair_near) { px_set(out, x, y, 0); cleared[y][x] = 2; }
            }
        for (int f0 = 0; f0 < cw; f0 += FRAME_W) {
            // The suit's colour: the commonest in this frame's body.
            Uint32 seen[64]; int count[64], kinds = 0, best = -1;
            for (int y = HEAD_ROWS; y < h && y < 30; y++)
                for (int x = f0; x < f0 + FRAME_W && x < cw; x++) {
                    Uint32 p = px_at(out, x, y);
                    if (!(p & 0xFF000000u) || (p & 0xFFFFFF) == OUTLINE_RGB || cleared[y][x]) continue;
                    int i = 0;
                    while (i < kinds && seen[i] != p) i++;
                    if (i == kinds && kinds < 64) { seen[kinds] = p; count[kinds++] = 0; }
                    if (i < kinds) count[i]++;
                }
            for (int i = 0; i < kinds; i++) if (best < 0 || count[i] > count[best]) best = i;
            for (int y = HEAD_ROWS; y < h; y++)
                for (int x = f0; x < f0 + FRAME_W && x < cw; x++) {
                    if (!cleared[y][x]) continue;
                    int left = 0, right = 0, below = 0;
                    for (int i = f0; i < x; i++) if (px_at(out, i, y) & 0xFF000000u) left = 1;
                    for (int i = x + 1; i < f0 + FRAME_W && i < cw; i++) if (px_at(out, i, y) & 0xFF000000u) right = 1;
                    for (int yy = y + 1; yy < out->h; yy++) {
                        Uint32 q = px_at(out, x, yy);
                        if (!(q & 0xFF000000u)) continue;
                        if ((q & 0xFFFFFF) == OUTLINE_RGB) break;
                        below = 1; break;
                    }
                    if (left && right && below && best >= 0) px_set(out, x, y, seen[best]);
                }
            for (int y = HEAD_ROWS; y < h; y++)
                for (int x = f0; x < f0 + FRAME_W && x < cw; x++) {
                    if (!cleared[y][x] || (px_at(out, x, y) & 0xFF000000u)) continue;
                    for (int k = 0; k < 4; k++)
                        if (solid_at(out, x + D[k][0], y + D[k][1], f0)) { px_set(out, x, y, 0xFF000000u | OUTLINE_RGB); break; }
                }
        }
    }

    // Facing left: the side view mirrored.
    if (dir == 3)
        for (int y = 0; y < out->h; y++)
            for (int x = 0; x < out->w / 2; x++) {
                Uint32 l = px_at(out, x, y), r = px_at(out, out->w - 1 - x, y);
                px_set(out, x, y, r);
                px_set(out, out->w - 1 - x, y, l);
            }
    SDL_UnlockSurface(out);
    if (blue) SDL_UnlockSurface(blue);
    SDL_UnlockSurface(head);
    SDL_UnlockSurface(body);
    return out;
}

static SDL_Texture* build_strip(const Appearance* a, int walking, int dir, int* w) {
    SDL_Surface* out = build_strip_pixels(a, walking, dir);
    if (!out) return NULL;
    SDL_Texture* t = SDL_CreateTextureFromSurface(renderer_seen, out);
    if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    *w = out->w;
    SDL_FreeSurface(out);
    return t;
}

/* Built strips, for as many people as are likely on screen at once and a
   good margin; the one least recently drawn makes way. */
#define BUILT_MAX 160

typedef struct {
    Appearance look;
    int        used;
    Uint32     last;
    SDL_Texture* strip[2][4];
    int          width[2][4];
} Built;

static Built built[BUILT_MAX];

static int same_look(const Appearance* a, const Appearance* b) {
    return a->head == b->head && a->body == b->body && a->skin == b->skin &&
           a->hair_hue == b->hair_hue && a->outfit_hue == b->outfit_hue && a->flags == b->flags;
}

static SDL_Texture* strip_for(const Appearance* a, int walking, int dir, int* w) {
    Uint32 now = SDL_GetTicks();
    Built* slot = NULL;
    Built* oldest = &built[0];
    for (int i = 0; i < BUILT_MAX; i++) {
        Built* b = &built[i];
        if (b->used && same_look(&b->look, a)) { slot = b; break; }
        if (!b->used) { if (oldest->used) oldest = b; }
        else if (oldest->used && b->last < oldest->last) oldest = b;
    }
    if (!slot) {
        slot = oldest;
        for (int k = 0; k < 2; k++)
            for (int d = 0; d < 4; d++)
                if (slot->strip[k][d]) SDL_DestroyTexture(slot->strip[k][d]);
        memset(slot, 0, sizeof(*slot));
        slot->look = *a;
        slot->used = 1;
    }
    slot->last = now;
    if (!slot->strip[walking][dir])
        slot->strip[walking][dir] = build_strip(a, walking, dir, &slot->width[walking][dir]);
    *w = slot->width[walking][dir];
    return slot->strip[walking][dir];
}

Appearance deck_art_person_appearance(int person) {
    const Person* p = people_get(person);
    // A steady seed from who they are, so a person looks the same every visit.
    unsigned seed = 2166136261u ^ (unsigned)person;
    if (p) for (const char* c = p->name; *c; c++) seed = (seed ^ (unsigned char)*c) * 16777619u;
    // Some jobs come with a uniform.
    Appearance cast = appearance_random(seed);
    if (story_look(person, &cast)) return cast;   // a written quest's people dress the part
    if (p && strcmp(p->title, "Bartender") == 0) return appearance_random_in(seed, LOOK_COOK);
    if (p && strcmp(p->title, "Armorer") == 0)   return appearance_random_in(seed, LOOK_SECURITY);
    return appearance_random(seed);
}

void deck_art_character(SDL_Renderer* r, int sx, int sy, const Appearance* look, Facing facing,
                        int walking, Uint32 phase, SDL_Color tint) {
    deck_art_character_posed(r, sx, sy, look, facing, walking, phase, tint, 0, 0, 0);
}

void deck_art_character_posed(SDL_Renderer* r, int sx, int sy, const Appearance* look, Facing facing,
                              int walking, Uint32 phase, SDL_Color tint, int lift, int dw, int dh) {
    renderer_seen = r;
    int dir = facing == FACE_DOWN ? 0 : facing == FACE_UP ? 1 : facing == FACE_RIGHT ? 2 : 3;
    int w = 0;
    SDL_Texture* t = strip_for(look, walking ? 1 : 0, dir, &w);
    if (!t) return;

    int frames = w / 16;
    if (frames < 1) frames = 1;
    Uint32 ms = walking ? 90 : 260;
    int frame = (int)(((SDL_GetTicks() + phase) / ms) % (Uint32)frames);
    if (dir == 3) frame = frames - 1 - frame;   // the mirrored strip runs backwards

    // A soft shadow at the feet: it stays on the deck when they hop.
    fill(r, sx, sy, 3, 14, 10, 2, (SDL_Color){ 0, 0, 0, 70 });

    // Stretched about the feet, which stay put; lifted clear of the deck.
    SDL_Rect src = { frame * 16, 0, 16, 32 };
    SDL_Rect dst = { sx - dw / 2, sy + TILE_SCREEN - 32 * TILE_SCALE - dh - lift,
                     16 * TILE_SCALE + dw, 32 * TILE_SCALE + dh };
    SDL_SetTextureColorMod(t, tint.r, tint.g, tint.b);
    SDL_RenderCopy(r, t, &src, &dst);
    SDL_SetTextureColorMod(t, 255, 255, 255);
}

/* Fallen: lying on the deck on their side, a little darker, the length of
   them across the tile (and a bit past it), so a body reads at a glance. */
void deck_art_character_fallen(SDL_Renderer* r, int sx, int sy, const Appearance* look, Facing facing,
                               SDL_Color tint) {
    renderer_seen = r;
    int w = 0;
    SDL_Texture* t = strip_for(look, 0, 0, &w);
    if (!t) return;
    int cx = sx + TILE_SCREEN / 2, cy = sy + TILE_SCREEN * 3 / 4;
    // A shadow under the whole length.
    fill(r, sx, sy, -6, 11, 28, 4, (SDL_Color){ 0, 0, 0, 90 });
    SDL_Rect src = { 0, 0, 16, 32 };
    SDL_Rect dst = { cx - 8 * TILE_SCALE, cy - 16 * TILE_SCALE, 16 * TILE_SCALE, 32 * TILE_SCALE };
    double turn = facing == FACE_LEFT ? 90.0 : -90.0;   // head the way they faced
    SDL_SetTextureColorMod(t, tint.r * 3 / 4, tint.g * 3 / 4, tint.b * 3 / 4);
    SDL_RenderCopyEx(r, t, &src, &dst, turn, NULL, SDL_FLIP_NONE);
    SDL_SetTextureColorMod(t, 255, 255, 255);
}

SDL_Surface* deck_art_character_still(const Appearance* look) {
    SDL_Surface* strip = build_strip_pixels(look, 0, 0);
    if (!strip) return NULL;
    SDL_Surface* one = SDL_CreateRGBSurfaceWithFormat(0, 16, 32, 32, SDL_PIXELFORMAT_ARGB8888);
    if (one) {
        SDL_Rect src = { 0, 0, 16, 32 };
        SDL_SetSurfaceBlendMode(strip, SDL_BLENDMODE_NONE);
        SDL_BlitSurface(strip, &src, one, NULL);
    }
    SDL_FreeSurface(strip);
    return one;
}

void deck_art_sleeper(SDL_Renderer* r, int sx, int sy, const Appearance* look) {
    renderer_seen = r;
    int w = 0;
    SDL_Texture* t = strip_for(look, 0, 0, &w);
    if (!t) return;
    // The top of the face, on the pillow near the head of the bed.
    SDL_Rect src = { 0, 2, 16, 12 };
    SDL_Rect dst = { sx, sy + TILE_SCREEN - 36 * TILE_SCALE, 16 * TILE_SCALE, 12 * TILE_SCALE };
    SDL_RenderCopy(r, t, &src, &dst);
}

/* On a camp kit's bedroll on the floor, no bed under you: a pillow, the
   face on it, and the blanket pulled up to the chin. */
void deck_art_sleeper_rough(SDL_Renderer* r, int sx, int sy, const Appearance* look) {
    renderer_seen = r;
    const int u = TILE_SCALE, top = sy + TILE_SCREEN - 36 * u;
    SDL_Rect pillow = { sx + 2 * u, top + 1 * u, 12 * u, 7 * u };
    SDL_SetRenderDrawColor(r, 150, 150, 140, 255);
    SDL_RenderFillRect(r, &pillow);
    int w = 0;
    SDL_Texture* t = strip_for(look, 0, 0, &w);
    if (t) {
        SDL_Rect src = { 0, 2, 16, 12 };
        SDL_Rect dst = { sx, top, 16 * u, 12 * u };
        SDL_RenderCopy(r, t, &src, &dst);
    }
    SDL_Rect edge = { sx + 1 * u, top + 9 * u, 14 * u, sy + TILE_SCREEN - 1 * u - (top + 9 * u) };
    SDL_SetRenderDrawColor(r, 40, 52, 34, 255);
    SDL_RenderFillRect(r, &edge);
    SDL_Rect roll = { edge.x + u, edge.y + u, edge.w - 2 * u, edge.h - 2 * u };
    SDL_SetRenderDrawColor(r, 86, 104, 64, 255);
    SDL_RenderFillRect(r, &roll);
    SDL_Rect fold = { roll.x, roll.y, roll.w, 2 * u };   // the turned-down top
    SDL_SetRenderDrawColor(r, 120, 140, 92, 255);
    SDL_RenderFillRect(r, &fold);
    SDL_Rect stripe = { roll.x, roll.y + roll.h * 2 / 3, roll.w, u };
    SDL_SetRenderDrawColor(r, 150, 90, 60, 255);
    SDL_RenderFillRect(r, &stripe);
}

/* Split screen: the doors round one player, opening and shutting, at their
   station (session.h). */
SESSION_STATE(deck_art,
    SESSION_VAR(doors) SESSION_VAR(door_count) SESSION_VAR(doors_station) SESSION_VAR(doors_last))
