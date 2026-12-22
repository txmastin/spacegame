#ifndef EMOTE_H
#define EMOTE_H

/* A moment's reaction from someone on the deck, in a conversation: a hop
   for joy, a huff, a shake of the head. Each with a little sound. Nothing
   saved; the moods themselves need no SDL, so world code can name them. */

typedef enum {
    MOOD_NONE,
    MOOD_GOOD,      // bounces up and down, twice
    MOOD_NEUTRAL,   // one huff: squashes down, puffs up
    MOOD_BAD,       // shakes side to side, twice
    MOOD_COUNT
} Mood;

#define EMOTE_YOU (-1)   // `who` for the player; anyone else by people index

// Starts `who` reacting, `delay_ms` from now (its sound with it).
void emote_play(int who, Mood mood, int delay_ms);

/* How `who` is posed just now, in screen pixels: moved by (dx, dy), and
   drawn wider by dw and taller by dh, feet kept where they are. Returns 0
   (all zero) when they aren't reacting. */
int emote_pose(int who, int* dx, int* dy, int* dw, int* dh);

#endif // EMOTE_H
