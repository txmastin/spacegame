#include "intro.h"
#include "camera.h"
#include "ui.h"

#include <string.h>

static const char* const LINES[] = {
    "Your journey here was long, but you've finally made it to humanity's furthest outpost in space.",
    "You arrived with just enough credits to afford a small room here in Kestrel Station and a simple ship outfitted with a mining laser.",
    "The road ahead will be rough, but with perseverance you will build your new life here.",
    "Welcome to the Kepler Belt.",
};
#define LINE_COUNT ((int)(sizeof(LINES) / sizeof(LINES[0])))

#define FADE_MS   1100   // in out of the black, and back into it
#define BLACK_MS   500   // nothing between one and the next
#define READ_MS_PER_CHAR 45
#define READ_MS_MIN     2200

static int    active = 0, line = 0;
static Uint32 line_at = 0, began = 0;

static Uint32 hold_ms(int i) {
    Uint32 ms = (Uint32)strlen(LINES[i]) * READ_MS_PER_CHAR;
    return ms < READ_MS_MIN ? READ_MS_MIN : ms;
}
static Uint32 line_ms(int i) { return FADE_MS + hold_ms(i) + FADE_MS + BLACK_MS; }

void intro_start(void) { active = 1; line = 0; line_at = began = SDL_GetTicks(); }
int  intro_active(void) { return active; }

int intro_update(const InputState* input) {
    if (!active) return 0;
    Uint32 now = SDL_GetTicks(), t = now - line_at;
    if (now - began < 400) input = NULL;   // the press that made the character isn't a skip
    if (!input) { if (t >= line_ms(line)) { line++; line_at = now; if (line >= LINE_COUNT) { active = 0; return 0; } } return 1; }
    if (input->pause || input->menu_cancel) { active = 0; return 0; }
    // Confirm: on to its fade out now, if it isn't going already.
    if (input->menu_confirm && t < FADE_MS + hold_ms(line)) {
        Uint32 in = t < FADE_MS ? t : FADE_MS;   // as bright as it is now, fading from there
        line_at = now - (FADE_MS + hold_ms(line)) - (FADE_MS - in);
        t = now - line_at;
    }
    if (t >= line_ms(line)) {
        line++;
        line_at = now;
        if (line >= LINE_COUNT) { active = 0; return 0; }
    }
    return 1;
}

// Words to lines no wider than `width` pixels. Returns how many.
static int wrap(TTF_Font* font, const char* text, int width, char out[][160], int max) {
    int n = 0;
    const char* p = text;
    while (*p && n < max) {
        char try_[160] = "";
        const char* end = p;
        const char* fits = NULL;
        for (;;) {
            const char* w = end;
            while (*w == ' ') w++;
            const char* we = w;
            while (*we && *we != ' ') we++;
            if (we == w) break;
            int len = (int)(we - p);
            if (len >= (int)sizeof(try_)) break;
            memcpy(try_, p, (size_t)len);
            try_[len] = 0;
            int tw = 0, th = 0;
            TTF_SizeText(font, try_, &tw, &th);
            if (tw > width && fits) break;
            fits = we;
            end = we;
            if (!*we) break;
        }
        if (!fits) break;
        int len = (int)(fits - p);
        memcpy(out[n], p, (size_t)len);
        out[n][len] = 0;
        n++;
        p = fits;
        while (*p == ' ') p++;
    }
    return n;
}

void intro_draw(SDL_Renderer* r, TTF_Font* font) {
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderFillRect(r, &all);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    if (!active || !font || line >= LINE_COUNT) return;
    Uint32 t = SDL_GetTicks() - line_at, hold = hold_ms(line);
    float a = t < FADE_MS ? t / (float)FADE_MS
            : t < FADE_MS + hold ? 1.0f
            : t < FADE_MS * 2 + hold ? 1.0f - (t - FADE_MS - hold) / (float)FADE_MS : 0.0f;
    if (a <= 0.0f) return;
    char lines[6][160];
    int n = wrap(font, LINES[line], VIEW_WIDTH * 2 / 3, lines, 6);
    int lh = TTF_FontHeight(font) + 6;
    int y = VIEW_HEIGHT / 2 - n * lh / 2;
    // The last line, the welcome, in the gold of the belt's lights; the rest in a soft white.
    SDL_Color c = line == LINE_COUNT - 1 ? (SDL_Color){ 255, 214, 130, 255 } : (SDL_Color){ 225, 228, 240, 255 };
    c.r = (Uint8)(c.r * a); c.g = (Uint8)(c.g * a); c.b = (Uint8)(c.b * a);
    for (int i = 0; i < n; i++) {
        int tw = 0, th = 0;
        TTF_SizeText(font, lines[i], &tw, &th);
        draw_text(r, font, lines[i], VIEW_WIDTH / 2 - tw / 2, y + i * lh, c, 0);
    }
}
