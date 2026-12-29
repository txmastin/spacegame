#include "session.h"
#include "story.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "credits.h"
#include "foe.h"
#include "emote.h"
#include "geo.h"
#include "journal.h"
#include "people.h"
#include "station_map.h"
#include "world.h"

#define S (&world.story)

static int changed = 0;
static int fight_wanted = 0;   // someone squared up to you: the station starts it

int story_take_changed(void) {
    int c = changed;
    changed = 0;
    return c;
}

static Person* cast_person(Cast c) {
    if (S->cast[c] < 0) return NULL;
    Person* p = people_get(S->cast[c]);
    return p && p->alive ? p : NULL;
}

static int district_named(const char* name) {
    for (int d = 0; d < GEO_DISTRICT_COUNT; d++)
        if (!strcmp(geo_district(d)->name, name)) return d;
    return -1;
}

int story_is_cast(int person) {
    for (int c = 0; c < CAST_COUNT; c++)
        if (person >= 0 && S->cast[c] == person) return 1;
    return 0;
}

static Cast cast_of(int person) {
    for (int c = 0; c < CAST_COUNT; c++)
        if (person >= 0 && S->cast[c] == person) return (Cast)c;
    return CAST_COUNT;
}

/* ================= Regretful Merchant =================

   Vector Crane sold an antique power system to a stranger from Meridian,
   and wants it back. */

enum { RM_UNMET, RM_HEARD, RM_TOLD, RM_ON, RM_ERRAND, RM_HAVE, RM_DONE };
// SCARED and SLUNK are no more (he fights now); kept so the numbers stay put.
enum { RAT_NONE, RAT_WHO, RAT_STRANGER, RAT_TOLD, RAT_SCARED, RAT_SLUNK, RAT_SQUARING, RAT_BEATEN };

#define FOE_GROUP_STORY 121   // a story's one-off opponent: nobody else's fight
enum { HZ_NONE, HZ_SAVING, HZ_FAVOR, HZ_DIRTY, HZ_PRICED };

#define RAT_FEE     40
#define SHELF_PRICE 400   // the power system on Hazel's shelf: not for sale
#define HAZEL_PRICE 250
#define VECTOR_PAYS 500

// The trash of Meridian, one antique per district.
static const struct { const char* district; const char* antique; } TRASH[] = {
    { "Exchange",     "a tarnished brass sextant" },
    { "Old Spire",    "a cracked prayer lamp" },
    { "Lantern Deck", "a pre-Belt fuse box" },
};
#define TRASH_COUNT ((int)(sizeof(TRASH) / sizeof(TRASH[0])))
#define TRASH_ALL   ((1 << TRASH_COUNT) - 1)

static int found_count(void) {
    int n = 0;
    for (int i = 0; i < TRASH_COUNT; i++) n += (S->rm_found >> i) & 1;
    return n;
}

// The lead to Hazel: the Ship Rat gave it, or showed you, or you found her.
static int knows_hazel(void) {
    return S->rm_rat == RAT_TOLD || S->rm_rat == RAT_BEATEN || S->rm_rat == RAT_SLUNK || S->rm_hazel > HZ_NONE;
}

/* ---- the cast, put in place ---- */

// A free floor tile close to (x, y), on `station`, nobody on it.
static int spot_near(int station, int x, int y, int* ox, int* oy) {
    int was = station_map_current();
    station_map_set_current(station);
    int found = 0;
    for (int r = 2; r <= 4 && !found; r++)
        for (int dy = -r; dy <= r && !found; dy++)
            for (int dx = -r; dx <= r && !found; dx++) {
                int tx = x + dx, ty = y + dy;
                if ((dx > -r && dx < r && dy > -r && dy < r)) continue;   // the ring only
                if (!station_map_walkable(tx, ty) || station_map_keep_clear(tx, ty)) continue;
                if (station_map_district_at(tx, ty) < 0 || station_map_building_at(tx, ty) >= 0) continue;
                if (people_at(station, tx, ty) >= 0) continue;
                *ox = tx; *oy = ty;
                found = 1;
            }
    station_map_set_current(was);
    return found;
}

// Whoever keeps the counter for `dest` in `district`.
static int keeper_of(int district, StationDest dest) {
    const DistrictDef* d = geo_district(district);
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (p->district != district || p->work < 0) continue;
        const Building* b = station_map_building_in(d->station, p->work);
        if (b && b->dest == dest) return i;
    }
    return -1;
}

static void recast(int person, const char* name, const char* title) {
    Person* p = people_get(person);
    if (!p) return;
    snprintf(p->name, sizeof(p->name), "%s", name);
    if (title) snprintf(p->title, sizeof(p->title), "%s", title);
}

void story_init(void) {
    memset(S, 0, sizeof(*S));
    for (int c = 0; c < CAST_COUNT; c++) S->cast[c] = -1;

    S->cast[CAST_VECTOR] = (short)keeper_of(district_named("Foundry Row"), DEST_OUTFITTER);
    S->cast[CAST_HAZEL]  = (short)keeper_of(district_named("Lantern Deck"), DEST_OUTFITTER);
    recast(S->cast[CAST_VECTOR], "Vector Crane", NULL);
    recast(S->cast[CAST_HAZEL], "Hazel Vance", NULL);

    // Estelle: one of Drift End's, where the pirates fence their goods.
    int drift = district_named("Drift End");
    for (int i = 0; i < people_count(); i++) {
        Person* p = people_get(i);
        if (p->district != drift || p->work >= 0 || !p->alive || story_is_cast(i)) continue;
        S->cast[CAST_ESTELLE] = (short)i;
        recast(i, "Estelle Pirate", "");   // no title: her name says enough
        break;
    }
}

/* ---- the Ship Rat: made for the story, gone when he's done ---- */

static void rat_spawn(void) {
    if (S->cast[CAST_SHIP_RAT] >= 0) return;
    int spire = district_named("Old Spire");
    int station = geo_district(spire)->station;
    int was = station_map_current();
    station_map_set_current(station);
    int tx, ty, has_tram = station_map_arrival(spire, DEST_TRAM, &tx, &ty);
    station_map_set_current(was);
    int x, y;
    if (!has_tram || !spot_near(station, tx, ty, &x, &y)) return;
    S->cast[CAST_SHIP_RAT] = (short)people_add(station, spire, "Ship Rat", "in a yellow vest", x, y);
}

static void rat_gone(void) {
    if (S->cast[CAST_SHIP_RAT] < 0) return;
    people_remove(S->cast[CAST_SHIP_RAT]);
    S->cast[CAST_SHIP_RAT] = -1;
    S->rat_leaving = 0;
    changed = 1;
}

/* A scene's walking beats: done when whoever is walking gets there (or
   can't, after a while). */
static int   scene_ready = 0;
static float scene_waited = 0.0f;
static int scene_walking_beat(void);

void story_tick(float dt) {
    // Saves from before she lost her title ("Estelle Pirate, Pirate").
    Person* her = cast_person(CAST_ESTELLE);
    if (her && her->title[0]) her->title[0] = '\0';

    if (!scene_walking_beat() || scene_ready) return;
    scene_waited += dt;
    Person* es = cast_person(CAST_ESTELLE);
    float fx, fy;
    Facing facing;
    int moving;
    if (!es || es->station != station_map_current() || scene_waited > 10.0f ||
        (people_draw_spot(S->cast[CAST_ESTELLE], &fx, &fy, &facing, &moving) && !moving &&
         (int)(fx + 0.5f) == es->day_x && (int)(fy + 0.5f) == es->day_y))
        scene_ready = 1;
}

/* ---- looks ---- */

int story_look(int person, Appearance* look) {
    switch (cast_of(person)) {
        case CAST_VECTOR:     // old, and looks it
            look->flags |= APPEAR_SILVER_HAIR;
            return 1;
        case CAST_SHIP_RAT:   // young, in a yellow vest
            look->head = LOOK_CADET;
            look->body = LOOK_ENGINEER;
            look->outfit_hue = 12;
            look->hair_hue = 0;
            return 1;
        case CAST_ESTELLE:    // silver hair up, a captain's coat
            look->head = LOOK_MEDIC;
            look->body = LOOK_CAPTAIN;
            look->skin = 2;
            look->hair_hue = look->outfit_hue = 0;
            look->flags = APPEAR_SILVER_HAIR;
            return 1;
        default:
            return 0;
    }
}

/* ---- Estelle's entrance ---- */

// A free floor tile in `b` near where customers stand, not theirs.
static int shop_floor(int station, const Building* b, int* ox, int* oy) {
    int was = station_map_current();
    station_map_set_current(station);
    int best = 1 << 20, found = 0;
    for (int y = b->y0 + 1; y < b->y1; y++)
        for (int x = b->x0 + 1; x < b->x1; x++) {
            if (x == b->arrive_x && y == b->arrive_y) continue;
            if (x == b->keeper_x && y == b->keeper_y) continue;
            if (!station_map_walkable(x, y) || people_at(station, x, y) >= 0) continue;
            if (y < b->arrive_y) continue;   // not behind the counter
            int d = abs(x - b->arrive_x) * 2 + abs(y - b->arrive_y);
            if (d < best) { best = d; *ox = x; *oy = y; found = 1; }
        }
    station_map_set_current(was);
    return found;
}

static void estelle_comes_in(void) {
    Person* hz = cast_person(CAST_HAZEL);
    if (!hz || hz->work < 0 || !cast_person(CAST_ESTELLE)) return;
    const Building* b = station_map_building_in(hz->station, hz->work);
    int x, y;
    if (!b || !shop_floor(hz->station, b, &x, &y)) return;
    people_visit(S->cast[CAST_ESTELLE], hz->station, x, y);
    people_walk_from(S->cast[CAST_ESTELLE], b->door_x, b->door_y);
}

static void estelle_goes_out(void) {
    Person* hz = cast_person(CAST_HAZEL);
    Person* es = cast_person(CAST_ESTELLE);
    if (!hz || !es || hz->work < 0 || !es->away) return;
    const Building* b = station_map_building_in(hz->station, hz->work);
    int x, y;
    if (b && spot_near(hz->station, b->door_x + b->door_dx * 3, b->door_y + b->door_dy * 3, &x, &y))
        people_set_spot(S->cast[CAST_ESTELLE], x, y);
}

void story_daily(void) {
    // The Ship Rat's part is over: told you, or led you there, or the job's done.
    if (S->cast[CAST_SHIP_RAT] >= 0 &&
        (S->rm_rat == RAT_TOLD || S->rm_rat == RAT_BEATEN || S->rm >= RM_HAVE))
        rat_gone();
    Person* es = cast_person(CAST_ESTELLE);
    if (es && es->away && !S->scene) people_travel_to(S->cast[CAST_ESTELLE], es->from_station);
}

/* ---- talking ---- */

enum {
    // Vector
    OPT_V_PLACE, OPT_V_SIGH, OPT_V_OFFER, OPT_V_CLUE, OPT_V_RETURN,
    // the Ship Rat
    OPT_R_ASK, OPT_R_ME, OPT_R_PAY, OPT_R_THREATEN, OPT_R_GLOWER, OPT_R_FIGHT,
    // Hazel
    OPT_H_ASK, OPT_H_FAVOR, OPT_H_HOW, OPT_H_YES, OPT_H_NO, OPT_H_BACK, OPT_H_ANTIQUES, OPT_H_DEAL,
    // a scene going on
    OPT_SCENE_ON
};

static const char* const OPT_TEXT[] = {
    [OPT_V_PLACE]     = "What can you tell me about Foundry Row?",
    [OPT_V_SIGH]      = "What is making you sigh like that?",
    [OPT_V_OFFER]     = "I could go find it for you.",
    [OPT_V_CLUE]      = "Any information that could help me find the power system?",
    [OPT_V_RETURN]    = "I've found your power system.",
    [OPT_R_ASK]       = "I'm looking for antique ship parts. Do you know where I could find any of those?",
    [OPT_R_ME]        = "I'm asking. Someone told me you might know where an antique power system might be.",
    [OPT_R_PAY]       = "There's a finder's fee in it for you. (40 cr)",
    [OPT_R_THREATEN]  = "You're going to know me after I'm through with you.",
    [OPT_R_GLOWER]    = "(Stay silent, and glower.)",
    [OPT_R_FIGHT]     = "...",
    [OPT_H_ASK]       = "Do you have any antique ship parts?",
    [OPT_H_FAVOR]     = "What kind of a favor?",
    [OPT_H_HOW]       = "How do I do that?",
    [OPT_H_YES]       = "Yes.",
    [OPT_H_NO]        = "I don't think so.",
    [OPT_H_BACK]      = "Okay, I'll be back.",
    [OPT_H_ANTIQUES]  = "Here you go, I've found your antiques.",
    [OPT_H_DEAL]      = "Deal. (250 cr)",
    [OPT_SCENE_ON]    = "...",
};

/* The scene at Hazel's counter, once you've paid: Estelle Pirate comes in
   for the power system. Lines, and walking you watch happen: the dialogue
   box stands aside while she comes in and goes out. */
enum { BEAT_LINE, BEAT_WALK_IN, BEAT_WALK_OUT };
static const struct { int kind; const char* speaker; const char* line; int mood; } SCENE[] = {
    { BEAT_WALK_IN,  NULL, NULL, MOOD_NONE },
    { BEAT_LINE,     "Estelle Pirate", "I'm here for that antique power system.", MOOD_NONE },
    { BEAT_LINE,     "Hazel Vance",    "I'm afraid that one has already been sold. Can I interest you in some other antiques? I have some nice new stock.", MOOD_NONE },
    { BEAT_LINE,     "Estelle Pirate", "Who did you sell it to?", MOOD_NONE },
    { BEAT_LINE,     "Hazel Vance",    "I don't disclose my clients.", MOOD_BAD },
    { BEAT_LINE,     "Estelle Pirate", "Hmph.", MOOD_NEUTRAL },
    { BEAT_WALK_OUT, NULL, NULL, MOOD_NONE },
    { BEAT_LINE,     "Hazel Vance",    "I'd leave the station if I were you, don't want word to get around that you have that. Estelle's a tough lady.", MOOD_NEUTRAL },
};
#define SCENE_BEATS ((int)(sizeof(SCENE) / sizeof(SCENE[0])))

static int scene_walking_beat(void) {
    return S->scene > 0 && S->scene <= SCENE_BEATS && SCENE[S->scene - 1].kind != BEAT_LINE;
}

int story_scene_walking(void) { return scene_walking_beat(); }

static void say_beat(StoryReply* out) {
    int b = S->scene - 1;
    snprintf(out->text, sizeof(out->text), "%s", SCENE[b].line);
    if (!strcmp(SCENE[b].speaker, "Estelle Pirate")) {
        out->other = S->cast[CAST_ESTELLE];   // she's in the shop
        out->mood_other = SCENE[b].mood;
        snprintf(out->speaker, sizeof(out->speaker), "%s", SCENE[b].speaker);
    } else {
        out->mood_them = SCENE[b].mood;      // Hazel speaks as herself: the screen is hers
    }
}

// Starts beat `beat` (from 1): a walk sets off, a line is said.
static void start_beat(int beat, StoryReply* out) {
    S->scene = (unsigned char)beat;
    scene_ready = 0;
    scene_waited = 0.0f;
    if (SCENE[beat - 1].kind == BEAT_WALK_IN)       estelle_comes_in();
    else if (SCENE[beat - 1].kind == BEAT_WALK_OUT) estelle_goes_out();
    else                                            say_beat(out);
}

int story_scene_next(StoryReply* out) {
    memset(out, 0, sizeof(*out));
    out->other = -1;
    if (!scene_walking_beat() || !scene_ready) return 0;
    start_beat(S->scene + 1, out);
    changed = 1;
    return 1;
}

const char* story_greeting(int person, int* mood) {
    *mood = MOOD_NONE;
    switch (cast_of(person)) {
        case CAST_VECTOR:
            if (S->rm == RM_UNMET) return "Come in, come in. Have a look around. Don't mind me.";
            if (S->rm == RM_DONE)  { *mood = MOOD_GOOD; return "My friend! Come in. It's still running, you know. Purrs like a cat."; }
            if (S->rm >= RM_ON)    return "Any luck out there?";
            return NULL;
        case CAST_SHIP_RAT:
            if (S->rm_rat == RAT_BEATEN) { *mood = MOOD_BAD; return "I told you everything! Leave me alone."; }
            return NULL;
        case CAST_HAZEL:
            if (S->rm == RM_HAVE || S->rm == RM_DONE) return "Hm. Still on the station, I see.";
            return NULL;
        case CAST_ESTELLE: {
            const Person* es = cast_person(CAST_ESTELLE);
            *mood = MOOD_NEUTRAL;
            if (es && es->away) return "Do I know you, darling? No. I don't think I do.";
            return "Estelle Pirate. That's pee-RAT. It's French.";
        }
        default:
            return NULL;
    }
}

int story_only(int person) {
    Cast c = cast_of(person);
    if (c == CAST_HAZEL && S->scene) return 1;
    if (c == CAST_SHIP_RAT && (S->rm_rat == RAT_SQUARING || S->rm_rat == RAT_BEATEN)) return 1;
    if (c == CAST_ESTELLE && cast_person(CAST_ESTELLE) && cast_person(CAST_ESTELLE)->away) return 1;
    return 0;
}

// Vector's own opener stands in for the usual question, till it's asked.
int story_hides_place(int person) { return cast_of(person) == CAST_VECTOR && S->rm == RM_UNMET; }

int story_options(int person, int ids[], const char* text[], int max) {
    int n = 0;
#define OFFER(id) do { if (n < max) { ids[n] = (id); text[n] = OPT_TEXT[id]; n++; } } while (0)
    switch (cast_of(person)) {
        case CAST_VECTOR:
            if (S->rm == RM_UNMET) OFFER(OPT_V_PLACE);   // asked once, it's done
            if (S->rm == RM_HEARD) OFFER(OPT_V_SIGH);
            if (S->rm == RM_TOLD)  OFFER(OPT_V_OFFER);
            if (S->rm >= RM_ON && S->rm < RM_HAVE) OFFER(OPT_V_CLUE);
            if (S->rm == RM_HAVE)  OFFER(OPT_V_RETURN);
            break;
        case CAST_SHIP_RAT:
            if (S->rm < RM_ON || S->rm >= RM_HAVE) break;
            if (S->rm_rat == RAT_NONE)     OFFER(OPT_R_ASK);
            if (S->rm_rat == RAT_WHO)      OFFER(OPT_R_ME);
            if (S->rm_rat == RAT_STRANGER) { OFFER(OPT_R_PAY); OFFER(OPT_R_THREATEN); OFFER(OPT_R_GLOWER); }
            if (S->rm_rat == RAT_SQUARING) OFFER(OPT_R_FIGHT);
            break;
        case CAST_HAZEL:
            if (S->scene) { if (!scene_walking_beat()) OFFER(OPT_SCENE_ON); break; }
            if (S->rm == RM_ON) {
                if (S->rm_hazel == HZ_NONE)   OFFER(OPT_H_ASK);
                if (S->rm_hazel == HZ_SAVING) OFFER(OPT_H_FAVOR);
                if (S->rm_hazel == HZ_FAVOR)  OFFER(OPT_H_HOW);
                if (S->rm_hazel == HZ_DIRTY)  { OFFER(OPT_H_YES); OFFER(OPT_H_NO); }
            }
            if (S->rm == RM_ERRAND && S->rm_hazel < HZ_PRICED && found_count() == TRASH_COUNT) OFFER(OPT_H_ANTIQUES);
            if (S->rm == RM_ERRAND && found_count() < TRASH_COUNT) OFFER(OPT_H_BACK);
            if (S->rm == RM_ERRAND && S->rm_hazel == HZ_PRICED) OFFER(OPT_H_DEAL);
            break;
        default:
            break;
    }
#undef OFFER
    return n;
}

static void say(StoryReply* out, const char* text) {
    snprintf(out->text, sizeof(out->text), "%s", text);
}

static void like_more(Cast c, int by) {
    Person* p = cast_person(c);
    if (!p) return;
    int l = p->liking + by;
    p->liking = (unsigned char)(l > 100 ? 100 : l < 0 ? 0 : l);
}


int story_choose(int person, int id, StoryReply* out) {
    memset(out, 0, sizeof(*out));
    out->other = -1;
    changed = 1;
    switch (id) {
        /* ---- Vector ---- */
        case OPT_V_PLACE:
            say(out, "The Foundry District is one of the best places in the Belt for treasure hunters. "
                     "Shops around here stock rare ship components, vintage weapons, relics that remind you "
                     "of home. Talk to the right person and you can find pretty much anything. "
                     "Well, almost anything . . .");
            out->mood_them = MOOD_NEUTRAL;
            out->late = 1;   // the sigh, once he's said it
            if (S->rm == RM_UNMET) S->rm = RM_HEARD;
            return 1;
        case OPT_V_SIGH:
            say(out, "Last week, I sold an antique power system to a traveler from Meridian Station. I thought "
                     "I didn't need it anymore, so why hold onto it. Well, I'm realizing that I might need it "
                     "more than I thought. I can't leave the shop unattended, though.");
            S->rm = RM_TOLD;
            return 1;
        case OPT_V_OFFER:
            say(out, "Could you? That would be much appreciated. Bring it back to me, and I'll pay you whatever "
                     "it cost to obtain, plus a little extra for your troubles.");
            S->rm = RM_ON;
            rat_spawn();   // now there's someone to find
            out->mood_them = MOOD_GOOD;
            journal_add("Vector Crane, who keeps the Outfitter in Foundry Row, sold an antique power system "
                        "to a traveler from Meridian last week, and wants it back. I said I'd find it.");
            return 1;
        case OPT_V_CLUE:
            say(out, "I sold it to a shifty-looking young fellow. He was wearing a yellow vest. "
                     "Seemed pretty desperate to have it for some reason.");
            if (!S->rm_asked)
                journal_add("Vector says the buyer was a shifty young fellow in a yellow vest, "
                            "desperate to have it. From Meridian.");
            S->rm_asked = 1;
            return 1;
        case OPT_V_RETURN:
            say(out, "You did! Thank you so much. When you get to my age, it may surprise you how much some "
                     "small things can mean to you. When it gets down to it, all you really have is your memories.");
            S->rm = RM_DONE;
            rat_gone();
            out->mood_them = out->mood_you = MOOD_GOOD;
            credits_add(VECTOR_PAYS);
            snprintf(out->notice, sizeof(out->notice), "Vector Crane pays you %d cr.", VECTOR_PAYS);
            like_more(CAST_VECTOR, 25);
            journal_add("Gave Vector his power system back. He held it like it was made of glass, "
                        "and paid me %d cr.", VECTOR_PAYS);
            return 1;

        /* ---- the Ship Rat ---- */
        case OPT_R_ASK:
            say(out, "Who's askin'?");
            out->mood_them = MOOD_NEUTRAL;
            S->rm_rat = RAT_WHO;
            return 1;
        case OPT_R_ME:
            say(out, "I don't know you.");
            out->mood_them = MOOD_BAD;
            S->rm_rat = RAT_STRANGER;
            return 1;
        case OPT_R_PAY:
            if (!credits_spend(RAT_FEE)) {
                say(out, "Then you've got nothing I want.");
                snprintf(out->notice, sizeof(out->notice), "You don't have %d cr.", RAT_FEE);
                out->mood_you = MOOD_BAD;
                return 1;
            }
            say(out, "There's a merchant in Lantern Deck who asked me to source an antique power system. "
                     "I don't know who the buyer is, though.");
            S->rm_rat = RAT_TOLD;
            out->mood_them = MOOD_GOOD;
            snprintf(out->notice, sizeof(out->notice), "You hand over %d cr.", RAT_FEE);
            journal_add("Paid the Ship Rat by the Old Spire tram %d cr. He says a merchant in Lantern Deck "
                        "had him find an antique power system. The Outfitter there, I'd bet.", RAT_FEE);
            return 1;
        case OPT_R_THREATEN:
        case OPT_R_GLOWER:
            say(out, id == OPT_R_THREATEN ? "What do you mean by that, weirdo? Fine. Let's see what you've got."
                                          : "What're you staring at? You want trouble? Fine.");
            S->rm_rat = RAT_SQUARING;
            out->mood_them = MOOD_BAD;
            return 1;
        case OPT_R_FIGHT:
            fight_wanted = 1;   // the station starts it, once the talking's over
            return 0;

        /* ---- Hazel ---- */
        case OPT_H_ASK:
            say(out, "I have an antique power system in stock, but I'm saving it for a very special buyer. "
                     "If you do me a favor, I might sell it to you.");
            S->rm_hazel = HZ_SAVING;
            journal_add("Hazel Vance, at the Lantern Deck Outfitter, has an antique power system. "
                        "She's saving it for someone, but might sell it to me for a favor.");
            return 1;
        case OPT_H_FAVOR:
            say(out, "I haven't had time to do any sourcing of components lately. "
                     "Get me some new stuff and I'll sell you what I have.");
            S->rm_hazel = HZ_FAVOR;
            return 1;
        case OPT_H_HOW:
            say(out, "Are you willing to get a little dirty?");
            S->rm_hazel = HZ_DIRTY;
            return 1;
        case OPT_H_YES:
        case OPT_H_NO:
            say(out, id == OPT_H_YES
                ? "Look in the trash cans around Meridian Station and bring me what you find. "
                  "One being's trash is another's antique."
                : "That might be a problem. I need you to look in the trash cans around Meridian Station "
                  "and bring me what you find. One being's trash is another's antique.");
            S->rm = RM_ERRAND;
            out->mood_them = id == OPT_H_YES ? MOOD_GOOD : MOOD_NEUTRAL;
            journal_add("Hazel wants me to go through the trash cans of Meridian, one in each district: "
                        "Exchange, Old Spire and Lantern Deck. One man's trash, she says.");
            return 1;
        case OPT_H_BACK:
            return 0;
        case OPT_H_ANTIQUES:
            say(out, "Ooh, this is some nice stuff! I'll give you a discount. How's 250 credits sound?");
            S->rm_hazel = HZ_PRICED;
            out->mood_them = MOOD_GOOD;
            return 1;
        case OPT_H_DEAL:
            if (!credits_spend(HAZEL_PRICE)) {
                say(out, "When you've got the 250, it's yours. Not before.");
                out->mood_them = MOOD_BAD;
                return 1;
            }
            S->rm = RM_HAVE;
            journal_add("Bought the power system from Hazel for %d cr. And not a moment too soon.", HAZEL_PRICE);
            snprintf(out->notice, sizeof(out->notice), "You pay Hazel %d cr.", HAZEL_PRICE);
            out->mood_you = MOOD_GOOD;
            start_beat(1, out);   // someone's coming in
            return 1;
        case OPT_SCENE_ON:
            if (S->scene >= SCENE_BEATS) {
                S->scene = 0;
                journal_add("An old pirate came into Hazel's asking for the power system, just after I'd paid. "
                            "Estelle, Hazel called her. Hazel thinks I should get off the station.");
                return 0;
            }
            start_beat(S->scene + 1, out);
            return 1;
        default:
            changed = 0;
            (void)person;
            return 1;
    }
}

const char* story_parting(int person) {
    if (cast_of(person) == CAST_VECTOR && S->rm >= RM_ON && S->rm < RM_DONE)
        return "I really appreciate your helping out an old man.";
    return NULL;
}

int story_marker(int person) {
    switch (cast_of(person)) {
        case CAST_VECTOR:
            if (S->rm < RM_ON) return 0;
            if (S->rm == RM_HAVE) return 1;
            return -1;
        case CAST_SHIP_RAT:
            return S->rm == RM_ON && S->rm_asked && (S->rm_rat < RAT_TOLD || S->rm_rat == RAT_SQUARING) ? 1 : -1;
        case CAST_HAZEL:
            if (S->rm == RM_ON && knows_hazel()) return 1;
            if (S->rm == RM_ERRAND && found_count() == TRASH_COUNT) return 1;
            return -1;
        default:
            return -1;
    }
}

/* ---- trash cans ---- */

int story_search_bin(int station, int district, char* msg, int size) {
    int which = -1;
    for (int i = 0; i < TRASH_COUNT; i++)
        if (district >= 0 && district == district_named(TRASH[i].district)) which = i;
    (void)station;
    if (S->rm != RM_ERRAND || which < 0) {
        snprintf(msg, (size_t)size, "Just trash.");
        return 0;
    }
    if (S->rm_found & (1 << which)) {
        snprintf(msg, (size_t)size, "Nothing else worth keeping in this district's trash.");
        return 0;
    }
    S->rm_found |= (unsigned char)(1 << which);
    changed = 1;
    snprintf(msg, (size_t)size, "You dig through the trash and find %s. (%d of %d)",
             TRASH[which].antique, found_count(), TRASH_COUNT);
    journal_add("Dug %s out of a trash can in %s.", TRASH[which].antique, TRASH[which].district);
    return 1;
}

/* ---- for the journal and the inventory ---- */

int story_active_count(void) { return S->rm >= RM_ON && S->rm < RM_DONE ? 1 : 0; }

void story_active_title(int i, char* out, int size) {
    (void)i;
    snprintf(out, (size_t)size, "Regretful Merchant  (%d cr)", VECTOR_PAYS);
}

int story_active_steps(int i, char steps[][STORY_STEP_TEXT], int done[], int max) {
    (void)i;
    int n = 0;
#define STEP(d, ...) do { if (n < max) { snprintf(steps[n], STORY_STEP_TEXT, __VA_ARGS__); done[n++] = (d); } } while (0)
    if (S->rm_asked)
        STEP(knows_hazel(), "Find the young fellow in the yellow vest on Meridian, who bought Vector's power system.");
    else
        STEP(knows_hazel(), "Find the traveler from Meridian who bought Vector's antique power system.");
    if (knows_hazel()) {
        if (S->rm >= RM_ERRAND) {
            STEP(found_count() == TRASH_COUNT, "Search the trash cans of Exchange, Old Spire and Lantern Deck: %d of %d.",
                 found_count(), TRASH_COUNT);
            STEP(S->rm >= RM_HAVE, "Bring Hazel Vance the antiques, and buy the power system (%d cr).", HAZEL_PRICE);
        } else {
            STEP(0, "Get the power system from Hazel Vance, at the Outfitter in Lantern Deck, Meridian.");
        }
    }
    if (S->rm >= RM_HAVE) STEP(0, "Bring it back to Vector Crane, at the Outfitter in Foundry Row, Kestrel Port.");
#undef STEP
    return n;
}

int story_finished(const char* titles[], int max) {
    int n = 0;
    if (S->rm == RM_DONE && n < max) titles[n++] = "Regretful Merchant";
    return n;
}

int story_carrying(char what[][40], char whom[][32], int max) {
    int n = 0;
    if (S->rm == RM_ERRAND && S->rm_hazel < HZ_PRICED) {
        for (int i = 0; i < TRASH_COUNT && n < max; i++) {
            if (!(S->rm_found & (1 << i))) continue;
            const char* a = TRASH[i].antique;
            snprintf(what[n], 40, "%s", strncmp(a, "a ", 2) ? a : a + 2);
            if (what[n][0] >= 'a' && what[n][0] <= 'z') what[n][0] = (char)(what[n][0] - 'a' + 'A');
            snprintf(whom[n++], 32, "Hazel Vance");
        }
    }
    if (S->rm == RM_HAVE && n < max) {
        snprintf(what[n], 40, "Antique power system");
        snprintf(whom[n++], 32, "Vector Crane");
    }
    return n;
}

/* ---- Hazel's shelf ---- */

static int is_hazels(int station, int building) {
    const Person* hz = cast_person(CAST_HAZEL);
    return hz && hz->station == station && hz->work == building;
}

int story_shelf(int station, int building, char* label, int size, int* price) {
    if (!is_hazels(station, building) || S->rm < RM_ON || S->rm >= RM_HAVE) return 0;
    snprintf(label, (size_t)size, "Antique power system");
    *price = SHELF_PRICE;
    return 1;
}

int story_shelf_pick(int station, int building, StoryReply* out) {
    memset(out, 0, sizeof(*out));
    out->other = -1;
    if (!is_hazels(station, building)) return -1;
    changed = 1;
    if (S->rm == RM_ON && S->rm_hazel == HZ_NONE) {
        // As if you'd asked: it's how she'd have it.
        S->rm_hazel = HZ_SAVING;
        say(out, "Not that one. I have an antique power system in stock, but I'm saving it for a very "
                 "special buyer. If you do me a favor, I might sell it to you.");
        journal_add("Hazel Vance, at the Lantern Deck Outfitter, has an antique power system on her shelf. "
                    "She's saving it for someone, but might sell it to me for a favor.");
    } else {
        say(out, "That one's spoken for. Unless you've done what I asked.");
    }
    out->mood_them = MOOD_NEUTRAL;
    return S->cast[CAST_HAZEL];
}

/* ---- the Ship Rat's fight ---- */

int story_take_fight(void) {
    int f = fight_wanted;
    fight_wanted = 0;
    return f;
}

static int rat_station(void) { return geo_district(district_named("Old Spire"))->station; }

int story_fight_begin(void) {
    Person* rat = cast_person(CAST_SHIP_RAT);
    if (!rat || rat->station != station_map_current()) return 0;
    float fx, fy;
    Facing facing;
    int moving;
    int x = rat->day_x, y = rat->day_y;
    if (people_draw_spot(S->cast[CAST_SHIP_RAT], &fx, &fy, &facing, &moving)) {
        x = (int)(fx + 0.5f);
        y = (int)(fy + 0.5f);
    }
    // A slot for him as a fighter: a spent ambusher's, else a new one.
    int slot = -1;
    for (int i = 0; i < foe_count() && slot < 0; i++)
        if (foe_get(i)->group == FOE_GROUP_AMBUSH && !foe_get(i)->alive) slot = i;
    if (slot >= 0) {
        Foe* f = foe_get(slot);
        f->kind = FOE_THUG;
        f->alive = 1;
        f->station = (signed char)rat->station;
        f->group = FOE_GROUP_STORY;
        f->x = f->home_x = (short)x;
        f->y = f->home_y = (short)y;
    } else {
        if (!foe_add(FOE_THUG, rat->station, x, y, FOE_GROUP_STORY)) return 0;
        slot = foe_count() - 1;
    }
    S->rat_foe = (unsigned char)(slot + 1);
    rat->station = -1;   // off the deck while his fighting self is on it
    return 1;
}

int story_fight_over(int won, StoryReply* out) {
    memset(out, 0, sizeof(*out));
    out->other = -1;
    if (!S->rat_foe) return -1;
    Foe* f = foe_get(S->rat_foe - 1);
    int x = f->x, y = f->y;
    // His fighting self goes; the slot is free for the next one-off.
    f->alive = 0;
    f->group = FOE_GROUP_AMBUSH;
    f->station = -1;
    S->rat_foe = 0;
    changed = 1;
    Person* rat = people_get(S->cast[CAST_SHIP_RAT]);
    if (!rat || S->cast[CAST_SHIP_RAT] < 0) return -1;
    rat->station = (signed char)rat_station();
    people_walk_from(S->cast[CAST_SHIP_RAT], x, y);   // up again where he fell, then back to his spot
    if (!won) {
        S->rm_rat = RAT_STRANGER;   // you can try him again
        return -1;
    }
    S->rm_rat = RAT_BEATEN;
    say(out, "Alright, alright! Enough! There's a merchant in Lantern Deck who asked me to source an "
             "antique power system. I don't know who the buyer is, though. That's all I know, I swear!");
    out->mood_them = MOOD_BAD;
    journal_add("Had it out with the Ship Rat by the Old Spire tram. Once he was down he talked: "
                "a merchant in Lantern Deck had him find an antique power system. The Outfitter there, I'd bet.");
    return S->cast[CAST_SHIP_RAT];
}

int story_foe_look(int foe, Appearance* look) {
    if (!S->rat_foe || foe != S->rat_foe - 1) return 0;
    memset(look, 0, sizeof(*look));
    look->head = LOOK_CADET;
    look->body = LOOK_ENGINEER;
    look->outfit_hue = 12;
    return 1;
}

/* Split screen: one player's scene -- someone squaring up to them, a scene
   waiting to play out round them (session.h). The stories are the world's. */
SESSION_STATE(story,
    SESSION_VAR(fight_wanted) SESSION_VAR(scene_ready) SESSION_VAR(scene_waited))
