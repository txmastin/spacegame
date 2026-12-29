#include "session.h"
#include "journal.h"
#include "journal_view.h"
#include "story.h"
#include "mission.h"
#include "world.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

/* The journal screen: tasks on the left, the diary on the right. */

static const JournalRecord* J(void) { return &world.journal; }

/* ---- the screen ---- */

#define ROWS_MAX 400
// Two pages: the diary first, the tasks a tab over.
enum { PAGE_DIARY, PAGE_TASKS, PAGES };
static int page = PAGE_DIARY;
static int spread[2];           // the pair of pages open, by column (0 tasks, 1 diary); -1 the last
static int lines_of[2] = { 20, 20 };   // rows to a page, by column: the notepad's, the book's
static UiRow rows[2][ROWS_MAX];
static char  text[2][ROWS_MAX][300];
static int   count[2];

void journal_open(void) {
    page = PAGE_DIARY;
    spread[0] = 0;
    spread[1] = -1;   // the diary opens where it leaves off
}

static void add_row_more(int col, const char* t, Icon icon, int style, int indent, int more) {
    if (count[col] >= ROWS_MAX) return;
    int n = count[col]++;
    snprintf(text[col][n], sizeof(text[col][n]), "%s", t);
    rows[col][n] = (UiRow){ text[col][n], icon, (unsigned char)style, (unsigned char)indent, (unsigned char)more };
}

static void add_row(int col, const char* t, Icon icon, int style, int indent) {
    if (!t[0] && count[col] % lines_of[col] == 0) return;   // no gap to open a page with
    add_row_more(col, t, icon, style, indent, 0);
}

/* Adds `t` in as many rows as it takes to fit `width` pixels, the first
   with the icon and style given, the rest lined up under it. */
// Blank rows to the top of the next page.
static void next_page(int col) {
    while (count[col] % lines_of[col] != 0 && count[col] < ROWS_MAX)
        add_row_more(col, "", ICON_NONE, UI_ROW_NORMAL, 0, 0);
}

/* Adds `t` in as many rows as it takes to fit `width` pixels, the first
   with the icon and style given, the rest lined up under it. All on one
   page: if it won't fit on what is left of this one, it starts the next.
   A heading likewise never sits alone at a page's foot. */
static void add_wrapped(TTF_Font* font, int col, const char* t, Icon icon, int style, int indent, int width) {
    int boxed = icon != ICON_NONE || style == UI_ROW_TODO || style == UI_ROW_DONE;
    int room = width - (indent + boxed) * (TTF_FontHeight(font) + 10);
    char lines[12][300];
    int n = 0;
    const char* p = t;
    while (*p && n < 12) {
        // As many words as fit.
        int len = 0, fit = 0;
        for (;;) {
            int end = len;
            while (p[end] && p[end] != ' ') end++;
            snprintf(lines[n], sizeof(lines[n]), "%.*s", end, p);
            if (ui_text_width(font, lines[n]) > room && fit > 0) break;
            fit = end;
            if (!p[end]) break;
            len = end + 1;
        }
        snprintf(lines[n], sizeof(lines[n]), "%.*s", fit, p);
        n++;
        p += fit;
        while (*p == ' ') p++;
    }
    int left = lines_of[col] - count[col] % lines_of[col];
    int keep = style == UI_ROW_HEAD ? n + 1 : n;   // a heading wants a line of what follows under it
    if (keep > left && n < lines_of[col]) next_page(col);
    for (int i = 0; i < n; i++) {
        if (i == 0) add_row(col, lines[i], icon, style, indent);
        else add_row_more(col, lines[i], ICON_NONE, style == UI_ROW_TODO ? UI_ROW_NORMAL : style, indent + boxed, 1);
    }
}

static void build(TTF_Font* font) {
    count[0] = count[1] = 0;
    int lw = ui_notepad_width(), rw = ui_book_page_width();
    lines_of[0] = ui_notepad_lines(font);
    lines_of[1] = ui_book_page_lines(font);

    // Tasks: what's on, each a list to tick off; then the last few finished.
    int mine[JOB_MAX], n = job_active(mine, JOB_MAX);
    char steps[JOB_STEPS_MAX][JOB_STEP_TEXT];
    int done[JOB_STEPS_MAX];
    // The written quests first: they're the ones with a story to them.
    int stories = story_active_count();
    for (int i = 0; i < stories; i++) {
        char head[160], st[STORY_STEPS_MAX][STORY_STEP_TEXT];
        int sd[STORY_STEPS_MAX];
        story_active_title(i, head, sizeof(head));
        add_wrapped(font, 0, head, ICON_NOTEPAD, UI_ROW_HEAD, 0, lw);
        int k = story_active_steps(i, st, sd, STORY_STEPS_MAX);
        for (int s = 0; s < k; s++)
            add_wrapped(font, 0, st[s], ICON_NONE, sd[s] ? UI_ROW_DONE : UI_ROW_TODO, 1, lw);
        add_row(0, "", ICON_NONE, UI_ROW_NORMAL, 0);
    }
    for (int i = 0; i < n; i++) {
        const Job* job = job_get(mine[i]);
        char title[120], head[160];
        job_title(mine[i], title, sizeof(title));
        snprintf(head, sizeof(head), "%s  (%d cr)", title, job->reward);
        add_wrapped(font, 0, head, ICON_NOTEPAD, UI_ROW_HEAD, 0, lw);
        int k = job_checklist(job, 0, steps, done, JOB_STEPS_MAX);
        for (int s = 0; s < k; s++)
            add_wrapped(font, 0, steps[s], ICON_NONE, done[s] ? UI_ROW_DONE : UI_ROW_TODO, 1, lw);
        add_row(0, "", ICON_NONE, UI_ROW_NORMAL, 0);
    }
    // The space contracts: ore, pirates, bounties.
    int contracts = mission_active_count();
    for (int i = 0; i < contracts; i++) {
        const Mission* m = mission_active_get(i);
        char what[96], head[200], cl[MISSION_STEPS_MAX][MISSION_STEP_TEXT];
        int cd[MISSION_STEPS_MAX];
        mission_describe(m, what, sizeof(what));
        snprintf(head, sizeof(head), "%s, for the %s  (%d cr)", what, mission_faction_name(m->faction), m->reward);
        add_wrapped(font, 0, head, ICON_ROCKET, UI_ROW_HEAD, 0, lw);
        int k = mission_checklist(m, 0, cl, cd, MISSION_STEPS_MAX);
        for (int s = 0; s < k; s++)
            add_wrapped(font, 0, cl[s], ICON_NONE, cd[s] ? UI_ROW_DONE : UI_ROW_TODO, 1, lw);
        add_row(0, "", ICON_NONE, UI_ROW_NORMAL, 0);
    }
    if (n == 0 && stories == 0 && contracts == 0) {
        add_row(0, "Nothing on just now.", ICON_NONE, UI_ROW_DIM, 0);
        add_row(0, "Try a contract board, or ask around for work.", ICON_NONE, UI_ROW_DIM, 0);
        add_row(0, "", ICON_NONE, UI_ROW_NORMAL, 0);
    }
    const JournalRecord* jr = J();
    const char* told[4];
    int stories_done = story_finished(told, 4);
    if (jr->done_count || stories_done || jr->contract_count) {
        add_wrapped(font, 0, "Finished", ICON_NONE, UI_ROW_HEAD, 0, lw);
        for (int i = 0; i < stories_done; i++)
            add_wrapped(font, 0, told[i], ICON_CHECK, UI_ROW_DONE, 0, lw);
        for (int i = jr->contract_count - 1; i >= 0; i--) {
            const JournalContract* c = &jr->contracts[i];
            char what[96], line[160];
            mission_describe(&c->mission, what, sizeof(what));
            snprintf(line, sizeof(line), "%s%s", what, c->failed ? "  (lost with the ship)" : "");
            add_wrapped(font, 0, line, c->failed ? ICON_EXIT : ICON_CHECK,
                        c->failed ? UI_ROW_FAILED : UI_ROW_DONE, 0, lw);
        }
        for (int i = jr->done_count - 1; i >= 0; i--) {
            const JournalDone* d = &jr->done[i];
            char title[120], line[160];
            job_title_of(&d->job, title, sizeof(title));
            snprintf(line, sizeof(line), "%s%s", title, d->failed ? "  (failed)" : "");
            add_wrapped(font, 0, line, d->failed ? ICON_EXIT : ICON_CHECK,
                        d->failed ? UI_ROW_FAILED : UI_ROW_DONE, 0, lw);
        }
    }

    // The diary, in the order it was written.
    if (jr->count == 0) add_row(1, "Blank pages, for now.", ICON_NONE, UI_ROW_DIM, 0);
    int last_day = -1;
    for (int i = 0; i < jr->count; i++) {
        const JournalEntry* e = &jr->entries[i];
        if (e->day != last_day) {
            char head[32];
            snprintf(head, sizeof(head), "Day %d", e->day + 1);
            if (last_day >= 0) add_row(1, "", ICON_NONE, UI_ROW_NORMAL, 0);
            add_wrapped(font, 1, head, ICON_NONE, UI_ROW_HEAD, 0, rw);
            last_day = e->day;
        }
        char line[JOURNAL_TEXT + 16];
        snprintf(line, sizeof(line), "%02d:%02d  %s", e->minute / 60, e->minute % 60, e->text);
        add_wrapped(font, 1, line, ICON_NONE, UI_ROW_NORMAL, 0, rw);
    }
}

// The column (rows[]) the open page shows.
static int column(void) { return page == PAGE_TASKS ? 0 : 1; }

// Pages to turn through: the book's two at a time, the notepad's one.
static int spreads(int c) {
    int per = c == 1 ? lines_of[1] * ui_book_pages() : lines_of[0];
    int n = (count[c] + per - 1) / per;
    return n < 1 ? 1 : n;
}

int journal_update(const InputState* input) {
    if (input->menu_cancel || input->menu_confirm) return 0;
    if (input->menu_left)  page = (page + PAGES - 1) % PAGES;
    if (input->menu_right) page = (page + 1) % PAGES;
    int c = column();
    if (spread[c] < 0) spread[c] = spreads(c) - 1;
    if (input->menu_up && spread[c] > 0) spread[c]--;                  // back a page
    if (input->menu_down && spread[c] < spreads(c) - 1) spread[c]++;   // on a page
    return 1;
}

void journal_draw(SDL_Renderer* r, TTF_Font* font) {
    build(font);
    for (int c = 0; c < 2; c++)
        if (spread[c] < 0 || spread[c] > spreads(c) - 1) spread[c] = spreads(c) - 1;
    static const char* const TABS[PAGES] = { "Diary", "Tasks" };
    int c = column();
    char footer[128];
    if (spreads(c) > 1 && ui_narrow())   // the long one won't fit
        snprintf(footer, sizeof(footer), "Left/Right  Diary or Tasks   Up/Down  page %d of %d   Esc  back",
                 spread[c] + 1, spreads(c));
    else if (spreads(c) > 1)
        snprintf(footer, sizeof(footer), "Left / Right  Diary or Tasks      Up / Down  turn the page (%d of %d)      Esc  back",
                 spread[c] + 1, spreads(c));
    else
        snprintf(footer, sizeof(footer), "Left / Right  Diary or Tasks      Esc  back");
    if (page == PAGE_DIARY)
        draw_book_screen(r, font, TABS, PAGES, page, rows[c], count[c], spread[c], footer);
    else
        draw_notepad_screen(r, font, "To do", TABS, PAGES, page, rows[c], count[c], spread[c], footer);
}

/* Split screen: one player's journal: the page open, and the pages as last laid out (session.h). */
SESSION_STATE(journal_view,
    SESSION_VAR(page) SESSION_VAR(spread) SESSION_VAR(lines_of) SESSION_VAR(rows) SESSION_VAR(text)
    SESSION_VAR(count))
