#ifndef VIEW_H
#define VIEW_H

#include <SDL2/SDL.h>

/* Split screen: each player's view is drawn on its own, then put on the
   window in its place.

   While a view is being drawn, VIEW_WIDTH and VIEW_HEIGHT (camera.h) are its
   size, and "the screen" is view_target(): everything lays itself out and
   draws as if that view were the whole window. With one view covering the
   window nothing changes: the target is the window itself, as it always was. */

// Starts drawing view `slot` (0 or 1), which goes on the window at `area`.
// `pointer`: the mouse belongs to this view, so its menus take clicks.
void view_begin(SDL_Renderer* r, int slot, SDL_Rect area, int pointer);
// Puts the view on the window and goes back to drawing the whole window.
void view_end(SDL_Renderer* r);

// What the view draws into: its own canvas when split, otherwise the whole
// frame (see view_set_base). Code that draws somewhere else for a while comes
// back here, not to NULL.
SDL_Texture* view_target(void);
// Whether the view being drawn takes the mouse (1 when not split).
int view_takes_pointer(void);
// The view being drawn: its slot, and where it goes on the window.
int view_slot(void);
SDL_Rect view_area(void);

/* The frame the views are put on: NULL for the window (the default), or a
   texture standing in for it -- the retro filter's, which then filters the
   whole frame once, each view's part in its own look. */
void view_set_base(SDL_Texture* frame);
/* What stands for the window itself: the picture display.h scales onto it.
   Drawing "to the screen" goes here, never to NULL. */
void view_set_screen(SDL_Texture* screen);
SDL_Texture* view_screen(void);
// At the start of a frame, before any view: forgets the last frame's views.
void view_frame_begin(void);
// Where view `slot` went this frame; 0 if it was not drawn.
int view_frame_area(int slot, SDL_Rect* area);

/* Outside drawing, VIEW_WIDTH and VIEW_HEIGHT are the window's. A player's
   update is run at the size of their own view instead, so a screen that lays
   out narrow in a narrow view moves its cursor the same way. Set it before,
   and back to the window's (view_window_size) after. */
void view_set_size(int w, int h);
void view_window_size(void);

/* The two players together on one view: the world drawn once across the
   window (slot 0), then each player's own bars and menus straight onto the
   frame over their half, `area`, as if it were all of it. view_end ends it. */
void view_begin_over(SDL_Renderer* r, int slot, SDL_Rect area, int pointer);
// Set by main while the two share a view, for the mouse's aim (station_mode.c).
void view_set_merged(int on);
int  view_merged(void);

void view_shutdown(void);

#endif // VIEW_H
