#include "comms.h"
#include "session.h"
#include "camera.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

#define LINES      5
#define KEEP_MS    14000u   // how long a line stays up
#define FADE_MS    2500u    // ...the last of it fading

typedef struct {
    char      text[96];
    SDL_Color color;
    Uint32    at;          // when it was said (0: empty)
    int       count;       // said again and again: once, with how many times
} CommsLine;

static CommsLine lines[LINES];

SESSION_STATE(comms, SESSION_VAR(lines))

void comms_clear(void) { memset(lines, 0, sizeof(lines)); }

void comms_say(const char* text, SDL_Color color) {
    if (!text || !text[0]) return;
    Uint32 now = SDL_GetTicks() | 1;
    CommsLine* last = &lines[LINES - 1];
    // The same again while it is still up: the one line, kept up.
    if (last->at && !strcmp(last->text, text) && now - last->at < KEEP_MS) {
        last->at = now;
        last->count++;
        return;
    }
    memmove(&lines[0], &lines[1], sizeof(CommsLine) * (LINES - 1));
    snprintf(last->text, sizeof(last->text), "%s", text);
    last->color = color;
    last->at = now;
    last->count = 1;
}

static TTF_Font* comms_font(void) {
    static TTF_Font* f = NULL;
    static int tried = 0;
    if (!tried) { tried = 1; f = TTF_OpenFont("assets/fonts/VCR_OSD_MONO_1.001.ttf", 20); }
    return f;
}

void comms_draw(SDL_Renderer* r) {
    TTF_Font* f = comms_font();
    if (!f) return;
    Uint32 now = SDL_GetTicks();
    const SDL_Color TEAL = { 82, 212, 210, 255 };
    // Narrow views (split screen): in from the edge a little less, and narrower.
    int x = VIEW_WIDTH >= 1600 ? 90 : 40, y = 46, w = VIEW_WIDTH >= 1600 ? 560 : VIEW_WIDTH / 2 - 60;
    // Across the top, sloping down to the right like the canopy's frame: the header, then its rule.
    const int slope = 6;   // pixels down per 100 across
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, TEAL.r, TEAL.g, TEAL.b, 200);
    for (int k = 0; k < 4; k++)
        SDL_RenderDrawLine(r, x, y + 26 + k, x + w, y + 26 + k + w * slope / 100);
    SDL_SetRenderDrawColor(r, TEAL.r, TEAL.g, TEAL.b, 110);
    for (int k = 0; k < 2; k++)
        SDL_RenderDrawLine(r, x + 40, y + 36 + k, x + w, y + 36 + k + (w - 40) * slope / 100);
    draw_text(r, f, "COMMS", x + 4, y, TEAL, 0);

    // The lines, oldest at the top, each following the slope.
    int row = 0;
    for (int i = 0; i < LINES; i++) {
        const CommsLine* l = &lines[i];
        if (!l->at || now - l->at >= KEEP_MS) continue;
        Uint32 age = now - l->at;
        // Fading: dimmed in a few steps (each colour is a texture kept, ui.c).
        int step = age > KEEP_MS - FADE_MS ? 1 + (int)(3 * (KEEP_MS - age) / FADE_MS) : 4;
        char text[sizeof(l->text) + 24];
        if (l->count > 1) snprintf(text, sizeof(text), "> %.95s  x%d", l->text, l->count);
        else              snprintf(text, sizeof(text), "> %.95s", l->text);
        int ly = y + 44 + row * 26;
        int lx = x + 8;
        int drop = (lx - x) * slope / 100;
        SDL_Color c = { (Uint8)(l->color.r * step / 4), (Uint8)(l->color.g * step / 4), (Uint8)(l->color.b * step / 4), 255 };
        SDL_Color shadow = { 0, 0, 0, 255 };
        draw_text(r, f, text, lx + 2, ly + drop + 2, shadow, 0);
        draw_text(r, f, text, lx, ly + drop, c, 0);
        row++;
    }
}
