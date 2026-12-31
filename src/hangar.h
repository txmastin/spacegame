#ifndef HANGAR_H
#define HANGAR_H

#include "icons.h"
#include "ship.h"

// Row model for the hangar screen. The station drives selection through it and
// the UI renders it, so both sides always agree on the layout.

#define HANGAR_MAX_ROWS 96

typedef enum {
    HANGAR_ROW_HEADER,
    HANGAR_ROW_SLOT,     // a hardpoint or auxiliary mount
    HANGAR_ROW_STORE,
    HANGAR_ROW_CLAIM,    // free replacement hull
    HANGAR_ROW_REPAIR,   // patch the hull back up, priced by the damage
    HANGAR_ROW_LAUNCH,
    HANGAR_ROW_INFO,     // plain readout, nothing to act on
    HANGAR_ROW_HULL,     // a hull for sale at the shipyard
    HANGAR_ROW_FIT       // opens the fitting view
} HangarRowKind;

/* What activating a row asked for. */
typedef enum {
    HANGAR_ACTION_NONE,
    HANGAR_ACTION_CHANGED,
    HANGAR_ACTION_LAUNCH,
    HANGAR_ACTION_BOUGHT,  // a part was bought that could be fitted now
    HANGAR_ACTION_HULL,    // a new hull was bought
    HANGAR_ACTION_COURSE,  // fly yourself to another port, see hangar_last_course
    HANGAR_ACTION_FIT,     // open the fitting view
    HANGAR_ACTION_BOARD,   // go aboard, to walk about inside (and fly from its helm)
    HANGAR_ACTION_CUSTOMIZE   // go aboard to arrange her furniture (home_view.h's decorator)
} HangarAction;

typedef struct {
    HangarRowKind kind;
    char label[40];
    char value[40];
    char status[24];
    int  selectable;
    int  affordable;     // store rows only: player can pay for it right now
    int  owned;          // store rows only
    Icon icon;           // beside the label; ICON_NONE for none
} HangarRow;

/* Two views over the same row buffer: the hangar fits and flies the ship, the
   outfitter sells the parts. Only one is on screen at a time. */
void hangar_build_loadout(void);
void hangar_build_store(void);
void hangar_build_shipyard(void);

// Where a set course goes, valid after HANGAR_ACTION_COURSE: the station
// and the in-game minutes the trip takes.
void hangar_last_course(int* station, int* minutes);

// The store row a purchase came from, valid after HANGAR_ACTION_BOUGHT.
int  hangar_last_purchase(void);                       // refresh rows from ship/credit state
int  hangar_row_count(void);
const HangarRow* hangar_get_row(int index);

// Acts on a row: cycles a slot, buys stock, claims a hull, or launches.
HangarAction hangar_activate(int index);

// Next selectable row in direction `dir` (+1 down, -1 up), wrapping.
int  hangar_next_selectable(int index, int dir);
int  hangar_first_selectable(void);

// Where the cursor should sit on entering the loadout: the launch row, so the
// common case is one button away. Falls back to the first selectable row.
int  hangar_default_row(void);

// The control that fires hardpoint `index`, named for the device plugged in.
const char* hangar_hardpoint_control(int index);

// The icon for a part, wherever it is shown.
Icon hangar_part_icon(PartSpec part);

/* What a row would show in the ship preview: a hull for sale, or a part on
   the hull you fly now. `kind` is 0 for nothing to show, 1 a hull, 2 a
   hardpoint module, 3 an auxiliary, 4 cannon rounds, 5 a Power System,
   6 thrusters. */
typedef struct {
    int kind;
    int ship_class;   // a look: the class in its style (SHIP_LOOK, ship.h)
    int module;   // ModuleType, kind 2
    int aux;      // AuxType, kind 3
    int size;     // the part's size, 1..3 (cannon rounds: the biggest cannon fitted)
} HangarPreview;
HangarPreview hangar_row_preview(int index);

#endif // HANGAR_H
