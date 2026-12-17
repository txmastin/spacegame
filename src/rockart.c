#include "rockart.h"

#include <SDL2/SDL.h>
#include <SDL_image.h>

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

/* ---- measuring the rock in each frame ---- */

#define INK_CACHE_MAX 64
#define INK_ALPHA_MIN 40   // fainter than this is dust, not rock

static struct { const char* path; float fraction; } ink_cache[INK_CACHE_MAX];
static int ink_count = 0;

static float measure_ink(const SpriteSheet* art) {
    SDL_Surface* loaded = IMG_Load(art->path);
    if (!loaded) return ROCK_INK_FRACTION;
    SDL_Surface* rgba = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(loaded);
    if (!rgba) return ROCK_INK_FRACTION;

    int x0 = rgba->w, y0 = rgba->h, x1 = -1, y1 = -1;
    SDL_LockSurface(rgba);
    for (int y = 0; y < rgba->h; y++) {
        const Uint8* row = (const Uint8*)rgba->pixels + y * rgba->pitch;
        for (int x = 0; x < rgba->w; x++) {
            if (row[x * 4 + 3] <= INK_ALPHA_MIN) continue;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    SDL_UnlockSurface(rgba);

    int frame = art->frame_w > 0 ? art->frame_w : rgba->w;
    SDL_FreeSurface(rgba);
    if (x1 < 0 || frame <= 0) return ROCK_INK_FRACTION;

    float across = ((x1 - x0 + 1) + (y1 - y0 + 1)) / 2.0f;
    return across / (float)frame;
}

float rock_ink_fraction(const SpriteSheet* art) {
    if (!art || !art->path) return ROCK_INK_FRACTION;
    for (int i = 0; i < ink_count; i++)
        if (ink_cache[i].path == art->path) return ink_cache[i].fraction;

    float fraction = measure_ink(art);
    if (ink_count < INK_CACHE_MAX) {
        ink_cache[ink_count].path = art->path;
        ink_cache[ink_count].fraction = fraction;
        ink_count++;
    }
    return fraction;
}
