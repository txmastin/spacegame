#include "talk.h"
#include "people.h"
#include "geo.h"
#include "faction.h"
#include "rumor.h"
#include "network.h"
#include "artifact.h"
#include "influence.h"
#include "clock.h"
#include "job.h"
#include "credits.h"

#include <stdio.h>

typedef enum {
    ASK_PLACE,
    ASK_RULERS,
    ASK_TROUBLE,
    ASK_NEWS,
    ASK_ARTIFACT,    // only when they hold one
    ASK_JOB_STEP,    // hand over, pick up, or report in, for a job of yours
    ASK_WORK,        // when they have something posted
    ASK_TAKE,        // once they have told you about it
    ASK_TRAIN,       // a mercenary: special attacks, for a fee
    ASK_GOODBYE,
    ASK_COUNT
} Ask;

static const char* const ASK_TEXT[ASK_COUNT] = {
    "What is this place like?",
    "Who runs things around here?",
    "Any trouble lately?",
    "Heard anything interesting?",
    "",              // built per person: "What's that you've got?"
    "",              // built per job
    "Got any work?",
    "I'll take it.",
    "Can you teach me to fight?",
    "Goodbye."
};

// Below this they will not talk about anything that matters.
#define TRUST_FOR_TROUBLE 40
// Below this they keep the news to themselves; faction news needs more.
#define TRUST_FOR_NEWS    20
#define TRUST_FOR_SECRETS 55

static int person = -1;
static char reply[320];

// What the menu shows right now, in order.
static Ask shown[ASK_COUNT];
// The screen keeps one slot per option: room for every question at once.
typedef char options_fit[ASK_COUNT <= TALK_MAX_OPTIONS ? 1 : -1];
static int shown_count = 0;

// Rumors already told this conversation, so asking again gives the next one.
#define TOLD_MAX 8
static int told[TOLD_MAX];
static int told_count = 0;

static int work_pitched = 0;   // they have told you about their job
static int training = 0;       // they just agreed to teach you

int talk_take_training(void) {
    int t = training;
    training = 0;
    return t;
}

static void build_options(void) {
    shown_count = 0;
    int step = job_step_with(person);
    int offer = job_offered_by(person);
    // Business first: a job step goes at the top.
    if (step >= 0) shown[shown_count++] = ASK_JOB_STEP;
    for (int a = 0; a < ASK_COUNT; a++) {
        if (a == ASK_JOB_STEP) continue;
        if (a == ASK_ARTIFACT && artifact_of_person(person) < 0) continue;
        if (a == ASK_WORK && (offer < 0 || work_pitched)) continue;
        if (a == ASK_TAKE && (offer < 0 || !work_pitched)) continue;
        // The Guild's own fighters, the ones titled Mercenary; not whoever
        // keeps a counter for it.
        if (a == ASK_TRAIN && (people_get(person)->faction != FACTION_MERCENARY_GUILD ||
                               people_get(person)->work >= 0)) continue;
        shown[shown_count++] = (Ask)a;
    }
}

/* The nodes they will share from: their district always; their hall or den
   only once they trust you. */
static unsigned sharing_nodes(const Person* p) {
    unsigned nodes = network_person_nodes(person);
    if (p->liking < TRUST_FOR_SECRETS) nodes &= 1u << network_district_node(p->district);
    return nodes;
}

// A deed of yours that has reached them, if any.
static const Rumor* fame(const Person* p) {
    int known[RUMOR_MAX];
    int n = rumor_known(network_person_nodes(person), clock_day(), known, RUMOR_MAX);
    for (int i = 0; i < n; i++) {
        const Rumor* r = rumor_get(known[i]);
        if (r->kind == RUMOR_PLAYER && r->deed[0]) return r;
    }
    (void)p;
    return NULL;
}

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
    told_count = 0;
    work_pitched = 0;
    training = 0;
    build_options();

    // Your name gets around. It changes how they open, not what they think.
    const Rumor* deed = fame(p);
    if (deed && p->liking >= 30)
        snprintf(reply, sizeof(reply), "%s Aren't you the one who %s?", greeting(p), deed->deed);
    else
        snprintf(reply, sizeof(reply), "%s", greeting(p));
}

int talk_person(void) { return person; }
const char* talk_reply(void) { return reply; }

int talk_option_count(void) { return person >= 0 ? shown_count : 0; }

const char* talk_option(int index) {
    if (index < 0 || index >= shown_count) return "";
    if (shown[index] == ASK_JOB_STEP) {
        static char line[96];
        int j = job_step_with(person);
        const Job* job = job_get(j);
        if (!job) return "";
        if (job->state == JOB_READY && job->kind == JOB_FETCH)
            snprintf(line, sizeof(line), "Here's %s.", job->item);
        else if (job->state == JOB_READY)
            snprintf(line, sizeof(line), "It's done. The way is clear.");
        else if (job->kind == JOB_DELIVER)
            snprintf(line, sizeof(line), "I've got %s for you.", job->item);
        else
            snprintf(line, sizeof(line), "I'm here to collect %s.", job->item);
        return line;
    }
    if (shown[index] == ASK_ARTIFACT) {
        static char line[64];
        const ArtifactDef* def = artifact_def(artifact_of_person(person));
        snprintf(line, sizeof(line), "Is that a %s you've got?", artifact_kind_name(def->kind));
        return line;
    }
    return ASK_TEXT[shown[index]];
}

static void tell_news(const Person* p) {
    if (p->liking < TRUST_FOR_NEWS) {
        snprintf(reply, sizeof(reply), "Not to you.");
        return;
    }
    int known[16];
    int n = rumor_known(sharing_nodes(p), clock_day(), known, 16);
    // Different people lead with different things: each starts somewhere
    // among the three freshest.
    int fresh = n < 3 ? n : 3;
    int lead = fresh ? person % fresh : 0;
    for (int k = 0; k < n; k++) {
        int i = k < fresh ? (lead + k) % fresh : k;
        int already = 0;
        for (int t = 0; t < told_count; t++) if (told[t] == known[i]) already = 1;
        if (already) continue;

        if (told_count < TOLD_MAX) told[told_count++] = known[i];
        const Rumor* r = rumor_get(known[i]);
        static const char* const LEADS[] = { "Word is", "I heard", "Funny thing", "They say" };
        int days = clock_day() - r->day;
        const char* when = days <= 1 ? "" : days < 7 ? " This was a few days back." : " Old news, mind.";
        snprintf(reply, sizeof(reply), "%s... %s%s", LEADS[(known[i] + told_count) % 4], r->text, when);
        return;
    }
    snprintf(reply, sizeof(reply), told_count ? "That's all I've got." : "Quiet lately. Nothing worth repeating.");
}

static int choose(int index) {
    const Person* p = people_get(person);
    if (!p || index < 0 || index >= shown_count) return 0;
    const DistrictDef* d = geo_district(p->district);

    switch (shown[index]) {
        case ASK_PLACE:
            snprintf(reply, sizeof(reply),
                     "%s? Best place on the station for %s. If you want %s, "
                     "you'll have to go elsewhere.", d->name, d->specialty, d->gap);
            return 1;

        case ASK_RULERS: {
            // The bartender's view of the balance of power, which nobody sees
            // as a number.
            Faction leader = influence_district_leader(p->district);
            if (leader == d->home_faction) {
                char who[40];
                snprintf(who, sizeof(who), "%s", faction_the(d->home_faction));
                if (who[0] >= 'a' && who[0] <= 'z') who[0] = (char)(who[0] - 'a' + 'A');
                snprintf(reply, sizeof(reply), "Here? %s, mostly. Always has been.", who);
            }
            else
                snprintf(reply, sizeof(reply), "Used to be %s. These days %s "
                         "calls the shots, whatever the banners say.",
                         faction_the(d->home_faction), faction_the(leader));
            return 1;
        }

        case ASK_NEWS:
            tell_news(p);
            return 1;

        case ASK_WORK: {
            int j = job_offered_by(person);
            if (j < 0) { snprintf(reply, sizeof(reply), "Not right now."); return 1; }
            job_pitch(j, reply, sizeof(reply));
            work_pitched = 1;
            build_options();
            return 1;
        }

        case ASK_TAKE: {
            int j = job_offered_by(person);
            if (j < 0) { snprintf(reply, sizeof(reply), "Someone beat you to it."); return 1; }
            if (!job_accept(j)) {
                snprintf(reply, sizeof(reply), "You look busy enough already. Come back when you're not.");
                return 1;
            }
            const Job* job = job_get(j);
            snprintf(reply, sizeof(reply), job->kind == JOB_DELIVER
                     ? "Good. Here, take it. Careful with that." : "Good. Don't keep me waiting.");
            work_pitched = 0;
            build_options();
            return 1;
        }

        case ASK_JOB_STEP: {
            int j = job_step_with(person);
            const Job* job = job_get(j);
            if (!job) return 1;
            int fetch_pickup = job->state == JOB_ACTIVE && job->kind == JOB_FETCH;
            char item[32];
            snprintf(item, sizeof(item), "%s", job->item);
            int paid = job_do_step(j);
            if (fetch_pickup)
                snprintf(reply, sizeof(reply), "Ah, you're the one they sent. Here's %s. Mind it.", item);
            else
                snprintf(reply, sizeof(reply), "About time. Here, %d for your trouble.", paid);
            build_options();
            return 1;
        }

        case ASK_ARTIFACT: {
            int a = artifact_of_person(person);
            const ArtifactDef* def = artifact_def(a);
            const ArtifactState* st = artifact_state(a);
            if (p->liking < TRUST_FOR_NEWS)
                snprintf(reply, sizeof(reply), "Mine. That's what it is.");
            else if (st->owners > 3)
                snprintf(reply, sizeof(reply), "This? %s. %s It's been through a lot of hands.",
                         def->name, def->about);
            else
                snprintf(reply, sizeof(reply), "This? %s. %s", def->name, def->about);
            if (reply[6] >= 'a' && reply[6] <= 'z' && reply[0] == 'T') reply[6] -= 32;
            return 1;
        }

        case ASK_TROUBLE:
            if (p->liking < TRUST_FOR_TROUBLE)
                snprintf(reply, sizeof(reply), "Nothing I'd tell a stranger.");
            else
                snprintf(reply, sizeof(reply), "Between us? %s.", d->problem);
            return 1;

        case ASK_TRAIN:
            snprintf(reply, sizeof(reply), "Everyone wants a trick. Fine. Pay up front, and don't "
                     "use them on me.");
            training = 1;
            return 1;

        case ASK_GOODBYE:
        default:
            talk_end();
            return 0;
    }
}

// Replies may open on a name that reads lower case mid-sentence.
static void capitalize(void) {
    if (reply[0] >= 'a' && reply[0] <= 'z') reply[0] = (char)(reply[0] - 'a' + 'A');
}

void talk_end(void) {
    person = -1;
    reply[0] = '\0';
}

int talk_choose(int index) {
    int more = choose(index);
    capitalize();
    return more;
}
