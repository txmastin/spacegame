#ifndef RETRO_H
#define RETRO_H

#include <SDL.h>
#include <SDL_ttf.h>

/* TRYING OUT: every frame through a retro filter -- a small palette, ordered
   dithering, a bloom round bright lights, and scan lines, on a grid of 3 x 3
   screen pixels. The frame is drawn at full size as ever, averaged down to the
   grid, filtered there a pixel at a time, and blown up again with hard edges.
   Text is kept out of it: held back as it is drawn, and drawn sharp over the
   filtered frame at the end. F7 turns it on and off, anywhere in the game.

   Around a frame's drawing: begin, draw as usual, end. begin returns 0 when
   the filter is off. */
int  retro_begin(SDL_Renderer* r);
void retro_end(SDL_Renderer* r, TTF_Font* font);
void retro_set(int on);   // for tests
int  retro_on(void);      // whether the filter is on: space lights itself up for it

/* For ui.c's draw_text: 1 if the line has been held back, to be drawn over
   the filtered frame; 0 to draw it now as usual. */
int  retro_hold_text(SDL_Renderer* r, TTF_Font* font, const char* text, int x, int y,
                     SDL_Color color, int strike);
/* Called just after a veil over the whole screen (a dim behind a menu, a fade
   to black) in the renderer's current draw colour: text held back so far was
   under it, and is darkened to match. */
void retro_veil(SDL_Renderer* r);

/* What this frame shows, for how the filter lights it: a station deck by
   day (its whites and glow held down) or by night (its lights glowing a
   little more), or none of it at all (on foot by day: the frame as drawn).
   Anything else -- space, a menu -- needs no call; each frame starts as
   RETRO_PLAIN. */
typedef enum { RETRO_PLAIN, RETRO_DECK_DAY, RETRO_DECK_NIGHT, RETRO_NONE } RetroScene;
void retro_scene(RetroScene scene);
// The filter's texture: scan lines (0..1), blue-noise dither or Bayer, its strength.
void retro_style(float scan, int blue, int amp);

#endif // RETRO_H
