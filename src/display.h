#ifndef DISPLAY_H
#define DISPLAY_H

#include <SDL2/SDL.h>

/* The window, and how the game's picture goes on it.

   The game always draws one picture SCREEN_WIDTH x SCREEN_HEIGHT (camera.h),
   into a texture standing in for the screen (view.h's frame). display_present
   scales it onto the window whatever size that is, with black bars where its
   shape differs, and the mouse is read back in the picture's own coordinates.

   How the window is -- windowed at a size, fullscreen at a resolution, or
   borderless over the whole desktop -- is a setting, kept in settings.txt
   beside the saves and changed from the settings screen (settings_menu.h). */

typedef enum { DISPLAY_WINDOWED, DISPLAY_FULLSCREEN, DISPLAY_BORDERLESS, DISPLAY_MODE_COUNT } DisplayMode;

// After the window and renderer are made: reads settings.txt and puts the window that way.
void display_init(SDL_Window* window, SDL_Renderer* renderer);
// Shows the frame drawn, scaled onto the window, and starts the next one.
void display_present(SDL_Renderer* renderer);
// Mouse and touch positions in an event, from the window's to the picture's.
void display_fix_event(SDL_Event* e);
// SDL_GetMouseState, in the picture's coordinates.
Uint32 display_mouse_state(int* x, int* y);

DisplayMode display_mode(void);
void        display_set_mode(DisplayMode mode);
const char* display_mode_name(DisplayMode mode);

/* The sizes to choose from in the mode it is in now: window sizes that fit
   the desktop, or the display's own fullscreen resolutions. Borderless has
   the one, the desktop's. */
int  display_size_count(void);
void display_size_at(int i, int* w, int* h);
int  display_size_index(void);          // the one in use, or -1
void display_set_size_index(int i);
// What it is now, as "1920 x 1080".
void display_size_text(char* out, size_t size);

#endif // DISPLAY_H
