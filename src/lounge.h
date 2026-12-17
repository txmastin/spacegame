#ifndef LOUNGE_H
#define LOUNGE_H

// Row model for a bar: who is drinking here right now. Picking someone starts
// a conversation with them.

#define LOUNGE_MAX_ROWS 16

typedef enum {
    LOUNGE_ROW_HEADER,
    LOUNGE_ROW_PERSON
} LoungeRowKind;

typedef struct {
    LoungeRowKind kind;
    char label[40];    // who they are
    char value[40];    // what they do
    char status[24];   // how they feel about you
    int  selectable;
    int  person;       // index into the people, -1 for headers
} LoungeRow;

// Lists the people currently inside `building` on `station`.
void lounge_build(int station, int building);
int  lounge_row_count(void);
const LoungeRow* lounge_get_row(int index);

// The person on a row, or -1.
int  lounge_activate(int index);

int  lounge_next_selectable(int index, int dir);
int  lounge_first_selectable(void);

// The row showing `person`, or the first selectable row.
int  lounge_row_for_person(int person);

#endif // LOUNGE_H
