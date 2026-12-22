#include "daily.h"
#include "broker.h"
#include "story.h"
#include "artifact.h"
#include "rumor.h"
#include "network.h"
#include "influence.h"
#include "people.h"
#include "clock.h"
#include "geo.h"
#include "world.h"
#include "foe.h"
#include "job.h"

#include <stdio.h>

#define DAILY_CATCH_UP_MAX 400   // a sane ceiling on one call

int daily_roll(int n) {
    if (n <= 0) return 0;
    world.daily.rng = world.daily.rng * 1103515245u + 12345u;
    return (int)((world.daily.rng >> 8) % (unsigned)n);
}

int daily_chance(float p) {
    if (p <= 0.0f) return 0;
    return daily_roll(100000) < (int)(p * 100000.0f);
}

void daily_start(unsigned seed) {
    world.daily.rng = seed;
    world.daily.last_day = clock_day();
    influence_init();
    rumor_init();
    artifact_init();
    job_init();
    job_start();   // a little work on the boards from day one
}

/* ---- everyday life ---- */

static const char* random_name(int district) {
    int found[PEOPLE_MAX], n = 0;
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (p->alive && p->district == district) found[n++] = i;
    }
    return n ? people_get(found[daily_roll(n)])->name : "somebody";
}

// Small talk: most days, somewhere, something not worth much happens.
static void everyday(int district) {
    const DistrictDef* d = geo_district(district);
    char text[RUMOR_TEXT];
    switch (daily_roll(6)) {
        case 0: snprintf(text, sizeof(text), "%s got into a fight at the bar last night.", random_name(district)); break;
        case 1: snprintf(text, sizeof(text), "A pressure alarm went off in %s. False, this time.", d->name); break;
        case 2: snprintf(text, sizeof(text), "%s. It's all anyone in %s talks about.", d->problem, d->name); break;
        case 3: snprintf(text, sizeof(text), "A big shipment came in for %s. Folk in %s are pleased.", d->specialty, d->name); break;
        case 4: snprintf(text, sizeof(text), "%s owes money to the wrong people.", random_name(district)); break;
        default: snprintf(text, sizeof(text), "%s says they saw a ghost in the passages.", random_name(district)); break;
    }
    rumor_start(RUMOR_LOCAL, network_district_node(district), RUMOR_IDLE, -1, text, NULL);
}

// Now and then a faction gains ground on a rival, and people notice.
static void faction_drift(void) {
    static const Faction MOVERS[] = {
        FACTION_MERCENARY_GUILD, FACTION_PSIONIC_ORDER, FACTION_HELION,
        FACTION_PORT_DEVELOPMENT, FACTION_PORT_AUTHORITY, FACTION_BLACK_MARKET,
        FACTION_PIRATES,
    };
    Faction f = MOVERS[daily_roll((int)(sizeof(MOVERS) / sizeof(MOVERS[0])))];
    if (influence_help(f, 2 + daily_roll(4)) == 0) return;

    // Word starts where the faction is at home, if it has a home.
    int where = -1;
    for (int d = 0; d < GEO_DISTRICT_COUNT; d++)
        if (geo_district(d)->home_faction == f) where = d;
    if (where < 0) where = daily_roll(GEO_DISTRICT_COUNT);

    char text[RUMOR_TEXT], who[40];
    snprintf(who, sizeof(who), "%s", faction_the(f));
    switch (daily_roll(3)) {
        case 0: snprintf(text, sizeof(text), "%s is hiring again. Good pay, they say.", who); break;
        case 1: snprintf(text, sizeof(text), "%s put up new banners all over %s.", who, geo_district(where)->name); break;
        default: snprintf(text, sizeof(text), "Seems like %s gets its way more and more lately.", who); break;
    }
    if (text[0] >= 'a' && text[0] <= 'z') text[0] = (char)(text[0] - 'a' + 'A');
    rumor_start(RUMOR_FACTION, network_district_node(where), RUMOR_NEWS, -1, text, NULL);
}

static void run_day(int today) {
    rumor_step(today);     // yesterday's news first, so today's starts fresh
    foes_daily(today);
    job_daily(today);
    story_daily();
    broker_daily(today);
    artifact_step(today);

    // Busy districts have more going on.
    static const float BUSY[] = { 0.07f, 0.15f, 0.25f };   // by DistrictSize
    for (int d = 0; d < GEO_DISTRICT_COUNT; d++)
        if (daily_chance(BUSY[geo_district(d)->size])) everyday(d);
    if (daily_chance(0.15f)) faction_drift();
}

void daily_run_one(void) {
    world.daily.last_day++;
    run_day(world.daily.last_day);
}

int daily_catch_up(void) {
    int ran = 0;
    while (world.daily.last_day < clock_day() && ran < DAILY_CATCH_UP_MAX) {
        world.daily.last_day++;
        run_day(world.daily.last_day);
        ran++;
    }
    return ran;
}

/* ---- your deeds ---- */

static const char* count_word(int n) {
    static const char* const WORDS[] = {
        "no", "a", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten"
    };
    return (n >= 0 && n <= 10) ? WORDS[n] : "a dozen";
}

static int port_node(int station) {
    return network_district_node(geo_port_district(station));
}

void daily_report_kills(int station, int pirates) {
    // Every pirate is a point for the law; a few at once is worth talking about.
    influence_help(FACTION_PORT_AUTHORITY, pirates / 3);
    if (pirates < 3) return;

    char deed[RUMOR_DEED], text[RUMOR_TEXT];
    snprintf(deed, sizeof(deed), "took down %s pirates near %s", count_word(pirates),
             geo_station(station)->name);
    snprintf(text, sizeof(text), "Some pilot %s in one run.", deed);
    rumor_start(RUMOR_PLAYER, port_node(station), pirates >= 8 ? RUMOR_BIG : RUMOR_NEWS,
                -1, text, deed);
}

void daily_report_contracts(int station, int mission_faction, int count) {
    Faction f = influence_desk_faction(mission_faction);
    if (f == FACTION_NONE || count <= 0) return;
    influence_help(f, 3 * count);

    if (!daily_chance(0.5f)) return;
    char deed[RUMOR_DEED], text[RUMOR_TEXT];
    snprintf(deed, sizeof(deed), "has been doing work for %s", faction_the(f));
    snprintf(text, sizeof(text), "There's a new pilot who %s.", deed);
    rumor_start(RUMOR_PLAYER, port_node(station), RUMOR_IDLE, -1, text, deed);
}

void daily_report_crime(int station, int bounty_added) {
    if (bounty_added <= 0) return;
    char deed[RUMOR_DEED], text[RUMOR_TEXT];
    snprintf(deed, sizeof(deed), "shot up honest ships near %s", geo_station(station)->name);
    snprintf(text, sizeof(text), "Watch out for a pilot who %s. The Authority wants them.", deed);
    rumor_start(RUMOR_PLAYER, port_node(station), bounty_added >= 500 ? RUMOR_BIG : RUMOR_NEWS,
                -1, text, deed);
}
