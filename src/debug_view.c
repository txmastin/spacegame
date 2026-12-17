#include "debug_view.h"
#include "artifact.h"
#include "rumor.h"
#include "network.h"
#include "influence.h"
#include "clock.h"
#include "camera.h"
#include "ui.h"
#include "world.h"

#include <stdio.h>

typedef enum { PAGE_ARTIFACTS, PAGE_RUMORS, PAGE_INFLUENCE, PAGE_COUNT } Page;

static int  open = 0;
static Page page = PAGE_ARTIFACTS;
static int  scroll = 0;
static int  selected_artifact = 0;   // its history is shown on the right

#define LINE_H   28
#define TOP      110
#define LEFT     40
#define ROWS     ((VIEW_HEIGHT - TOP - 60) / LINE_H)

int  debug_view_open(void) { return open; }
void debug_view_toggle(void) { open = !open; scroll = 0; }

static int row_count(void) {
    switch (page) {
        case PAGE_ARTIFACTS: return ARTIFACT_COUNT;
        case PAGE_RUMORS: {
            int n = 0;
            for (int i = 0; i < rumor_count(); i++) if (rumor_get(i)->live) n++;
            return n;
        }
        default: return FACTION_COUNT;
    }
}

void debug_view_update(const InputState* input) {
    if (input->menu_cancel) { open = 0; return; }
    if (input->menu_left)  { page = (Page)((page + PAGE_COUNT - 1) % PAGE_COUNT); scroll = 0; }
    if (input->menu_right) { page = (Page)((page + 1) % PAGE_COUNT); scroll = 0; }

    int rows = row_count();
    if (page == PAGE_ARTIFACTS) {
        if (input->menu_up   && selected_artifact > 0)        selected_artifact--;
        if (input->menu_down && selected_artifact < rows - 1) selected_artifact++;
        if (selected_artifact < scroll) scroll = selected_artifact;
        if (selected_artifact >= scroll + ROWS) scroll = selected_artifact - ROWS + 1;
    } else {
        if (input->menu_up   && scroll > 0)           scroll--;
        if (input->menu_down && scroll < rows - ROWS) scroll++;
    }

    // Skip to the same time tomorrow; the main loop runs the day.
    if (input->menu_confirm) clock_advance(MINUTES_PER_DAY);
}

static void line(SDL_Renderer* r, TTF_Font* font, int x, int y, SDL_Color c, const char* text) {
    draw_text(r, font, text, x, y, c, 0);
}

static const SDL_Color WHITE  = { 230, 230, 235, 255 };
static const SDL_Color DIM    = { 140, 140, 150, 255 };
static const SDL_Color ACCENT = { 150, 255, 150, 255 };
static const SDL_Color GOLD   = { 255, 215, 120, 255 };

static void draw_artifacts(SDL_Renderer* r, TTF_Font* font) {
    char text[200], who[64];
    for (int i = 0; i < ROWS && scroll + i < ARTIFACT_COUNT; i++) {
        int a = scroll + i;
        const ArtifactState* s = artifact_state(a);
        artifact_holder_name(&s->holder, who, sizeof(who));
        snprintf(text, sizeof(text), "%s %-30.30s %-34.34s d%-4d x%d",
                 a == selected_artifact ? ">" : " ", artifact_def(a)->name, who,
                 s->holder.day, s->owners);
        line(r, font, LEFT, TOP + i * LINE_H, s->holder.kind == HOLD_PLAYER ? GOLD : WHITE, text);
    }

    // The selected one's story, newest first.
    const ArtifactState* s = artifact_state(selected_artifact);
    int x = VIEW_WIDTH - 620, y = TOP;
    line(r, font, x, y, ACCENT, artifact_def(selected_artifact)->name);
    y += LINE_H;
    line(r, font, x, y, DIM, artifact_def(selected_artifact)->about);
    y += LINE_H * 2;
    artifact_holder_name(&s->holder, who, sizeof(who));
    snprintf(text, sizeof(text), "day %-4d %s (now)", s->holder.day, who);
    line(r, font, x, y, WHITE, text);
    for (int h = s->history_count - 1; h >= 0; h--) {
        y += LINE_H;
        artifact_holder_name(&s->history[h], who, sizeof(who));
        snprintf(text, sizeof(text), "day %-4d %s", s->history[h].day, who);
        line(r, font, x, y, DIM, text);
    }
}

static void draw_rumors(SDL_Renderer* r, TTF_Font* font) {
    // Newest first.
    int all[RUMOR_MAX], count = 0;
    for (int i = 0; i < rumor_count(); i++) if (rumor_get(i)->live) all[count++] = i;
    for (int i = 1; i < count; i++)
        for (int j = i; j > 0 && rumor_get(all[j])->day > rumor_get(all[j - 1])->day; j--) {
            int t = all[j]; all[j] = all[j - 1]; all[j - 1] = t;
        }

    char text[260];
    for (int i = 0; i < ROWS && scroll + i < count; i++) {
        const Rumor* ru = rumor_get(all[scroll + i]);
        snprintf(text, sizeof(text), "d%-4d %2d/%-2d %s %-18.18s %s",
                 ru->day, rumor_reach(ru), network_node_count(), ru->fresh ? "*" : " ",
                 network_node_name(ru->origin), ru->text);
        SDL_Color c = ru->kind == RUMOR_PLAYER ? GOLD : clock_day() - ru->day > RUMOR_FORGOTTEN ? DIM : WHITE;
        line(r, font, LEFT, TOP + i * LINE_H, c, text);
    }
}

static void draw_influence(SDL_Renderer* r, TTF_Font* font) {
    char text[120];
    for (int f = 0; f < FACTION_COUNT; f++) {
        int v = influence_get((Faction)f);
        snprintf(text, sizeof(text), "%-22s %4d", faction_name((Faction)f), v);
        line(r, font, LEFT, TOP + f * LINE_H * 2, WHITE, text);
        SDL_Rect bar = { LEFT + 420, TOP + f * LINE_H * 2 + 4, v * 4, 18 };
        SDL_SetRenderDrawColor(r, 120, 200, 140, 255);
        SDL_RenderFillRect(r, &bar);
    }
    int y = TOP + FACTION_COUNT * LINE_H * 2 + LINE_H;
    for (int d = 0; d < GEO_DISTRICT_COUNT; d++, y += LINE_H) {
        snprintf(text, sizeof(text), "%-14s run by %s", geo_district(d)->name,
                 faction_name(influence_district_leader(d)));
        line(r, font, LEFT, y, DIM, text);
    }
}

void debug_view_draw(SDL_Renderer* r, TTF_Font* font) {
    if (!open) return;
    SDL_Rect all = { 0, 0, VIEW_WIDTH, VIEW_HEIGHT };
    SDL_SetRenderDrawColor(r, 8, 10, 14, 240);
    SDL_RenderFillRect(r, &all);

    static const char* const NAMES[PAGE_COUNT] = { "ARTIFACTS", "RUMORS", "INFLUENCE" };
    char title[160], when[32];
    clock_format(when, sizeof(when));
    snprintf(title, sizeof(title), "DEBUG  <  %s  >    %s    (world updated through day %d)",
             NAMES[page], when, world.daily.last_day);
    line(r, font, LEFT, 40, ACCENT, title);

    switch (page) {
        case PAGE_ARTIFACTS: draw_artifacts(r, font); break;
        case PAGE_RUMORS:    draw_rumors(r, font);    break;
        default:             draw_influence(r, font); break;
    }
    line(r, font, LEFT, VIEW_HEIGHT - 50, DIM,
         "F3 close   LEFT/RIGHT page   UP/DOWN scroll   ENTER skip a day");
}
