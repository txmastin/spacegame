#ifndef HOME_VIEW_H
#define HOME_VIEW_H

#include <SDL.h>
#include <SDL_ttf.h>

#include "input.h"

/* The screens of a home (home.h): its chest, buying it, and its bed.
   The station mode opens one and hands it input until it says it's done. */

typedef enum { HOME_VIEW_CHEST, HOME_VIEW_BUY, HOME_VIEW_BED } HomeViewKind;

// What came of a frame.
typedef enum {
    HOME_ACT_NONE,      // still open
    HOME_ACT_CLOSE,     // closed, nothing to keep
    HOME_ACT_CHANGED,   // still open; something moved, save it
    HOME_ACT_BOUGHT,    // closed: the home is yours now
    HOME_ACT_SLEEP      // closed: sleep until morning
} HomeAct;

void        home_view_open(HomeViewKind kind, int home);
HomeAct     home_view_update(const InputState* input);
void        home_view_draw(SDL_Renderer* r, TTF_Font* font);
const char* home_view_message(void);   // once, then NULL

/* The decorator: opened from a home's catalog. It stops the game and takes
   the mouse: move, mirror and sell what is in the home, and buy what the
   catalog has today. Only the home itself can be changed, and nothing can
   go where you stand, at (player_x, player_y). */
void home_deco_open(int home, int player_x, int player_y);
// The same over your own ship's inside, docked and aboard her (station_mode: the hangar's Customize).
void home_deco_open_ship(int player_x, int player_y);
int  home_deco_is_open(void);
void home_deco_handle_event(const SDL_Event* e);   // every event while in a station
/* 1 while it is open; 2 once, on the frame it closed (the home is kept in
   the world by then: save, and let that frame's keys go); else 0. */
int  home_deco_update(void);
void home_deco_draw(SDL_Renderer* r, TTF_Font* font);

#endif // HOME_VIEW_H
