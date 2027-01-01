#include "display.h"
#include "camera.h"
#include "view.h"

#include <stdio.h>
#include <string.h>

static SDL_Window* window = NULL;
static SDL_Texture* screen = NULL;         // the picture, drawn at SCREEN_WIDTH x SCREEN_HEIGHT
static DisplayMode mode = DISPLAY_WINDOWED;
static int win_w = SCREEN_WIDTH, win_h = SCREEN_HEIGHT;   // windowed, its size
static int fs_w = 0, fs_h = 0;             // fullscreen, its resolution (0: the desktop's)

static const char* const MODE_NAMES[DISPLAY_MODE_COUNT] = { "Windowed", "Fullscreen", "Borderless fullscreen" };
static const char* const MODE_WORDS[DISPLAY_MODE_COUNT] = { "windowed", "fullscreen", "borderless" };

const char* display_mode_name(DisplayMode m) { return m >= 0 && m < DISPLAY_MODE_COUNT ? MODE_NAMES[m] : "?"; }
DisplayMode display_mode(void) { return mode; }

/* ---- kept ---- */

static const char* file_path(void) {
    static char path[1024];
    char* dir = SDL_GetPrefPath("txmastin", "spacegame");
    snprintf(path, sizeof(path), "%ssettings.txt", dir ? dir : "");
    SDL_free(dir);
    return path;
}

static void save(void) {
    FILE* f = fopen(file_path(), "w");
    if (!f) return;
    fprintf(f, "display %s\n", MODE_WORDS[mode]);
    fprintf(f, "window %d %d\n", win_w, win_h);
    fprintf(f, "fullscreen %d %d\n", fs_w, fs_h);
    fclose(f);
}

static void load(void) {
    FILE* f = fopen(file_path(), "r");
    if (!f) return;
    char line[128], word[32];
    int a, b;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "display %31s", word) == 1) {
            for (int m = 0; m < DISPLAY_MODE_COUNT; m++) if (!strcmp(word, MODE_WORDS[m])) mode = (DisplayMode)m;
        } else if (sscanf(line, "window %d %d", &a, &b) == 2 && a >= 320 && b >= 180) {
            win_w = a; win_h = b;
        } else if (sscanf(line, "fullscreen %d %d", &a, &b) == 2 && a >= 0 && b >= 0) {
            fs_w = a; fs_h = b;
        }
    }
    fclose(f);
}

/* ---- the sizes ---- */

#define SIZES_MAX 32
static int sizes_w[SIZES_MAX], sizes_h[SIZES_MAX], size_count = 0;

static int display_index(void) {
    int d = window ? SDL_GetWindowDisplayIndex(window) : 0;
    return d < 0 ? 0 : d;
}

static void desktop_size(int* w, int* h) {
    SDL_DisplayMode dm;
    if (SDL_GetDesktopDisplayMode(display_index(), &dm) == 0) { *w = dm.w; *h = dm.h; }
    else { *w = SCREEN_WIDTH; *h = SCREEN_HEIGHT; }
}

static void add_size(int w, int h) {
    for (int i = 0; i < size_count; i++) if (sizes_w[i] == w && sizes_h[i] == h) return;
    if (size_count >= SIZES_MAX) return;
    // In order, smallest first.
    int at = size_count;
    while (at > 0 && (long)sizes_w[at - 1] * sizes_h[at - 1] > (long)w * h) {
        sizes_w[at] = sizes_w[at - 1]; sizes_h[at] = sizes_h[at - 1];
        at--;
    }
    sizes_w[at] = w; sizes_h[at] = h;
    size_count++;
}

static void list_sizes(void) {
    size_count = 0;
    int dw, dh;
    desktop_size(&dw, &dh);
    if (mode == DISPLAY_WINDOWED) {
        static const int COMMON[][2] = { { 1280, 720 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 },
                                         { 2560, 1440 }, { 3200, 1800 }, { 3840, 2160 } };
        for (int i = 0; i < (int)(sizeof(COMMON) / sizeof(COMMON[0])); i++)
            if (COMMON[i][0] <= dw && COMMON[i][1] <= dh) add_size(COMMON[i][0], COMMON[i][1]);
        if (size_count == 0) add_size(dw, dh);
    } else if (mode == DISPLAY_FULLSCREEN) {
        int n = SDL_GetNumDisplayModes(display_index());
        for (int i = 0; i < n; i++) {
            SDL_DisplayMode dm;
            if (SDL_GetDisplayMode(display_index(), i, &dm) == 0 && dm.w >= 640 && dm.h >= 360) add_size(dm.w, dm.h);
        }
        if (size_count == 0) add_size(dw, dh);
    } else {
        add_size(dw, dh);
    }
}

int display_size_count(void) { list_sizes(); return size_count; }

void display_size_at(int i, int* w, int* h) {
    list_sizes();
    if (i < 0 || i >= size_count) { *w = *h = 0; return; }
    *w = sizes_w[i]; *h = sizes_h[i];
}

static void current_size(int* w, int* h) {
    if (mode == DISPLAY_WINDOWED) { *w = win_w; *h = win_h; }
    else if (mode == DISPLAY_FULLSCREEN && fs_w > 0) { *w = fs_w; *h = fs_h; }
    else desktop_size(w, h);
}

int display_size_index(void) {
    list_sizes();
    int w, h;
    current_size(&w, &h);
    for (int i = 0; i < size_count; i++) if (sizes_w[i] == w && sizes_h[i] == h) return i;
    return -1;
}

void display_size_text(char* out, size_t size) {
    int w, h;
    current_size(&w, &h);
    snprintf(out, size, "%d x %d", w, h);
}

/* ---- putting the window that way ---- */

static void apply(void) {
    if (!window) return;
    if (mode == DISPLAY_WINDOWED) {
        SDL_SetWindowFullscreen(window, 0);
        SDL_SetWindowBordered(window, SDL_TRUE);
        SDL_SetWindowSize(window, win_w, win_h);
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(display_index()), SDL_WINDOWPOS_CENTERED_DISPLAY(display_index()));
    } else if (mode == DISPLAY_FULLSCREEN) {
        SDL_DisplayMode want = { 0 }, got;
        int dw, dh;
        desktop_size(&dw, &dh);
        want.w = fs_w > 0 ? fs_w : dw;
        want.h = fs_h > 0 ? fs_h : dh;
        if (SDL_GetClosestDisplayMode(display_index(), &want, &got)) SDL_SetWindowDisplayMode(window, &got);
        SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN);
    } else {
        SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
}

void display_set_mode(DisplayMode m) {
    if (m < 0 || m >= DISPLAY_MODE_COUNT || m == mode) return;
    mode = m;
    apply();
    save();
}

void display_set_size_index(int i) {
    list_sizes();
    if (i < 0 || i >= size_count) return;
    if (mode == DISPLAY_WINDOWED) { win_w = sizes_w[i]; win_h = sizes_h[i]; }
    else if (mode == DISPLAY_FULLSCREEN) { fs_w = sizes_w[i]; fs_h = sizes_h[i]; }
    else return;
    apply();
    save();
}

void display_init(SDL_Window* w, SDL_Renderer* r) {
    window = w;
    load();
    screen = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, SCREEN_WIDTH, SCREEN_HEIGHT);
    if (screen) {   // without it, drawn straight onto the window as ever (at its one size)
        view_set_screen(screen);
        SDL_SetRenderTarget(r, screen);
    }
    if (mode != DISPLAY_WINDOWED || win_w != SCREEN_WIDTH || win_h != SCREEN_HEIGHT) apply();
}

/* ---- the picture on the window ---- */

// Where the picture goes in a space w x h: as big as fits, its shape kept, centred.
static void fit(int w, int h, float* scale, float* ox, float* oy) {
    float sx = (float)w / SCREEN_WIDTH, sy = (float)h / SCREEN_HEIGHT;
    *scale = sx < sy ? sx : sy;
    if (*scale <= 0.0f) *scale = 1.0f;
    *ox = (w - SCREEN_WIDTH * *scale) / 2.0f;
    *oy = (h - SCREEN_HEIGHT * *scale) / 2.0f;
}

void display_present(SDL_Renderer* r) {
    if (!screen) { SDL_RenderPresent(r); return; }
    SDL_SetRenderTarget(r, NULL);
    SDL_RenderSetViewport(r, NULL);
    SDL_RenderSetClipRect(r, NULL);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    int w, h;
    SDL_GetRendererOutputSize(r, &w, &h);
    float scale, ox, oy;
    fit(w, h, &scale, &ox, &oy);
    SDL_Rect dst = { (int)(ox + 0.5f), (int)(oy + 0.5f), (int)(SCREEN_WIDTH * scale + 0.5f), (int)(SCREEN_HEIGHT * scale + 0.5f) };
    // Pixel art stays sharp at a whole multiple; anything else is smoothed, not torn.
    int whole = dst.w % SCREEN_WIDTH == 0 && dst.h % SCREEN_HEIGHT == 0;
    SDL_SetTextureScaleMode(screen, whole ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
    SDL_RenderCopy(r, screen, NULL, &dst);
    SDL_RenderPresent(r);
    SDL_SetRenderTarget(r, screen);
}

static void to_picture(int wx, int wy, int* px, int* py) {
    int w = SCREEN_WIDTH, h = SCREEN_HEIGHT;
    if (window) SDL_GetWindowSize(window, &w, &h);
    float scale, ox, oy;
    fit(w, h, &scale, &ox, &oy);
    *px = (int)((wx - ox) / scale);
    *py = (int)((wy - oy) / scale);
}

void display_fix_event(SDL_Event* e) {
    switch (e->type) {
        // Ones made up in the game (pad_mouse.c) name no window: in the picture's already.
        case SDL_MOUSEMOTION:
            if (e->motion.windowID) to_picture(e->motion.x, e->motion.y, &e->motion.x, &e->motion.y);
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            if (e->button.windowID) to_picture(e->button.x, e->button.y, &e->button.x, &e->button.y);
            break;
        case SDL_FINGERDOWN:
        case SDL_FINGERUP:
        case SDL_FINGERMOTION: {
            int w = SCREEN_WIDTH, h = SCREEN_HEIGHT, px, py;
            if (window) SDL_GetWindowSize(window, &w, &h);
            to_picture((int)(e->tfinger.x * w), (int)(e->tfinger.y * h), &px, &py);
            e->tfinger.x = (float)px / SCREEN_WIDTH;
            e->tfinger.y = (float)py / SCREEN_HEIGHT;
            break;
        }
        case SDL_WINDOWEVENT:
            // Windowed and dragged to a new size: kept.
            if (e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED && mode == DISPLAY_WINDOWED && window &&
                !(SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED)) &&
                e->window.data1 >= 320 && e->window.data2 >= 180 &&
                (e->window.data1 != win_w || e->window.data2 != win_h)) {
                win_w = e->window.data1;
                win_h = e->window.data2;
                save();
            }
            break;
        default: break;
    }
}

Uint32 display_mouse_state(int* x, int* y) {
    int wx, wy;
    Uint32 b = SDL_GetMouseState(&wx, &wy);
    int px, py;
    to_picture(wx, wy, &px, &py);
    if (x) *x = px;
    if (y) *y = py;
    return b;
}
