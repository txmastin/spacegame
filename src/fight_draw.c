#include "food.h"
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
#include "loot.h"
#include "icons.h"

#include <math.h>
#include "session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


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

// The grid, in place on the deck around you.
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
    float tx = f->px, ty = f->py;
    int sx, sy;
    station_draw_tile_to_screen(tx, ty, &sx, &sy);

    SDL_Color back = { 20, 20, 24, 200 };
    SDL_Color health = is_you ? (SDL_Color){ 110, 220, 120, 255 } : (SDL_Color){ 230, 80, 70, 255 };
    // Over the head: people stand two tiles tall, vermin one.
    int tall = f->foe < 0 || !foe_def((FoeKind)foe_get(f->foe)->kind)->small;
    int top = tall ? sy - TILE_SCREEN : sy;
    bar(r, sx + 6, top - 14, TILE_SCREEN - 12, 7, (float)f->health / f->health_max, health, back);

    /* Under the feet: a foe's wind-up, filling red, the moment before it
       strikes; your cast coming together; and how soon you can strike again. */
    if (f->state == FIGHTER_WINDUP && f->busy_full > 0.0f) {
        Uint8 pulse = (Uint8)(200 + 55 * sinf(SDL_GetTicks() / 50.0f));
        bar(r, sx + 6, sy + TILE_SCREEN + 2, TILE_SCREEN - 12, 6, 1.0f - f->busy / f->busy_full,
            (SDL_Color){ 255, pulse / 3, 40, 255 }, back);
    } else if (f->state == FIGHTER_CASTING && f->busy_full > 0.0f) {
        bar(r, sx + 6, sy + TILE_SCREEN + 2, TILE_SCREEN - 12, 6, 1.0f - f->busy / f->busy_full,
            (SDL_Color){ 190, 140, 255, 255 }, back);
    } else if (is_you && f->cooldown > 0.0f && f->attack_seconds > 0.0f) {
        bar(r, sx + 6, sy + TILE_SCREEN + 2, TILE_SCREEN - 12, 4, 1.0f - f->cooldown / f->attack_seconds,
            (SDL_Color){ 150, 150, 160, 255 }, back);
    }
}


/* ---- effects played once for what happened ---- */

// Where a blow lands on someone standing on tile (x, y): about chest high.
#define BODY_Y 0.35f
// The pack's art is drawn finer than the deck's; this brings it up to the people in it.
#define FX_SIZE 1.5f

static float frand_signed(void) { return (rand() % 1001) / 500.0f - 1.0f; }

/* ---- each weapon's own look ----
   Sizes go with the weapon: a knife's cut is small and quick, a maul's blow
   wide; colour (multiplied into the art) sets a vibro-knife or a stun baton
   apart from a plain one. */
typedef struct {
    Vfx   swing;  float swing_size, swing_at;   // close weapons and sweeps: the art, and how far out from the wielder
    Vfx   hit;    float hit_size;               // on whoever it lands on (0 size: a plain spark)
    Vfx   flash;  float flash_size;             // guns: at the muzzle
    Vfx   round;  float round_speed, round_size;   // in flight (tiles a second); speed 0: one long flash out of the muzzle
    Vfx   impact; float impact_size;            // where a round lands
    int   rounds;                               // a shot's worth: a burst, a spray
    SDL_Color tint;                             // 0 alpha: none
} WeaponLook;

#define TINT(r, g, b) { r, g, b, 255 }
static const WeaponLook LOOK[WEAPON_COUNT] = {
    [WEAPON_FISTS]           = { VFX_PUNCH,        0.55f, 0.70f, VFX_HIT_SPARK, 0.45f },
    [WEAPON_KNIFE]           = { VFX_DAGGER_SLASH, 0.55f, 0.70f, VFX_HIT_SPARK, 0.40f },
    [WEAPON_COMBAT_KNIFE]    = { VFX_DAGGER_SLASH, 0.65f, 0.70f, VFX_HIT_SPARK, 0.45f },
    [WEAPON_VIBRO_KNIFE]     = { VFX_DAGGER_SLASH, 0.70f, 0.70f, VFX_ARC, 0.40f, .tint = TINT(150, 235, 255) },
    [WEAPON_SAINT_OF_KNIVES] = { VFX_SHADOW_CLAW,  0.60f, 0.75f, VFX_HIT_SPARK, 0.50f, .tint = TINT(255, 220, 140) },
    [WEAPON_PIPE]            = { VFX_PUNCH_RING,   0.60f, 0.35f, VFX_HIT_SPARK, 0.60f, .tint = TINT(215, 205, 195) },
    [WEAPON_WRENCH]          = { VFX_PUNCH_RING,   0.60f, 0.35f, VFX_HIT_SPARK, 0.55f, .tint = TINT(235, 205, 150) },
    [WEAPON_STUN_BATON]      = { VFX_POMMEL,       0.55f, 0.80f, VFX_ARC, 0.50f, .tint = TINT(165, 200, 255) },
    [WEAPON_SHOCK_MAUL]      = { VFX_POMMEL,       0.80f, 0.80f, VFX_STATIC_BURST, 0.50f, .tint = TINT(150, 190, 255) },
    [WEAPON_BREACHING_MAUL]  = { VFX_GROUND_SLAM,  0.75f, 0.90f, VFX_GUARD_CRUSH, 0.60f },
    [WEAPON_SERVO_ARMS]      = { VFX_PUNCH_RING,   0.55f, 0.35f, VFX_HIT_SPARK, 0.50f, .tint = TINT(200, 210, 220) },
    [WEAPON_HYDRAULIC_CLAMP] = { VFX_GUARD_CRUSH,  0.65f, 0.85f, VFX_HIT_SPARK, 0.60f },
    [WEAPON_CLAWS]           = { VFX_CLAW,         0.65f, 0.70f, VFX_HIT_SPARK, 0.45f },
    [WEAPON_BRUSHES]         = { VFX_PUNCH,        0.50f, 0.70f, VFX_HIT_SPARK, 0.35f, .tint = TINT(170, 220, 255) },
    // Sweeps: the art turned the way it was swung.
    [WEAPON_SABRE]           = { VFX_SWORD_COMBO,  0.85f, 0.70f, VFX_HIT_SPARK, 0.55f },
    [WEAPON_DUELING_SABRE]   = { VFX_RAPIER,       0.85f, 0.25f, VFX_HIT_SPARK, 0.50f, .tint = TINT(225, 235, 255) },
    [WEAPON_MACHETE]         = { VFX_AXE_SMEAR,    0.65f, 0.60f, VFX_HIT_SPARK, 0.55f },
    [WEAPON_MONO_EDGE]       = { VFX_BLADE_BEAM,   0.90f, 0.70f, VFX_HIT_SPARK, 0.60f },
    // Guns.
    [WEAPON_SLUG_PISTOL]     = { .flash = VFX_MUZZLE, .flash_size = 0.60f, .round = VFX_TRACER, .round_speed = 45, .round_size = 0.55f,
                                 .impact = VFX_BULLET_HIT, .impact_size = 0.60f, .rounds = 1 },
    [WEAPON_SMG]             = { .flash = VFX_MUZZLE, .flash_size = 0.50f, .round = VFX_TRACER, .round_speed = 55, .round_size = 0.45f,
                                 .impact = VFX_BULLET_HIT, .impact_size = 0.50f, .rounds = 3 },
    [WEAPON_AUTOGUN]         = { .flash = VFX_MUZZLE, .flash_size = 0.60f, .round = VFX_TRACER, .round_speed = 50, .round_size = 0.55f,
                                 .impact = VFX_BULLET_HIT, .impact_size = 0.60f, .rounds = 2 },
    [WEAPON_WIDOWS_CARBINE]  = { .flash = VFX_MUZZLE, .flash_size = 0.90f, .round = VFX_TRACER, .round_speed = 55, .round_size = 0.80f,
                                 .impact = VFX_BULLET_HIT, .impact_size = 0.90f, .rounds = 1 },
    [WEAPON_QUIET_NEEDLE]    = { .flash = VFX_MUZZLE, .flash_size = 0.25f, .round = VFX_TRACER, .round_speed = 40, .round_size = 0.35f,
                                 .impact = VFX_HIT_SPARK, .impact_size = 0.30f, .rounds = 1, .tint = TINT(150, 255, 180) },
    [WEAPON_SCATTERGUN]      = { .flash = VFX_SHOTGUN, .flash_size = 0.90f,
                                 .impact = VFX_BULLET_HIT, .impact_size = 0.45f, .rounds = 3 },
    [WEAPON_LASER_PISTOL]    = { .flash = VFX_MUZZLE, .flash_size = 0.50f, .round = VFX_LASER_BEAM, .round_speed = 60, .round_size = 0.35f,
                                 .impact = VFX_LASER_HIT, .impact_size = 0.60f, .rounds = 1, .tint = TINT(255, 130, 130) },
    [WEAPON_LANTERN_PISTOL]  = { .flash = VFX_MUZZLE, .flash_size = 0.60f, .round = VFX_LASER_BEAM, .round_speed = 60, .round_size = 0.40f,
                                 .impact = VFX_LASER_HIT, .impact_size = 0.70f, .rounds = 1, .tint = TINT(255, 225, 140) },
    [WEAPON_PLASMA_RIFLE]    = { .flash = VFX_MUZZLE, .flash_size = 0.80f, .round = VFX_PLASMA_BOLT, .round_speed = 20, .round_size = 0.90f,
                                 .impact = VFX_PLASMA_HIT, .impact_size = 0.90f, .rounds = 1 },
    [WEAPON_ION_PISTOL]      = { .flash = VFX_MUZZLE, .flash_size = 0.50f, .round = VFX_PLASMA_BOLT, .round_speed = 26, .round_size = 0.50f,
                                 .impact = VFX_ARC, .impact_size = 0.60f, .rounds = 1, .tint = TINT(170, 200, 255) },
    [WEAPON_ZAPPER]          = { .flash = VFX_MUZZLE, .flash_size = 0.40f, .round = VFX_BOLT_LIGHTNING, .round_speed = 30, .round_size = 0.50f,
                                 .impact = VFX_ARC, .impact_size = 0.60f, .rounds = 1, .tint = TINT(180, 215, 255) },
    [WEAPON_FLARE_GUN]       = { .flash = VFX_MUZZLE, .flash_size = 0.60f, .round = VFX_BOLT_FIRE, .round_speed = 14, .round_size = 0.60f,
                                 .impact = VFX_FIRE_HIT, .impact_size = 0.70f, .rounds = 1, .tint = TINT(255, 170, 140) },
    [WEAPON_HELION_RIFLE]    = { .flash = VFX_MUZZLE, .flash_size = 0.80f, .round = VFX_RAILGUN, .round_speed = 0, .round_size = 0.90f,
                                 .impact = VFX_LASER_HIT, .impact_size = 1.00f, .rounds = 1, .tint = TINT(205, 230, 255) },
    [WEAPON_RAIL_CARBINE]    = { .flash = VFX_MUZZLE, .flash_size = 0.70f, .round = VFX_RAILGUN, .round_speed = 0, .round_size = 1.00f,
                                 .impact = VFX_PLASMA_HIT, .impact_size = 0.90f, .rounds = 1, .tint = TINT(185, 220, 255) },
};
#undef TINT

static const WeaponLook* look_of(Weapon w) {
    return &LOOK[w >= 0 && w < WEAPON_COUNT ? w : WEAPON_FISTS];
}

static SDL_Color tint_of(const WeaponLook* l) {
    return l->tint.a ? l->tint : (SDL_Color){ 255, 255, 255, 255 };
}

#define RAIL_MS   40u    // a rail or beam round: there at once, near enough
#define BURST_MS  70u    // between the rounds of a burst

// How long one of weapon w's rounds takes from (fx, fy) to (tx, ty), in ms.
static Uint32 flight_ms(const WeaponLook* l, float fx, float fy, float tx, float ty) {
    if (l->round_speed <= 0.0f) return RAIL_MS;
    return (Uint32)(hypotf(tx - fx, ty - fy) / l->round_speed * 1000.0f);
}

static void play_cast(const Effect* e, float fx, float fy, float tx, float ty, float toward);

/* ---- effects that go with whoever they are on (vfx_follow) ----
   An anchor is a fighter of this player's fight, or this player walking
   about; each with the player's number in it, so the other's view leaves
   them be. Spots are as effects take them: a body's middle. */
#define ANCHOR_YOU   99
#define ANCHOR_HANDS 50   // + a fighter: just out in front of them, the way they face
#define ANCHOR_YOUR_HANDS 98
#define HANDS_OUT 0.3f    // tiles in front
#define BOLT_SPEED 26.0f   // tiles a second
#define FEAR_SPEED 3.5f    // fear's shadow, drifting
#define FEAR_DRIFT 3.5f    // and how far it goes
static float you_x[SESSION_PLAYERS], you_y[SESSION_PLAYERS], you_aim[SESSION_PLAYERS];
static int you_known[SESSION_PLAYERS];
static int free_you = 0;   // drawing a blow or a cast out of a fight: yours

void fight_draw_you_at(float x, float y, float aim) {
    int s = session_current();
    you_x[s] = x; you_y[s] = y; you_aim[s] = aim; you_known[s] = 1;
}

#define ANCHOR_DROP 10000   // + a loot slot: something lying on the floor (loot.h)
#define ANCHOR_CLOUD 9000   // + a player: the poison cloud hanging over their fight

static int anchor_spot(int id, float* x, float* y) {
    if (id >= ANCHOR_CLOUD && id < ANCHOR_DROP) {
        if (id - ANCHOR_CLOUD != session_current() || !combat_cloud(x, y)) return 0;
        *x += 0.5f; *y += 0.8f;
        return 1;
    }
    if (id >= ANCHOR_DROP) {
        if (!loot_drop(id - ANCHOR_DROP, x, y, NULL)) return 0;
        *x += 0.5f; *y += 0.6f;
        return 1;
    }
    int s = id / 100, k = id % 100;
    if (s != session_current()) return 0;
    if (k == ANCHOR_YOU || k == ANCHOR_YOUR_HANDS) {
        if (!you_known[s]) return 0;
        *x = you_x[s] + 0.5f; *y = you_y[s] + BODY_Y;
        if (k == ANCHOR_YOUR_HANDS) { *x += cosf(you_aim[s]) * HANDS_OUT; *y += sinf(you_aim[s]) * HANDS_OUT; }
        return 1;
    }
    int hands = k >= ANCHOR_HANDS;
    if (hands) k -= ANCHOR_HANDS;
    const Fighter* f = combat_active() ? combat_fighter(k) : NULL;
    if (!f || f->gone) return 0;
    *x = f->px + 0.5f; *y = f->py + BODY_Y;
    if (hands) {
        float a = f->aiming ? f->aim : combat_facing_angle(f->facing);
        *x += cosf(a) * HANDS_OUT; *y += sinf(a) * HANDS_OUT;
    }
    return 1;
}

// The next effect goes with whoever stands at (x, y) (tiles), if anyone.
// Whoever stands at (x, y) (tiles), as an anchor; -1 if nobody.
static int anchor_at(float x, float y) {
    static int set = 0;
    if (!set) { vfx_set_anchors(anchor_spot); set = 1; }
    int s = session_current() * 100;
    if (free_you)
        return you_known[session_current()] && hypotf(you_x[session_current()] - x, you_y[session_current()] - y) < 0.4f
               ? s + ANCHOR_YOU : -1;
    for (int k = 0; combat_active() && k < combat_fighter_count() && k < ANCHOR_HANDS; k++) {
        const Fighter* f = combat_fighter(k);
        if (hypotf(f->px - x, f->py - y) < 0.4f) return s + k;
    }
    return -1;
}

static void follow_at(float x, float y) {
    int a = anchor_at(x, y);
    if (a >= 0) vfx_follow(a);
}


/* A close weapon's swing, out from (fx, fy) (a body's middle) at `ang`;
   `who`: the anchor it goes with (-1 none). */
static void draw_swing(Weapon w, float fx, float fy, float ang, int who) {
    const WeaponLook* l = look_of(w);
    if (l->swing_size <= 0.0f) return;
    if (who >= 0) vfx_follow(who);
    vfx_spawn_tinted(VFX_DECK, l->swing, fx + cosf(ang) * l->swing_at, fy + sinf(ang) * l->swing_at, ang,
                     l->swing_size * FX_SIZE, 0, tint_of(l));
}

// A shot from (fx, fy) to (ex, ey): the flash and the rounds. Returns when the first gets there (ms).
static Uint32 draw_shot(Weapon w, float fx, float fy, float ex, float ey, Uint32 delay, int who) {
    const WeaponLook* l = look_of(w);
    float ang = atan2f(ey - fy, ex - fx);
    float mx = fx + cosf(ang) * 0.35f, my = fy + sinf(ang) * 0.35f;
    SDL_Color tint = tint_of(l);
    if (l->flash_size > 0.0f) {
        if (who >= 0) vfx_follow(who);
        vfx_spawn_tinted(VFX_DECK, l->flash, mx, my, ang, l->flash_size * FX_SIZE, delay, tint);
    }
    int n = l->rounds > 0 ? l->rounds : 1;
    for (int k = 0; k < n && l->round_size > 0.0f; k++) {
        float jx = k ? frand_signed() * 0.15f : 0.0f, jy = k ? frand_signed() * 0.15f : 0.0f;
        if (l->round_speed > 0.0f)
            vfx_spawn_bolt_tinted(VFX_DECK, l->round, mx, my, ex + jx, ey + jy, l->round_speed,
                                  l->round_size * FX_SIZE, delay + (Uint32)k * BURST_MS, tint);
        else
            vfx_spawn_tinted(VFX_DECK, l->round, mx, my, ang, l->round_size * FX_SIZE, delay + (Uint32)k * BURST_MS, tint);
    }
    return delay + flight_ms(l, mx, my, ex, ey);
}

// Where weapon w's rounds land, after `delay` ms, at k of their size; `who` to go with (-1 none).
static void draw_impact(Weapon w, float fx, float fy, float tx, float ty, Uint32 delay, float k, int who) {
    const WeaponLook* l = look_of(w);
    if (l->impact_size <= 0.0f) return;
    float ang = atan2f(ty - fy, tx - fx);
    int n = l->rounds > 0 ? l->rounds : 1;
    for (int i = 0; i < n; i++) {
        float jx = i ? frand_signed() * 0.3f : 0.0f, jy = i ? frand_signed() * 0.3f : 0.0f;
        if (who >= 0) vfx_follow(who);
        vfx_spawn_tinted(VFX_DECK, l->impact, tx + jx, ty + jy, ang, l->impact_size * k * FX_SIZE,
                         delay + (Uint32)i * BURST_MS, tint_of(l));
    }
}

static void play_tech(const Effect* e, float fx, float fy, float tx, float ty, float toward);
static void hold_statuses(void);

static void play(const Effect* e) {
    float tx = e->x0 + 0.5f, ty = e->y0 + BODY_Y;          // the one it happened to
    float fx = e->x1 + 0.5f, fy = e->y1 + BODY_Y;          // whoever did it
    float toward = atan2f(ty - fy, tx - fx);
    Weapon w = e->weapon >= 0 ? (Weapon)e->weapon : WEAPON_FISTS;
    const WeaponDef* wd = weapon_def(w);

    switch (e->kind) {
        case FX_SHOT: {
            // The weapon's own flash and rounds; a second round of a double tap a beat later.
            // A shot at no one lands on whatever stopped it.
            int me = anchor_at(e->x0, e->y0);
            float sx = e->x0 + 0.5f, sy = e->y0 + BODY_Y, ex = e->x1 + 0.5f, ey = e->y1 + BODY_Y;
            Uint32 delay = e->special ? 110u : 0u;
            Uint32 ms = draw_shot(w, sx, sy, ex, ey, delay, me);
            if (!e->landed) draw_impact(w, sx, sy, ex, ey, ms, 0.6f, -1);
            break;
        }
        case FX_SLASH:
            // A sweep: the blade's art turned the way it was swung (y1), out as far as it reaches.
            // A special attack's sweep is drawn by its FX_TECH.
            if (e->x1 > 0.0f && !e->special)
                draw_swing(w, e->x0 + 0.5f, e->y0 + BODY_Y, e->y1, anchor_at(e->x0, e->y0));
            break;
        case FX_HIT:
        case FX_MISS: {
            int hit = e->kind == FX_HIT;
            const WeaponLook* l = look_of(w);
            if (wd->shape == ATTACK_SHOT) {
                // Where the round lands, when it gets there; a miss somewhere near, not on them.
                float ix = tx, iy = ty;
                if (!hit) { ix += frand_signed() * 0.45f; iy += frand_signed() * 0.45f; }
                float mx = fx + cosf(toward) * 0.35f, my = fy + sinf(toward) * 0.35f;
                draw_impact(w, fx, fy, ix, iy, flight_ms(l, mx, my, ix, iy), 1.0f, hit ? anchor_at(e->x0, e->y0) : -1);
                if (!hit) break;
            } else if (wd->shape == ATTACK_JAB && !e->special) {
                // Out in front of whoever swung, the way they swung (a special attack draws its own).
                draw_swing(w, fx, fy, toward, anchor_at(e->x1, e->y1));
            }
            // Something solid got hit: machines ring, people take the weapon's own.
            if (hit && wd->shape != ATTACK_SHOT) {
                follow_at(e->x0, e->y0);
                if (e->robot) vfx_spawn(VFX_DECK, VFX_METAL_CLANG, tx, ty, toward, 0.7f * FX_SIZE, 40);
                else if (l->hit_size > 0.0f)
                    vfx_spawn_tinted(VFX_DECK, l->hit, tx, ty, toward, l->hit_size * FX_SIZE, 40, tint_of(l));
                else vfx_spawn(VFX_DECK, VFX_HIT_SPARK, tx, ty, 0.0f, 0.6f * FX_SIZE, 40);
            } else if (hit && e->robot) {
                follow_at(e->x0, e->y0);
                vfx_spawn(VFX_DECK, VFX_METAL_CLANG, tx, ty, toward, 0.5f * FX_SIZE, 60);
            }
            break;
        }
        case FX_FALL:
            follow_at(e->x0, e->y0);
            if (e->robot)
                vfx_spawn(VFX_DECK, VFX_MECH_EXPLOSION, tx, e->y0 + 0.5f, 0.0f, 0.55f * FX_SIZE, 60);
            else if (e->ko)
                vfx_spawn(VFX_DECK, VFX_KNOCKOUT, tx, ty, 0.0f, 0.7f * FX_SIZE, 40);
            else
                vfx_spawn(VFX_DECK, VFX_CRIT, tx, ty, 0.0f, 0.7f * FX_SIZE, 40);
            break;
        case FX_HOLD:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_SHIELD_GAIN, tx, ty, 0.0f, 0.8f * FX_SIZE, 0);
            break;
        case FX_CAST:
            play_cast(e, fx, fy, tx, ty, toward);
            break;
        case FX_FIZZLE:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_FIZZLE, tx, ty, 0.0f, FX_SIZE, 0);
            break;
        case FX_SLAM:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_SLAM, tx, ty, toward, 0.8f * FX_SIZE, 150);
            break;
        case FX_CHARGE: {
            // The spell coming together in their hands, turning with them, for as long as it takes.
            static const Vfx GLOW[ABILITY_COUNT] = {
                [ABILITY_SPARK] = VFX_CAST_LIGHTNING, [ABILITY_FIREBOLT] = VFX_CAST_FIRE,
                [ABILITY_MEND] = VFX_CAST_HOLY, [ABILITY_FEAR] = VFX_CAST_SHADOW, [ABILITY_PUSH] = VFX_CAST_ARCANE,
                [ABILITY_FROST_LANCE] = VFX_CAST_ICE, [ABILITY_CHAIN_LIGHTNING] = VFX_CAST_LIGHTNING,
                [ABILITY_FIRE_NOVA] = VFX_CAST_FIRE, [ABILITY_REGENERATE] = VFX_CAST_HOLY, [ABILITY_WARD] = VFX_CAST_HOLY,
                [ABILITY_CLEANSE] = VFX_CAST_HOLY, [ABILITY_RESTORE] = VFX_CAST_HOLY, [ABILITY_PACIFY] = VFX_CAST_ARCANE,
                [ABILITY_ENRAGE] = VFX_CAST_SHADOW, [ABILITY_DAZE] = VFX_CAST_ARCANE, [ABILITY_BLINK] = VFX_CAST_ARCANE,
                [ABILITY_TIDAL_WAVE] = VFX_CAST_WATER, [ABILITY_WATER_PRISON] = VFX_CAST_WATER,
                [ABILITY_VINE_SNARE] = VFX_CAST_NATURE, [ABILITY_POISON_CLOUD] = VFX_CAST_NATURE,
                [ABILITY_SMITE] = VFX_CAST_HOLY, [ABILITY_SOUL_DRAIN] = VFX_CAST_SHADOW,
                [ABILITY_SHADOW_STEP] = VFX_CAST_SHADOW, [ABILITY_GALE] = VFX_CAST_ARCANE,
                [ABILITY_FROST_NOVA] = VFX_CAST_ICE, [ABILITY_THUNDERCLAP] = VFX_CAST_LIGHTNING,
                [ABILITY_GRAVITY_WELL] = VFX_CAST_ARCANE,
            };
            Vfx glow = e->ability >= 0 && e->ability < ABILITY_COUNT && GLOW[e->ability] ? GLOW[e->ability] : VFX_CAST_ARCANE;
            int a = anchor_at(e->x0, e->y0);
            if (a >= 0) a += free_you ? ANCHOR_YOUR_HANDS - ANCHOR_YOU : ANCHOR_HANDS;
            float hx = tx, hy = ty;
            if (a >= 0) { vfx_follow(a); anchor_spot(a, &hx, &hy); }
            vfx_spawn_for(VFX_DECK, glow, hx, hy, 0.0f, FX_SIZE, (Uint32)(COMBAT_CAST_SECONDS * 1000.0f));
            break;
        }
        case FX_TECH:
            play_tech(e, fx, fy, tx, ty, toward);
            break;
        case FX_WARDED:
            // The blow meets the ward: it shows, where it was struck.
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_SHIELD_HIT, tx, ty, toward + 3.14159265f, 0.8f * FX_SIZE, 0);
            break;
        case FX_BLINK: {
            // Gone from there in a flicker, a streak, and here.
            float ang = atan2f(e->y0 - e->y1, e->x0 - e->x1);
            vfx_spawn(VFX_DECK, VFX_BLINK_OUT, e->x1 + 0.5f, e->y1 + 0.95f, 0.0f, 0.8f * FX_SIZE, 0);
            vfx_spawn(VFX_DECK, VFX_BLINK_DASH, (e->x0 + e->x1) * 0.5f + 0.5f, (e->y0 + e->y1) * 0.5f + BODY_Y, ang,
                      FX_SIZE * hypotf(e->x0 - e->x1, e->y0 - e->y1) / 3.0f, 0);
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_BLINK_IN, tx, e->y0 + 0.95f, 0.0f, 0.8f * FX_SIZE, 120);
            break;
        }
        case FX_NOTICE:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_ALERT, tx, e->y0 - 0.55f, 0.0f, 1.0f * FX_SIZE,
                      (Uint32)(rand() % 200));
            break;
        default: break;
    }
}


// A psionic ability going off, from the caster at (fx, fy) to (tx, ty).
static void play_cast(const Effect* e, float fx, float fy, float tx, float ty, float toward) {
    float cx = fx + cosf(toward) * 0.3f, cy = fy + sinf(toward) * 0.3f;   // out in front
    switch ((Ability)e->ability) {
        case ABILITY_SPARK:
        case ABILITY_FIREBOLT: {
            // It came together in their hands (FX_CHARGE): now it goes, from there.
            int fire = e->ability == ABILITY_FIREBOLT;
            float ex = tx, ey = ty;   // a miss flies past: on, a little beyond and to the side
            if (!e->landed) { ex += frand_signed() * 0.6f; ey += frand_signed() * 0.6f; }
            Uint32 ms = vfx_spawn_bolt(VFX_DECK, fire ? VFX_BOLT_FIRE : VFX_BOLT_LIGHTNING,
                                       cx, cy, ex, ey, BOLT_SPEED, FX_SIZE * 0.8f);
            vfx_spawn(VFX_DECK, fire ? VFX_FIRE_HIT : VFX_LIGHTNING_HIT, ex, ey,
                      atan2f(ey - cy, ex - cx), FX_SIZE * (e->landed ? 0.9f : 0.5f), ms);
            break;
        }
        case ABILITY_MEND:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_HEAL, e->x0 + 0.5f, e->y0 + 0.95f, 0.0f, FX_SIZE, 60);
            break;
        case ABILITY_FEAR: {
            // A shadow leaves your hands and drifts out a few tiles, slowly; where it took, the mark on them.
            float d = hypotf(tx - cx, ty - cy), go = d < FEAR_DRIFT ? d : FEAR_DRIFT;
            float ex = cx + cosf(toward) * go, ey = cy + sinf(toward) * go;
            Uint32 ms = vfx_spawn_bolt(VFX_DECK, VFX_FEAR_WISP, cx, cy, ex, ey, FEAR_SPEED, FX_SIZE);
            if (e->landed) {
                follow_at(e->x0, e->y0);
                vfx_spawn(VFX_DECK, VFX_CURSE, tx, ty, 0.0f, FX_SIZE * 0.8f, ms);
            }
            break;
        }
        case ABILITY_PUSH:
            follow_at(e->x1, e->y1);
            vfx_spawn(VFX_DECK, VFX_AIR_BURST, cx, cy, toward, FX_SIZE, 0);
            break;
        case ABILITY_FROST_LANCE: {
            Uint32 ms = vfx_spawn_bolt(VFX_DECK, VFX_BOLT_ICE, cx, cy, tx, ty, 18.0f, FX_SIZE * 0.8f);
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_ICE_HIT, tx, ty, toward, FX_SIZE * (e->landed ? 0.9f : 0.5f), ms);
            break;
        }
        case ABILITY_CHAIN_LIGHTNING: {
            // Each jump goes as the one before lands: from the caster's hands, then body to body.
            static int last_serial = -10, step = 0;
            step = e->serial == last_serial + 1 ? step + 1 : 0;
            last_serial = e->serial;
            float sx = step ? fx : cx, sy = step ? fy : cy;
            Uint32 at = (Uint32)step * 110u;
            Uint32 ms = vfx_spawn_bolt_tinted(VFX_DECK, VFX_BOLT_LIGHTNING, sx, sy, tx, ty, 40.0f, FX_SIZE * 0.8f,
                                              at, (SDL_Color){ 255, 255, 255, 255 });
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_LIGHTNING_HIT, tx, ty, toward, FX_SIZE * (e->landed ? 0.8f : 0.5f), at + ms);
            break;
        }
        case ABILITY_FIRE_NOVA:
            // A ring of fire out round the caster, on the deck at their feet.
            follow_at(e->x1, e->y1);
            vfx_spawn(VFX_DECK, VFX_FIRE_NOVA, fx, e->y1 + 0.75f, 0.0f, 1.5f * FX_SIZE, 0);
            break;
        case ABILITY_REGENERATE:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_HEAL, e->x0 + 0.5f, e->y0 + 0.95f, 0.0f, 0.7f * FX_SIZE, 60);
            break;
        case ABILITY_WARD:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_SHIELD_GAIN, tx, ty, 0.0f, FX_SIZE, 0);
            break;
        case ABILITY_CLEANSE:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_CLEANSE, tx, e->y0 + 0.8f, 0.0f, FX_SIZE, 0);
            break;
        case ABILITY_RESTORE:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_SPIRIT_MEND, tx, e->y0 + 0.85f, 0.0f, FX_SIZE, 0);
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_HEAL, e->x0 + 0.5f, e->y0 + 0.95f, 0.0f, FX_SIZE, 200);
            break;
        case ABILITY_PACIFY:
        case ABILITY_ENRAGE:
        case ABILITY_DAZE: {
            // A bolt of the mind, coloured for what it does; where it took, a mark (the rest is their state's).
            SDL_Color c = e->ability == ABILITY_PACIFY ? (SDL_Color){ 255, 170, 220, 255 }
                        : e->ability == ABILITY_ENRAGE ? (SDL_Color){ 255, 120, 100, 255 }
                        : (SDL_Color){ 255, 255, 255, 255 };
            Uint32 ms = vfx_spawn_bolt_tinted(VFX_DECK, VFX_BOLT_ARCANE, cx, cy, tx, ty, 16.0f, FX_SIZE * 0.7f, 0, c);
            follow_at(e->x0, e->y0);
            if (!e->landed)                         vfx_spawn(VFX_DECK, VFX_FIZZLE, tx, ty, 0.0f, 0.6f * FX_SIZE, ms);
            else if (e->ability == ABILITY_ENRAGE)  vfx_spawn(VFX_DECK, VFX_ENRAGE, tx, e->y0 + 0.85f, 0.0f, 0.8f * FX_SIZE, ms);
            else vfx_spawn_tinted(VFX_DECK, VFX_ARCANE_HIT, tx, ty, toward, 0.8f * FX_SIZE, ms, c);
            break;
        }
        case ABILITY_TIDAL_WAVE: {
            // Rolls out from the caster to where it reaches.
            float d = hypotf(tx - cx, ty - cy);
            Uint32 ms = vfx_spawn_bolt(VFX_DECK, VFX_TIDAL_WAVE, cx, cy, tx, ty, d / 0.9f, 1.2f * FX_SIZE);
            (void)ms;
            break;
        }
        case ABILITY_GALE:
            follow_at(e->x1, e->y1);
            vfx_spawn(VFX_DECK, VFX_GALE, (cx + tx) * 0.5f, (cy + ty) * 0.5f, toward, 1.1f * FX_SIZE, 0);
            break;
        case ABILITY_WATER_PRISON:
        case ABILITY_VINE_SNARE:
        case ABILITY_POISON_CLOUD:
        case ABILITY_GRAVITY_WELL: {
            // A bolt to them, tinted for what it is; then what it does there (held ones keep going: hold_statuses).
            SDL_Color c = e->ability == ABILITY_WATER_PRISON ? (SDL_Color){ 140, 200, 255, 255 }
                        : e->ability == ABILITY_GRAVITY_WELL ? (SDL_Color){ 200, 150, 255, 255 }
                        : (SDL_Color){ 150, 230, 120, 255 };
            Uint32 ms = vfx_spawn_bolt_tinted(VFX_DECK, VFX_BOLT_ARCANE, cx, cy, tx, ty, 16.0f, FX_SIZE * 0.7f, 0, c);
            if (e->ability == ABILITY_GRAVITY_WELL) {
                follow_at(e->x0, e->y0);
                vfx_spawn(VFX_DECK, VFX_GRAVITY_WELL, tx, ty, 0.0f, 1.3f * FX_SIZE, ms);
            }
            break;
        }
        case ABILITY_SMITE:
            follow_at(e->x0, e->y0);
            vfx_spawn(VFX_DECK, VFX_HOLY_SMITE, tx, e->y0 + 0.9f, 0.0f, FX_SIZE, 0);
            break;
        case ABILITY_SOUL_DRAIN: {
            // From them back to the caster's hands.
            float d = hypotf(cx - tx, cy - ty);
            vfx_spawn(VFX_DECK, VFX_SOUL_DRAIN, tx, ty, atan2f(cy - ty, cx - tx), FX_SIZE * (d > 0.5f ? d / 3.0f : 0.3f), 0);
            follow_at(e->x1, e->y1);
            vfx_spawn(VFX_DECK, VFX_HEAL, e->x1 + 0.5f, e->y1 + 0.95f, 0.0f, 0.6f * FX_SIZE, 500);
            break;
        }
        case ABILITY_FROST_NOVA:
            follow_at(e->x1, e->y1);
            vfx_spawn(VFX_DECK, VFX_FROST_NOVA, fx, e->y1 + 0.75f, 0.0f, 1.5f * FX_SIZE, 0);
            break;
        case ABILITY_THUNDERCLAP:
            follow_at(e->x1, e->y1);
            vfx_spawn(VFX_DECK, VFX_THUNDERCLAP, fx, e->y1 + 0.8f, 0.0f, 1.3f * FX_SIZE, 0);
            break;
        default: break;
    }
}

// A special attack's own look; `landed` is with the right weapon, which makes it bigger.
static void play_tech(const Effect* e, float fx, float fy, float tx, float ty, float toward) {
    int with = e->landed;
    int on = anchor_at(e->x0, e->y0), by = anchor_at(e->x1, e->y1);
    float mx = fx + cosf(toward) * 0.35f, my = fy + sinf(toward) * 0.35f;   // a gun's muzzle
#define ON(id) do { if ((id) >= 0) vfx_follow(id); } while (0)
    switch ((Technique)e->ability) {
        case TECH_OVERHEAD_SLAM:
            ON(on); vfx_spawn(VFX_DECK, VFX_HAMMER, tx, ty + 0.2f, toward, 0.9f * FX_SIZE, 0);
            if (with) { ON(on); vfx_spawn(VFX_DECK, VFX_CRATER, tx, ty + 0.45f, 0.0f, 0.8f * FX_SIZE, 100); }
            break;
        case TECH_SPINNING_SLASH:
            ON(by); vfx_spawn(VFX_DECK, VFX_SPIN_SLASH, fx, fy, 0.0f, (with ? 1.5f : 1.1f) * FX_SIZE, 0);
            break;
        case TECH_BACKSTAB:
            ON(on); vfx_spawn(VFX_DECK, VFX_BACKSTAB, tx, ty, 0.0f, 0.8f * FX_SIZE, 0);
            ON(on); vfx_spawn(VFX_DECK, VFX_BLOOD_SLASH, tx, ty, toward, 0.7f * FX_SIZE, 60);
            break;
        case TECH_PRECISE_SHOT:
            ON(by); vfx_spawn(VFX_DECK, VFX_GLINT, mx, my, 0.0f, 0.5f * FX_SIZE, 0);
            ON(on); vfx_spawn(VFX_DECK, VFX_CRIT, tx, ty, 0.0f, 0.55f * FX_SIZE, 120);
            break;
        case TECH_SCATTER_SHOT:
            ON(by); vfx_spawn(VFX_DECK, VFX_SHOTGUN, mx, my, toward, 0.9f * FX_SIZE, 0);
            ON(on); vfx_spawn(VFX_DECK, VFX_SHRAPNEL, tx, ty, 0.0f, 0.35f * FX_SIZE, 80);
            break;
        case TECH_LEG_SWEEP:
            ON(on); vfx_spawn(VFX_DECK, VFX_KICK, tx, ty + 0.3f, toward, 0.8f * FX_SIZE, 0);
            ON(on); vfx_spawn(VFX_DECK, VFX_STAGGER, tx, ty, 0.0f, 0.6f * FX_SIZE, 80);
            break;
        case TECH_FLURRY:
            ON(by); vfx_spawn(VFX_DECK, VFX_FLURRY, fx + cosf(toward) * 0.5f, fy + sinf(toward) * 0.5f, toward,
                              (with ? 0.9f : 0.75f) * FX_SIZE, 0);
            for (int k = 0; k < (with ? 3 : 2); k++) {
                ON(on);
                vfx_spawn(VFX_DECK, VFX_HIT_SPARK, tx + frand_signed() * 0.2f, ty + frand_signed() * 0.2f, 0.0f,
                          0.4f * FX_SIZE, 70u + (Uint32)k * 80u);
            }
            break;
        case TECH_OPEN_VEIN:
            ON(on); vfx_spawn(VFX_DECK, VFX_BLOOD_SLASH, tx, ty, toward, 0.8f * FX_SIZE, 0);
            break;
        case TECH_LUNGE:
            ON(by); vfx_spawn(VFX_DECK, VFX_LANCE, fx - cosf(toward) * 0.4f, fy - sinf(toward) * 0.4f, toward, 0.9f * FX_SIZE, 0);
            ON(by); vfx_spawn(VFX_DECK, VFX_SPEAR, fx + cosf(toward) * 0.2f, fy + sinf(toward) * 0.2f, toward,
                              (with ? 1.0f : 0.85f) * FX_SIZE, 40);
            break;
        case TECH_CROSS_CUT:
            ON(on); vfx_spawn(VFX_DECK, VFX_X_SLASH, tx, ty, toward, 0.8f * FX_SIZE, 0);
            if (with) { ON(on); vfx_spawn(VFX_DECK, VFX_STAGGER, tx, ty, 0.0f, 0.6f * FX_SIZE, 150); }
            break;
        case TECH_GROUND_POUND:
            ON(by); vfx_spawn(VFX_DECK, VFX_GROUND_SLAM, fx, e->y1 + 0.8f, 0.0f, (with ? 1.2f : 0.9f) * FX_SIZE, 0);
            ON(by); vfx_spawn(VFX_DECK, VFX_SHOCKWAVE, fx, e->y1 + 0.8f, 0.0f, (with ? 1.3f : 1.0f) * FX_SIZE, 60);
            break;
        case TECH_SKULL_CRACK:
            ON(on); vfx_spawn(VFX_DECK, VFX_POMMEL, tx, ty - 0.15f, 0.0f, 0.7f * FX_SIZE, 0);
            break;
        case TECH_UPPERCUT:
            ON(on); vfx_spawn(VFX_DECK, VFX_UPPERCUT, tx, ty + 0.4f, 0.0f, 0.8f * FX_SIZE, 0);
            ON(on); vfx_spawn(VFX_DECK, VFX_LAUNCHER, tx, e->y0 + 0.9f, 0.0f, 0.7f * FX_SIZE, 60);
            break;
        case TECH_PALM_STRIKE:
            ON(by); vfx_spawn(VFX_DECK, VFX_PALM, fx + cosf(toward) * 0.3f, fy + sinf(toward) * 0.3f, toward,
                              (with ? 1.0f : 0.85f) * FX_SIZE, 0);
            break;
        case TECH_DOUBLE_TAP:
            ON(by); vfx_spawn(VFX_DECK, VFX_GLINT, mx, my, 0.0f, 0.35f * FX_SIZE, 0);
            break;
        case TECH_SUPPRESS:
            ON(by); vfx_spawn(VFX_DECK, VFX_GUN_SMOKE, mx, my, toward, 0.8f * FX_SIZE, 120);
            break;
        default: break;
    }
#undef ON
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
    hold_statuses();
}

void fight_draw_play_new(void) { play_new_effects(); }

/* What spells and specials have left on everyone, for as long as it lasts:
   kept going as effects on them (vfx_hold), so both views show them. Stars
   over anyone knocked cold or dazed, a swirl over anyone too scared to fight. */
#define STATUS_HOLD_MS 150u
static void hold_statuses(void) {
    if (!combat_active()) return;
    float cx, cy;
    if (combat_cloud(&cx, &cy))
        vfx_hold(VFX_DECK, VFX_POISON_CLOUD, ANCHOR_CLOUD + session_current(), 0.0f, 0.0f, 0.85f * FX_SIZE, STATUS_HOLD_MS);
    int base = session_current() * 100;
    for (int i = 0; i < combat_fighter_count() && i < ANCHOR_HANDS; i++) {
        const Fighter* f = combat_fighter(i);
        if (f->gone) continue;
        int id = base + i;
        if (f->down == DOWN_OUT) { vfx_hold(VFX_DECK, VFX_STUN_STARS, id, 0.0f, 0.1f, 0.8f * FX_SIZE, STATUS_HOLD_MS); continue; }
        if (f->down != DOWN_NOT) continue;
        if (f->afraid > 0.0f)     vfx_hold(VFX_DECK, VFX_AFRAID,     id, 0.0f, -0.6f, 0.8f * FX_SIZE, STATUS_HOLD_MS);
        if (f->stun > 0.6f)       vfx_hold(VFX_DECK, VFX_STUN_STARS, id, 0.0f, -0.65f, 0.7f * FX_SIZE, STATUS_HOLD_MS);
        if (f->calm > 0.0f)       vfx_hold(VFX_DECK, VFX_CHARMED,    id, 0.0f, -0.7f, 0.8f * FX_SIZE, STATUS_HOLD_MS);
        if (f->enraged > 0.0f)    vfx_hold(VFX_DECK, VFX_BERSERK,    id, 0.0f, 0.6f, 0.8f * FX_SIZE, STATUS_HOLD_MS);
        if (f->slowed > 0.0f)     vfx_hold(VFX_DECK, VFX_SLOWED,     id, 0.0f, 0.55f, 0.7f * FX_SIZE, STATUS_HOLD_MS);
        if (f->bleeding > 0.0f)   vfx_hold(VFX_DECK, VFX_BLEEDING,   id, 0.0f, 0.45f, 0.7f * FX_SIZE, STATUS_HOLD_MS);
        if (f->burning > 0.0f)    vfx_hold(VFX_DECK, VFX_BURNING,    id, 0.0f, 0.55f, 0.7f * FX_SIZE, STATUS_HOLD_MS);
        if (f->regen_left > 0)    vfx_hold(VFX_DECK, VFX_REGEN,      id, 0.0f, 0.55f, 0.7f * FX_SIZE, STATUS_HOLD_MS);
        if (f->ward > 0)          vfx_hold(VFX_DECK, VFX_AEGIS,      id, 0.0f, 0.0f, 0.9f * FX_SIZE, STATUS_HOLD_MS);
        if (f->held > 0.0f)       vfx_hold(VFX_DECK, VFX_WATER_PRISON, id, 0.0f, 0.0f, 0.9f * FX_SIZE, STATUS_HOLD_MS);
        else if (f->rooted > 0.0f && f->slowed >= f->rooted)
                                  vfx_hold(VFX_DECK, VFX_FROZEN,     id, 0.0f, 0.5f, 0.8f * FX_SIZE, STATUS_HOLD_MS);
        else if (f->rooted > 0.0f) vfx_hold(VFX_DECK, VFX_VINE_SNARE, id, 0.0f, 0.55f, 0.8f * FX_SIZE, STATUS_HOLD_MS);
    }
}

static void draw_effects(SDL_Renderer* r, TTF_Font* font) {
    play_new_effects();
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

void fight_draw_aim(SDL_Renderer* r, int weapon, int x, int y, float angle) {
    (void)weapon;
    // A sight a little way out, the way you aim.
    int cx, cy;
    tile_center(x, y, &cx, &cy);
    cy -= (int)(TILE_SCREEN * (0.5f - BODY_Y));
    float c = cosf(angle), s = sinf(angle);
    SDL_SetRenderDrawColor(r, 255, 240, 210, 235);
    for (int k = 0; k < 4; k++) {
        float t0 = TILE_SCREEN * (0.75f + 0.38f * k), t1 = t0 + TILE_SCREEN * 0.22f;
        thick_line(r, cx + (int)(c * t0), cy + (int)(s * t0), cx + (int)(c * t1), cy + (int)(s * t1), 5);
    }
    int rx = cx + (int)(c * TILE_SCREEN * 2.6f), ry = cy + (int)(s * TILE_SCREEN * 2.6f), h = TILE_SCREEN / 5;
    for (int k = 0; k < 3; k++) {
        SDL_Rect ring = { rx - h - k, ry - h - k, 2 * (h + k), 2 * (h + k) };
        SDL_RenderDrawRect(r, &ring);
    }
}

void fight_draw_overlay(SDL_Renderer* r, TTF_Font* font, FightView view) {
    const Fighter* you = combat_fighter(0);
    if (!you) return;

    if (view == FIGHT_VIEW_PLAY && you->down == DOWN_NOT)
        fight_draw_aim(r, you->weapon, you->x, you->y, combat_player_aim_angle());

    for (int i = 0; i < combat_fighter_count(); i++) {
        const Fighter* f = combat_fighter(i);
        if (f->down == DOWN_NOT && !f->gone) draw_fighter_bars(r, f, i == 0);
    }
    draw_effects(r, font);
}

void fight_draw_hud(SDL_Renderer* r, TTF_Font* font, int health, int health_max,
                    int fatigue, int fatigue_max, int psi, int psi_max, const char* keys) {
    int th = TTF_FontHeight(font);
    const int w = ui_narrow() ? 220 : 300, h = 12, gap = 8, pad = 16;
    int x = 24, y = VIEW_HEIGHT - 40 - 3 * (h + gap) - (keys && keys[0] ? th + 18 : 0);
    SDL_Rect back = { x - pad, y - pad, w + 2 * pad + 90, 3 * (h + gap) - gap + 2 * pad };
    skin_panel(r, back, SKIN_FRAME, 200);
    SDL_Color dark = { 20, 20, 24, 220 };
    const struct { const char* name; int v, m; SDL_Color c; } rows[3] = {
        { "HP",  health,  health_max,  { 110, 220, 120, 255 } },
        { "FAT", fatigue, fatigue_max, { 240, 200, 90, 255 } },
        { "PSI", psi,     psi_max,     { 170, 120, 255, 255 } },
    };
    for (int i = 0; i < 3; i++) {
        int ry = y + i * (h + gap);
        bar(r, x + 70, ry, w, h, rows[i].m > 0 ? (float)rows[i].v / rows[i].m : 0.0f, rows[i].c, dark);
        draw_text(r, font, rows[i].name, x, ry + h / 2 - th / 2, rows[i].c, 0);
    }
    if (keys && keys[0]) {
        int tw = 0, hh = 0;
        TTF_SizeText(font, keys, &tw, &hh);
        SDL_Rect kb = { x - pad, VIEW_HEIGHT - 32 - th - 8, tw + 2 * pad, th + 14 };
        skin_panel(r, kb, SKIN_FRAME, 200);
        draw_text(r, font, keys, x, VIEW_HEIGHT - 32 - th - 1, (SDL_Color){ 220, 220, 228, 255 }, 0);
    }
}

void fight_draw_drops(void) {
    float x, y;
    for (int i = 0; i < loot_slots(); i++)
        if (loot_drop(i, &x, &y, NULL)) vfx_hold(VFX_DECK, VFX_LOOT_GLINT, ANCHOR_DROP + i, 0.0f, -0.1f, 0.6f * FX_SIZE, 150);
}

static Icon drop_icon(const BagItem* it) {
    if (it->kind == BAG_EMPTY) return ICON_CREDITS;
    if (it->kind == LOOT_FOOD) return food_def((Food)it->type)->drink ? ICON_POTION : ICON_DISH;
    if (it->kind == BAG_WEAPON) return icon_for_weapon(it->type);
    if (it->kind == BAG_ARMOR)  return icon_for_armor(it->type);
    return ICON_GEARS;   // salvage
}

void fight_draw_drop_icons(SDL_Renderer* r) {
    float x, y;
    BagItem it;
    int size = TILE_SCREEN / 2;
    for (int i = 0; i < loot_slots(); i++) {
        if (!loot_drop(i, &x, &y, &it)) continue;
        int sx, sy;
        station_draw_tile_to_screen(x, y, &sx, &sy);
        // Credits gold; the rest as it is.
        SDL_Color c = it.kind == BAG_EMPTY ? (SDL_Color){ 255, 205, 60, 255 } : (SDL_Color){ 235, 235, 235, 255 };
        skin_icon(r, drop_icon(&it), sx + TILE_SCREEN / 2 - size / 2, sy + TILE_SCREEN - size - 4, size, c);
    }
}

void fight_draw_free_swing(int weapon, float x, float y, float a) {
    const WeaponDef* wd = weapon_def((Weapon)weapon);
    float cx = x + 0.5f, cy = y + BODY_Y;
    free_you = 1;
    int you = anchor_at(x, y);
    free_you = 0;
    if (wd->shape == ATTACK_SHOT) {
        // Down the line to whatever stops it.
        float ex, ey;
        combat_line_end(x, y, a, COMBAT_FLY_RANGE, &ex, &ey);
        ex += 0.5f; ey += BODY_Y;
        Uint32 ms = draw_shot((Weapon)weapon, cx, cy, ex, ey, 0, you);
        draw_impact((Weapon)weapon, cx, cy, ex, ey, ms, 0.6f, -1);
    } else {
        draw_swing((Weapon)weapon, cx, cy, a, you);
    }
}

void fight_draw_free_charge(int ability, float x, float y) {
    Effect e;
    memset(&e, 0, sizeof(e));
    e.kind = FX_CHARGE;
    e.x0 = x; e.y0 = y;
    e.ability = ability;
    e.weapon = -1;
    free_you = 1;   // in your hands
    play(&e);
    free_you = 0;
}

void fight_draw_free_tech(int tech, int weapon, int with, float x, float y, float a) {
    const TechniqueDef* d = technique_def((Technique)tech);
    // At no one: the swing or shot into the air, and the special's own look a step out (or round you).
    if (weapon_def((Weapon)weapon)->shape == ATTACK_SHOT && d->aim == TECH_AIM_REACH) fight_draw_free_swing(weapon, x, y, a);
    Effect e;
    memset(&e, 0, sizeof(e));
    e.kind = FX_TECH;
    e.x1 = x; e.y1 = y;
    e.x0 = d->aim == TECH_AIM_AROUND ? x : x + cosf(a);
    e.y0 = d->aim == TECH_AIM_AROUND ? y : y + sinf(a);
    e.ability = tech;
    e.landed = (unsigned char)with;
    e.weapon = weapon;
    free_you = 1;
    play(&e);
    free_you = 0;
}

void fight_draw_free_blink(float x, float y, float tx, float ty) {
    Effect e;
    memset(&e, 0, sizeof(e));
    e.kind = FX_BLINK;
    e.x0 = tx; e.y0 = ty;
    e.x1 = x;  e.y1 = y;
    e.ability = ABILITY_BLINK;
    e.weapon = -1;
    free_you = 1;
    play(&e);
    free_you = 0;
}

void fight_draw_free_cast(int ability, float x, float y, float tx, float ty) {
    Effect e;
    memset(&e, 0, sizeof(e));
    e.kind = FX_CAST;
    e.x0 = tx; e.y0 = ty;
    e.x1 = x;  e.y1 = y;
    e.ability = ability;
    e.landed = 1;
    e.weapon = -1;
    free_you = 1;   // yours go with you
    play(&e);
    free_you = 0;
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

void fight_draw_status(SDL_Renderer* r, TTF_Font* font, const char* status) {
    menu_status(r, font, status, VIEW_HEIGHT - 150);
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
