#include "online.h"
#include "cockpit.h"
#include "ship_wear.h"
#include "bounty.h"
#include "difficulty.h"
#include "credits.h"
#include "clock.h"
#include "heat.h"
#include "lock.h"
#include "render.h"
#include "ore.h"
#include "fragment.h"
#include "camera.h"
#include "sprite.h"
#include "ship.h"
#include "cargo.h"
#include "rest.h"
#include "arms.h"
#include "station.h"
#include "cave.h"
#include "ui.h"
#include "mission.h"
#include "world.h"
#include "input.h"
#include "anim.h"

#include <SDL_image.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* Everything here is laid out on the 1920x1080 view, in whole steps of the
   consoles' own pixels (art at six times size), so the frame and the dash
   drawn here sit with the art as one piece. */
#define U 6                       // one art pixel on screen
#define ART_SCALE 6.0f

/* The frame's palette: each shipwright's own colours, picked to match the
   hulls they build (set for the ship you fly, each frame). */
static SDL_Color INK, DEEP, SHADE, BODY, MID, LIGHT, TRIM;

typedef struct { SDL_Color ink, deep, shade, body, mid, light, trim; } Palette;
static const Palette PALETTES[SHIP_STYLE_COUNT] = {
    // Kla'ed: red plate, yellow running lights.
    { { 34, 16, 22, 255 }, { 38, 18, 24, 255 }, { 74, 28, 32, 255 }, { 104, 38, 40, 255 },
      { 138, 56, 50, 255 }, { 172, 88, 68, 255 }, { 240, 204, 64, 255 } },
    // Nairan: olive, violet trim.
    { { 22, 24, 20, 255 }, { 26, 30, 24, 255 }, { 50, 60, 44, 255 }, { 70, 82, 60, 255 },
      { 94, 106, 78, 255 }, { 122, 132, 98, 255 }, { 176, 112, 236, 255 } },
    // Nautolan: slate, bright green.
    { { 24, 24, 34, 255 }, { 28, 30, 40, 255 }, { 54, 56, 72, 255 }, { 76, 78, 96, 255 },
      { 100, 102, 122, 255 }, { 128, 130, 150, 255 }, { 60, 224, 140, 255 } },
};

static const SDL_Color TEAL    = {  82, 212, 210, 255 };
static const SDL_Color PALE    = { 174, 244, 236, 255 };
/* The words on the screens: blue-white, the teal's for headings, the pale
   teal's a shade softer. The glass and the rules keep their teal. */
static const SDL_Color WORDS      = { 220, 232, 255, 255 };
static const SDL_Color WORDS_SOFT = { 196, 210, 238, 255 };
static SDL_Color words(SDL_Color c) {
    if (c.r == TEAL.r && c.g == TEAL.g && c.b == TEAL.b) return (SDL_Color){ WORDS.r, WORDS.g, WORDS.b, c.a };
    if (c.r == PALE.r && c.g == PALE.g && c.b == PALE.b) return (SDL_Color){ WORDS_SOFT.r, WORDS_SOFT.g, WORDS_SOFT.b, c.a };
    return c;
}

#define CONSOLE_DIR "assets/starship_interiors/animated/"
#define PROP_DIR    "assets/starship_interiors/props/"
#define HOLO_DIR    "assets/wenrexa/2. More UI Hologram Interface Wenrexa/"

/* The hologram glass is smooth art, not pixels: loaded here and drawn with
   smoothing, apart from the sprite cache that keeps everything else crisp. */
enum { HOLO_PANEL, HOLO_BAR_BACK, HOLO_BAR_FILL, HOLO_COUNT };
static const char* HOLO_PATHS[HOLO_COUNT] = {
    HOLO_DIR "Card X4/Panel Border 2.png",
    HOLO_DIR "ProgressBar/ProgressBar Background.png",
    HOLO_DIR "ProgressBar/ProgressBarForeground.png",
};
static SDL_Texture* holo[HOLO_COUNT];
static int holo_tried[HOLO_COUNT];
static SDL_Renderer* holo_owner = NULL;

static SDL_Texture* holo_tex(SDL_Renderer* r, int which) {
    if (holo_owner != r) {
        for (int i = 0; i < HOLO_COUNT; i++) { holo[i] = NULL; holo_tried[i] = 0; }
        holo_owner = r;
    }
    if (!holo[which] && !holo_tried[which]) {
        holo_tried[which] = 1;
        holo[which] = IMG_LoadTexture(r, HOLO_PATHS[which]);
        if (holo[which]) {
            SDL_SetTextureScaleMode(holo[which], SDL_ScaleModeLinear);
            SDL_SetTextureBlendMode(holo[which], SDL_BLENDMODE_BLEND);
        } else {
            SDL_Log("cockpit: no %s (%s)", HOLO_PATHS[which], IMG_GetError());
        }
    }
    return holo[which];
}

static void fill(SDL_Renderer* r, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_Rect box = { x, y, w, h };
    SDL_RenderFillRect(r, &box);
}

static int snap(float v) { return (int)floorf(v / U) * U; }
/* To the nearest step instead: for a mark that should not move, whose place
   comes out of the camera a hair either side of a step from frame to frame. */
static int snap_near(float v) { return (int)lroundf(v / U) * U; }

/* A strut of the canopy: a band slanting from (top0..top1) at y0 down to
   (bot0..bot1) at y1, stepped a pixel row at a time like the art, with a lit
   inner edge and an outline. */
static void strut(SDL_Renderer* r, float top0, float top1, float y0, float bot0, float bot1, float y1,
                  int lit_right) {
    for (int y = (int)y0; y < (int)y1; y += U) {
        float t = (y - y0) / (y1 - y0);
        int a = snap(top0 + (bot0 - top0) * t), b = snap(top1 + (bot1 - top1) * t);
        fill(r, a - U, y, U, U, INK);
        fill(r, b, y, U, U, INK);
        fill(r, a, y, b - a, U, SHADE);
        fill(r, lit_right ? b - U : a, y, U, U, MID);
    }
}

/* One of the interior consoles, at `scale` times size, running through its
   frames. The sprite call takes art as pointing up its own page and an angle
   along +x, so a quarter turn back stands it upright. */
static void console_tinted(SDL_Renderer* r, const char* path, int fw, int fh, int frames, int ms, int x, int y,
                           float scale, Uint32 now, SDL_Color tint) {
    SDL_Texture* t = sprite_load(r, path);
    if (!t) return;
    int frame = frames > 1 ? (int)(now / (Uint32)ms) % frames : 0;
    sprite_draw_frame(r, t, fw, fh, frame, x + fw * scale / 2.0f, y + fh * scale / 2.0f,
                      scale, -1.5707963f, tint);
}

static void console_at(SDL_Renderer* r, const char* path, int fw, int fh, int frames, int ms, int x, int y,
                       float scale, Uint32 now) {
    console_tinted(r, path, fw, fh, frames, ms, x, y, scale, now, (SDL_Color){ 255, 255, 255, 255 });
}

// A recess in the dash for something to sit in.
static void bay(SDL_Renderer* r, int x, int y, int w, int h) {
    fill(r, x - U, y - U, w + 2 * U, h + 2 * U, INK);
    fill(r, x, y, w, h, SHADE);
}

/* ---- Each class its own cockpit ----
   The class sets the shape: how open the canopy is, how heavy its frame,
   bare glass to the sides or a bridge's walls with gear on them, and what
   sits in the dash. The view ahead, the radar and the readouts stay where
   they are in every one. */

// Art that goes on a cockpit: a console strip, its cell and pace.
typedef enum {
    ART_NONE, ART_NAV, ART_WEAPONS, ART_COMMS, ART_SCIENCE, ART_WIDE, ART_GAUGE_LIVE, ART_GAUGE,
    ART_RADAR, ART_BEACON, ART_MAP, ART_RACK, ART_COMPUTER, ART_COOLANT, ART_HOLO_SHIP, ART_COUNT
} CockpitArt;
static const struct { const char* path; int fw, fh, frames, ms; } ARTS[ART_COUNT] = {
    [ART_NAV]        = { CONSOLE_DIR "console_nav_on_strip.png",      32, 26,  8, 120 },
    [ART_WEAPONS]    = { CONSOLE_DIR "console_weapons_on_strip.png",  32, 26,  8, 120 },
    [ART_COMMS]      = { CONSOLE_DIR "console_comms_on_strip.png",    32, 26,  8, 120 },
    [ART_SCIENCE]    = { CONSOLE_DIR "console_science_on_strip.png",  32, 26,  8, 120 },
    [ART_WIDE]       = { CONSOLE_DIR "console_wide_on_strip.png",     48, 26,  8, 120 },
    [ART_GAUGE_LIVE] = { CONSOLE_DIR "gauge_live_strip.png",          26, 18,  8, 120 },
    [ART_GAUGE]      = { PROP_DIR "gauge_panel.png",                  26, 18,  1,   1 },
    [ART_RADAR]      = { CONSOLE_DIR "radar_wall_strip.png",          20, 20, 16, 100 },
    [ART_BEACON]     = { CONSOLE_DIR "alarm_beacon_strip.png",        14, 14,  8,  90 },
    [ART_MAP]        = { CONSOLE_DIR "wall_screen_map_strip.png",     16, 32,  8, 120 },
    [ART_RACK]       = { CONSOLE_DIR "server_rack_strip.png",         18, 38,  8, 140 },
    [ART_COMPUTER]   = { CONSOLE_DIR "computer_on_strip.png",         20, 38,  8, 130 },
    [ART_COOLANT]    = { CONSOLE_DIR "coolant_bubbling_strip.png",    26, 40,  8, 110 },
    [ART_HOLO_SHIP]  = { CONSOLE_DIR "holo_ship_strip.png",           40, 44, 16, 110 },
};

// A piece on the frame: its art, where its top left goes, how big.
typedef struct { CockpitArt art; short x, y; unsigned char scale; } Piece;
#define PIECES_MAX 6

typedef struct {
    // The roof: how deep in the middle, and how much deeper at the sides (an arch).
    int roof, arch;
    // The canopy's side struts: outer edge from the screen's side at the top and
    // at the dash, and how thick.
    int strut_top, strut_bottom, strut_w;
    int walled;          // the sides are the ship's walls, not glass
    int sill;            // a bar across the side glass at this height (0: none)
    int corner;          // braces across the window's top corners, this deep
    int spine;           // a frame down the middle of the canopy from the roof, this long
    int mullion[2];      // window bars, this far in from either side (0: none)
    int hood;            // half the width of the dash's raised middle
    int lights;          // running lights along the dash's edge
    CockpitArt left_big, left_small, right_small, right_big;   // the dash's old four bays, now its screens: unused
    Piece pieces[PIECES_MAX];
} CockpitDef;

static const CockpitDef COCKPITS[SHIP_CLASS_COUNT] = {
    // Scout: a bubble. Thin struts, the whole sky.
    [SHIP_CLASS_SCOUT] = { 24, 0, 18, 258, 36, 0, 0, 0, 0, { 0, 0 }, 360, 0,
        ART_NAV, ART_GAUGE_LIVE, ART_GAUGE, ART_WEAPONS, { { 0 } } },
    // Fighter: a narrow canopy, framed down the middle, beacons up in the corners.
    [SHIP_CLASS_FIGHTER] = { 30, 30, 96, 300, 48, 0, 0, 120, 132, { 0, 0 }, 300, 1,
        ART_NAV, ART_GAUGE_LIVE, ART_RADAR, ART_WEAPONS,
        { { ART_BEACON, 150, 36, 4 }, { ART_BEACON, SCREEN_WIDTH - 150 - 56, 36, 4 } } },
    // Bomber: a low, heavy roof with its gauges overhead; the side glass barred.
    [SHIP_CLASS_BOMBER] = { 96, 24, 60, 276, 54, 0, 468, 0, 0, { 0, 0 }, 400, 1,
        ART_NAV, ART_GAUGE_LIVE, ART_GAUGE_LIVE, ART_WIDE,
        { { ART_GAUGE_LIVE, 660, 18, 3 }, { ART_GAUGE, 882, 18, 3 }, { ART_GAUGE_LIVE, 1182, 18, 3 } } },
    // Torpedo ship: a slot to aim down, the top corners braced in, the payload on a holo.
    [SHIP_CLASS_TORPEDO] = { 42, 60, 120, 312, 48, 0, 0, 228, 0, { 0, 0 }, 340, 0,
        ART_SCIENCE, ART_GAUGE_LIVE, ART_RADAR, ART_WEAPONS,
        { { ART_HOLO_SHIP, 330, 678, 3 } } },
    // Frigate: a bridge. Walls to the sides with their charts, one bar each side.
    [SHIP_CLASS_FRIGATE] = { 48, 36, 168, 318, 42, 1, 0, 0, 0, { 600, 0 }, 380, 0,
        ART_NAV, ART_GAUGE, ART_GAUGE_LIVE, ART_COMMS,
        { { ART_MAP, 48, 240, 5 }, { ART_MAP, SCREEN_WIDTH - 48 - 80, 240, 5 },
          { ART_BEACON, 912, 6, 3 } } },
    // Support ship: a workroom. Coolant on the walls, the window cut to a hex.
    [SHIP_CLASS_SUPPORT] = { 48, 24, 156, 306, 42, 1, 0, 150, 0, { 0, 0 }, 380, 1,
        ART_SCIENCE, ART_GAUGE_LIVE, ART_GAUGE, ART_COMMS,
        { { ART_COOLANT, 30, 300, 4 }, { ART_COOLANT, SCREEN_WIDTH - 30 - 104, 300, 4 } } },
    // Battlecruiser: a wide bridge in panes, racks humming on the walls.
    [SHIP_CLASS_BATTLECRUISER] = { 72, 48, 156, 312, 48, 1, 0, 96, 0, { 480, 690 }, 440, 1,
        ART_WIDE, ART_GAUGE_LIVE, ART_RADAR, ART_WEAPONS,
        { { ART_RACK, 36, 270, 5 }, { ART_RACK, SCREEN_WIDTH - 36 - 90, 270, 5 },
          { ART_BEACON, 600, 12, 4 }, { ART_BEACON, SCREEN_WIDTH - 600 - 56, 12, 4 } } },
    // Dreadnought: a command deck under an arch, its computers banked to the sides.
    [SHIP_CLASS_DREADNOUGHT] = { 84, 150, 180, 330, 60, 1, 0, 0, 0, { 560, 0 }, 480, 1,
        ART_WIDE, ART_RADAR, ART_GAUGE_LIVE, ART_WIDE,
        { { ART_COMPUTER, 24, 330, 5 }, { ART_COMPUTER, 132, 360, 4 },
          { ART_COMPUTER, SCREEN_WIDTH - 24 - 100, 330, 5 }, { ART_COMPUTER, SCREEN_WIDTH - 132 - 80, 360, 4 } } },
};

static const CockpitDef* cd = &COCKPITS[SHIP_CLASS_SCOUT];
#define STRUT_FOOT 816   // where the struts meet the dash

// How far down the roof comes at x: deeper toward the sides under an arch.
static int roof_bottom(int x) {
    float d = (x + U / 2 - VIEW_WIDTH / 2.0f) / (VIEW_WIDTH / 2.0f);
    return snap(cd->roof + cd->arch * d * d);
}

// The top of the dashboard at x: a raised hood in the middle, shoulders down to the sides.
static int dash_top(int x) {
    int d = abs(x + U / 2 - VIEW_WIDTH / 2);
    if (d <= cd->hood) return COCKPIT_DASH_TOP;
    if (d <= cd->hood + 120) return snap(COCKPIT_DASH_TOP + (d - cd->hood) * 0.3f);
    return COCKPIT_DASH_TOP + 36;
}

// The left strut's outer edge at height y (the right mirrors it).
static float strut_edge(int y) {
    float y0 = (float)roof_bottom(cd->strut_top);
    float t = (y - y0) / (STRUT_FOOT - y0);
    if (t < 0) t = 0;
    return cd->strut_top + (cd->strut_bottom - cd->strut_top) * t;
}

// A plain bar, a lit edge to one side, outlined.
static void bar(SDL_Renderer* r, int x, int y, int w, int h, int lit_right) {
    fill(r, x - U, y, w + 2 * U, h, INK);
    fill(r, x, y, w, h, SHADE);
    fill(r, lit_right ? x + w - U : x, y, U, h, MID);
}

static void draw_frame(SDL_Renderer* r, Uint32 now) {
    // The walls, to either side of the window, panelled.
    if (cd->walled)
        for (int y = 0; y < STRUT_FOOT; y += U) {
            int a = snap(strut_edge(y));
            int seam = y % 132 == 0;
            fill(r, 0, y, a, U, seam ? INK : BODY);
            fill(r, VIEW_WIDTH - a, y, a, U, seam ? INK : BODY);
            if (!seam && y % 132 == U) {
                fill(r, 0, y, a, U, MID);
                fill(r, VIEW_WIDTH - a, y, a, U, MID);
            }
        }
    // A bar across the side glass.
    if (cd->sill)
        for (int k = 0; k < 3; k++) {
            int y = cd->sill + k * U, a = snap(strut_edge(y));
            SDL_Color c = k == 0 ? INK : k == 1 ? MID : SHADE;
            fill(r, 0, y, a, U, c);
            fill(r, VIEW_WIDTH - a, y, a, U, c);
        }
    // Window bars, standing from the roof to the dash.
    for (int m = 0; m < 2; m++) {
        if (!cd->mullion[m]) continue;
        int x = snap(cd->mullion[m]), w = 2 * U;
        int y0 = roof_bottom(x), y1 = dash_top(x);
        bar(r, x, y0, w, y1 - y0, 1);
        bar(r, VIEW_WIDTH - x - w, y0, w, y1 - y0, 0);
    }

    // The canopy's struts, from the roof down to the dash at either side.
    float y0 = (float)roof_bottom(cd->strut_top);
    strut(r, cd->strut_top, cd->strut_top + cd->strut_w, y0,
          cd->strut_bottom, cd->strut_bottom + cd->strut_w, STRUT_FOOT, 1);
    strut(r, VIEW_WIDTH - cd->strut_top - cd->strut_w, VIEW_WIDTH - cd->strut_top, y0,
          VIEW_WIDTH - cd->strut_bottom - cd->strut_w, VIEW_WIDTH - cd->strut_bottom, STRUT_FOOT, 0);

    // Braces across the window's top corners, stepped like the art.
    if (cd->corner)
        for (int k = 0; k < cd->corner; k += U) {
            int y = (int)y0 + k, a = snap(strut_edge(y)) + cd->strut_w;
            int w = snap(cd->corner - k);
            if (w <= 0) break;
            fill(r, a, y, w, U, SHADE);
            fill(r, a + w, y, U, U, INK);
            fill(r, VIEW_WIDTH - a - w, y, w, U, SHADE);
            fill(r, VIEW_WIDTH - a - w - U, y, U, U, INK);
        }

    // The roof, with its rivets in the shipwright's trim.
    for (int x = 0; x < VIEW_WIDTH; x += U) {
        int b = roof_bottom(x);
        fill(r, x, 0, U, b - 2 * U, DEEP);
        fill(r, x, b - 2 * U, U, U, BODY);
        fill(r, x, b - U, U, U, INK);
    }
    for (int x = 48; x < VIEW_WIDTH; x += 96)
        fill(r, x, 6, U, U, (SDL_Color){ TRIM.r, TRIM.g, TRIM.b, 150 });

    // A frame down the middle of the canopy, a light at its foot.
    if (cd->spine) {
        int x = VIEW_WIDTH / 2 - 2 * U, top = roof_bottom(x) - U;
        bar(r, x, top, 4 * U, cd->spine, 0);
        fill(r, x + U, top + cd->spine - U, 2 * U, U, ((now / 600) % 2) ? TRIM : MID);
    }

    // The dash, a column at a time under its top edge.
    for (int x = 0; x < VIEW_WIDTH; x += U) {
        int t = dash_top(x);
        fill(r, x, t - U, U, U, INK);
        fill(r, x, t, U, U, LIGHT);
        fill(r, x, t + U, U, U, MID);
        fill(r, x, t + 2 * U, U, VIEW_HEIGHT - t - 2 * U, BODY);
    }
    // Running lights along its edge, chasing.
    if (cd->lights)
        for (int x = 36, k = 0; x < VIEW_WIDTH; x += 72, k++) {
            if (abs(x - VIEW_WIDTH / 2) < 150) continue;   // not under the radar
            int on = (k + (int)(now / 160)) % 8 == 0;
            fill(r, x, dash_top(x) + U, 2 * U, U, on ? TRIM : (SDL_Color){ TRIM.r / 3, TRIM.g / 3, TRIM.b / 3, 255 });
        }
    fill(r, 0, VIEW_HEIGHT - 48, VIEW_WIDTH, 48, SHADE);
    fill(r, 0, VIEW_HEIGHT - 48, VIEW_WIDTH, U, INK);
}

static void art(SDL_Renderer* r, CockpitArt a, int x, int y, float scale, Uint32 now) {
    if (a <= ART_NONE || a >= ART_COUNT) return;
    console_at(r, ARTS[a].path, ARTS[a].fw, ARTS[a].fh, ARTS[a].frames, ARTS[a].ms, x, y, scale, now);
}

// Which cockpit you're sitting in, and in whose colours.
static void choose_cockpit(void) {
    const Ship* ship = ship_get();
    ShipClass cls = ship_is_owned() && ship ? ship->ship_class : SHIP_CLASS_SCOUT;
    int style = ship_is_owned() && ship && ship->style >= 0 && ship->style < SHIP_STYLE_COUNT ? ship->style : 0;
    if (cls < 0 || cls >= SHIP_CLASS_COUNT) cls = SHIP_CLASS_SCOUT;
    cd = &COCKPITS[cls];
    /* A narrow view (split screen): the frame drawn to the view's width, its
       measures across scaled down with it, so each cockpit keeps its shape.
       Thicknesses and everything up and down stay as they are. */
    if (VIEW_WIDTH < SCREEN_WIDTH) {
        static CockpitDef narrow;
        narrow = *cd;
        float k = (float)VIEW_WIDTH / SCREEN_WIDTH;
        narrow.strut_top = (int)(cd->strut_top * k);
        narrow.strut_bottom = (int)(cd->strut_bottom * k);
        narrow.hood = (int)(cd->hood * k);
        narrow.corner = (int)(cd->corner * k);
        for (int m = 0; m < 2; m++) narrow.mullion[m] = (int)(cd->mullion[m] * k);
        cd = &narrow;
    }
    const Palette* p = &PALETTES[style];
    INK = p->ink; DEEP = p->deep; SHADE = p->shade; BODY = p->body; MID = p->mid; LIGHT = p->light; TRIM = p->trim;
}

/* A hologram readout: the glass, then its lines. */
static void holo_bar(SDL_Renderer* r, int x, int y, int w, float ratio, SDL_Color tint) {
    SDL_Texture* back = holo_tex(r, HOLO_BAR_BACK), *front = holo_tex(r, HOLO_BAR_FILL);
    SDL_Rect dst = { x, y, w, 16 };
    if (back) SDL_RenderCopy(r, back, NULL, &dst);
    else fill(r, x, y, w, 16, DEEP);
    if (ratio < 0) ratio = 0;
    if (ratio > 1) ratio = 1;
    if (ratio <= 0) return;
    if (front) {
        int fw = 0, fh = 0;
        SDL_QueryTexture(front, NULL, NULL, &fw, &fh);
        SDL_Rect src = { 0, 0, (int)(fw * ratio), fh };
        SDL_Rect part = { x, y, (int)(w * ratio), 16 };
        SDL_SetTextureColorMod(front, tint.r, tint.g, tint.b);
        SDL_RenderCopy(r, front, &src, &part);
    } else {
        fill(r, x, y, (int)(w * ratio), 16, tint);
    }
}

static void holo_line(SDL_Renderer* r, TTF_Font* f, int x, int y, int w, const char* left, const char* right,
                      SDL_Color c) {
    c = words(c);
    draw_text(r, f, left, x, y, c, 0);
    if (right) draw_text(r, f, right, x + w - ui_text_width(f, right), y, c, 0);
}

static void holo_panel(SDL_Renderer* r, int x, int y, int w, int h) {
    SDL_Texture* glass = holo_tex(r, HOLO_PANEL);
    SDL_Rect dst = { x, y, w, h };
    if (glass) {
        SDL_SetTextureAlphaMod(glass, 235);
        SDL_RenderCopy(r, glass, NULL, &dst);
    } else {
        fill(r, x, y, w, h, (SDL_Color){ 8, 32, 40, 220 });
    }
}

static void readouts(SDL_Renderer* r, TTF_Font* f, const PlayerShip* pl) {
    char a[48], b[48];
    const int w = 320, h = 200, y = 836, pad = 26, inner = w - 2 * pad;

    // Left: what is holding you together, and how fast it is going. In a
    // narrow view both panels close in on the radar, either side of it.
    int narrow = VIEW_WIDTH < SCREEN_WIDTH;
    int x = narrow ? VIEW_WIDTH / 2 - 142 - w : 500;
    holo_panel(r, x, y, w, h);
    int line = y + 16;
    snprintf(b, sizeof(b), "%d/%d", ship_hull(), ship_max_hull());
    holo_line(r, f, x + pad, line, inner, "HULL", b, PALE);
    float hull = ship_max_hull() > 0 ? (float)ship_hull() / ship_max_hull() : 0;
    holo_bar(r, x + pad, line + 30, inner, hull,
             (SDL_Color){ (Uint8)(255 * (1 - hull)), (Uint8)(90 + 140 * hull), 90, 255 });
    line += 58;
    if (ship_shield_capacity() > 0) {
        snprintf(b, sizeof(b), "%d/%d", ship_shield(), ship_shield_capacity());
        holo_line(r, f, x + pad, line, inner, "SHIELD", b, PALE);
        holo_bar(r, x + pad, line + 30, inner, (float)ship_shield() / ship_shield_capacity(),
                 (SDL_Color){ 110, 190, 255, 255 });
    } else {
        holo_line(r, f, x + pad, line, inner, "SHIELD", "none", (SDL_Color){ 120, 150, 150, 255 });
    }
    line += 58;
    float speed = sqrtf(pl->vx * pl->vx + pl->vy * pl->vy + pl->vz * pl->vz) * 60.0f;
    int heading = ((int)lroundf(pl->angle * 57.29578f) + 90 + 720) % 360;   // 0 is up the old map
    float fz = pl->fwd.z > 1.0f ? 1.0f : pl->fwd.z < -1.0f ? -1.0f : pl->fwd.z;
    int elevation = (int)lroundf(asinf(fz) * 57.29578f);                    // above the old plane
    snprintf(a, sizeof(a), "%d m/s", (int)speed);
    snprintf(b, sizeof(b), "%03d %+03d", heading, elevation);
    holo_line(r, f, x + pad, line, inner, a, b, TEAL);

    // Right: the guns and the hold.
    x = narrow ? VIEW_WIDTH / 2 + 142 : VIEW_WIDTH - 500 - w;
    holo_panel(r, x, y, w, h);
    line = y + 16;
    snprintf(b, sizeof(b), "%d/%d", ship_ammo(), ship_ammo_capacity());
    holo_line(r, f, x + pad, line, inner, "ROUNDS", b, PALE);
    holo_bar(r, x + pad, line + 30, inner,
             ship_ammo_capacity() > 0 ? (float)ship_ammo() / ship_ammo_capacity() : 0,
             (SDL_Color){ 246, 194, 72, 255 });
    line += 58;
    a[0] = 0;
    static const char* SHORT[ORDNANCE_COUNT] = { "RKT", "TRP", "BMB" };
    for (int k = 0; k < ORDNANCE_COUNT; k++) {
        if (ship_ordnance_capacity(k) <= 0) continue;
        char part[16];
        snprintf(part, sizeof(part), "%s%s %d", a[0] ? "  " : "", SHORT[k], ship_ordnance(k));
        snprintf(a + strlen(a), sizeof(a) - strlen(a), "%s", part);
    }
    holo_line(r, f, x + pad, line, inner, a[0] ? a : "NO LAUNCHERS", NULL,
              a[0] ? PALE : (SDL_Color){ 120, 150, 150, 255 });
    line += 46;
    snprintf(a, sizeof(a), "HOLD %d/%d", cargo_units(), ship_hold_capacity());
    snprintf(b, sizeof(b), "%d cr", cargo_value());
    holo_line(r, f, x + pad, line, inner, a, b, TEAL);
    // Which pair of hardpoints a pad's triggers fire (D-pad up and down).
    if (input_controller_connected() && ship_hardpoint_count() > 2) {
        line += 46;
        holo_line(r, f, x + pad, line, inner, "TRIGGERS",
                  input_trigger_bank() ? "HP 3+4" : "HP 1+2", PALE);
    }
}

/* ---- The dash's two screens ----
   What a box in the corner used to say, on the ship's own glass: the
   contracts to the left, with how dangerous it is out here; the hold to the
   right, with your money and the time. */
#define SCREEN_W 384
#define SCREEN_H 168
#define SCREEN_Y 900
#define SCREEN_PAD 14
#define SCREEN_PITCH 24

static TTF_Font* screen_font(void) {
    static TTF_Font* f = NULL;
    static int tried = 0;
    if (!tried) { tried = 1; f = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", 19); }
    return f;
}

// The set: a bezel in the hull's colours, dark glass, faint lines across it.
static void screen_glass(SDL_Renderer* r, int x, int y, int w, int h, SDL_Color edge) {
    fill(r, x - 2 * U, y - 2 * U, w + 4 * U, h + 4 * U, INK);
    fill(r, x - U, y - U, w + 2 * U, h + 2 * U, SHADE);
    fill(r, x - U, y - U, w + 2 * U, U, MID);                 // lit from above
    fill(r, x, y, w, h, (SDL_Color){ 5, 16, 20, 255 });
    for (int ly = y + 3; ly < y + h; ly += 4)
        fill(r, x, ly, w, 1, (SDL_Color){ 0, 0, 0, 90 });
    SDL_SetRenderDrawColor(r, edge.r, edge.g, edge.b, 70);
    SDL_Rect in = { x + 2, y + 2, w - 4, h - 4 };
    SDL_RenderDrawRect(r, &in);
}

// Text cut to fit `w` pixels, with a dot where it was cut.
static void fit(TTF_Font* f, const char* text, int w, char* out, int size) {
    snprintf(out, (size_t)size, "%s", text);
    int n = (int)strlen(out);
    while (n > 1 && ui_text_width(f, out) > w) {
        out[--n] = 0;
        out[n - 1] = '.';
    }
}

// A line on a screen: words to the left, a figure to the right, neither over the other.
static void screen_line(SDL_Renderer* r, TTF_Font* f, int x, int y, int w,
                        const char* left, const char* right, SDL_Color lc, SDL_Color rc) {
    int rw = right ? ui_text_width(f, right) : 0;
    char cut[96];
    fit(f, left, w - rw - (rw ? 12 : 0), cut, sizeof(cut));
    draw_text(r, f, cut, x, y, words(lc), 0);
    if (right) draw_text(r, f, right, x + w - rw, y, words(rc), 0);
}

static void screen_rule(SDL_Renderer* r, int x, int y, int w, SDL_Color c) {
    fill(r, x, y, w, 2, (SDL_Color){ c.r, c.g, c.b, 90 });
}

static const SDL_Color SCREEN_DIM  = { 100, 140, 140, 255 };
static const SDL_Color SCREEN_RED  = { 255, 90, 75, 255 };
static const SDL_Color SCREEN_GOLD = { 246, 206, 96, 255 };

static void contracts_screen(SDL_Renderer* r, int x, Uint32 now) {
    TTF_Font* f = screen_font();
    int low = ship_max_hull() > 0 && ship_hull() * 10 < ship_max_hull() * 3;
    int blink = low && (now / 300) % 2;
    screen_glass(r, x, SCREEN_Y, SCREEN_W, SCREEN_H, blink ? SCREEN_RED : TEAL);
    if (!f) return;
    int tx = x + SCREEN_PAD, w = SCREEN_W - 2 * SCREEN_PAD, y = SCREEN_Y + 10;
    char right[32] = "";

    // Going, the hull takes the screen's head, red and blinking.
    if (low) {
        snprintf(right, sizeof(right), "%d/%d", ship_hull(), ship_max_hull());
        screen_line(r, f, tx, y, w, "HULL CRITICAL", right,
                    blink ? SCREEN_RED : (SDL_Color){ 150, 50, 45, 255 }, SCREEN_RED);
    } else {
        int due = mission_pending_reward();
        if (due > 0) snprintf(right, sizeof(right), "%d cr due", due);
        screen_line(r, f, tx, y, w, "CONTRACTS", due > 0 ? right : NULL, TEAL, SCREEN_GOLD);
    }
    screen_rule(r, tx, y + SCREEN_PITCH, w, TEAL);
    y += SCREEN_PITCH + 6;

    int count = mission_active_count();
    if (count == 0) draw_text(r, f, "none accepted", tx, y, SCREEN_DIM, 0);
    for (int i = 0; i < count && i < 4; i++) {
        const Mission* m = mission_active_get(i);
        char desc[64], prog[24];
        mission_describe(m, desc, sizeof(desc));
        snprintf(prog, sizeof(prog), "%d/%d", m->progress, m->target);
        SDL_Color c = m->complete ? TEAL : m->type == MISSION_MINE ? render_ore_color(m->ore) : PALE;
        screen_line(r, f, tx, y + i * SCREEN_PITCH, w, desc, m->complete ? "done" : prog, c, m->complete ? TEAL : PALE);
    }

    // Underneath: how dangerous it is here, or that you are wanted.
    int fy = SCREEN_Y + SCREEN_H - SCREEN_PITCH - 4;
    screen_rule(r, tx, fy - 4, w, TEAL);
    char a[32], b[32];
    if (bounty_get() > 0) {
        snprintf(a, sizeof(a), "WANTED %d", bounty_get());
        snprintf(b, sizeof(b), "THREAT %d", difficulty_level());
        screen_line(r, f, tx, fy, w, a, b, SCREEN_RED, SCREEN_DIM);
    } else {
        snprintf(a, sizeof(a), "THREAT %d", difficulty_level());
        snprintf(b, sizeof(b), "%s out", ui_distance(difficulty_player_distance()));
        screen_line(r, f, tx, fy, w, a, b, difficulty_level() >= 3 ? SCREEN_RED : PALE, SCREEN_DIM);
    }
}

static void hold_screen(SDL_Renderer* r, int x) {
    TTF_Font* f = screen_font();
    screen_glass(r, x, SCREEN_Y, SCREEN_W, SCREEN_H, TEAL);
    if (!f) return;
    int tx = x + SCREEN_PAD, w = SCREEN_W - 2 * SCREEN_PAD, y = SCREEN_Y + 10;
    char a[48], b[48];
    snprintf(b, sizeof(b), "%d/%du  %d cr", cargo_units(), ship_hold_capacity(), cargo_value());
    screen_line(r, f, tx, y, w, "HOLD", b, TEAL, PALE);
    screen_rule(r, tx, y + SCREEN_PITCH, w, TEAL);
    y += SCREEN_PITCH + 6;

    // What is aboard, refined then raw, in the ore's own colour.
    int shown = 0, more = 0;
    for (int i = 0; i < ORE_COUNT; i++)
        for (int raw = 0; raw < 2; raw++) {
            int units = raw ? cargo_raw((OreType)i) : cargo_get((OreType)i);
            if (units <= 0) continue;
            if (shown >= 4) { more++; continue; }
            if (raw) snprintf(b, sizeof(b), "%du raw", units);
            else     snprintf(b, sizeof(b), "%du %d cr", units, units * ore_value((OreType)i));
            SDL_Color c = render_ore_color(i);
            c.r = (Uint8)(c.r + (255 - c.r) / 3); c.g = (Uint8)(c.g + (255 - c.g) / 3); c.b = (Uint8)(c.b + (255 - c.b) / 3);
            screen_line(r, f, tx, y + shown * SCREEN_PITCH, w, ore_name((OreType)i), b, c, raw ? SCREEN_DIM : PALE);
            shown++;
        }
    if (!shown) draw_text(r, f, "empty", tx, y, SCREEN_DIM, 0);
    if (more) {   // past four, a count on the last line's right
        snprintf(b, sizeof(b), "+%d more", more);
        draw_text(r, f, b, tx + w - ui_text_width(f, b), y + 3 * SCREEN_PITCH - SCREEN_PITCH, SCREEN_DIM, 0);
    }

    // Underneath: your money, and the time.
    int fy = SCREEN_Y + SCREEN_H - SCREEN_PITCH - 4;
    screen_rule(r, tx, fy - 4, w, TEAL);
    snprintf(a, sizeof(a), "%d cr", credits_get());
    clock_format(b, sizeof(b));
    screen_line(r, f, tx, fy, w, a, b, SCREEN_GOLD, rest_clock_red() ? (SDL_Color){ 235, 70, 60, 255 } : SCREEN_DIM);
}

/* The radar, on the middle console: the ship-interior scope, your heading
   up, with only what the HUD already marks -- the ports, a hollow rock you
   have found, the pirates you hold contracts on (and their hideouts), and
   whatever your Sensor picks out. Past its range, a mark sits on the rim. */
#define RADAR_RANGE 2400.0f
#define RADAR_RADIUS 96.0f

/* A mark on the scope: where it is round you, laid flat (across, and ahead
   up the scope), on a stalk up or down for how far above or below your wings
   it is. Past the scope's range it sits on the rim, its stalk cut to match. */
static void blip(SDL_Renderer* r, float cx, float cy, const PlayerShip* pl,
                 float dx, float dy, float dz, int size, SDL_Color c) {
    Vec3 d = v3(dx, dy, dz);
    float fwd = v3dot(d, pl->fwd), right = v3dot(d, player_right(pl)), up = v3dot(d, pl->up);
    float flat = sqrtf(fwd * fwd + right * right), whole = sqrtf(flat * flat + up * up);
    if (whole > RADAR_RANGE) {
        float cut = RADAR_RANGE / whole;
        fwd *= cut; right *= cut; up *= cut;
    }
    /* On a square-root scale: the near field spread wide, where the ore you
       are after and the fight you are in sit, and the far one packed to the
       rim. A quarter of the range is out at half the scope. */
    float whole2 = sqrtf(fwd * fwd + right * right + up * up);
    float k = whole2 > 1.0f ? RADAR_RADIUS * sqrtf(whole2 / RADAR_RANGE) / whole2 : 0.0f;
    int bx = snap(cx + right * k), by = snap(cy - fwd * k);
    int lift = (int)lroundf(up * k * 0.8f);
    if (abs(lift) >= U) {   // the stalk, dim, from the disc to the mark
        int top = lift > 0 ? by - lift : by, len = abs(lift);
        fill(r, bx + U / 2 - 1, top + U / 2, 2, len, (SDL_Color){ c.r / 2, c.g / 2, c.b / 2, 200 });
        fill(r, bx - U / 2 + U / 2, by + U / 2 - 1, U, 2, (SDL_Color){ c.r / 2, c.g / 2, c.b / 2, 200 });
    }
    fill(r, bx - size / 2 + U / 2, by - lift - size / 2 + U / 2, size, size, c);
}

/* The scope itself, a cell of the art's pixels at a time: dark glass, a rim,
   two range rings, and the sweep going round with a fading trail behind it.
   Nothing on it but what is put there. */
static void scope(SDL_Renderer* r, float cx, float cy, Uint32 now) {
    const float R = RADAR_RADIUS + 2 * U;
    float sweep = fmodf(now / 2600.0f, 1.0f) * 6.2831853f;   // round every 2.6 s
    for (int gy = -(int)R; gy < (int)R; gy += U) {
        for (int gx = -(int)R; gx < (int)R; gx += U) {
            float x = gx + U / 2.0f, y = gy + U / 2.0f, d = sqrtf(x * x + y * y);
            if (d > R) continue;
            SDL_Color c = { 8, 30, 36, 255 };
            if (d > R - U) c = INK;                                       // the rim
            else if (fabsf(d - RADAR_RADIUS * 0.5f) < U / 2.0f ||
                     fabsf(d - RADAR_RADIUS) < U / 2.0f) c = (SDL_Color){ 18, 70, 78, 255 };   // rings
            else {
                // Behind the sweep, the trail: brightest at the line, fading back.
                float a = atan2f(x, -y);                                    // 0 straight up, clockwise
                float behind = fmodf(sweep - a + 4.0f * 3.1415927f, 6.2831853f);
                if (behind < 1.1f) {
                    float k = 1.0f - behind / 1.1f;
                    c.r = (Uint8)(c.r + 10 * k);
                    c.g = (Uint8)(c.g + 90 * k * k);
                    c.b = (Uint8)(c.b + 80 * k * k);
                }
            }
            fill(r, (int)cx + gx, (int)cy + gy, U, U, c);
        }
    }
}

static const SDL_Color LOCK_RED = { 255, 70, 60, 255 };
static const SDL_Color LOCK_GREEN = { 110, 235, 120, 255 };
static const SDL_Color LOCK_WHITE = { 235, 235, 235, 255 };

// A lock's colour: green on a port or a civilian ship, white on a rock, red on a hostile.
static SDL_Color lock_color(LockKind kind) {
    if (kind == LOCK_STATION || kind == LOCK_CIVILIAN) return LOCK_GREEN;
    if (kind == LOCK_PLAYER) return lock_player_hostile() ? LOCK_RED : LOCK_GREEN;   // a partner, or versus
    return kind == LOCK_ROCK ? LOCK_WHITE : LOCK_RED;
}

/* Where to put the gunsight for your rounds to meet the lock, as it is
   moving now: a small red diamond, shown while it is in your guns' reach.
   Rounds leave with your own velocity added, so only the difference counts. */
static void lead_marker(SDL_Renderer* r, const View3dScene* s, Vec3 at, Vec3 eye, SDL_Color lock) {
    float speed, range;
    if (!arms_lead_gun(&speed, &range)) return;
    const PlayerShip* pl = s->player;
    Vec3 rel = v3sub(at, eye);
    Vec3 u = v3sub(lock_velocity(s->asteroids, s->enemies), v3(pl->vx, pl->vy, pl->vz));
    // |rel + u t| = speed t, for the first t > 0.
    float a = v3dot(u, u) - speed * speed, b = 2.0f * v3dot(rel, u), c = v3dot(rel, rel);
    float t;
    if (fabsf(a) < 1e-5f) {
        if (fabsf(b) < 1e-5f) return;
        t = -c / b;
    } else {
        float disc = b * b - 4.0f * a * c;
        if (disc < 0.0f) return;               // it outruns your rounds
        float q = sqrtf(disc), t1 = (-b - q) / (2.0f * a), t2 = (-b + q) / (2.0f * a);
        t = (t1 > 0.0f && (t1 < t2 || t2 <= 0.0f)) ? t1 : t2;
    }
    if (t <= 0.0f || speed * t > range) return;   // out of reach
    Vec3 meet = v3add(at, v3scale(u, t));
    CameraProjection p;
    if (!camera_project(meet.x, meet.y, meet.z, &p)) return;
    int x = snap_near(p.sx), y = snap_near(p.sy);
    SDL_Color c2 = { lock.r, lock.g, lock.b, 220 };
    // A fine diamond round an empty middle: half-size cells, the same span.
    const int h = U / 2;
    for (int k = 0; k < 4; k++) {   // each edge, from a point to the next
        int ox = (k == 0 || k == 3) ? h : -h, oy = (k < 2) ? h : -h;
        int px = (k == 0) ? 0 : (k == 1) ? 4 * h : (k == 2) ? 0 : -4 * h;
        int py = (k == 0) ? -4 * h : (k == 1) ? 0 : (k == 2) ? 4 * h : 0;
        for (int i = 0; i < 4; i++) fill(r, x + px + ox * i, y + py + oy * i, h, h, c2);
    }
}

/* The lock, in the view: a faint red square round it, as big as it shows,
   with its range under it. */
static void lock_bracket(SDL_Renderer* r, TTF_Font* font, const View3dScene* s) {
    Vec3 at;
    float radius;
    LockKind kind;
    if (!lock_where(s->asteroids, s->asteroid_count, s->enemies, s->enemy_count, &at, &radius, &kind)) return;
    CameraProjection p;
    if (!camera_project(at.x, at.y, at.z, &p)) return;   // behind you: the scope still has it
    int half = (int)(radius * p.scale * 1.15f);
    if (half < 18) half = 18;
    if (half > 260) half = 260;
    int x = snap_near(p.sx), y = snap_near(p.sy);
    half = (half / U + 1) * U;
    SDL_Color lc = lock_color(kind);
    SDL_Color c = { lc.r, lc.g, lc.b, 110 };
    fill(r, x - half, y - half, 2 * half + U, 2, c);
    fill(r, x - half, y + half + U - 2, 2 * half + U, 2, c);
    fill(r, x - half, y - half, 2, 2 * half + U, c);
    fill(r, x + half + U - 2, y - half, 2, 2 * half + U, c);
    const PlayerShip* pl = s->player;
    Vec3 eye = v3(pl->x + pl->width / 2.0f, pl->y + pl->height / 2.0f, pl->z);
    const char* civilian = lock_civilian();
    if (kind == LOCK_ENEMY || kind == LOCK_PLAYER || civilian) lead_marker(r, s, at, eye, lc);   // rocks barely move: no lead
    if (!font || kind == LOCK_STATION) return;   // a port's gold marker already names it, with its range
    char label[64];
    int range = (int)v3len(v3sub(at, eye));
    const Enemy* e = kind == LOCK_ENEMY ? lock_enemy(s->enemies, s->enemy_count) : NULL;
    if (e && e->faction == FACTION_PIRATE)   // how dangerous, before it opens fire
        snprintf(label, sizeof(label), "T%d %s", e->rank < 1 ? 1 : e->rank, ui_distance((float)range));
    else if (civilian)
        snprintf(label, sizeof(label), "%s %s", civilian, ui_distance((float)range));
    else if (kind == LOCK_PLAYER)
        snprintf(label, sizeof(label), "Player %d %s", online_player_number(lock_player()), ui_distance((float)range));
    else
        snprintf(label, sizeof(label), "%s", ui_distance((float)range));
    int w = ui_text_width(font, label);
    int friendly = civilian || (kind == LOCK_PLAYER && !lock_player_hostile());
    SDL_Color tc = friendly ? (SDL_Color){ 140, 245, 150, 200 }
                 : kind == LOCK_ROCK ? (SDL_Color){ 235, 235, 235, 200 } : (SDL_Color){ 255, 120, 110, 200 };
    draw_text(r, font, label, x + U / 2 - w / 2 + 2, y + half + U + 8, (SDL_Color){ 0, 0, 0, 160 }, 0);
    draw_text(r, font, label, x + U / 2 - w / 2, y + half + U + 6, tc, 0);
}

static void radar(SDL_Renderer* r, const View3dScene* s, Uint32 now) {
    const PlayerShip* pl = s->player;
    const float cx = VIEW_WIDTH / 2.0f, cy = 936.0f;
    bay(r, (int)cx - 126, (int)cy - 120, 252, 240);
    scope(r, cx, cy, now);

    float px = pl->x + pl->width / 2.0f, py = pl->y + pl->height / 2.0f, pz = pl->z;
    // How much of the field the view takes in.
    SDL_SetRenderDrawColor(r, TEAL.r, TEAL.g, TEAL.b, 70);
    for (int side = -1; side <= 1; side += 2) {
        float t = side * 0.61f;   // half the 70 degree view
        SDL_RenderDrawLineF(r, cx, cy, cx + sinf(t) * RADAR_RADIUS, cy - cosf(t) * RADAR_RADIUS);
    }
    for (int i = 0; i < station_count(); i++)
        if (station_is_alive(i))
            blip(r, cx, cy, pl, station_x(i) - px, station_y(i) - py, -pz, 2 * U, (SDL_Color){ 235, 190, 80, 255 });
    float hx, hy;
    int landable;
    if (cave_site(&hx, &hy, &landable) && landable)
        blip(r, cx, cy, pl, hx - px, hy - py, -pz, 2 * U, world.cave.cursed ? (SDL_Color){ 200, 120, 255, 255 }
                                                                      : (SDL_Color){ 120, 230, 255, 255 });
    for (int k = 0; k < mission_active_count(); k++) {
        const Mission* m = mission_active_get(k);
        if (m && m->type == MISSION_BOUNTY && !m->complete)
            blip(r, cx, cy, pl, m->x - px, m->y - py, -pz, 2 * U, (SDL_Color){ 235, 70, 60, 255 });
    }
    // Ore to scoop up: white specks, blinking each its own beat, under the rest.
    for (int i = 0; i < s->fragment_count; i++) {
        const Fragment* f = &s->fragments[i];
        if (!f->alive || ((now / 300 + (Uint32)i) % 2)) continue;
        blip(r, cx, cy, pl, f->x - px, f->y - py, f->z - pz, U, (SDL_Color){ 245, 245, 245, 255 });
    }
    // Every hostile, red: pirates, police after your bounty, a prospector you angered.
    for (int i = 0; i < s->enemy_count; i++) {
        const Enemy* e = &s->enemies[i];
        if (!e->alive || e->bounty_id) continue;
        blip(r, cx, cy, pl, e->x - px, e->y - py, e->z - pz, U, (SDL_Color){ 255, 85, 75, 255 });
    }
    // The other players, green, always: on the rim when they are out of range.
    for (int i = 0; i < s->other_count; i++) {
        const PlayerShip* o = s->others[i];
        if (o->destroyed) continue;
        blip(r, cx, cy, pl, o->x + o->width / 2.0f - px, o->y + o->height / 2.0f - py, o->z - pz, 2 * U,
             (SDL_Color){ 110, 235, 120, 255 });
    }
    // The lock, on top of all: a mark a size up from a contact's, in the lock's colour.
    Vec3 at;
    LockKind kind;
    if (lock_where(s->asteroids, s->asteroid_count, s->enemies, s->enemy_count, &at, NULL, &kind))
        blip(r, cx, cy, pl, at.x - px, at.y - py, at.z - pz, 2 * U, lock_color(kind));
    // You, in the middle.
    fill(r, (int)cx - U / 2, (int)cy - U, U, 2 * U, PALE);
}

/* The gunsight, where your shots cross the field ahead. */
static void gunsight(SDL_Renderer* r) {
    float sx, sy;
    camera_gunsight(&sx, &sy);
    int x = snap_near(sx), y = snap_near(sy);
    SDL_Color c = { TEAL.r, TEAL.g, TEAL.b, 210 };
    fill(r, x - 30, y, 18, U, c);
    fill(r, x + 18, y, 18, U, c);
    fill(r, x, y - 30, U, 18, c);
    fill(r, x, y + 18, U, 18, c);
    fill(r, x, y, U, U, PALE);
}

/* The energy weapons' heat, a short bar under the gunsight: teal while cool,
   amber then red as it fills; overheated, it flashes red while it vents. */
static void heat_bar(SDL_Renderer* r, TTF_Font* font, Uint32 now) {
    float h = heat_level();
    int locked = heat_locked();
    if (h <= 0.005f && !locked) return;
    float sx, sy;
    camera_gunsight(&sx, &sy);
    int x = snap_near(sx) - 40, y = snap_near(sy) + 44, w = 80;
    fill(r, x - 2, y - 2, w + 4, U + 4, (SDL_Color){ 0, 0, 0, 140 });
    SDL_Color c;
    if (locked) {
        int on = (now / 150) % 2;
        c = on ? (SDL_Color){ 255, 70, 60, 240 } : (SDL_Color){ 150, 30, 30, 200 };
    } else if (h < 0.6f) {
        c = (SDL_Color){ TEAL.r, TEAL.g, TEAL.b, 220 };
    } else if (h < 0.85f) {
        c = (SDL_Color){ 246, 194, 72, 230 };
    } else {
        c = (SDL_Color){ 255, 90, 60, 240 };
    }
    fill(r, x, y, (int)(w * h + 0.5f), U, c);
    if (locked && font) {
        const char* t = "OVERHEAT";
        int tw = 0, th = 0;
        TTF_SizeText(font, t, &tw, &th);
        draw_text(r, font, t, x + w / 2 - tw / 2, y + U + 6, (SDL_Color){ 255, 90, 70, 230 }, 0);
    }
}

/* What you just scooped, called out under the gunsight's right arm in the
   ore's colour: "+2 IRON", fading after a couple of seconds, newest on top. */
static void pickups(SDL_Renderer* r, TTF_Font* font, Uint32 now) {
    Pickup p[PICKUP_FEED_MAX];
    int n = fragments_pickups(p, now);
    float sx, sy;
    camera_gunsight(&sx, &sy);
    int x = snap_near(sx) + 48, y = snap_near(sy) + 24, lh = TTF_FontHeight(font);
    if (fragments_hold_full_recently(now)) {   // turned away at the scoop: said where the pickups are
        draw_text(r, font, "HOLD FULL", x + 2, y + 2, (SDL_Color){ 0, 0, 0, 200 }, 0);
        draw_text(r, font, "HOLD FULL", x, y, (SDL_Color){ 255, 120, 90, 240 }, 0);
        y += lh;
    }
    for (int i = 0; i < n; i++) {
        Uint32 age = now - p[i].at;
        float fade = age < PICKUP_SHOW_MS - 700 ? 1.0f : (PICKUP_SHOW_MS - age) / 700.0f;
        float rise = age < 160 ? (160 - age) / 160.0f : 0.0f;   // slides in
        SDL_Color c = render_ore_color(p[i].ore);
        c.r = (Uint8)(c.r + (255 - c.r) / 3); c.g = (Uint8)(c.g + (255 - c.g) / 3); c.b = (Uint8)(c.b + (255 - c.b) / 3);
        c.a = (Uint8)(235 * fade);
        char line[64];
        snprintf(line, sizeof(line), "+%d %s%s", p[i].amount, ore_name((OreType)p[i].ore),
                 p[i].by_drone ? "  (drone)" : "");
        for (char* q = line; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
        int ly = y + i * lh + (int)(rise * 10);
        draw_text(r, font, line, x + 2, ly + 2, (SDL_Color){ 0, 0, 0, (Uint8)(200 * fade) }, 0);
        draw_text(r, font, line, x, ly, c, 0);
    }
}

/* Something broken inside (ship_wear.h): a small red lamp on the dash, blinking. */
static void damage_lamp(SDL_Renderer* r, TTF_Font* font, Uint32 now) {
    int broken = ship_wear_broken();
    if (!broken) return;
    int x = VIEW_WIDTH / 2 + 150, y = 836;
    int lit = (now / 450) % 2;
    fill(r, x - 2, y - 2, 22, 22, (SDL_Color){ 20, 10, 10, 255 });
    fill(r, x, y, 18, 18, lit ? (SDL_Color){ 255, 40, 30, 255 } : (SDL_Color){ 90, 18, 14, 255 });
    (void)font;
}

void cockpit_draw(SDL_Renderer* r, TTF_Font* font, const View3dScene* s) {
    const PlayerShip* pl = s->player;
    if (pl->destroyed) return;   // nothing left to sit in
    Uint32 now = SDL_GetTicks();
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    choose_cockpit();
    gunsight(r);
    heat_bar(r, font, now);
    draw_frame(r, now);
    // The pieces; in a narrow view, scaled with the frame, across and in size.
    float k = (float)VIEW_WIDTH / SCREEN_WIDTH;
    for (int i = 0; i < PIECES_MAX; i++)
        art(r, cd->pieces[i].art, (int)(cd->pieces[i].x * k), cd->pieces[i].y, cd->pieces[i].scale * k, now);

    // The outer screens: the contracts to the left (the hull alarm when it is
    // going), the hold to the right. A narrow view has no room for them: the
    // readouts and the radar fill its dash.
    if (VIEW_WIDTH >= SCREEN_WIDTH) {
        contracts_screen(r, 108, now);
        hold_screen(r, VIEW_WIDTH - 108 - SCREEN_W);
    }

    if (ship_wear_online(SYS_SENSORS)) radar(r, s, now);
    else {
        // The sensors are down: a dead scope, a word across it.
        const float cx = VIEW_WIDTH / 2.0f, cy = 936.0f;
        bay(r, (int)cx - 126, (int)cy - 120, 252, 240);
        if (font && (now / 500) % 2) {
            SDL_Color red = { 255, 80, 70, 255 };
            draw_text(r, font, "SENSORS OFFLINE", (int)cx - ui_text_width(font, "SENSORS OFFLINE") / 2, (int)cy - 12, red, 0);
        }
    }
    if (font) readouts(r, font, pl);
    damage_lamp(r, font, now);
    if (font) pickups(r, font, now);
    lock_bracket(r, font, s);
}

void cockpit_shutdown(void) {
    for (int i = 0; i < HOLO_COUNT; i++) {
        if (holo[i]) SDL_DestroyTexture(holo[i]);
        holo[i] = NULL;
        holo_tried[i] = 0;
    }
}
