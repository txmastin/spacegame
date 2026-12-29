#include "tap.h"
#include "view.h"

#define TAP_MAX 64

typedef struct {
    SDL_Rect rect[TAP_MAX];
    int      index[TAP_MAX];
    int      count;
    int      selected, columns, first_selects;
    TapNav   nav;
    int      open;   // a group was begun this frame
} TapFrame;

static TapFrame building, shown;

void tap_group(int selected, TapNav nav, int columns, int first_selects) {
    // In split screen only the view with the mouse (view.h) is pointed at.
    if (!view_takes_pointer()) return;
    // A later group is drawn over an earlier one: it alone takes presses.
    building.count = 0;
    building.selected = selected;
    building.nav = nav;
    building.columns = columns < 1 ? 1 : columns;
    building.first_selects = first_selects;
    building.open = 1;
}

void tap_item(SDL_Rect rect, int index) {
    if (!view_takes_pointer() || !building.open || building.count >= TAP_MAX) return;
    building.rect[building.count] = rect;
    building.index[building.count] = index;
    building.count++;
}

void tap_frame_end(void) {
    shown = building;
    building.count = 0;
    building.open = 0;
}

int tap_find(int x, int y) {
    SDL_Point p = { x, y };
    for (int i = 0; i < shown.count; i++)
        if (SDL_PointInRect(&p, &shown.rect[i])) return shown.index[i];
    return -1;
}

int    tap_selected(void)      { return shown.open ? shown.selected : -1; }
TapNav tap_nav(void)           { return shown.nav; }
int    tap_columns(void)       { return shown.columns; }
int    tap_first_selects(void) { return shown.first_selects; }
