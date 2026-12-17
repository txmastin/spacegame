#ifndef ARTIFACT_H
#define ARTIFACT_H

/* Artifacts: a fixed set of notable things, chosen by hand, never created or
   destroyed. Each remembers everyone who has held it.

   Once a day each has a small chance to change hands. The odds depend only on
   who holds it now (a Markov chain): a shopkeeper might sell it to a
   traveler, thieves might take it and fence it on another station, a fence
   might sell it to pirates. Every kind of holder has a way to lose one, so
   they never pile up in one place. Things only move to a neighbouring
   district, or to another station aboard a ship. What you carry stays put.

   No graphics here. */

#define ARTIFACT_COUNT    40
#define ARTIFACT_HISTORY  12
#define SHELF_DAYS         3   // a sold piece stays on the shelf at least this long

typedef enum {
    HOLD_NOBODY,
    HOLD_PERSON,    // id: person
    HOLD_SHOP,      // station, id: building
    HOLD_FENCE,     // id: district with a black market den
    HOLD_PIRATES,   // station: the crews working the lanes near it
    HOLD_PLAYER
} HolderKind;

typedef struct {
    unsigned char kind;    // HolderKind
    signed char   station;
    short         id;
    int           day;     // when they got it
} Holder;

typedef struct {
    Holder         holder;
    unsigned char  locked;          // a quest is holding it in place
    unsigned char  history_count;   // entries in history, oldest first
    unsigned short owners;          // everyone who has ever held it
    Holder         history[ARTIFACT_HISTORY];   // earlier holders
} ArtifactState;

typedef enum {
    ART_WEAPON, ART_ARMOR, ART_RELIC, ART_TOOL, ART_JEWEL, ART_RECORD, ART_SHIP_PART
} ArtifactKind;

typedef struct {
    const char*  name;
    ArtifactKind kind;
    int          value;        // what a shop asks for it
    const char*  about;        // a line anyone holding it would say
} ArtifactDef;

const ArtifactDef* artifact_def(int a);
const char*        artifact_kind_name(ArtifactKind kind);

// Hands every artifact to a first holder. Needs people_generate() first.
void artifact_init(void);

// One day of artifacts changing hands. May start rumors.
void artifact_step(int today);

const ArtifactState* artifact_state(int a);

// "Vale Ordonez", "the Ore Trader in Exchange", "a fence in Far Reach", ...
void artifact_holder_name(const Holder* h, char* out, int size);

// Where the holder is, as a district (-1 for pirates and the player).
int artifact_holder_district(const Holder* h);

// What is on the shelf of a building, and what you carry.
int artifact_on_shelf(int station, int building, int out[], int max);
int artifact_carried(int out[], int max);

// Who the person holds, if anything (-1).
int artifact_of_person(int person);

/* Buying and selling at a counter. Buying costs the full value; a shop pays
   half. Return 1 on success. */
int artifact_buy(int a);
int artifact_sell(int a, int station, int building);
int artifact_sell_price(int a);

/* You destroyed a pirate near `station`. If the crews there hold something,
   it may have been aboard. Returns the artifact recovered, or -1. */
int artifact_pirate_drop(int station);

#endif // ARTIFACT_H
