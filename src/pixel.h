#ifndef PIXEL_H
#define PIXEL_H

/* How many screen pixels one art pixel covers. Whole numbers keep pixel art
   crisp. Change one here and everything in that mode follows, hit boxes
   included.

   Space: hulls, enemy ships, shots and beams. (Asteroids are painted art
   fitted to their radius, so they do not use it.) */
#define PIXEL_SCALE 2

/* On foot the camera sits closer: tiles and people are drawn twice as large
   as ships, so the stations read as places you walk rather than a map. */
#define STATION_PIXEL_SCALE 4

#endif // PIXEL_H
