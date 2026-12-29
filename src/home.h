#ifndef HOME_H
#define HOME_H

#include "station_map.h"
#include "gear.h"

/* Homes you own: the small quarters every new player starts with in
   Kestrel Port's hub, and any empty home for sale on any station, bought.

   The map holds each home as it was built (station_map.h, property); a save
   holds what you have made of yours, laid over it whenever a world is
   started or loaded. In one you can sleep for free, keep things in a chest,
   and rearrange it from the catalog on its table, which also sells a few
   new pieces of furniture each day. No graphics in here. */

#define HOME_MAX      12     // across the stations
#define HOME_PIECES   48     // furniture in one home
#define HOME_CHEST    48     // entries in one home's chest
#define HOME_STOCK     5     // pieces the catalog has for sale each day

typedef struct {
    signed char   station;
    unsigned char owned;
    unsigned char furnished;   // `pieces` is its furniture (else it is as the map made it)
    unsigned char spare;
    short         building;
    short         piece_count;
    HomePiece     pieces[HOME_PIECES];
    BagItem       chest[HOME_CHEST];
    short         chest_count;
    short         spare2;
} Home;

typedef struct {
    Home          homes[HOME_MAX];
    int           count;
    int           stock_day;           // the day `sold` belongs to
    unsigned char sold[HOME_STOCK];    // bought out today
    unsigned char spare[3];
} HomeRecord;

/* Brings the world's homes and the maps into step: a record for every home
   there is (the starter quarters yours), each laid over its map. Call after
   a world is made or loaded. */
void home_sync(void);

int         home_count(void);
const Home* home_get(int i);
// The home whose inside (x, y) is on that station, or -1.
int  home_at(int station, int x, int y);
int  home_of_building(int station, int building);
int  home_is_starter(int i);
int  home_price(int i);                 // to buy it; 0 for the starter quarters
// Spends the credits and hands it over, with a catalog if it has none. 1 if bought.
int  home_buy(int i);
// What it is called: "Your quarters", "Empty quarters".
const char* home_label(int i);

// Keeps what is in it now, after it has been rearranged.
void home_capture(int i);

/* What a piece of furniture is for, by its decor id. */
int  home_piece_is_bed(int id);
int  home_piece_is_storage(int id);
int  home_piece_is_catalog(int id);     // the datapad on the table
int  home_catalog_id(void);
// How many storage pieces stand in it, for the chest.
int  home_storage_count(int i);

/* The catalog's furniture: five pieces a day, the same everywhere. */
int  home_stock(int slot);              // decor id, today
int  home_stock_sold(int slot);
void home_stock_take(int slot);         // bought: gone until tomorrow
void home_stock_return(int slot);       // put back unplaced, refunded
int  furniture_price(int id);
int  furniture_resale(int id);          // what selling it back brings

/* The chest: one per home, at any storage piece in it. */
int            home_chest_count(int i);
const BagItem* home_chest_item(int i, int k);
// From the bag into the chest; how many went.
int  home_chest_put(int i, int bag_index, int n);
// From the chest into the bag; how many came out.
int  home_chest_take(int i, int k, int n);

#endif // HOME_H
