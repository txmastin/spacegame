#include "talk.h"
#include "people.h"
#include "geo.h"
#include "faction.h"

#include <stdio.h>

typedef enum {
    ASK_PLACE,
    ASK_RULERS,
    ASK_TROUBLE,
    ASK_GOODBYE,
    ASK_COUNT
} Ask;

static const char* const ASK_TEXT[ASK_COUNT] = {
    "What is this place like?",
    "Who runs things around here?",
    "Any trouble lately?",
    "Goodbye."
};

// Below this they will not talk about anything that matters.
#define TRUST_FOR_TROUBLE 40

static int person = -1;
static char reply[256];

static const char* greeting(const Person* p) {
    if (p->liking < 25) return "What do you want?";
    if (p->liking < 50) return "Yeah?";
    if (p->liking < 75) return "Good to see you.";
    return "There you are! Sit, sit.";
}

void talk_begin(int index) {
    const Person* p = people_get(index);
    if (!p) { person = -1; return; }
    person = index;
    snprintf(reply, sizeof(reply), "%s", greeting(p));
}

int talk_person(void) { return person; }
const char* talk_reply(void) { return reply; }

int talk_option_count(void) { return person >= 0 ? ASK_COUNT : 0; }

const char* talk_option(int index) {
    if (index < 0 || index >= ASK_COUNT) return "";
    return ASK_TEXT[index];
}

int talk_choose(int index) {
    const Person* p = people_get(person);
    if (!p) return 0;
    const DistrictDef* d = geo_district(p->district);

    switch ((Ask)index) {
        case ASK_PLACE:
            snprintf(reply, sizeof(reply),
                     "%s? Best place on the station for %s. If you want %s, "
                     "you'll have to go elsewhere.", d->name, d->specialty, d->gap);
            return 1;

        case ASK_RULERS:
            snprintf(reply, sizeof(reply), "Here? The %s, mostly. Always has been.",
                     faction_name(d->home_faction));
            return 1;

        case ASK_TROUBLE:
            if (p->liking < TRUST_FOR_TROUBLE)
                snprintf(reply, sizeof(reply), "Nothing I'd tell a stranger.");
            else
                snprintf(reply, sizeof(reply), "Between us? %s.", d->problem);
            return 1;

        case ASK_GOODBYE:
        default:
            talk_end();
            return 0;
    }
}

void talk_end(void) {
    person = -1;
    reply[0] = '\0';
}
