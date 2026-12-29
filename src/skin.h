#ifndef SKIN_H
#define SKIN_H

#include <SDL.h>
#include "icons.h"

/* The look of the UI: hologram panels, buttons, bars and icons (the Wenrexa
   packs, copied into assets/ui). Loaded on first use. Missing art is not an
   error: every call falls back to the plain boxes the game drew before. */

// The UI's blue-white, for titles and anything chosen (it was the hologram teal).
#define SKIN_ACCENT ((SDL_Color){ 220, 232, 255, 255 })

typedef enum {
    SKIN_CARD,    // an opaque glass card, for screens and menus
    SKIN_FRAME    // a glowing outline over a see-through fill, for the HUD
} SkinPanel;

// `alpha` fades the whole panel, 255 for solid.
void skin_panel(SDL_Renderer* r, SDL_Rect rect, SkinPanel kind, Uint8 alpha);

// The lit bar behind a chosen row of a list.
void skin_row(SDL_Renderer* r, SDL_Rect rect);

typedef enum { SKIN_BUTTON_NORMAL, SKIN_BUTTON_ON, SKIN_BUTTON_OFF } SkinButton;
void skin_button(SDL_Renderer* r, SDL_Rect rect, SkinButton state);
// The bright edge round a chosen row or button, for one drawn some other way.
void skin_chosen_edge(SDL_Renderer* r, SDL_Rect rect);

// A meter, `fill` 0..1 of it lit in `color`.
void skin_bar(SDL_Renderer* r, SDL_Rect rect, float fill, SDL_Color color);

// `size` pixels square with its top-left at (x, y), tinted `color`.
void skin_icon(SDL_Renderer* r, Icon icon, int x, int y, int size, SDL_Color color);

void skin_shutdown(void);

#endif // SKIN_H
