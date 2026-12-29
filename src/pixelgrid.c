#include "pixelgrid.h"
#include "view.h"
#include "camera.h"
#include "view3d.h"
#include "ui.h"

#include <stdio.h>

static int grid = 1;
static Uint32 shown = 0;   // when F6 last stepped it, for the note
static int drawing = 0;    // whether this frame went to the full-size canvas

static SDL_Texture* full = NULL;     // the frame at full size
static SDL_Texture* coarse = NULL;   // one pixel a block
static int coarse_for = 0;

void pixelgrid_set(int k) { grid = k < 1 ? 1 : k > 4 ? 4 : k; }

static void step(void) {
    static int was_down = 0;
    int down = SDL_GetKeyboardState(NULL)[SDL_SCANCODE_F6];
    if (down && !was_down) { grid = grid % 4 + 1; shown = SDL_GetTicks(); }
    was_down = down;
}

static int ready(SDL_Renderer* r) {
    static int made_w, made_h;   // the view size they were made for
    if (full && (made_w != VIEW_WIDTH || made_h != VIEW_HEIGHT)) {
        // A view of another size (split screen, view.h): made again.
        SDL_DestroyTexture(full);
        if (coarse) SDL_DestroyTexture(coarse);
        full = coarse = NULL;
        coarse_for = 0;
    }
    if (!full) {
        made_w = VIEW_WIDTH;
        made_h = VIEW_HEIGHT;
        full = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, VIEW_WIDTH, VIEW_HEIGHT);
        if (!full) return 0;
        SDL_SetTextureScaleMode(full, SDL_ScaleModeNearest);
        // Added in, colour only: each pass is one sample of the block.
        SDL_SetTextureBlendMode(full, SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD));
    }
    if (!coarse || coarse_for != grid) {
        if (coarse) SDL_DestroyTexture(coarse);
        coarse = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                   VIEW_WIDTH / grid, VIEW_HEIGHT / grid);
        coarse_for = grid;
        if (!coarse) return 0;
        SDL_SetTextureScaleMode(coarse, SDL_ScaleModeNearest);
        SDL_SetTextureBlendMode(coarse, SDL_BLENDMODE_NONE);
    }
    return 1;
}

void pixelgrid_begin(SDL_Renderer* r) {
    step();
    drawing = grid > 1 && ready(r);
    if (!drawing) return;
    SDL_SetRenderTarget(r, full);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    view3d_set_output(full, 1.0f);   // the 3D view comes back here after its own passes
}

void pixelgrid_end(SDL_Renderer* r, TTF_Font* font) {
    if (font && shown && SDL_GetTicks() - shown < 1500) {
        char note[32];
        snprintf(note, sizeof(note), "Pixel grid %dx", grid);
        draw_text(r, font, note, 60, 50, (SDL_Color){ 220, 232, 255, 255 }, 0);
    }
    if (!drawing) return;
    view3d_set_output(NULL, 1.0f);

    // The average of each block: k*k samples of it, each at 1/(k*k) strength.
    int k = grid, w = VIEW_WIDTH / k, h = VIEW_HEIGHT / k;
    SDL_SetRenderTarget(r, coarse);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    Uint8 share = (Uint8)(256 / (k * k) > 255 ? 255 : 256 / (k * k));
    SDL_SetTextureColorMod(full, share, share, share);
    for (int dy = 0; dy < k; dy++)
        for (int dx = 0; dx < k; dx++) {
            // Shifting the coarse picture by a fraction of its pixel moves each
            // sample on by one full-size pixel within its block.
            float ox = ((float)dx - (k - 1) / 2.0f) / (float)k;
            float oy = ((float)dy - (k - 1) / 2.0f) / (float)k;
            SDL_FRect to = { -ox, -oy, (float)w, (float)h };
            SDL_RenderCopyF(r, full, NULL, &to);
        }
    SDL_SetTextureColorMod(full, 255, 255, 255);

    SDL_SetRenderTarget(r, view_target());
    SDL_RenderCopy(r, coarse, NULL, NULL);
    drawing = 0;
}
