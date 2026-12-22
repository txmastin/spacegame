#include "appearance.h"

#define HAT_PERCENT 30   // how many people wear something on their head

static unsigned mix(unsigned h) {
    h ^= h >> 16; h *= 0x7FEB352Du;
    h ^= h >> 15; h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

int look_is_human(Look look) {
    return look != LOOK_ALIEN_BLUE && look != LOOK_ALIEN_GREEN && look != LOOK_ANDROID;
}

Appearance appearance_plain(Look look) {
    Appearance a = { (unsigned char)look, (unsigned char)look, 0, 0, 0, 0 };
    return a;
}

// A hue turn: none a third of the time, so the pack's own colours still show.
static unsigned char some_hue(unsigned h) {
    if (h % 3 == 0) return 0;
    unsigned char t = (unsigned char)(h >> 8);
    return t ? t : 1;
}

Appearance appearance_random_in(unsigned seed, Look body) {
    unsigned h = mix(seed * 0x9E3779B1u + 0x632BE5ABu);
    Appearance a;
    a.flags = 0;
    a.body = (unsigned char)body;
    if (look_is_human(body)) {
        /* Any human head on any human body. Most of the pack's heads wear
           something (a cap, a helmet, a headset...), and with only a handful
           of each a crowd looks like it shares one hat, so most people go
           bareheaded and only some wear one. */
        // The white-haired, bearded captain takes no dye, so shows up half as often.
        static const Look bare[] = {
            LOOK_BOTANIST, LOOK_CADET, LOOK_MEDIC, LOOK_SCIENTIST,
            LOOK_BOTANIST, LOOK_CADET, LOOK_MEDIC, LOOK_SCIENTIST, LOOK_CAPTAIN,
        };
        static const Look hatted[] = {
            LOOK_PILOT, LOOK_ADMIRAL, LOOK_COOK, LOOK_ENGINEER, LOOK_MECHANIC,
            LOOK_SECURITY, LOOK_SPACEWALKER,
        };
        if (h % 100 < HAT_PERCENT)
            a.head = (unsigned char)hatted[(h >> 8) % (sizeof(hatted) / sizeof(hatted[0]))];
        else
            a.head = (unsigned char)bare[(h >> 8) % (sizeof(bare) / sizeof(bare[0]))];
        h = mix(h);
        a.skin = (unsigned char)(1 + h % SKIN_TONES);
        h = mix(h);
        a.hair_hue = some_hue(h);
    } else {
        // Aliens and androids stay whole: their heads only fit their own bodies.
        a.head = (unsigned char)body;
        a.skin = 0;
        h = mix(h);
        a.hair_hue = 0;
    }
    h = mix(h);
    a.outfit_hue = some_hue(h);
    return a;
}

Appearance appearance_random(unsigned seed) {
    unsigned h = mix(seed ^ 0xA511E9B3u);
    // One in ten is an alien or an android.
    if (h % 10 == 0) {
        static const Look other[] = { LOOK_ALIEN_BLUE, LOOK_ALIEN_GREEN, LOOK_ANDROID };
        return appearance_random_in(seed, other[(h >> 8) % 3]);
    }
    static const Look bodies[] = {
        LOOK_PILOT, LOOK_ADMIRAL, LOOK_BOTANIST, LOOK_CADET, LOOK_CAPTAIN, LOOK_COOK,
        LOOK_ENGINEER, LOOK_MECHANIC, LOOK_MEDIC, LOOK_SCIENTIST, LOOK_SECURITY,
        LOOK_SPACEWALKER,
    };
    return appearance_random_in(seed, bodies[(h >> 8) % (sizeof(bodies) / sizeof(bodies[0]))]);
}
