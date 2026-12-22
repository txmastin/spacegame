#ifndef STORY_H
#define STORY_H

/* Written quests: particular people, with their own lines, and a story that
   moves on as you talk to them and do what they ask. The design notes are
   in missions/; this is them made playable.

   So far one: Regretful Merchant (missions/misc/Vector Crane.md). Vector
   Crane keeps the Outfitter in Foundry Row and wants back an antique power
   system he sold; a Ship Rat by the Old Spire tram knows where it went;
   Hazel Vance, at the Lantern Deck Outfitter, wants Meridian's trash cans
   gone through before she'll part with it; Estelle Pirate turns up for it.

   No graphics here: talk.c asks for lines, the station for trash cans, the
   journal for the tasks. All of it is saved, in world.story. */

typedef enum {
    CAST_VECTOR,     // Vector Crane, Outfitter, Foundry Row
    CAST_HAZEL,      // Hazel Vance, Outfitter, Lantern Deck
    CAST_SHIP_RAT,   // by the Old Spire tram stop, in a yellow vest
    CAST_ESTELLE,    // Estelle Pirate, of Drift End, Halcyon
    CAST_COUNT
} Cast;

typedef struct {
    short         cast[CAST_COUNT];   // who plays them (people index), -1 if nobody
    unsigned char rm;                 // Regretful Merchant: how far along
    unsigned char rm_rat;             // the Ship Rat's part of it
    unsigned char rm_hazel;           // Hazel's
    unsigned char rm_found;           // a bit per Meridian district whose trash has given up its antique
    unsigned char rm_asked;           // Vector has told you about the yellow vest
    unsigned char scene;              // a beat of a scene playing out, 0 if none
    unsigned char rat_leaving;        // (no longer used)
    unsigned char rat_foe;            // the Ship Rat's fighting self: foe index + 1, 0 if not fighting
    unsigned char spare[6];
} StoryRecord;

/* Picks the cast from the people just made, and gives them their names and
   places. After people_generate, for a new game. */
void story_init(void);

// Whether someone has a part in a story (they don't wander off as passengers).
int story_is_cast(int person);

/* ---- talking ---- */

#define STORY_MAX_OPTIONS 3

typedef struct {
    char text[480];
    char speaker[32];   // someone else speaking in their place, or empty
    int  narration;     // not words at all: what happens
    int  mood_them;     // how they take it (a Mood, emote.h), MOOD_NONE for no show
    int  mood_you;      // and you
    int  other;         // someone else on the deck reacting (people index), -1 if nobody
    int  mood_other;    // how
    int  late;          // their mood waits till the words are out (a sigh at the end)
    char notice[96];    // a line for the screen's notice (money changing hands), or empty
} StoryReply;

// How they open, in place of their usual greeting; NULL for the usual.
// `mood` set to how they look saying it (emote.h).
const char* story_greeting(int person, int* mood);
// Lines of yours for them just now, top of the list. Returns how many; ids
// are for story_choose.
int story_options(int person, int ids[], const char* text[], int max);
// While set, only the story's lines show for them (a scene, or they've
// stopped talking to you), and none of the usual questions.
int story_only(int person);
// Whether their story has its own "What is this place?".
int story_hides_place(int person);
// Says your line. Returns 0 if that ends the conversation.
int story_choose(int person, int id, StoryReply* out);
// What they say as you go, or NULL.
const char* story_parting(int person);

/* What to mark over their head: -1 nothing, 0 '!' (something new from
   them), 1 '?' (they're the next step). */
int story_marker(int person);

/* ---- the rest ---- */

/* Facing a trash can in `district` of `station`: what's in it, into `msg`.
   Returns 1 if that moved a story on. */
int story_search_bin(int station, int district, char* msg, int size);

// Set when the story moves on (for a save); reading it clears it.
int story_take_changed(void);

/* For the journal: the stories under way, each a title and steps to tick;
   and the finished ones. */
#define STORY_STEPS_MAX  5
#define STORY_STEP_TEXT  200
int  story_active_count(void);
void story_active_title(int i, char* out, int size);
int  story_active_steps(int i, char steps[][STORY_STEP_TEXT], int done[], int max);
int  story_finished(const char* titles[], int max);

// What you carry for a story, for the inventory: lines "thing / for whom".
int story_carrying(char what[][40], char whom[][32], int max);

/* ---- looks, shelves, days ---- */

#include "appearance.h"

// Dresses the cast as they should look (a yellow vest, silver hair); 0 for
// anyone else, `look` untouched.
int story_look(int person, Appearance* look);

/* Something on a counter's shelf for a story: the antique power system on
   Hazel's. Returns 1 and fills `label` and `price` if there is. */
int story_shelf(int station, int building, char* label, int size, int* price);
/* Trying to buy it: who answers (returned, a people index) and what they
   say, for the conversation that opens. */
int story_shelf_pick(int station, int building, StoryReply* out);

// Once a day: visitors go home, and extras who are done with are gone.
void story_daily(void);
// Every frame on a station: a scene's walking, timed.
void story_tick(float dt);

/* A scene playing out: while someone walks, there are no words, and the
   dialogue box stands aside. Once they're there, the next beat's words. */
int story_scene_walking(void);
int story_scene_next(StoryReply* out);   // 0 until the walk is done

/* Squaring up: a conversation that ended in a fight (read once). The
   station begins it (story_fight_begin puts their fighting self on the
   deck) and says how it went; a winner gets told what they wanted, by the
   person returned (-1: nobody talks). */
int story_take_fight(void);
int story_fight_begin(void);
int story_fight_over(int won, StoryReply* out);
// How a story's opponent looks in a fight; 0 for an ordinary foe.
int story_foe_look(int foe, Appearance* look);

#endif // STORY_H
