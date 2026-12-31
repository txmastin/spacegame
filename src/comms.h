#ifndef COMMS_H
#define COMMS_H

#include <SDL.h>
#include <SDL_ttf.h>

/* The comms panel, top left of the canopy in flight: everything said to you
   out there -- the ship's own warnings, a port's docking control, what the
   scanner turns up -- as a short log, newest at the bottom, each line fading
   in time. Each player's own. */

void comms_say(const char* text, SDL_Color color);
void comms_clear(void);
void comms_draw(SDL_Renderer* r);

#endif // COMMS_H
