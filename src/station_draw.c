#include "loot.h"
#include "station_draw.h"
#include "rest.h"
#include "ship_wear.h"
#include "station_mode.h"
#include "home.h"
#include "story.h"
#include "emote.h"
#include "decor.h"
#include "refine.h"
#include "vfx.h"
#include <string.h>
#include "station_map.h"
#include "people.h"
#include "faction.h"
#include "clock.h"
#include "camera.h"
#include "credits.h"
#include "cargo.h"
#include "bounty.h"
#include "ui.h"
#include "session.h"
#include "foe.h"
#include "combat.h"
#include "skills.h"
#include "world.h"
#include "job.h"
#include "bay.h"
#include "sprite.h"
#include "deck_art.h"
#include "skin.h"
#include "retro.h"
#include <math.h>

#include <stdio.h>

static void draw_broken_panels(SDL_Renderer* r, int row, float px, float py);
static const SDL_Color ACCENT = { 220, 232, 255, 255 };   // SKIN_ACCENT
static const SDL_Color DIM    = { 150, 150, 160, 255 };
static const SDL_Color WHITE  = { 255, 255, 255, 255 };

static int cam_x, cam_y;   // the world pixel at the screen's top left
static int cam_held = 0;   // decorate mode moves the camera itself

void station_draw_hold_camera(int held, int x, int y) {
    cam_held = held;
    if (held) { cam_x = x; cam_y = y; }
}

void station_draw_camera(int* x, int* y) { *x = cam_x; *y = cam_y; }

/* In a conversation the view slides down a little, putting you and whoever
   you're talking to up in the clear above the dialogue box. Eased. */
static int   lift_target = 0;
static float lift_now = 0.0f;
void station_draw_set_lift(int pixels) { lift_target = pixels; }
int  station_draw_lift_now(void) { return (int)lift_now; }

/* Two players together, one view (main.c): it looks at the point between
   them, not at either. Everyone's, not a player's. */
static int   share_on = 0;
static float share_x = 0.0f, share_y = 0.0f;
void station_draw_share_camera(int on, float tx, float ty) { share_on = on; share_x = tx; share_y = ty; }
int  station_draw_shared(void) { return share_on; }

static void update_camera(const Walker* player) {
    if (cam_held || !player) return;
    float px, py;
    walker_position(player, &px, &py);
    if (share_on) { px = share_x; py = share_y; }

    int map_w = station_map_width()  * TILE_SCREEN;
    int map_h = station_map_height() * TILE_SCREEN;

    // Follow the player but stop at the walls; a map smaller than the screen
    // is simply centered.
    cam_x = (int)(px * TILE_SCREEN) + TILE_SCREEN / 2 - VIEW_WIDTH / 2;
    cam_y = (int)(py * TILE_SCREEN) + TILE_SCREEN / 2 - VIEW_HEIGHT / 2;

    if (map_w <= VIEW_WIDTH)             cam_x = (map_w - VIEW_WIDTH) / 2;
    else if (cam_x < 0)                  cam_x = 0;
    else if (cam_x > map_w - VIEW_WIDTH) cam_x = map_w - VIEW_WIDTH;

    // Vertically the clamp leaves room for the top bar and the bottom hint,
    // so they never sit over the edge rows of the map -- or the player.
    const int top_margin = 96, bottom_margin = 80;
    if (map_h + top_margin + bottom_margin <= VIEW_HEIGHT)
        cam_y = (map_h - VIEW_HEIGHT) / 2;
    else if (cam_y < -top_margin)
        cam_y = -top_margin;
    else if (cam_y > map_h - VIEW_HEIGHT + bottom_margin)
        cam_y = map_h - VIEW_HEIGHT + bottom_margin;

    // The lift goes on after the clamp: the deck can run out below, that's fine.
    lift_now += (lift_target - lift_now) * 0.18f;
    if (lift_now - lift_target < 0.5f && lift_now - lift_target > -0.5f) lift_now = (float)lift_target;
    cam_y += (int)lift_now;
}

void station_draw_follow(const Walker* player) { update_camera(player); }

// Fills a rectangle given in art pixels, relative to a tile's screen corner.
static void art_fill(SDL_Renderer* r, int sx, int sy, int ax, int ay, int aw, int ah,
                     Uint8 red, Uint8 green, Uint8 blue, Uint8 alpha) {
    SDL_Rect rect = { sx + ax * TILE_SCALE, sy + ay * TILE_SCALE,
                      aw * TILE_SCALE, ah * TILE_SCALE };
    SDL_SetRenderDrawColor(r, red, green, blue, alpha);
    SDL_RenderFillRect(r, &rect);
}

void station_draw_tile_to_screen(float tx, float ty, int* sx, int* sy) {
    *sx = (int)(tx * TILE_SCREEN) - cam_x;
    *sy = (int)(ty * TILE_SCREEN) - cam_y;
}

// A vent rat or the like: low, long, and quick.
static void draw_critter(SDL_Renderer* r, int sx, int sy, Facing facing, SDL_Color body) {
    art_fill(r, sx, sy, 3, 12, 10, 2, 0, 0, 0, 90);                       // shadow
    art_fill(r, sx, sy, 4, 9, 8, 4, body.r, body.g, body.b, 255);         // body
    int head = (facing == FACE_LEFT) ? 2 : (facing == FACE_RIGHT) ? 10 : 6;
    art_fill(r, sx, sy, head, 8, 4, 4, body.r - 20, body.g - 20, body.b - 20, 255);
    art_fill(r, sx, sy, head + 1, 9, 1, 1, 230, 60, 60, 255);             // eye
}

/* Where to draw a foe: mid-step during a fight, else where it stands.
   Returns 0 if it should not be drawn at all. */
static int foe_draw_spot(int i, float* tx, float* ty, Facing* facing, int* down) {
    const Foe* foe = foe_get(i);
    const Fighter* fi = combat_fighter_of_foe_any(i);   // yours, or another fight here
    if (fi) {
        *tx = fi->px;
        *ty = fi->py;
        *facing = fi->facing;
        *down = fi->down != DOWN_NOT;
        return 1;
    }
    if (foe->station != station_map_current()) return 0;
    if (!foe->alive) {
        // Fallen, with something still on them to search: lying where they went down.
        if (loot_body_of_foe(i) < 0) return 0;
        *tx = foe->x; *ty = foe->y;
        *facing = foe->facing;
        *down = 1;
        return 1;
    }
    *tx = foe->x; *ty = foe->y;
    *facing = foe->facing;
    *down = 0;
    return 1;
}

int station_draw_foe_spot(int i, float* tx, float* ty, Facing* facing, int* down) {
    return foe_draw_spot(i, tx, ty, facing, down);
}

/* A body left to search, out of a fight: a slow gold glint over it, so it
   isn't lost on a dark deck. */
static void body_glint(SDL_Renderer* r, int i, int sx, int sy) {
    if (foe_get(i)->alive || combat_fighter_of_foe_any(i) || loot_body_of_foe(i) < 0) return;
    float t = (float)(SDL_GetTicks() % 1400u) / 1400.0f;
    int a = (int)(140.0f + 115.0f * sinf(t * 6.2831853f));
    int bob = (int)(sinf(t * 6.2831853f) * 1.5f);
    // A small diamond, two art pixels above the body.
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    art_fill(r, sx, sy, 7, 3 + bob, 2, 1, 255, 210, 70, (Uint8)a);
    art_fill(r, sx, sy, 6, 4 + bob, 4, 2, 255, 210, 70, (Uint8)a);
    art_fill(r, sx, sy, 7, 6 + bob, 2, 1, 255, 210, 70, (Uint8)a);
}

void station_draw_foe_at(SDL_Renderer* r, int i, int tile_x, int tile_y, int sx, int sy, Facing facing, int down) {
    const FoeDef* d = foe_def((FoeKind)foe_get(i)->kind);
    SDL_Color body = { d->r, d->g, d->b, 255 };
    if (d->art) {
        deck_art_robot(r, tile_x, tile_y, sx, sy, d->art, d->frames, d->frame_ms,
                       (Uint32)i * 211u, facing == FACE_LEFT, down);
        body_glint(r, i, sx, sy);
        return;
    }
    if (down && d->small) {
        // Fallen: flat on the deck.
        art_fill(r, sx, sy, 2, 10, 12, 4, body.r / 2, body.g / 2, body.b / 2, 255);
        body_glint(r, i, sx, sy);
        return;
    }
    if (d->small) { draw_critter(r, sx, sy, facing, body); return; }
    {
        // Hired muscle and pirates, in a harsher light than the crew.
        Look look = LOOK_MECHANIC;   // the pack's own crew, in a harsher light
        SDL_Color tint = { 255, 200, 190, 255 };
        switch ((FoeKind)foe_get(i)->kind) {
            case FOE_PIRATE:         look = LOOK_SPACEWALKER; break;
            case FOE_PIRATE_CAPTAIN: look = LOOK_ADMIRAL; tint = (SDL_Color){ 255, 170, 160, 255 }; break;
            default: break;
        }
        const Fighter* in_fight = combat_fighter_of_foe_any(i);
        int walking = in_fight && in_fight->state == FIGHTER_MOVING;
        Appearance plain = appearance_plain(look);
        if (story_foe_look(i, &plain)) tint = (SDL_Color){ 255, 255, 255, 255 };   // a story's: as they are
        if (down) { deck_art_character_fallen(r, sx, sy, &plain, facing, tint); body_glint(r, i, sx, sy); }
        else      deck_art_character(r, sx, sy, &plain, facing, walking, (Uint32)i * 137u, tint);
    }
}

static void draw_foes_on_row(SDL_Renderer* r, int row) {
    for (int i = 0; i < foe_count(); i++) {
        float tx, ty;
        Facing facing;
        int down;
        if (!foe_draw_spot(i, &tx, &ty, &facing, &down)) continue;
        if ((int)(ty + 0.5f) != row) continue;
        int sx = (int)(tx * TILE_SCREEN) - cam_x, sy = (int)(ty * TILE_SCREEN) - cam_y;
        station_draw_foe_at(r, i, (int)(tx + 0.5f), (int)(ty + 0.5f), sx, sy, facing, down);
    }
}

// Clothes by allegiance, so a district's colors show in its crowd.

/* Signs. Every shop and home for sale has a placard on the wall by its door,
   and the tram stops and contract boards are their own signs. Names only show
   when you walk up to one, the way you would stop and read it. */
#define SIGN_MAX       96
#define SIGN_READ_REACH 1.6f   // tiles from where you stand to read it
#define SIGN_FADE_MS    140

typedef struct {
    const char* text;
    StationDest dest;     // the placard's stripe; DEST_NONE for sale
    Icon icon;            // shown on the plate and beside the name
    int placard;          // draw a placard (shops and homes), else the object is the sign
    int px, py;           // the placard's tile, or the object's
    float rx, ry;         // where to stand to read it
} Sign;

static Sign signs[SIGN_MAX];
static int sign_count = 0;
static int signs_station = -1;
static int signs_owned = -1;   // homes owned here when they were made: buying one changes its sign

static int homes_owned_here(void) {
    int n = 0;
    for (int i = 0; i < home_count(); i++)
        if (home_get(i)->station == station_map_current() && home_get(i)->owned) n++;
    return n;
}

// Just outside the door: past the doorway's rows through a wall's front.
static void door_front(const Building* bd, float* x, float* y) {
    if (bd->door_dx) { *x = (float)(bd->door_x + bd->door_dx); *y = (float)bd->door_y; return; }
    int ty = bd->door_y + bd->door_dy;
    while (bd->door_dy > 0 && station_map_kind(bd->door_x, ty) == TILE_DOOR) ty++;
    *x = (float)bd->door_x;
    *y = (float)ty;
}

static void build_signs(void) {
    sign_count = 0;
    signs_station = station_map_current();
    signs_owned = homes_owned_here();
    for (int b = 0; b < station_map_building_count() && sign_count < SIGN_MAX; b++) {
        const Building* bd = station_map_building(b);
        Sign* sg = &signs[sign_count];
        if (bd->kind == BUILDING_SHOP)          { sg->text = geo_place_name(bd->district, bd->dest); sg->dest = bd->dest; }
        else if (bd->kind == BUILDING_FOR_SALE || bd->kind == BUILDING_HOME) {
            const Home* hm = home_get(home_of_building(station_map_current(), b));
            sg->text = hm && hm->owned ? "Home" : "For Sale";
            sg->dest = DEST_NONE;
        }
        else if (bd->kind == BUILDING_HOSTEL)   { sg->text = "Hostel";   sg->dest = DEST_NONE; }
        else continue;
        sg->placard = 1;
        sg->icon = icon_for_dest(sg->dest);
        if (!strcmp(sg->text, "Home")) sg->icon = ICON_HEART;   // yours

        // Beside the door, on the outside: on the wall's front where the door
        // goes through one, else on the wall's top.
        if (bd->door_dx) {
            sg->px = bd->door_x;
            sg->py = bd->door_y - 1;
            while (station_map_kind(sg->px, sg->py) == TILE_DOOR) sg->py--;   // a wide way in
        } else {
            int side = station_map_kind(bd->door_x + 1, bd->door_y + 1) == TILE_FACE ||
                       station_map_kind(bd->door_x - 1, bd->door_y + 1) != TILE_FACE ? 1 : -1;
            sg->px = bd->door_x + side;
            sg->py = (bd->door_dy > 0 && station_map_kind(sg->px, bd->door_y + 1) == TILE_FACE)
                   ? bd->door_y + 1 : bd->door_y;
        }
        door_front(bd, &sg->rx, &sg->ry);
        sign_count++;
    }

    // The tram stops and the boards stand in the open.
    for (int y = 0; y < station_map_height(); y++)
        for (int x = 0; x < station_map_width() && sign_count < SIGN_MAX; x++) {
            const char* text = NULL;
            if (station_map_kind(x, y) == TILE_BOARD && station_map_kind(x - 1, y) != TILE_BOARD)
                text = "Contracts";
            else if (station_map_dest(x, y) == DEST_TRAM && station_map_dest(x - 1, y) != DEST_TRAM)
                text = "Tram";
            if (!text) continue;
            Sign* sg = &signs[sign_count++];
            sg->text = text;
            sg->dest = DEST_NONE;
            sg->icon = text[0] == 'C' ? ICON_NOTEPAD : ICON_MOVE;
            sg->placard = 0;
            sg->px = x; sg->py = y;
            sg->rx = (float)x + 0.5f; sg->ry = (float)y;
        }
}

static SDL_Color sign_color(const Sign* sg) {
    if (sg->placard && sg->dest != DEST_NONE) return deck_art_dest_color(sg->dest);
    return ACCENT;
}

static int placards_w = 0, placards_h = 0;   // the area drawn into, if not the view

static void draw_placards(SDL_Renderer* r) {
    if (signs_station != station_map_current() || signs_owned != homes_owned_here()) build_signs();
    int vw = placards_w ? placards_w : VIEW_WIDTH, vh = placards_h ? placards_h : VIEW_HEIGHT;
    for (int i = 0; i < sign_count; i++) {
        if (!signs[i].placard) continue;
        int sx = signs[i].px * TILE_SCREEN - cam_x, sy = signs[i].py * TILE_SCREEN - cam_y;
        if (sx < -TILE_SCREEN || sx > vw || sy < -TILE_SCREEN || sy > vh) continue;
        // A hologram plate by the door, lit in the colour of what is inside.
        SDL_Rect plate = { sx + 12, sy + 16, 40, 36 };
        SDL_SetRenderDrawColor(r, 2, 12, 14, 235);
        SDL_RenderFillRect(r, &plate);
        skin_panel(r, plate, SKIN_FRAME, 255);
        SDL_Color tint = sign_color(&signs[i]);
        skin_icon(r, signs[i].icon, plate.x + 8, plate.y + 6, 24, tint);
    }
}

// The nearest sign in reach pops up over itself, fading in: which, and since when.
static int sign_shown = -1;
static Uint32 sign_since = 0;
static void draw_sign_reading(SDL_Renderer* r, TTF_Font* font, float px, float py) {
    int best = -1;
    float best_d = SIGN_READ_REACH * SIGN_READ_REACH;
    for (int i = 0; i < sign_count; i++) {
        float dx = signs[i].rx - px, dy = signs[i].ry - py;
        float d = dx * dx + dy * dy;
        if (d <= best_d) { best_d = d; best = i; }
    }
    Uint32 now = SDL_GetTicks();
    if (best != sign_shown) { sign_shown = best; sign_since = now; }
    if (best < 0) return;

    const Sign* sg = &signs[best];
    float t = (float)(now - sign_since) / SIGN_FADE_MS;
    if (t > 1.0f) t = 1.0f;
    int lift = (int)((1.0f - t) * 10.0f);   // rises a little as it appears

    int tw = 0, th = 0;
    TTF_SizeText(font, sg->text, &tw, &th);
    int pad = 14, icon = th, gap = 10;
    int w = icon + gap + tw + pad * 2, h = th + pad * 2 - 4;
    int cx = sg->px * TILE_SCREEN - cam_x + TILE_SCREEN / 2;
    if (!sg->placard) cx += TILE_SCREEN / 2;   // over the middle of a two-tile stand
    int top = sg->py * TILE_SCREEN - cam_y + (sg->placard ? 12 : 0) - h - 10 + lift;
    SDL_Rect box = { cx - w / 2, top, w, h };
    if (box.x < 8) box.x = 8;
    if (box.x + w > VIEW_WIDTH - 8) box.x = VIEW_WIDTH - 8 - w;
    if (box.y < 60) box.y = 60;   // clear of the top bar

    Uint8 a = (Uint8)(255 * t);
    SDL_SetRenderDrawColor(r, 2, 12, 14, (Uint8)(200 * t));
    SDL_RenderFillRect(r, &box);
    skin_panel(r, box, SKIN_FRAME, a);
    SDL_Color tint = sign_color(sg);
    tint.a = a;
    int ty = box.y + (h - th) / 2;
    skin_icon(r, sg->icon, box.x + pad, ty, icon, tint);
    draw_text(r, font, sg->text, box.x + pad + icon + gap, ty, (SDL_Color){ 235, 240, 238, a }, 0);
}

/* A marker over someone's head: '!' when they have work for you, '?' when
   one of your jobs needs them. Pixel glyphs, outlined so they read on any
   floor, bobbing gently. */
static const char* const MARK_OFFER[] = { "#", "#", "#", "#", ".", "#" };
static const char* const MARK_STEP[]  = { "###", "..#", ".##", ".#.", "...", ".#." };

static void draw_marker(SDL_Renderer* r, int sx, int sy, int step) {
    const char* const* glyph = step ? MARK_STEP : MARK_OFFER;
    int w = step ? 3 : 1, h = 6;
    int bob = (int)((SDL_GetTicks() / 400) % 2);
    int ox = 8 - (w + 1) / 2, oy = -24 - bob;         // centred over the head
    SDL_Color c = step ? (SDL_Color){ 120, 230, 120, 255 } : (SDL_Color){ 250, 210, 70, 255 };

    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (glyph[y][x] == '#')
                art_fill(r, sx, sy, ox + x - 1, oy + y - 1, 3, 3, 20, 16, 24, 255);   // outline
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (glyph[y][x] == '#')
                art_fill(r, sx, sy, ox + x, oy + y, 1, 1, c.r, c.g, c.b, 255);
}

/* Over each ore refiner in view: how far along it is while it works, and a
   bobbing check once there is refined ore waiting to be collected. */
static void draw_refiner_marks(SDL_Renderer* r, int x0, int y0, int x1, int y1) {
    int station = station_map_current();
    for (int ty = y0; ty <= y1; ty++)
      for (int tx = x0; tx <= x1; tx++) {
        if (station_map_prop(tx, ty) == PROP_NONE || station_map_prop(tx, ty) == PROP_COVERED) continue;
        int b = station_map_refiner_at(tx, ty);
        if (b < 0) continue;
        int sx = tx * TILE_SCREEN - cam_x, sy = ty * TILE_SCREEN - cam_y;
        if (refine_waiting(station, b) > 0) {
            // On a dark plate, so it reads over whatever stands behind.
            SDL_Rect bar = { sx + 2, sy - TILE_SCREEN / 2 - 8, TILE_SCREEN - 4, 14 };
            SDL_Rect plate = { bar.x - 4, bar.y - 4, bar.w + 8, bar.h + 8 };
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(r, 8, 12, 16, 230);
            SDL_RenderFillRect(r, &plate);
            SDL_SetRenderDrawColor(r, 230, 200, 80, 255);
            SDL_RenderDrawRect(r, &plate);
            skin_bar(r, bar, refine_progress(station, b), (SDL_Color){ 255, 210, 80, 255 });
        } else if (refine_ready(station, b) > 0) {
            int bob = (int)(4.0f * sinf(SDL_GetTicks() / 220.0f));
            int size = TILE_SCREEN * 2 / 3;
            skin_icon(r, ICON_CHECK, sx + (TILE_SCREEN - size) / 2, sy - TILE_SCREEN - 4 + bob, size,
                      (SDL_Color){ 120, 240, 150, 255 });
        }
    }
}

static void draw_job_markers(SDL_Renderer* r, int x0, int y0, int x1, int y1) {
    int station = station_map_current();
    // Night drops: the spot itself.
    int dx[8], dy[8], drops = job_drop_spots(station, dx, dy, 8);
    for (int k = 0; k < drops; k++)
        if (dx[k] >= x0 && dx[k] <= x1 && dy[k] >= y0 && dy[k] <= y1)
            draw_marker(r, dx[k] * TILE_SCREEN - cam_x, dy[k] * TILE_SCREEN - cam_y, 1);
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (p->station != station || !p->alive) continue;
        int step = job_step_with(i) >= 0;
        int story = story_marker(i);   // a written quest's: '!' or '?'
        if (story >= 0) step = step || story;
        else if (!step && job_offered_by(i) < 0) continue;
        float fx, fy;
        Facing facing;
        int moving;
        if (!people_draw_spot(i, &fx, &fy, &facing, &moving)) continue;
        if (fx < x0 || fx > x1 || fy < y0 || fy > y1) continue;
        draw_marker(r, (int)(fx * TILE_SCREEN) - cam_x, (int)(fy * TILE_SCREEN) - cam_y, step);
    }
}

/* The ships on the bay's pads. Yours sit on a lit pad with your name for
   them; the one you fly is brighter still. */
/* Berth b's ship, if one sits there (a big ship's second pad: none), drawn
   with its middle at (cx, cy) on screen. Its pads, in tiles, either way. */
static float ship_tall = 0.0f;   // the last ship drawn, nose to tail, in tiles
static int berth_ship(SDL_Renderer* r, int b, int draw, float cx, float cy, int* x0, int* y0, int* x1, int* y1) {
    BerthShip ship;
    bay_berth(b, &ship);
    if (ship.first != b) return 0;   // the second pad of a big ship: drawn with the first
    // A big ship's two pads count as one.
    int ex0, ey0;
    station_map_berth_rect(b, x0, y0, x1, y1);
    if (ship.span == 2) station_map_berth_rect(b + 1, &ex0, &ey0, x1, y1);
    if (ship.kind == BERTH_EMPTY || !ship.art.path) return 0;
    if (!draw) return 1;
    int w = (*x1 - *x0 + 1) * TILE_SCREEN, h = (*y1 - *y0 + 1) * TILE_SCREEN;
    int fx, fy, toward;
    station_map_berth_front(b, &fx, &fy, &toward);
    SDL_Texture* tex = sprite_load(r, ship.flashy ? sprite_flashy(ship.art.path) : ship.art.path);
    if (!tex) return 0;
    // The art has empty margin round the hull, so let the frame
    // overhang the pad a little; the ship itself stays inside.
    /* Parked nose to the aisle, its length down the pad; on a
       large pad, sideways along it, nose toward the way out. */
    int sideways = station_map_berth_is_large(b);
    float across = sideways ? (float)(h - 24) : (float)(w - 24);
    float along  = sideways ? (float)(w - 24) : (float)(h - 24);
    float fit = 1.4f * across / (float)ship.art.frame_w;
    float deep = 1.2f * along / (float)ship.art.frame_h;
    if (deep < fit) fit = deep;
    float scale = fit < 1.5f * TILE_SCALE ? fit : 1.5f * TILE_SCALE;
    float angle = sideways ? 0.0f : toward < 0 ? 1.5707963f : -1.5707963f;
    if (draw == 2) angle = 0.0f;   // stood up, nose high (first person)
    SDL_Color tint = { 255, 255, 255, 255 };
    sprite_draw_frame(r, tex, ship.art.frame_w, ship.art.frame_h, 0, cx, cy, scale, angle, tint);
    ship_tall = ship.art.frame_h * scale / TILE_SCREEN;
    return 1;
}

static void draw_bay(SDL_Renderer* r) {
    for (int b = 0; b < station_map_berth_count(); b++) {
        int x0, y0, x1, y1;
        if (!berth_ship(r, b, 0, 0, 0, &x0, &y0, &x1, &y1)) continue;
        int sx0 = x0 * TILE_SCREEN - cam_x, sy0 = y0 * TILE_SCREEN - cam_y;
        int w = (x1 - x0 + 1) * TILE_SCREEN, h = (y1 - y0 + 1) * TILE_SCREEN;
        if (sx0 > VIEW_WIDTH || sy0 > VIEW_HEIGHT || sx0 + w < 0 || sy0 + h < 0) continue;
        berth_ship(r, b, 1, sx0 + w / 2.0f, sy0 + h / 2.0f, &x0, &y0, &x1, &y1);
    }
}

int station_draw_berth_ship(SDL_Renderer* r, int berth, int draw, float cx, float cy,
                            int* x0, int* y0, int* x1, int* y1, float* tall) {
    ship_tall = 0.0f;
    int got = berth_ship(r, berth, draw, cx, cy, x0, y0, x1, y1);
    if (tall) *tall = ship_tall;
    return got;
}

/* ---- "+1 Athletics", "+1 level": what just went up, rising off your head ----

   Each waits its turn behind the last, so a skill and the level it brought
   read one after the other rather than on top of each other. */

#define POPUP_MAX      8
#define POPUP_MS       1700
#define POPUP_GAP_MS   600
#define POPUP_FADE_MS  500

typedef struct {
    char   text[40];
    Uint32 start;
    int    level;        // your level, not a skill
} Popup;

static Popup popups[POPUP_MAX];
static int   popup_count = 0;

static void take_popups(Uint32 now) {
    int news;
    while ((news = skills_take_news()) != SKILL_NEWS_NONE) {
        if (popup_count == POPUP_MAX) {
            memmove(&popups[0], &popups[1], sizeof(Popup) * (POPUP_MAX - 1));
            popup_count--;
        }
        Uint32 start = now;
        if (popup_count > 0 && (int)(popups[popup_count - 1].start + POPUP_GAP_MS - start) > 0)
            start = popups[popup_count - 1].start + POPUP_GAP_MS;
        Popup* p = &popups[popup_count++];
        p->start = start;
        p->level = news == SKILL_NEWS_LEVEL;
        if (p->level) snprintf(p->text, sizeof(p->text), "+1 level");
        else          snprintf(p->text, sizeof(p->text), "+1 %s", skill_name((Skill)news));
    }
}

// (px, py) is where you stand, in tiles.
static void draw_popups(SDL_Renderer* r, TTF_Font* font, float px, float py) {
    Uint32 now = SDL_GetTicks();
    take_popups(now);

    int sx = (int)(px * TILE_SCREEN) - cam_x + TILE_SCREEN / 2;
    int sy = (int)(py * TILE_SCREEN) - cam_y;
    for (int i = 0; i < popup_count; ) {
        Popup* p = &popups[i];
        int age = (int)(now - p->start);
        if (age >= POPUP_MS) {
            memmove(&popups[i], &popups[i + 1], sizeof(Popup) * (size_t)(popup_count - i - 1));
            popup_count--;
            continue;
        }
        i++;
        if (age < 0) continue;
        // A level's flourish rises round you, and goes where you go.
        if (p->level)
            vfx_draw_at(r, VFX_LEVEL_UP, (px + 0.5f) * TILE_SCREEN - cam_x, (py + 0.95f) * TILE_SCREEN - cam_y,
                        0.0f, 1.3f, (Uint32)age, (SDL_Color){ 255, 255, 255, 255 });
        int alpha = age > POPUP_MS - POPUP_FADE_MS ? 255 * (POPUP_MS - age) / POPUP_FADE_MS : 255;
        SDL_Color c = p->level ? (SDL_Color){ 255, 215, 90, (Uint8)alpha }
                               : (SDL_Color){ 140, 235, 220, (Uint8)alpha };
        int tw = 0, th = 0;
        TTF_SizeText(font, p->text, &tw, &th);
        int rise = age * 90 / POPUP_MS;
        int x = sx - tw / 2, y = sy - TILE_SCREEN / 2 - th - rise;
        // A dark edge, so it reads over a busy floor.
        draw_text(r, font, p->text, x + 2, y + 2, (SDL_Color){ 0, 0, 0, (Uint8)(alpha * 3 / 4) }, 0);
        draw_text(r, font, p->text, x, y, c, 0);
    }
}

static int player_in_bed = 0;
static int player_charged = 0;   // a heavy blow charged: the sprite shakes, just a little
void station_draw_set_charged(int on) { player_charged = on; }
void station_draw_player_in_bed(int in_bed) { player_in_bed = in_bed; }
int  station_draw_player_in_bed_for(int who) { return *(int*)session_var_for(who, &player_in_bed); }

static const Walker* others_walk;
static const Appearance* others_look;
static const int* others_bed;
static int others_count = 0;
void station_draw_set_others(const Walker* walk, const Appearance* look, const int* in_bed, int n) {
    others_walk = walk; others_look = look; others_bed = in_bed; others_count = n;
}

// The other player, standing on row y or in bed there.
static void draw_others_on_row(SDL_Renderer* r, int y) {
    static const SDL_Color PLAIN = { 255, 255, 255, 255 };
    for (int k = 0; k < others_count; k++) {
        const Walker* w = &others_walk[k];
        float ox, oy;
        walker_position(w, &ox, &oy);
        if ((int)(oy + 0.999f) != y) continue;
        if (others_bed[k] == 2) {   // on a bedroll
            deck_art_sleeper_rough(r, w->x * TILE_SCREEN - cam_x, w->y * TILE_SCREEN - cam_y, &others_look[k]);
        } else if (others_bed[k]) {
            int n = station_map_decor_nudge(w->x, w->y, DECOR_PROP);
            deck_art_sleeper(r, w->x * TILE_SCREEN - cam_x + NUDGE_X(n) * TILE_SCREEN / 4,
                             w->y * TILE_SCREEN - cam_y + NUDGE_Y(n) * TILE_SCREEN / 4, &others_look[k]);
        } else {
            deck_art_character_posed(r, (int)(ox * TILE_SCREEN) - cam_x, (int)(oy * TILE_SCREEN) - cam_y,
                                     &others_look[k], w->facing, w->moving, 977u, PLAIN, 0, 0, 0);
        }
    }
}

void station_draw_world(SDL_Renderer* r, TTF_Font* font, const Walker* player) {
    update_camera(player);

    int x0 = cam_x / TILE_SCREEN - 1, y0 = cam_y / TILE_SCREEN - 1;
    int x1 = (cam_x + VIEW_WIDTH) / TILE_SCREEN + 1;
    int y1 = (cam_y + VIEW_HEIGHT) / TILE_SCREEN + 1;

    // Doors open for whoever is near: the player, anyone about, any foe.
    float px = -1000.0f, py = -1000.0f;   // nobody, far off the map
    if (player) walker_position(player, &px, &py);
    int station = station_map_current();
    deck_art_doors_begin();
    if (player) deck_art_doors_near(px, py);
    for (int k = 0; k < others_count; k++) {   // the other player opens them too
        float ox, oy;
        walker_position(&others_walk[k], &ox, &oy);
        deck_art_doors_near(ox, oy);
    }
    for (int i = 0; i < people_count(); i++) {
        if (people_get(i)->station != station) continue;
        int tx, ty;
        people_tile(i, &tx, &ty);
        deck_art_doors_near((float)tx, (float)ty);
    }
    for (int i = 0; i < foe_count(); i++) {
        float tx, ty;
        Facing facing;
        int down;
        if (foe_draw_spot(i, &tx, &ty, &facing, &down) && !down) deck_art_doors_near(tx, ty);
    }
    deck_art_doors_step(SDL_GetTicks());

    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            deck_art_tile(r, x, y, x * TILE_SCREEN - cam_x, y * TILE_SCREEN - cam_y);

    deck_art_marks(r, x0, y0, x1, y1, cam_x, cam_y);
    draw_placards(r);
    draw_bay(r);

    // People, top row first so anyone lower on screen stands in front. At
    // night those in bed lie on it, drawn a little flatter.
    int player_drawn = 0;
    static const SDL_Color PLAIN = { 255, 255, 255, 255 };

    // One row further down, so tall things standing below the view still
    // reach up into it.
    // From one row up, too: a bed lying at the top of the view is drawn with its head row.
    for (int y = y0 - 1; y <= y1 + 1; y++) {
        deck_art_props_on_row(r, y, x0, x1, cam_x, cam_y);
        for (int i = 0; i < people_count(); i++) {
            const Person* p = people_get(i);
            if (p->station != station) continue;
            int tx, ty;
            people_tile(i, &tx, &ty);
            if (ty != y || tx < x0 || tx > x1) continue;
            float fx, fy;
            Facing facing;
            int moving;
            if (!people_draw_spot(i, &fx, &fy, &facing, &moving)) continue;
            int sx = (int)(fx * TILE_SCREEN) - cam_x, sy = (int)(fy * TILE_SCREEN) - cam_y;
            Appearance look = deck_art_person_appearance(i);
            if (!moving && station_map_kind(tx, ty) == TILE_BED) {
                int n = station_map_decor_nudge(tx, ty, DECOR_PROP);   // in the bed, wherever it is
                deck_art_sleeper(r, sx + NUDGE_X(n) * TILE_SCREEN / 4, sy + NUDGE_Y(n) * TILE_SCREEN / 4, &look);
            }
            else {
                int ex, ey, ew, eh;
                emote_pose(i, &ex, &ey, &ew, &eh);   // a reaction, in a conversation
                deck_art_character_posed(r, sx + ex, sy, &look, facing, moving, (Uint32)i * 211u, PLAIN,
                                         -ey, ew, eh);
            }
        }
        if (station_map_is_ship()) draw_broken_panels(r, y, px, py);
        draw_foes_on_row(r, y);
        draw_others_on_row(r, y);
        if (player && !player_drawn && py <= (float)y) {
            if (player_in_bed == 2) {   // on a camp kit's bedroll
                deck_art_sleeper_rough(r, player->x * TILE_SCREEN - cam_x, player->y * TILE_SCREEN - cam_y, &world.player.look);
            } else if (player_in_bed) {
                // In the bed, wherever it's nudged to, as anyone sleeps.
                int n = station_map_decor_nudge(player->x, player->y, DECOR_PROP);
                deck_art_sleeper(r, player->x * TILE_SCREEN - cam_x + NUDGE_X(n) * TILE_SCREEN / 4,
                                 player->y * TILE_SCREEN - cam_y + NUDGE_Y(n) * TILE_SCREEN / 4, &world.player.look);
            } else {
                int ex, ey, ew, eh;
                emote_pose(EMOTE_YOU, &ex, &ey, &ew, &eh);
                if (player_charged) ex += (SDL_GetTicks() / 45) % 2 ? 2 : -2;   // quivering with it
                deck_art_character_posed(r, (int)(px * TILE_SCREEN) - cam_x + ex, (int)(py * TILE_SCREEN) - cam_y,
                                         &world.player.look, player->facing, player->moving, 0, PLAIN, -ey, ew, eh);
            }
            player_drawn = 1;
        }
        deck_art_door_fronts_on_row(r, y, x0, x1, cam_x, cam_y);
    }


    // The lights go down at night. A cave has none: only what you carry.
    if (station_map_is_cave()) {
        SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
        if (station_map_cave_cursed()) SDL_SetRenderDrawColor(r, 14, 0, 12, 110);
        else                           SDL_SetRenderDrawColor(r, 4, 2, 0, 150);
        SDL_RenderFillRect(r, &all);
        retro_veil(r);
        deck_art_cave_light(r, (int)(px * TILE_SCREEN) - cam_x + TILE_SCREEN / 2,
                            (int)(py * TILE_SCREEN) - cam_y + TILE_SCREEN / 2);
        retro_scene(RETRO_NONE);   // on foot, the filter is for the night (and space)
    } else if (station_map_is_ship() && ship_wear_dark(station_map_current() - STATION_MAP_SHIP)) {
        // A ship under a quarter of her hull: the lights are out, and the alarms go.
        SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
        SDL_SetRenderDrawColor(r, 6, 2, 10, 205);
        SDL_RenderFillRect(r, &all);
        float beat = 0.5f + 0.5f * sinf(SDL_GetTicks() / 1000.0f * 3.6f);
        SDL_SetRenderDrawColor(r, 200, 10, 10, (Uint8)(25 + 60 * beat * beat));
        SDL_RenderFillRect(r, &all);
        retro_veil(r);
        retro_scene(RETRO_DECK_NIGHT);
    } else if (clock_is_night()) {
        SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
        // Night: down to a deep indigo, so the lights are what you see.
        SDL_SetRenderDrawColor(r, 8, 4, 34, 130);   // dark enough to be night, light enough to see by
        SDL_RenderFillRect(r, &all);
        retro_veil(r);
        retro_scene(RETRO_DECK_NIGHT);
    } else {
        retro_scene(RETRO_NONE);   // on foot by day: no filter, only space and the night have it
    }
    deck_art_glows(r, x0, y0, x1, y1, cam_x, cam_y);
    deck_art_air(r, x0, y0, x1, y1, cam_x, cam_y);
    if (station_map_is_ship()) draw_broken_panels(r, -1, px, py);
    // Effects glow: over the dark, not under it.
    vfx_draw(r, VFX_DECK, cam_x / (float)TILE_SCREEN, cam_y / (float)TILE_SCREEN,
             (float)TILE_SCREEN, 0.0f);
    if (!player) return;   // a view of the place, nothing of yours
    draw_popups(r, font, px, py);

    draw_job_markers(r, x0, y0, x1, y1);
    draw_refiner_marks(r, x0, y0, x1, y1);

    // A sign being read, over everything, so nobody stands in front of it.
    draw_sign_reading(r, font, px, py);
}

/* A ship's broken panels (ship_wear.h): scorched, flickering, throwing
   sparks, over the dark so they can be found by it. */
/* `row` >= 0: the panels in that row of wall, drawn with it, so whoever
   stands in front is drawn over them. -1: what goes over everything after
   the dark: the glow that finds them (not round the one you stand at), the
   bar while one is mended, the sparks. */
static void draw_broken_panels(SDL_Renderer* r, int row, float px, float py) {
    int seat = station_map_current() - STATION_MAP_SHIP;
    int xs[SHIP_WEAR_SPOTS], ys[SHIP_WEAR_SPOTS], broken[SHIP_WEAR_SPOTS];
    int n = ship_wear_spots(seat, xs, ys, broken, NULL, SHIP_WEAR_SPOTS);
    Uint32 now = SDL_GetTicks();
    static Uint32 next_spark[SHIP_WEAR_SPOTS];
    /* A panel giving way while you look: a blast and smoke, as a robot goes,
       and the burnt panel once it clears. Only what is seen: coming aboard to
       find one broken already, it is just broken. */
    enum { SEATS = 4, BLAST_MS = 650 };
    static int was_broken[SEATS][SHIP_WEAR_SPOTS];
    static Uint32 looked_at[SEATS], blew_at[SEATS][SHIP_WEAR_SPOTS];
    if (row < 0 && seat >= 0 && seat < SEATS) {
        int fresh = !looked_at[seat] || now - looked_at[seat] > 500;   // not in view just now: nothing to see go
        for (int i = 0; i < n; i++) {
            if (broken[i] && !was_broken[seat][i] && !fresh) {
                blew_at[seat][i] = now | 1;
                vfx_spawn(VFX_DECK, VFX_MECH_EXPLOSION, xs[i] + 0.5f, ys[i] + 0.6f, 0.0f, 0.7f, 0);
                vfx_spawn(VFX_DECK, VFX_DAMAGE_SMOKE, xs[i] + 0.5f, ys[i] + 0.4f, 0.0f, 1.2f, 250);
                vfx_spawn(VFX_DECK, VFX_DAMAGE_SMOKE, xs[i] + 0.3f, ys[i] + 0.2f, 0.0f, 1.0f, 500);
            }
            if (!broken[i]) blew_at[seat][i] = 0;
            was_broken[seat][i] = broken[i];
        }
        looked_at[seat] = now;
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    for (int i = 0; i < n; i++) {
        if (!broken[i] || (row >= 0 && ys[i] != row)) continue;
        if (seat >= 0 && seat < SEATS && blew_at[seat][i] && now - blew_at[seat][i] < BLAST_MS) continue;   // still going up
        int sx = xs[i] * TILE_SCREEN - cam_x, sy = ys[i] * TILE_SCREEN - cam_y;
        // The panel: hanging open, burnt black.
        SDL_Rect panel = { sx + TILE_SCREEN / 5, sy + TILE_SCREEN / 4, TILE_SCREEN * 3 / 5, TILE_SCREEN / 2 };
        if (station_map_kind(xs[i], ys[i]) == TILE_WALL) {
            // In a side wall: a tall narrow hatch on the face toward the deck.
            int floor_right = station_map_kind(xs[i] + 1, ys[i]) == TILE_FLOOR;
            panel = (SDL_Rect){ floor_right ? sx + TILE_SCREEN * 3 / 5 : sx + TILE_SCREEN / 10, sy + TILE_SCREEN / 6,
                                TILE_SCREEN * 3 / 10, TILE_SCREEN * 2 / 3 };
        }
        // A glow round it, flickering, so it can be found in the dark.
        if (row < 0 && fabsf(px - xs[i]) + fabsf(py - ys[i]) > 2.5f) {
            Uint8 a = (Uint8)(40 + (now / 60 + (unsigned)i * 3) % 4 * 18);
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
            for (int g = 3; g >= 1; g--) {
                SDL_Rect halo = { panel.x - g * 6, panel.y - g * 6, panel.w + g * 12, panel.h + g * 12 };
                SDL_SetRenderDrawColor(r, 255, 140, 40, (Uint8)(a / g));
                SDL_RenderFillRect(r, &halo);
            }
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        }
        if (row < 0) goto over;
        SDL_SetRenderDrawColor(r, 20, 16, 14, 235);
        SDL_RenderFillRect(r, &panel);
        SDL_SetRenderDrawColor(r, 90, 80, 70, 255);
        SDL_RenderDrawRect(r, &panel);
        // Live wires behind it, flickering.
        unsigned flick = (now / 70 + (unsigned)i * 7) % 5;
        if (flick < 3) {
            SDL_SetRenderDrawColor(r, 255, 210, 90, (Uint8)(flick == 0 ? 255 : 160));
            for (int k = 0; k < 3; k++) {
                int wx = panel.x + 6 + k * (panel.w - 12) / 2;
                SDL_RenderDrawLine(r, wx, panel.y + 4, wx + ((now / 90 + k) % 3) * 3 - 3, panel.y + panel.h - 4);
            }
        }
        // A red light over it, blinking.
        if ((now / 400 + (unsigned)i) % 2) {
            SDL_Rect lamp = { sx + TILE_SCREEN / 2 - 5, sy + TILE_SCREEN / 4 - 14, 10, 10 };
            SDL_SetRenderDrawColor(r, 255, 40, 30, 255);
            SDL_RenderFillRect(r, &lamp);
        }
        continue;
    over:;
        // Being mended: a bar over it, filling.
        int rx, ry;
        float prog;
        if (station_mode_repairing(&rx, &ry, &prog) && rx == xs[i] && ry == ys[i]) {
            SDL_Rect back = { sx - 8, sy - 30, TILE_SCREEN + 16, 14 };
            SDL_SetRenderDrawColor(r, 0, 0, 0, 220);
            SDL_RenderFillRect(r, &back);
            SDL_Rect bar = { back.x + 2, back.y + 2, (int)((back.w - 4) * (prog > 1 ? 1 : prog)), back.h - 4 };
            SDL_SetRenderDrawColor(r, 120, 230, 140, 255);
            SDL_RenderFillRect(r, &bar);
            SDL_SetRenderDrawColor(r, 220, 230, 240, 255);
            SDL_RenderDrawRect(r, &back);
        }
        // Now and then, a spray of sparks.
        if (SDL_TICKS_PASSED(now, next_spark[i])) {
            next_spark[i] = now + 250 + (Uint32)(rand() % 700);
            vfx_spawn(VFX_DECK, VFX_HIT_SPARK, xs[i] + 0.3f + (rand() % 40) / 100.0f, ys[i] + 0.55f,
                      (float)(rand() % 628) / 100.0f, 0.6f, 0);
        }
    }
}

void station_draw_placards_at(SDL_Renderer* r, int at_x, int at_y, int w, int h) {
    int keep_x = cam_x, keep_y = cam_y;
    cam_x = at_x; cam_y = at_y;
    placards_w = w; placards_h = h;
    draw_placards(r);
    placards_w = placards_h = 0;
    cam_x = keep_x; cam_y = keep_y;
}

void station_draw_fp_overlay(SDL_Renderer* r, TTF_Font* font, float px, float py,
                             int (*project)(float x, float y, float h, float* sx, float* sy)) {
    // What hangs over you, and a sign in reach, round the middle of the view.
    int keep_x = cam_x, keep_y = cam_y;
    cam_x = (int)((px + 0.5f) * TILE_SCREEN) - VIEW_WIDTH / 2;
    cam_y = (int)(py * TILE_SCREEN) - VIEW_HEIGHT / 3;
    draw_popups(r, font, px, py);
    if (signs_station != station_map_current() || signs_owned != homes_owned_here()) build_signs();
    draw_sign_reading(r, font, px, py);
    cam_x = keep_x; cam_y = keep_y;

    // Work to be had, over the heads of those who have it.
    int station = station_map_current();
    float sx, sy;
    int dx[8], dy[8], drops = job_drop_spots(station, dx, dy, 8);
    for (int k = 0; k < drops; k++)
        if (project(dx[k] + 0.5f, dy[k] + 0.5f, 0.6f, &sx, &sy))
            draw_marker(r, (int)sx - TILE_SCREEN / 2, (int)sy + 24, 1);
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (p->station != station || !p->alive) continue;
        int step = job_step_with(i) >= 0;
        int story = story_marker(i);
        if (story >= 0) step = step || story;
        else if (!step && job_offered_by(i) < 0) continue;
        float fx, fy;
        Facing facing;
        int moving;
        if (!people_draw_spot(i, &fx, &fy, &facing, &moving)) continue;
        if (project(fx + 0.5f, fy + 0.5f, 2.0f, &sx, &sy))
            draw_marker(r, (int)sx - TILE_SCREEN / 2, (int)sy + 24, step);
    }
}

static void draw_backing(SDL_Renderer* r, int x, int y, int w, int h) {
    SDL_Rect rect = { x, y, w, h };
    SDL_SetRenderDrawColor(r, 0, 0, 0, 170);
    SDL_RenderFillRect(r, &rect);
}

void station_draw_top_bar(SDL_Renderer* r, TTF_Font* font, const char* location) {
    int pitch = TTF_FontHeight(font);
    // Two lines in a narrow view: the place and time go under the readings.
    draw_backing(r, 0, 24, VIEW_WIDTH, pitch + 32 + (VIEW_WIDTH < UI_NARROW_BELOW ? pitch + 6 : 0));

    // Each reading behind its icon, left to right.
    char hp[32], cr[32], hold[48];
    // In a fight the fight keeps your health; it's written back when it ends.
    const Fighter* you = combat_active() ? combat_fighter(0) : NULL;
    int health_now = you ? you->health : world.player.health;
    int health_max = you ? you->health_max : stat_health_max();
    snprintf(hp, sizeof(hp), "%d/%d", health_now, health_max);
    snprintf(cr, sizeof(cr), "%d cr", credits_get());
    snprintf(hold, sizeof(hold), "%d/%du (%d cr)", cargo_units(), ship_hold_capacity(), cargo_value());
    int x = VIEW_WIDTH < UI_NARROW_BELOW ? STATION_PAD : STATION_COLUMN_X, icon = pitch, gap = 10;
    SDL_Color credit = { 255, 220, 120, 255 };

    skin_icon(r, ICON_HEART, x, 40, icon, (SDL_Color){ 235, 100, 110, 255 });
    x += icon + gap;
    draw_text(r, font, hp, x, 40, WHITE, 0);
    int tw = 0, th = 0;
    TTF_SizeText(font, hp, &tw, &th);
    x += tw + 12;
    float health = health_max > 0 ? (float)health_now / health_max : 0;
    skin_bar(r, (SDL_Rect){ x, 40 + (pitch - 14) / 2, 120, 14 }, health,
             health < 0.3f ? (SDL_Color){ 235, 90, 80, 255 } : (SDL_Color){ 110, 230, 150, 255 });
    x += 120 + 40;

    skin_icon(r, ICON_CREDITS, x, 40, icon, credit);
    x += icon + gap;
    draw_text(r, font, cr, x, 40, credit, 0);
    TTF_SizeText(font, cr, &tw, &th);
    x += tw + 40;

    skin_icon(r, ICON_BAG, x, 40, icon, ACCENT);
    x += icon + gap;
    draw_text(r, font, hold, x, 40, WHITE, 0);
    TTF_SizeText(font, hold, &tw, &th);
    x += tw + 40;

    if (bounty_get() > 0) {
        char warrant[48];
        SDL_Color red = { 220, 90, 90, 255 };
        snprintf(warrant, sizeof(warrant), "WANTED  %d cr", bounty_get());
        skin_icon(r, ICON_POLICE, x, 40, icon, red);
        draw_text(r, font, warrant, x + icon + gap, 40, red, 0);
    }

    char right[160], when[32];
    clock_format(when, sizeof(when));
    snprintf(right, sizeof(right), "%s    %s", location, when);
    TTF_SizeText(font, right, &tw, &th);
    // A narrow view (split screen) has no room beside the readings: a line under them.
    int rx = VIEW_WIDTH < UI_NARROW_BELOW ? VIEW_WIDTH - STATION_PAD - tw : VIEW_WIDTH - STATION_COLUMN_X - tw;
    int ry = VIEW_WIDTH < UI_NARROW_BELOW ? 40 + pitch + 6 : 40;
    draw_text(r, font, right, rx, ry, DIM, 0);
    if (rest_clock_red()) {   // about to drop where you stand (rest.h): the time in red, over its dim self
        int ww = 0, wh = 0;
        TTF_SizeText(font, when, &ww, &wh);
        draw_text(r, font, when, rx + tw - ww, ry, (SDL_Color){ 235, 70, 60, 255 }, 0);
    }
}

void station_draw_prompt(SDL_Renderer* r, TTF_Font* font, const char* text, int y) {
    int tw = 0, th = 0;
    TTF_SizeText(font, text, &tw, &th);
    int x = VIEW_WIDTH / 2 - tw / 2;
    SDL_Rect back = { x - STATION_PAD * 3 / 2, y - STATION_PAD * 3 / 4, tw + STATION_PAD * 3, th + STATION_PAD * 3 / 2 };
    skin_panel(r, back, SKIN_FRAME, 255);
    draw_text(r, font, text, x, y, ACCENT, 0);
}

void station_draw_hint(SDL_Renderer* r, TTF_Font* font, const char* text) {
    draw_text(r, font, text, STATION_COLUMN_X, VIEW_HEIGHT - 60, DIM, 0);
}

void station_draw_dim(SDL_Renderer* r) {
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_SetRenderDrawColor(r, 10, 10, 16, 225);
    SDL_RenderFillRect(r, &all);
    retro_veil(r);   // the words behind a menu go dim with it
}

/* Split screen: one player's view of the deck -- the camera, the lift for a
   conversation, the signs made for their station, their popups, the sign
   they are reading, whether they are in bed (session.h). */
SESSION_STATE(station_draw,
    SESSION_VAR(cam_x) SESSION_VAR(cam_y) SESSION_VAR(cam_held) SESSION_VAR(player_charged)
    SESSION_VAR(lift_target) SESSION_VAR(lift_now)
    SESSION_VAR(signs) SESSION_VAR(sign_count) SESSION_VAR(signs_station) SESSION_VAR(signs_owned)
    SESSION_VAR(popups) SESSION_VAR(popup_count)
    SESSION_VAR(player_in_bed)
    SESSION_VAR(sign_shown) SESSION_VAR(sign_since))
