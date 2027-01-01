#include "job.h"
#include "deep.h"
#include "story.h"
#include "daily.h"
#include "people.h"
#include "foe.h"
#include "geo.h"
#include "faction.h"
#include "influence.h"
#include "rumor.h"
#include "network.h"
#include "skills.h"
#include "journal.h"
#include "credits.h"
#include "station_map.h"
#include "world.h"
#include "clock.h"
#include "gear.h"

#include <stdio.h>
#include <string.h>

#define LIKING_FOR_A_JOB   10
#define LIKING_LOST_LATE   15   // a rush job missed
#define AWAY_DAYS_MIN       3   // in a hostel this long before wanting home

static int ready_notice = 0;
static char ready_line[160];
static char failed_notice[160];

/* What gets carried, by who is asking. */
static const char* const PARCELS[] = {
    "a sealed case", "a bundle of letters", "a box of spare parts", "a crate of filters",
    "a medical kit", "a data spike", "a lockbox", "a coil of cable", "a sack of rations",
};
static const char* const SHADY_PARCELS[] = {
    "an unmarked package", "a padded envelope", "a case with no label", "a small heavy box",
};
/* Lost down in the underways, and now on whoever lives there. */
static const char* const LOST_THINGS[] = {
    "a signet ring", "a survey drive", "a keycard", "a family locket", "a logbook",
    "a prototype regulator", "a sealed data core", "a service medal", "a set of dog tags",
    "a pocket watch", "an access codebook", "a pair of mag-boots",
};
/* What people go looking for: the better salvage, the rarer the less often. */
#define WANTED_TIER_MIN 3
static int wanted_roll(void) {
    int r = daily_roll(20), tier = r < 10 ? 3 : r < 17 ? 4 : 5;
    Salvage pick[SALVAGE_COUNT];
    int n = 0;
    for (int i = 0; i < SALVAGE_COUNT; i++) if (salvage_def((Salvage)i)->tier == tier) pick[n++] = (Salvage)i;
    return n ? pick[daily_roll(n)] : SALVAGE_SENSOR_CORE;
}
// The piece of salvage a wanted job is after, in your pack: 1 if you have one.
static int wanted_have(const Job* job) { return bag_find(BAG_SALVAGE, job->foe_kind, GRADE_STANDARD) >= 0; }

#define RECOVER_FLOOR_MIN 3
#define RECOVER_FLOOR_MAX 6
#define COUNT(a) ((int)(sizeof(a) / sizeof(a[0])))

void job_init(void) {
    memset(world.jobs, 0, sizeof(world.jobs));
    journal_init();
    ready_notice = 0;
    failed_notice[0] = '\0';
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
    int passage = deep_passage_of_group(group);
    if (passage >= 0) return station_map_passage_name_in(station, passage);
    for (int i = 0; i < foe_count(); i++) {
        const Foe* f = foe_get(i);
        if (f->station == station && f->group == group)
            return station_map_area_name_in(station, f->home_x, f->home_y);
    }
    return "the tunnels";
}

static int foe_family(int kind);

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

// The giver's first name, for the diary.
static const char* first_name(int p) {
    static char out[2][32];
    static int turn;
    turn ^= 1;
    snprintf(out[turn], sizeof(out[turn]), "%s", person_name(p));
    char* space = strchr(out[turn], ' ');
    if (space) *space = '\0';
    return out[turn];
}

// A job taken and then lost: written up, and kept among the finished.
static void write_failed(Job* job, const char* why) {
    journal_add("%s", why);
    journal_job_closed(job, 1);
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
// (Travellers in a hostel only want one thing: home.)
static int pick_giver(int district) {
    int found[PEOPLE_MAX], n = 0;
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (p->alive && !p->away && p->district == district && p->faction != FACTION_NONE && !busy(i) &&
            !story_is_cast(i))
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
        if (!p->alive || p->away || i == giver || p->district == g->district || busy(i) || story_is_cast(i)) continue;
        if ((p->station != g->station) != far) continue;
        found[n++] = i;
    }
    return n ? found[daily_roll(n)] : -1;
}

/* What a cull is about: one kind of trouble, however it comes. Hacked
   machines are all one; a pirate captain is a pirate. */
static int foe_family(int kind) {
    if (foe_is_robot((FoeKind)kind)) return 3;
    if (kind == FOE_PIRATE || kind == FOE_PIRATE_CAPTAIN) return 2;
    return kind == FOE_THUG ? 1 : 0;
}

/* A passage on the giver's station, and a kind of trouble that lives under
   it (deep.c), not already somebody's job. Returns the group the passage's
   floors count as, -1 if none; `kind` the strongest of that kind there on
   the first floor, which names the job. */
static int pick_group(int station, int* kind) {
    int groups[32], families[32], strongest[32], n = 0;
    for (int p = 0; p < station_map_passage_count_in(station); p++) {
        int kinds[8], k = deep_passage_kinds(station, p, kinds, 8);
        int group = deep_group_of_passage(p);
        for (int i = 0; i < k && n < 32; i++) {
            int fam = foe_family(kinds[i]), seen = -1;
            for (int j = 0; j < n; j++) if (groups[j] == group && families[j] == fam) seen = j;
            if (seen >= 0) {
                if (foe_def((FoeKind)kinds[i])->tier > foe_def((FoeKind)strongest[seen])->tier) strongest[seen] = kinds[i];
                continue;
            }
            int taken = 0;
            for (int j = 0; j < JOB_MAX; j++)
                if (world.jobs[j].state != JOB_FREE && world.jobs[j].kind == JOB_CULL &&
                    world.jobs[j].station == station && world.jobs[j].group == group &&
                    foe_family(world.jobs[j].foe_kind) == fam) taken = 1;
            if (taken) continue;
            groups[n] = group; families[n] = fam; strongest[n] = kinds[i]; n++;
        }
    }
    if (n == 0) return -1;
    int pick = daily_roll(n);
    *kind = strongest[pick];
    return groups[pick];
}

void job_tunnels_closed(void) {
    // Old saves: a cull's group was its tunnel's first spawn line, these.
    static const signed char OLD_PASSAGE[5] = { 0, 1, 0, 1, 0 };
    for (int j = 0; j < JOB_MAX; j++) {
        Job* job = &world.jobs[j];
        if (job->state == JOB_FREE || job->kind != JOB_CULL) continue;
        if (job->group >= 0 && job->group < 5) job->group = (signed char)deep_group_of_passage(OLD_PASSAGE[job->group]);
    }
}

/* Beds free in `station`'s hostel, less those promised to passengers on
   their way there (posted or taken). Going home needs no bed. */
static int hostel_free(int station) {
    int free_beds = people_hostel_room(station);
    for (int j = 0; j < JOB_MAX; j++) {
        const Job* job = &world.jobs[j];
        if (job->state == JOB_FREE || job->kind != JOB_PASSENGER || job->dest != station) continue;
        const Person* g = people_get(job->giver);
        if (g && !(g->away && station == g->from_station)) free_beds--;
    }
    return free_beds;
}

/* Passage for `giver` to `station`: paid on landing, more for the long way. */
static int post_passenger(int giver, int station) {
    int slot = free_slot();
    const Person* g = people_get(giver);
    if (slot < 0 || !g || station == g->station) return 0;
    if (!(g->away && station == g->from_station) && hostel_free(station) <= 0) return 0;
    Job* job = &world.jobs[slot];
    memset(job, 0, sizeof(*job));
    job->kind = JOB_PASSENGER;
    job->giver = (short)giver;
    job->other = -1;
    job->station = g->station;
    job->district = g->district;
    job->dest = (signed char)station;
    job->posted_day = world.daily.last_day;
    job->reward = 160 + daily_roll(5) * 20;
    job->state = JOB_POSTED;
    return 1;
}

// A station other than `from` with a bed free in its hostel; -1 if none.
static int pick_destination(int from) {
    int found[GEO_STATION_COUNT], n = 0;
    for (int s = 0; s < GEO_STATION_COUNT; s++)
        if (s != from && hostel_free(s) > 0) found[n++] = s;
    return n ? found[daily_roll(n)] : -1;
}

/* What else there is to an errand: a deadline, a thug waiting, or a drop
   after dark (deliveries only). Most have nothing more to them. */
static void add_twist(Job* job) {
    int r = daily_roll(10);
    if (r < 2) {
        job->twist = TWIST_RUSH;
        job->reward = job->reward * 3 / 2;
    } else if (r < 4) {
        job->twist = TWIST_AMBUSH;   // the pay doesn't say so
    } else if (r < 6 && job->kind == JOB_DELIVER) {
        const Person* o = people_get(job->other);
        int station = o ? o->station : job->station, x, y;
        if (!station_map_quiet_spot(station, (unsigned)daily_roll(1 << 20), &x, &y)) return;
        job->twist = TWIST_NIGHT_DROP;
        job->dest = (signed char)station;
        job->drop_x = (short)x;
        job->drop_y = (short)y;
        job->other = -1;             // nobody to hand it to
        job->reward = job->reward * 7 / 5;
    }
}

static int post(int district) {
    int slot = free_slot();
    if (slot < 0) return 0;
    int giver = pick_giver(district);
    if (giver < 0) return 0;
    const Person* g = people_get(giver);
    // Now and then: somebody wants to go somewhere. Never someone who keeps
    // a counter (it would stand empty).
    if (g->work < 0 && !story_is_cast(giver) && daily_roll(5) == 0) {
        int to = pick_destination(g->station);
        if (to >= 0) return post_passenger(giver, to);
    }
    Job* job = &world.jobs[slot];
    memset(job, 0, sizeof(*job));
    job->giver = (short)giver;
    job->other = -1;
    job->station = g->station;
    job->district = g->district;
    job->posted_day = world.daily.last_day;

    // Something lost down below, and someone down there has it now.
    int passages = station_map_passage_count_in(g->station);
    if (passages > 0 && daily_roll(5) == 0) {
        int passage = daily_roll(passages);
        job->kind = JOB_RECOVER;
        job->group = (signed char)deep_group_of_passage(passage);
        job->needed = (short)(RECOVER_FLOOR_MIN + daily_roll(RECOVER_FLOOR_MAX - RECOVER_FLOOR_MIN + 1));
        snprintf(job->item, sizeof(job->item), "%s", LOST_THINGS[daily_roll(COUNT(LOST_THINGS))]);
        // Deeper is worse, and the harder underways start worse.
        int style = station_map_deep_style_of(g->station, passage);
        job->reward = 180 + 110 * (job->needed - RECOVER_FLOOR_MIN) + 60 * (style == 4) + daily_roll(4) * 15;
        job->state = JOB_POSTED;
        return 1;
    }

    // Someone after a piece of the good salvage.
    if (daily_roll(6) == 0) {
        Salvage s = (Salvage)wanted_roll();
        const SalvageDef* d = salvage_def(s);
        job->kind = JOB_WANTED;
        job->foe_kind = (signed char)s;
        snprintf(job->item, sizeof(job->item), "a %s", d->name);
        for (char* c = job->item + 2; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
        job->reward = d->value * 2 + 40 + daily_roll(4) * 10;   // well over a trader's price
        job->state = JOB_POSTED;
        return 1;
    }

    // The law and the guild want the tunnels cleared; the rest want errands.
    int fighters = g->faction == FACTION_PORT_AUTHORITY || g->faction == FACTION_MERCENARY_GUILD;
    if (fighters || daily_roll(4) == 0) {
        int kind = 0;
        int group = pick_group(g->station, &kind);
        if (group >= 0) {
            job->kind = JOB_CULL;
            job->group = (signed char)group;
            job->foe_kind = (signed char)kind;
            // Thin them out: a handful, not every last one.
            job->needed = (short)(3 + daily_roll(4));
            static const int PAY_BY_TIER[] = { 60, 60, 160, 420, 420, 600 };
            int tier = foe_def((FoeKind)kind)->tier;
            job->reward = PAY_BY_TIER[tier < 0 ? 0 : tier > 5 ? 5 : tier] + 15 * job->needed;
            job->state = JOB_POSTED;
            return 1;
        }
    }

    int other = pick_other(giver);
    if (other < 0) return 0;
    job->kind = daily_roll(2) ? JOB_DELIVER : JOB_FETCH;
    job->other = (short)other;
    int shady = g->faction == FACTION_BLACK_MARKET || g->faction == FACTION_PIRATES;
    snprintf(job->item, sizeof(job->item), "%s",
             shady ? SHADY_PARCELS[daily_roll(COUNT(SHADY_PARCELS))] : PARCELS[daily_roll(COUNT(PARCELS))]);

    const Person* o = people_get(other);
    job->reward = 40 + (o->station != g->station ? 120 : 30) + (shady ? 40 : 0) + daily_roll(4) * 10;
    if (job->kind == JOB_FETCH) job->reward += 20;   // there and back
    add_twist(job);
    job->state = JOB_POSTED;
    return 1;
}

static int posted_total(void) {
    int n = 0;
    for (int j = 0; j < JOB_MAX; j++) if (world.jobs[j].state == JOB_POSTED) n++;
    return n;
}

// Up to `n` new postings, each in a district picked at random (one with
// nobody to give work is passed over), never past JOB_POSTED_MAX in all.
static void post_some(int n) {
    for (int k = 0; k < n && posted_total() < JOB_POSTED_MAX; k++)
        for (int tries = 0; tries < 12; tries++)
            if (post(daily_roll(GEO_DISTRICT_COUNT))) break;
}

void job_start(void) {
    // Something on every station on the first day, and one or two more.
    for (int s = 0; s < GEO_STATION_COUNT; s++) {
        int districts[8];
        int n = geo_station_districts(s, districts, 8);
        for (int tries = 0; tries < 12 && n > 0; tries++)
            if (post(districts[daily_roll(n)])) break;
    }
    post_some(1 + daily_roll(2));
}

void job_daily(int today) {
    // Stale postings come down; work nobody can do any more is dropped.
    for (int j = 0; j < JOB_MAX; j++) {
        Job* job = &world.jobs[j];
        if (job->state == JOB_POSTED && today - job->posted_day > JOB_POSTED_DAYS)
            job->state = JOB_FREE;
        const Person* g = people_get(job->giver);
        if (job->state != JOB_FREE && (!g || !g->alive)) {
            if (job->state == JOB_ACTIVE || job->state == JOB_READY) {
                char why[160];
                snprintf(why, sizeof(why), "%s is dead. Whatever I was doing for them, it's over.", person_name(job->giver));
                write_failed(job, why);
            }
            job->state = JOB_FREE;
        }
    }
    // A rush job not done in time: it's off, and they remember.
    for (int j = 0; j < JOB_MAX; j++) {
        Job* job = &world.jobs[j];
        if ((job->state != JOB_ACTIVE && job->state != JOB_READY) || job->twist != TWIST_RUSH) continue;
        if (today <= job->due_day) continue;
        Person* g = people_get(job->giver);
        if (g) {
            int liking = g->liking - LIKING_LOST_LATE;
            g->liking = (unsigned char)(liking < 0 ? 0 : liking);
        }
        snprintf(failed_notice, sizeof(failed_notice), "Too late: %s gave up waiting for %s. They won't forget it.",
                 person_name(job->giver), job->item);
        {
            char why[160];
            snprintf(why, sizeof(why), "Too late with %s. %s has given up on me, and won't forget it.",
                     job->item, first_name(job->giver));
            write_failed(job, why);
        }
        job->state = JOB_FREE;
    }

    // Travellers who have been away a while want taking home.
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (!p->away || !p->alive || busy(i) || today - p->away_day < AWAY_DAYS_MIN) continue;
        if (posted_total() >= JOB_POSTED_MAX || daily_roll(2)) continue;
        post_passenger(i, p->from_station);
    }

    // One or two new jobs a day, half and half.
    static const int NEW_TODAY[4] = { 1, 1, 2, 2 };
    post_some(NEW_TODAY[daily_roll(4)]);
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

static int passenger_job(void) {
    for (int j = 0; j < JOB_MAX; j++)
        if (world.jobs[j].state == JOB_ACTIVE && world.jobs[j].kind == JOB_PASSENGER) return j;
    return -1;
}

const char* job_accept_problem(int j) {
    if (j < 0 || j >= JOB_MAX || world.jobs[j].state != JOB_POSTED) return "Someone beat you to it.";
    int mine[JOB_MAX];
    if (job_active(mine, JOB_MAX) >= JOB_ACTIVE_MAX) return "You have as many jobs as you can handle.";
    if (world.jobs[j].kind == JOB_PASSENGER && passenger_job() >= 0) return "You already have a passenger.";
    return NULL;
}

int job_accept(int j) {
    if (job_accept_problem(j)) return 0;
    Job* job = &world.jobs[j];
    job->state = JOB_ACTIVE;
    job->killed = 0;
    job->sprung = 0;
    if (job->twist == TWIST_RUSH) job->due_day = clock_day() + JOB_RUSH_DAYS - 1;   // today counts as the first

    char place[96], there[96];
    where(job->giver, place, sizeof(place));
    const char* soon = job->twist == TWIST_RUSH ? " Three days, no more." : "";
    switch (job->kind) {
        case JOB_DELIVER:
            if (job->twist == TWIST_NIGHT_DROP)
                journal_add("%s, in %s, gave me %s to leave in the %s on %s. After dark, and no questions.",
                            person_name(job->giver), place, job->item,
                            station_map_area_name_in(job->dest, job->drop_x, job->drop_y), geo_station(job->dest)->name);
            else {
                where(job->other, there, sizeof(there));
                journal_add("%s, in %s, gave me %s to take to %s in %s.%s", person_name(job->giver), place,
                            job->item, person_name(job->other), there, soon);
            }
            break;
        case JOB_FETCH:
            where(job->other, there, sizeof(there));
            journal_add("%s, in %s, wants %s collected from %s in %s.%s", person_name(job->giver), place,
                        job->item, person_name(job->other), there, soon);
            break;
        case JOB_CULL:
            journal_add("%s, in %s, will pay me to put down %d of the %s in the %s.", person_name(job->giver),
                        place, job->needed, foe_plural(job->foe_kind), passage_name(job->station, job->group));
            break;
        case JOB_PASSENGER:
            journal_add("%s, in %s, wants passage to %s. They'll follow me to the ship.", person_name(job->giver),
                        place, geo_station(job->dest)->name);
            break;
        case JOB_WANTED:
            journal_add("%s, in %s, is looking for %s, and will pay %d cr for one.", person_name(job->giver),
                        place, job->item, job->reward);
            break;
        case JOB_RECOVER:
            journal_add("%s, in %s, lost %s on level %d of the %s. Whatever lives down there has it now.",
                        person_name(job->giver), place, job->item, job->needed, passage_name(job->station, job->group));
            break;
    }
    return 1;
}

int job_step_with(int person) {
    for (int j = 0; j < JOB_MAX; j++) {
        const Job* job = &world.jobs[j];
        if (job->state == JOB_ACTIVE && (job->kind == JOB_DELIVER || job->kind == JOB_FETCH) && job->other == person) return j;
        // A passenger taken from the board: go and fetch them.
        if (job->state == JOB_ACTIVE && job->kind == JOB_PASSENGER && !job->sprung && job->giver == person) return j;
        if (job->state == JOB_READY && job->giver == person) return j;
        // Looking for something: once you have one.
        if (job->state == JOB_ACTIVE && job->kind == JOB_WANTED && job->giver == person && wanted_have(job)) return j;
    }
    return -1;
}

/* ---- finishing ---- */

static void write_finished(const Job* job) {
    switch (job->kind) {
        case JOB_DELIVER:
            if (job->twist == TWIST_NIGHT_DROP)
                journal_add("Left %s at the drop and walked away without looking back. %d cr from %s.",
                            job->item, job->reward, first_name(job->giver));
            else
                journal_add("Handed %s to %s. %s paid me %d cr.", job->item, person_name(job->other),
                            first_name(job->giver), job->reward);
            break;
        case JOB_FETCH:
            journal_add("Brought %s back to %s. %d cr.", job->item, person_name(job->giver), job->reward);
            break;
        case JOB_CULL:
            journal_add("Told %s the %s are thinner on the ground. %d cr.", person_name(job->giver),
                        foe_plural(job->foe_kind), job->reward);
            break;
        case JOB_PASSENGER:
            journal_add("Set %s down at %s. %d cr for the ride.", person_name(job->giver),
                        geo_station(job->dest)->name, job->reward);
            break;
        case JOB_RECOVER:
            journal_add("Gave %s back to %s. %d cr.", job->item, person_name(job->giver), job->reward);
            break;
        case JOB_WANTED:
            journal_add("Found %s for %s. %d cr, better than any trader.", job->item, first_name(job->giver), job->reward);
            break;
    }
}

static void finish(Job* job) {
    write_finished(job);
    journal_job_closed(job, 0);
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
        snprintf(deed, sizeof(deed), "thinned out the %s in the %s", foe_plural(job->foe_kind),
                 passage_name(job->station, job->group));
    else if (job->kind == JOB_PASSENGER)
        snprintf(deed, sizeof(deed), "flew %s to %s", person_name(job->giver), geo_station(job->dest)->name);
    else if (job->kind == JOB_RECOVER)
        snprintf(deed, sizeof(deed), "went down to level %d of the %s and came back", job->needed,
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
    if (job->state == JOB_ACTIVE && job->kind == JOB_PASSENGER) {   // met: they follow
        if (!job->sprung) journal_add("%s is with me. Next stop, %s.", person_name(job->giver), geo_station(job->dest)->name);
        job->sprung = 1;
        return 0;
    }
    if (job->state == JOB_ACTIVE && job->kind == JOB_DELIVER) { finish(job); return pay; }
    if (job->state == JOB_ACTIVE && job->kind == JOB_WANTED) {
        if (!wanted_have(job)) return 0;
        bag_remove(BAG_SALVAGE, job->foe_kind, GRADE_STANDARD, 1);
        finish(job);
        return pay;
    }
    if (job->state == JOB_ACTIVE && job->kind == JOB_FETCH) {
        journal_add("Collected %s from %s. Now back to %s.", job->item, person_name(job->other), first_name(job->giver));
        job->state = JOB_READY;
        return 0;
    }
    if (job->state == JOB_READY)                               { finish(job); return pay; }
    return 0;
}

/* Which of the foes on an underway floor has a recover job's thing: the
   same one every time it is asked (a mix of where each started and the job),
   so it needs no keeping, and the floor made afresh hands it to someone new. */
static int recover_carrier(const Job* job, int map) {
    unsigned salt = (unsigned)job->giver * 2654435761u ^ (unsigned)job->posted_day * 0x85EBCA6Bu;
    unsigned best_score = 0;
    int best = -1;
    for (int i = 0; i < foe_count(); i++) {
        const Foe* f = foe_get(i);
        if (f->station != map) continue;
        unsigned h = salt ^ ((unsigned)(unsigned short)f->home_x << 16 | (unsigned short)f->home_y);
        h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
        if (best < 0 || h > best_score) { best_score = h; best = i; }
    }
    return best;
}

// A foe down on an underway floor: the thing a recover job is after, if they had it.
static void recover_check(Job* job, int foe, const Foe* f) {
    if (f->station < STATION_MAP_DEEP || f->station != deep_map_of(job->needed)) return;
    if (deep_station_of_map(f->station) != job->station || deep_group_of_passage(deep_passage()) != job->group) return;
    if (recover_carrier(job, f->station) != foe) return;
    journal_add("Found %s on one of them, down on level %d. Time to take it back to %s.", job->item,
                job->needed, first_name(job->giver));
    char item[40];
    snprintf(item, sizeof(item), "%s", job->item);
    if (item[0] >= 'a' && item[0] <= 'z') item[0] = (char)(item[0] - 32);
    snprintf(ready_line, sizeof(ready_line), "%s! It was on them. Take it back to %s.", item, person_name(job->giver));
    job->state = JOB_READY;
    ready_notice = 1;
}

void job_foe_down(int foe) {
    const Foe* f = foe_get(foe);
    if (!f) return;
    for (int j = 0; j < JOB_MAX; j++) {
        Job* job = &world.jobs[j];
        if (job->state == JOB_ACTIVE && job->kind == JOB_RECOVER) { recover_check(job, foe, f); continue; }
        if (job->state != JOB_ACTIVE || job->kind != JOB_CULL) continue;
        // Down in the underways, it is the passage above that counts.
        int station = f->station, group = f->group;
        if (station >= STATION_MAP_DEEP) { station = deep_station_of_map(station); group = deep_group_of_passage(deep_passage()); }
        if (job->station != station || job->group != group) continue;
        if (foe_family(f->kind) != foe_family(job->foe_kind)) continue;   // the vent rats don't count for the robots
        if (++job->killed >= job->needed) {
            journal_add("That's %d of the %s down in the %s. Time to tell %s.", job->needed,
                        foe_plural(job->foe_kind), passage_name(job->station, job->group), first_name(job->giver));
            job->state = JOB_READY;
            ready_notice = 1;
            ready_line[0] = '\0';
        }
    }
}

const char* job_ready_line(void) { return ready_line[0] ? ready_line : "Job done. Go back and tell them."; }

int job_take_ready_notice(void) {
    int n = ready_notice;
    ready_notice = 0;
    return n;
}

const char* job_take_failed_notice(void) {
    static char out[160];
    if (!failed_notice[0]) return NULL;
    snprintf(out, sizeof(out), "%s", failed_notice);
    failed_notice[0] = '\0';
    return out;
}

/* ---- on the station ---- */

void job_on_station(int station, int px, int py, char* said, int said_size) {
    said[0] = '\0';
    int j = passenger_job();
    const Job* job = job_get(j);
    if (!job || !job->sprung) { people_set_follower(-1); return; }
    Person* p = people_get(job->giver);
    if (!p || !p->alive) { world.jobs[j].state = JOB_FREE; people_set_follower(-1); return; }
    p->station = (signed char)station;   // with you, wherever you go
    if (station != job->dest) { people_set_follower(job->giver); return; }

    // Landed: they get off here.
    people_set_follower(-1);
    int home = p->away && station == p->from_station;
    int pay = job->reward;
    p->station = job->station;   // where they set out from, so that is what they remember as home
    people_travel_to(job->giver, station);   // (no bed after all: they go back the way they came)
    people_walk_from(job->giver, px, py);
    finish(&world.jobs[j]);
    if (home) snprintf(said, (size_t)said_size, "\"Home at last. Thank you.\" %s pays you %d cr.", p->name, pay);
    else      snprintf(said, (size_t)said_size, "\"Thanks for the ride. I'll be at the hostel.\" %s pays you %d cr.",
                       p->name, pay);
}

// What a thug says, eyeing what you carry.
static void thug_line(const Job* job, char* out, int size) {
    int shady = 0;
    for (int i = 0; i < COUNT(SHADY_PARCELS); i++) if (!strcmp(job->item, SHADY_PARCELS[i])) shady = 1;
    static const char* const PLAIN[] = {
        "\"That's %s, isn't it? Hand it over and you can walk away.\"",
        "\"Somebody's paying good money for %s. Me, now.\"",
        "\"Heavy, is it? %s. I'll carry it from here.\"",
    };
    static const char* const SHADY[] = {
        "\"%s, from the people you're running for? Wrong people. Give it here.\"",
        "\"I know what's in %s. So do the people who sent me.\"",
    };
    const char* form = shady ? SHADY[(job->giver + job->reward) % COUNT(SHADY)]
                             : PLAIN[(job->giver + job->reward) % COUNT(PLAIN)];
    char item[40];
    snprintf(item, sizeof(item), "%s", job->item);
    if (form[1] == '%' && item[0] >= 'a' && item[0] <= 'z') item[0] = (char)(item[0] - 32);   // starts the line
    snprintf(out, (size_t)size, form, item);
}

int job_ambush_due(int station, int district, char* line, int line_size) {
    for (int j = 0; j < JOB_MAX; j++) {
        const Job* job = &world.jobs[j];
        if (job->twist != TWIST_AMBUSH || job->sprung) continue;
        // Delivering: where it's going. Fetching: on the way back with it.
        int to = job->kind == JOB_DELIVER && job->state == JOB_ACTIVE ? job->other
               : job->kind == JOB_FETCH && job->state == JOB_READY ? job->giver : -1;
        const Person* p = people_get(to);
        if (!p || p->station != station || p->district != district) continue;
        thug_line(job, line, line_size);
        return j;
    }
    return -1;
}

void job_ambush_sprung(int j) {
    if (j < 0 || j >= JOB_MAX) return;
    Job* job = &world.jobs[j];
    if (!job->sprung)
        journal_add("Someone was waiting for me. They knew I had %s, and they wanted it.", job->item);
    job->sprung = 1;
}

void job_robbed(void) {
    for (int j = 0; j < JOB_MAX; j++) {
        Job* job = &world.jobs[j];
        if (job->twist != TWIST_AMBUSH || !job->sprung) continue;
        int carrying = (job->kind == JOB_DELIVER && job->state == JOB_ACTIVE) ||
                       (job->kind == JOB_FETCH && job->state == JOB_READY);
        if (!carrying) continue;
        Person* g = people_get(job->giver);
        if (g) {
            int liking = g->liking - LIKING_LOST_LATE;
            g->liking = (unsigned char)(liking < 0 ? 0 : liking);
        }
        snprintf(failed_notice, sizeof(failed_notice), "They took %s. %s won't be pleased.",
                 job->item, person_name(job->giver));
        char why[160];
        snprintf(why, sizeof(why), "Came to on the deck with my head ringing. %s is gone. %s won't be pleased.",
                 job->item, first_name(job->giver));
        write_failed(job, why);
        job->state = JOB_FREE;
    }
}

int job_drop_at(int station, int x, int y) {
    for (int j = 0; j < JOB_MAX; j++) {
        const Job* job = &world.jobs[j];
        if (job->state == JOB_ACTIVE && job->twist == TWIST_NIGHT_DROP && job->dest == station &&
            job->drop_x == x && job->drop_y == y) return j;
    }
    return -1;
}

int job_drop_spots(int station, int xs[], int ys[], int max) {
    int n = 0;
    for (int j = 0; j < JOB_MAX && n < max; j++) {
        const Job* job = &world.jobs[j];
        if (job->state == JOB_ACTIVE && job->twist == TWIST_NIGHT_DROP && job->dest == station) {
            xs[n] = job->drop_x; ys[n] = job->drop_y; n++;
        }
    }
    return n;
}

/* ---- words ---- */

void job_title(int j, char* out, int size) { job_title_of(job_get(j), out, size); }

void job_title_of(const Job* job, char* out, int size) {
    if (!job) { out[0] = '\0'; return; }
    switch (job->kind) {
        case JOB_CULL:
            snprintf(out, (size_t)size, "Put down %d %s in the %s", job->needed, foe_plural(job->foe_kind),
                     passage_name(job->station, job->group));
            break;
        case JOB_DELIVER:
            snprintf(out, (size_t)size, "Deliver %s to %s", job->item, person_name(job->other));
            break;
        case JOB_FETCH:
            snprintf(out, (size_t)size, "Collect %s from %s", job->item, person_name(job->other));
            break;
        case JOB_PASSENGER:
            snprintf(out, (size_t)size, "Fly %s to %s", person_name(job->giver), geo_station(job->dest)->name);
            break;
        case JOB_RECOVER:
            snprintf(out, (size_t)size, "Recover %s, %d levels down", job->item, job->needed);   // where: in the pitch
            break;
        case JOB_WANTED:
            snprintf(out, (size_t)size, "Find %s for %s", job->item, person_name(job->giver));
            break;
    }
    if (job->twist == TWIST_NIGHT_DROP)
        snprintf(out, (size_t)size, "Drop %s in the %s after dark", job->item,
                 station_map_area_name_in(job->dest, job->drop_x, job->drop_y));
    if (job->twist == TWIST_RUSH && strlen(out) + 12 < (size_t)size) strcat(out, " (3 days)");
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
        case JOB_PASSENGER:
            where(job->giver, place, sizeof(place));
            if (!job->sprung) snprintf(out, (size_t)size, "Meet %s in %s.", person_name(job->giver), place);
            else snprintf(out, (size_t)size, "%s is with you. Land at %s.", person_name(job->giver),
                          geo_station(job->dest)->name);
            break;
        case JOB_RECOVER:
            snprintf(out, (size_t)size, "Down to level %d of the %s: one of them there has %s.", job->needed,
                     passage_name(job->station, job->group), job->item);
            break;
        case JOB_WANTED:
            where(job->giver, place, sizeof(place));
            if (wanted_have(job)) snprintf(out, (size_t)size, "You have one. Take it to %s in %s.", person_name(job->giver), place);
            else snprintf(out, (size_t)size, "Find %s. Foes drop them, deeper down more often.", job->item);
            break;
    }
    if (job->twist == TWIST_NIGHT_DROP && job->state == JOB_ACTIVE)
        snprintf(out, (size_t)size, "Leave it at the marked spot in the %s, %s, after dark.",
                 station_map_area_name_in(job->dest, job->drop_x, job->drop_y), geo_station(job->dest)->name);
    if (job->twist == TWIST_RUSH) {
        int left = job->due_day - clock_day();
        size_t len = strlen(out);
        if (job->state == JOB_POSTED) snprintf(out + len, (size_t)size - len, " Within %d days.", JOB_RUSH_DAYS);
        else if (left > 0) snprintf(out + len, (size_t)size - len, " %d day%s left.", left + 1, left ? "s" : "");
        else snprintf(out + len, (size_t)size - len, " Today, or never.");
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

int job_person_gruff(int person) {
    const Person* p = people_get(person);
    return !p || p->faction == FACTION_BLACK_MARKET || p->faction == FACTION_PIRATES ||
           p->liking < JOB_LIKING_FOR_WARMTH;
}

void job_pitch(int j, char* out, int size) {
    const Job* job = job_get(j);
    if (!job) { out[0] = '\0'; return; }
    char place[96];
    int gruff = job_person_gruff(job->giver);
    switch (job->kind) {
        case JOB_CULL:
            if (gruff)
                snprintf(out, (size_t)size, "There are %s all through the %s, and nobody can get through. "
                         "Put down %d of them and there's %d in it for you.",
                         foe_plural(job->foe_kind), passage_name(job->station, job->group), job->needed, job->reward);
            else
                snprintf(out, (size_t)size, "We've got %s all through the %s, and folks can't get through. "
                         "Could you thin them out for us? %d of them would make all the difference, and there's %d in it for you.",
                         foe_plural(job->foe_kind), passage_name(job->station, job->group), job->needed, job->reward);
            break;
        case JOB_DELIVER:
            if (job->twist == TWIST_NIGHT_DROP) {
                snprintf(out, (size_t)size, gruff
                         ? "I need %s left in the %s on %s. After dark, when nobody's about, "
                           "and don't wait around for whoever picks it up. %d for it."
                         : "Would you leave %s in the %s on %s for me? After dark, when it's quiet, "
                           "and no need to wait for whoever collects it. %d for your trouble.", job->item,
                         station_map_area_name_in(job->dest, job->drop_x, job->drop_y),
                         geo_station(job->dest)->name, job->reward);
                break;
            }
            where(job->other, place, sizeof(place));
            snprintf(out, (size_t)size, gruff ? "I need %s taken to %s, in %s. Don't open it. %d on delivery."
                                              : "Could you take %s to %s, in %s, for me? They're expecting it. %d when it's there, and thank you.",
                     job->item, person_name(job->other), place, job->reward);
            break;
        case JOB_PASSENGER: {
            const Person* g = people_get(job->giver);
            if (g && g->away && job->dest == g->from_station)
                snprintf(out, (size_t)size, "I've been away long enough. Could you fly me home to %s? "
                         "I'll follow you to your ship. %d when we land.", geo_station(job->dest)->name, job->reward);
            else
                snprintf(out, (size_t)size, "I need to get to %s. Take me in your ship and I'll follow you aboard. "
                         "%d when we land.", geo_station(job->dest)->name, job->reward);
            break;
        }
        case JOB_FETCH:
            where(job->other, place, sizeof(place));
            snprintf(out, (size_t)size, gruff ? "%s in %s is holding %s for me. Bring it back and it's %d."
                                              : "%s in %s is holding %s for me. Would you bring it back here? %d for the trouble, and my thanks.",
                     person_name(job->other), place, job->item, job->reward);
            break;
        case JOB_WANTED:
            snprintf(out, (size_t)size, gruff
                     ? "I want %s. Find me one and it's %d. More than any trader pays."
                     : "I've been looking everywhere for %s. If you come across one, I'd pay %d for it, "
                       "a good deal more than a trader would.", job->item, job->reward);
            break;
        case JOB_RECOVER:
            snprintf(out, (size_t)size, gruff
                     ? "I lost %s down in the %s, level %d. Something down there has it now. Bring it back and it's %d."
                     : "I dropped %s down in the %s, level %d, and I didn't dare go back for it. One of the things "
                       "down there will have it now. If you could bring it back, there's %d in it, and I'd be ever so grateful.",
                     job->item, passage_name(job->station, job->group), job->needed, job->reward);
            break;
    }
    if (job->twist == TWIST_RUSH) {
        size_t len = strlen(out);
        snprintf(out + len, (size_t)size - len, gruff ? " And I need it done in %d days, not a day more."
                                                      : " I'm afraid I need it within %d days, though.", JOB_RUSH_DAYS);
    }
}

/* ---- the journal's list of things to do ---- */

int job_checklist(const Job* job, int finished, char lines[][JOB_STEP_TEXT], int done[], int max) {
    int n = 0;
    char place[96];
#define STEP(ok, ...) do { if (n < max) { snprintf(lines[n], JOB_STEP_TEXT, __VA_ARGS__); done[n] = (ok) || finished; n++; } } while (0)
    int ready = job->state == JOB_READY;
    char due[48] = "";
    if (job->twist == TWIST_RUSH && !finished)
        snprintf(due, sizeof(due), " By the end of day %d.", job->due_day + 1);
    switch (job->kind) {
        case JOB_DELIVER:
            STEP(1, "Take %s from %s.", job->item, person_name(job->giver));
            if (job->twist == TWIST_AMBUSH && job->sprung) STEP(1, "Get past whoever was waiting for me.");
            if (job->twist == TWIST_NIGHT_DROP)
                STEP(0, "Leave it at the marked spot in the %s, %s, after dark.%s",
                     station_map_area_name_in(job->dest, job->drop_x, job->drop_y), geo_station(job->dest)->name, due);
            else {
                where(job->other, place, sizeof(place));
                STEP(0, "Hand it to %s in %s.%s", person_name(job->other), place, due);
            }
            break;
        case JOB_FETCH:
            where(job->other, place, sizeof(place));
            STEP(ready, "Collect %s from %s in %s.%s", job->item, person_name(job->other), place, ready ? "" : due);
            if (job->twist == TWIST_AMBUSH && job->sprung) STEP(1, "Get past whoever was waiting for me.");
            where(job->giver, place, sizeof(place));
            STEP(0, "Bring it back to %s in %s.%s", person_name(job->giver), place, ready ? due : "");
            break;
        case JOB_CULL:
            STEP(ready, "%c%s down in the %s: %d of %d.", foe_plural(job->foe_kind)[0] - 32, foe_plural(job->foe_kind) + 1,
                 passage_name(job->station, job->group), finished || ready ? job->needed : job->killed, job->needed);
            where(job->giver, place, sizeof(place));
            STEP(0, "Report back to %s in %s.", person_name(job->giver), place);
            break;
        case JOB_PASSENGER:
            where(job->giver, place, sizeof(place));
            STEP(job->sprung, "Meet %s in %s.", person_name(job->giver), place);
            STEP(0, "Fly them to %s.", geo_station(job->dest)->name);
            break;
        case JOB_WANTED:
            STEP(finished || wanted_have(job), "Find %s.", job->item);
            where(job->giver, place, sizeof(place));
            STEP(0, "Bring it to %s in %s.", person_name(job->giver), place);
            break;
        case JOB_RECOVER:
            STEP(ready, "Go down to level %d of the %s.", job->needed, passage_name(job->station, job->group));
            STEP(ready, "Find %s on one of them down there.", job->item);
            where(job->giver, place, sizeof(place));
            STEP(0, "Bring it back to %s in %s.", person_name(job->giver), place);
            break;
    }
#undef STEP
    return n;
}
