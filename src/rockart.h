#ifndef ROCKART_H
#define ROCKART_H

#include "ore.h"
#include "ship.h"   /* SpriteSheet */

/* Asteroid art, sorted by what the rock is made of. The Pixel set is a grid of
   shapes in a range of mineral tints, so each ore gets the tint nearest its own
   colour and several shapes to spawn from -- no two rocks in a belt look quite
   alike, but a belt of iron reads as iron at a glance.

   Every sprite is a single 700px frame; the drawing code scales it down to the
   rock's radius, so the file size is a detail and not a size on screen. */

// Shapes available for `ore`; always at least one.
int rock_variant_count(OreType ore);

// One of them. The sheet is a still, so `frames` is 1.
const SpriteSheet* rock_art(OreType ore, int variant);

// The share of the frame the rock itself covers, used to size it to a radius.
// It differs a lot from file to file (about a third to four fifths), so it is
// measured from each image the first time it is asked for, and the drawn rock
// matches the circle it collides as. This is only the fallback for an image
// that cannot be read.
#define ROCK_INK_FRACTION 0.42f

// How much of `art`'s frame is rock: the mean of the opaque area's width and
// height over the frame width. Cached after the first call.
float rock_ink_fraction(const SpriteSheet* art);

#endif // ROCKART_H
