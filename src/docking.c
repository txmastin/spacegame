#include "session.h"
#include "docking.h"
#include "comms.h"
#include "station.h"
#include "camera.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* The lane runs out of the port along +Y, the way a launched ship leaves
   (space_mode.c), level with it. Distances are along that line from the
   port's middle; across is +X, up is +Z. */
#define GATE_W      140.0f    // the opening, across
#define GATE_H       60.0f    // and up
#define GATE_FRAME    5.0f    // how thick a gate's bars are
#define FIRST_GATE  680.0f    // the gate nearest the port
#define GATE_GAP     70.0f    // and between gates
#define FIELD_AT    STATION_SHIELD_RADIUS   // the opening: the way in through the shield
#define LANE_LOST  3400.0f    // stray this far from the port and the lane is withdrawn

static int port = -1;
static int done_at = -1;   // the port docked at, once through the opening
static float last_along, last_across, last_up;
static char message[96];
static SDL_Color message_color;
static Uint32 message_until = 0;

static float gate_at(int i) { return FIRST_GATE + GATE_GAP * (DOCKING_GATES - 1 - i); }   // 0 is the far one

static void say(const char* text, SDL_Color c, Uint32 ms) {
    snprintf(message, sizeof(message), "%s", text);
    message_color = c;
    comms_say(text, c);   // docking control, on the comms panel (comms.h)
    message_until = SDL_GetTicks() + ms;
}

static const SDL_Color BLUE = { 110, 190, 255, 255 };
static const SDL_Color RED  = { 255, 100, 80, 255 };

void docking_reset(void) {
    port = -1;
    done_at = -1;
    message_until = 0;
}

int docking_active(void) { return port >= 0; }
int docking_port(void) { return port; }
int docking_port_done(void) { return done_at; }

static void lane_place(const PlayerShip* p, int s, float* along, float* across, float* up) {
    float x = p->x + p->width / 2.0f, y = p->y + p->height / 2.0f;
    *along = y - station_y(s);
    *across = x - station_x(s);
    *up = p->z;
}

int docking_can_request(const PlayerShip* player) {
    if (port >= 0) return -1;
    float x = player->x + player->width / 2.0f, y = player->y + player->height / 2.0f;
    int best = -1;
    float best_d = DOCKING_REQUEST_RANGE;
    for (int s = 0; s < station_count(); s++) {
        if (!station_is_alive(s)) continue;
        float dx = station_x(s) - x, dy = station_y(s) - y;
        float d = sqrtf(dx * dx + dy * dy + player->z * player->z);
        if (d < best_d) { best_d = d; best = s; }
    }
    return best;
}

int docking_request(const PlayerShip* player) {
    int s = docking_can_request(player);
    if (s < 0) return 0;   // (no speed asked of you, for now: in range is enough)
    port = s;
    done_at = -1;
    lane_place(player, s, &last_along, &last_across, &last_up);
    char line[96];
    snprintf(line, sizeof(line), "%s: DOCKING REQUEST GRANTED", station_name(s));
    say(line, BLUE, 4000);
    return 1;
}

static void call_off(const char* why) {
    char line[96];
    snprintf(line, sizeof(line), "DOCKING CANCELLED: %s", why);
    say(line, RED, 3500);
    port = -1;
}

// Whether a point on the shield's plane is clear inside the opening, for a hull this wide.
static int in_opening(float across, float up, float margin) {
    return fabsf(across) <= GATE_W / 2 - margin && fabsf(up) <= GATE_H / 2 - margin;
}

/* The gates are only the way in, lit: nothing to pass or to hit. Docking
   is through the last of them, the opening in the shield at the lane's end:
   your ship's middle through it, at any speed, and you are in. */
DockingStep docking_update(const PlayerShip* p) {
    if (port < 0) return DOCKING_OFF;
    if (!station_is_alive(port)) { call_off("THE PORT IS GONE"); return DOCKING_OFF; }

    float along, across, up;
    lane_place(p, port, &along, &across, &up);
    float dist = sqrtf(along * along + across * across + up * up);
    if (dist > LANE_LOST) { call_off("YOU LEFT THE LANE"); return DOCKING_OFF; }

    /* Through the opening: your middle inside the last gate's frame, the
       front of the hull at the shield (where it would otherwise stop you).
       Or inside the shield at all, which there is no other way into. */
    DockingStep step = DOCKING_FLYING;
    int through = along > 0.0f && along <= FIELD_AT + p->width / 2.0f && in_opening(across, up, 0.0f);
    if (through || dist < STATION_SHIELD_RADIUS) {
        step = DOCKING_DONE;
        done_at = port;
        port = -1;
    }
    last_along = along; last_across = across; last_up = up;
    return step;
}

const char* docking_message(SDL_Color* color) {
    if (message_until && !SDL_TICKS_PASSED(SDL_GetTicks(), message_until)) {
        *color = message_color;
        return message;
    }
    return NULL;
}

/* ---- the shields ---- */

static int shield_hit = -1;          // the port whose shield you last hit
static Vec3 shield_hit_at;
static Uint32 shield_hit_when = 0;

void docking_shield(PlayerShip* p) {
    float x = p->x + p->width / 2.0f, y = p->y + p->height / 2.0f, z = p->z;
    float reach = STATION_SHIELD_RADIUS + p->width / 2.0f;
    for (int s = 0; s < station_count(); s++) {
        if (!station_is_alive(s)) continue;
        float dx = x - station_x(s), dy = y - station_y(s), dz = z;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d >= reach || d < 1.0f) continue;
        if (port < 0 && s == done_at) continue;   // just docked there, through its field
        // Your own lane's opening lets you in: docking_update takes you through.
        if (s == port && dy > 0.0f && in_opening(dx, dz, 0.0f)) continue;
        float nx = dx / d, ny = dy / d, nz = dz / d;
        x = station_x(s) + nx * reach; y = station_y(s) + ny * reach; z = nz * reach;
        p->x = x - p->width / 2.0f; p->y = y - p->height / 2.0f; p->z = z;
        float vn = p->vx * nx + p->vy * ny + p->vz * nz;
        if (vn < 0.0f) {   // the part of your speed into it, turned back at half
            p->vx -= 1.5f * vn * nx; p->vy -= 1.5f * vn * ny; p->vz -= 1.5f * vn * nz;
        }
        Uint32 now = SDL_GetTicks();
        if (shield_hit != s || now - shield_hit_when > 600) {
            char line[96];
            if (port != s) {
                snprintf(line, sizeof(line), "%s SHIELD: REQUEST DOCKING TO PASS", station_name(s));
                say(line, BLUE, 2500);
            }
        }
        shield_hit = s;
        shield_hit_at = v3(station_x(s) + nx * STATION_SHIELD_RADIUS, station_y(s) + ny * STATION_SHIELD_RADIUS,
                           nz * STATION_SHIELD_RADIUS);
        shield_hit_when = now;
    }
}

/* A shield in the view: a faint bubble, brighter at its rim, flaring where
   it was struck. */
static void disc(SDL_Renderer* r, float cx, float cy, float rad, float inner, SDL_Color in, SDL_Color out) {
    const int N = 64;
    SDL_Vertex v[2 * N + 2];
    int tri[6 * N];
    for (int k = 0; k <= N; k++) {
        float a = 6.2831853f * k / N, c = cosf(a), s = sinf(a);
        v[2 * k]     = (SDL_Vertex){ { cx + c * inner, cy + s * inner }, in,  { 0, 0 } };
        v[2 * k + 1] = (SDL_Vertex){ { cx + c * rad,   cy + s * rad },   out, { 0, 0 } };
    }
    for (int k = 0; k < N; k++) {
        int a = 2 * k, b = 2 * k + 1, c2 = 2 * k + 2, d = 2 * k + 3;
        int* t = &tri[6 * k];
        t[0] = a; t[1] = b; t[2] = d; t[3] = a; t[4] = d; t[5] = c2;
    }
    SDL_RenderGeometry(r, NULL, v, 2 * N + 2, tri, 6 * N);
}

static Vec3 lane_point(float d, float across, float up);
static SDL_Texture* layer = NULL;
static SDL_Renderer* layer_owner = NULL;

// Colour times its alpha: the shield layer adds its colour straight in.
static SDL_Color pre(SDL_Color c) {
    return (SDL_Color){ (Uint8)(c.r * c.a / 255), (Uint8)(c.g * c.a / 255), (Uint8)(c.b * c.a / 255), 255 };
}

/* A shield as the sphere it is, not a disc on the screen: a mesh round the
   port, each point projected, so it holds its shape however near you are or
   wherever it sits in the view. Faint where it faces you, brightening to
   its rim (by how edge-on it is there). Only the half facing the eye is
   drawn, and any piece with a corner behind the eye is left out. `rim` and
   `body` are alphas, 0..255. */
#define SHIELD_NEAR_FROM 700.0f   // how far off its surface a shield starts to thicken
#define SHIELD_NEAR_BODY 70.0f    // and how much, as an alpha (of 255), right up against it
#define SHIELD_RINGS 40
#define SHIELD_SEGS  72
static void shield_sphere(SDL_Renderer* r, Vec3 centre, Vec3 eye, float rim, float body) {
    static SDL_Vertex v[(SHIELD_RINGS + 1) * (SHIELD_SEGS + 1)];
    static int ok[(SHIELD_RINGS + 1) * (SHIELD_SEGS + 1)];
    static float facing[(SHIELD_RINGS + 1) * (SHIELD_SEGS + 1)];
    static int tri[SHIELD_RINGS * SHIELD_SEGS * 6];
    const float R = STATION_SHIELD_RADIUS;
    for (int i = 0; i <= SHIELD_RINGS; i++) {
        float th = 3.14159265f * i / SHIELD_RINGS, st = sinf(th), ct = cosf(th);
        for (int j = 0; j <= SHIELD_SEGS; j++) {
            float ph = 6.2831853f * j / SHIELD_SEGS;
            Vec3 n = v3(st * cosf(ph), ct, st * sinf(ph));   // its pole down the lane, +Y
            Vec3 p = v3add(centre, v3scale(n, R));
            int k = i * (SHIELD_SEGS + 1) + j;
            Vec3 to_eye = v3sub(eye, p);
            float f = v3dot(n, to_eye) / (v3len(to_eye) + 0.001f);
            facing[k] = f;
            CameraProjection q;
            ok[k] = camera_project(p.x, p.y, p.z, &q);
            float edge = 1.0f - (f < 0.0f ? 0.0f : f);
            float a = body + rim * edge * edge * edge;
            if (a > 255.0f) a = 255.0f;
            // Toward white at the rim, a deeper blue face-on.
            SDL_Color c = pre((SDL_Color){ (Uint8)(90 + 50 * edge), (Uint8)(170 + 40 * edge), 255, (Uint8)a });
            v[k] = (SDL_Vertex){ { ok[k] ? q.sx : 0.0f, ok[k] ? q.sy : 0.0f }, c, { 0, 0 } };
        }
    }
    int n = 0;
    for (int i = 0; i < SHIELD_RINGS; i++)
        for (int j = 0; j < SHIELD_SEGS; j++) {
            int a = i * (SHIELD_SEGS + 1) + j, b = a + 1, c = a + SHIELD_SEGS + 1, d = c + 1;
            if (!ok[a] || !ok[b] || !ok[c] || !ok[d]) continue;
            if (facing[a] < 0.0f && facing[b] < 0.0f && facing[c] < 0.0f && facing[d] < 0.0f) continue;
            int* t = &tri[n];
            t[0] = a; t[1] = b; t[2] = d; t[3] = a; t[4] = d; t[5] = c;
            n += 6;
        }
    if (n) SDL_RenderGeometry(r, NULL, v, (SHIELD_RINGS + 1) * (SHIELD_SEGS + 1), tri, n);
}

/* The shields go into a layer of their own, so the opening of a lane you
   have been given can be cut clean out of it -- the port plain to see
   through it -- and the layer is then added over the view. */
static void draw_shields(SDL_Renderer* r, Uint32 now) {
    static int layer_w, layer_h;   // the view size it was made for
    if (layer_owner != r) { layer = NULL; layer_owner = r; }
    if (layer && (layer_w != VIEW_WIDTH || layer_h != VIEW_HEIGHT)) {
        SDL_DestroyTexture(layer);   // a view of another size (split screen, view.h)
        layer = NULL;
    }
    if (!layer) {
        layer_w = VIEW_WIDTH;
        layer_h = VIEW_HEIGHT;
        layer = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, VIEW_WIDTH, VIEW_HEIGHT);
        if (!layer) return;
        SDL_SetTextureBlendMode(layer, SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD));
    }
    SDL_Texture* back = SDL_GetRenderTarget(r);
    Vec3 eye = camera_eye_pos();
    int any = 0;
    for (int s = 0; s < station_count(); s++) {
        if (!station_is_alive(s)) continue;
        Vec3 centre = v3(station_x(s), station_y(s), 0.0f);
        float D = v3len(v3sub(centre, eye));
        if (D <= STATION_SHIELD_RADIUS * 1.001f) continue;   // inside it: nothing of it faces you
        if (CAMERA_FOCAL * STATION_SHIELD_RADIUS / D < 6.0f) continue;   // too far to see
        if (!any) {
            any = 1;
            SDL_SetRenderTarget(r, layer);
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
            SDL_RenderClear(r);
            SDL_SetRenderDrawBlendMode(r, SDL_ComposeCustomBlendMode(
                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD));
        }
        float flare = 0.0f;
        if (s == shield_hit && now - shield_hit_when < 700) flare = 1.0f - (now - shield_hit_when) / 700.0f;
        float breathe = 0.85f + 0.15f * sinf(now * 0.0015f + s);
        /* Close to it, it thickens: a plain sheet across the view, so the
           lane's opening reads as a hole in it. Nothing past SHIELD_NEAR_FROM
           off its surface, rising to SHIELD_NEAR_BODY right up against it. */
        float gap = D - STATION_SHIELD_RADIUS;
        float near = gap >= SHIELD_NEAR_FROM ? 0.0f : 1.0f - gap / SHIELD_NEAR_FROM;
        float body = 6.0f + 30.0f * flare + SHIELD_NEAR_BODY * near * near;
        shield_sphere(r, centre, eye, (34.0f + 120.0f * flare) * breathe, body);
        if (flare > 0.0f) {   // where it was struck, a splash of light
            CameraProjection h;
            if (camera_project(shield_hit_at.x, shield_hit_at.y, shield_hit_at.z, &h)) {
                SDL_Color hot = pre((SDL_Color){ 180, 230, 255, (Uint8)(200 * flare) });
                float hr = 30.0f + 160.0f * (1.0f - flare);
                disc(r, h.sx, h.sy, hr, 0.0f, hot, (SDL_Color){ 0, 0, 0, 255 });
            }
        }
    }
    if (!any) return;
    // The opening, cut out: nothing of the shield there at all.
    if (port >= 0) {
        float hw = GATE_W / 2, hh = GATE_H / 2;
        Vec3 c4[4] = { lane_point(FIELD_AT, -hw, hh), lane_point(FIELD_AT, hw, hh),
                       lane_point(FIELD_AT, hw, -hh), lane_point(FIELD_AT, -hw, -hh) };
        CameraProjection q[4];
        int ok = 1;
        for (int j = 0; j < 4 && ok; j++) ok = camera_project(c4[j].x, c4[j].y, c4[j].z, &q[j]);
        if (ok) {
            SDL_Vertex v[4];
            for (int j = 0; j < 4; j++) v[j] = (SDL_Vertex){ { q[j].sx, q[j].sy }, { 0, 0, 0, 0 }, { 0, 0 } };
            static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
            SDL_RenderGeometry(r, NULL, v, 4, tri, 6);
        }
    }
    SDL_SetRenderTarget(r, back);
    SDL_RenderCopy(r, layer, NULL, NULL);
}

/* ---- drawing ---- */

static Vec3 lane_point(float d, float across, float up) {
    return v3(station_x(port) + across, station_y(port) + d, up);
}

// A glowing bar from a to b, `thick` world units across, cut where it passes behind the eye.
static void bar(SDL_Renderer* r, Vec3 a, Vec3 b, float thick, SDL_Color c) {
    const int STEPS = 14;
    for (int k = 0; k < STEPS; k++) {
        float t0 = (float)k / STEPS, t1 = (float)(k + 1) / STEPS;
        Vec3 p0 = v3add(a, v3scale(v3sub(b, a), t0)), p1 = v3add(a, v3scale(v3sub(b, a), t1));
        CameraProjection q0, q1;
        if (!camera_project(p0.x, p0.y, p0.z, &q0) || !camera_project(p1.x, p1.y, p1.z, &q1)) continue;
        float dx = q1.sx - q0.sx, dy = q1.sy - q0.sy, len = sqrtf(dx * dx + dy * dy);
        if (len < 0.01f) continue;
        float nx = -dy / len, ny = dx / len;
        /* Half-widths on screen at each end: a thin hard line, then a soft
           glow round it. However near, a line, not a beam: capped. */
        for (int pass = 0; pass < 2; pass++) {
            float g = pass == 0 ? 3.0f : 1.0f, cap = pass == 0 ? 12.0f : 3.5f, least = pass == 0 ? 3.0f : 1.0f;
            float w0 = thick * 4.0f * q0.scale * 0.25f * g, w1 = thick * 4.0f * q1.scale * 0.25f * g;
            w0 = w0 < least ? least : w0 > cap ? cap : w0;
            w1 = w1 < least ? least : w1 > cap ? cap : w1;
            Uint8 alpha = pass == 0 ? (Uint8)(c.a * 0.22f) : c.a;
            SDL_Color col = { c.r, c.g, c.b, alpha };
            SDL_Vertex v[4] = {
                { { q0.sx + nx * w0, q0.sy + ny * w0 }, col, { 0, 0 } },
                { { q1.sx + nx * w1, q1.sy + ny * w1 }, col, { 0, 0 } },
                { { q1.sx - nx * w1, q1.sy - ny * w1 }, col, { 0, 0 } },
                { { q0.sx - nx * w0, q0.sy - ny * w0 }, col, { 0, 0 } },
            };
            static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
            SDL_RenderGeometry(r, NULL, v, 4, tri, 6);
        }
    }
}

static void gate(SDL_Renderer* r, float d, SDL_Color c) {
    float hw = GATE_W / 2 + GATE_FRAME / 2, hh = GATE_H / 2 + GATE_FRAME / 2;
    Vec3 tl = lane_point(d, -hw, hh), tr = lane_point(d, hw, hh);
    Vec3 br = lane_point(d, hw, -hh), bl = lane_point(d, -hw, -hh);
    bar(r, tl, tr, GATE_FRAME, c);
    bar(r, tr, br, GATE_FRAME, c);
    bar(r, br, bl, GATE_FRAME, c);
    bar(r, bl, tl, GATE_FRAME, c);
}

/* The way in: the opening's rim, brighter than the gates, breathing. */
static void opening_rim(SDL_Renderer* r, Uint32 now) {
    float pulse = 0.75f + 0.25f * sinf(now * 0.006f);
    gate(r, FIELD_AT, (SDL_Color){ 170, 230, 255, (Uint8)(255 * pulse) });
}

void docking_draw(SDL_Renderer* r) {
    Uint32 now = SDL_GetTicks();
    draw_shields(r, now);
    if (port < 0) { SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND); return; }
    // Far to near from where you are, so the near ones lie over the far.
    float along = last_along;
    int order[DOCKING_GATES + 1];
    float key[DOCKING_GATES + 1];
    for (int i = 0; i <= DOCKING_GATES; i++) {
        order[i] = i;
        key[i] = fabsf((i == DOCKING_GATES ? FIELD_AT : gate_at(i)) - along);
    }
    for (int i = 1; i <= DOCKING_GATES; i++)
        for (int j = i; j > 0 && key[order[j]] > key[order[j - 1]]; j--) {
            int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
        }
    for (int n = 0; n <= DOCKING_GATES; n++) {
        int i = order[n];
        if (i == DOCKING_GATES) { opening_rim(r, now); continue; }
        // Lit in a wave that runs down the lane toward the port: the way in.
        float wave = sinf(now * 0.005f - i * 0.9f);
        SDL_Color c = BLUE;
        c.a = (Uint8)(120 + 110 * (wave > 0.0f ? wave : 0.0f));
        gate(r, gate_at(i), c);
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}

/* Split screen: one player's approach to a port, and its shield's flash (session.h). */
SESSION_STATE(docking,
    SESSION_VAR(port) SESSION_VAR(done_at) SESSION_VAR(last_along) SESSION_VAR(last_across)
    SESSION_VAR(last_up) SESSION_VAR(message) SESSION_VAR(message_color) SESSION_VAR(message_until)
    SESSION_VAR(shield_hit) SESSION_VAR(shield_hit_at) SESSION_VAR(shield_hit_when))
