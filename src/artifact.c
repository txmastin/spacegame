#include "gear.h"
#include "artifact.h"
#include "daily.h"
#include "rumor.h"
#include "network.h"
#include "influence.h"
#include "people.h"
#include "station_map.h"
#include "geo.h"
#include "credits.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

/* ---- the list, by hand ---- */

static const ArtifactDef DEFS[ARTIFACT_COUNT] = {
    { "the Widow's Carbine",      ART_WEAPON,    2400, "Six owners, and it outlived every one of them." },
    { "Koss's Breaching Maul",    ART_WEAPON,    1800, "Opens doors. Also opinions." },
    { "the Lantern Pistol",       ART_WEAPON,    1500, "The grip glows when someone lies near it. Mostly." },
    { "a Helion prototype rifle", ART_WEAPON,    3200, "Serial number filed off. Helion still wants it back." },
    { "the Saint of Knives",      ART_WEAPON,    1200, "A dozen blades on one bandolier, each named." },
    { "the Quiet Needle",         ART_WEAPON,    2100, "A dart gun that makes no sound at all." },
    { "a dueling sabre from Earth", ART_WEAPON,  2800, "Older than the station. Older than the company." },
    { "the Red Signal flare gun", ART_WEAPON,     600, "The pirates' old call to gather. Still loaded." },
    { "a Guild captain's coat",   ART_ARMOR,     1600, "Armored lining, Guild braid, one bullet hole." },
    { "the Glass Carapace",       ART_ARMOR,     3500, "Clear as a window. Stops a slug like a wall." },
    { "a vacuum diver's helmet",  ART_ARMOR,      900, "From the old salvage crews. The seals still hold." },
    { "the Penitent's Mail",      ART_ARMOR,     1400, "Heavy, cold, and said to keep the wearer honest." },
    { "a riot shield of the first Authority", ART_ARMOR, 1100, "Dented by the strike of '41." },
    { "the Seventh Lens",         ART_RELIC,     4200, "The Order lost six. This is the one they never found." },
    { "a novice's dreaming stone", ART_RELIC,     800, "Hold it at night and you dream someone else's dream." },
    { "the Hollow Bell",          ART_RELIC,     2600, "Rings with no clapper when the gates open." },
    { "the Founder's Mask",       ART_RELIC,     3900, "Worn by the first Prior. It is warm to the touch." },
    { "a jar of gate-glass",      ART_RELIC,     1300, "Shards from a gate that collapsed. Never stops humming." },
    { "the Ashen Rosary",         ART_RELIC,     1700, "Each bead is a name. Three are blank." },
    { "the Cartographer's Eye",   ART_RELIC,     3000, "Shows the way to whatever you lost last." },
    { "Ferrous's surgical kit",   ART_TOOL,      1500, "The doctor swears it is complete. It is not." },
    { "a master key to Foundry Row", ART_TOOL,   2200, "Opens every smelter lock. Every single one." },
    { "the Drift Compass",        ART_TOOL,      1900, "Points at the nearest wreck worth picking." },
    { "a pre-war fabricator",     ART_TOOL,      2700, "Makes one perfect part a day, and refuses the rest." },
    { "the Long Wrench",          ART_TOOL,       500, "Every engineer on Kestrel has borrowed it once." },
    { "the Tallyman's abacus",    ART_TOOL,       700, "Black market accounts, in beads. Someone wants it." },
    { "the Governor's signet",    ART_JEWEL,     5000, "A copy, they say. Nobody has ever proved it." },
    { "Nine of Cups' deck",       ART_JEWEL,     1000, "Every card is the nine of cups." },
    { "a necklace of pilot's wings", ART_JEWEL,  1200, "One pair from every crew that never came back." },
    { "the Meridian pearl",       ART_JEWEL,     3300, "Grown in a hydroponic tank. Impossible, and yet." },
    { "a ring of platinum ore",   ART_JEWEL,     2000, "Cut from the first platinum rock ever mined here." },
    { "the Bellweather locket",   ART_JEWEL,      800, "Tam's grandmother's. Tam wants it back." },
    { "the strike ledger",        ART_RECORD,    1600, "Who was paid to break the strike, and how much." },
    { "the Halcyon charter",      ART_RECORD,    4500, "Signed by everyone who built the station. One name scratched out." },
    { "a captain's last log",     ART_RECORD,     900, "Ends in the middle of a sentence." },
    { "the Order's forbidden index", ART_RECORD, 2900, "A list of what the Order will not teach." },
    { "a Port Authority blacklist", ART_RECORD,  1100, "Names, ships, debts. Yours could be on it." },
    { "the Dreadnought's heart",  ART_SHIP_PART, 4800, "A reactor core from the only dreadnought ever scrapped here." },
    { "a ghost transponder",      ART_SHIP_PART, 2300, "Tells the Port Authority you are someone else." },
    { "the Kestrel's first beacon", ART_SHIP_PART, 1400, "Guided the first ships in. Blinks on its own." },
};

const ArtifactDef* artifact_def(int a) {
    if (a < 0 || a >= ARTIFACT_COUNT) return &DEFS[0];
    return &DEFS[a];
}

const char* artifact_kind_name(ArtifactKind kind) {
    static const char* const NAMES[] = {
        "weapon", "armor", "relic", "tool", "jewel", "record", "ship part"
    };
    return (kind >= 0 && kind <= ART_SHIP_PART) ? NAMES[kind] : "thing";
}

const ArtifactState* artifact_state(int a) {
    if (a < 0 || a >= ARTIFACT_COUNT) return NULL;
    return &world.artifacts[a];
}

/* ---- holders ---- */

static Holder holder(HolderKind kind, int station, int id) {
    Holder h = { (unsigned char)kind, (signed char)station, (short)id, world.daily.last_day };
    return h;
}

static void give(int a, Holder to) {
    ArtifactState* s = &world.artifacts[a];
    if (s->holder.kind != HOLD_NOBODY) {
        if (s->history_count == ARTIFACT_HISTORY) {
            memmove(&s->history[0], &s->history[1], sizeof(Holder) * (ARTIFACT_HISTORY - 1));
            s->history_count--;
        }
        s->history[s->history_count++] = s->holder;
    }
    to.day = world.daily.last_day;
    s->holder = to;
    s->owners++;
}

void artifact_holder_name(const Holder* h, char* out, int size) {
    switch (h->kind) {
        case HOLD_PERSON: {
            const Person* p = people_get(h->id);
            snprintf(out, (size_t)size, "%s", p ? p->name : "someone");
            break;
        }
        case HOLD_SHOP: {
            const Building* b = station_map_building_in(h->station, h->id);
            snprintf(out, (size_t)size, "%s%s in %s",
                     b && geo_place_is_named(b->district, b->dest) ? "" : "the ",
                     b ? geo_place_name(b->district, b->dest) : "shop",
                     b ? geo_district(b->district)->name : "?");
            break;
        }
        case HOLD_FENCE:
            snprintf(out, (size_t)size, "a fence in %s", geo_district(h->id)->name);
            break;
        case HOLD_PIRATES:
            snprintf(out, (size_t)size, "pirates near %s", geo_station(h->station)->name);
            break;
        case HOLD_PLAYER:
            snprintf(out, (size_t)size, "you");
            break;
        default:
            snprintf(out, (size_t)size, "nobody");
            break;
    }
}

int artifact_holder_district(const Holder* h) {
    switch (h->kind) {
        case HOLD_PERSON: {
            const Person* p = people_get(h->id);
            return p ? p->district : -1;
        }
        case HOLD_SHOP: {
            const Building* b = station_map_building_in(h->station, h->id);
            return b ? b->district : -1;
        }
        case HOLD_FENCE: return h->id;
        default:         return -1;
    }
}

/* ---- choosing where things go ---- */

/* Only an armory shelves an artifact, and only what an armory deals in:
   weapons, armor and jewelry. The rest stay with people, fences and
   pirates. */
int artifact_shop_takes(int a) {
    ArtifactKind k = DEFS[a].kind;
    return k == ART_WEAPON || k == ART_ARMOR || k == ART_JEWEL;
}

static int shop_takes_curios(const Building* b) {
    return b->kind == BUILDING_SHOP && b->keeper_x >= 0 && b->dest == DEST_ARMORY;
}

// A random shop in the district (else on its station) that would shelve artifact `a`.
static int pick_shop(int district, int a, Holder* out) {
    if (!artifact_shop_takes(a)) return 0;
    int station = geo_district(district)->station;
    int found[64], n = 0;
    for (int b = 0; b < station_map_building_count_in(station) && n < 64; b++) {
        const Building* bd = station_map_building_in(station, b);
        if (bd->district == district && shop_takes_curios(bd)) found[n++] = b;
    }
    // Armories are few: failing one here, any on the station, a tram ride off.
    for (int b = 0; n == 0 && b < station_map_building_count_in(station); b++)
        if (shop_takes_curios(station_map_building_in(station, b))) found[n++] = b;
    if (n == 0) return 0;
    *out = holder(HOLD_SHOP, station, found[daily_roll(n)]);
    return 1;
}

// A random living person in the district, other than `not`.
static int pick_person(int district, int not, Holder* out) {
    int found[PEOPLE_MAX], n = 0;
    for (int i = 0; i < people_count(); i++) {
        const Person* p = people_get(i);
        if (p->alive && p->district == district && i != not) found[n++] = i;
    }
    if (n == 0) return 0;
    int who = found[daily_roll(n)];
    *out = holder(HOLD_PERSON, people_get(who)->station, who);
    return 1;
}

/* A district next door: on foot, by tram, or by shuttle from a port. The same
   district counts too, since most trade never leaves home. */
static int pick_neighbour(int district) {
    int options[16], n = 0;
    options[n++] = district;

    int links[GEO_MAX_LINKS];
    int trams = geo_tram_links(district, links, GEO_MAX_LINKS);
    for (int i = 0; i < trams; i++) options[n++] = links[i];

    int station = geo_district(district)->station;
    int order[GEO_DISTRICT_COUNT];
    int count = geo_station_districts(station, order, GEO_DISTRICT_COUNT);
    for (int i = 0; i < count; i++) {
        if (order[i] != district) continue;
        if (i > 0)         options[n++] = order[i - 1];
        if (i + 1 < count) options[n++] = order[i + 1];
    }
    if (geo_port_district(station) == district) {
        int ships = geo_shuttle_links(station, links, GEO_MAX_LINKS);
        for (int i = 0; i < ships; i++) options[n++] = geo_port_district(links[i]);
    }
    return options[daily_roll(n)];
}

// A den to fence a stolen piece at, preferring another station.
static int pick_den(int from_district) {
    int from_station = from_district >= 0 ? geo_district(from_district)->station : -1;
    int far[GEO_DISTRICT_COUNT], nf = 0, near[GEO_DISTRICT_COUNT], nn = 0;
    for (int d = 0; d < GEO_DISTRICT_COUNT; d++) {
        if (network_den_node(d) < 0) continue;
        if (geo_district(d)->station != from_station) far[nf++] = d;
        else near[nn++] = d;
    }
    if (nf > 0 && daily_roll(4) != 0) return far[daily_roll(nf)];
    if (nn > 0) return near[daily_roll(nn)];
    return far[daily_roll(nf)];
}

/* ---- rumors about it ---- */

static void tell(int node, float weight, int a, const char* fmt, const char* x,
                 const char* y, const char* z) {
    char text[RUMOR_TEXT];
    snprintf(text, sizeof(text), fmt, x, y, z);
    // Capitalize: names start lower case mid-sentence ("the Seventh Lens").
    if (text[0] >= 'a' && text[0] <= 'z') text[0] = (char)(text[0] - 'a' + 'A');
    rumor_start(RUMOR_ARTIFACT, node, weight, a, text, NULL);
}

/* ---- the daily chain ---- */

static void step_person(int a, const Holder* h) {
    const Person* p = people_get(h->id);
    int district = p ? p->district : 0;
    char who[48], to_name[64];
    artifact_holder_name(h, who, sizeof(who));
    const char* name = DEFS[a].name;
    int home = network_district_node(district);
    Holder to;

    // The dead do not keep things: someone in the district ends up with it.
    if (!p || !p->alive) {
        if (pick_person(district, h->id, &to)) give(a, to);
        return;
    }

    if (!daily_chance(0.015f)) return;
    int r = daily_roll(100);

    // No shop for it here: a sale goes to someone instead.
    if (r < 40 && !pick_shop(district, a, &to)) r = 65;
    if (r < 40) {
        give(a, to);
        artifact_holder_name(&to, to_name, sizeof(to_name));
        if (daily_chance(0.3f))
            tell(home, RUMOR_IDLE, a, "%s sold %s to %s.", who, name, to_name);
    } else if (r < 65) {
        int den = pick_den(district);
        give(a, holder(HOLD_FENCE, geo_district(den)->station, den));
        tell(home, RUMOR_NEWS, a, "Someone broke in on %s and took %s. %s",
             who, name, "Nobody saw a thing.");
    } else if (pick_person(pick_neighbour(district), h->id, &to)) {
        give(a, to);
        artifact_holder_name(&to, to_name, sizeof(to_name));
        if (daily_chance(0.2f))
            tell(home, RUMOR_IDLE, a, "%s traded %s to %s.", who, name, to_name);
    }
}

static void step_shop(int a, const Holder* h, int today) {
    const Building* b = station_map_building_in(h->station, h->id);
    if (!b) return;
    char shop[64], buyer[48];
    artifact_holder_name(h, shop, sizeof(shop));
    int home = network_district_node(b->district);
    Holder to;

    // A burglary is rare, and it is news.
    if (daily_chance(0.01f)) {
        int den = pick_den(b->district);
        give(a, holder(HOLD_FENCE, geo_district(den)->station, den));
        tell(home, RUMOR_NEWS, a, "%s was robbed. %s went missing %s.",
             shop, DEFS[a].name, "off the shelf");
        return;
    }

    // Sold pieces stay a few days, in case you want them back.
    if (today - h->day < SHELF_DAYS || !daily_chance(0.05f)) return;
    if (!pick_person(pick_neighbour(b->district), -1, &to)) return;
    give(a, to);
    artifact_holder_name(&to, buyer, sizeof(buyer));
    if (daily_chance(0.25f))
        tell(home, RUMOR_IDLE, a, "%s bought %s off the shelf at %s.", buyer, DEFS[a].name, shop);
}

static void step_fence(int a, const Holder* h) {
    if (!daily_chance(0.05f)) return;
    int district = h->id;
    int den = network_den_node(district);
    if (den < 0) den = network_district_node(district);
    const char* name = DEFS[a].name;
    char to_name[64];
    Holder to;

    // Pirates buy more when they are strong.
    float pirate_share = 0.35f * influence_get(FACTION_PIRATES) / (float)INFLUENCE_START;
    if (daily_chance(pirate_share)) {
        int station = daily_roll(4) == 0 ? daily_roll(GEO_STATION_COUNT)
                                         : geo_district(district)->station;
        give(a, holder(HOLD_PIRATES, station, 0));
        tell(den, RUMOR_NEWS, a, "A pirate crew bought %s from a fence. %s %s.",
             name, "They work the lanes near", geo_station(station)->name);
    } else if (daily_roll(2) == 0 && pick_person(pick_neighbour(district), -1, &to)) {
        give(a, to);
        artifact_holder_name(&to, to_name, sizeof(to_name));
        if (daily_chance(0.3f))
            tell(den, RUMOR_IDLE, a, "%s quietly bought %s from a fence%s.", to_name, name, "");
    } else {
        // Laundered through a shop on another station.
        int station = (geo_district(district)->station + 1 + daily_roll(GEO_STATION_COUNT - 1))
                      % GEO_STATION_COUNT;
        int there[GEO_DISTRICT_COUNT];
        int n = geo_station_districts(station, there, GEO_DISTRICT_COUNT);
        int d = there[daily_roll(n)];
        if (pick_shop(d, a, &to) || pick_person(d, -1, &to)) {
            give(a, to);
            artifact_holder_name(&to, to_name, sizeof(to_name));
            if (daily_chance(0.3f))
                tell(den, RUMOR_IDLE, a, "%s turned up at %s. %s", name, to_name,
                     "Nobody asks where it came from.");
        }
    }
}

static void step_pirates(int a, const Holder* h) {
    if (!daily_chance(0.03f)) return;
    const char* name = DEFS[a].name;
    int station = h->station;
    Holder to;

    // The Port Authority wins more raids when it is strong.
    float seize = 0.5f * influence_get(FACTION_PORT_AUTHORITY) / (float)INFLUENCE_START;
    int port = geo_port_district(station);
    if (daily_chance(seize) && (pick_shop(port, a, &to) || pick_person(port, -1, &to))) {
        give(a, to);
        char shop[64];
        artifact_holder_name(&to, shop, sizeof(shop));
        if (to.kind == HOLD_SHOP)
            tell(network_district_node(port), RUMOR_BIG, a,
                 "The Port Authority took %s off a pirate crew. It is for sale at %s%s.",
                 name, shop, "");
        else
            tell(network_district_node(port), RUMOR_BIG, a,
                 "The Port Authority took %s off a pirate crew and auctioned it. %s won it%s.",
                 name, shop, "");
    } else {
        int den = pick_den(port);
        give(a, holder(HOLD_FENCE, geo_district(den)->station, den));
        if (daily_chance(0.4f))
            tell(network_den_node(den), RUMOR_IDLE, a, "Pirates sold %s to a fence in %s%s.",
                 name, geo_district(den)->name, "");
    }
}

void artifact_step(int today) {
    for (int a = 0; a < ARTIFACT_COUNT; a++) {
        ArtifactState* s = &world.artifacts[a];
        if (s->locked) continue;
        Holder h = s->holder;
        switch (h.kind) {
            case HOLD_PERSON:  step_person(a, &h);         break;
            case HOLD_SHOP:    step_shop(a, &h, today);    break;
            case HOLD_FENCE:   step_fence(a, &h);          break;
            case HOLD_PIRATES: step_pirates(a, &h);        break;
            default:           break;   // yours stays yours
        }
    }
}

/* ---- a new world ---- */

void artifact_init(void) {
    memset(world.artifacts, 0, sizeof(world.artifacts));
    int taken[PEOPLE_MAX] = { 0 };

    for (int a = 0; a < ARTIFACT_COUNT; a++) {
        int r = daily_roll(100);
        int district = daily_roll(GEO_DISTRICT_COUNT);
        Holder h;
        int placed = 0;

        if (r < 55) {
            // Someone who holds nothing yet.
            for (int tries = 0; tries < 20 && !placed; tries++) {
                if (!pick_person(district, -1, &h)) break;
                if (taken[h.id]) { district = daily_roll(GEO_DISTRICT_COUNT); continue; }
                taken[h.id] = 1;
                placed = 1;
            }
        } else if (r < 77) {
            for (int tries = 0; tries < 20 && !placed; tries++) {
                placed = pick_shop(district, a, &h);
                if (!placed) district = daily_roll(GEO_DISTRICT_COUNT);
            }
        } else if (r < 89) {
            int den = pick_den(-1);
            h = holder(HOLD_FENCE, geo_district(den)->station, den);
            placed = 1;
        }
        if (!placed) h = holder(HOLD_PIRATES, daily_roll(GEO_STATION_COUNT), 0);

        world.artifacts[a].holder = h;
        world.artifacts[a].owners = 1;
    }
}

/* ---- queries and trade ---- */

int artifact_on_shelf(int station, int building, int out[], int max) {
    int n = 0;
    for (int a = 0; a < ARTIFACT_COUNT && n < max; a++) {
        const Holder* h = &world.artifacts[a].holder;
        if (h->kind == HOLD_SHOP && h->station == station && h->id == building) out[n++] = a;
    }
    return n;
}

int artifact_carried(int out[], int max) {
    int n = 0;
    for (int a = 0; a < ARTIFACT_COUNT && n < max; a++)
        if (world.artifacts[a].holder.kind == HOLD_PLAYER) out[n++] = a;
    return n;
}

int artifact_of_person(int person) {
    for (int a = 0; a < ARTIFACT_COUNT; a++) {
        const Holder* h = &world.artifacts[a].holder;
        if (h->kind == HOLD_PERSON && h->id == person) return a;
    }
    return -1;
}

int artifact_sell_price(int a) {
    return artifact_def(a)->value / 2;
}

int artifact_buy(int a) {
    if (a < 0 || a >= ARTIFACT_COUNT) return 0;
    if (world.artifacts[a].holder.kind != HOLD_SHOP) return 0;
    if (!credits_spend(DEFS[a].value)) return 0;
    give(a, holder(HOLD_PLAYER, -1, 0));
    return 1;
}

int artifact_dev_give(int a) {
    if (a < 0 || a >= ARTIFACT_COUNT || world.artifacts[a].holder.kind == HOLD_PLAYER) return 0;
    give(a, holder(HOLD_PLAYER, -1, 0));
    return 1;
}

int artifact_buyer(int a) {
    switch (artifact_def(a)->kind) {
        case ART_WEAPON: case ART_ARMOR: case ART_JEWEL: return DEST_ARMORY;
        case ART_RELIC:     return DEST_ORDER;
        case ART_RECORD:    return DEST_AUTHORITY;
        case ART_TOOL:      return DEST_OUTFITTER;
        case ART_SHIP_PART: return DEST_SHIPYARD;
        default:            return DEST_NONE;
    }
}

int artifact_sell(int a, int station, int building) {
    if (a < 0 || a >= ARTIFACT_COUNT) return 0;
    if (world.artifacts[a].holder.kind != HOLD_PLAYER) return 0;
    Holder to = holder(HOLD_SHOP, station, building);
    if (!artifact_shop_takes(a)) {
        // Bought by whoever keeps the counter: theirs now, to keep or pass on.
        for (int i = 0; i < people_count(); i++) {
            const Person* p = people_get(i);
            if (p->alive && p->station == station && p->work == building) { to = holder(HOLD_PERSON, station, i); break; }
        }
        if (to.kind != HOLD_PERSON) return 0;
    }
    give(a, to);
    credits_add(artifact_sell_price(a));
    return 1;
}

int artifact_pirate_drop(int station) {
    for (int a = 0; a < ARTIFACT_COUNT; a++) {
        const Holder* h = &world.artifacts[a].holder;
        if (h->kind != HOLD_PIRATES || h->station != station) continue;
        if (!daily_chance(0.2f)) return -1;   // one roll per kill, not per piece

        give(a, holder(HOLD_PLAYER, -1, 0));
        char text[RUMOR_TEXT], deed[RUMOR_DEED];
        snprintf(deed, sizeof(deed), "took %s back from pirates", DEFS[a].name);
        snprintf(text, sizeof(text), "A pilot %s near %s.", deed, geo_station(station)->name);
        rumor_start(RUMOR_PLAYER, network_district_node(geo_port_district(station)),
                    RUMOR_BIG, a, text, deed);
        return a;
    }
    return -1;
}

int artifact_find(const char* name) {
    if (!name) return -1;
    for (int a = 0; a < ARTIFACT_COUNT; a++)
        if (!strcmp(DEFS[a].name, name)) return a;
    return -1;
}

int artifact_is_gear(int a) {
    if (a < 0 || a >= ARTIFACT_COUNT) return 0;
    for (int w = 0; w < WEAPON_COUNT; w++)
        if (weapon_def((Weapon)w)->artifact && !strcmp(weapon_def((Weapon)w)->artifact, DEFS[a].name)) return 1;
    for (int r = 0; r < ARMOR_COUNT; r++)
        if (armor_def((Armor)r)->artifact && !strcmp(armor_def((Armor)r)->artifact, DEFS[a].name)) return 1;
    for (int j = 0; j < JEWEL_COUNT; j++)
        if (jewel_def((Jewel)j)->artifact && !strcmp(jewel_def((Jewel)j)->artifact, DEFS[a].name)) return 1;
    return 0;
}
