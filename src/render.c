#include <stdio.h>
#include "render.h"
#include "arms.h"
#include "shipfx.h"
#include "vfx.h"
#include "pixel.h"
#include "mining.h"
#include "fragment.h"
#include "camera.h"
#include "ore.h"
#include "station.h"
#include "ship.h"
#include "sprite.h"
#include "fleetart.h"
#include "rockart.h"
#include <SDL2/SDL_image.h>
#include <string.h>
#include "cave.h"
#include "mission.h"
#include "world.h"
#include "hull_shape.h"
#include <math.h>

#ifndef M_PI
#define M_PI 3.1415926535
#endif

// Stars live in one screen-sized tile that repeats forever. Scrolling the tile
// by a fraction of the camera gives parallax; wrapping makes the field endless.
#define STAR_PARALLAX_FAR  0.35f
#define STAR_PARALLAX_NEAR 0.80f

static float wrapf(float value, float span) {
    value = fmodf(value, span);
    return (value < 0.0f) ? value + span : value;
}

/* The starfield is one screen-sized tile repeated. A pinned pass draws into a
   target bigger than the screen, so the tile is laid down enough times to fill
   it -- otherwise the corners that rotate into view would be empty. */
static int star_tiles_x(void) {
    return (int)(camera_pass_width() / VIEW_WIDTH) + 1;
}
static int star_tiles_y(void) {
    return (int)(camera_pass_height() / VIEW_HEIGHT) + 1;
}

void draw_stars(SDL_Renderer* renderer, const Star stars[], int count) {
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255); // White

    float ox = camera_x() * STAR_PARALLAX_FAR;
    float oy = camera_y() * STAR_PARALLAX_FAR;
    int tx = star_tiles_x(), ty = star_tiles_y();

    for (int i = 0; i < count; i++) {
        float sx = wrapf(stars[i].x - ox, VIEW_WIDTH);
        float sy = wrapf(stars[i].y - oy, VIEW_HEIGHT);

        for (int gx = 0; gx < tx; gx++)
            for (int gy = 0; gy < ty; gy++)
                SDL_RenderDrawPointF(renderer, sx + gx * VIEW_WIDTH,
                                               sy + gy * VIEW_HEIGHT);
    }
}

void draw_streak_stars(SDL_Renderer* renderer, const StreakStar stars[], int count) {
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 180);

    float ox = camera_x() * STAR_PARALLAX_NEAR;
    float oy = camera_y() * STAR_PARALLAX_NEAR;

    // The trail runs opposite the camera's travel, so stars streak only while
    // the ship is actually moving and sit as points when it is still.
    float dx = -camera_delta_x() * STAR_PARALLAX_NEAR;
    float dy = -camera_delta_y() * STAR_PARALLAX_NEAR;

    int tx = star_tiles_x(), ty = star_tiles_y();

    for (int i = 0; i < count; i++) {
        float sx = wrapf(stars[i].x - ox, VIEW_WIDTH);
        float sy = wrapf(stars[i].y - oy, VIEW_HEIGHT);
        float scale = stars[i].length / 6.0f;   // longer stars streak further

        for (int gx = 0; gx < tx; gx++)
            for (int gy = 0; gy < ty; gy++) {
                float x = sx + gx * VIEW_WIDTH, y = sy + gy * VIEW_HEIGHT;
                SDL_RenderDrawLineF(renderer, x, y, x + dx * scale, y + dy * scale);
            }
    }
}


/* The pinned world pass. Everything in the world is drawn into a square target
   and then copied to the screen turned by the ship's heading, so one rotation
   does the work instead of every draw call learning about it. */
static SDL_Texture* pass_target = NULL;

// How finely the composite quad is diced; see world_pass_end.

/* How far the composite will turn the world. Kept here so anything drawn in
   the pass that has to stay square to the screen -- a status bar, say -- can
   pre-turn itself by the same amount the other way. */
static int   view_turning = 0;     // the 3D view's cells, which turn too
static float view_turn = 0.0f;

float world_pass_turn(void) {
    return view_turning ? view_turn : 0.0f;
}

void render_set_view_turn(int on, float turn) {
    view_turning = on;
    view_turn = turn;
}

/* A bar that reads level and sits `lift` above (cx, cy) on screen, however
   the pinned camera has turned the world: the background, then the `ratio`
   share of it filled from the left. Both share one frame, so a part-full bar
   never slides off its background. */
static void draw_level_bar(SDL_Renderer* renderer, float cx, float cy, float lift,
                           float w, float h, float ratio, SDL_Color bg, SDL_Color fg) {
    float turn = world_pass_turn();
    float ca = cosf(-turn), sa = sinf(-turn);

    // Screen-space offsets, turned back into the world pass.
    #define PLACE(ox, oy, outx, outy) do {          \
        float sx_ = (ox), sy_ = (oy);               \
        outx = cx + sx_ * ca - sy_ * sa;            \
        outy = cy + sx_ * sa + sy_ * ca;            \
    } while (0)

    for (int layer = 0; layer < 2; layer++) {
        float x0 = -w / 2.0f;
        float x1 = (layer == 0) ? w / 2.0f : x0 + w * ratio;
        if (x1 <= x0) continue;
        float y0 = -lift - h, y1 = -lift;
        SDL_Color c = (layer == 0) ? bg : fg;

        float lx[4] = { x0, x1, x1, x0 };
        float ly[4] = { y0, y0, y1, y1 };
        SDL_Vertex quad[4];
        for (int i = 0; i < 4; i++) {
            PLACE(lx[i], ly[i], quad[i].position.x, quad[i].position.y);
            quad[i].tex_coord.x = quad[i].tex_coord.y = 0.0f;
            quad[i].color = c;
        }
        const int order[6] = { 0, 1, 2, 0, 2, 3 };
        SDL_RenderGeometry(renderer, NULL, quad, 4, order, 6);
    }
    #undef PLACE
}

/* The flat views turned the whole world with the ship; space is seen from
   the cockpit now (view3d.c), so there is no pass to open. Kept for callers. */
void world_pass_begin(SDL_Renderer* renderer, float ship_angle) { (void)renderer; (void)ship_angle; }
void world_pass_end(SDL_Renderer* renderer) { (void)renderer; }

void render_shutdown(void) {
    if (pass_target) {
        SDL_DestroyTexture(pass_target);
        pass_target = NULL;
    }
}

static int hull_wireframe = 0;

void render_set_hull_wireframe(int on) { hull_wireframe = on ? 1 : 0; }
int  render_hull_is_wireframe(void)    { return hull_wireframe; }

/* The art of the hull being flown, or NULL when there is no ship to speak of. */

/* Weapon art comes with the weapon, not the hull: a cannon's rounds by its
   size, and every beam the Kla'ed ray. */
#define KLAED_SHOTS "assets/Foozle_2DS0012_Void_EnemyFleet_1/Kla'ed/Projectiles/PNGs/Kla'ed - "
static const SpriteSheet ROUND_ART[4] = {
    { KLAED_SHOTS "Bullet.png",      4, 16, 4, 55 },
    { KLAED_SHOTS "Bullet.png",      4, 16, 4, 55 },
    { KLAED_SHOTS "Big Bullet.png",  8, 16, 4, 55 },
    { KLAED_SHOTS "Torpedo.png",    11, 32, 3, 70 },
};
static const SpriteSheet RAY_ART = { KLAED_SHOTS "Ray.png", 18, 38, 4, 45 };
static const SDL_Color BEAM_LASER_TINT = { 255, 200, 110, 255 };

static float beam_width_for(int size) { return BEAM_SCALE * (0.85f + 0.15f * (size < 1 ? 1 : size)); }
// The beam laser's is a narrower, hotter line than a mining beam's.
static float beam_laser_width(int size) { return BEAM_SCALE * (0.5f + 0.12f * (size < 1 ? 1 : size)); }

/* Loads one of a class's sheets, honouring the wireframe override. */
static SDL_Texture* sheet_texture(SDL_Renderer* renderer, const SpriteSheet* sheet) {
    if (hull_wireframe || !sheet || !sheet->path) return NULL;
    return sprite_load(renderer, sheet->path);
}

// A shield envelope over the hull, fading as the charge is spent so you can
// see it holding. The art flickers on its own loop; the circle is the fallback.
static void draw_player_shield_bubble(SDL_Renderer* renderer, float cx, float cy,
                                      float angle) {
    int capacity = ship_shield_capacity();
    if (capacity <= 0 || ship_shield() <= 0) return;

    float strength = (float)ship_shield() / (float)capacity;

    const SpriteSheet* env_art = ship_is_owned() ? ship_look_shield(ship_look_of(ship_get())) : NULL;
    SDL_Texture* envelope = env_art && env_art->path ? sheet_texture(renderer, env_art) : NULL;
    if (envelope) {
        int frame = sprite_frame_at(SDL_GetTicks(), 0,
                                    env_art->frames, env_art->frame_ms);
        SDL_Color fade = { 255, 255, 255, (Uint8)(70 + 185 * strength) };
        sprite_draw_frame(renderer, envelope,
                          env_art->frame_w, env_art->frame_h, frame,
                          cx, cy, PIXEL_SCALE, angle, fade);
        return;
    }

    SDL_SetRenderDrawColor(renderer, 110, 190, 255, (Uint8)(60 + 140 * strength));

    const int segments = 24;
    float radius = 26.0f;
    for (int i = 0; i < segments; i++) {
        float a1 = 2.0f * (float)M_PI * i / segments;
        float a2 = 2.0f * (float)M_PI * (i + 1) / segments;
        SDL_RenderDrawLineF(renderer,
            cx + cosf(a1) * radius, cy + sinf(a1) * radius,
            cx + cosf(a2) * radius, cy + sinf(a2) * radius);
    }
}

/* Thrusters: the hull's engine flame on a forward burn, and short cuts of the
   same flame from the nose and flanks for strafing, backing off and turning.
   `fwd`, `side` and `turn` are what is being asked of them, -1..1: side is
   toward the starboard beam, turn is clockwise. */
typedef struct { float u, v, dx, dy; } Jet;
static const Jet JETS[6] = {
    { 0.25f, 0.12f, -1.0f, 0.0f }, { 0.75f, 0.12f, 1.0f, 0.0f },   // the nose's flanks
    { 0.10f, 0.80f, -1.0f, 0.0f }, { 0.90f, 0.80f, 1.0f, 0.0f },   // the stern's flanks
    { 0.38f, 0.00f,  0.0f, -1.0f }, { 0.62f, 0.00f, 0.0f, -1.0f }, // the nose, forward
};

static float push(float v) { return v > 0.0f ? v : 0.0f; }

static void draw_thrusters_on(SDL_Renderer* r, HullShape* h, float cx, float cy, float scale,
                              float angle, float fwd, float side, float turn, int size, Uint32 now) {
    if (!h || !h->engine_path || hull_wireframe) return;
    SDL_Texture* engine = sprite_load(r, h->engine_path);
    if (!engine) return;
    if (size < 1) size = 1;
    int frame = (int)((now / 70) % (Uint32)h->engine_frames);
    float fullness = 0.55f + 0.15f * size;   // bigger thrusters, a fuller flame

    if (fwd > 0.05f) {
        float k = fwd > 1.0f ? 1.0f : fwd;
        sprite_draw_frame(r, engine, h->fw, h->fh, frame, cx, cy, scale, angle,
                          (SDL_Color){ 255, 255, 255, (Uint8)(255 * k * fullness) });
    }

    float fire[6] = {
        push(side) + push(turn),  push(-side) + push(-turn),
        push(side) + push(-turn), push(-side) + push(turn),
        push(-fwd),               push(-fwd),
    };
    // Where the jets sit on this hull, worked out once: out to its edge the
    // way each points, so none is hidden under the hull.
    if (!h->jets_found) {
        for (int j = 0; j < 6; j++) {
            float ox, oy;
            hull_shape_point(h, JETS[j].u, JETS[j].v, &ox, &oy);
            float ax = ox + h->fw / 2.0f, ay = oy + h->fh / 2.0f;
            for (int step = 0; step < h->fw; step++) {
                if (!hull_shape_solid(h, (int)(ax + JETS[j].dx), (int)(ay + JETS[j].dy))) break;
                ax += JETS[j].dx; ay += JETS[j].dy;
            }
            h->jet[j][0] = ax - h->fw / 2.0f;
            h->jet[j][1] = ay - h->fh / 2.0f;
        }
        h->jets_found = 1;
    }
    // The leftmost exhaust of the engine art, for a single small jet.
    SDL_Rect cut = h->flame;
    if (cut.w > cut.h) cut.w = cut.h;
    cut.x += h->full_frames[(now / 70) & 1] * h->fw;
    float t = angle + 1.5707963f, c = cosf(t), sn = sinf(t);
    float js = scale * (0.50f + 0.12f * size);
    for (int j = 0; j < 6; j++) {
        if (fire[j] < 0.08f) continue;
        float k = fire[j] > 1.0f ? 1.0f : fire[j];
        float ox = h->jet[j][0], oy = h->jet[j][1];
        float px = cx + (ox * c - oy * sn) * scale, py = cy + (ox * sn + oy * c) * scale;
        float dx = JETS[j].dx * c - JETS[j].dy * sn, dy = JETS[j].dx * sn + JETS[j].dy * c;
        float len = cut.h * js * (0.6f + 0.4f * k);
        sprite_draw_region(r, engine, cut, px + dx * len / 2, py + dy * len / 2,
                           js, atan2f(dy, dx) + 3.1415927f,
                           (SDL_Color){ 255, 255, 255, (Uint8)(235 * k) });
    }
}

static void draw_thrusters(SDL_Renderer* r, int look, float cx, float cy, float scale,
                           float angle, float fwd, float side, float turn, int size, Uint32 now) {
    draw_thrusters_on(r, hull_shape(r, look), cx, cy, scale, angle, fwd, side, turn, size, now);
}

void draw_other_ship(SDL_Renderer* renderer, const PlayerShip* ship, int look) {
    float cx = ship->x + ship->width / 2.0f - camera_x();
    float cy = ship->y + ship->height / 2.0f - camera_y();
    const SpriteSheet* art = look >= 0 ? ship_look_hull(look) : NULL;
    SDL_Texture* hull = art ? sheet_texture(renderer, art) : NULL;
    if (!hull) {   // a plain marker, so they are never lost
        SDL_SetRenderDrawColor(renderer, 120, 220, 255, 255);
        SDL_FRect box = { cx - ship->width / 2.0f, cy - ship->height / 2.0f, (float)ship->width, (float)ship->height };
        SDL_RenderDrawRectF(renderer, &box);
        return;
    }
    draw_thrusters(renderer, look, cx, cy, PIXEL_SCALE, ship->angle,
                   ship->jet_fwd, ship->jet_side, ship->jet_turn, 1, SDL_GetTicks());
    sprite_draw_frame(renderer, hull, art->frame_w, art->frame_h, 0, cx, cy, PIXEL_SCALE, ship->angle,
                      (SDL_Color){ 255, 255, 255, 255 });
}

void draw_player_ship(SDL_Renderer* renderer, const PlayerShip* player) {
    float cx = player->x + player->width / 2.0f - camera_x();
    float cy = player->y + player->height / 2.0f - camera_y();
    float w = player->width;
    float h = player->height;
    float a = player->angle;

    // The hull is a sprite when the art is there and the wireframe when it is
    // not, so a missing or unreadable file costs a log line, not a black screen.
    const SpriteSheet* art = ship_is_owned() ? ship_look_hull(ship_look_of(ship_get())) : NULL;
    SDL_Texture* hull = art ? sheet_texture(renderer, art) : NULL;
    if (hull) {
        draw_thrusters(renderer, ship_look_of(ship_get()), cx, cy, PIXEL_SCALE, a,
                       player->jet_fwd, player->jet_side, player->jet_turn,
                       ship_get()->thruster.size, SDL_GetTicks());
        // Cloaked, only a ghost of it shows.
        SDL_Color tint = arms_cloaked() ? (SDL_Color){ 170, 210, 255, 70 } : (SDL_Color){ 255, 255, 255, 255 };
        sprite_draw_frame(renderer, hull, art->frame_w, art->frame_h, 0,
                          cx, cy, PIXEL_SCALE, a, tint);
        if (arms_last_fire())
            shipfx_draw_firing(renderer, art->path, 0, cx, cy, PIXEL_SCALE, a,
                               SDL_GetTicks() - arms_last_fire(), tint);
        draw_player_shield_bubble(renderer, cx, cy, a);
        return;
    }

    SDL_FPoint corners[4] = {
        { -w/2, -h/2 }, { w/2, -h/2 }, { w/2, h/2 }, { -w/2, h/2 }
    };

    for (int i = 0; i < 4; i++) {
        float x = corners[i].x;
        float y = corners[i].y;
        corners[i].x = cosf(a) * x - sinf(a) * y + cx;
        corners[i].y = sinf(a) * x + cosf(a) * y + cy;
    }

    // A prow on the leading edge. The hull box is symmetric, and under the
    // Newtonian model where the nose points is where a burn takes you, so the
    // front has to be readable at a glance.
    SDL_FPoint nose = { w / 2.0f + PLAYER_NOSE_LENGTH, 0.0f };
    {
        float x = nose.x, y = nose.y;
        nose.x = cosf(a) * x - sinf(a) * y + cx;
        nose.y = sinf(a) * x + cosf(a) * y + cy;
    }

    SDL_SetRenderDrawColor(renderer, 0, 255, 0, 255);
    for (int i = 0; i < 4; i++) {
        SDL_RenderDrawLineF(renderer, corners[i].x, corners[i].y,
                            corners[(i+1)%4].x, corners[(i+1)%4].y);
    }

    // corners 1 and 2 are the two front corners, in hull-local terms.
    SDL_RenderDrawLineF(renderer, corners[1].x, corners[1].y, nose.x, nose.y);
    SDL_RenderDrawLineF(renderer, corners[2].x, corners[2].y, nose.x, nose.y);

    draw_player_shield_bubble(renderer, cx, cy, a);
}


/* A rock, drawn from its mineral's art. The sprite is a big square frame with
   the stone sitting in the middle of it, so it is scaled by how much of that
   frame the stone actually covers -- measured per image -- so every rock comes
   out the size of the circle it collides as. */
static int draw_asteroid_art(SDL_Renderer* renderer, const Asteroid* rock,
                             float cx, float cy) {
    const SpriteSheet* art = rock_art(rock->dominant_ore, rock->art);
    SDL_Texture* texture = sheet_texture(renderer, art);
    if (!texture) return 0;

    float frame = (art->frame_w > 0) ? (float)art->frame_w : 700.0f;
    float scale = (rock->radius * 2.0f) / (frame * rock_ink_fraction(art));

    sprite_draw_frame(renderer, texture, art->frame_w, art->frame_h, 0,
                      cx, cy, scale, rock->angle,
                      (SDL_Color){ 255, 255, 255, 255 });
    return 1;
}

void draw_asteroids(SDL_Renderer* renderer, Asteroid asteroids[], int acount) {
    float ox = camera_x(), oy = camera_y();

    for (int i = 0; i < acount; i++) {
        if (!asteroids[i].alive) continue;

        float ax = asteroids[i].x - ox;
        float ay = asteroids[i].y - oy;

        int drawn = draw_asteroid_art(renderer, &asteroids[i], ax, ay);

        SDL_Color tint = ore_color(asteroids[i].dominant_ore);
        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, 255);

        // Draw jagged outline
        for (int j = 0; !drawn && j < asteroids[i].vertex_count; j++) {
            int next = (j + 1) % asteroids[i].vertex_count;
            SDL_RenderDrawLineF(
                renderer,
                ax + asteroids[i].outline[j].x,
                ay + asteroids[i].outline[j].y,
                ax + asteroids[i].outline[next].x,
                ay + asteroids[i].outline[next].y
            );
        }

        // Draw health bar if mining beam is active
        if (asteroids[i].being_mined) {
            float health_ratio = 1.0f - (float)asteroids[i].hits_taken / (float)asteroids[i].hits_required;
            if (health_ratio < 0.0f) health_ratio = 0.0f;

            draw_level_bar(renderer, ax, ay, asteroids[i].radius + 10.0f,
                           asteroids[i].radius * 2.0f, 4.0f, health_ratio,
                           (SDL_Color){ 60, 60, 60, 255 },
                           (SDL_Color){ 255, 255, 255, 255 });
        }
    }
}


/****** old no health bar *****
void draw_asteroids(SDL_Renderer* renderer, const Asteroid asteroids[], int count) {
    SDL_SetRenderDrawColor(renderer, 110, 102, 95, 255);
    for (int i = 0; i < count; i++) {
        if (!asteroids[i].alive) continue;
        for (int dy = -asteroids[i].radius; dy <= asteroids[i].radius; dy++) {
            int dx = (int)sqrtf(asteroids[i].radius * asteroids[i].radius - dy * dy);
            int cx = (int)asteroids[i].x;
            int cy = (int)asteroids[i].y;
            SDL_RenderDrawLine(renderer, cx - dx, cy + dy, cx + dx, cy + dy);
        }
    }
}
*/


void draw_projectiles(SDL_Renderer* renderer, const Projectile projectiles[], int count) {
    Uint32 now = SDL_GetTicks();

    for (int i = 0; i < count; i++) {
        if (!projectiles[i].alive) continue;

        float x = projectiles[i].x - camera_x();
        float y = projectiles[i].y - camera_y();

        // Skip drawing if way offscreen. The bound is the pass extent, not the
        // screen: under a pinned camera the world is drawn into a larger target
        // and screen bounds would clip a band right beside the ship.
        if (!camera_origin_pushed() &&
            (x < -20 || x > camera_pass_width() + 20 || y < -20 || y > camera_pass_height() + 20)) {
            continue;
        }

        // The player's cannon fires the Kla'ed bullet, animated from the frame
        // it was fired on so a stream of them ripples rather than blinking in
        // unison. Enemy fire keeps its red mark: whose shot is whose has to
        // stay readable at a glance.
        /* Your rounds come from the hull you bought; everyone else's from the
           line they fly with. Either way the animation runs from the frame the
           shot was fired, so a stream of them ripples instead of blinking. */
        if (projectiles[i].owner == 0 && arms_draw_shot(renderer, &projectiles[i], x, y, now)) continue;
        const SpriteSheet* gun = (projectiles[i].owner == 0)
                               ? &ROUND_ART[projectiles[i].art & 3]
                               : fleet_cannon(projectiles[i].fleet);
        SDL_Texture* round = sheet_texture(renderer, gun);
        if (round) {
            int frame = sprite_frame_at(now, projectiles[i].spawn_time,
                                        gun->frames, gun->frame_ms);
            sprite_draw_frame(renderer, round, gun->frame_w, gun->frame_h, frame,
                              x, y, PROJECTILE_SCALE, projectiles[i].angle,
                              (SDL_Color){ 255, 255, 255, 255 });
            continue;
        }

        switch (projectiles[i].owner) {
            case 0:  SDL_SetRenderDrawColor(renderer, 50, 255, 50, 255);    break;
            case 1:  SDL_SetRenderDrawColor(renderer, 255, 50, 50, 255);    break;
            default: SDL_SetRenderDrawColor(renderer, 200, 200, 200, 255);  break;
        }

        SDL_FRect rect = { x - 2.5f, y - 2.5f, 5, 5 };
        SDL_RenderFillRectF(renderer, &rect);
    }
}


/* Draws an NPC hull, and says whether it managed to. Prospectors keep the
   random livery they have always had; raiders and patrols come in their own
   colours, so tinting those would only muddy which is which. */
static void draw_thrusters_on(SDL_Renderer* r, HullShape* h, float cx, float cy, float scale,
                              float angle, float fwd, float side, float turn, int size, Uint32 now);

static int draw_npc_hull(SDL_Renderer* renderer, FleetArt fleet, int art, int flashy,
                         float cx, float cy, float angle, const SDL_Color* livery,
                         const float jet[3], Uint32 fired_at) {
    const FleetHull* design = fleet_hull(fleet, art);
    const char* path = flashy ? sprite_flashy(design->sheet.path) : design->sheet.path;
    SDL_Texture* texture = hull_wireframe ? NULL : sprite_load(renderer, path);
    if (!texture) return 0;

    // Its thrusters, under the hull: main engine, flanks and nose.
    if (jet)
        draw_thrusters_on(renderer, hull_shape_for(renderer, design->sheet.path, design->sheet.frame_w,
                                                   design->sheet.frame_h, design->engine),
                          cx, cy, PIXEL_SCALE, angle, jet[0], jet[1], jet[2], 1, SDL_GetTicks());

    SDL_Color tint = livery ? (SDL_Color){ livery->r, livery->g, livery->b, 255 }
                            : (SDL_Color){ 255, 255, 255, 255 };
    sprite_draw_frame(renderer, texture, design->sheet.frame_w, design->sheet.frame_h,
                      0, cx, cy, PIXEL_SCALE, angle, tint);
    // Its guns working, for a moment after it fires.
    if (fired_at && SDL_GetTicks() >= fired_at)
        shipfx_draw_firing(renderer, design->sheet.path, flashy, cx, cy, PIXEL_SCALE, angle,
                           SDL_GetTicks() - fired_at, tint);
    return 1;
}

void draw_enemy(SDL_Renderer* renderer, const Enemy* enemy) {
    if (!enemy->alive) return;

    SDL_Color tint = enemy->color;
    if (tint.a == 0) tint = (SDL_Color){ 255, 60, 60, 255 };   // legacy fallback

    {
        // Prospectors in their livery, patrols in their station's colour;
        // raiders as their art comes.
        int painted = enemy->faction == FACTION_CIVILIAN || enemy->faction == FACTION_POLICE;
        const SDL_Color* livery = painted ? &tint : NULL;
        // Out of control, the hull flickers with fire.
        SDL_Color burning = { 255, 150, 90, 255 };
        if (enemy->type == ENEMY_CRIPPLED && (SDL_GetTicks() / 70) % 3 == 0) livery = &burning;
        if (draw_npc_hull(renderer, (FleetArt)enemy->fleet, enemy->art, enemy->flashy,
                          enemy->x - camera_x(), enemy->y - camera_y(),
                          enemy->angle, livery, enemy->jet, enemy->last_shot_time))
            return;
    }

    // A prospector that fought back is still a prospector: it flies the hunting
    // AI but keeps the boxy civilian hull it had before.
    if (enemy->faction == FACTION_CIVILIAN) {
        float cx = enemy->x - camera_x();
        float cy = enemy->y - camera_y();
        float w = 22.0f, h = 13.0f;
        float a = enemy->angle;

        SDL_FPoint corners[4] = {
            { -w/2, -h/2 }, { w/2, -h/2 }, { w/2, h/2 }, { -w/2, h/2 }
        };
        for (int i = 0; i < 4; i++) {
            float x = corners[i].x, y = corners[i].y;
            corners[i].x = cosf(a) * x - sinf(a) * y + cx;
            corners[i].y = sinf(a) * x + cosf(a) * y + cy;
        }

        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, 255);
        for (int i = 0; i < 4; i++)
            SDL_RenderDrawLineF(renderer, corners[i].x, corners[i].y,
                                corners[(i+1)%4].x, corners[(i+1)%4].y);
        return;
    }

    // Without art: an octagon for the heavy hulls, a triangle for the rest.
    if (enemy->max_health > ENEMY_BASIC_HEALTH && enemy->faction == FACTION_PIRATE) {
        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, 255);

        const int sides = 8;
        const float radius = 24.0f;
        float cx = enemy->x - camera_x();
        float cy = enemy->y - camera_y();

        for (int i = 0; i < sides; i++) {
            float a1 = 2 * M_PI * i / sides;
            float a2 = 2 * M_PI * (i + 1) / sides;
            SDL_RenderDrawLineF(
                renderer,
                cx + cosf(a1) * radius, cy + sinf(a1) * radius,
                cx + cosf(a2) * radius, cy + sinf(a2) * radius
            );
        }
    }
    else {


        float x = enemy->x - camera_x();
        float y = enemy->y - camera_y();
        float angle = enemy->angle;

        float size = 10.0f;

        // Calculate triangle points
        float tip_x = x + cosf(angle) * size;
        float tip_y = y + sinf(angle) * size;

        float left_x = x + cosf(angle + 2.5f) * size;
        float left_y = y + sinf(angle + 2.5f) * size;

        float right_x = x + cosf(angle - 2.5f) * size;
        float right_y = y + sinf(angle - 2.5f) * size;

        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, 255);
        SDL_RenderDrawLineF(renderer, tip_x, tip_y, left_x, left_y);
        SDL_RenderDrawLineF(renderer, left_x, left_y, right_x, right_y);
        SDL_RenderDrawLineF(renderer, right_x, right_y, tip_x, tip_y);
    }
}

/***** Old rectangle *****
void draw_enemy(SDL_Renderer* renderer, const Enemy* enemy) {
    if (!enemy->alive) return;
    SDL_SetRenderDrawColor(renderer, 255, 0, 0, 255);
    SDL_Rect rect = { (int)enemy->x - 10, (int)enemy->y - 10, 20, 20 };
    SDL_RenderFillRect(renderer, &rect);
}
*/

/* A mining beam: the ray tile laid end to end from the muzzle to whatever it
   found. Each tile is a frame further along the loop, so the pattern crawls
   outward and the beam reads as pouring rather than sitting there. Falls back
   to the plain line when the art is missing. */
/* A beam that narrows from `w0` at its start to `w1` at its end, as one
   reaching away from you does. Its tiles shrink with it, so it keeps the
   art's grain all the way out. */
static void draw_beam_tapered(SDL_Renderer* renderer, float x0, float y0, float x1, float y1,
                              SDL_Color tint, const SpriteSheet* beam, float w0, float w1) {
    SDL_Texture* ray = sheet_texture(renderer, beam);
    float dx = x1 - x0, dy = y1 - y0;
    float length = sqrtf(dx * dx + dy * dy);
    if (!ray || length < 1.0f) {
        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, tint.a);
        SDL_RenderDrawLineF(renderer, x0, y0, x1, y1);
        return;
    }
    /* One strip of quads, each one repeat of the art, its two ends as wide as
       the beam is there: so the edges run straight in to the far end rather
       than stepping. The art points up its frame, so its foot is at the guns. */
    float ux = dx / length, uy = dy / length, nx = -uy, ny = ux;
    int frames = beam->frames > 0 ? beam->frames : 1;
    int base = sprite_frame_at(SDL_GetTicks(), 0, frames, beam->frame_ms);
    /* Short pieces, each a slice of the art: `phase` is how far through the
       current repeat of it the beam has got, so the art keeps its own grain
       whatever the width, and the edges stay straight. */
    const float piece = 18.0f;   // screen pixels a slice, at most
    float start = 0.0f, phase = 0.0f;
    int repeat = 0;
    for (int i = 0; i < 400 && start < length; i++) {
        float wa = w0 + (w1 - w0) * (start / length);
        float span = beam->frame_h * wa;             // one repeat of the art, here
        if (span < 2.0f) span = 2.0f;
        float step = (1.0f - phase) * span;          // to the end of this repeat
        if (step > piece) step = piece;
        if (start + step > length) step = length - start;
        float end = start + step, dp = step / span;
        float wb = w0 + (w1 - w0) * (end / length);
        float ha = beam->frame_w * wa / 2.0f, hb = beam->frame_w * wb / 2.0f;
        int frame = (base + repeat) % frames;
        float u0 = (float)frame / frames, u1 = (float)(frame + 1) / frames;
        float v0 = 1.0f - phase, v1 = 1.0f - (phase + dp);
        float ax = x0 + ux * start, ay = y0 + uy * start, bx = x0 + ux * end, by = y0 + uy * end;
        SDL_Vertex q[4] = {
            { { ax - nx * ha, ay - ny * ha }, tint, { u0, v0 } },
            { { ax + nx * ha, ay + ny * ha }, tint, { u1, v0 } },
            { { bx + nx * hb, by + ny * hb }, tint, { u1, v1 } },
            { { bx - nx * hb, by - ny * hb }, tint, { u0, v1 } },
        };
        static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
        SDL_RenderGeometry(renderer, ray, q, 4, tri, 6);
        start = end;
        phase += dp;
        if (phase >= 0.999f) { phase = 0.0f; repeat++; }
    }
}

static void draw_hot_beam_tapered(SDL_Renderer* renderer, float x0, float y0, float x1, float y1,
                                  SDL_Color tint, float w0, float w1) {
    SDL_Texture* ray = sheet_texture(renderer, &RAY_ART);
    if (ray) SDL_SetTextureBlendMode(ray, SDL_BLENDMODE_ADD);
    draw_beam_tapered(renderer, x0, y0, x1, y1, tint, &RAY_ART, w0, w1);
    draw_beam_tapered(renderer, x0, y0, x1, y1, tint, &RAY_ART, w0 * 0.5f, w1 * 0.5f);   // the core
    if (ray) SDL_SetTextureBlendMode(ray, SDL_BLENDMODE_BLEND);
}

static void draw_beam_sheet(SDL_Renderer* renderer, float x0, float y0,
                            float x1, float y1, SDL_Color tint,
                            const SpriteSheet* beam, float width) {
    SDL_Texture* ray = sheet_texture(renderer, beam);
    if (!ray) {
        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, tint.a);
        SDL_RenderDrawLineF(renderer, x0, y0, x1, y1);
        return;
    }

    float dx = x1 - x0, dy = y1 - y0;
    float length = sqrtf(dx * dx + dy * dy);
    if (length < 1.0f) return;

    float angle = atan2f(dy, dx);
    float step = beam->frame_h * width;
    if (step < 1.0f) return;
    int tiles = (int)(length / step) + 1;
    if (tiles > 64) tiles = 64;            // a sane ceiling on a long beam

    int base = sprite_frame_at(SDL_GetTicks(), 0, beam->frames, beam->frame_ms);
    float ux = dx / length, uy = dy / length;

    for (int i = 0; i < tiles; i++) {
        float start = i * step;
        if (start >= length) break;
        float along = start + step / 2.0f;

        // The last tile is cut short, so the beam ends where it hits.
        float keep = (length - start) / step;
        sprite_draw_frame_tail(renderer, ray, beam->frame_w, beam->frame_h,
                               base + i, x0 + ux * along, y0 + uy * along,
                               width, angle, tint, keep);
    }
}

// A beam laser's burst: the ray laid on additively, so it burns bright.
static void draw_hot_beam(SDL_Renderer* renderer, float x0, float y0, float x1, float y1,
                          SDL_Color tint, float width) {
    SDL_Texture* ray = sheet_texture(renderer, &RAY_ART);
    if (ray) SDL_SetTextureBlendMode(ray, SDL_BLENDMODE_ADD);
    draw_beam_sheet(renderer, x0, y0, x1, y1, tint, &RAY_ART, width);
    draw_beam_sheet(renderer, x0, y0, x1, y1, tint, &RAY_ART, width * 0.5f);   // the core, brighter
    if (ray) SDL_SetTextureBlendMode(ray, SDL_BLENDMODE_BLEND);
}

// The player's own beam: the ray, as wide as the laser is big.
static void draw_beam(SDL_Renderer* renderer, float x0, float y0,
                      float x1, float y1, SDL_Color tint, int size) {
    draw_beam_sheet(renderer, x0, y0, x1, y1, tint, &RAY_ART, beam_width_for(size));
}

void draw_mining_beam(SDL_Renderer* renderer, const PlayerShip* player,
                      const Asteroid asteroids[], int acount,
                      const Enemy enemies[], int ecount) {
    if (player->mining_range <= 0.0f) return;

    float px = player->x + player->width / 2.0f - camera_x();
    float py = player->y + player->height / 2.0f - camera_y();

    // The auto-miner's beam, drawn softer so it reads apart from the aimed one.
    // It has no direction of its own, so it only shows once it has a rock.
    if (player->mining_auto) {
        MiningBeam beam = mining_trace_auto(player, asteroids, acount);
        if (beam.hit)
            draw_beam(renderer, px, py,
                      beam.end_x - camera_x() + (rand() % 10) - 5,
                      beam.end_y - camera_y() + (rand() % 10) - 5,
                      (SDL_Color){ 150, 200, 210, 200 }, player->mining_size);
    }

    // The aimed beam always draws, catching something or not.
    if (player->mining_manual) {
        MiningBeam beam = mining_trace_aimed(player, asteroids, acount,
                                             enemies, ecount, NULL, 0);
        draw_beam(renderer, px, py,
                  beam.end_x - camera_x() + (rand() % 10) - 5,
                  beam.end_y - camera_y() + (rand() % 10) - 5,
                  (SDL_Color){ 255, 255, 255, 255 }, player->mining_size);
    }
}

void draw_weapon_beam(SDL_Renderer* renderer, const PlayerShip* player,
                      const Asteroid asteroids[], int acount,
                      const Enemy enemies[], int ecount) {
    if (!player->beam_firing) return;
    PlayerShip probe = *player;
    probe.mining_range = BEAM_LASER_RANGE[player->beam_size & 3];
    MiningBeam beam = mining_trace_aimed(&probe, asteroids, acount, enemies, ecount, NULL, 0);
    float px = player->x + player->width / 2.0f - camera_x();
    float py = player->y + player->height / 2.0f - camera_y();
    // A hot red burst, flickering a little as it runs.
    SDL_Color tint = BEAM_LASER_TINT;
    tint.a = (Uint8)(200 + rand() % 56);
    draw_hot_beam(renderer, px, py, beam.end_x - camera_x(), beam.end_y - camera_y(),
                  tint, beam_laser_width(player->beam_size));
}

/* The same beams, for the 3D view: from the guns, out under the dashboard,
   to what they hit, each end put through the camera; the ray as wide as it
   would be where it lands, a little wider for the nearness. */
#define BEAM_NEAR_WIDTH 6.0f   // its width at the guns, times its usual
#define BEAM_MUZZLE 20.0f   // the guns, this far ahead of the hull's middle (under the dash)
static void projected_beam(SDL_Renderer* r, Vec3 from, float x1, float y1, float z1,
                           SDL_Color tint, float width, int hot) {
    CameraProjection a, b;
    Vec3 d = v3sub(v3(x1, y1, z1), from);
    float len = v3len(d);
    if (len <= BEAM_MUZZLE) return;
    from = v3add(from, v3scale(d, BEAM_MUZZLE / len));
    if (!camera_project(from.x, from.y, from.z, &a) || !camera_project(x1, y1, z1, &b)) return;
    /* Wide where it leaves the guns under the dash, narrowing out to where it
       lands, so it reads as reaching away. Never a slab, never a hair. */
    float w1 = width * b.scale * 0.5f;
    if (w1 > width * 1.2f) w1 = width * 1.2f;
    if (w1 < width * 0.35f) w1 = width * 0.35f;
    float w0 = width * BEAM_NEAR_WIDTH;
    if (w0 < w1) w0 = w1;
    if (hot) draw_hot_beam_tapered(r, a.sx, a.sy, b.sx, b.sy, tint, w0, w1);
    else     draw_beam_tapered(r, a.sx, a.sy, b.sx, b.sy, tint, &RAY_ART, w0, w1);
}

/* The NPC miners' working lasers, in the 3D view: from the hull to the near
   face of its rock, each end as wide as the distance makes it. */
void draw_npc_beams_projected(SDL_Renderer* r, const NpcMiner miners[], int count,
                              const Asteroid asteroids[], int acount) {
    for (int i = 0; i < count; i++) draw_npc_beam_projected(r, &miners[i], asteroids, acount);
}

void draw_npc_beam_projected(SDL_Renderer* r, const NpcMiner* m, const Asteroid asteroids[], int acount) {
    {
        if (!m->alive || m->target < 0 || m->target >= acount || !asteroids[m->target].alive) return;
        const Asteroid* rock = &asteroids[m->target];
        Vec3 from = v3(m->x, m->y, m->z), d = v3sub(v3(rock->x, rock->y, rock->z), from);
        float dist = v3len(d);
        if (dist < 1.0f || dist > NPC_BEAM_REACH + rock->radius) return;
        Vec3 to = v3add(from, v3scale(d, (dist - rock->radius * 0.9f) / dist));
        CameraProjection a, b;
        if (!camera_project(from.x, from.y, from.z, &a) || !camera_project(to.x, to.y, to.z, &b)) return;
        float w0 = BEAM_SCALE * a.scale * 0.5f, w1 = BEAM_SCALE * b.scale * 0.5f;
        if (w0 > BEAM_SCALE * 1.2f) w0 = BEAM_SCALE * 1.2f;
        if (w1 > BEAM_SCALE * 1.2f) w1 = BEAM_SCALE * 1.2f;
        if (w0 < BEAM_SCALE * 0.25f) w0 = BEAM_SCALE * 0.25f;
        if (w1 < BEAM_SCALE * 0.25f) w1 = BEAM_SCALE * 0.25f;
        SDL_Color livery = { m->color.r, m->color.g, m->color.b, 170 };
        draw_beam_tapered(r, a.sx, a.sy, b.sx + (rand() % 3) - 1, b.sy + (rand() % 3) - 1,
                          livery, fleet_beam((FleetArt)m->fleet), w0, w1);
    }
}

void draw_beams_projected(SDL_Renderer* renderer, const PlayerShip* player, int mining,
                          const Asteroid asteroids[], int acount, const Enemy enemies[], int ecount) {
    if (player->destroyed) return;
    // From the guns, a little under the eye.
    Vec3 guns = v3(player->x + player->width / 2.0f, player->y + player->height / 2.0f, player->z);
    if (mining && player->mining_range > 0.0f) {
        if (player->mining_auto) {
            MiningBeam beam = mining_trace_auto(player, asteroids, acount);
            if (beam.hit)
                projected_beam(renderer, guns, beam.end_x + (rand() % 3 - 1) * 0.5f,
                               beam.end_y + (rand() % 3 - 1) * 0.5f, beam.end_z, (SDL_Color){ 150, 200, 210, 200 },
                               beam_width_for(player->mining_size), 0);
        }
        if (player->mining_manual) {
            MiningBeam beam = mining_trace_aimed(player, asteroids, acount, enemies, ecount, NULL, 0);
            projected_beam(renderer, guns, beam.end_x + (rand() % 3 - 1) * 0.5f,
                           beam.end_y + (rand() % 3 - 1) * 0.5f, beam.end_z, (SDL_Color){ 255, 255, 255, 255 },
                           beam_width_for(player->mining_size), 0);
        }
    }
    if (player->beam_firing) {
        PlayerShip probe = *player;
        probe.mining_range = BEAM_LASER_RANGE[player->beam_size & 3];
        MiningBeam beam = mining_trace_aimed(&probe, asteroids, acount, enemies, ecount, NULL, 0);
        SDL_Color tint = BEAM_LASER_TINT;
        tint.a = (Uint8)(200 + rand() % 56);
        projected_beam(renderer, guns, beam.end_x, beam.end_y, beam.end_z, tint,
                       beam_laser_width(player->beam_size), 1);
    }
}

// A bar over a wounded pirate, so chipping one down reads as progress.
static void draw_enemy_health(SDL_Renderer* renderer, const Enemy* enemy) {
    if (enemy->max_health <= 0 || enemy->health >= enemy->max_health) return;

    float ratio = (float)enemy->health / (float)enemy->max_health;
    if (ratio < 0.0f) ratio = 0.0f;

    // Sized to the hull, which is drawn at the shared pixel scale.
    draw_level_bar(renderer, enemy->x - camera_x(), enemy->y - camera_y(),
                   ENEMY_HIT_RADIUS + 10.0f, 17.0f * PIXEL_SCALE, 4.0f, ratio,
                   (SDL_Color){ 60, 60, 60, 255 }, (SDL_Color){ 255, 90, 90, 255 });
}

void draw_enemies(SDL_Renderer* renderer, const Enemy enemies[], int ecount) {
    for (int i = 0; i < ecount; i++) {
        if (!enemies[i].alive) continue;
        draw_enemy(renderer, &enemies[i]);
        draw_enemy_health(renderer, &enemies[i]);
    }
}


/* Ore fragments: each a crumb of its own ore's rock, so iron debris is rust-
   flecked stone and gold is gold-veined, tumbling as it drifts, with a soft
   glow in the ore's colour so it reads as something to pick up. The rock art
   is 700px a frame; it is boxed down once, by averaging, into a small chunk
   with a crisp pixel edge, rather than squeezed every frame. */
#define CHUNK_PX       16    // the chunk's own pixels
#define CHUNK_VARIANTS 4     // shapes per ore

static SDL_Texture* chunk_tex[ORE_COUNT][CHUNK_VARIANTS];
static int chunk_tried[ORE_COUNT][CHUNK_VARIANTS];
static SDL_Renderer* chunk_owner = NULL;

static SDL_Texture* make_chunk(SDL_Renderer* r, OreType ore, int variant) {
    const SpriteSheet* art = rock_art(ore, variant);
    SDL_Surface* loaded = IMG_Load(art->path);
    if (!loaded) return NULL;
    SDL_Surface* src = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(loaded);
    if (!src) return NULL;

    // Just the stone: the middle of the frame, as much of it as the rock covers.
    float ink = rock_ink_fraction(art);
    int side = (int)(src->w * ink);
    if (side < CHUNK_PX) side = src->w;
    int x0 = (src->w - side) / 2, y0 = (src->h - side) / 2;
    SDL_Surface* out = SDL_CreateRGBSurfaceWithFormat(0, CHUNK_PX, CHUNK_PX, 32, SDL_PIXELFORMAT_RGBA32);
    if (!out) { SDL_FreeSurface(src); return NULL; }
    const Uint8* in = (const Uint8*)src->pixels;
    Uint8* px = (Uint8*)out->pixels;
    for (int cy = 0; cy < CHUNK_PX; cy++)
        for (int cx = 0; cx < CHUNK_PX; cx++) {
            int ax = x0 + cx * side / CHUNK_PX, bx = x0 + (cx + 1) * side / CHUNK_PX;
            int ay = y0 + cy * side / CHUNK_PX, by = y0 + (cy + 1) * side / CHUNK_PX;
            double r = 0, g = 0, b = 0, a = 0;
            int n = 0;
            for (int y = ay; y < by; y += 2)
                for (int x = ax; x < bx; x += 2) {
                    const Uint8* p = in + y * src->pitch + x * 4;
                    double w = p[3] / 255.0;
                    r += p[0] * w; g += p[1] * w; b += p[2] * w; a += w;
                    n++;
                }
            Uint8* o = px + cy * out->pitch + cx * 4;
            if (n == 0 || a / n < 0.5) { o[0] = o[1] = o[2] = o[3] = 0; continue; }   // a crisp edge
            o[0] = (Uint8)(r / a); o[1] = (Uint8)(g / a); o[2] = (Uint8)(b / a); o[3] = 255;
        }
    SDL_FreeSurface(src);
    SDL_Texture* t = SDL_CreateTextureFromSurface(r, out);
    SDL_FreeSurface(out);
    if (t) {
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
    }
    return t;
}

static SDL_Texture* chunk(SDL_Renderer* r, OreType ore, int variant) {
    if (chunk_owner != r) {
        memset(chunk_tex, 0, sizeof(chunk_tex));
        memset(chunk_tried, 0, sizeof(chunk_tried));
        chunk_owner = r;
    }
    if (ore < 0 || ore >= ORE_COUNT) ore = 0;
    variant %= CHUNK_VARIANTS;
    if (!chunk_tried[ore][variant]) {
        chunk_tried[ore][variant] = 1;
        chunk_tex[ore][variant] = make_chunk(r, ore, variant);
    }
    return chunk_tex[ore][variant];
}

// A soft round glow, white, made once; tinted per fragment.
static SDL_Texture* glow_tex = NULL;
static SDL_Renderer* glow_owner = NULL;

static void glow(SDL_Renderer* r, float x, float y, float radius, SDL_Color c, float strength) {
    if (glow_owner != r) { glow_tex = NULL; glow_owner = r; }
    if (!glow_tex) {
        const int n = 32;
        SDL_Surface* g = SDL_CreateRGBSurfaceWithFormat(0, n, n, 32, SDL_PIXELFORMAT_RGBA32);
        if (!g) return;
        for (int py = 0; py < n; py++)
            for (int px = 0; px < n; px++) {
                float dx = (px + 0.5f - n / 2.0f) / (n / 2.0f), dy = (py + 0.5f - n / 2.0f) / (n / 2.0f);
                float d = sqrtf(dx * dx + dy * dy), a = d >= 1.0f ? 0.0f : (1.0f - d) * (1.0f - d);
                Uint8* o = (Uint8*)g->pixels + py * g->pitch + px * 4;
                o[0] = o[1] = o[2] = 255;
                o[3] = (Uint8)(a * 255.0f);
            }
        glow_tex = SDL_CreateTextureFromSurface(r, g);
        SDL_FreeSurface(g);
        if (!glow_tex) return;
        SDL_SetTextureBlendMode(glow_tex, SDL_BLENDMODE_ADD);
        SDL_SetTextureScaleMode(glow_tex, SDL_ScaleModeLinear);
    }
    SDL_SetTextureColorMod(glow_tex, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(glow_tex, (Uint8)(strength > 1.0f ? 255 : strength * 255.0f));
    SDL_FRect box = { x - radius, y - radius, radius * 2, radius * 2 };
    SDL_RenderCopyF(r, glow_tex, NULL, &box);
}

void render_glow(SDL_Renderer* r, float x, float y, float radius, SDL_Color c, float strength) {
    glow(r, x, y, radius, c, strength);
}

SDL_Color render_ore_color(int ore) { return ore_color((OreType)ore); }

void draw_fragments(SDL_Renderer* renderer, const Fragment fragments[], int count, Uint32 now) {
    for (int i = 0; i < count; i++) draw_fragment(renderer, fragments, i, now);
}

void draw_fragment(SDL_Renderer* renderer, const Fragment fragments[], int i, Uint32 now) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    {
        const Fragment* f = &fragments[i];
        if (!f->alive) return;

        // Blink over the last few seconds so debris never vanishes unannounced.
        Uint32 age = now - f->spawn_time;
        if (age > FRAGMENT_LIFETIME_MS - 5000 && ((age / 200) % 2) == 0) return;

        float x = f->x - camera_x(), y = f->y - camera_y();
        SDL_Color tint = ore_color(f->ore);
        Uint32 seed = f->spawn_time * 2654435761u + (Uint32)i * 40503u;
        int precious = f->ore == ORE_SILVER || f->ore == ORE_GOLD || f->ore == ORE_PLATINUM;

        // The glow, breathing a little, stronger for the precious ones.
        float breathe = 0.75f + 0.25f * sinf(now / 380.0f + (float)(seed % 628) / 100.0f);
        glow(renderer, x, y, 20.0f, tint, breathe * (precious ? 0.8f : 0.5f));

        SDL_Texture* t = chunk(renderer, f->ore, (int)(seed >> 8));
        if (t) {
            // Each tumbles its own way, at its own rate; bigger hauls, bigger chunks.
            float spin = ((int)(seed % 7) - 3) * 0.6f + 0.4f;
            float angle = (float)(seed % 628) / 100.0f + age / 1000.0f * spin;
            float scale = 0.95f + 0.1f * (f->amount > 4 ? 4 : f->amount);
            sprite_draw_frame(renderer, t, CHUNK_PX, CHUNK_PX, 0, x, y, scale, angle,
                              (SDL_Color){ 255, 255, 255, 255 });
        } else {
            SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, 255);
            SDL_FRect body = { x - f->radius, y - f->radius, f->radius * 2.0f, f->radius * 2.0f };
            SDL_RenderFillRectF(renderer, &body);
        }

        // Precious metal catches the light now and then: a four-point glint.
        if (precious) {
            Uint32 cycle = 1800 + seed % 1400, phase = (now + seed) % cycle;
            if (phase < 260) {
                float k = 1.0f - fabsf((float)phase - 130.0f) / 130.0f;   // up and back down
                float len = 2.0f + 6.0f * k;
                float gx = x + (float)((int)(seed >> 4) % 7 - 3), gy = y + (float)((int)(seed >> 12) % 7 - 3);
                SDL_SetRenderDrawColor(renderer, 255, 250, 225, (Uint8)(255 * k));
                SDL_RenderDrawLineF(renderer, gx - len, gy, gx + len, gy);
                SDL_RenderDrawLineF(renderer, gx, gy - len, gx, gy + len);
            }
        }
    }
}

/* The rover drone: a little crab-clawed bot, after the station's sweeper,
   drawn at the art's own size so it is tiny beside any hull. It faces where
   it is going; a laden one carries its ore chunk in its claws. */
static const SpriteSheet ROVER_ART = { "assets/ship_parts/rover_drone.png", 18, 16, 8, 90 };
#define ROVER_SCALE 1.0f

static void draw_rover_bot(SDL_Renderer* renderer, float x, float y, float angle,
                            int laden, OreType ore, float scale, Uint32 now, int seed) {
    if (laden) {
        // The chunk sits just in front, between the claws.
        SDL_Color tint = ore_color(ore);
        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, 255);
        float fx = x + cosf(angle) * 8.0f * scale, fy = y + sinf(angle) * 8.0f * scale;
        SDL_FRect chunk = { fx - 2.5f * scale, fy - 2.5f * scale, 5.0f * scale, 5.0f * scale };
        SDL_RenderFillRectF(renderer, &chunk);
    }
    // Its little thruster, pushing it along from behind.
    vfx_draw_at(renderer, VFX_DRONE_THRUST, x - cosf(angle) * 7.0f * scale, y - sinf(angle) * 7.0f * scale,
                angle + 3.14159265f, 0.55f * scale, now + (Uint32)seed * 211u, (SDL_Color){ 255, 255, 255, 230 });
    SDL_Texture* bot = sheet_texture(renderer, &ROVER_ART);
    if (bot) {
        int frame = sprite_frame_at(now, (Uint32)seed * 137u, ROVER_ART.frames, ROVER_ART.frame_ms);
        sprite_draw_frame(renderer, bot, ROVER_ART.frame_w, ROVER_ART.frame_h, frame,
                          x, y, scale, angle, (SDL_Color){ 255, 255, 255, 255 });
        return;
    }
    // No art: the plain square it used to be.
    if (laden) { SDL_Color t = ore_color(ore); SDL_SetRenderDrawColor(renderer, t.r, t.g, t.b, 255); }
    else       SDL_SetRenderDrawColor(renderer, 120, 200, 220, 255);
    SDL_FRect body = { x - 3.0f * scale, y - 3.0f * scale, 6.0f * scale, 6.0f * scale };
    SDL_RenderFillRectF(renderer, &body);
}

// Which way each is heading, from where it was last frame: across the old
// plane (for its sprite), and the whole way round (for turning it in 3D).
static float rover_last_x[ROVER_MAX_DRONES], rover_last_y[ROVER_MAX_DRONES], rover_last_z[ROVER_MAX_DRONES];
static float rover_facing[ROVER_MAX_DRONES];
static Vec3 rover_dir[ROVER_MAX_DRONES];

void track_rovers(const Rover rovers[], int count, int active) {
    for (int i = 0; i < count && i < active && i < ROVER_MAX_DRONES; i++) {
        const Rover* drone = &rovers[i];
        float dx = drone->x - rover_last_x[i], dy = drone->y - rover_last_y[i], dz = drone->z - rover_last_z[i];
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > 0.01f && d2 < 400.0f) {
            float d = sqrtf(d2);
            rover_dir[i] = v3(dx / d, dy / d, dz / d);
            if (dx * dx + dy * dy > 1e-6f) rover_facing[i] = atan2f(dy, dx);
        }
        rover_last_x[i] = drone->x;
        rover_last_y[i] = drone->y;
        rover_last_z[i] = drone->z;
    }
}

float rover_heading(int i, Vec3* dir) {
    if (i < 0 || i >= ROVER_MAX_DRONES) { *dir = v3(1.0f, 0.0f, 0.0f); return 0.0f; }
    *dir = v3len(rover_dir[i]) > 0.5f ? rover_dir[i] : v3(cosf(rover_facing[i]), sinf(rover_facing[i]), 0.0f);
    return rover_facing[i];
}

void draw_rover(SDL_Renderer* renderer, const Rover rovers[], int i) {
    const Rover* drone = &rovers[i];
    if (i < 0 || i >= ROVER_MAX_DRONES || drone->state == ROVER_IDLE) return;   // stowed on the hull
    draw_rover_bot(renderer, drone->x - camera_x(), drone->y - camera_y(), rover_facing[i],
                   drone->cargo_amount > 0, drone->cargo_ore, ROVER_SCALE, SDL_GetTicks(), i);
}

void draw_rovers(SDL_Renderer* renderer, const Rover rovers[], int count, int active) {
    track_rovers(rovers, count, active);
    for (int i = 0; i < count && i < active && i < ROVER_MAX_DRONES; i++) draw_rover(renderer, rovers, i);
}

/* Each port's own art (assets/Space Stations): drawn a little inside its
   docking ring. 1024 pixels square, it is halved over and over once, by
   averaging, so a far port is drawn from a copy about its size -- clean,
   where squeezing the whole picture would shimmer. */
#define STATION_ART_DIR   "assets/Space Stations \xE2\x80\x93 16 Pixel Art Assets/"
#define STATION_ART_HALF  175.0f   // world units, middle to edge of the picture
#define STATION_ART_LEVELS 6       // 1024 down to 32

static const char* const STATION_ART[] = {
    "massive_circular_ring_station.png",   // Kestrel Port
    "luxury_space_colony.png",             // Meridian
    "industrial_mining_station.png",       // Halcyon
};
#define STATION_ART_COUNT ((int)(sizeof(STATION_ART) / sizeof(STATION_ART[0])))

static SDL_Texture* station_art[STATION_ART_COUNT][STATION_ART_LEVELS];

/* Its lights, alive: the bright, coloured pixels of the picture -- windows,
   running lights, the glow of a core or a furnace -- lifted out at a
   quarter size, with a soft bloom round them, and laid on top additively.
   Each port's go its own way, over a loop of frames: round the ring at
   Kestrel, so it reads as turning; a twinkle of windows elsewhere. */
#define LIGHT_SIDE    256
#define LIGHT_FRAMES  16
#define LIGHT_MS      140   // a frame
static SDL_Texture* station_lights[STATION_ART_COUNT][LIGHT_FRAMES];
static int station_art_side[STATION_ART_COUNT][STATION_ART_LEVELS];
static int station_art_tried[STATION_ART_COUNT];
static SDL_Renderer* station_art_owner = NULL;

// Half the size of `src`, each pixel the four under it, weighted by how solid they are.
static SDL_Surface* halve(SDL_Surface* src) {
    int w = src->w / 2, h = src->h / 2;
    if (w < 1 || h < 1) return NULL;
    SDL_Surface* out = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    if (!out) return NULL;
    const Uint8* in = (const Uint8*)src->pixels;
    Uint8* px = (Uint8*)out->pixels;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int r = 0, g = 0, b = 0, a = 0;
            for (int k = 0; k < 4; k++) {
                const Uint8* p = in + (2 * y + k / 2) * src->pitch + (2 * x + k % 2) * 4;
                r += p[0] * p[3]; g += p[1] * p[3]; b += p[2] * p[3]; a += p[3];
            }
            Uint8* o = px + y * out->pitch + x * 4;
            if (a == 0) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
            o[0] = (Uint8)(r / a); o[1] = (Uint8)(g / a); o[2] = (Uint8)(b / a); o[3] = (Uint8)(a / 4);
        }
    return out;
}

static float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

static void make_station_lights(SDL_Renderer* r, int s, SDL_Surface* full) {
    const int N = LIGHT_SIDE, step = full->w / N;
    if (step < 1 || full->h / step < N) return;
    static float lit[LIGHT_SIDE][LIGHT_SIDE][3];   // each pixel's light, its colour times how bright
    static float out[LIGHT_SIDE][LIGHT_SIDE][3], blur[LIGHT_SIDE][LIGHT_SIDE][3];
    const Uint8* in = (const Uint8*)full->pixels;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float acc[3] = { 0, 0, 0 };
            for (int dy = 0; dy < step; dy++)
                for (int dx = 0; dx < step; dx++) {
                    const Uint8* p = in + (y * step + dy) * full->pitch + (x * step + dx) * 4;
                    if (p[3] < 128) continue;
                    float hi = p[0] > p[1] ? (p[0] > p[2] ? p[0] : p[2]) : (p[1] > p[2] ? p[1] : p[2]);
                    float lo = p[0] < p[1] ? (p[0] < p[2] ? p[0] : p[2]) : (p[1] < p[2] ? p[1] : p[2]);
                    float sat = hi > 0.0f ? (hi - lo) / hi : 0.0f;
                    // Bright and coloured: a light. Bright and pale is hull in the sun.
                    float e = clamp01((hi - 150.0f) / 90.0f) * clamp01((sat - 0.35f) / 0.35f);
                    for (int c = 0; c < 3; c++) acc[c] += p[c] * e;
                }
            for (int c = 0; c < 3; c++) lit[y][x][c] = acc[c] / (float)(step * step) / 255.0f;
        }
    float mid_x = N * 0.5f, mid_y = N * 0.505f;
    for (int f = 0; f < LIGHT_FRAMES; f++) {
        float phase = (float)f / LIGHT_FRAMES * 6.2831853f;
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++) {
                float m;
                if (s == 0) {
                    // Three bright arcs going round the ring, and the core breathing.
                    float dx = x - mid_x, dy = (y - mid_y) / 0.93f, d = sqrtf(dx * dx + dy * dy) / N;
                    float a = atan2f(dy, dx);
                    float arc = cosf(3.0f * a - phase);
                    arc = arc > 0.0f ? arc * arc * arc : 0.0f;
                    m = d < 0.14f ? 0.75f + 0.25f * sinf(phase) : 0.3f + 0.9f * arc;
                } else {
                    // Windows in little groups, each on its own slow beat.
                    unsigned h = (unsigned)(x / 6) * 0x9E3779B1u ^ (unsigned)(y / 6) * 0x85EBCA77u;
                    h ^= h >> 13; h *= 0x2C1B3C6Du; h ^= h >> 15;
                    float own = (h % 1000u) / 1000.0f * 6.2831853f;
                    m = 0.55f + 0.45f * sinf(phase + own);
                    if (s == 2 && (h & 7u) == 0) m *= 0.6f + 0.4f * ((f * 7 + (int)(h >> 8)) % 3 == 0);   // a furnace flicker
                }
                for (int c = 0; c < 3; c++) out[y][x][c] = lit[y][x][c] * m;
            }
        if (s == 0) {
            /* And a string of running lights round the ring's band, stepping
               on one place over the loop: the ring turning. */
            static const float LAMP[3] = { 0.45f, 0.9f, 1.0f };
            for (int k = 0; k < 24; k++)
                for (int tail = 0; tail < 3; tail++) {
                    float a = ((float)k + (float)f / LIGHT_FRAMES - tail * 0.12f) / 24.0f * 6.2831853f;
                    int lx = (int)lroundf(mid_x + cosf(a) * 0.435f * N);
                    int ly = (int)lroundf(mid_y + sinf(a) * 0.435f * 0.93f * N);
                    float bright = tail == 0 ? 1.0f : tail == 1 ? 0.45f : 0.2f;
                    for (int dy = 0; dy < 2; dy++)
                        for (int dx = 0; dx < 2; dx++) {
                            int xx = lx + dx, yy = ly + dy;
                            if (xx < 0 || yy < 0 || xx >= N || yy >= N) continue;
                            for (int c = 0; c < 3; c++) out[yy][xx][c] += LAMP[c] * bright;
                        }
                }
        }
        // The bloom: a box blur, across then down, five each way.
        const int R = 5;
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++)
                for (int c = 0; c < 3; c++) {
                    float sum = 0.0f;
                    for (int k = -R; k <= R; k++) { int xx = x + k; if (xx >= 0 && xx < N) sum += out[y][xx][c]; }
                    blur[y][x][c] = sum / (2 * R + 1);
                }
        SDL_Surface* frame = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
        if (!frame) return;
        Uint8* px = (Uint8*)frame->pixels;
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++) {
                Uint8* o = px + y * frame->pitch + x * 4;
                for (int c = 0; c < 3; c++) {
                    float sum = 0.0f;
                    for (int k = -R; k <= R; k++) { int yy = y + k; if (yy >= 0 && yy < N) sum += blur[yy][x][c]; }
                    float v = out[y][x][c] * 0.9f + sum / (2 * R + 1) * 2.2f;
                    o[c] = (Uint8)(255.0f * clamp01(v));
                }
                o[3] = 255;
            }
        SDL_Texture* t = SDL_CreateTextureFromSurface(r, frame);
        SDL_FreeSurface(frame);
        if (t) {
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
            SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
        }
        station_lights[s][f] = t;
    }
}

static void load_station_art(SDL_Renderer* r, int s) {
    char path[256];
    snprintf(path, sizeof(path), "%s%s", STATION_ART_DIR, STATION_ART[s]);
    SDL_Surface* loaded = IMG_Load(path);
    if (!loaded) { SDL_Log("station art: %s: %s", path, IMG_GetError()); return; }
    SDL_Surface* level = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(loaded);
    if (level) make_station_lights(r, s, level);
    for (int l = 0; l < STATION_ART_LEVELS && level; l++) {
        SDL_Texture* t = SDL_CreateTextureFromSurface(r, level);
        if (t) {
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
        }
        station_art[s][l] = t;
        station_art_side[s][l] = level->w;
        SDL_Surface* next = l + 1 < STATION_ART_LEVELS ? halve(level) : NULL;
        SDL_FreeSurface(level);
        level = next;
    }
    if (level) SDL_FreeSurface(level);
}

/* Port `s`'s picture, `side` pixels across on the target, centred on
   (x, y) in the renderer's own units, turned `turn` radians, tinted. 0 if
   it has none, for the line drawing instead. */
static int draw_station_art(SDL_Renderer* r, int s, float x, float y, float half, float turn,
                            SDL_Color tint) {
    if (station_art_owner != r) {
        memset(station_art, 0, sizeof(station_art));
        memset(station_lights, 0, sizeof(station_lights));
        memset(station_art_tried, 0, sizeof(station_art_tried));
        station_art_owner = r;
    }
    if (s < 0 || s >= STATION_ART_COUNT) return 0;
    // All of them at once, the first time: as you launch, not later in flight
    // when another port first comes into view.
    if (!station_art_tried[s])
        for (int k = 0; k < STATION_ART_COUNT; k++)
            if (!station_art_tried[k]) { station_art_tried[k] = 1; load_station_art(r, k); }
    // The copy nearest its size on the target, not smaller: what's drawn is
    // `half` in these units, times however the renderer is scaled.
    float sx = 1.0f, sy = 1.0f;
    SDL_RenderGetScale(r, &sx, &sy);
    float px = 2.0f * half * sx;
    int pick = -1;
    for (int l = 0; l < STATION_ART_LEVELS; l++) {
        if (!station_art[s][l]) continue;
        if (pick < 0 || station_art_side[s][l] >= px) pick = l;
        else break;
    }
    if (pick < 0) return 0;
    SDL_Texture* t = station_art[s][pick];
    // Bigger than the picture itself: its pixels kept square, not smeared.
    SDL_SetTextureScaleMode(t, station_art_side[s][pick] < px ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
    SDL_SetTextureColorMod(t, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(t, tint.a);
    SDL_FRect dst = { x - half, y - half, 2.0f * half, 2.0f * half };
    SDL_RenderCopyExF(r, t, NULL, &dst, turn * 57.29578f, NULL, SDL_FLIP_NONE);
    // Its lights on top.
    SDL_Texture* lights = station_lights[s][(SDL_GetTicks() / LIGHT_MS) % LIGHT_FRAMES];
    if (lights) {
        SDL_SetTextureColorMod(lights, tint.r, tint.g, tint.b);
        SDL_SetTextureAlphaMod(lights, tint.a);
        SDL_RenderCopyExF(r, lights, NULL, &dst, turn * 57.29578f, NULL, SDL_FLIP_NONE);
    }
    return 1;
}

int render_station_mark(SDL_Renderer* r, int s, float x, float y, float radius, float turn, Uint8 alpha) {
    SDL_Color tint = station_hull(s) < STATION_MAX_HULL ? (SDL_Color){ 255, 150, 140, alpha }
                                                         : (SDL_Color){ 255, 255, 255, alpha };
    return draw_station_art(r, s, x, y, radius * (STATION_ART_HALF / STATION_RADIUS), turn, tint);
}

static void draw_port(SDL_Renderer* renderer, const PlayerShip* player, int s) {
    float cx = station_x(s) - camera_x();
    float cy = station_y(s) - camera_y();

    // Far off screen: nothing to draw.
    if (!camera_origin_pushed() && (cx < -400 || cy < -400 || cx > VIEW_WIDTH + 400 || cy > VIEW_HEIGHT + 400))
        return;

    if (!station_is_alive(s)) {
        // All that is left: a cold ring of wreckage where the port used to be.
        SDL_SetRenderDrawColor(renderer, 90, 80, 75, 160);
        for (int i = 0; i < 14; i++) {
            float a = 2.0f * (float)M_PI * i / 14.0f + 0.3f;
            float r = STATION_RADIUS * (0.5f + (i % 5) * 0.13f);
            SDL_FRect shard = { cx + cosf(a) * r - 3.0f, cy + sinf(a) * r - 3.0f, 6.0f, 6.0f };
            SDL_RenderFillRectF(renderer, &shard);
        }
        return;
    }

    // Green once you are close enough to dock, so the prompt is never a
    // surprise; amber while you are still on approach. A damaged port reddens.
    int docking = station_dock_target(player) == s;
    int wounded = station_hull(s) < STATION_MAX_HULL;

    // Its own picture, if it has one, and the docking ring round it.
    SDL_Color tint = wounded ? (SDL_Color){ 255, 150, 140, 255 } : (SDL_Color){ 255, 255, 255, 255 };
    if (draw_station_art(renderer, s, cx, cy, STATION_ART_HALF, 0.0f, tint)) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 120, 160, 120, docking ? 200 : 90);
        for (int i = 0; i < 48; i += 2) {
            float a1 = 2.0f * (float)M_PI * i / 48.0f;
            float a2 = 2.0f * (float)M_PI * (i + 1) / 48.0f;
            SDL_RenderDrawLineF(renderer,
                cx + cosf(a1) * STATION_DOCK_RANGE, cy + sinf(a1) * STATION_DOCK_RANGE,
                cx + cosf(a2) * STATION_DOCK_RANGE, cy + sinf(a2) * STATION_DOCK_RANGE);
        }
        return;
    }
    if (wounded)      SDL_SetRenderDrawColor(renderer, 235, 110,  90, 255);
    else if (docking) SDL_SetRenderDrawColor(renderer, 150, 255, 150, 255);
    else              SDL_SetRenderDrawColor(renderer, 235, 190,  80, 255);

    // Outer hull: an octagon, with a smaller one inside it.
    const int sides = 8;
    for (int ring = 0; ring < 2; ring++) {
        float r = (ring == 0) ? STATION_RADIUS : STATION_RADIUS * 0.55f;
        for (int i = 0; i < sides; i++) {
            float a1 = 2.0f * (float)M_PI * i / sides;
            float a2 = 2.0f * (float)M_PI * (i + 1) / sides;
            SDL_RenderDrawLineF(renderer,
                cx + cosf(a1) * r, cy + sinf(a1) * r,
                cx + cosf(a2) * r, cy + sinf(a2) * r);
        }
    }

    // Spokes joining the two rings.
    for (int i = 0; i < sides; i += 2) {
        float a = 2.0f * (float)M_PI * i / sides;
        SDL_RenderDrawLineF(renderer,
            cx + cosf(a) * STATION_RADIUS * 0.55f,
            cy + sinf(a) * STATION_RADIUS * 0.55f,
            cx + cosf(a) * STATION_RADIUS,
            cy + sinf(a) * STATION_RADIUS);
    }

    // The docking ring, dashed so it reads as a boundary rather than hull.
    SDL_SetRenderDrawColor(renderer, 120, 160, 120, docking ? 200 : 90);
    for (int i = 0; i < 48; i += 2) {
        float a1 = 2.0f * (float)M_PI * i / 48.0f;
        float a2 = 2.0f * (float)M_PI * (i + 1) / 48.0f;
        SDL_RenderDrawLineF(renderer,
            cx + cosf(a1) * STATION_DOCK_RANGE, cy + sinf(a1) * STATION_DOCK_RANGE,
            cx + cosf(a2) * STATION_DOCK_RANGE, cy + sinf(a2) * STATION_DOCK_RANGE);
    }
}

/* A hollow asteroid: a big slow rock, and while it can be landed on, a
   blinking beacon at its heart and a dashed ring that turns green in range. */
static void draw_rock_site(SDL_Renderer* renderer, const PlayerShip* player, float x, float y,
                           unsigned seed, int landable, SDL_Color beacon_color);

void draw_cave_site(SDL_Renderer* renderer, const PlayerShip* player) {
    float x, y;
    int landable;
    if (cave_site(&x, &y, &landable))
        draw_rock_site(renderer, player, x, y, world.cave.seed, landable,
                       world.cave.cursed ? (SDL_Color){ 200, 120, 255, 255 } : (SDL_Color){ 120, 230, 255, 255 });
    // And the hideouts of any pirates you are hunting who have gone to ground.
    for (int k = 0; k < mission_active_count(); k++) {
        const Mission* m = mission_active_get(k);
        if (!m || m->type != MISSION_BOUNTY || !m->holed_up || m->complete) continue;
        draw_rock_site(renderer, player, m->x, m->y, m->id, 1, (SDL_Color){ 235, 70, 60, 255 });
    }
}

static void draw_rock_site(SDL_Renderer* renderer, const PlayerShip* player, float x, float y,
                           unsigned seed, int landable, SDL_Color beacon_color) {
    float cx = x - camera_x(), cy = y - camera_y();
    if (!camera_origin_pushed() &&
        (cx < -VIEW_WIDTH || cy < -VIEW_HEIGHT || cx > 2 * VIEW_WIDTH || cy > 2 * VIEW_HEIGHT))
        return;
    Asteroid rock;
    SDL_memset(&rock, 0, sizeof(rock));
    rock.x = x;
    rock.y = y;
    rock.radius = CAVE_RADIUS;
    rock.dominant_ore = ORE_SILICA;
    rock.art = (int)(seed % 2u);
    rock.angle = (float)SDL_GetTicks() / 60000.0f;
    if (!draw_asteroid_art(renderer, &rock, cx, cy)) {
        SDL_SetRenderDrawColor(renderer, 140, 120, 100, 255);
        for (int i = 0; i < 24; i++) {
            float a1 = 2.0f * (float)M_PI * i / 24.0f, a2 = 2.0f * (float)M_PI * (i + 1) / 24.0f;
            SDL_RenderDrawLineF(renderer, cx + cosf(a1) * CAVE_RADIUS, cy + sinf(a1) * CAVE_RADIUS,
                                cx + cosf(a2) * CAVE_RADIUS, cy + sinf(a2) * CAVE_RADIUS);
        }
    }
    if (!landable) return;

    float ship_x = player->x + player->width / 2.0f, ship_y = player->y + player->height / 2.0f;
    float rx = x - ship_x, ry = y - ship_y;
    int in_range = rx * rx + ry * ry <= CAVE_LAND_RANGE * CAVE_LAND_RANGE;
    if ((SDL_GetTicks() / 450) % 2) {
        SDL_SetRenderDrawColor(renderer, beacon_color.r, beacon_color.g, beacon_color.b, 255);
        SDL_FRect beacon = { cx - 5.0f, cy - 5.0f, 10.0f, 10.0f };
        SDL_RenderFillRectF(renderer, &beacon);
    }
    SDL_SetRenderDrawColor(renderer, in_range ? 150 : 120, in_range ? 255 : 200, in_range ? 150 : 230, in_range ? 200 : 80);
    for (int i = 0; i < 48; i += 2) {
        float a1 = 2.0f * (float)M_PI * i / 48.0f, a2 = 2.0f * (float)M_PI * (i + 1) / 48.0f;
        SDL_RenderDrawLineF(renderer, cx + cosf(a1) * CAVE_LAND_RANGE, cy + sinf(a1) * CAVE_LAND_RANGE,
                            cx + cosf(a2) * CAVE_LAND_RANGE, cy + sinf(a2) * CAVE_LAND_RANGE);
    }
}

void draw_station(SDL_Renderer* renderer, const PlayerShip* player) {
    for (int s = 0; s < station_count(); s++) draw_port(renderer, player, s);
}

void draw_station_one(SDL_Renderer* renderer, const PlayerShip* player, int s) {
    draw_port(renderer, player, s);
}

void draw_cave_site_one(SDL_Renderer* renderer, const PlayerShip* player, int which) {
    if (which < 0) {
        float x, y;
        int landable;
        if (cave_site(&x, &y, &landable))
            draw_rock_site(renderer, player, x, y, world.cave.seed, landable,
                           world.cave.cursed ? (SDL_Color){ 200, 120, 255, 255 } : (SDL_Color){ 120, 230, 255, 255 });
        return;
    }
    const Mission* m = mission_active_get(which);
    if (m && m->type == MISSION_BOUNTY && m->holed_up && !m->complete)
        draw_rock_site(renderer, player, m->x, m->y, m->id, 1, (SDL_Color){ 235, 70, 60, 255 });
}

/* How long the hull/shield bars stay up after a hit, then how long they take to
   fade out. Same idea as an asteroid's bar: present when it matters, gone when
   it does not. */
#define STATUS_BAR_HOLD_MS 3000
#define STATUS_BAR_FADE_MS 1200

void draw_player_status(SDL_Renderer* renderer, const PlayerShip* player, Uint32 now) {
    (void)player;   // drawn under the gunsight, where your own hull would be
    Uint32 hit_at = ship_last_damage_time();
    if (hit_at == 0) return;              // never been hit, nothing to show

    Uint32 elapsed = now - hit_at;
    if (elapsed > STATUS_BAR_HOLD_MS + STATUS_BAR_FADE_MS) return;

    float alpha = 1.0f;
    if (elapsed > STATUS_BAR_HOLD_MS)
        alpha = 1.0f - (float)(elapsed - STATUS_BAR_HOLD_MS) / (float)STATUS_BAR_FADE_MS;
    Uint8 a = (Uint8)(255.0f * alpha);

    // Your own hull is under you, out of sight: the bars sit under the gunsight.
    float cx, cy;
    camera_gunsight(&cx, &cy);
    cy += 90.0f;

    const float width = 46.0f;
    const float height = 4.0f;
    float y = cy - 40.0f;

    int capacity = ship_shield_capacity();
    if (capacity > 0) {
        float ratio = (float)ship_shield() / (float)capacity;
        if (ratio < 0.0f) ratio = 0.0f;

        SDL_FRect bg = { cx - width / 2.0f, y, width, height };
        SDL_FRect fg = bg;
        fg.w *= ratio;

        SDL_SetRenderDrawColor(renderer, 40, 50, 60, a);
        SDL_RenderFillRectF(renderer, &bg);
        SDL_SetRenderDrawColor(renderer, 110, 190, 255, a);
        SDL_RenderFillRectF(renderer, &fg);
        y += height + 2.0f;
    }

    if (ship_max_hull() > 0) {
        float ratio = (float)ship_hull() / (float)ship_max_hull();
        if (ratio < 0.0f) ratio = 0.0f;

        SDL_FRect bg = { cx - width / 2.0f, y, width, height };
        SDL_FRect fg = bg;
        fg.w *= ratio;

        // Green while healthy, shading to red as the plating goes.
        Uint8 r = (Uint8)(255 * (1.0f - ratio));
        Uint8 g = (Uint8)(230 * ratio);

        SDL_SetRenderDrawColor(renderer, 50, 50, 50, a);
        SDL_RenderFillRectF(renderer, &bg);
        SDL_SetRenderDrawColor(renderer, r, g, 60, a);
        SDL_RenderFillRectF(renderer, &fg);
    }
}

void draw_npc_miners(SDL_Renderer* renderer, const NpcMiner miners[], int count,
                     const Asteroid asteroids[], int acount) {
    for (int i = 0; i < count; i++) {
        const NpcMiner* m = &miners[i];
        if (!m->alive) continue;

        float cx = m->x - camera_x();
        float cy = m->y - camera_y();
        float w = 22.0f, h = 13.0f;
        float a = m->angle;

        // Their working laser, drawn first so the hull sits over it.
        if (m->target >= 0 && m->target < acount && asteroids[m->target].alive) {
            float tx = asteroids[m->target].x - camera_x();
            float ty = asteroids[m->target].y - camera_y();
            float dx = tx - cx, dy = ty - cy;
            float dist = sqrtf(dx * dx + dy * dy);

            if (dist < 260.0f && dist > 0.01f) {
                // Stop the beam at the rock's edge, with the same live jitter
                // the player's laser has.
                float stop = dist - asteroids[m->target].radius;
                if (stop < 0.0f) stop = 0.0f;

                SDL_Color livery = { m->color.r, m->color.g, m->color.b, 170 };
                draw_beam_sheet(renderer, cx, cy,
                                cx + (dx / dist) * stop + (rand() % 8) - 4,
                                cy + (dy / dist) * stop + (rand() % 8) - 4,
                                livery, fleet_beam((FleetArt)m->fleet), BEAM_SCALE);
            }
        }

        if (draw_npc_hull(renderer, (FleetArt)m->fleet, m->art, m->flashy, cx, cy, a, &m->color, m->jet, 0))
            continue;

        SDL_FPoint corners[4] = {
            { -w/2, -h/2 }, { w/2, -h/2 }, { w/2, h/2 }, { -w/2, h/2 }
        };
        for (int c = 0; c < 4; c++) {
            float x = corners[c].x, y = corners[c].y;
            corners[c].x = cosf(a) * x - sinf(a) * y + cx;
            corners[c].y = sinf(a) * x + cosf(a) * y + cy;
        }

        SDL_SetRenderDrawColor(renderer, m->color.r, m->color.g, m->color.b, 255);
        for (int c = 0; c < 4; c++)
            SDL_RenderDrawLineF(renderer, corners[c].x, corners[c].y,
                                corners[(c+1)%4].x, corners[(c+1)%4].y);
    }
}


/* ---- previews (shipyard, outfitter) ---- */

// A fixed scatter of stars behind the preview, so it reads as space.
static void preview_stars(SDL_Renderer* r, SDL_Rect box, Uint32 now) {
    unsigned seed = 2166136261u;
    for (int i = 0; i < 40; i++) {
        seed = seed * 1664525u + 1013904223u;
        int x = box.x + (int)(seed % (unsigned)box.w);
        seed = seed * 1664525u + 1013904223u;
        // Drifting slowly down, as if the ship were under way.
        int y = box.y + (int)((seed % (unsigned)box.h + now / (40 + i % 3 * 25)) % (unsigned)box.h);
        Uint8 v = (Uint8)(90 + (seed >> 24) % 120);
        SDL_SetRenderDrawColor(r, v, v, (Uint8)(v + 20 > 255 ? 255 : v + 20), 255);
        SDL_RenderDrawPoint(r, x, y);
    }
}

// An ore chunk, as fragments are drawn in flight.
/* A fragment as it looks out in the field (draw_fragments): a tumbling crumb
   of its ore's rock over a glow in the ore's colour. `size` is the old square's
   side; the chunk spans about twice that. A glow of 0 leaves the rock bare. */
static void preview_chunk_lit(SDL_Renderer* r, float x, float y, float size, OreType ore, float lit) {
    Uint32 seed = (Uint32)ore * 2654435761u;
    float side = size * 2.2f;
    if (lit > 0.0f) glow(r, x, y, side * 1.15f, ore_color(ore), lit);
    SDL_Texture* t = chunk(r, ore, (int)(seed >> 8));
    if (!t) {
        SDL_Color c = ore_color(ore);
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
        SDL_FRect body = { x - size / 2, y - size / 2, size, size };
        SDL_RenderFillRectF(r, &body);
        return;
    }
    // Each one tumbling its own way, set by where it is on the screen.
    float spin = (float)((int)(x * 7.0f + y * 3.0f) % 5 - 2) * 0.5f + 0.7f;
    float angle = (float)((int)(x + y) % 628) / 100.0f + SDL_GetTicks() / 1000.0f * spin;
    sprite_draw_frame(r, t, CHUNK_PX, CHUNK_PX, 0, x, y, side / CHUNK_PX, angle,
                      (SDL_Color){ 255, 255, 255, 255 });
}

static void preview_chunk(SDL_Renderer* r, float x, float y, float size, OreType ore) {
    int precious = ore == ORE_SILVER || ore == ORE_GOLD || ore == ORE_PLATINUM;
    preview_chunk_lit(r, x, y, size, ore, precious ? 0.8f : 0.5f);
}

// A rock from the mining art, `radius` across on screen, or a circle without it.
static void preview_rock(SDL_Renderer* r, float x, float y, float radius, float spin) {
    const SpriteSheet* art = rock_art(ORE_IRON, 0);
    SDL_Texture* t = sheet_texture(r, art);
    if (t) {
        float frame = art->frame_w > 0 ? (float)art->frame_w : 700.0f;
        float scale = radius * 2.0f / (frame * rock_ink_fraction(art));
        sprite_draw_frame(r, t, art->frame_w, art->frame_h, 0, x, y, scale, spin,
                          (SDL_Color){ 255, 255, 255, 255 });
        return;
    }
    SDL_Color c = ore_color(ORE_IRON);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
    for (int i = 0; i < 16; i++) {
        float a1 = 2.0f * (float)M_PI * i / 16, a2 = 2.0f * (float)M_PI * (i + 1) / 16;
        SDL_RenderDrawLineF(r, x + cosf(a1) * radius, y + sinf(a1) * radius,
                            x + cosf(a2) * radius, y + sinf(a2) * radius);
    }
}

void draw_ship_preview(SDL_Renderer* r, SDL_Rect box, int look,
                       ShipPreview what, int size, Uint32 now) {
    if (size < 1) size = 1;
    if (size > 3) size = 3;
    // The class's look in its style: its own hull and envelope art.
    struct LookArt { SpriteSheet hull, shield; } styled = { *ship_look_hull(look), *ship_look_shield(look) };
    const struct LookArt* cls = &styled;
    int ship_class = look;
    SDL_Rect clip_was;
    int clipped = SDL_RenderIsClipEnabled(r);
    SDL_RenderGetClipRect(r, &clip_was);
    SDL_RenderSetClipRect(r, &box);

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 4, 6, 12, 255);
    SDL_RenderFillRect(r, &box);
    preview_stars(r, box, now);

    // The hull nose-up, as big as sits well in the box: small hulls a little
    // lower, leaving the space above for what they do.
    const float up = -1.5707963f;
    float side = (float)(box.w < box.h ? box.w : box.h);
    // The art leaves a lot of room round the hull: a 64px frame is mostly air.
    float scale = side * 0.80f / (float)(cls->hull.frame_w > 0 ? cls->hull.frame_w : 64);
    if (scale < 1.0f) scale = 1.0f;
    float span = cls->hull.frame_h * scale;            // the hull's height on screen
    float cx = box.x + box.w / 2.0f;
    float cy = box.y + box.h * (what == PREVIEW_HULL || what == PREVIEW_SHIELD ? 0.5f : 0.66f);
    float nose = cy - span * 0.22f;                     // where shots leave the hull
    float fx = scale / PIXEL_SCALE;                     // effects grow with the hull

    // Things in front of the ship, drawn before it so it sits over its own fire.
    if ((int)what >= 1000)
        arms_draw_preview(r, box, ((int)what - 1000) / 64, ((int)what - 1000) % 64, size,
                          cx, cy, nose, fx, now);
    switch (what) {
        case PREVIEW_CANNON:
        case PREVIEW_AMMO_FAB: {
            const SpriteSheet* gun = &ROUND_ART[what == PREVIEW_CANNON ? size : 1];
            SDL_Texture* round = sheet_texture(r, gun);
            const Uint32 every = 220;
            for (int i = 0; i < 12; i++) {
                Uint32 age = (now % every) + (Uint32)i * every;
                float y = nose - (float)age * 0.30f * fx;
                if (y < box.y - 20) continue;
                if (round)
                    sprite_draw_frame(r, round, gun->frame_w, gun->frame_h,
                                      sprite_frame_at(now, now - age, gun->frames, gun->frame_ms),
                                      cx, y, PROJECTILE_SCALE * fx, up, (SDL_Color){ 255, 255, 255, 255 });
                else
                    preview_chunk(r, cx, y, 5 * fx, ORE_IRON);
            }
            break;
        }
        case PREVIEW_THRUSTER: {
            // Round the moves: a burn, a sidestep each way, a turn, backing off.
            int phase = (int)((now / 900) % 5);
            float fwd = phase == 0 ? 1.0f : phase == 4 ? -1.0f : 0.0f;
            float side = phase == 1 ? 1.0f : phase == 2 ? -1.0f : 0.0f;
            float turn = phase == 3 ? 1.0f : 0.0f;
            draw_thrusters(r, ship_class, cx, cy, scale, up, fwd, side, turn, size, now);
            break;
        }
        case PREVIEW_BEAM_LASER: {
            // A short burst, a pause while it charges, another.
            float ty = box.y + box.h * 0.12f;
            if (now % 1000 < 340) {
                SDL_Color tint = BEAM_LASER_TINT;
                tint.a = (Uint8)(200 + rand() % 56);
                draw_hot_beam(r, cx, nose, cx + (rand() % 5) - 2, ty, tint, beam_laser_width(size) * fx);
                SDL_SetRenderDrawColor(r, 255, 200, 140, 220);
                for (int i = 0; i < 5; i++) {
                    float a = (float)(rand() % 628) / 100.0f, d = (float)(rand() % 14) * fx;
                    SDL_FRect spark = { cx + cosf(a) * d - 2 * fx, ty + sinf(a) * d - 2 * fx, 4 * fx, 4 * fx };
                    SDL_RenderFillRectF(r, &spark);
                }
            }
            break;
        }
        case PREVIEW_MINING_LASER: {
            float ry = box.y + box.h * 0.14f;
            preview_rock(r, cx, ry, 28 * fx, now / 3000.0f);
            draw_beam_sheet(r, cx, nose, cx + (rand() % 7) - 3, ry + 10 * fx,
                            (SDL_Color){ 255, 255, 255, 255 }, &RAY_ART, beam_width_for(size) * fx);
            // Chips knocked off it, drifting away.
            for (int i = 0; i < 4; i++) {
                float t = (float)((now + (Uint32)i * 400) % 1600) / 1600.0f;
                float a = -2.4f + i * 1.2f;
                preview_chunk(r, cx + cosf(a) * (20 + 50 * t) * fx, ry + sinf(a) * (20 + 50 * t) * fx,
                              4 * fx, ORE_IRON);
            }
            break;
        }
        case PREVIEW_AUTO_MINER: {
            // A rock off to the side, found and cut without aiming.
            float rx = box.x + box.w * 0.80f, ry = box.y + box.h * 0.22f;
            preview_rock(r, rx, ry, 22 * fx, now / 3000.0f);
            float reach = sqrtf((rx - cx) * (rx - cx) + (ry - cy) * (ry - cy)) + 8;
            SDL_SetRenderDrawColor(r, 150, 200, 210, 70);
            for (int i = 0; i < 48; i += 2) {                     // its reach, dashed
                float a1 = 2.0f * (float)M_PI * i / 48, a2 = 2.0f * (float)M_PI * (i + 1) / 48;
                SDL_RenderDrawLineF(r, cx + cosf(a1) * reach, cy + sinf(a1) * reach,
                                    cx + cosf(a2) * reach, cy + sinf(a2) * reach);
            }
            draw_beam_sheet(r, cx, cy, rx + (rand() % 7) - 3, ry + (rand() % 7) - 3,
                            (SDL_Color){ 150, 200, 210, 200 }, &RAY_ART, BEAM_SCALE * fx);
            break;
        }
        case PREVIEW_ROVER: {
            // A drone goes out to a chunk, and brings it home glowing.
            float tx = box.x + box.w * 0.22f, ty = box.y + box.h * 0.20f;
            float t = (float)(now % 3000) / 3000.0f;
            int laden = t >= 0.5f;
            float k = laden ? (1.0f - t) * 2.0f : t * 2.0f;          // 0 home, 1 at the chunk
            if (!laden) preview_chunk(r, tx, ty, 9 * fx, ORE_SILVER);
            float dx = cx + (tx - cx) * k, dy = cy + (ty - cy) * k;
            float heading = laden ? atan2f(cy - ty, cx - tx) : atan2f(ty - cy, tx - cx);
            draw_rover_bot(r, dx, dy, heading, laden, ORE_SILVER, ROVER_SCALE * fx, now, 0);
            break;
        }
        default: break;
    }

    if (what == PREVIEW_AMMO_FAB) {
        // Iron from the hold going in: chunks drawn to the hull and gone.
        for (int i = 0; i < 6; i++) {
            float t = (float)((now + (Uint32)i * 420) % 2500) / 2500.0f;
            float a = 1.0f * i + 0.4f;                           // from all round
            float d = 30 * fx + (1.0f - t) * side * 0.40f;
            preview_chunk(r, cx + cosf(a) * d, cy + sinf(a) * d, 6 * fx, ORE_IRON);
        }
    }

    if (what == PREVIEW_REFINER) {
        // Raw ore of every kind drawn in, dull as rock.
        static const OreType ORES[5] = { ORE_IRON, ORE_SILICA, ORE_LEAD, ORE_SILVER, ORE_IRON };
        for (int i = 0; i < 8; i++) {
            float t = (float)((now + (Uint32)i * 330) % 2600) / 2600.0f;
            float a = 0.8f * i + 0.2f;
            float d = 30 * fx + (1.0f - t) * side * 0.42f;
            // Raw: the bare rock, no glow -- that comes out of the refiner.
            preview_chunk_lit(r, cx + cosf(a) * d, cy + sinf(a) * d, 6 * fx, ORES[i % 5], 0.0f);
        }
        // The furnace glow at the heart of the hull.
        float glow = 0.5f + 0.5f * sinf(now / 260.0f);
        for (int ring = 0; ring < 6; ring++) {
            float rr = (10 + ring * 4) * fx;
            SDL_SetRenderDrawColor(r, 255, 170, 60, (Uint8)((60 - ring * 9) * (0.5f + glow)));
            for (int i = 0; i < 32; i++) {
                float a1 = 2.0f * (float)M_PI * i / 32, a2 = 2.0f * (float)M_PI * (i + 1) / 32;
                SDL_RenderDrawLineF(r, cx + cosf(a1) * rr, cy + sinf(a1) * rr, cx + cosf(a2) * rr, cy + sinf(a2) * rr);
            }
        }
    }

    SDL_Texture* hull = sheet_texture(r, &cls->hull);
    if (hull)
        sprite_draw_frame(r, hull, cls->hull.frame_w, cls->hull.frame_h, 0, cx, cy, scale, up,
                          (SDL_Color){ 255, 255, 255, 255 });
    if (what == PREVIEW_POWER) {
        // The core alight, and the power running out along the hull.
        float glow = 0.6f + 0.4f * sinf(now / 220.0f);
        for (int ring = 0; ring < 8; ring++) {
            float rr = (4 + ring * 3) * fx * (0.8f + 0.2f * size);
            SDL_SetRenderDrawColor(r, 255, 200, 90, (Uint8)((170 - ring * 20) * glow));
            for (int i = 0; i < 32; i++) {
                float a1 = 2.0f * (float)M_PI * i / 32, a2 = 2.0f * (float)M_PI * (i + 1) / 32;
                SDL_RenderDrawLineF(r, cx + cosf(a1) * rr, cy + sinf(a1) * rr, cx + cosf(a2) * rr, cy + sinf(a2) * rr);
            }
        }
        const HullShape* h = hull_shape(r, ship_class);
        if (h) {
            SDL_SetRenderDrawColor(r, 255, 230, 150, 200);
            for (int arc = 0; arc < 2 + size; arc++) {
                Uint32 seed = (now / 120) * 7 + (Uint32)arc * 131;
                float ox, oy;
                hull_shape_point(h, (float)(seed % 97) / 96.0f, (float)((seed / 97) % 89) / 88.0f, &ox, &oy);
                float ex = cx + ox * scale, ey = cy + oy * scale, lx = cx, ly = cy;
                for (int k = 1; k <= 4; k++) {   // a jagged run out to it
                    float t = k / 4.0f;
                    float nx = cx + (ex - cx) * t + (k < 4 ? (float)((int)(seed >> k) % 9 - 4) * fx : 0);
                    float ny = cy + (ey - cy) * t + (k < 4 ? (float)((int)(seed >> (k + 3)) % 9 - 4) * fx : 0);
                    SDL_RenderDrawLineF(r, lx, ly, nx, ny);
                    lx = nx; ly = ny;
                }
            }
        }
    }
    if (what == PREVIEW_REFINER) {
        // Refined ore coming out bright behind it.
        for (int i = 0; i < 3; i++) {
            float t = (float)((now + (Uint32)i * 700) % 2100) / 2100.0f;
            SDL_SetRenderDrawColor(r, 255, 220, 120, (Uint8)(255 * (1.0f - t)));
            SDL_FRect ingot = { cx - 4 * fx + (i - 1) * 9 * fx, cy + span * 0.15f + t * 60 * fx, 8 * fx, 4 * fx };
            SDL_RenderFillRectF(r, &ingot);
        }
    }

    if (what == PREVIEW_SHIELD) {
        SDL_Texture* env = sheet_texture(r, &cls->shield);
        Uint8 pulse = (Uint8)(150 + 100 * (0.5f + 0.5f * sinf(now / 300.0f)));
        if (env) {
            sprite_draw_frame(r, env, cls->shield.frame_w, cls->shield.frame_h,
                              sprite_frame_at(now, 0, cls->shield.frames, cls->shield.frame_ms),
                              cx, cy, scale, up, (SDL_Color){ 255, 255, 255, pulse });
        } else {
            // A hull with no envelope art of its own: the plain bubble.
            float radius = span * 0.55f;
            SDL_SetRenderDrawColor(r, 110, 190, 255, pulse);
            for (int ring = 0; ring < 2; ring++)
                for (int i = 0; i < 48; i++) {
                    float a1 = 2.0f * (float)M_PI * i / 48, a2 = 2.0f * (float)M_PI * (i + 1) / 48;
                    float rr = radius + ring;
                    SDL_RenderDrawLineF(r, cx + cosf(a1) * rr, cy + sinf(a1) * rr,
                                        cx + cosf(a2) * rr, cy + sinf(a2) * rr);
                }
        }
    }

    if (clipped) SDL_RenderSetClipRect(r, &clip_was);
    else         SDL_RenderSetClipRect(r, NULL);
}
