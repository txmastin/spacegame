#ifndef UI_H
#define UI_H

#include <SDL.h>
#include <SDL_ttf.h>
#include "entity.h"
#include "mission.h"
#include "icons.h"

// Draws one line of text at (x, y). If strike is non-zero a line is drawn
// through it. Returns the height of the rendered line.
int draw_text(SDL_Renderer* renderer, TTF_Font* font, const char* text,
              int x, int y, SDL_Color color, int strike);

// Draws the space-mode stat box. Returns the y coordinate of its bottom edge.
int draw_ui_box(SDL_Renderer* renderer, TTF_Font* font, const PlayerShip* player);

/* The two flight-HUD boxes can be collapsed to just their title line, so the
   left edge of the screen can be cleared when it is in the way. */
void ui_toggle_contracts_panel(void);
void ui_toggle_hold_panel(void);
int  ui_contracts_panel_expanded(void);
int  ui_hold_panel_expanded(void);

// Draws the active objectives, anchored below the stat box. Returns its bottom.
int draw_mission_panel(SDL_Renderer* renderer, TTF_Font* font, int x, int y);

// Draws the ore manifest for the current hold.
void draw_cargo_panel(SDL_Renderer* renderer, TTF_Font* font, int x, int y);

// Draws the station's ore trader screen.

// Points the way home: an edge arrow and range readout while the spaceport is
// off screen, and the docking prompt once the ship is close enough.
void draw_station_marker(SDL_Renderer* renderer, TTF_Font* font, const PlayerShip* player);

/* The station has room to breathe, so its panels use their own larger metrics
   rather than the tight ones the flight HUD needs. */
#define STATION_PANEL_X    560
#define STATION_PANEL_Y    130
#define STATION_PANEL_MIN_W 1300
#define STATION_PAD          20
#define STATION_ROW_GAP      10

#define STATION_COLUMN_X    60
#define STATION_COLUMN_W   460   // wide enough for a full contract or ore row

/* Split screen gives each player a view half the window wide. The station's
   panels were laid out for the whole width: in a view narrower than this
   they take a narrow layout instead, full width down the left edge. */
#define UI_NARROW_BELOW   1400
int ui_narrow(void);        // the view being drawn is a narrow one
int ui_panel_x(void);       // where a station panel's left edge goes
int ui_panel_min_w(void);   // a station panel is at least this wide
int ui_panel_bottom(void);  // the foot of the last station panel drawn

// Draws a hangar-style row panel under the given title.
void draw_hangar_screen(SDL_Renderer* renderer, TTF_Font* font,
                        const char* title, int selected);

// Draws the hangar with a tab strip across the ships you own.
void draw_fleet_screen(SDL_Renderer* renderer, TTF_Font* font, int selected);

// Draws the yes/no prompt asking whether to fit a part just bought.
void draw_install_prompt(SDL_Renderer* renderer, TTF_Font* font,
                         const char* part, int yes_selected);

// Left-column reference boxes: what you are carrying and what you owe. Each
// returns the y coordinate just below itself, so they can be stacked.
int draw_station_contracts(SDL_Renderer* renderer, TTF_Font* font, int x, int y, int w);
int draw_station_hold(SDL_Renderer* renderer, TTF_Font* font, int x, int y, int w);

// Draws a faction office's contract rows (built by contracts_build) under
// `title` and a line about who they are, with `selected` highlighted.
void draw_mission_board(SDL_Renderer* renderer, TTF_Font* font,
                        const char* title, const char* blurb, int selected);

// A plain titled list in the station panel style, for the smaller screens
// (travel, conversation). `intro` lines are plain text above the choices.
// `selected` -1 shows no cursor; `footer` may be NULL.
#define UI_LIST_MAX 16
void draw_list_screen(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                      const char* const intro[], int intro_count,
                      const char* const lines[], int count, int selected,
                      const char* footer);

// The same with an icon beside each choice; `icons` runs parallel to `lines`.
/* The same as a dialogue box: centred at the foot of the screen, leaving the
   middle (whoever is talking) clear. */
// `mission` (may be NULL) runs parallel to `lines`: those about a mission or
// contract are drawn in gold.
void draw_dialog_screen(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                        const char* const intro[], int intro_count,
                        const char* const lines[], const unsigned char mission[],
                        int count, int selected);
/* For the next list drawn only: a coloured column at the right of each row
   (a gain in green, a loss in red). Runs parallel to the list's lines; an
   empty string leaves that row's blank. */
void ui_list_tails(const char* const tails[], const SDL_Color colors[]);
// The screen y of the last dialogue box's top edge.
int ui_dialog_top(void);
void draw_list_screen_icons(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                            const char* const intro[], int intro_count,
                            const char* const lines[], const Icon icons[], int count,
                            int selected, const char* footer);

// Draws a centred pause menu over the frozen scene. `icons` may be NULL.
/* A screen of two columns side by side, each scrolled on its own: the
   journal's tasks and diary. A row's style says how it reads. */
enum { UI_ROW_NORMAL, UI_ROW_DIM, UI_ROW_HEAD, UI_ROW_TODO, UI_ROW_DONE, UI_ROW_FAILED };
typedef struct {
    const char* text;
    Icon        icon;     // ICON_NONE for none (a TODO row draws an empty box)
    unsigned char style;  // UI_ROW_*
    unsigned char indent; // steps in from the column's edge
    unsigned char more;   // the rest of the row above, wrapped: no icon or box of its own
} UiRow;
// Rows each column shows at once.
int  ui_columns_visible(TTF_Font* font);
void draw_columns_screen(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                         const char* left_title, const UiRow* left, int left_count, int left_first,
                         const char* right_title, const UiRow* right, int right_count, int right_first,
                         int focus, const char* footer);
// A column's width in pixels (0 left, 1 right), for wrapping text to it.
int ui_columns_width(int column);
/* One page of several, with tabs along the top (the journal): left and
   right switch, and a click on a tab goes to it. */
void draw_tabbed_screen(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                        const char* const tabs[], int tab_count, int tab,
                        const UiRow* rows, int count, int first, const char* footer);
int  ui_page_width(void);
int  ui_page_visible(TTF_Font* font);
/* An open book (the journal): bookmarks for its tabs along the top, two
   pages, the rows running from the left page on to the right. `spread`:
   which pair of pages, from 0. */
void draw_book_screen(SDL_Renderer* renderer, TTF_Font* font,
                      const char* const tabs[], int tab_count, int tab,
                      const UiRow* rows, int count, int spread, const char* footer);
int  ui_book_page_width(void);
int  ui_book_pages(void);   // pages open at once: two, or one in a narrow view
int  ui_book_page_lines(TTF_Font* font);
/* A notepad, one sheet (the journal's to-do list): bookmarks for the tabs,
   a heading, ruled lines, `page` the sheet's worth of rows shown. */
void draw_notepad_screen(SDL_Renderer* renderer, TTF_Font* font, const char* heading,
                         const char* const tabs[], int tab_count, int tab,
                         const UiRow* rows, int count, int page, const char* footer);
int  ui_notepad_width(void);
int  ui_notepad_lines(TTF_Font* font);
// How wide a line of text is in `font`, in pixels.
int ui_text_width(TTF_Font* font, const char* text);
/* A distance out in space, for a label: metres under a kilometre ("850m"),
   kilometres from there ("17.4km", past a hundred "240km"). The text is
   good until the eighth call after. */
const char* ui_distance(float metres);

void draw_pause_menu(SDL_Renderer* renderer, TTF_Font* font,
                     const char* const options[], const Icon icons[], int count, int selected);

#endif // UI_H
