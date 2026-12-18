#ifndef STOCK_H
#define STOCK_H

/* What each district's counters carry. Every port has a trade it is known
   for (geo.h's specialty), and its shops follow it: hulls at one yard and
   capitals at another, mining gear where they refine, shields and fabricators
   where Helion trades, guns and armor on Lantern Deck. Nowhere has it all.
   Tables are by name, so a renamed item shows up here as missing stock. */

// The district whose counter is open now; -1 for none (everything shows).
void stock_at(int district);
int  stock_district(void);

int stock_ship(int district, const char* class_name);    // the shipyard
int stock_part(int district, const char* item_name);     // the outfitter
int stock_gear(int district, const char* gear_name);     // the armory

// How many contracts a faction's office posts there: busier ports post more.
int stock_board_size(int district);

#endif // STOCK_H
