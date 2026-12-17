#include "network.h"
#include "geo.h"
#include "influence.h"
#include "people.h"

#include <stdio.h>

/* Base strengths, before a rumor's weight. Tuned with `make sim`. */
#define LINK_TRAM     0.30f
#define LINK_SHUTTLE  0.30f
#define LINK_FOOT     0.08f
#define LINK_HALL     0.30f   // a hall or den and its own district
#define LINK_GATE     0.35f
#define LINK_DEN      0.25f

/* Psionic Order halls: their home in Old Spire, plus Foundry Row and Lantern
   Deck, so a gate joins Kestrel to Meridian's far side in one hop. */
static const int ORDER_HALLS[] = { 4, 1, 5 };
/* Black market dens: anywhere the docks are busy or nobody asks questions. */
static const int DENS[] = { 0, 2, 3, 6, 7 };

#define COUNT(a) ((int)(sizeof(a) / sizeof(a[0])))

#define FIRST_HALL GEO_DISTRICT_COUNT
#define FIRST_DEN  (FIRST_HALL + COUNT(ORDER_HALLS))
#define NODES      (FIRST_DEN + COUNT(DENS))

int network_node_count(void) { return NODES; }

NodeKind network_node_kind(int node) {
    if (node < FIRST_HALL) return NODE_DISTRICT;
    if (node < FIRST_DEN)  return NODE_ORDER_HALL;
    return NODE_DEN;
}

int network_node_district(int node) {
    if (node < 0 || node >= NODES) return 0;
    if (node < FIRST_HALL) return node;
    if (node < FIRST_DEN)  return ORDER_HALLS[node - FIRST_HALL];
    return DENS[node - FIRST_DEN];
}

const char* network_node_name(int node) {
    static char names[NODE_MAX][48];
    if (node < 0 || node >= NODES) return "";
    const char* d = geo_district(network_node_district(node))->name;
    switch (network_node_kind(node)) {
        case NODE_ORDER_HALL: snprintf(names[node], sizeof(names[node]), "%s (Order hall)", d); break;
        case NODE_DEN:        snprintf(names[node], sizeof(names[node]), "%s (den)", d);        break;
        default:              snprintf(names[node], sizeof(names[node]), "%s", d);              break;
    }
    return names[node];
}

int network_district_node(int district) { return district; }

int network_hall_node(int district) {
    for (int i = 0; i < COUNT(ORDER_HALLS); i++)
        if (ORDER_HALLS[i] == district) return FIRST_HALL + i;
    return -1;
}

int network_den_node(int district) {
    for (int i = 0; i < COUNT(DENS); i++)
        if (DENS[i] == district) return FIRST_DEN + i;
    return -1;
}

int network_node_open(int node) {
    if (network_node_kind(node) != NODE_ORDER_HALL) return 1;
    // The home hall never closes; the others go dark when the Order is weak.
    if (node == FIRST_HALL) return 1;
    return influence_get(FACTION_PSIONIC_ORDER) >= 70;
}

// A faction's pull scales its own network: 100 is normal.
static float pull(Faction f) {
    return influence_get(f) / (float)INFLUENCE_START;
}

static int add(int n, int max, int out_node[], float out_strength[], int to, float s) {
    if (n >= max || s <= 0.0f || !network_node_open(to)) return n;
    if (s > 0.95f) s = 0.95f;
    out_node[n] = to;
    out_strength[n] = s;
    return n + 1;
}

int network_links(int node, int out_node[], float out_strength[], int max) {
    if (node < 0 || node >= NODES || !network_node_open(node)) return 0;
    int n = 0;
    int district = network_node_district(node);

    if (network_node_kind(node) == NODE_ORDER_HALL) {
        float s = LINK_GATE * pull(FACTION_PSIONIC_ORDER);
        n = add(n, max, out_node, out_strength, district, LINK_HALL);
        for (int i = 0; i < COUNT(ORDER_HALLS); i++)
            if (FIRST_HALL + i != node) n = add(n, max, out_node, out_strength, FIRST_HALL + i, s);
        return n;
    }

    if (network_node_kind(node) == NODE_DEN) {
        float s = LINK_DEN * pull(FACTION_BLACK_MARKET);
        n = add(n, max, out_node, out_strength, district, LINK_HALL);
        for (int i = 0; i < COUNT(DENS); i++)
            if (FIRST_DEN + i != node) n = add(n, max, out_node, out_strength, FIRST_DEN + i, s);
        return n;
    }

    // A district: its halls, its trams, its shuttles, and its neighbours on foot.
    int hall = network_hall_node(district), den = network_den_node(district);
    if (hall >= 0) n = add(n, max, out_node, out_strength, hall, LINK_HALL);
    if (den >= 0)  n = add(n, max, out_node, out_strength, den, LINK_HALL);

    int links[GEO_MAX_LINKS];
    int trams = geo_tram_links(district, links, GEO_MAX_LINKS);
    for (int i = 0; i < trams; i++) n = add(n, max, out_node, out_strength, links[i], LINK_TRAM);

    int station = geo_district(district)->station;
    if (geo_port_district(station) == district) {
        int ships = geo_shuttle_links(station, links, GEO_MAX_LINKS);
        for (int i = 0; i < ships; i++)
            n = add(n, max, out_node, out_strength, geo_port_district(links[i]), LINK_SHUTTLE);
    }

    // Walking: the districts either side in the station's walking order.
    int order[GEO_DISTRICT_COUNT];
    int count = geo_station_districts(station, order, GEO_DISTRICT_COUNT);
    for (int i = 0; i < count; i++) {
        if (order[i] != district) continue;
        if (i > 0)         n = add(n, max, out_node, out_strength, order[i - 1], LINK_FOOT);
        if (i + 1 < count) n = add(n, max, out_node, out_strength, order[i + 1], LINK_FOOT);
    }
    return n;
}

unsigned network_person_nodes(int person) {
    const Person* p = people_get(person);
    if (!p) return 0;
    unsigned nodes = 1u << network_district_node(p->district);
    int hall = network_hall_node(p->district), den = network_den_node(p->district);
    if (p->faction == FACTION_PSIONIC_ORDER && hall >= 0 && network_node_open(hall))
        nodes |= 1u << hall;
    if ((p->faction == FACTION_BLACK_MARKET || p->faction == FACTION_PIRATES) && den >= 0)
        nodes |= 1u << den;
    return nodes;
}
