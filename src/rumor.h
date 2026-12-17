#ifndef RUMOR_H
#define RUMOR_H

/* Rumors: rare events start one in the node where they happened, and it
   spreads one step a day along the rumor network. The first time a node hears
   it, that node gets one try at telling each node it is linked to; then it is
   done, so every rumor dies out by itself. The words never change on the way.

   A rumor that has stopped spreading is still known where it reached, until
   it is old enough that nobody brings it up. No graphics here. */

#define RUMOR_MAX       96
#define RUMOR_TEXT      160
#define RUMOR_DEED      64
#define RUMOR_FORGOTTEN 40    // days until nobody mentions it

/* How hard a rumor pushes. Everyday talk barely leaves home; something that
   shakes the system reaches most of the map. */
#define RUMOR_IDLE   0.6f
#define RUMOR_NEWS   1.0f
#define RUMOR_BIG    2.2f

typedef enum {
    RUMOR_LOCAL,      // the everyday: brawls, shipments, gossip
    RUMOR_ARTIFACT,   // a notable thing changed hands
    RUMOR_FACTION,    // a faction gained or lost ground
    RUMOR_PLAYER      // something you did
} RumorKind;

typedef struct {
    unsigned char kind;        // RumorKind
    unsigned char live;        // a slot in use
    signed char   origin;      // node where it started
    signed char   artifact;    // which one it is about, or -1
    int           day;         // when it started
    float         weight;
    unsigned      heard;       // bit per node
    unsigned      fresh;       // heard yesterday; tells its links today
    char          text[RUMOR_TEXT];   // as anyone would tell it
    char          deed[RUMOR_DEED];   // RUMOR_PLAYER: "took down six pirates..."
} Rumor;

void rumor_init(void);

// Starts a rumor at `node`. Returns its slot. The oldest is dropped if full.
int rumor_start(RumorKind kind, int node, float weight, int artifact,
                const char* text, const char* deed);

// One day's spreading.
void rumor_step(int today);

int          rumor_count(void);             // slots, live or not
const Rumor* rumor_get(int slot);

/* Rumors still talked about at any of `nodes`, newest first. Returns how many
   were written. */
int rumor_known(unsigned nodes, int today, int out[], int max);

// How many nodes have heard it.
int rumor_reach(const Rumor* r);

#endif // RUMOR_H
