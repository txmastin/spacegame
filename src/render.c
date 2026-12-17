#include "render.h"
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
#include "cave.h"
#include "mission.h"
#include "world.h"
#include <math.h>

#define M_PI 3.1415926535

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
#define PASS_GRID 8

/* How far the composite will turn the world. Kept here so anything drawn in
   the pass that has to stay square to the screen -- a status bar, say -- can
   pre-turn itself by the same amount the other way. */
static float pass_turn = 0.0f;

float world_pass_turn(void) {
    return camera_pass_open() ? pass_turn : 0.0f;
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

void world_pass_begin(SDL_Renderer* renderer, float ship_angle) {
    if (!camera_is_pinned()) return;

    // Turn the world until the nose points up the screen. Headings are measured
    // clockwise from +x in a y-down space, so this is the same sense.
    pass_turn = -1.5707963f - ship_angle;

    if (!pass_target) {
        pass_target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                        SDL_TEXTUREACCESS_TARGET,
                                        CAMERA_PASS_SIZE, CAMERA_PASS_SIZE);
        if (!pass_target) return;            // fall back to drawing unrotated
        SDL_SetTextureBlendMode(pass_target, SDL_BLENDMODE_BLEND);
    }

    if (SDL_SetRenderTarget(renderer, pass_target) != 0) return;
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    camera_begin_pass();
}

void world_pass_end(SDL_Renderer* renderer) {
    if (!camera_pass_open()) return;

    camera_end_pass();
    SDL_SetRenderTarget(renderer, NULL);

    float ca = cosf(pass_turn), sa = sinf(pass_turn);

    /* Drawn as textured triangles rather than with SDL_RenderCopyEx, which the
       GL backend silently renders as nothing once an angle is involved. The
       quad is diced into a grid because the software rasteriser overflows on
       triangles this large -- small ones go through both backends cleanly. */
    const float cx = VIEW_WIDTH / 2.0f, cy = VIEW_HEIGHT / 2.0f;
    const float half = CAMERA_PASS_SIZE / 2.0f;
    const int order[6] = { 0, 1, 2, 0, 2, 3 };

    for (int gx = 0; gx < PASS_GRID; gx++) {
        for (int gy = 0; gy < PASS_GRID; gy++) {
            float u0 = (float)gx / PASS_GRID, u1 = (float)(gx + 1) / PASS_GRID;
            float v0 = (float)gy / PASS_GRID, v1 = (float)(gy + 1) / PASS_GRID;

            float lx[4] = { -half + 2*half*u0, -half + 2*half*u1,
                            -half + 2*half*u1, -half + 2*half*u0 };
            float ly[4] = { -half + 2*half*v0, -half + 2*half*v0,
                            -half + 2*half*v1, -half + 2*half*v1 };
            float u[4]  = { u0, u1, u1, u0 };
            float v[4]  = { v0, v0, v1, v1 };

            SDL_Vertex quad[4];
            for (int i = 0; i < 4; i++) {
                quad[i].position.x  = cx + lx[i] * ca - ly[i] * sa;
                quad[i].position.y  = cy + lx[i] * sa + ly[i] * ca;
                quad[i].tex_coord.x = u[i];
                quad[i].tex_coord.y = v[i];
                quad[i].color = (SDL_Color){ 255, 255, 255, 255 };
            }
            SDL_RenderGeometry(renderer, pass_target, quad, 4, order, 6);
        }
    }
}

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
static const ShipClassDef* flown_class(void) {
    return ship_is_owned() ? ship_class_def(ship_get()->ship_class) : NULL;
}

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

    const ShipClassDef* cls = flown_class();
    SDL_Texture* envelope = cls ? sheet_texture(renderer, &cls->shield) : NULL;
    if (envelope) {
        int frame = sprite_frame_at(SDL_GetTicks(), 0,
                                    cls->shield.frames, cls->shield.frame_ms);
        SDL_Color fade = { 255, 255, 255, (Uint8)(70 + 185 * strength) };
        sprite_draw_frame(renderer, envelope,
                          cls->shield.frame_w, cls->shield.frame_h, frame,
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

void draw_player_ship(SDL_Renderer* renderer, const PlayerShip* player) {
    float cx = player->x + player->width / 2.0f - camera_x();
    float cy = player->y + player->height / 2.0f - camera_y();
    float w = player->width;
    float h = player->height;
    float a = player->angle;

    // The hull is a sprite when the art is there and the wireframe when it is
    // not, so a missing or unreadable file costs a log line, not a black screen.
    const ShipClassDef* cls = flown_class();
    SDL_Texture* hull = cls ? sheet_texture(renderer, &cls->hull) : NULL;
    if (hull) {
        sprite_draw_frame(renderer, hull, cls->hull.frame_w, cls->hull.frame_h, 0,
                          cx, cy, PIXEL_SCALE, a, (SDL_Color){ 255, 255, 255, 255 });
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
    const ShipClassDef* cls = flown_class();   // your cannon, your ammunition

    for (int i = 0; i < count; i++) {
        if (!projectiles[i].alive) continue;

        float x = projectiles[i].x - camera_x();
        float y = projectiles[i].y - camera_y();

        // Skip drawing if way offscreen. The bound is the pass extent, not the
        // screen: under a pinned camera the world is drawn into a larger target
        // and screen bounds would clip a band right beside the ship.
        if (x < -20 || x > camera_pass_width() + 20 ||
            y < -20 || y > camera_pass_height() + 20) {
            continue;
        }

        // The player's cannon fires the Kla'ed bullet, animated from the frame
        // it was fired on so a stream of them ripples rather than blinking in
        // unison. Enemy fire keeps its red mark: whose shot is whose has to
        // stay readable at a glance.
        /* Your rounds come from the hull you bought; everyone else's from the
           line they fly with. Either way the animation runs from the frame the
           shot was fired, so a stream of them ripples instead of blinking. */
        const SpriteSheet* gun = (projectiles[i].owner == 0)
                               ? (cls ? &cls->cannon : NULL)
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

/* Which line a ship belongs to, from what it is rather than what it looks like:
   pirates raid in Nairan hulls, the Port Authority patrols in Nautolan ones,
   and a prospector that fought back is still local traffic. */
static FleetArt fleet_of(ShipFaction faction) {
    switch (faction) {
        case FACTION_PIRATE:   return FLEET_NAIRAN;
        case FACTION_POLICE:   return FLEET_NAUTOLAN;
        case FACTION_CIVILIAN:
        default:               return FLEET_KLAED;
    }
}

/* Draws an NPC hull, and says whether it managed to. Prospectors keep the
   random livery they have always had; raiders and patrols come in their own
   colours, so tinting those would only muddy which is which. */
static int draw_npc_hull(SDL_Renderer* renderer, FleetArt fleet, int art,
                         float cx, float cy, float angle, const SDL_Color* livery) {
    const FleetHull* design = fleet_hull(fleet, art);
    SDL_Texture* texture = hull_wireframe ? NULL : sprite_load(renderer, design->sheet.path);
    if (!texture) return 0;

    SDL_Color tint = livery ? (SDL_Color){ livery->r, livery->g, livery->b, 255 }
                            : (SDL_Color){ 255, 255, 255, 255 };
    sprite_draw_frame(renderer, texture, design->sheet.frame_w, design->sheet.frame_h,
                      0, cx, cy, PIXEL_SCALE, angle, tint);
    return 1;
}

void draw_enemy(SDL_Renderer* renderer, const Enemy* enemy) {
    if (!enemy->alive) return;

    SDL_Color tint = enemy->color;
    if (tint.a == 0) tint = (SDL_Color){ 255, 60, 60, 255 };   // legacy fallback

    {
        int civilian = (enemy->faction == FACTION_CIVILIAN);
        const SDL_Color* livery = civilian ? &tint : NULL;
        // Out of control, the hull flickers with fire.
        SDL_Color burning = { 255, 150, 90, 255 };
        if (enemy->type == ENEMY_CRIPPLED && (SDL_GetTicks() / 70) % 3 == 0) livery = &burning;
        if (draw_npc_hull(renderer, fleet_of(enemy->faction), enemy->art,
                          enemy->x - camera_x(), enemy->y - camera_y(),
                          enemy->angle, livery))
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
static void draw_beam_sheet(SDL_Renderer* renderer, float x0, float y0,
                            float x1, float y1, SDL_Color tint,
                            const SpriteSheet* beam) {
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
    float step = beam->frame_h * BEAM_SCALE;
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
                               BEAM_SCALE, angle, tint, keep);
    }
}

// The player's own beam, cut with whatever the hull in the hangar carries.
static void draw_beam(SDL_Renderer* renderer, float x0, float y0,
                      float x1, float y1, SDL_Color tint) {
    const ShipClassDef* cls = flown_class();
    draw_beam_sheet(renderer, x0, y0, x1, y1, tint, cls ? &cls->beam : NULL);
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
                      (SDL_Color){ 150, 200, 210, 200 });
    }

    // The aimed beam always draws, catching something or not.
    if (player->mining_manual) {
        MiningBeam beam = mining_trace_aimed(player, asteroids, acount,
                                             enemies, ecount, NULL, 0);
        draw_beam(renderer, px, py,
                  beam.end_x - camera_x() + (rand() % 10) - 5,
                  beam.end_y - camera_y() + (rand() % 10) - 5,
                  (SDL_Color){ 255, 255, 255, 255 });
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


void draw_fragments(SDL_Renderer* renderer, const Fragment fragments[], int count, Uint32 now) {
    for (int i = 0; i < count; i++) {
        const Fragment* f = &fragments[i];
        if (!f->alive) continue;

        // Blink over the last few seconds so debris never vanishes unannounced.
        Uint32 age = now - f->spawn_time;
        if (age > FRAGMENT_LIFETIME_MS - 5000 && ((age / 200) % 2) == 0) continue;

        SDL_Color tint = ore_color(f->ore);
        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, 255);
        SDL_FRect body = {
            f->x - f->radius - camera_x(), f->y - f->radius - camera_y(),
            f->radius * 2.0f, f->radius * 2.0f
        };
        SDL_RenderFillRectF(renderer, &body);
    }
}

void draw_limpets(SDL_Renderer* renderer, const Limpet limpets[], int count, int active) {
    for (int i = 0; i < count && i < active; i++) {
        const Limpet* drone = &limpets[i];
        if (drone->state == LIMPET_IDLE) continue;   // stowed on the hull

        // Laden drones glow like the ore they carry; empty ones stay cold.
        if (drone->cargo_amount > 0) {
            SDL_Color tint = ore_color(drone->cargo_ore);
            SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, 255);
        } else {
            SDL_SetRenderDrawColor(renderer, 120, 200, 220, 255);
        }

        SDL_FRect body = { drone->x - 3.0f - camera_x(), drone->y - 3.0f - camera_y(),
                           6.0f, 6.0f };
        SDL_RenderFillRectF(renderer, &body);
    }
}

static void draw_port(SDL_Renderer* renderer, const PlayerShip* player, int s) {
    float cx = station_x(s) - camera_x();
    float cy = station_y(s) - camera_y();

    // Far off screen: nothing to draw.
    if (cx < -400 || cy < -400 || cx > VIEW_WIDTH + 400 || cy > VIEW_HEIGHT + 400) return;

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
    if (cx < -VIEW_WIDTH || cy < -VIEW_HEIGHT || cx > 2 * VIEW_WIDTH || cy > 2 * VIEW_HEIGHT) return;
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

/* How long the hull/shield bars stay up after a hit, then how long they take to
   fade out. Same idea as an asteroid's bar: present when it matters, gone when
   it does not. */
#define STATUS_BAR_HOLD_MS 3000
#define STATUS_BAR_FADE_MS 1200

void draw_player_status(SDL_Renderer* renderer, const PlayerShip* player, Uint32 now) {
    Uint32 hit_at = ship_last_damage_time();
    if (hit_at == 0) return;              // never been hit, nothing to show

    Uint32 elapsed = now - hit_at;
    if (elapsed > STATUS_BAR_HOLD_MS + STATUS_BAR_FADE_MS) return;

    float alpha = 1.0f;
    if (elapsed > STATUS_BAR_HOLD_MS)
        alpha = 1.0f - (float)(elapsed - STATUS_BAR_HOLD_MS) / (float)STATUS_BAR_FADE_MS;
    Uint8 a = (Uint8)(255.0f * alpha);

    float cx = player->x + player->width / 2.0f - camera_x();
    float cy = player->y + player->height / 2.0f - camera_y();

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
                                livery, fleet_beam(FLEET_KLAED));
            }
        }

        if (draw_npc_hull(renderer, FLEET_KLAED, m->art, cx, cy, a, &m->color))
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
