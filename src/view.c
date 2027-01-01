#include "view.h"
#include "camera.h"

int view_w = SCREEN_WIDTH, view_h = SCREEN_HEIGHT;

static SDL_Texture* canvas[2];        // each slot's, made at the size it is used
static int canvas_w[2], canvas_h[2];
static SDL_Renderer* canvas_owner;

static SDL_Texture* base = NULL;      // the whole frame: the screen, or the retro filter's canvas
static SDL_Texture* screen = NULL;    // what stands for the window (display.h), NULL for the window itself
#define BASE (base ? base : screen)
static int drawing = -1;              // the slot drawn into a canvas of its own, -1 for none
static int slot_now = 0;
static SDL_Rect area_now = { 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT };
static int pointer = 1;

static int used[2];                   // the views drawn this frame, and where
static SDL_Rect used_area[2];

void view_frame_begin(void) { used[0] = used[1] = 0; }

void view_set_base(SDL_Texture* t) { base = t; }
void view_set_screen(SDL_Texture* t) { screen = t; }
SDL_Texture* view_screen(void) { return screen; }

void view_begin(SDL_Renderer* r, int slot, SDL_Rect area, int takes_pointer) {
    if (slot < 0 || slot > 1) slot = 0;
    view_w = area.w;
    view_h = area.h;
    pointer = takes_pointer;
    slot_now = slot;
    area_now = area;
    used[slot] = 1;
    used_area[slot] = area;
    drawing = -1;
    if (area.x == 0 && area.y == 0 && area.w == SCREEN_WIDTH && area.h == SCREEN_HEIGHT)
        return;   // the whole frame: drawn straight onto it, as ever

    if (canvas_owner != r) { canvas[0] = canvas[1] = NULL; canvas_owner = r; }
    if (canvas[slot] && (canvas_w[slot] != area.w || canvas_h[slot] != area.h)) {
        SDL_DestroyTexture(canvas[slot]);
        canvas[slot] = NULL;
    }
    if (!canvas[slot]) {
        canvas[slot] = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, area.w, area.h);
        canvas_w[slot] = area.w;
        canvas_h[slot] = area.h;
    }
    if (!canvas[slot]) return;   // drawn onto the frame unplaced: wrong, but drawn
    drawing = slot;
    SDL_SetRenderTarget(r, canvas[slot]);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
}

static int over = 0, merged = 0;
void view_set_merged(int on) { merged = on; }
int  view_merged(void) { return merged; }

void view_begin_over(SDL_Renderer* r, int slot, SDL_Rect area, int takes_pointer) {
    if (slot < 0 || slot > 1) slot = 0;
    view_w = area.w;
    view_h = area.h;
    pointer = takes_pointer;
    slot_now = slot;
    area_now = area;
    drawing = -1;
    over = 1;
    SDL_RenderSetViewport(r, &area);
}

void view_end(SDL_Renderer* r) {
    if (over) { SDL_RenderSetViewport(r, NULL); over = 0; }
    if (drawing >= 0) {
        SDL_SetRenderTarget(r, BASE);
        SDL_RenderCopy(r, canvas[drawing], NULL, &area_now);
    }
    drawing = -1;
    view_w = SCREEN_WIDTH;
    view_h = SCREEN_HEIGHT;
    pointer = 1;
    slot_now = 0;
    area_now = (SDL_Rect){ 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT };
}

SDL_Texture* view_target(void) { return drawing >= 0 ? canvas[drawing] : BASE; }
int view_takes_pointer(void) { return pointer; }
int view_slot(void) { return slot_now; }
SDL_Rect view_area(void) { return area_now; }

int view_frame_area(int slot, SDL_Rect* area) {
    if (slot < 0 || slot > 1 || !used[slot]) return 0;
    *area = used_area[slot];
    return 1;
}

void view_shutdown(void) {
    for (int i = 0; i < 2; i++) if (canvas[i]) SDL_DestroyTexture(canvas[i]);
    canvas[0] = canvas[1] = NULL;
}

void view_set_size(int w, int h) {
    view_w = w;
    view_h = h;
}

void view_window_size(void) {
    view_w = SCREEN_WIDTH;
    view_h = SCREEN_HEIGHT;
}
