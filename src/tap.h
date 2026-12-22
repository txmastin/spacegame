#ifndef TAP_H
#define TAP_H

#include <SDL.h>

/* Pointing at menus: a click, or a tap on a touch screen, picks a row or a
   button directly.

   Whatever draws a menu says where its items landed (tap_group, then
   tap_item for each). A press on one of them is then turned into ordinary
   menu input, a step a frame: up/down or left/right until the screen's own
   cursor sits on the item, then confirm. So every screen keeps its own
   rules (rows it skips, what confirm does) and needs no code of its own to
   be pointed at. The group drawn last in a frame is the one on top; only
   it takes presses. A plain mouse moving over items just moves the cursor. */

typedef enum {
    TAP_LIST,   // one column: up/down
    TAP_ROW,    // one row: left/right
    TAP_GRID,   // `columns` wide: left/right, then up/down
    TAP_FREE    // laid out anyhow: the cursor jumps (InputState.menu_jump)
} TapNav;

// A menu being drawn, with its cursor on `selected`. With `first_selects`,
// a press on another item only moves the cursor there; a second confirms.
void tap_group(int selected, TapNav nav, int columns, int first_selects);
void tap_item(SDL_Rect rect, int index);

// After the frame is shown: what was drawn becomes what presses land on.
void tap_frame_end(void);

/* For input: the item at a point in the top group (-1 if none), and that
   group's cursor, way of stepping and width. */
int    tap_find(int x, int y);
int    tap_selected(void);
TapNav tap_nav(void);
int    tap_columns(void);
int    tap_first_selects(void);

#endif // TAP_H
