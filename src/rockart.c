#include "rockart.h"

#define PIXEL "assets/Pixel"
#define ROCK(file) { PIXEL "/" file, 700, 700, 1, 0 }

/* Chosen by eye and by measuring each file's accent colour: the speckle through
   the rock is the mineral in it, so silica is the dull grey stone, iron the
   rust-flecked, lead the blue-grey, and so on up to platinum. Only the shapes
   whose debris sits tight to the body are used -- some frames in the set throw
   a wide halo of chips that would not read as one asteroid. */

static const SpriteSheet SILICA[] = {      /* plain stone, barely any vein */
    ROCK("A1__00003.png"), ROCK("A2__00003.png"), ROCK("A3__00003.png"),
    ROCK("A4__00003.png"), ROCK("A6__00003.png"), ROCK("A7__00003.png"),
    ROCK("A8__00003.png"),
};
static const SpriteSheet IRON[] = {        /* rust: red, so it never reads as gold */
    ROCK("A1__00006.png"), ROCK("A2__00002.png"),
    ROCK("A6__00010.png"), ROCK("A6__00011.png"),
};
static const SpriteSheet LEAD[] = {        /* blue-grey */
    ROCK("A1__00010.png"), ROCK("A1__00011.png"), ROCK("A2__00001.png"),
    ROCK("A6__00000.png"), ROCK("A7__00004.png"), ROCK("A7__00005.png"),
    ROCK("A8__00002.png"), ROCK("A8__00006.png"),
};
static const SpriteSheet SILVER[] = {      /* bright and cool */
    ROCK("A1__00001.png"), ROCK("A3__00000.png"), ROCK("A4__00000.png"),
    ROCK("A6__00004.png"), ROCK("A6__00005.png"), ROCK("A7__00006.png"),
};
static const SpriteSheet GOLD[] = {
    ROCK("A2__00006.png"), ROCK("A4__00002.png"), ROCK("A7__00010.png"),
    ROCK("A7__00011.png"),
};
static const SpriteSheet PLATINUM[] = {    /* the rarest, and the strangest */
    ROCK("A1__00002.png"), ROCK("A3__00010.png"), ROCK("A3__00011.png"),
    ROCK("A4__00010.png"), ROCK("A4__00011.png"),
};

typedef struct {
    const SpriteSheet* shapes;
    int count;
} RockSet;

#define SET(a) { a, (int)(sizeof(a) / sizeof(a[0])) }

static const RockSet ROCKS[ORE_COUNT] = {
    SET(SILICA), SET(IRON), SET(LEAD), SET(SILVER), SET(GOLD), SET(PLATINUM),
};

static const RockSet* set_for(OreType ore) {
    if (ore < 0 || ore >= ORE_COUNT) return &ROCKS[0];
    return &ROCKS[ore];
}

int rock_variant_count(OreType ore) {
    return set_for(ore)->count;
}

const SpriteSheet* rock_art(OreType ore, int variant) {
    const RockSet* set = set_for(ore);
    if (set->count <= 0) return &ROCKS[0].shapes[0];
    if (variant < 0) variant = 0;
    return &set->shapes[variant % set->count];
}
