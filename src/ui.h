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
void draw_list_screen_icons(SDL_Renderer* renderer, TTF_Font* font, const char* title,
                            const char* const intro[], int intro_count,
                            const char* const lines[], const Icon icons[], int count,
                            int selected, const char* footer);

// Draws a centred pause menu over the frozen scene. `icons` may be NULL.
void draw_pause_menu(SDL_Renderer* renderer, TTF_Font* font,
                     const char* const options[], const Icon icons[], int count, int selected);

#endif // UI_H
