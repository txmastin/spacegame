#ifndef CONTRACTS_H
#define CONTRACTS_H

#include "mission.h"
#include "ore.h"

// Row model for the mission board. Accepted contracts pin to the top where they
// can be delivered against; the offers sit below. Input and rendering both read
// this, so the two can never disagree about what a row means.

#include "icons.h"

#define CONTRACT_MAX_ROWS 32

typedef enum {
    CONTRACT_ROW_HEADER,
    CONTRACT_ROW_ACTIVE,   // a contract you hold, possibly deliverable
    CONTRACT_ROW_OFFER,    // work on the board you could take
    CONTRACT_ROW_BOUNTY,   // the warrant the Port Authority holds on you
    CONTRACT_ROW_SELL,     // the Ore Exchange: sell the whole hold
    CONTRACT_ROW_TURN_IN   // the Port Authority: hand in finished bounty work
} ContractRowKind;

typedef struct {
    ContractRowKind kind;
    char label[64];
    char value[48];
    char status[24];
    int  selectable;
    int  affordable;       // bounty row: you can cover the fine right now
    int  tinted;           // colour the row by its ore
    OreType ore;
    Icon icon;             // beside the label; ICON_NONE for none
} ContractRow;

// Builds the rows for one faction's office. `sells_ore` adds the Ore
// Exchange's buying row, after the deliveries so contract ore goes first.
void contracts_build(MissionFaction faction, int sells_ore);
// The Ore Exchange's counter: no contracts, only selling the hold's refined ore.
void contracts_build_exchange(void);
int  contracts_row_count(void);
const ContractRow* contracts_get_row(int index);

// Delivers ore on an active row, sells the hold, or accepts an offer. 1 if anything changed.
int  contracts_activate(MissionFaction faction, int index);

int  contracts_next_selectable(int index, int dir);
int  contracts_first_selectable(void);

#endif // CONTRACTS_H
