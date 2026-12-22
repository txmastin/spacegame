#include "skin.h"
#include <math.h>

#include <SDL_image.h>
#include <stdio.h>

static const char* const ICON_FILES[ICON_COUNT] = {
    [ICON_NONE] = NULL,
    [ICON_HEART] = "heart", [ICON_SHIELD] = "shield", [ICON_AMMO] = "ammo",
    [ICON_SKULL] = "skull", [ICON_CREDITS] = "credits", [ICON_STAR] = "star",
    [ICON_LIGHTNING] = "lightning", [ICON_POLICE] = "police", [ICON_ROCKET] = "rocket",
    [ICON_BOOT] = "boot", [ICON_MAGIC] = "magic", [ICON_INFO] = "info",
    [ICON_RESUME] = "resume", [ICON_EXIT] = "exit", [ICON_SETTINGS] = "settings",
    [ICON_CHECK] = "check", [ICON_MOVE] = "boot", [ICON_RELOAD] = "reload",
    [ICON_BAG] = "bag", [ICON_NOTEPAD] = "notepad", [ICON_HELMET] = "helmet",
    [ICON_DISH] = "dish", [ICON_CROSSHAIR] = "crosshair", [ICON_MEDAL] = "medal",
    [ICON_FIST] = "fist", [ICON_CLAW] = "claw", [ICON_KNIFE] = "knife",
    [ICON_DAGGER] = "dagger", [ICON_HAMMER] = "hammer", [ICON_WRENCH] = "wrench",
    [ICON_SWORD] = "sword", [ICON_SWORD2] = "sword2", [ICON_SWORDS] = "swords",
    [ICON_PISTOL] = "pistol", [ICON_PISTOL2] = "pistol2", [ICON_RIFLE] = "rifle",
    [ICON_SMG] = "smg", [ICON_TORCH] = "torch",
    [ICON_VEST] = "vest", [ICON_ARMOR_LIGHT] = "armor_light", [ICON_ARMOR_HEAVY] = "armor_heavy",
    [ICON_RING] = "ring", [ICON_NECKLACE] = "necklace", [ICON_BELT] = "belt",
    [ICON_TORC] = "torc", [ICON_FEATHER] = "feather",
    [ICON_CHEST] = "chest", [ICON_PAPER] = "paper", [ICON_RESOURCES] = "resources",
    [ICON_PICKAXE] = "pickaxe", [ICON_POTION] = "potion", [ICON_AMMO_BOX] = "ammo_box",
    [ICON_GEARS] = "gears", [ICON_GEAR_BOX] = "gear_box", [ICON_TOOLS] = "tools",
    [ICON_REPAIR] = "repair",
    [ICON_SPELL_SPARK] = "spell_spark", [ICON_SPELL_FIREBOLT] = "spell_firebolt",
    [ICON_SPELL_MEND] = "spell_mend", [ICON_SPELL_FEAR] = "spell_fear",
    [ICON_SPELL_PUSH] = "spell_push",
};

enum { ART_CARD, ART_FRAME, ART_ROW, ART_BUTTON, ART_BUTTON_ON, ART_BUTTON_OFF,
       ART_BAR_BACK, ART_BAR_FILL, ART_COUNT };
static const char* const ART_FILES[ART_COUNT] = {
    "card", "frame", "row", "button", "button_on", "button_off", "bar_back", "bar_fill",
};

static SDL_Renderer* owner = NULL;
static SDL_Texture* art[ART_COUNT];
static SDL_Texture* icons[ICON_COUNT];
static int icon_tried[ICON_COUNT];

static SDL_Texture* load(SDL_Renderer* r, const char* path) {
    SDL_Texture* t = IMG_LoadTexture(r, path);
    if (!t) { fprintf(stderr, "skin: %s: %s\n", path, IMG_GetError()); return NULL; }
    // Panels are stretched and icons shrunk, so smooth beats pixel-sharp here.
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}

static void ensure(SDL_Renderer* r) {
    if (owner == r) return;
    skin_shutdown();
    owner = r;
    for (int i = 0; i < ART_COUNT; i++) {
        char path[96];
        snprintf(path, sizeof(path), "assets/ui/%s.png", ART_FILES[i]);
        art[i] = load(r, path);
    }
}

void skin_shutdown(void) {
    for (int i = 0; i < ART_COUNT; i++) { if (art[i]) SDL_DestroyTexture(art[i]); art[i] = NULL; }
    for (int i = 0; i < ICON_COUNT; i++) {
        if (icons[i]) SDL_DestroyTexture(icons[i]);
        icons[i] = NULL;
        icon_tried[i] = 0;
    }
    owner = NULL;
}

/* Nine-slice: the corners keep their shape (drawn `dc` pixels square from
   `sc` source pixels), the edges stretch one way and the middle both. */
static void nine(SDL_Renderer* r, SDL_Texture* t, SDL_Rect d, int sc, int dc) {
    int sw, sh;
    SDL_QueryTexture(t, NULL, NULL, &sw, &sh);
    if (dc > d.w / 2) dc = d.w / 2;
    if (dc > d.h / 2) dc = d.h / 2;
    if (sc > sw / 2) sc = sw / 2;
    if (sc > sh / 2) sc = sh / 2;

    int sx[4] = { 0, sc, sw - sc, sw }, sy[4] = { 0, sc, sh - sc, sh };
    int dx[4] = { d.x, d.x + dc, d.x + d.w - dc, d.x + d.w };
    int dy[4] = { d.y, d.y + dc, d.y + d.h - dc, d.y + d.h };
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            SDL_Rect s = { sx[i], sy[j], sx[i + 1] - sx[i], sy[j + 1] - sy[j] };
            SDL_Rect o = { dx[i], dy[j], dx[i + 1] - dx[i], dy[j + 1] - dy[j] };
            if (s.w > 0 && s.h > 0 && o.w > 0 && o.h > 0) SDL_RenderCopy(r, t, &s, &o);
        }
}

static void plain_box(SDL_Renderer* r, SDL_Rect rect, Uint8 fill_alpha) {
    SDL_SetRenderDrawColor(r, 0, 0, 0, fill_alpha);
    SDL_RenderFillRect(r, &rect);
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    SDL_RenderDrawRect(r, &rect);
}

void skin_panel(SDL_Renderer* r, SDL_Rect rect, SkinPanel kind, Uint8 alpha) {
    ensure(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    if (kind == SKIN_CARD) {
        if (!art[ART_CARD]) { plain_box(r, rect, alpha); return; }
        SDL_SetTextureAlphaMod(art[ART_CARD], alpha);
        nine(r, art[ART_CARD], rect, 48, 32);
        return;
    }
    // The frame is only an outline: put a dark glass under it.
    SDL_Rect inner = { rect.x + 6, rect.y + 6, rect.w - 12, rect.h - 12 };
    SDL_SetRenderDrawColor(r, 2, 14, 16, (Uint8)(alpha * 0.55f));
    SDL_RenderFillRect(r, &inner);
    if (!art[ART_FRAME]) {
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        SDL_RenderDrawRect(r, &rect);
        return;
    }
    SDL_SetTextureAlphaMod(art[ART_FRAME], alpha);
    // The art has 19 px of glow outside its border line; keep the line on the rect.
    SDL_Rect glow = { rect.x - 12, rect.y - 12, rect.w + 24, rect.h + 24 };
    nine(r, art[ART_FRAME], glow, 40, 26);
}

/* How far in from the left a rounded rectangle's edge is on row `y` (0 at
   its top), for a corner of radius `rad`. */
static int round_inset(int y, int h, int rad) {
    int d = y < rad ? rad - y : y >= h - rad ? y - (h - rad - 1) : 0;
    if (d <= 0) return 0;
    float dy = d - 0.5f, dx = sqrtf((float)rad * rad - dy * dy);
    return rad - (int)(dx + 0.5f);
}

/* A firmer edge round whatever is chosen, so it reads at a glance: a band
   of bright accent that follows the art's rounded corners, and a faint wash
   of it inside. The art's corners are about this round on screen. */
#define CHOSEN_RADIUS 9
#define CHOSEN_EDGE   3

void skin_chosen_edge(SDL_Renderer* r, SDL_Rect rect) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    int rad = CHOSEN_RADIUS, t = CHOSEN_EDGE;
    if (rad > rect.h / 2) rad = rect.h / 2;
    int in_rad = rad - t > 1 ? rad - t : 1;
    for (int y = 0; y < rect.h; y++) {
        int out = round_inset(y, rect.h, rad);
        int x0 = rect.x + out, x1 = rect.x + rect.w - out;   // the outer edge, this row
        int iy = y - t, ih = rect.h - 2 * t;
        int band = iy < 0 || iy >= ih;                       // top or bottom band: all edge
        SDL_SetRenderDrawColor(r, 150, 255, 235, 255);
        if (band) {
            SDL_RenderDrawLine(r, x0, rect.y + y, x1 - 1, rect.y + y);
            continue;
        }
        int in = t + round_inset(iy, ih, in_rad);
        int i0 = rect.x + in, i1 = rect.x + rect.w - in;     // the inner edge
        if (i0 < x0) i0 = x0;
        if (i1 > x1) i1 = x1;
        SDL_RenderDrawLine(r, x0, rect.y + y, i0 - 1, rect.y + y);
        SDL_RenderDrawLine(r, i1, rect.y + y, x1 - 1, rect.y + y);
        SDL_SetRenderDrawColor(r, 120, 240, 220, 40);        // lit from within
        if (i1 > i0) SDL_RenderDrawLine(r, i0, rect.y + y, i1 - 1, rect.y + y);
    }
}

void skin_row(SDL_Renderer* r, SDL_Rect rect) {
    ensure(r);
    if (!art[ART_ROW]) {
        SDL_SetRenderDrawColor(r, 40, 70, 60, 200);
        SDL_RenderFillRect(r, &rect);
    } else {
        nine(r, art[ART_ROW], rect, 14, 12);
    }
    skin_chosen_edge(r, rect);
}

void skin_button(SDL_Renderer* r, SDL_Rect rect, SkinButton state) {
    ensure(r);
    int which = state == SKIN_BUTTON_ON ? ART_ROW : state == SKIN_BUTTON_OFF ? ART_BUTTON_OFF : ART_BUTTON;
    if (!art[which]) {
        SDL_SetRenderDrawColor(r, state == SKIN_BUTTON_ON ? 40 : 0, state == SKIN_BUTTON_ON ? 70 : 0, 45, 200);
        SDL_RenderFillRect(r, &rect);
        SDL_SetRenderDrawColor(r, 120, 200, 180, 255);
        SDL_RenderDrawRect(r, &rect);
        return;
    }
    nine(r, art[which], rect, 14, 12);
    if (state == SKIN_BUTTON_ON) skin_chosen_edge(r, rect);
}

void skin_bar(SDL_Renderer* r, SDL_Rect rect, float fill, SDL_Color color) {
    ensure(r);
    if (fill < 0) fill = 0;
    if (fill > 1) fill = 1;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    if (art[ART_BAR_BACK]) nine(r, art[ART_BAR_BACK], rect, 11, rect.h / 2);
    else { SDL_SetRenderDrawColor(r, 30, 40, 45, 200); SDL_RenderFillRect(r, &rect); }

    int lit = (int)(rect.w * fill + 0.5f);
    if (lit <= 0) return;
    SDL_Rect on = { rect.x, rect.y, lit, rect.h };
    if (art[ART_BAR_FILL]) {
        // The fill art is teal and half see-through: lay the colour down first
        // and the art over it for its sheen, cut off where the meter ends.
        int round = rect.h / 2 < lit / 2 ? rect.h / 2 : lit / 2;
        SDL_Rect core = { rect.x + round / 2, rect.y + 2, lit - round, rect.h - 4 };
        SDL_SetRenderDrawColor(r, color.r, color.g, color.b, 170);
        if (core.w > 0) SDL_RenderFillRect(r, &core);
        SDL_RenderSetClipRect(r, &on);
        SDL_SetTextureColorMod(art[ART_BAR_FILL], color.r, color.g, color.b);
        nine(r, art[ART_BAR_FILL], rect, 11, rect.h / 2);
        SDL_RenderSetClipRect(r, NULL);
    } else {
        SDL_SetRenderDrawColor(r, color.r, color.g, color.b, 220);
        SDL_RenderFillRect(r, &on);
    }
}

void skin_icon(SDL_Renderer* r, Icon icon, int x, int y, int size, SDL_Color color) {
    if (icon <= ICON_NONE || icon >= ICON_COUNT || !ICON_FILES[icon]) return;
    ensure(r);
    if (!icons[icon] && !icon_tried[icon]) {
        icon_tried[icon] = 1;
        char path[96];
        snprintf(path, sizeof(path), "assets/ui/icons/%s.png", ICON_FILES[icon]);
        icons[icon] = load(r, path);
    }
    if (!icons[icon]) return;
    if (icon_is_painted(icon)) {
        // Only as bright as the colour asked for: greyed out stays grey.
        Uint8 m = color.r > color.g ? color.r : color.g;
        if (color.b > m) m = color.b;
        SDL_SetTextureColorMod(icons[icon], m, m, m);
    } else {
        SDL_SetTextureColorMod(icons[icon], color.r, color.g, color.b);
    }
    SDL_SetTextureAlphaMod(icons[icon], color.a);
    SDL_Rect d = { x, y, size, size };
    SDL_RenderCopy(r, icons[icon], NULL, &d);
}
