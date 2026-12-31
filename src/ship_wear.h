#ifndef SHIP_WEAR_H
#define SHIP_WEAR_H

/* Wear: what hull damage does inside a ship. Every hull has a few panels in
   its walls (station_map_ship_spots), each feeding one of her systems. As
   the hull goes down they give way, one for every share of it lost, and
   spark; while one is broken its system is offline. Mend one by holding
   interact at it, and the hull comes back its share: mend them all and she
   is whole again. Paid repairs at a yard mend everything. Under a quarter of
   her hull the lights inside go out, and the alarms flash red. */

typedef enum {
    SYS_SENSORS,    // the radar and the target lock: dead
    SYS_WEAPONS,    // the hardpoints: nothing on them fires, the mining laser too
    SYS_SHIELDS,    // the shield: down, and it does not come back
    SYS_ENGINES,    // the thrusters: no burn and no turning, she tumbles on as she goes
    SYS_COUNT
} ShipSystem;

// The most panels any hull has.
#define SHIP_WEAR_SPOTS 10

const char* ship_wear_system_name(ShipSystem s);

/* The flown ship of whoever's session is in use. */
// Breaks panels for the hull lost since last time (and clears them all when
// she is whole). How many gave way just now; *sys, the first one's system.
int  ship_wear_sync(ShipSystem* sys);
int  ship_wear_online(ShipSystem s);
int  ship_wear_broken(void);   // how many panels are down

/* The ship of seat `seat` (its interior is STATION_MAP_SHIP + seat). */
int  ship_wear_spots(int seat, int* xs, int* ys, int* broken, ShipSystem* sys, int max);
int  ship_wear_spot_at(int seat, int x, int y);   // the panel at (x, y), broken, or -1
int  ship_wear_repair(int seat, int spot);          // mends it: its system, back online
int  ship_wear_dark(int seat);                      // under a quarter of her hull

#endif // SHIP_WEAR_H
