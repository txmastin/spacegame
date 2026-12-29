#ifndef COCKPIT_H
#define COCKPIT_H

#include <SDL2/SDL.h>
#include <SDL_ttf.h>
#include "view3d.h"

/* The cockpit round the view out of it (camera.h's cockpit camera): the
   canopy frame, the dashboard built from the ship-interior consoles, two
   hologram readouts (hull, shields and speed; guns and hold), a radar scope
   between them, and the gunsight where your shots cross the field ahead. */
#define COCKPIT_DASH_TOP 774   // the highest point of the dashboard on screen

void cockpit_draw(SDL_Renderer* renderer, TTF_Font* font, const View3dScene* scene);
void cockpit_shutdown(void);

#endif // COCKPIT_H
