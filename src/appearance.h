#ifndef APPEARANCE_H
#define APPEARANCE_H

/* How someone looks, as plain data so it can sit in the saved world. People
   are put together from the Starship Interiors crew (16 x 32 sprites that all
   share one template): one design's head on another's body, the skin moved
   along the pack's skin-tone ramp, and the hair and outfit colours turned
   round the colour wheel. Nothing here needs SDL. */

typedef enum {
    LOOK_PILOT,
    LOOK_ADMIRAL, LOOK_ALIEN_BLUE, LOOK_ALIEN_GREEN, LOOK_ANDROID, LOOK_BOTANIST,
    LOOK_CADET, LOOK_CAPTAIN, LOOK_COOK, LOOK_ENGINEER, LOOK_MECHANIC, LOOK_MEDIC,
    LOOK_SCIENTIST, LOOK_SECURITY, LOOK_SPACEWALKER,
    LOOK_COUNT
} Look;

#define SKIN_TONES 4   // 1 (lightest) .. SKIN_TONES; 0 keeps the design's own

typedef struct {
    unsigned char head, body;    // Looks
    unsigned char skin;          // 0, or 1 .. SKIN_TONES
    unsigned char hair_hue;      // turn round the wheel, 256ths; 0 for none
    unsigned char outfit_hue;
    unsigned char flags;         // APPEAR_*
} Appearance;

#define APPEAR_SILVER_HAIR 1     // the hair gone white with age

// Exactly one of the pack's crew, uncoloured.
Appearance appearance_plain(Look look);

// Someone new, drawn from `seed`: the same seed always gives the same person.
Appearance appearance_random(unsigned seed);

// The same, but keeping a given body (a uniform that goes with a job).
Appearance appearance_random_in(unsigned seed, Look body);

// Whether a design has a human face (skin to tone, a head to swap).
int look_is_human(Look look);

#endif // APPEARANCE_H
