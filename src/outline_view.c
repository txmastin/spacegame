#include "outline_view.h"
#include "camera.h"

#include <math.h>
#include <string.h>

#define CX (VIEW_WIDTH / 2)
#define CY (VIEW_HEIGHT / 2 + 10)
#define GAP 10                   // between boxes
#define BOXES_MAX 24

float outline_scale(const HullShape* h) {
    if (!h) return 20.0f;
    float tall = (float)(h->y1 - h->y0 + 1), wide = (float)(h->x1 - h->x0 + 1);
    float s = (VIEW_HEIGHT - 40) / tall, sw = (VIEW_WIDTH - 80) / wide;
    return sw < s ? sw : s;
}

void outline_origin(const HullShape* h, float* ox, float* oy) {
    float scale = outline_scale(h);
    *ox = CX; *oy = CY;
    if (!h) return;
    *ox -= ((h->x0 + h->x1 + 1) / 2.0f - h->fw / 2.0f) * scale;
    *oy -= ((h->y0 + h->y1 + 1) / 2.0f - h->fh / 2.0f) * scale;
}

static int on_shape(const HullShape* h, float sx, float sy) {
    float scale = outline_scale(h), hx, hy;
    outline_origin(h, &hx, &hy);
    float ax = (sx - hx) / scale + h->fw / 2.0f, ay = (sy - hy) / scale + h->fh / 2.0f;
    return hull_shape_solid(h, (int)floorf(ax), (int)floorf(ay));
}

// How much of a box lies off the shape: 0 when every point checked is on it.
static int off_shape(const HullShape* h, SDL_Rect b) {
    int off = 0;
    for (int i = 0; i <= 4; i++)
        for (int j = 0; j <= 2; j++)
            if (!on_shape(h, b.x + 4 + (b.w - 8) * i / 4.0f, b.y + 4 + (b.h - 8) * j / 2.0f)) off++;
    return off;
}

// Corners kept clear for the title and status, and for the key hints.
static SDL_Rect keep_clear(int i) {
    return i == 0 ? (SDL_Rect){ 0, 0, 470, 150 } : (SDL_Rect){ 0, VIEW_HEIGHT - 130, 620, 130 };
}

static int clashes(SDL_Rect b, const SDL_Rect placed[], int count) {
    SDL_Rect grown = { b.x - GAP, b.y - GAP, b.w + 2 * GAP, b.h + 2 * GAP };
    for (int i = 0; i < count; i++) if (SDL_HasIntersection(&grown, &placed[i])) return 1;
    for (int i = 0; i < 2; i++) { SDL_Rect k = keep_clear(i); if (SDL_HasIntersection(&b, &k)) return 1; }
    return b.x < 10 || b.y < 10 || b.x + b.w > VIEW_WIDTH - 10 || b.y + b.h > VIEW_HEIGHT - 10;
}

/* One arrangement. Returns how badly it went: boxes off the shape above
   all, then how far boxes had to move from where they wanted to be. */
static float arrange(const HullShape* h, int n, const OutlineTarget t[], int bw, int bh, SDL_Rect out[]) {
    float scale = outline_scale(h), hx, hy;
    outline_origin(h, &hx, &hy);
    float left = CX - 300, top = 120, wide = 600, tall = VIEW_HEIGHT - 240;
    if (h) {
        left = hx + (h->x0 - h->fw / 2.0f) * scale;
        top  = hy + (h->y0 - h->fh / 2.0f) * scale;
        wide = (h->x1 - h->x0 + 1) * scale;
        tall = (h->y1 - h->y0 + 1) * scale;
    }
    float cost = 0.0f;
    for (int s = 0; s < n; s++) {
        float tx = left + t[s].u * wide, ty = top + t[s].v * tall;
        SDL_Rect best = { (int)tx - bw / 2, (int)ty - bh / 2, bw, bh };
        float best_score = 1e18f;
        int best_off = 0;
        for (int dy = -560; dy <= 560; dy += 12)
            for (int dx = -900; dx <= 900; dx += 12) {
                SDL_Rect b = { (int)tx - bw / 2 + dx, (int)ty - bh / 2 + dy, bw, bh };
                float near = (float)(dx * dx + dy * dy);
                if (near >= best_score) continue;   // already beaten on distance alone
                if (clashes(b, out, s)) continue;
                int off = h ? off_shape(h, b) : 0;
                float score = near + off * 4.0e6f;
                if (score < best_score) { best_score = score; best = b; best_off = off; }
            }
        out[s] = best;
        cost += best_off * 1.0e7f + sqrtf(best_score - best_off * 4.0e6f);
    }
    return cost;
}

void outline_arrange(const HullShape* h, int n, const OutlineTarget* const alts[], int alt_count,
                     const int sizes[][2], int size_count, SDL_Rect out[]) {
    if (n > BOXES_MAX) n = BOXES_MAX;
    float best = 1e30f;
    SDL_Rect trial[BOXES_MAX];
    for (int z = 0; z < size_count; z++) {
        // A smaller box only if the bigger leaves some off the shape.
        if (z > 0 && best < 1.0e7f) break;
        for (int a = 0; a < alt_count; a++) {
            float cost = arrange(h, n, alts[a], sizes[z][0], sizes[z][1], trial);
            if (cost < best) { best = cost; memcpy(out, trial, sizeof(SDL_Rect) * (size_t)n); }
        }
    }
}

void outline_draw_backdrop(SDL_Renderer* r) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 4, 8, 14, 235);
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_RenderFillRect(r, &all);
    SDL_SetRenderDrawColor(r, 60, 120, 130, 22);
    for (int gx = 0; gx < VIEW_WIDTH; gx += 48) SDL_RenderDrawLine(r, gx, 0, gx, VIEW_HEIGHT);
    for (int gy = 0; gy < VIEW_HEIGHT; gy += 48) SDL_RenderDrawLine(r, 0, gy, VIEW_WIDTH, gy);
}

void outline_draw_shape(SDL_Renderer* r, const HullShape* h, Uint32 now) {
    if (!h || !h->silhouette) return;
    float scale = outline_scale(h), hx, hy;
    outline_origin(h, &hx, &hy);
    SDL_Rect src = { 0, 0, h->fw, h->fh };
    SDL_FRect dst = { hx - h->fw * scale / 2, hy - h->fh * scale / 2, h->fw * scale, h->fh * scale };
    // A lit edge: the silhouette in teal a few pixels out all round, then
    // dark glass over it.
    float pulse = 0.75f + 0.25f * sinf(now / 600.0f);
    SDL_SetTextureColorMod(h->silhouette, 60, 210, 190);
    SDL_SetTextureAlphaMod(h->silhouette, (Uint8)(200 * pulse));
    for (int d = 0; d < 8; d++) {
        float a = d * 0.785398f;
        SDL_FRect edge = { dst.x + cosf(a) * 6, dst.y + sinf(a) * 6, dst.w, dst.h };
        SDL_RenderCopyF(r, h->silhouette, &src, &edge);
    }
    SDL_SetTextureColorMod(h->silhouette, 12, 26, 34);
    SDL_SetTextureAlphaMod(h->silhouette, 255);
    SDL_RenderCopyF(r, h->silhouette, &src, &dst);
    SDL_SetTextureColorMod(h->silhouette, 255, 255, 255);
}

int outline_step(const SDL_Rect boxes[], int n, int from, int dx, int dy) {
    if (from < 0 || from >= n) return 0;
    const SDL_Rect* f = &boxes[from];
    float fx = f->x + f->w / 2.0f, fy = f->y + f->h / 2.0f;
    int best = from;
    float best_score = 1e9f;
    for (int s = 0; s < n; s++) {
        if (s == from) continue;
        float ox = boxes[s].x + boxes[s].w / 2.0f - fx, oy = boxes[s].y + boxes[s].h / 2.0f - fy;
        float ahead = ox * dx + oy * dy, aside = fabsf(ox * dy) + fabsf(oy * dx);
        if (ahead <= 10.0f) continue;
        float score = ahead + aside * 2.0f;
        if (score < best_score) { best_score = score; best = s; }
    }
    return best;
}
