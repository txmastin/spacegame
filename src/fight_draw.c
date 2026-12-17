#include "fight_draw.h"
#include "station_draw.h"
#include "station_map.h"
#include "combat.h"
#include "foe.h"
#include "camera.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define GRID_RADIUS 11

static void tile_rect(int x, int y, SDL_Rect* out) {
    int sx, sy;
    station_draw_tile_to_screen((float)x, (float)y, &sx, &sy);
    out->x = sx; out->y = sy; out->w = TILE_SCREEN; out->h = TILE_SCREEN;
}

static void fill_tile(SDL_Renderer* r, int x, int y, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 a) {
    SDL_Rect rect;
    tile_rect(x, y, &rect);
    SDL_SetRenderDrawColor(r, cr, cg, cb, a);
    SDL_RenderFillRect(r, &rect);
}

static void outline_tile(SDL_Renderer* r, int x, int y, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 a, int inset) {
    SDL_Rect rect;
    tile_rect(x, y, &rect);
    SDL_SetRenderDrawColor(r, cr, cg, cb, a);
    for (int i = 0; i < 3; i++) {
        SDL_Rect edge = { rect.x + inset + i, rect.y + inset + i,
                          rect.w - 2 * (inset + i), rect.h - 2 * (inset + i) };
        SDL_RenderDrawRect(r, &edge);
    }
}

// The grid, in place on the deck around you.
static void draw_grid(SDL_Renderer* r, const Fighter* you) {
    SDL_SetRenderDrawColor(r, 200, 220, 255, 34);
    for (int y = you->y - GRID_RADIUS; y <= you->y + GRID_RADIUS; y++)
        for (int x = you->x - GRID_RADIUS; x <= you->x + GRID_RADIUS; x++) {
            if (!station_map_passable(x, y)) continue;
            SDL_Rect rect;
            tile_rect(x, y, &rect);
            SDL_RenderDrawRect(r, &rect);
        }
}

static void tile_center(int x, int y, int* cx, int* cy) {
    station_draw_tile_to_screen((float)x, (float)y, cx, cy);
    *cx += TILE_SCREEN / 2;
    *cy += TILE_SCREEN / 2;
}

static void thick_line(SDL_Renderer* r, int x0, int y0, int x1, int y1, int width) {
    for (int o = -width / 2; o <= width / 2; o++) {
        if (abs(x1 - x0) > abs(y1 - y0)) SDL_RenderDrawLine(r, x0, y0 + o, x1, y1 + o);
        else                             SDL_RenderDrawLine(r, x0 + o, y0, x1 + o, y1);
    }
}

static void draw_arrow(SDL_Renderer* r, const int px[], const int py[], int n);

// The way there, as an arrow along the deck.
static void draw_path(SDL_Renderer* r, int cursor_x, int cursor_y) {
    int px[COMBAT_PATH_MAX], py[COMBAT_PATH_MAX];
    int n = combat_path_to(cursor_x, cursor_y, px, py, COMBAT_PATH_MAX);
    draw_arrow(r, px, py, n);
}

static void draw_arrow(SDL_Renderer* r, const int px[], const int py[], int n) {
    const Fighter* you = combat_fighter(0);
    if (n <= 0) return;

    SDL_SetRenderDrawColor(r, 140, 255, 150, 220);
    int lx, ly;
    tile_center(you->x, you->y, &lx, &ly);
    for (int i = 0; i < n; i++) {
        int cx, cy;
        tile_center(px[i], py[i], &cx, &cy);
        thick_line(r, lx, ly, cx, cy, 6);
        lx = cx; ly = cy;
    }
    // The head, pointing the way the last step went.
    int fx = n >= 2 ? px[n - 2] : you->x, fy = n >= 2 ? py[n - 2] : you->y;
    int dx = px[n - 1] - fx, dy = py[n - 1] - fy;
    int s = TILE_SCREEN / 4;
    for (int i = 0; i < s; i++) {
        int bx = lx - dx * i, by = ly - dy * i;
        SDL_RenderDrawLine(r, bx - dy * (s - i), by - dx * (s - i), bx + dy * (s - i), by + dx * (s - i));
    }
}

static void bar(SDL_Renderer* r, int x, int y, int w, int h, float ratio,
                SDL_Color fg, SDL_Color bg) {
    if (ratio < 0) ratio = 0;
    if (ratio > 1) ratio = 1;
    SDL_Rect back = { x, y, w, h };
    SDL_SetRenderDrawColor(r, bg.r, bg.g, bg.b, bg.a);
    SDL_RenderFillRect(r, &back);
    SDL_Rect front = { x, y, (int)(w * ratio), h };
    SDL_SetRenderDrawColor(r, fg.r, fg.g, fg.b, fg.a);
    SDL_RenderFillRect(r, &front);
}

static void draw_fighter_bars(SDL_Renderer* r, const Fighter* f, int is_you) {
    float t = f->step > 1.0f ? 1.0f : f->step;
    float tx = f->from_x + (f->x - f->from_x) * t, ty = f->from_y + (f->y - f->from_y) * t;
    int sx, sy;
    station_draw_tile_to_screen(tx, ty, &sx, &sy);

    SDL_Color back = { 20, 20, 24, 200 };
    SDL_Color health = is_you ? (SDL_Color){ 110, 220, 120, 255 } : (SDL_Color){ 230, 80, 70, 255 };
    // Over the head: people stand two tiles tall, vermin one.
    int tall = f->foe < 0 || !foe_def((FoeKind)foe_get(f->foe)->kind)->small;
    int top = tall ? sy - TILE_SCREEN : sy;
    bar(r, sx + 6, top - 14, TILE_SCREEN - 12, 7, (float)f->health / f->health_max, health, back);

    // The turn timer under the feet; full and glowing when it is your move.
    SDL_Color timer = { 240, 200, 90, 255 };
    if (f->state == FIGHTER_READY) {
        Uint8 pulse = (Uint8)(180 + 75 * sinf(SDL_GetTicks() / 120.0f));
        timer = (SDL_Color){ pulse, 255, pulse, 255 };
    } else if (f->state != FIGHTER_FILLING) {
        timer = (SDL_Color){ 120, 120, 130, 255 };
    }
    float fill = f->state == FIGHTER_FILLING ? f->timer : f->state == FIGHTER_READY ? 1.0f : 0.0f;
    bar(r, sx + 6, sy + TILE_SCREEN + 2, TILE_SCREEN - 12, 5, fill, timer, back);
}

static void draw_effects(SDL_Renderer* r, TTF_Font* font) {
    for (int i = 0; i < combat_effect_count(); i++) {
        const Effect* e = combat_effect(i);
        float k = 1.0f - e->age / e->life;
        Uint8 alpha = (Uint8)(255 * k);
        int x0, y0, x1, y1;
        switch (e->kind) {
            case FX_SHOT:
                tile_center((int)e->x0, (int)e->y0, &x0, &y0);
                tile_center((int)e->x1, (int)e->y1, &x1, &y1);
                SDL_SetRenderDrawColor(r, e->r, e->g, e->b, alpha);
                thick_line(r, x0, y0, x1, y1, 4);
                break;
            case FX_SLASH: {
                // A white flash over the tiles struck; a sweep covers its reach.
                int reach = (int)e->x1;
                int cx = (int)e->x0, cy = (int)e->y0;
                for (int y = cy - reach; y <= cy + reach; y++)
                    for (int x = cx - reach; x <= cx + reach; x++) {
                        if (abs(x - cx) + abs(y - cy) > reach) continue;
                        if (reach > 0 && x == cx && y == cy) continue;
                        if (!station_map_passable(x, y)) continue;
                        fill_tile(r, x, y, e->r, e->g, e->b, (Uint8)(120 * k));
                    }
                break;
            }
            case FX_TEXT: {
                tile_center((int)e->x0, (int)e->y0, &x0, &y0);
                int tw = 0, th = 0;
                TTF_SizeText(font, e->text, &tw, &th);
                int rise = (int)(e->age * 50);
                SDL_Color c = { e->r, e->g, e->b, 255 };
                draw_text(r, font, e->text, x0 - tw / 2, y0 - TILE_SCREEN - th - rise, c, 0);
                break;
            }
        }
    }
}

void fight_draw_overlay(SDL_Renderer* r, TTF_Font* font, FightView view,
                        int cursor_x, int cursor_y, int target) {
    const Fighter* you = combat_fighter(0);
    if (!you) return;

    draw_grid(r, you);

    if (view == FIGHT_VIEW_MOVE) {
        for (int y = you->y - GRID_RADIUS; y <= you->y + GRID_RADIUS; y++)
            for (int x = you->x - GRID_RADIUS; x <= you->x + GRID_RADIUS; x++)
                if (combat_can_reach(x, y)) fill_tile(r, x, y, 90, 220, 110, 40);
        int ok = combat_can_reach(cursor_x, cursor_y);
        if (ok) draw_path(r, cursor_x, cursor_y);
        outline_tile(r, cursor_x, cursor_y, ok ? 120 : 240, ok ? 255 : 80, ok ? 140 : 70, 255, 0);
    }

    if (view == FIGHT_VIEW_ATTACK || view == FIGHT_VIEW_MENU) {
        // Your reach, faintly, so you can see what you could hit from here.
        for (int y = you->y - GRID_RADIUS; y <= you->y + GRID_RADIUS; y++)
            for (int x = you->x - GRID_RADIUS; x <= you->x + GRID_RADIUS; x++)
                if (station_map_passable(x, y) && combat_in_reach(x, y)) fill_tile(r, x, y, 240, 90, 80, view == FIGHT_VIEW_ATTACK ? 45 : 18);
    }
    if (view == FIGHT_VIEW_ATTACK) {
        int targets[COMBATANT_MAX];
        int n = combat_targets(targets, COMBATANT_MAX);
        int sweep = weapon_def(you->weapon)->shape == ATTACK_SWEEP;
        for (int i = 0; i < n; i++) {
            const Fighter* t = combat_fighter(targets[i]);
            int chosen = sweep || targets[i] == target;
            outline_tile(r, t->x, t->y, 255, chosen ? 90 : 160, chosen ? 70 : 150, 255, chosen ? 0 : 6);
        }
        // The walk in, if the chosen one is out of reach.
        if (target >= 0) {
            int px[COMBAT_PATH_MAX], py[COMBAT_PATH_MAX];
            draw_arrow(r, px, py, combat_attack_path(target, px, py, COMBAT_PATH_MAX));
        }
    }

    for (int i = 0; i < combat_fighter_count(); i++) {
        const Fighter* f = combat_fighter(i);
        if (f->down == DOWN_NOT) draw_fighter_bars(r, f, i == 0);
    }
    draw_effects(r, font);
}

void fight_draw_menu(SDL_Renderer* r, TTF_Font* font, const char* const labels[],
                     const int enabled[], int count, int selected, const char* status) {
    const int pad = 18, gap = 14;
    int widths[8], total = 0, th = TTF_FontHeight(font);
    for (int i = 0; i < count && i < 8; i++) {
        int tw = 0, h = 0;
        TTF_SizeText(font, labels[i], &tw, &h);
        widths[i] = tw + pad * 2;
        total += widths[i] + (i ? gap : 0);
    }

    int y = VIEW_HEIGHT - 150;
    if (status && status[0]) {
        int tw = 0, h = 0;
        TTF_SizeText(font, status, &tw, &h);
        SDL_Rect back = { VIEW_WIDTH / 2 - tw / 2 - pad, y - th - 30, tw + pad * 2, th + 16 };
        SDL_SetRenderDrawColor(r, 0, 0, 0, 170);
        SDL_RenderFillRect(r, &back);
        draw_text(r, font, status, VIEW_WIDTH / 2 - tw / 2, y - th - 22, (SDL_Color){ 230, 230, 235, 255 }, 0);
    }
    if (count <= 0) return;

    int x = VIEW_WIDTH / 2 - total / 2;
    for (int i = 0; i < count && i < 8; i++) {
        SDL_Rect box = { x, y, widths[i], th + 20 };
        int on = i == selected;
        SDL_SetRenderDrawColor(r, on ? 40 : 0, on ? 70 : 0, on ? 45 : 0, 200);
        SDL_RenderFillRect(r, &box);
        SDL_SetRenderDrawColor(r, on ? 150 : 80, on ? 255 : 90, on ? 150 : 90, 255);
        SDL_RenderDrawRect(r, &box);
        SDL_Color c = !enabled[i] ? (SDL_Color){ 90, 90, 100, 255 }
                    : on ? (SDL_Color){ 150, 255, 150, 255 } : (SDL_Color){ 220, 220, 225, 255 };
        draw_text(r, font, labels[i], x + pad, y + 10, c, 0);
        x += widths[i] + gap;
    }
}
