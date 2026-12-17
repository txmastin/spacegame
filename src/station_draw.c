#include "station_draw.h"
#include "station_map.h"
#include "people.h"
#include "faction.h"
#include "clock.h"
#include "camera.h"
#include "credits.h"
#include "cargo.h"
#include "bounty.h"
#include "ui.h"
#include "foe.h"
#include "combat.h"
#include "skills.h"
#include "world.h"

#include <stdio.h>

static const SDL_Color ACCENT = { 150, 255, 150, 255 };
static const SDL_Color DIM    = { 150, 150, 160, 255 };
static const SDL_Color WHITE  = { 255, 255, 255, 255 };

static int cam_x, cam_y;   // the world pixel at the screen's top left

static void update_camera(const Walker* player) {
    float px, py;
    walker_position(player, &px, &py);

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
}

// Fills a rectangle given in art pixels, relative to a tile's screen corner.
static void art_fill(SDL_Renderer* r, int sx, int sy, int ax, int ay, int aw, int ah,
                     Uint8 red, Uint8 green, Uint8 blue, Uint8 alpha) {
    SDL_Rect rect = { sx + ax * TILE_SCALE, sy + ay * TILE_SCALE,
                      aw * TILE_SCALE, ah * TILE_SCALE };
    SDL_SetRenderDrawColor(r, red, green, blue, alpha);
    SDL_RenderFillRect(r, &rect);
}

static void draw_floor(SDL_Renderer* r, int x, int y, int sx, int sy) {
    // Indoors is a shade warmer than the open decks.
    int indoors = station_map_building_at(x, y) >= 0;
    Uint8 shade = ((x + y) & 1) ? 3 : 0;
    if (indoors)
        art_fill(r, sx, sy, 0, 0, 16, 16, 52 + shade, 48 + shade, 50 + shade, 255);
    else
        art_fill(r, sx, sy, 0, 0, 16, 16, 40 + shade, 44 + shade, 54 + shade, 255);
    art_fill(r, sx, sy, 0, 0, 16, 1, 34, 37, 46, 255);   // panel seams
    art_fill(r, sx, sy, 0, 0, 1, 16, 34, 37, 46, 255);
}

// Furniture runs together with neighbors of the same kind, so a three-tile
// counter reads as one piece rather than three boxes.
static int joins(int x, int y, int nx, int ny) {
    return station_map_kind(nx, ny) == station_map_kind(x, y) &&
           station_map_dest(nx, ny) == station_map_dest(x, y);
}

static void draw_block(SDL_Renderer* r, int x, int y, int sx, int sy, int inset,
                       SDL_Color body, SDL_Color top) {
    int l  = joins(x, y, x - 1, y) ? 0 : inset;
    int rt = joins(x, y, x + 1, y) ? 0 : inset;
    int t  = joins(x, y, x, y - 1) ? 0 : inset;
    int b  = joins(x, y, x, y + 1) ? 0 : inset;
    int w = 16 - l - rt, h = 16 - t - b;

    art_fill(r, sx, sy, l, t + 2, w, h - 2 > 0 ? h - 2 : 0, 0, 0, 0, 70);   // drop shadow
    art_fill(r, sx, sy, l, t, w, h - 2, body.r, body.g, body.b, 255);
    if (t > 0) art_fill(r, sx, sy, l, t, w, 3, top.r, top.g, top.b, 255);
}

static SDL_Color counter_color(StationDest dest) {
    switch (dest) {
        case DEST_MISSIONS:  return (SDL_Color){  70, 105, 150, 255 };
        case DEST_SHIPYARD:  return (SDL_Color){ 140, 100,  60, 255 };
        case DEST_OUTFITTER: return (SDL_Color){ 115, 118, 130, 255 };
        case DEST_TRADER:    return (SDL_Color){ 150, 125,  55, 255 };
        case DEST_LOUNGE:    return (SDL_Color){ 105,  68,  48, 255 };
        case DEST_HANGAR:    return (SDL_Color){  55, 130, 105, 255 };
        case DEST_TRAM:      return (SDL_Color){ 160,  70,  70, 255 };
        case DEST_SHUTTLE:   return (SDL_Color){ 120,  80, 150, 255 };
        case DEST_ARMORY:    return (SDL_Color){ 130,  60,  55, 255 };
        default:             return (SDL_Color){ 100, 100, 100, 255 };
    }
}

static SDL_Color lighten(SDL_Color c, int amount) {
    SDL_Color out = c;
    out.r = (Uint8)(c.r + amount > 255 ? 255 : c.r + amount);
    out.g = (Uint8)(c.g + amount > 255 ? 255 : c.g + amount);
    out.b = (Uint8)(c.b + amount > 255 ? 255 : c.b + amount);
    return out;
}

static void draw_tile(SDL_Renderer* r, int x, int y, int sx, int sy) {
    switch (station_map_kind(x, y)) {
        case TILE_VOID:
            return;

        case TILE_WALL:
            // Edges only where the wall ends, so a long wall reads as one.
            art_fill(r, sx, sy, 0, 0, 16, 16, 78, 84, 100, 255);
            if (station_map_kind(x, y - 1) != TILE_WALL)
                art_fill(r, sx, sy, 0, 0, 16, 2, 110, 118, 138, 255);
            if (station_map_kind(x, y + 1) != TILE_WALL)
                art_fill(r, sx, sy, 0, 14, 16, 2, 52, 56, 68, 255);
            return;

        case TILE_DOOR:
            draw_floor(r, x, y, sx, sy);
            art_fill(r, sx, sy, 0, 7, 16, 2, 150, 120, 40, 255);   // threshold
            return;

        case TILE_COUNTER: {
            draw_floor(r, x, y, sx, sy);
            SDL_Color c = counter_color(station_map_dest(x, y));
            draw_block(r, x, y, sx, sy, 1, c, lighten(c, 40));
            return;
        }

        case TILE_CRATE: {
            draw_floor(r, x, y, sx, sy);
            SDL_Color c = { 135, 100, 52, 255 };
            draw_block(r, x, y, sx, sy, 2, c, lighten(c, 30));
            return;
        }

        case TILE_TABLE: {
            draw_floor(r, x, y, sx, sy);
            SDL_Color c = { 95, 64, 46, 255 };
            draw_block(r, x, y, sx, sy, 2, c, lighten(c, 30));
            return;
        }

        case TILE_BED:
            draw_floor(r, x, y, sx, sy);
            art_fill(r, sx, sy, 2, 1, 12, 14, 70, 60, 90, 255);     // frame
            art_fill(r, sx, sy, 3, 2, 10, 4, 210, 210, 220, 255);   // pillow
            art_fill(r, sx, sy, 3, 7, 10, 7, 90, 110, 150, 255);    // blanket
            return;

        case TILE_BOARD: {
            // A corkboard on legs, pinned with contracts. Two tiles wide;
            // each draws its half.
            draw_floor(r, x, y, sx, sy);
            int left = station_map_kind(x - 1, y) != TILE_BOARD;
            int right = station_map_kind(x + 1, y) != TILE_BOARD;
            art_fill(r, sx, sy, left ? 2 : 0, 12, right ? (left ? 12 : 14) : (left ? 14 : 16), 2, 0, 0, 0, 90);
            if (left)  art_fill(r, sx, sy, 3, 9, 2, 5, 70, 55, 40, 255);    // leg
            if (right) art_fill(r, sx, sy, 11, 9, 2, 5, 70, 55, 40, 255);
            art_fill(r, sx, sy, left ? 1 : 0, 1, 16 - (left ? 1 : 0) - (right ? 1 : 0), 9, 90, 64, 42, 255);   // frame
            art_fill(r, sx, sy, left ? 2 : 0, 2, 16 - (left ? 2 : 0) - (right ? 2 : 0), 7, 168, 128, 84, 255); // cork
            // Notices, a different scatter on each half.
            const int px[2][3] = { { 4, 9, 6 }, { 2, 7, 11 } };
            const int py[2][3] = { { 3, 3, 6 }, { 4, 3, 5 } };
            for (int k = 0; k < 3; k++)
                art_fill(r, sx, sy, px[left ? 0 : 1][k], py[left ? 0 : 1][k], 3, 3,
                         k == 2 ? 240 : 228, k == 2 ? 220 : 228, k == 2 ? 150 : 218, 255);
            art_fill(r, sx, sy, px[left ? 0 : 1][0] + 1, py[left ? 0 : 1][0], 1, 1, 200, 50, 50, 255);   // pin
            return;
        }

        case TILE_PLANTER:
            draw_floor(r, x, y, sx, sy);
            art_fill(r, sx, sy, 3, 8, 10, 6, 90, 70, 60, 255);      // pot
            art_fill(r, sx, sy, 2, 2, 12, 7, 60, 130, 70, 255);     // leaves
            art_fill(r, sx, sy, 5, 1, 6, 3, 80, 160, 90, 255);
            return;

        case TILE_FLOOR:
        default:
            draw_floor(r, x, y, sx, sy);
            return;
    }
}

// A block person standing on the tile at (sx, sy).
static void draw_person(SDL_Renderer* r, int sx, int sy, Facing facing,
                        SDL_Color body, int bob) {
    sy -= bob * TILE_SCALE;

    art_fill(r, sx, sy, 3, 13 + bob, 10, 2, 0, 0, 0, 90);              // shadow
    art_fill(r, sx, sy, 4, 7, 8, 7, body.r, body.g, body.b, 255);      // torso
    art_fill(r, sx, sy, 5, 1, 6, 6, 222, 184, 146, 255);               // head

    switch (facing) {
        case FACE_DOWN:
            art_fill(r, sx, sy, 5, 1, 6, 2, 50, 36, 30, 255);          // hair
            art_fill(r, sx, sy, 6, 4, 1, 1, 20, 20, 30, 255);
            art_fill(r, sx, sy, 9, 4, 1, 1, 20, 20, 30, 255);
            break;
        case FACE_UP:
            art_fill(r, sx, sy, 5, 1, 6, 5, 50, 36, 30, 255);
            break;
        case FACE_LEFT:
            art_fill(r, sx, sy, 7, 1, 4, 4, 50, 36, 30, 255);
            art_fill(r, sx, sy, 5, 4, 1, 1, 20, 20, 30, 255);
            break;
        case FACE_RIGHT:
            art_fill(r, sx, sy, 5, 1, 4, 4, 50, 36, 30, 255);
            art_fill(r, sx, sy, 10, 4, 1, 1, 20, 20, 30, 255);
            break;
    }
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
    int f = combat_fighter_of_foe(i);
    if (f >= 0) {
        const Fighter* fi = combat_fighter(f);
        float t = fi->step > 1.0f ? 1.0f : fi->step;
        *tx = fi->from_x + (fi->x - fi->from_x) * t;
        *ty = fi->from_y + (fi->y - fi->from_y) * t;
        *facing = fi->facing;
        *down = fi->down != DOWN_NOT;
        return 1;
    }
    if (!foe->alive || foe->station != station_map_current()) return 0;
    *tx = foe->x; *ty = foe->y;
    *facing = foe->facing;
    *down = 0;
    return 1;
}

static void draw_foes_on_row(SDL_Renderer* r, int row) {
    for (int i = 0; i < foe_count(); i++) {
        float tx, ty;
        Facing facing;
        int down;
        if (!foe_draw_spot(i, &tx, &ty, &facing, &down)) continue;
        if ((int)(ty + 0.5f) != row) continue;
        const FoeDef* d = foe_def((FoeKind)foe_get(i)->kind);
        SDL_Color body = { d->r, d->g, d->b, 255 };
        int sx = (int)(tx * TILE_SCREEN) - cam_x, sy = (int)(ty * TILE_SCREEN) - cam_y;
        if (down) {
            // Fallen: flat on the deck.
            art_fill(r, sx, sy, 2, 10, 12, 4, body.r / 2, body.g / 2, body.b / 2, 255);
            continue;
        }
        if (d->small) draw_critter(r, sx, sy, facing, body);
        else          draw_person(r, sx, sy, facing, body, 0);
    }
}

// Clothes by allegiance, so a district's colors show in its crowd.
static SDL_Color faction_color(int faction) {
    switch (faction) {
        case FACTION_MERCENARY_GUILD:  return (SDL_Color){ 150,  70,  60, 255 };
        case FACTION_PSIONIC_ORDER:    return (SDL_Color){ 140,  90, 170, 255 };
        case FACTION_BLACK_MARKET:     return (SDL_Color){  50,  50,  60, 255 };
        case FACTION_HELION:           return (SDL_Color){ 210, 210, 220, 255 };
        case FACTION_PORT_DEVELOPMENT: return (SDL_Color){ 200, 150,  50, 255 };
        case FACTION_PORT_AUTHORITY:   return (SDL_Color){  60,  80, 150, 255 };
        case FACTION_PIRATES:          return (SDL_Color){ 110, 120,  60, 255 };
        case FACTION_GOVERNOR:         return (SDL_Color){ 170, 140,  90, 255 };
        default:                       return (SDL_Color){ 110, 120, 110, 255 };
    }
}

// Shop names hang on the wall beside the door, facing the plaza.
static void draw_signs(SDL_Renderer* r, TTF_Font* font) {
    int th = TTF_FontHeight(font);
    for (int b = 0; b < station_map_building_count(); b++) {
        const Building* bd = station_map_building(b);
        const char* text = NULL;
        if (bd->kind == BUILDING_SHOP)          text = station_dest_name(bd->dest);
        else if (bd->kind == BUILDING_FOR_SALE) text = "For Sale";
        if (!text) continue;

        // On the wall beside a door in a top or bottom wall; over a door in
        // a side wall.
        int sx, sy;
        if (bd->door_dy) {
            sx = (bd->door_x + 1) * TILE_SCREEN - cam_x + 8;
            sy = bd->door_y * TILE_SCREEN - cam_y + (TILE_SCREEN - th) / 2;
        } else {
            int tw = 0, h = 0;
            TTF_SizeText(font, text, &tw, &h);
            sx = bd->door_x * TILE_SCREEN - cam_x + TILE_SCREEN / 2 - (bd->door_dx > 0 ? 0 : tw);
            sy = (bd->door_y - 1) * TILE_SCREEN - cam_y + (TILE_SCREEN - th) / 2;
        }
        if (sx < -400 || sx > VIEW_WIDTH || sy < -TILE_SCREEN || sy > VIEW_HEIGHT) continue;
        draw_text(r, font, text, sx, sy, (SDL_Color){ 230, 225, 200, 255 }, 0);
    }

    // The tram stops stand in the open, so they carry their own sign.
    for (int y = 0; y < station_map_height(); y++)
        for (int x = 0; x < station_map_width(); x++)
            if (station_map_kind(x, y) == TILE_BOARD && station_map_kind(x - 1, y) != TILE_BOARD) {
                int sx = x * TILE_SCREEN - cam_x;
                int sy = y * TILE_SCREEN - cam_y - th - 6;
                if (sx < -400 || sx > VIEW_WIDTH || sy < -th || sy > VIEW_HEIGHT) continue;
                draw_text(r, font, "Contracts", sx + 4, sy, (SDL_Color){ 230, 225, 200, 255 }, 0);
            } else if (station_map_dest(x, y) == DEST_TRAM && station_map_dest(x - 1, y) != DEST_TRAM) {
                int sx = x * TILE_SCREEN - cam_x;
                int sy = y * TILE_SCREEN - cam_y - th - 6;
                if (sx < -400 || sx > VIEW_WIDTH || sy < -th || sy > VIEW_HEIGHT) continue;
                draw_text(r, font, "Tram", sx + 30, sy, (SDL_Color){ 230, 225, 200, 255 }, 0);
            }
}

void station_draw_world(SDL_Renderer* r, TTF_Font* font, const Walker* player) {
    update_camera(player);

    int x0 = cam_x / TILE_SCREEN - 1, y0 = cam_y / TILE_SCREEN - 1;
    int x1 = (cam_x + VIEW_WIDTH) / TILE_SCREEN + 1;
    int y1 = (cam_y + VIEW_HEIGHT) / TILE_SCREEN + 1;

    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            draw_tile(r, x, y, x * TILE_SCREEN - cam_x, y * TILE_SCREEN - cam_y);

    draw_signs(r, font);

    // People, top row first so anyone lower on screen stands in front. At
    // night those in bed lie on it, drawn a little flatter.
    float px, py;
    walker_position(player, &px, &py);
    int player_drawn = 0;
    int bob = (player->moving && player->progress > 0.25f && player->progress < 0.75f);
    int station = station_map_current();

    for (int y = y0; y <= y1; y++) {
        for (int i = 0; i < people_count(); i++) {
            const Person* p = people_get(i);
            if (p->station != station) continue;
            int tx, ty;
            people_tile(i, &tx, &ty);
            if (ty != y || tx < x0 || tx > x1) continue;
            int sx = tx * TILE_SCREEN - cam_x, sy = ty * TILE_SCREEN - cam_y;
            if (station_map_kind(tx, ty) == TILE_BED)
                art_fill(r, sx, sy, 5, 2, 6, 5, 222, 184, 146, 255);   // asleep
            else
                draw_person(r, sx, sy, FACE_DOWN, faction_color(p->faction), 0);
        }
        draw_foes_on_row(r, y);
        if (!player_drawn && py <= (float)y) {
            SDL_Color suit = { 80, 160, 240, 255 };
            draw_person(r, (int)(px * TILE_SCREEN) - cam_x, (int)(py * TILE_SCREEN) - cam_y,
                        player->facing, suit, bob);
            player_drawn = 1;
        }
    }

    // The lights go down at night.
    if (clock_is_night()) {
        SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
        SDL_SetRenderDrawColor(r, 0, 0, 30, 110);
        SDL_RenderFillRect(r, &all);
    }
}

static void draw_backing(SDL_Renderer* r, int x, int y, int w, int h) {
    SDL_Rect rect = { x, y, w, h };
    SDL_SetRenderDrawColor(r, 0, 0, 0, 170);
    SDL_RenderFillRect(r, &rect);
}

void station_draw_top_bar(SDL_Renderer* r, TTF_Font* font, const char* location) {
    int pitch = TTF_FontHeight(font);
    draw_backing(r, 0, 24, VIEW_WIDTH, pitch + 32);

    char status[96];
    snprintf(status, sizeof(status), "HP %d/%d    %d cr    HOLD %du (%d cr)",
             world.player.health, stat_health_max(),
             credits_get(), cargo_units(), cargo_value());
    draw_text(r, font, status, STATION_COLUMN_X, 40, WHITE, 0);

    if (bounty_get() > 0) {
        char warrant[48];
        SDL_Color red = { 220, 90, 90, 255 };
        snprintf(warrant, sizeof(warrant), "WANTED  %d cr", bounty_get());
        draw_text(r, font, warrant, STATION_COLUMN_X + 560, 40, red, 0);
    }

    char right[160], when[32];
    clock_format(when, sizeof(when));
    snprintf(right, sizeof(right), "%s    %s", location, when);
    int tw = 0, th = 0;
    TTF_SizeText(font, right, &tw, &th);
    draw_text(r, font, right, VIEW_WIDTH - STATION_COLUMN_X - tw, 40, DIM, 0);
}

void station_draw_prompt(SDL_Renderer* r, TTF_Font* font, const char* text, int y) {
    int tw = 0, th = 0;
    TTF_SizeText(font, text, &tw, &th);
    int x = VIEW_WIDTH / 2 - tw / 2;
    draw_backing(r, x - STATION_PAD, y - STATION_PAD / 2, tw + STATION_PAD * 2, th + STATION_PAD);
    draw_text(r, font, text, x, y, ACCENT, 0);
}

void station_draw_hint(SDL_Renderer* r, TTF_Font* font, const char* text) {
    draw_text(r, font, text, STATION_COLUMN_X, VIEW_HEIGHT - 60, DIM, 0);
}

void station_draw_dim(SDL_Renderer* r) {
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_SetRenderDrawColor(r, 10, 10, 16, 225);
    SDL_RenderFillRect(r, &all);
}
