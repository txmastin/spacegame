#include "session.h"
#include "talk.h"
#include "story.h"
#include "emote.h"
#include <string.h>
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
#include "station_map.h"
#include <stdlib.h>

#include <stdio.h>

typedef enum {
    ASK_ABOUT,       // who they are: what they do, if they like you enough to say
    ASK_PLACE,
    ASK_RULERS,
    ASK_TROUBLE,
    ASK_NEWS,
    ASK_ARTIFACT,    // only when they hold one
    ASK_JOB_STEP,    // hand over, pick up, or report in, for a job of yours
    ASK_WORK,        // when they have something posted
    ASK_TAKE,        // once they have told you about it
    ASK_TRAIN,       // a mercenary: special attacks, for a fee
    ASK_CONTRACTS,   // Port Development's liaison: the ore contracts
    ASK_WHERE,       // opens the list of places to ask the way to
    ASK_GOODBYE,
    ASK_COUNT
} Ask;

static const char* const ASK_TEXT[ASK_COUNT] = {
    "Tell me about yourself.",
    "What is this place like?",
    "Who runs things around here?",
    "Any trouble lately?",
    "Heard anything interesting?",
    "",              // built per person: "What's that you've got?"
    "",              // built per job
    "Got any work?",
    "I'll take it.",
    "Can you teach me to fight?",
    "Does the port need anything?",
    "Where is...?",
    "Goodbye."
};

// Below this they will not talk about anything that matters.
#define TRUST_FOR_TROUBLE 40
// Below this they keep the news to themselves; faction news needs more.
#define TRUST_FOR_NEWS    20
#define TRUST_FOR_SECRETS 55
// Below this they keep what they do to themselves.
#define TRUST_FOR_ABOUT   30
// Below this they won't give you directions.
#define TRUST_FOR_DIRECTIONS 20

static int person = -1;
static char reply[480];

// What the menu shows right now, in order.
static Ask shown[ASK_COUNT];
// The screen keeps one slot per option: room for every question at once.
typedef char options_fit[ASK_COUNT + STORY_MAX_OPTIONS <= TALK_MAX_OPTIONS ? 1 : -1];
static int shown_count = 0;

// Rumors already told this conversation, so asking again gives the next one.
#define TOLD_MAX 8
static int told[TOLD_MAX];
static int told_count = 0;

static int work_pitched = 0;   // they have told you about their job

/* Asking the way: the places on this station, in a list of their own. A
   place is a kind of service (StationDest), or the hostel. */
#define WHERE_HOSTEL DEST_COUNT
#define WHERE_MAX    (DEST_COUNT + 1)
static int asking_where = 0;
static int where[WHERE_MAX];
static int where_count = 0;

static const char* where_name(int w) {
    return w == WHERE_HOSTEL ? "Hostel" : station_dest_name((StationDest)w);
}

static void build_where(const Person* p) {
    int districts[8];
    int n = geo_station_districts(p->station, districts, 8);
    where_count = 0;
    for (int d = 0; d < DEST_COUNT; d++) {
        if (d == DEST_BACKROOM) continue;   // not something anyone points you to
        int found = 0;
        for (int i = 0; i < n && !found; i++) found = geo_district_has(districts[i], (StationDest)d);
        if (found) where[where_count++] = d;
    }
    if (station_map_hostel(p->station) >= 0) where[where_count++] = WHERE_HOSTEL;
}
static int training = 0;       // they just agreed to teach you
static int contracts = 0;      // the liaison just showed you the port's contracts

// Lines from a written story (story.h), over the usual questions.
static int         story_ids[STORY_MAX_OPTIONS];
static const char* story_text[STORY_MAX_OPTIONS];
static int         story_count = 0;
static char        speaker[32];     // someone else saying the reply, or empty
static int         narration = 0;   // the reply is what happens, not words
static char        parting[200];    // what they said as you left
static int         mood_them, mood_you;   // how the last thing said went down (emote.h)
static int         other_who = -1, other_mood;   // someone else on the deck, reacting
static int         mood_late = 0;     // theirs waits till the words are out
static char        notice[96];        // money changing hands, and the like

int talk_take_training(void) {
    int t = training;
    training = 0;
    return t;
}

int talk_take_contracts(void) {
    int c = contracts;
    contracts = 0;
    return c;
}

static void build_options(void) {
    shown_count = 0;
    asking_where = 0;
    story_count = story_options(person, story_ids, story_text, STORY_MAX_OPTIONS);
    if (story_only(person)) {
        if (!story_count) shown[shown_count++] = ASK_GOODBYE;
        return;
    }
    int step = job_step_with(person);
    int offer = job_offered_by(person);
    // Business first: a job step goes at the top.
    if (step >= 0) shown[shown_count++] = ASK_JOB_STEP;
    for (int a = 0; a < ASK_COUNT; a++) {
        if (a == ASK_JOB_STEP) continue;
        if (a == ASK_ARTIFACT && artifact_of_person(person) < 0) continue;
        if (a == ASK_PLACE && story_hides_place(person)) continue;
        if (a == ASK_WORK && (offer < 0 || work_pitched)) continue;
        if (a == ASK_TAKE && (offer < 0 || !work_pitched)) continue;
        // The Guild's own fighters, the ones titled Mercenary; not whoever
        // keeps a counter for it.
        if (a == ASK_TRAIN && (people_get(person)->faction != FACTION_MERCENARY_GUILD ||
                               people_get(person)->work >= 0)) continue;
        if (a == ASK_CONTRACTS && person != people_development_contact()) continue;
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

/* What they do, in their own words: a counter's keeper is "the" one here,
   anyone else "a" one. A title that is not a job (a story's "in a yellow
   vest") is no answer at all. */
static void about_self(const Person* p) {
    if (p->liking < TRUST_FOR_ABOUT) {
        snprintf(reply, sizeof(reply), p->liking < 15 ? "That's none of your business." : "Why do you want to know?");
        mood_them = p->liking < 15 ? MOOD_BAD : MOOD_NEUTRAL;
        return;
    }
    const char* t = p->title;
    if (!t[0] || (t[0] >= 'a' && t[0] <= 'z')) {
        snprintf(reply, sizeof(reply), "Me? Nobody in particular. I get by.");
        return;
    }
    if (strcmp(t, "Port Authority") == 0) {
        snprintf(reply, sizeof(reply), "I'm with the Port Authority. Keep your nose clean and we'll get along.");
        return;
    }
    // Lower case, but for the names of things: Helion, the Order.
    char job[24];
    snprintf(job, sizeof(job), "%s", t);
    if (strncmp(job, "Helion", 6) && strncmp(job, "Order", 5) && job[0] >= 'A' && job[0] <= 'Z')
        job[0] = (char)(job[0] - 'A' + 'a');
    const char* fond = p->liking >= 75 ? " Glad you asked." : "";
    if (p->work >= 0)
        snprintf(reply, sizeof(reply), "I'm the %s here.%s", job, fond);
    else
        snprintf(reply, sizeof(reply), "I'm %s %s.%s", strchr("AEIOUaeiou", job[0]) ? "an" : "a", job, fond);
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
    asking_where = 0;
    training = 0;
    contracts = 0;
    build_options();

    // Your name gets around. It changes how they open, not what they think.
    const Rumor* deed = fame(p);
    speaker[0] = '\0';
    narration = 0;
    int story_mood;
    const char* told_greeting = story_greeting(index, &story_mood);
    // Pleased to see you, or not.
    mood_them = p->liking >= 75 ? MOOD_GOOD : p->liking < 25 ? MOOD_BAD : MOOD_NONE;
    mood_you = MOOD_NONE;
    if (told_greeting) mood_them = story_mood;
    if (told_greeting)
        snprintf(reply, sizeof(reply), "%s", told_greeting);
    else if (deed && p->liking >= 30)
        snprintf(reply, sizeof(reply), "%s Aren't you the one who %s?", greeting(p), deed->deed);
    else
        snprintf(reply, sizeof(reply), "%s", greeting(p));
}

int talk_person(void) { return person; }
const char* talk_reply(void) { return reply; }

int talk_option_count(void) {
    if (person < 0) return 0;
    return asking_where ? where_count + 1 : story_count + shown_count;
}

int talk_option_is_mission(int index) {
    if (asking_where) return 0;
    if (index >= 0 && index < story_count) return 1;   // a written quest's lines, all of them
    index -= story_count;
    if (index < 0 || index >= shown_count) return 0;
    return shown[index] == ASK_JOB_STEP || shown[index] == ASK_WORK || shown[index] == ASK_TAKE;
}

const char* talk_option(int index) {
    if (asking_where) {
        if (index < 0 || index > where_count) return "";
        return index == where_count ? "Never mind." : where_name(where[index]);
    }
    if (index >= 0 && index < story_count) return story_text[index];
    index -= story_count;
    if (index < 0 || index >= shown_count) return "";
    if (shown[index] == ASK_JOB_STEP) {
        static char line[96];
        int j = job_step_with(person);
        const Job* job = job_get(j);
        if (!job) return "";
        if (job->kind == JOB_PASSENGER)
            snprintf(line, sizeof(line), "Ready to go? My ship's waiting.");
        else if (job->state == JOB_READY && job->kind == JOB_FETCH)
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
        mood_them = MOOD_BAD;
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

// Which way (x, y) lies from (fx, fy), in words: "east", "north-west".
static const char* heading(int fx, int fy, int x, int y) {
    int dx = x - fx, dy = y - fy;
    int ax = abs(dx), ay = abs(dy);
    int ns = ay * 2 > ax, ew = ax * 2 > ay;   // up and down the map: north and south
    static char out[24];
    snprintf(out, sizeof(out), "%s%s%s", ns ? (dy < 0 ? "north" : "south") : "",
             ns && ew ? "-" : "", ew ? (dx < 0 ? "west" : "east") : "");
    return out;
}

// Where they'd send you to find place `w` on their station, if they know.
static int where_in(const Person* p, int w, int district, int* x, int* y) {
    if (w == WHERE_HOSTEL) {
        int b = station_map_hostel(p->station);
        const Building* bd = station_map_building_in(p->station, b);
        if (!bd || bd->district != district) return 0;
        *x = bd->door_x; *y = bd->door_y;
        return 1;
    }
    if (!geo_district_has(district, (StationDest)w)) return 0;
    if (station_map_current() != p->station || !station_map_arrival(district, (StationDest)w, x, y)) {
        *x = *y = -1;   // somewhere in there, at least
    }
    return 1;
}

static void tell_the_way(const Person* p, int w) {
    const char* name = where_name(w);
    if (p->liking < TRUST_FOR_DIRECTIONS) {
        static const char* const NO[] = { "Find it yourself.", "Do I look like a map?", "Ask someone else." };
        snprintf(reply, sizeof(reply), "%s", NO[(person + w) % 3]);
        mood_them = MOOD_NEUTRAL;
        return;
    }
    int districts[8];
    int n = geo_station_districts(p->station, districts, 8);
    int here = -1;   // where they stand, in the station's order west to east
    for (int i = 0; i < n; i++) if (districts[i] == p->district) here = i;

    int px, py, x, y;
    people_tile(person, &px, &py);
    // In their own district: which way, and how far.
    if (where_in(p, w, p->district, &x, &y)) {
        if (x < 0) {
            snprintf(reply, sizeof(reply), "The %s? Right here in %s.", name, geo_district(p->district)->name);
            return;
        }
        int far = abs(x - px) + abs(y - py);
        if (far <= 4)
            snprintf(reply, sizeof(reply), "The %s? You're practically standing in it.", name);
        else
            snprintf(reply, sizeof(reply), "The %s? Right here in %s. %s, %s of here.", name,
                     geo_district(p->district)->name, far < 20 ? "Just a short walk" : "A fair walk",
                     heading(px, py, x, y));
        return;
    }
    // Elsewhere: the nearest district that has one, and the way to it.
    int best = -1, more = 0;
    for (int i = 0; i < n; i++) {
        if (!where_in(p, w, districts[i], &x, &y)) continue;
        if (best < 0 || abs(i - here) < abs(best - here)) { if (best >= 0) more++; best = i; }
        else more++;
    }
    if (best < 0) {
        snprintf(reply, sizeof(reply), "A %s? Not on this station, not that I know of.", name);
        return;
    }
    const char* there = geo_district(districts[best])->name;
    const char* side = best > here ? "east" : "west";
    int trams = geo_district_has(p->district, DEST_TRAM) && geo_district_has(districts[best], DEST_TRAM);
    char way[96];
    if (trams)
        snprintf(way, sizeof(way), "Take the tram, or walk the back ways %s.", side);
    else if (abs(best - here) == 1)
        snprintf(way, sizeof(way), "Out the %s end of the district and through the tunnels.", side);
    else
        snprintf(way, sizeof(way), "Head %s through the tunnels, and keep going.", side);
    snprintf(reply, sizeof(reply), "The %s? Over in %s. %s%s", name, there, way,
             more ? " There's another further on, too." : "");
}

static int choose(int index) {
    if (asking_where) {
        const Person* p = people_get(person);
        if (!p) return 0;
        if (index >= 0 && index < where_count) tell_the_way(p, where[index]);
        else snprintf(reply, sizeof(reply), "Anything else?");
        build_options();   // back to the questions
        return 1;
    }
    const Person* p = people_get(person);
    if (!p) return 0;
    if (index >= 0 && index < story_count) {
        StoryReply r;
        int more = story_choose(person, story_ids[index], &r);
        if (!more) { talk_end(); return 0; }
        snprintf(reply, sizeof(reply), "%s", r.text);
        snprintf(speaker, sizeof(speaker), "%s", r.speaker);
        narration = r.narration;
        mood_them = r.mood_them;
        mood_you = r.mood_you;
        other_who = r.other;
        other_mood = r.mood_other;
        mood_late = r.late;
        snprintf(notice, sizeof(notice), "%s", r.notice);
        build_options();
        return 1;
    }
    index -= story_count;
    if (index < 0 || index >= shown_count) return 0;
    const DistrictDef* d = geo_district(p->district);

    switch (shown[index]) {
        case ASK_ABOUT:
            about_self(p);
            return 1;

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
                const Job* want = job_get(j);
                snprintf(reply, sizeof(reply), want && want->kind == JOB_PASSENGER && job_accept_problem(j) &&
                         !strcmp(job_accept_problem(j), "You already have a passenger.")
                         ? "You've got someone with you already. Another time."
                         : "You look busy enough already. Come back when you're not.");
                mood_them = MOOD_NEUTRAL;
                return 1;
            }
            const Job* job = job_get(j);
            mood_them = MOOD_GOOD;   // that's settled, then
            if (job->kind == JOB_PASSENGER) {
                job_do_step(j);   // they're right here: they come along now
                snprintf(reply, sizeof(reply), "Good. Lead the way, I'll be right behind you.");
            } else if (job->twist == TWIST_NIGHT_DROP) {
                snprintf(reply, sizeof(reply), "Here. After dark, mind, and don't hang about.");
            } else if (job->twist == TWIST_RUSH) {
                snprintf(reply, sizeof(reply), "Good. Three days. Not a day more.");
            } else {
                snprintf(reply, sizeof(reply), job->kind == JOB_DELIVER
                         ? "Good. Here, take it. Careful with that." : "Good. Don't keep me waiting.");
            }
            work_pitched = 0;
            build_options();
            return 1;
        }

        case ASK_JOB_STEP: {
            int j = job_step_with(person);
            const Job* job = job_get(j);
            if (!job) return 1;
            if (job->kind == JOB_PASSENGER) {
                job_do_step(j);
                snprintf(reply, sizeof(reply), "At last. Lead on, I'm right behind you.");
                build_options();
                return 1;
            }
            int fetch_pickup = job->state == JOB_ACTIVE && job->kind == JOB_FETCH;
            char item[32];
            snprintf(item, sizeof(item), "%s", job->item);
            int paid = job_do_step(j);
            if (fetch_pickup)
                snprintf(reply, sizeof(reply), "Ah, you're the one they sent. Here's %s. Mind it.", item);
            else {
                snprintf(reply, sizeof(reply), "About time. Here, %d for your trouble.", paid);
                if (paid > 0) mood_you = MOOD_GOOD;   // paid
            }
            build_options();
            return 1;
        }

        case ASK_ARTIFACT: {
            int a = artifact_of_person(person);
            const ArtifactDef* def = artifact_def(a);
            const ArtifactState* st = artifact_state(a);
            if (p->liking < TRUST_FOR_NEWS)
                { snprintf(reply, sizeof(reply), "Mine. That's what it is."); mood_them = MOOD_BAD; }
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
                { snprintf(reply, sizeof(reply), "Nothing I'd tell a stranger."); mood_them = MOOD_NEUTRAL; }
            else
                snprintf(reply, sizeof(reply), "Between us? %s.", d->problem);
            return 1;

        case ASK_WHERE:
            build_where(p);
            asking_where = 1;
            snprintf(reply, sizeof(reply), "Where to?");
            return 1;

        case ASK_CONTRACTS:
            snprintf(reply, sizeof(reply), "Always. Ore, and plenty of it, for the new decks. There's no "
                     "pay in it, I'll be straight with you -- but Port Development remembers who built the place.");
            contracts = 1;
            return 1;

        case ASK_TRAIN:
            snprintf(reply, sizeof(reply), "Everyone wants a trick. Fine. Pay up front, and don't "
                     "use them on me.");
            training = 1;
            return 1;

        case ASK_GOODBYE:
        default:
            if (story_parting(person)) snprintf(parting, sizeof(parting), "%s", story_parting(person));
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

const char* talk_reply_speaker(void) { return speaker; }
int talk_reply_narration(void) { return narration; }

const char* talk_take_parting(void) {
    static char said[200];
    snprintf(said, sizeof(said), "%s", parting);
    parting[0] = '\0';
    return said[0] ? said : NULL;
}

void talk_take_moods(int* them, int* you) {
    *them = mood_them;
    *you = mood_you;
    mood_them = mood_you = MOOD_NONE;
}

int talk_take_other_mood(int* mood) {
    int who = other_who;
    *mood = other_mood;
    other_who = -1;
    other_mood = MOOD_NONE;
    return who;
}

int talk_take_late(void) {
    int l = mood_late;
    mood_late = 0;
    return l;
}

const char* talk_take_notice(void) {
    static char said[96];
    snprintf(said, sizeof(said), "%s", notice);
    notice[0] = '\0';
    return said[0] ? said : NULL;
}

void talk_show(const StoryReply* said) {
    if (person < 0 || !said) return;
    snprintf(reply, sizeof(reply), "%s", said->text);
    snprintf(speaker, sizeof(speaker), "%s", said->speaker);
    narration = said->narration;
    mood_them = said->mood_them;
    mood_you = said->mood_you;
    other_who = said->other;
    other_mood = said->mood_other;
    mood_late = said->late;
    snprintf(notice, sizeof(notice), "%s", said->notice);
    build_options();
}

void talk_begin_with(int index, const StoryReply* said) {
    talk_begin(index);
    if (person < 0 || !said) return;
    snprintf(reply, sizeof(reply), "%s", said->text);
    snprintf(speaker, sizeof(speaker), "%s", said->speaker);
    narration = said->narration;
    mood_them = said->mood_them;
    mood_you = said->mood_you;
    build_options();
}

int talk_choose(int index) {
    speaker[0] = '\0';
    narration = 0;
    mood_them = mood_you = MOOD_NONE;
    int more = choose(index);
    capitalize();
    return more;
}

/* Split screen: one player's conversation: who, what was said and asked, what is on offer (session.h). */
SESSION_STATE(talk,
    SESSION_VAR(person) SESSION_VAR(reply) SESSION_VAR(shown) SESSION_VAR(shown_count)
    SESSION_VAR(told) SESSION_VAR(told_count) SESSION_VAR(work_pitched) SESSION_VAR(asking_where)
    SESSION_VAR(where) SESSION_VAR(where_count) SESSION_VAR(training) SESSION_VAR(contracts)
    SESSION_VAR(story_ids) SESSION_VAR(story_count) SESSION_VAR(speaker) SESSION_VAR(narration)
    SESSION_VAR(parting) SESSION_VAR(mood_them) SESSION_VAR(mood_you) SESSION_VAR(other_who)
    SESSION_VAR(other_mood) SESSION_VAR(mood_late) SESSION_VAR(notice))
