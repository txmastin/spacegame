#include "fight_draw.h"
#include "tap.h"
#include "station_draw.h"
#include "station_map.h"
#include "combat.h"
#include "foe.h"
#include "camera.h"
#include "ui.h"
#include "skin.h"
#include "vfx.h"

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

static int cast_ability = 0;
void fight_draw_set_ability(int ability) { cast_ability = ability; }
static int tech_shown = 0;
void fight_draw_set_technique(int tech) { tech_shown = tech; }

/* ---- effects played once for what happened ---- */

// Where a blow lands on someone standing on tile (x, y): about chest high.
#define BODY_Y 0.35f
// The pack's art is drawn finer than the deck's; this brings it up to the people in it.
#define FX_SIZE 1.5f

static float frand_signed(void) { return (rand() % 1001) / 500.0f - 1.0f; }

// The swing of a close weapon, played over the one it was aimed at.
static Vfx swing_of(Weapon w) {
    switch (w) {
        case WEAPON_KNIFE: case WEAPON_SAINT_OF_KNIVES:
        case WEAPON_COMBAT_KNIFE: case WEAPON_VIBRO_KNIFE: return VFX_DAGGER_SLASH;
        case WEAPON_WRENCH: case WEAPON_STUN_BATON: case WEAPON_SHOCK_MAUL:
        case WEAPON_PIPE: case WEAPON_BREACHING_MAUL:
        case WEAPON_SERVO_ARMS: case WEAPON_HYDRAULIC_CLAMP: return VFX_HAMMER;
        case WEAPON_CLAWS: return VFX_CLAW;
        case WEAPON_SABRE: case WEAPON_DUELING_SABRE:
        case WEAPON_MACHETE: case WEAPON_MONO_EDGE: return VFX_QUICK_SLASH;
        default: return VFX_PUNCH;                     // fists, brushes
    }
}

// What a round does where it lands.
static Vfx impact_of(Weapon w) {
    switch (w) {
        case WEAPON_LASER_PISTOL: case WEAPON_LANTERN_PISTOL:
        case WEAPON_HELION_RIFLE: return VFX_LASER_HIT;
        case WEAPON_PLASMA_RIFLE: case WEAPON_FLARE_GUN: return VFX_PLASMA_HIT;
        case WEAPON_ZAPPER: case WEAPON_ION_PISTOL: return VFX_ARC;
        default: return VFX_BULLET_HIT;                // carbine, needle, autogun
    }
}

static SDL_Color tint_of(Weapon w) {
    if (w == WEAPON_FLARE_GUN) return (SDL_Color){ 255, 150, 110, 255 };
    return (SDL_Color){ 255, 255, 255, 255 };
}

static void play_cast(const Effect* e, float fx, float fy, float tx, float ty, float toward);

static void play(const Effect* e) {
    float tx = e->x0 + 0.5f, ty = e->y0 + BODY_Y;          // the one it happened to
    float fx = e->x1 + 0.5f, fy = e->y1 + BODY_Y;          // whoever did it
    float toward = atan2f(ty - fy, tx - fx);
    Weapon w = e->weapon >= 0 ? (Weapon)e->weapon : WEAPON_FISTS;
    const WeaponDef* wd = weapon_def(w);

    switch (e->kind) {
        case FX_SHOT: {
            // A flash at the muzzle, a little out in front of the shooter.
            float sx = e->x0 + 0.5f, sy = e->y0 + BODY_Y;
            float a = atan2f(e->y1 - e->y0, e->x1 - e->x0);
            vfx_spawn(VFX_DECK, VFX_MUZZLE,
                      sx + cosf(a) * 0.35f, sy + sinf(a) * 0.35f, a, 0.7f * FX_SIZE, 0);
            break;
        }
        case FX_SLASH:
            // A sweep: the blade goes all the way round, as far as it reaches.
            if (e->x1 > 0.0f)
                vfx_spawn(VFX_DECK, VFX_SPIN_SLASH, e->x0 + 0.5f, e->y0 + BODY_Y, 0.0f,
                          FX_SIZE * (0.6f + 0.3f * e->x1), 0);
            break;
        case FX_HIT:
        case FX_MISS: {
            int hit = e->kind == FX_HIT;
            if (wd->shape == ATTACK_SHOT) {
                // A miss lands somewhere near, not on them.
                float ix = tx, iy = ty;
                if (!hit) { ix += frand_signed() * 0.45f; iy += frand_signed() * 0.45f; }
                vfx_spawn_tinted(VFX_DECK, impact_of(w), ix, iy, toward, 0.8f * FX_SIZE, 0, tint_of(w));
            } else if (wd->shape == ATTACK_JAB) {
                vfx_spawn(VFX_DECK, swing_of(w), tx, ty, toward, 0.8f * FX_SIZE, 0);
            }
            // Something solid got hit: machines ring, people take the spark.
            if (hit) {
                if (e->robot) vfx_spawn(VFX_DECK, VFX_METAL_CLANG, tx, ty, toward, 0.7f * FX_SIZE, 40);
                else          vfx_spawn(VFX_DECK, VFX_HIT_SPARK, tx, ty, 0.0f, 0.6f * FX_SIZE, 40);
            }
            break;
        }
        case FX_FALL:
            if (e->robot)
                vfx_spawn(VFX_DECK, VFX_MECH_EXPLOSION, tx, e->y0 + 0.5f, 0.0f, 0.55f * FX_SIZE, 60);
            else if (e->ko)
                vfx_spawn(VFX_DECK, VFX_KNOCKOUT, tx, ty, 0.0f, 0.7f * FX_SIZE, 40);
            else
                vfx_spawn(VFX_DECK, VFX_CRIT, tx, ty, 0.0f, 0.7f * FX_SIZE, 40);
            break;
        case FX_HOLD:
            vfx_spawn(VFX_DECK, VFX_SHIELD_GAIN, tx, ty, 0.0f, 0.8f * FX_SIZE, 0);
            break;
        case FX_CAST:
            play_cast(e, fx, fy, tx, ty, toward);
            break;
        case FX_FIZZLE:
            vfx_spawn(VFX_DECK, VFX_FIZZLE, tx, ty, 0.0f, FX_SIZE, 0);
            break;
        case FX_SLAM:
            vfx_spawn(VFX_DECK, VFX_SLAM, tx, ty, toward, 0.8f * FX_SIZE, 150);
            break;
        case FX_NOTICE:
            vfx_spawn(VFX_DECK, VFX_ALERT, tx, e->y0 - 0.55f, 0.0f, 1.0f * FX_SIZE,
                      (Uint32)(rand() % 200));
            break;
        default: break;
    }
}

#define BOLT_SPEED 26.0f   // tiles a second

// A psionic ability going off, from the caster at (fx, fy) to (tx, ty).
static void play_cast(const Effect* e, float fx, float fy, float tx, float ty, float toward) {
    float cx = fx + cosf(toward) * 0.3f, cy = fy + sinf(toward) * 0.3f;   // out in front
    switch ((Ability)e->ability) {
        case ABILITY_SPARK:
        case ABILITY_FIREBOLT: {
            int fire = e->ability == ABILITY_FIREBOLT;
            vfx_spawn(VFX_DECK, fire ? VFX_CAST_FIRE : VFX_CAST_LIGHTNING, fx, fy, 0.0f, FX_SIZE, 0);
            // A miss flies past: on, a little beyond and to the side.
            float ex = tx, ey = ty;
            if (!e->landed) { ex += frand_signed() * 0.6f; ey += frand_signed() * 0.6f; }
            Uint32 ms = vfx_spawn_bolt(VFX_DECK, fire ? VFX_BOLT_FIRE : VFX_BOLT_LIGHTNING,
                                       cx, cy, ex, ey, BOLT_SPEED, FX_SIZE * 0.8f);
            vfx_spawn(VFX_DECK, fire ? VFX_FIRE_HIT : VFX_LIGHTNING_HIT, ex, ey,
                      atan2f(ey - cy, ex - cx), FX_SIZE * (e->landed ? 0.9f : 0.5f), ms);
            break;
        }
        case ABILITY_MEND:
            vfx_spawn(VFX_DECK, VFX_CAST_HOLY, fx, fy, 0.0f, FX_SIZE, 0);
            vfx_spawn(VFX_DECK, VFX_HEAL, e->x0 + 0.5f, e->y0 + 0.95f, 0.0f, FX_SIZE, 60);
            break;
        case ABILITY_FEAR:
            vfx_spawn(VFX_DECK, VFX_CAST_SHADOW, fx, fy, 0.0f, FX_SIZE, 0);
            vfx_spawn(VFX_DECK, VFX_CURSE, tx, ty, 0.0f, FX_SIZE * (e->landed ? 0.8f : 0.4f), 120);
            break;
        case ABILITY_PUSH:
            vfx_spawn(VFX_DECK, VFX_CAST_ARCANE, fx, fy, 0.0f, FX_SIZE, 0);
            vfx_spawn(VFX_DECK, VFX_AIR_BURST, cx, cy, toward, FX_SIZE, 0);
            break;
        default: break;
    }
}

// Plays each thing that happened, once, however many frames it is reported for.
static void play_new_effects(void) {
    static int seen = 0;
    int newest = seen;
    for (int i = 0; i < combat_effect_count(); i++) {
        const Effect* e = combat_effect(i);
        if (e->serial <= seen) continue;
        play(e);
        if (e->serial > newest) newest = e->serial;
    }
    seen = newest;
}

// Stars over anyone knocked cold, for as long as the fight goes on; a
// swirl over anyone too scared to fight.
static void draw_stunned(SDL_Renderer* r) {
    for (int i = 1; i < combat_fighter_count(); i++) {
        const Fighter* f = combat_fighter(i);
        if (f->gone) continue;
        int sx, sy;
        station_draw_tile_to_screen((float)f->x, (float)f->y, &sx, &sy);
        if (f->down == DOWN_NOT && f->afraid > 0) {
            float t = f->step > 1.0f ? 1.0f : f->step;
            float x = f->from_x + (f->x - f->from_x) * t, y = f->from_y + (f->y - f->from_y) * t;
            int ax, ay;
            station_draw_tile_to_screen(x, y, &ax, &ay);
            vfx_draw_loop(r, VFX_AFRAID, ax + TILE_SCREEN / 2.0f, ay - TILE_SCREEN * 0.25f,
                          FX_SIZE * 0.8f, (Uint32)i * 130u);
        }
        if (f->down != DOWN_OUT) continue;
        vfx_draw_loop(r, VFX_STUN_STARS, sx + TILE_SCREEN / 2.0f, sy + TILE_SCREEN * 0.45f,
                      0.8f * FX_SIZE, (Uint32)i * 170u);
    }
}

static void draw_effects(SDL_Renderer* r, TTF_Font* font) {
    play_new_effects();
    draw_stunned(r);
    for (int i = 0; i < combat_effect_count(); i++) {
        const Effect* e = combat_effect(i);
        float k = 1.0f - e->age / e->life;
        Uint8 alpha = (Uint8)(255 * k);
        int x0, y0, x1, y1;
        switch (e->kind) {
            case FX_SHOT:
                tile_center((int)e->x0, (int)e->y0, &x0, &y0);
                tile_center((int)e->x1, (int)e->y1, &x1, &y1);
                // The round's path, a quick streak between the flash and the hit.
                SDL_SetRenderDrawColor(r, e->r, e->g, e->b, (Uint8)(alpha * 0.7f));
                thick_line(r, x0, y0 - (int)(TILE_SCREEN * (0.5f - BODY_Y)),
                           x1, y1 - (int)(TILE_SCREEN * (0.5f - BODY_Y)), 2);
                break;
            case FX_SLASH: {
                // A sweep tints the tiles it reaches; the swing itself is art.
                int reach = (int)e->x1;
                if (reach <= 0) break;
                int cx = (int)e->x0, cy = (int)e->y0;
                for (int y = cy - reach; y <= cy + reach; y++)
                    for (int x = cx - reach; x <= cx + reach; x++) {
                        if (abs(x - cx) + abs(y - cy) > reach) continue;
                        if (reach > 0 && x == cx && y == cy) continue;
                        if (!station_map_passable(x, y)) continue;
                        fill_tile(r, x, y, e->r, e->g, e->b, (Uint8)(60 * k));
                    }
                break;
            }
            default: break;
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

    if (view == FIGHT_VIEW_ATTACK || view == FIGHT_VIEW_MENU || view == FIGHT_VIEW_ACTION) {
        // Your reach, faintly, so you can see what you could hit from here.
        for (int y = you->y - GRID_RADIUS; y <= you->y + GRID_RADIUS; y++)
            for (int x = you->x - GRID_RADIUS; x <= you->x + GRID_RADIUS; x++)
                if (station_map_passable(x, y) && combat_in_reach(x, y)) fill_tile(r, x, y, 240, 90, 80, view == FIGHT_VIEW_ATTACK ? 45 : 18);
    }
    if (view == FIGHT_VIEW_PSI || view == FIGHT_VIEW_CAST) {
        // How far the ability carries, and who it could go to.
        for (int y = you->y - GRID_RADIUS; y <= you->y + GRID_RADIUS; y++)
            for (int x = you->x - GRID_RADIUS; x <= you->x + GRID_RADIUS; x++)
                if (station_map_passable(x, y) && combat_in_cast_range((Ability)cast_ability, x, y))
                    fill_tile(r, x, y, 170, 110, 255, view == FIGHT_VIEW_CAST ? 45 : 22);
        if (view == FIGHT_VIEW_CAST) {
            int targets[COMBATANT_MAX];
            int n = combat_cast_targets((Ability)cast_ability, targets, COMBATANT_MAX);
            for (int i = 0; i < n; i++) {
                const Fighter* t = combat_fighter(targets[i]);
                int chosen = targets[i] == target;
                outline_tile(r, t->x, t->y, chosen ? 200 : 150, chosen ? 140 : 120, 255, 255, chosen ? 0 : 6);
            }
        }
    }
    if (view == FIGHT_VIEW_SPECIAL || view == FIGHT_VIEW_TECH) {
        // What it reaches, and who.
        for (int y = you->y - GRID_RADIUS; y <= you->y + GRID_RADIUS; y++)
            for (int x = you->x - GRID_RADIUS; x <= you->x + GRID_RADIUS; x++)
                if (station_map_passable(x, y) && combat_in_tech_reach((Technique)tech_shown, x, y))
                    fill_tile(r, x, y, 255, 190, 80, view == FIGHT_VIEW_TECH ? 45 : 22);
        if (view == FIGHT_VIEW_TECH) {
            int targets[COMBATANT_MAX];
            int n = combat_tech_targets((Technique)tech_shown, targets, COMBATANT_MAX);
            int all = technique_def((Technique)tech_shown)->aim == TECH_AIM_AROUND;
            for (int i = 0; i < n; i++) {
                const Fighter* t = combat_fighter(targets[i]);
                int chosen = all || targets[i] == target;
                outline_tile(r, t->x, t->y, 255, chosen ? 190 : 200, chosen ? 70 : 150, 255, chosen ? 0 : 6);
            }
        }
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
        if (f->down == DOWN_NOT && !f->gone) draw_fighter_bars(r, f, i == 0);
    }
    draw_effects(r, font);
}

// The line above the orders.
static void menu_status(SDL_Renderer* r, TTF_Font* font, const char* status, int y) {
    if (!status || !status[0]) return;
    const int pad = 22;
    int tw = 0, h = 0, th = TTF_FontHeight(font);
    TTF_SizeText(font, status, &tw, &h);
    /* Too wide for the view (a narrow one, split screen): two lines, broken
       at the last of its wide gaps that leaves the first line fitting. */
    char first[256];
    const char* second = NULL;
    if (tw > VIEW_WIDTH - pad * 2 - 20) {
        for (const char* gap = strstr(status, "   "); gap; gap = strstr(gap + 1, "   ")) {
            int fw = 0;
            snprintf(first, sizeof(first), "%.*s", (int)(gap - status), status);
            TTF_SizeText(font, first, &fw, &h);
            if (fw > VIEW_WIDTH - pad * 2 - 20) break;
            second = gap;
        }
    }
    if (second) {
        snprintf(first, sizeof(first), "%.*s", (int)(second - status), status);
        while (*second == ' ') second++;
        int w1 = 0, w2 = 0;
        TTF_SizeText(font, first, &w1, &h);
        TTF_SizeText(font, second, &w2, &h);
        int w = w1 > w2 ? w1 : w2, lines_y = y - th * 2 - 34;
        SDL_Rect back = { VIEW_WIDTH / 2 - w / 2 - pad, lines_y - 8, w + pad * 2, th * 2 + 20 };
        skin_panel(r, back, SKIN_FRAME, 220);
        draw_text(r, font, first, VIEW_WIDTH / 2 - w1 / 2, lines_y, (SDL_Color){ 230, 230, 235, 255 }, 0);
        draw_text(r, font, second, VIEW_WIDTH / 2 - w2 / 2, lines_y + th + 4, (SDL_Color){ 230, 230, 235, 255 }, 0);
        return;
    }
    SDL_Rect back = { VIEW_WIDTH / 2 - tw / 2 - pad, y - th - 30, tw + pad * 2, th + 16 };
    skin_panel(r, back, SKIN_FRAME, 220);
    draw_text(r, font, status, VIEW_WIDTH / 2 - tw / 2, y - th - 22, (SDL_Color){ 230, 230, 235, 255 }, 0);
}

static void menu_button(SDL_Renderer* r, TTF_Font* font, SDL_Rect box, const char* label,
                        Icon icon, int enabled, int on) {
    const int pad = 22;
    int th = TTF_FontHeight(font);
    skin_button(r, box, !enabled ? SKIN_BUTTON_OFF : on ? SKIN_BUTTON_ON : SKIN_BUTTON_NORMAL);
    if (!enabled && on) skin_chosen_edge(r, box);   // the cursor shows even on what can't be used
    SDL_Color c = !enabled ? (SDL_Color){ 90, 90, 100, 255 }
                : on ? SKIN_ACCENT : (SDL_Color){ 220, 220, 225, 255 };
    int tx = box.x + pad;
    if (icon != ICON_NONE) {
        skin_icon(r, icon, tx, box.y + 12, th, c);
        tx += th + 10;
    }
    draw_text(r, font, label, tx, box.y + 12, c, 0);
}

void fight_draw_menu(SDL_Renderer* r, TTF_Font* font, const char* const labels[],
                     const Icon icons[], const int enabled[], int count, int selected,
                     const char* status) {
    const int pad = 22, gap = 14;
    int widths[8], total = 0, th = TTF_FontHeight(font);
    int icon_w = icons ? th + 10 : 0;
    for (int i = 0; i < count && i < 8; i++) {
        int tw = 0, h = 0;
        TTF_SizeText(font, labels[i], &tw, &h);
        widths[i] = tw + pad * 2 + (icons && icons[i] != ICON_NONE ? icon_w : 0);
        total += widths[i] + (i ? gap : 0);
    }

    int y = VIEW_HEIGHT - 150;
    menu_status(r, font, status, y);
    if (count <= 0) return;

    int x = VIEW_WIDTH / 2 - total / 2;
    if (selected >= 0) tap_group(selected, TAP_ROW, 1, 0);
    for (int i = 0; i < count && i < 8; i++) {
        SDL_Rect box = { x, y, widths[i], th + 24 };
        if (selected >= 0) tap_item(box, i);
        menu_button(r, font, box, labels[i],
                    icons ? icons[i] : ICON_NONE, enabled[i], i == selected);
        x += widths[i] + gap;
    }
}

void fight_draw_grid(SDL_Renderer* r, TTF_Font* font, const char* const labels[],
                     const Icon icons[], const int enabled[], int count, int columns,
                     int selected, const char* status) {
    const int pad = 22, gap = 12;
    int th = TTF_FontHeight(font), icon_w = icons ? th + 10 : 0, w = 0;
    if (columns < 1) columns = 1;
    for (int i = 0; i < count; i++) {
        int tw = 0, h = 0;
        TTF_SizeText(font, labels[i], &tw, &h);
        int bw = tw + pad * 2 + (icons && icons[i] != ICON_NONE ? icon_w : 0);
        if (bw > w) w = bw;
    }
    int rows = (count + columns - 1) / columns, bh = th + 24;
    int y0 = VIEW_HEIGHT - 60 - rows * bh - (rows - 1) * gap;
    menu_status(r, font, status, y0);
    int x0 = VIEW_WIDTH / 2 - (columns * w + (columns - 1) * gap) / 2;
    tap_group(selected, TAP_GRID, columns, 0);
    for (int i = 0; i < count; i++) {
        SDL_Rect box = { x0 + (i % columns) * (w + gap), y0 + (i / columns) * (bh + gap), w, bh };
        tap_item(box, i);
        menu_button(r, font, box, labels[i], icons ? icons[i] : ICON_NONE, enabled[i], i == selected);
    }
}
