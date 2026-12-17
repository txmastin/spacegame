#ifndef NETWORK_H
#define NETWORK_H

/* The rumor network: who passes news to whom. Each district is a node, and so
   is each faction hall inside one. A hall is linked to its own district, which
   is where news can switch networks.

   - Ordinary news rides the trams and shuttles, and now and then walks
     between neighbouring districts (the only way to reach an outpost).
   - The Psionic Order's news jumps through the gates between its halls.
   - Black market news ignores the map: every den knows every other.

   Link strengths are the chance a node that has just heard something passes
   it on, before a rumor's own weight is applied. No graphics here. */

#define NODE_MAX 32

typedef enum {
    NODE_DISTRICT,
    NODE_ORDER_HALL,
    NODE_DEN
} NodeKind;

int         network_node_count(void);
NodeKind    network_node_kind(int node);
int         network_node_district(int node);
const char* network_node_name(int node);   // "Old Spire", "Old Spire (Order hall)"

// The district's own node, and its hall or den if it has one (-1 if not).
int network_district_node(int district);
int network_hall_node(int district);
int network_den_node(int district);

// Is this node open? A weak Psionic Order closes all but its home hall.
int network_node_open(int node);

/* Every link out of `node` with its strength (0..1) right now, which depends
   on faction influence. Returns how many were written. */
int network_links(int node, int out_node[], float out_strength[], int max);

// The nodes a person hears news from: their district, and their faction's
// hall or den there if they belong to it.
unsigned network_person_nodes(int person);

#endif // NETWORK_H
