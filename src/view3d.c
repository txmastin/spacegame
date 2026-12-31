#include "session.h"
#include "view3d.h"
#include "view.h"
#include "retro.h"
#include "camera.h"
#include "render.h"
#include "arms.h"
#include "shipfx.h"
#include "vfx.h"
#include "station.h"
#include "cave.h"
#include "mission.h"
#include "anim.h"
#include "fleetart.h"
#include "pixel.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>

/* How far out things show, measured from the ship: full
   strength out to the first figure, gone by the second. Rocks and ships fade
   before the ring where new ones are spawned, so nothing pops in. Ports and
   hollow rocks are fixed in the world and show from further off. */
#define FOG_NEAR       5700.0f
#define FOG_FAR        6900.0f
#define LANDMARK_MIN_PX 34.0f      // half the least a far port shows, on screen, out to...
#define LANDMARK_FULL_RANGE 3500.0f // ...this far; beyond, less in step with the range...
#define LANDMARK_LEAST_PX 0.5f     // ...down to a single pixel
#define FOG_PORT_NEAR  1e9f     // ports: never lost in the fog, however far
#define FOG_PORT_FAR   2e9f
#define FADE_CLOSE      110.0f   // and they fade as they come right up to the eye

/* The atlas each frame's objects are drawn into: square pages, packed in rows. */
#define PAGE_SIZE   2048
#define PAGE_MAX    4
#define CELL_PAD    3
#define CELL_MAX    1024          // no one cell bigger than this
#define DETAIL_MAX  2.0f          // pixels per world pixel, at most, in a cell

#define ITEM_MAX 9000
#define STAR_COUNT 2200
#define DUST_COUNT 500   // the specks streaming past, that show how you are moving

enum {
    ITEM_STATION, ITEM_CAVE, ITEM_PLAYER, ITEM_ROCK, ITEM_MINER, ITEM_FRAGMENT, ITEM_ROVER,
    ITEM_ENEMY, ITEM_WRECK, ITEM_SHOT, ITEM_VFX, ITEM_DECOY, ITEM_OTHER,
    ITEM_DUST, ITEM_BEAMS          // drawn straight to the screen, no cell
};

typedef struct {
    int   kind, index;
    float x, y, z, reach;          // world centre, and how far its drawing spreads
    float turn;                    // how far its cell is turned on screen
    float squash, squash_at;       // shortened this much along this screen angle (1: not at all)
    CameraProjection p;
    float alpha;
    float k;                       // the cell's pixels per world pixel
    int   page, cx, cy, side;      // where its cell is
    int far_port;         // a port drawn as a mark, not from its art
} Item;

static Item items[ITEM_MAX];
static Item* order[ITEM_MAX];
static int item_count;

static SDL_Texture* pages[PAGE_MAX];
static SDL_Renderer* page_owner = NULL;
static int premultiplied = 0;      // the pages blend as premultiplied alpha

typedef struct { float dx, dy, dh; Uint8 bright; Uint8 big; } SkyStar;
static SkyStar stars[STAR_COUNT];
typedef struct { float x, y, z; float lsx, lsy; int seen; } Mote;
static Mote dust[DUST_COUNT];
static int sky_made = 0;

static float frand(void) { return (float)rand() / (float)RAND_MAX; }

/* The sky, made once: stars spread evenly over the whole sphere (an even
   height and an even turn about the pole make an even spread), some of them
   brighter and bigger -- big enough to come through the retro filter's grid. Seeded so it is the same sky every time. */
static void make_sky(void) {
    unsigned seed = 0x5eed1234u;
    #define NEXT() (seed = seed * 1664525u + 1013904223u, (float)(seed >> 8) / 16777216.0f)
    for (int i = 0; i < STAR_COUNT; i++) {
        float h = NEXT() * 2.0f - 1.0f, a = NEXT() * 6.2831853f, ring = sqrtf(1.0f - h * h);
        stars[i].dx = cosf(a) * ring;
        stars[i].dy = sinf(a) * ring;
        stars[i].dh = h;
        float b = NEXT();
        stars[i].bright = (Uint8)(120 + b * b * 135);
        // Their size: most a pixel, a third two across, a few three.
        float size = NEXT();
        stars[i].big = size < 0.06f ? 2 : size < 0.36f ? 1 : 0;
    }
    #undef NEXT
    sky_made = 1;
}

// Dust kept in a box round the ship: what drifts out of it comes back in the far side.
#define DUST_SPAN    400.0f   // world: four times that, as the cockpit sees it

static float wrap_near(float v, float centre, float span) {
    while (v < centre - span) v += 2.0f * span;
    while (v > centre + span) v -= 2.0f * span;
    return v;
}

static int placed = 0;   // the dust is round you yet
static void tend_dust(float px, float py, float pz) {
    for (int i = 0; i < DUST_COUNT; i++) {
        Mote* m = &dust[i];
        if (!placed) {
            m->x = px + (frand() * 2.0f - 1.0f) * DUST_SPAN;
            m->y = py + (frand() * 2.0f - 1.0f) * DUST_SPAN;
            m->z = pz + (frand() * 2.0f - 1.0f) * DUST_SPAN;
            m->seen = 0;
            continue;
        }
        float nx = wrap_near(m->x, px, DUST_SPAN), ny = wrap_near(m->y, py, DUST_SPAN);
        float nz = wrap_near(m->z, pz, DUST_SPAN);
        if (nx != m->x || ny != m->y || nz != m->z) m->seen = 0;   // came round: no streak from the far side
        m->x = nx;
        m->y = ny;
        m->z = nz;
    }
    placed = 1;
}

/* Every sprite is drawn as from above: the nose of a ship along its heading
   across the old plane. On screen it is turned so the nose points the way the
   ship is going as you see it -- down the screen going away from you, up it
   coming at you -- and something with no heading turns with your roll. */
static float base_turn = 0.0f;
/* How strongly toward-or-away shows on a ship: + puts one flying away nose
   down the screen and one coming at you nose up; - the other way round. */
#define FACING_TILT 0.6f

static void settle_base_turn(void) {
    Vec3 up = camera_eye_up(), right = camera_eye_right();
    // Looking straight up or down the old plane's up, the roll is undefined: hold it.
    if (fabsf(up.z) + fabsf(right.z) > 0.15f) base_turn = -atan2f(-right.z, up.z);
}

static float screen_angle_of(Vec3 d, float tilt) {
    float vx = v3dot(d, camera_eye_right());
    float vy = -v3dot(d, camera_eye_up()) + v3dot(d, camera_eye_fwd()) * tilt;
    if (vx * vx + vy * vy < 1e-6f) return 1.5707963f;   // straight down the screen
    return atan2f(vy, vx);
}

// The turn for a cell whose sprite points along `heading` across the plane while
// the thing itself goes along `d`.
static float turn_for(float heading, Vec3 d, float tilt) {
    return screen_angle_of(d, tilt) - heading;
}

static float fog(float dist, float near, float far) {
    if (dist <= near) return 1.0f;
    if (dist >= far) return 0.0f;
    return 1.0f - (dist - near) / (far - near);
}

static Item* add(int kind, int index, float x, float y, float z, float reach,
                 Vec3 eye, float near, float far) {
    if (item_count >= ITEM_MAX) return NULL;
    Item* it = &items[item_count];
    float a = fog(dist3(x, y, z, eye.x, eye.y, eye.z), near, far);
    if (a <= 0.01f) return NULL;
    if (!camera_project(x, y, z, &it->p)) return NULL;
    /* A port is a landmark: however far, it shows at least this big, so it
       can be steered by -- not shrunk to a speck under its name. */
    it->far_port = 0;
    it->squash = 1.0f; it->squash_at = 0.0f;
    if (kind == ITEM_STATION || kind == ITEM_CAVE) {
        // The floor itself shrinks with range, so a far port still reads as far.
        float dist = dist3(x, y, z, eye.x, eye.y, eye.z);
        // Falling off with the square of the range: a far port to a speck, then a pixel.
        float k = LANDMARK_FULL_RANGE / (dist > 1.0f ? dist : 1.0f);
        float floor_px = LANDMARK_MIN_PX * k * k;
        if (floor_px > LANDMARK_MIN_PX) floor_px = LANDMARK_MIN_PX;
        if (floor_px < LANDMARK_LEAST_PX) floor_px = LANDMARK_LEAST_PX;
        if (reach * it->p.scale < floor_px) it->p.scale = floor_px / reach;
        /* Small on screen, its line art squeezed into a few pixels would
           shimmer in and out as you move: drawn as a solid mark instead. */
        if (kind == ITEM_STATION && reach * it->p.scale < LANDMARK_MIN_PX * 1.5f) it->far_port = 1;
    }
    // Off the screen altogether.
    float half = reach * it->p.scale;
    if (it->p.sx + half < 0 || it->p.sx - half > VIEW_WIDTH ||
        it->p.sy + half < 0 || it->p.sy - half > VIEW_HEIGHT) return NULL;
    if (it->p.depth < FADE_CLOSE) a *= (it->p.depth - CAMERA_NEAR) / (FADE_CLOSE - CAMERA_NEAR);
    if (a <= 0.01f) return NULL;
    it->kind = kind;
    it->index = index;
    it->x = x;
    it->y = y;
    it->z = z;
    it->reach = reach;
    it->turn = base_turn;
    it->alpha = a > 1.0f ? 1.0f : a;
    item_count++;
    return it;
}

// A thing with a heading: its cell turned to point the way it goes.
static void add_headed(int kind, int index, float x, float y, float z, float reach, Vec3 eye,
                       float heading, Vec3 d) {
    Item* it = add(kind, index, x, y, z, reach, eye, FOG_NEAR, FOG_FAR);
    /* Ships by the rule above. Shots and effects follow where they are seen
       to go -- up the screen flying away -- or a rocket would fly tail first.
       So do your own drones: seen from your side, going out from you, they
       read the right way up only that way round. */
    int ship = kind == ITEM_ENEMY || kind == ITEM_MINER || kind == ITEM_OTHER;
    if (it) it->turn = turn_for(heading, d, ship ? FACING_TILT : -FACING_TILT);
}

/* A shot, as it is seen to go: by its motion past you (yours moving with you
   leaves only the muzzle's push), and shorter the more of that is straight
   away from you or at you -- a round going off down the sight is end on, not
   a streak across the view. */
static void add_shot(int index, const Projectile* p, const PlayerShip* pl, Vec3 eye) {
    Vec3 d = v3(p->vx - pl->vx, p->vy - pl->vy, p->vz - pl->vz);
    if (v3len(d) < 0.001f) d = v3(p->vx, p->vy, p->vz);
    if (v3len(d) < 0.001f) d = heading_dir(p->angle, 0.0f);
    d = v3norm(d);
    Item* it = add(ITEM_SHOT, index, p->x, p->y, p->z, 48.0f, eye, FOG_NEAR, FOG_FAR);
    if (!it) return;
    it->turn = turn_for(p->angle, d, -FACING_TILT);
    float along = v3dot(d, camera_eye_fwd());
    float across = sqrtf(fmaxf(0.0f, 1.0f - along * along));
    it->squash = across < 0.22f ? 0.22f : across;
    it->squash_at = it->turn + p->angle;
}

/* How far a hull's drawing reaches from its middle, whichever way it is
   turned: half its diagonal, and a margin for its engines and bars. */
static float hull_reach(int fleet, int art) {
    const FleetHull* h = fleet_hull((FleetArt)fleet, art);
    float side = h ? (float)(h->sheet.frame_w > h->sheet.frame_h ? h->sheet.frame_w : h->sheet.frame_h) : 64.0f;
    return side * PIXEL_SCALE * 0.75f + 24.0f;
}

/* Everything that is to be drawn this frame, with where it lands. */
static void gather(const View3dScene* s) {
    const PlayerShip* pl = s->player;
    Vec3 eye = v3(pl->x + pl->width / 2.0f, pl->y + pl->height / 2.0f, pl->z);
    item_count = 0;

    // Ports and hollow rocks hang where the old plane was, at height 0.
    for (int i = 0; i < station_count(); i++)
        add(ITEM_STATION, i, station_x(i), station_y(i), 0.0f, STATION_DOCK_RANGE + 6.0f, eye,
            FOG_PORT_NEAR, FOG_PORT_FAR);
    float cx, cy;
    int landable;
    if (cave_site(&cx, &cy, &landable))
        add(ITEM_CAVE, -1, cx, cy, 0.0f, landable ? CAVE_LAND_RANGE + 6.0f : CAVE_RADIUS * 1.3f, eye,
            FOG_PORT_NEAR, FOG_PORT_FAR);
    for (int k = 0; k < mission_active_count(); k++) {
        const Mission* m = mission_active_get(k);
        if (m && m->type == MISSION_BOUNTY && m->holed_up && !m->complete)
            add(ITEM_CAVE, k, m->x, m->y, 0.0f, CAVE_LAND_RANGE + 6.0f, eye, FOG_PORT_NEAR, FOG_PORT_FAR);
    }
    // Your own hull is round you, not in front of you: the cockpit draws it.

    for (int i = 0; i < s->asteroid_count; i++) {
        const Asteroid* r = &s->asteroids[i];
        if (r->alive) add(ITEM_ROCK, i, r->x, r->y, r->z, r->radius * 1.25f + 18.0f, eye, FOG_NEAR, FOG_FAR);
    }
    for (int i = 0; i < s->miner_count; i++) {
        const NpcMiner* m = &s->miners[i];
        if (m->alive)
            add_headed(ITEM_MINER, i, m->x, m->y, m->z,
                       hull_reach(m->fleet, m->art), eye,
                       m->angle, heading_dir(m->angle, m->pitch));
    }
    // Split screen: the other player's ship, as its yard drew it.
    for (int i = 0; i < s->other_count; i++) {
        const PlayerShip* o = s->others[i];
        if (!o || o->destroyed) continue;
        add_headed(ITEM_OTHER, i, o->x + o->width / 2.0f, o->y + o->height / 2.0f, o->z,
                   180.0f, eye, o->angle, o->fwd);
    }
    for (int i = 0; i < s->fragment_count; i++) {
        const Fragment* f = &s->fragments[i];
        if (f->alive) add(ITEM_FRAGMENT, i, f->x, f->y, f->z, 26.0f, eye, FOG_NEAR, FOG_FAR);
    }
    for (int i = 0; i < s->rover_count && i < s->rovers_active; i++) {
        const Rover* d = &s->rovers[i];
        if (d->state == ROVER_IDLE) continue;
        Vec3 dir;
        float heading = rover_heading(i, &dir);
        add_headed(ITEM_ROVER, i, d->x, d->y, d->z, 24.0f, eye, heading, dir);   // nose the way it flies
    }
    for (int i = 0; i < s->enemy_count; i++) {
        const Enemy* e = &s->enemies[i];
        if (e->alive)
            add_headed(ITEM_ENEMY, i, e->x, e->y, e->z, hull_reach(e->fleet, e->art), eye,
                       e->angle, heading_dir(e->angle, e->pitch));
    }
    for (int i = 0; i < SHIPFX_WRECKS_MAX; i++) {
        float x, y, z, reach;
        if (shipfx_wreck_where(i, &x, &y, &z, &reach))
            add(ITEM_WRECK, i, x, y, z, reach, eye, FOG_NEAR, FOG_FAR);
    }
    for (int i = 0; i < s->projectile_count; i++) {
        const Projectile* p = &s->projectiles[i];
        if (!p->alive) continue;
        add_shot(i, p, pl, eye);
    }
    for (int i = 0; i < VFX_MAX; i++) {
        float x, y, z, reach, heading;
        if (!vfx_where(VFX_SPACE, i, &x, &y, &z, &reach)) continue;
        if (vfx_heading(VFX_SPACE, i, &heading))
            add_headed(ITEM_VFX, i, x, y, z, reach, eye, heading, heading_dir(heading, 0.0f));
        else
            add(ITEM_VFX, i, x, y, z, reach, eye, FOG_NEAR, FOG_FAR);
    }
    float dx, dy, dz;
    if (arms_decoy_at(&dx, &dy, &dz)) add(ITEM_DECOY, 0, dx, dy, dz, 90.0f, eye, FOG_NEAR, FOG_FAR);


    // The dust, each mote on its own.
    for (int i = 0; i < DUST_COUNT && item_count < ITEM_MAX; i++) {
        Mote* m = &dust[i];
        Item* it = &items[item_count];
        if (!camera_project(m->x, m->y, m->z, &it->p)) { m->seen = 0; continue; }
        if (it->p.sx < -20 || it->p.sx > VIEW_WIDTH + 20 || it->p.sy < -20 || it->p.sy > VIEW_HEIGHT + 20) {
            m->seen = 0;
            continue;
        }
        float f = fog(dist3(m->x, m->y, m->z, eye.x, eye.y, eye.z), DUST_SPAN * 0.5f, DUST_SPAN);
        if (it->p.depth < FADE_CLOSE) f *= (it->p.depth - CAMERA_NEAR) / (FADE_CLOSE - CAMERA_NEAR);
        it->kind = ITEM_DUST;
        it->index = i;
        it->alpha = f;
        item_count++;
    }
}

static int far_first(const void* a, const void* b) {
    float da = (*(Item* const*)a)->p.depth, db = (*(Item* const*)b)->p.depth;
    return (da < db) - (da > db);
}

static int ensure_pages(SDL_Renderer* r) {
    if (page_owner != r) {
        for (int i = 0; i < PAGE_MAX; i++) pages[i] = NULL;   // the old renderer took them with it
        page_owner = r;
    }
    return 1;
}

static SDL_Texture* page(SDL_Renderer* r, int i) {
    if (pages[i]) return pages[i];
    pages[i] = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, PAGE_SIZE, PAGE_SIZE);
    if (!pages[i]) return NULL;
    SDL_SetTextureScaleMode(pages[i], SDL_ScaleModeNearest);
    /* Cells are drawn onto clear pages, which leaves their colour already
       multiplied by its alpha -- and additive glows with no alpha at all. Laid
       on as premultiplied, both come out right. Where the renderer cannot,
       plain blending is near enough: glows are lost and edges darken a touch. */
    SDL_BlendMode pre = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                                                   SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ONE,
                                                   SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    premultiplied = SDL_SetTextureBlendMode(pages[i], pre) == 0;
    if (!premultiplied) SDL_SetTextureBlendMode(pages[i], SDL_BLENDMODE_BLEND);
    return pages[i];
}

/* Room in the atlas for each cell: rows across each page, as tall as their
   tallest cell. The detail a cell is drawn at follows how big it shows on
   screen, so a far rock costs a few pixels and a near one a few hundred. */
static void pack(void) {
    int pg = 0, x = 0, y = 0, row = 0;
    for (int i = 0; i < item_count; i++) {
        Item* it = order[i];
        it->page = -1;
        if (it->kind == ITEM_DUST || it->kind == ITEM_BEAMS) continue;
        float k = it->p.scale;
        if (k > DETAIL_MAX) k = DETAIL_MAX;
        int side = (int)ceilf(2.0f * it->reach * k) + 2 * CELL_PAD;
        if (side > CELL_MAX) {
            k = (CELL_MAX - 2 * CELL_PAD) / (2.0f * it->reach);
            side = CELL_MAX;
        }
        if (x + side > PAGE_SIZE) { x = 0; y += row; row = 0; }
        if (y + side > PAGE_SIZE) { pg++; x = y = row = 0; }
        if (pg >= PAGE_MAX) return;            // out of room: the rest go undrawn
        it->k = k;
        it->page = pg;
        it->cx = x;
        it->cy = y;
        it->side = side;
        x += side;
        if (side > row) row = side;
    }
}

static void draw_item_cell(SDL_Renderer* r, const View3dScene* s, const Item* it) {
    switch (it->kind) {
        case ITEM_STATION:  draw_station_one(r, s->player, it->index); break;
        case ITEM_CAVE:     draw_cave_site_one(r, s->player, it->index); break;
        case ITEM_PLAYER:
            draw_player_ship(r, s->player);
            arms_draw_player_fx(r, s->player, s->boosting);
            break;
        case ITEM_ROCK:     draw_asteroids(r, &s->asteroids[it->index], 1); break;
        case ITEM_MINER: {   // its beam is drawn in the open, below
            NpcMiner hull = s->miners[it->index];
            hull.target = -1;
            draw_npc_miners(r, &hull, 1, s->asteroids, s->asteroid_count);
            break;
        }
        case ITEM_FRAGMENT: draw_fragment(r, s->fragments, it->index, SDL_GetTicks()); break;
        case ITEM_ROVER:    draw_rover(r, s->rovers, it->index); break;
        case ITEM_ENEMY:
            draw_enemies(r, &s->enemies[it->index], 1);
            arms_draw_enemy_fx(r, &s->enemies[it->index], it->index);
            break;
        case ITEM_WRECK:    shipfx_draw_wreck(r, it->index, camera_x(), camera_y()); break;
        case ITEM_SHOT:     draw_projectiles(r, &s->projectiles[it->index], 1); break;
        case ITEM_VFX:      vfx_draw_one(r, VFX_SPACE, it->index, camera_x(), camera_y(), 1.0f, world_pass_turn()); break;
        case ITEM_DECOY:    arms_draw_decoy(r); break;
        case ITEM_OTHER:    draw_other_ship(r, s->others[it->index], s->other_looks[it->index]); break;
        default: break;
    }
}

/* Each object into its cell: its own draw code, with the camera's origin set
   so its centre lands in the middle of the cell, at the cell's detail. */
/* Where the finished view goes: the window, or a texture (a coarser grid, say),
   drawn at `out_scale` of the full screen's coordinates. */
static SDL_Texture* out_target = NULL;
static float out_scale = 1.0f;

static void render_cells(SDL_Renderer* r, const View3dScene* s) {
    for (int pg = 0; pg < PAGE_MAX; pg++) {
        int any = 0;
        for (int i = 0; i < item_count; i++) if (items[i].page == pg) { any = 1; break; }
        if (!any) continue;
        SDL_Texture* t = page(r, pg);
        if (!t || SDL_SetRenderTarget(r, t) != 0) {
            for (int i = 0; i < item_count; i++) if (items[i].page == pg) items[i].page = -1;
            continue;
        }
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
        SDL_RenderClear(r);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        for (int i = 0; i < item_count; i++) {
            Item* it = &items[i];
            if (it->page != pg) continue;
            float k = it->k;
            float mid_x = it->cx + it->side / 2.0f, mid_y = it->cy + it->side / 2.0f;
            SDL_RenderSetScale(r, k, k);
            SDL_Rect clip = { (int)floorf(it->cx / k), (int)floorf(it->cy / k),
                              (int)ceilf(it->side / k), (int)ceilf(it->side / k) };
            SDL_RenderSetClipRect(r, &clip);
            camera_push_origin(it->x - mid_x / k, it->y - mid_y / k);
            render_set_view_turn(1, it->turn);   // what stands upright, stands upright on screen
            draw_item_cell(r, s, it);
            camera_pop_origin();
        }
        SDL_RenderSetClipRect(r, NULL);
        SDL_RenderSetScale(r, 1.0f, 1.0f);
    }
    SDL_SetRenderTarget(r, out_target ? out_target : view_target());
    SDL_RenderSetScale(r, out_scale, out_scale);
    render_set_view_turn(0, 0.0f);
}

void view3d_set_output(SDL_Texture* target, float scale) {
    out_target = target;
    out_scale = scale > 0.0f ? scale : 1.0f;
}

/* A cell onto the screen at its depth: scaled, turned with the view, faded. */
static void blit(SDL_Renderer* r, const Item* it) {
    float turn = it->turn;
    SDL_Texture* t = pages[it->page];
    if (!t) return;
    float half = (it->side / 2.0f) / it->k * it->p.scale;
    float ca = cosf(turn), sa = sinf(turn);
    float lx[4] = { -half, half, half, -half }, ly[4] = { -half, -half, half, half };
    float u0 = (float)it->cx / PAGE_SIZE, u1 = (float)(it->cx + it->side) / PAGE_SIZE;
    float v0 = (float)it->cy / PAGE_SIZE, v1 = (float)(it->cy + it->side) / PAGE_SIZE;
    float u[4] = { u0, u1, u1, u0 }, v[4] = { v0, v0, v1, v1 };
    Uint8 a = (Uint8)(it->alpha * 255.0f);
    SDL_Color c = premultiplied ? (SDL_Color){ a, a, a, a } : (SDL_Color){ 255, 255, 255, a };
    SDL_Vertex q[4];
    float sq = it->squash > 0.0f && it->squash < 1.0f ? it->squash : 1.0f;
    float ax = cosf(it->squash_at), ay = sinf(it->squash_at);
    for (int i = 0; i < 4; i++) {
        float ox = lx[i] * ca - ly[i] * sa, oy = lx[i] * sa + ly[i] * ca;
        if (sq < 1.0f) {   // shortened along its line of flight
            float par = ox * ax + oy * ay;
            ox -= par * (1.0f - sq) * ax;
            oy -= par * (1.0f - sq) * ay;
        }
        q[i].position.x = it->p.sx + ox;
        q[i].position.y = it->p.sy + oy;
        q[i].tex_coord.x = u[i];
        q[i].tex_coord.y = v[i];
        q[i].color = c;
    }
    static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(r, t, q, 4, tri, 6);
}

/* TRYING OUT, with the retro filter on: a rock lit up -- a glow of its ore's
   colour behind it, and its own picture laid on again as light, so it shines
   out of the dark instead of sitting in it. */
static SDL_Color brighten(SDL_Color c) {
    // Toward white, so even a dull ore glows.
    return (SDL_Color){ (Uint8)(c.r + (255 - c.r) / 2), (Uint8)(c.g + (255 - c.g) / 2),
                        (Uint8)(c.b + (255 - c.b) / 2), 255 };
}

static void glow_behind_rock(SDL_Renderer* r, const View3dScene* s, const Item* it) {
    const Asteroid* a = &s->asteroids[it->index];
    float half = (it->side / 2.0f) / it->k * it->p.scale;
    SDL_Color c = brighten(render_ore_color(a->dominant_ore));
    // Close round it, however near: a halo, not a ball of light.
    float outer = half * 1.5f < half + 50.0f ? half * 1.5f : half + 50.0f;
    render_glow(r, it->p.sx, it->p.sy, outer, c, 0.6f * it->alpha);
}

static void shine_rock(SDL_Renderer* r, const Item* it) {
    SDL_Texture* t = pages[it->page];
    if (!t || !premultiplied) return;
    SDL_BlendMode was;
    SDL_GetTextureBlendMode(t, &was);
    // Added in, colour only: the rock again, as light.
    SDL_SetTextureBlendMode(t, SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
        SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD));
    Item lit = *it;
    lit.alpha *= 0.6f;   // lit, not burnt out: its shape still shows
    blit(r, &lit);
    SDL_SetTextureBlendMode(t, was);
}

/* A port too far off for its own line art to hold together: drawn straight
   on the screen instead, a solid octagon in its colours with a glow behind,
   the size the landmark floor gives it. */
static void mark_port(SDL_Renderer* r, const View3dScene* s, const Item* it) {
    int i = it->index;
    SDL_Color c = !station_is_alive(i)               ? (SDL_Color){ 110, 100, 95, 255 }
                : station_hull(i) < STATION_MAX_HULL  ? (SDL_Color){ 235, 110, 90, 255 }
                : station_dock_target(s->player) == i ? (SDL_Color){ 150, 255, 150, 255 }
                :                                       (SDL_Color){ 235, 190, 80, 255 };
    float outer = STATION_RADIUS * it->p.scale, inner = outer * 0.55f;
    // Its own picture, small, over a glow in its colours.
    if (outer >= 3.0f && station_is_alive(i)) {
        render_glow(r, it->p.sx, it->p.sy, outer * 1.9f, c, 0.25f * it->alpha);
        if (render_station_mark(r, i, it->p.sx, it->p.sy, outer, it->turn, (Uint8)(255 * it->alpha))) return;
    }
    if (outer < 3.0f) {
        /* Too small for its shape: a dot. Three pixels a side, not one -- the
           view is scaled to the window, and a lone pixel can fall between the
           screen's own and blink out from one frame to the next. */
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, (Uint8)(255 * it->alpha));
        SDL_Rect dot = { (int)lroundf(it->p.sx) - 1, (int)lroundf(it->p.sy) - 1, 3, 3 };
        SDL_RenderFillRect(r, &dot);
        return;
    }
    render_glow(r, it->p.sx, it->p.sy, outer * 1.9f, c, 0.35f * it->alpha);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, (Uint8)(255 * it->alpha));
    for (int k = 0; k < 8; k++) {
        float a1 = it->turn + k * 0.7853982f, a2 = a1 + 0.7853982f;
        for (int t = 0; t < 2; t++) {            // two pixels thick
            float ro = outer - t, ri = inner - t;
            SDL_RenderDrawLineF(r, it->p.sx + cosf(a1) * ro, it->p.sy + sinf(a1) * ro,
                                it->p.sx + cosf(a2) * ro, it->p.sy + sinf(a2) * ro);
            SDL_RenderDrawLineF(r, it->p.sx + cosf(a1) * ri, it->p.sy + sinf(a1) * ri,
                                it->p.sx + cosf(a2) * ri, it->p.sy + sinf(a2) * ri);
        }
        if (k % 2 == 0)
            SDL_RenderDrawLineF(r, it->p.sx + cosf(a1) * inner, it->p.sy + sinf(a1) * inner,
                                it->p.sx + cosf(a1) * outer, it->p.sy + sinf(a1) * outer);
    }
}

/* Ore you can scoop, marked so it is not taken for a far-off rock: a halo
   in its ore's colour that never shrinks below a readable size, and a thin
   ring round it turning slowly, breathing in and out. */
static void mark_fragment(SDL_Renderer* r, const View3dScene* s, const Item* it, Uint32 now) {
    const Fragment* f = &s->fragments[it->index];
    SDL_Color c = render_ore_color(f->ore);
    float phase = now / 420.0f + it->index * 0.9f;
    float breathe = 0.7f + 0.3f * sinf(phase);
    float body = 26.0f * it->p.scale;              // how big the chunk shows
    float halo = body * 1.6f;
    if (halo < 18.0f) halo = 18.0f;
    render_glow(r, it->p.sx, it->p.sy, halo, c, it->alpha * breathe * 0.9f);

    float ring = body * 0.9f;
    if (ring < 9.0f) ring = 9.0f;
    ring *= 0.92f + 0.08f * sinf(phase);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, (Uint8)(it->alpha * 200.0f * breathe));
    float spin = now / 1400.0f + it->index;
    for (int k = 0; k < 8; k++) {                   // eight dashes round, gaps between
        float a0 = spin + k * 0.7853982f, a1 = a0 + 0.42f;
        SDL_RenderDrawLineF(r, it->p.sx + cosf(a0) * ring, it->p.sy + sinf(a0) * ring,
                            it->p.sx + cosf(a1) * ring, it->p.sy + sinf(a1) * ring);
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}

static void draw_mote(SDL_Renderer* r, const Item* it) {
    Mote* m = &dust[it->index];
    Uint8 a = (Uint8)(it->alpha * 150.0f);
    SDL_SetRenderDrawColor(r, 170, 185, 210, a);
    // A streak from where it was last frame: long when you are moving or turning fast.
    if (m->seen) {
        float dx = it->p.sx - m->lsx, dy = it->p.sy - m->lsy;
        if (dx * dx + dy * dy < 160.0f * 160.0f) SDL_RenderDrawLineF(r, m->lsx, m->lsy, it->p.sx, it->p.sy);
    }
    float size = it->p.scale > 1.2f ? 2.0f : 1.0f;
    SDL_FRect dot = { it->p.sx - size / 2, it->p.sy - size / 2, size, size };
    SDL_RenderFillRectF(r, &dot);
    m->lsx = it->p.sx;
    m->lsy = it->p.sy;
    m->seen = 1;
}

/* TRYING OUT, with the retro filter on: the sky lit up -- each star a hard
   bright core in a soft halo of its own colour, most of them icy, some pink,
   some amber, the brightest twinkling. */
static void draw_glowing_sky(SDL_Renderer* r) {
    static const SDL_Color TINT[3] = { { 170, 235, 255, 255 }, { 255, 140, 200, 255 }, { 255, 210, 130, 255 } };
    Uint32 now = SDL_GetTicks();
    for (int i = 0; i < STAR_COUNT; i++) {
        float sx, sy;
        if (!camera_project_direction(stars[i].dx, stars[i].dy, stars[i].dh, &sx, &sy)) continue;
        if (sx < -20 || sx >= VIEW_WIDTH + 20 || sy < -20 || sy >= VIEW_HEIGHT + 20) continue;
        unsigned h = (unsigned)i * 2654435761u;
        SDL_Color c = TINT[(h >> 8) % 10 < 7 ? 0 : (h >> 8) % 10 < 9 ? 1 : 2];
        float b = (stars[i].bright - 120) / 135.0f;                 // 0 .. 1
        if (stars[i].bright > 200)                                  // a slow twinkle
            b *= 0.75f + 0.25f * sinf(now * 0.002f + (float)(h & 1023));
        // Points of light, not discs: a rock up close should always read bigger.
        float halo = 2.0f + b * 5.0f + stars[i].big * 2.0f;
        render_glow(r, sx, sy, halo, c, 0.35f + 0.4f * b);
        if (stars[i].big == 2) render_glow(r, sx, sy, halo * 0.5f, (SDL_Color){ 255, 255, 255, 255 }, 0.6f);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        float side = stars[i].big ? 2.0f : 1.0f;
        SDL_FRect dot = { sx - side / 2, sy - side / 2, side, side };
        SDL_RenderFillRectF(r, &dot);
    }
}

static void draw_sky(SDL_Renderer* r) {
    if (retro_on()) { draw_glowing_sky(r); return; }
    for (int i = 0; i < STAR_COUNT; i++) {
        float sx, sy;
        if (!camera_project_direction(stars[i].dx, stars[i].dy, stars[i].dh, &sx, &sy)) continue;
        if (sx < 0 || sx >= VIEW_WIDTH || sy < 0 || sy >= VIEW_HEIGHT) continue;
        Uint8 b = stars[i].bright;
        SDL_SetRenderDrawColor(r, b, b, (Uint8)(b > 235 ? 255 : b + 20), 255);
        if (stars[i].big) {
            float side = stars[i].big == 2 ? 3.0f : 2.0f;
            SDL_FRect dot = { sx - 1, sy - 1, side, side };
            SDL_RenderFillRectF(r, &dot);
        } else {
            SDL_RenderDrawPointF(r, sx, sy);
        }
    }
}

void view3d_draw_world(SDL_Renderer* r, const View3dScene* s) {
    if (!sky_made) make_sky();
    ensure_pages(r);
    const PlayerShip* pl = s->player;

    settle_base_turn();
    tend_dust(pl->x + pl->width / 2.0f, pl->y + pl->height / 2.0f, pl->z);
    track_rovers(s->rovers, s->rover_count, s->rovers_active);
    gather(s);
    for (int i = 0; i < item_count; i++) order[i] = &items[i];
    qsort(order, (size_t)item_count, sizeof(order[0]), far_first);
    pack();
    render_cells(r, s);

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 3, 4, 9, 255);
    SDL_RenderClear(r);
    draw_sky(r);

    /* A prospector's beam goes in at the prospector's own depth: over the rock
       it cuts when the rock is beyond it, under anything nearer. One out of
       view still cuts into it, so its beam goes in first, behind everything. */
    static unsigned char beamed[NPC_MAX_MINERS];
    memset(beamed, 0, sizeof(beamed));
    for (int i = 0; i < item_count; i++)
        if (order[i]->kind == ITEM_MINER && order[i]->index >= 0 && order[i]->index < NPC_MAX_MINERS)
            beamed[order[i]->index] = 1;
    for (int i = 0; i < s->miner_count && i < NPC_MAX_MINERS; i++)
        if (!beamed[i]) draw_npc_beam_projected(r, &s->miners[i], s->asteroids, s->asteroid_count);

    for (int i = 0; i < item_count; i++) {
        const Item* it = order[i];
        if (it->kind == ITEM_DUST) { draw_mote(r, it); continue; }
        if (it->kind == ITEM_STATION && it->far_port) { mark_port(r, s, it); continue; }
        int lit_rock = it->kind == ITEM_ROCK && retro_on() && it->index >= 0 && it->index < s->asteroid_count;
        if (lit_rock) glow_behind_rock(r, s, it);
        if (it->page >= 0) blit(r, it);
        if (lit_rock && it->page >= 0) shine_rock(r, it);
        if (it->kind == ITEM_FRAGMENT) mark_fragment(r, s, it, SDL_GetTicks());
        if (it->kind == ITEM_MINER && it->index >= 0 && it->index < s->miner_count)
            draw_npc_beam_projected(r, &s->miners[it->index], s->asteroids, s->asteroid_count);
    }
    // Your beams start at your guns, nearer than anything: over all they hit,
    // however full the frame is.
    draw_beams_projected(r, pl, s->mining_beam, s->asteroids, s->asteroid_count,
                         s->enemies, s->enemy_count);
    // And the other players', from their guns: mining and weapon beams alike.
    for (int i = 0; i < s->other_count; i++)
        draw_beams_projected(r, s->others[i], 1, s->asteroids, s->asteroid_count, s->enemies, s->enemy_count);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}

void view3d_shutdown(void) {
    for (int i = 0; i < PAGE_MAX; i++) {
        if (pages[i]) SDL_DestroyTexture(pages[i]);
        pages[i] = NULL;
    }
}

/* Split screen: the dust round one player's ship (session.h). */
SESSION_STATE(view3d,
    SESSION_VAR(dust) SESSION_VAR(placed))
