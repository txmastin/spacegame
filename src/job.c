#include "job.h"
#include "daily.h"
#include "people.h"
#include "foe.h"
#include "geo.h"
#include "faction.h"
#include "influence.h"
#include "rumor.h"
#include "network.h"
#include "skills.h"
#include "credits.h"
#include "station_map.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

#define POSTED_PER_DISTRICT 3
#define LIKING_FOR_A_JOB   10

static int ready_notice = 0;

/* What gets carried, by who is asking. */
static const char* const PARCELS[] = {
    "a sealed case", "a bundle of letters", "a box of spare parts", "a crate of filters",
    "a medical kit", "a data spike", "a lockbox", "a coil of cable", "a sack of rations",
};
static const char* const SHADY_PARCELS[] = {
    "an unmarked package", "a padded envelope", "a case with no label", "a small heavy box",
};
#define COUNT(a) ((int)(sizeof(a) / sizeof(a[0])))

void job_init(void) {
    memset(world.jobs, 0, sizeof(world.jobs));
    ready_notice = 0;
}

int job_count(void) { return JOB_MAX; }

const Job* job_get(int j) {
    return (j >= 0 && j < JOB_MAX) ? &world.jobs[j] : NULL;
}

/* ---- where and who ---- */

static const char* person_name(int p) {
    const Person* who = people_get(p);
    return who ? who->name : "someone";
}

static void where(int p, char* out, int size) {
    const Person* who = people_get(p);
    if (!who) { snprintf(out, (size_t)size, "somewhere"); return; }
    snprintf(out, (size_t)size, "%s, %s", geo_district(who->district)->name,
             geo_station(who->station)->name);
}

static const char* passage_name(int station, int group) {
    for (int i = 0; i < foe_count(); i++) {
        const Foe* f = foe_get(i);
        if (f->station == station && f->group == group)
            return station_map_area_name_in(station, f->home_x, f->home_y);
    }
    return "the tunnels";
}

static int group_size(int station, int group) {
    int n = 0;
    for (int i = 0; i < foe_count(); i++)
        if (foe_get(i)->station == station && foe_get(i)->group == group) n++;
    return n;
}

static const char* foe_plural(int kind) {
    switch (kind) {
        case FOE_VERMIN:         return "vent rats";
        case FOE_THUG:           return "thugs";
        case FOE_PIRATE:
        case FOE_PIRATE_CAPTAIN: return "pirates";
        case FOE_SWEEPER: case FOE_DRONE: case FOE_BUTLER:
        case FOE_LOADER: case FOE_TURRET: return "hacked robots";
        default:                 return "trouble";
    }
}

/* ---- posting ---- */

static int busy(int person) {
    for (int j = 0; j < JOB_MAX; j++) {
        const Job* job = &world.jobs[j];
        if (job->state == JOB_FREE) continue;
        if (job->giver == person || job->other == person) return 1;
    }
    return 0;
}

static int free_slot(void) {
    for (int j = 0; j < JOB_MAX; j++) if (world.jobs[j].state == JOB_FREE) return j;
    return -1;
}

// Someone with a faction behind them, in the district, not already involved.
static int pick_giver(int district) {
    int found[PEOPLE_MAX], n = 0;
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (p->alive && p->district == district && p->faction != FACTION_NONE && !busy(i))
            found[n++] = i;
    }
    return n ? found[daily_roll(n)] : -1;
}

/* Someone elsewhere: usually on the same station, now and then a shuttle
   ride away (which pays better). */
static int pick_other(int giver) {
    const Person* g = people_get(giver);
    int far = daily_roll(4) == 0;
    int found[PEOPLE_MAX], n = 0;
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (!p->alive || i == giver || p->district == g->district || busy(i)) continue;
        if ((p->station != g->station) != far) continue;
        found[n++] = i;
    }
    return n ? found[daily_roll(n)] : -1;
}

// A foe group on the giver's station with someone still in it.
static int pick_group(int station, int* kind) {
    int groups[FOE_MAX], kinds[FOE_MAX], n = 0;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* f = foe_get(i);
        if (f->station != station || !f->alive) continue;
        int seen = 0;
        for (int k = 0; k < n; k++) if (groups[k] == f->group) seen = 1;
        // Already somebody's job?
        for (int j = 0; j < JOB_MAX && !seen; j++)
            if (world.jobs[j].state != JOB_FREE && world.jobs[j].kind == JOB_CULL &&
                world.jobs[j].station == station && world.jobs[j].group == f->group) seen = 1;
        if (seen) continue;
        groups[n] = f->group;
        kinds[n++] = f->kind;
    }
    if (n == 0) return -1;
    int pick = daily_roll(n);
    // The strongest kind in the group names it.
    *kind = kinds[pick];
    for (int i = 0; i < foe_count(); i++) {
        const Foe* f = foe_get(i);
        if (f->station == station && f->group == groups[pick] &&
            foe_def((FoeKind)f->kind)->tier > foe_def((FoeKind)*kind)->tier) *kind = f->kind;
    }
    return groups[pick];
}

static void post(int district) {
    int slot = free_slot();
    if (slot < 0) return;
    int giver = pick_giver(district);
    if (giver < 0) return;
    const Person* g = people_get(giver);
    Job* job = &world.jobs[slot];
    memset(job, 0, sizeof(*job));
    job->giver = (short)giver;
    job->other = -1;
    job->station = g->station;
    job->district = g->district;
    job->posted_day = world.daily.last_day;

    // The law and the guild want the tunnels cleared; the rest want errands.
    int fighters = g->faction == FACTION_PORT_AUTHORITY || g->faction == FACTION_MERCENARY_GUILD;
    if (fighters || daily_roll(4) == 0) {
        int kind = 0;
        int group = pick_group(g->station, &kind);
        if (group >= 0) {
            job->kind = JOB_CULL;
            job->group = (signed char)group;
            job->foe_kind = (signed char)kind;
            job->needed = (short)group_size(g->station, group);
            static const int PAY_BY_TIER[] = { 60, 60, 160, 420, 420, 600 };
            int tier = foe_def((FoeKind)kind)->tier;
            job->reward = PAY_BY_TIER[tier < 0 ? 0 : tier > 5 ? 5 : tier] + 10 * job->needed;
            job->state = JOB_POSTED;
            return;
        }
    }

    int other = pick_other(giver);
    if (other < 0) return;
    job->kind = daily_roll(2) ? JOB_DELIVER : JOB_FETCH;
    job->other = (short)other;
    int shady = g->faction == FACTION_BLACK_MARKET || g->faction == FACTION_PIRATES;
    snprintf(job->item, sizeof(job->item), "%s",
             shady ? SHADY_PARCELS[daily_roll(COUNT(SHADY_PARCELS))] : PARCELS[daily_roll(COUNT(PARCELS))]);

    const Person* o = people_get(other);
    job->reward = 40 + (o->station != g->station ? 120 : 30) + (shady ? 40 : 0) + daily_roll(4) * 10;
    if (job->kind == JOB_FETCH) job->reward += 20;   // there and back
    job->state = JOB_POSTED;
}

void job_daily(int today) {
    // Stale postings come down; work nobody can do any more is dropped.
    for (int j = 0; j < JOB_MAX; j++) {
        Job* job = &world.jobs[j];
        if (job->state == JOB_POSTED && today - job->posted_day > JOB_POSTED_DAYS)
            job->state = JOB_FREE;
        const Person* g = people_get(job->giver);
        if (job->state != JOB_FREE && (!g || !g->alive)) job->state = JOB_FREE;
    }

    for (int d = 0; d < GEO_DISTRICT_COUNT; d++) {
        int posted[JOB_MAX];
        if (job_posted_in(d, posted, JOB_MAX) >= POSTED_PER_DISTRICT) continue;
        if (daily_chance(0.8f)) post(d);
    }
}

/* ---- queries ---- */

int job_posted_in(int district, int out[], int max) {
    int n = 0;
    for (int j = 0; j < JOB_MAX && n < max; j++)
        if (world.jobs[j].state == JOB_POSTED && world.jobs[j].district == district) out[n++] = j;
    return n;
}

int job_active(int out[], int max) {
    int n = 0;
    for (int j = 0; j < JOB_MAX && n < max; j++)
        if (world.jobs[j].state == JOB_ACTIVE || world.jobs[j].state == JOB_READY) out[n++] = j;
    return n;
}

int job_offered_by(int person) {
    for (int j = 0; j < JOB_MAX; j++)
        if (world.jobs[j].state == JOB_POSTED && world.jobs[j].giver == person) return j;
    return -1;
}

int job_accept(int j) {
    if (j < 0 || j >= JOB_MAX || world.jobs[j].state != JOB_POSTED) return 0;
    int mine[JOB_MAX];
    if (job_active(mine, JOB_MAX) >= JOB_ACTIVE_MAX) return 0;
    world.jobs[j].state = JOB_ACTIVE;
    world.jobs[j].killed = 0;
    return 1;
}

int job_step_with(int person) {
    for (int j = 0; j < JOB_MAX; j++) {
        const Job* job = &world.jobs[j];
        if (job->state == JOB_ACTIVE && job->kind != JOB_CULL && job->other == person) return j;
        if (job->state == JOB_READY && job->giver == person) return j;
    }
    return -1;
}

/* ---- finishing ---- */

static void finish(Job* job) {
    Person* g = people_get(job->giver);
    credits_add(job->reward);
    if (g) {
        int liking = g->liking + LIKING_FOR_A_JOB;
        g->liking = (unsigned char)(liking > 100 ? 100 : liking);
        influence_help((Faction)g->faction, 2);
    }
    skill_use(SKILL_SPEECHCRAFT);

    // Word gets around, a little.
    char deed[RUMOR_DEED], text[RUMOR_TEXT];
    if (job->kind == JOB_CULL)
        snprintf(deed, sizeof(deed), "cleared the %s out of the %s", foe_plural(job->foe_kind),
                 passage_name(job->station, job->group));
    else
        snprintf(deed, sizeof(deed), "did a job for %s", person_name(job->giver));
    snprintf(text, sizeof(text), "Somebody %s.", deed);
    rumor_start(RUMOR_PLAYER, network_district_node(job->district),
                job->kind == JOB_CULL ? RUMOR_NEWS : RUMOR_IDLE, -1, text, deed);

    job->state = JOB_FREE;
}

int job_do_step(int j) {
    if (j < 0 || j >= JOB_MAX) return 0;
    Job* job = &world.jobs[j];
    int pay = job->reward;
    if (job->state == JOB_ACTIVE && job->kind == JOB_DELIVER) { finish(job); return pay; }
    if (job->state == JOB_ACTIVE && job->kind == JOB_FETCH)   { job->state = JOB_READY; return 0; }
    if (job->state == JOB_READY)                               { finish(job); return pay; }
    return 0;
}

void job_foe_down(int foe) {
    const Foe* f = foe_get(foe);
    if (!f) return;
    for (int j = 0; j < JOB_MAX; j++) {
        Job* job = &world.jobs[j];
        if (job->state != JOB_ACTIVE || job->kind != JOB_CULL) continue;
        if (job->station != f->station || job->group != f->group) continue;
        if (++job->killed >= job->needed) {
            job->state = JOB_READY;
            ready_notice = 1;
        }
    }
}

int job_take_ready_notice(void) {
    int n = ready_notice;
    ready_notice = 0;
    return n;
}

/* ---- words ---- */

void job_title(int j, char* out, int size) {
    const Job* job = job_get(j);
    if (!job) { out[0] = '\0'; return; }
    switch (job->kind) {
        case JOB_CULL:
            snprintf(out, (size_t)size, "Clear the %s out of the %s", foe_plural(job->foe_kind),
                     passage_name(job->station, job->group));
            break;
        case JOB_DELIVER:
            snprintf(out, (size_t)size, "Deliver %s to %s", job->item, person_name(job->other));
            break;
        case JOB_FETCH:
            snprintf(out, (size_t)size, "Collect %s from %s", job->item, person_name(job->other));
            break;
    }
}

void job_next_step(int j, char* out, int size) {
    const Job* job = job_get(j);
    if (!job) { out[0] = '\0'; return; }
    char place[96];
    if (job->state == JOB_READY) {
        where(job->giver, place, sizeof(place));
        snprintf(out, (size_t)size, "Back to %s in %s.", person_name(job->giver), place);
        return;
    }
    switch (job->kind) {
        case JOB_CULL:
            snprintf(out, (size_t)size, "%d of %d down, in the %s.", job->killed, job->needed,
                     passage_name(job->station, job->group));
            break;
        case JOB_DELIVER:
            where(job->other, place, sizeof(place));
            snprintf(out, (size_t)size, "Take it to %s in %s.", person_name(job->other), place);
            break;
        case JOB_FETCH:
            where(job->other, place, sizeof(place));
            snprintf(out, (size_t)size, "Find %s in %s.", person_name(job->other), place);
            break;
    }
}

void job_board_line(int j, int here, char* out, int size) {
    const Job* job = job_get(j);
    if (!job) { out[0] = '\0'; return; }
    char title[80];
    job_title(j, title, sizeof(title));
    // Who wants it, if they're local; else where to find them.
    const Person* g = people_get(job->giver);
    const char* from = job->district != here ? geo_district(job->district)->name
                     : g ? faction_name((Faction)g->faction) : "";
    snprintf(out, (size_t)size, "%-54.54s %-17.17s %4d cr", title, from, job->reward);
}

void job_pitch(int j, char* out, int size) {
    const Job* job = job_get(j);
    if (!job) { out[0] = '\0'; return; }
    char place[96];
    switch (job->kind) {
        case JOB_CULL:
            snprintf(out, (size_t)size, "There are %s in the %s, and nobody can get through. "
                     "Clear them out and there's %d in it for you.",
                     foe_plural(job->foe_kind), passage_name(job->station, job->group), job->reward);
            break;
        case JOB_DELIVER:
            where(job->other, place, sizeof(place));
            snprintf(out, (size_t)size, "I need %s taken to %s, in %s. Don't open it. %d on delivery.",
                     job->item, person_name(job->other), place, job->reward);
            break;
        case JOB_FETCH:
            where(job->other, place, sizeof(place));
            snprintf(out, (size_t)size, "%s in %s is holding %s for me. Bring it back and it's %d.",
                     person_name(job->other), place, job->item, job->reward);
            break;
    }
}
