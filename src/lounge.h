#ifndef LOUNGE_H
#define LOUNGE_H

// Row model for the station lounge: who is drinking here right now. A
// placeholder for the conversations that will eventually hang off these rows,
// so it carries the same shape as the other station screens and nothing else.

#define LOUNGE_MAX_ROWS 16

typedef enum {
    LOUNGE_ROW_HEADER,
    LOUNGE_ROW_PERSON
} LoungeRowKind;

typedef struct {
    LoungeRowKind kind;
    char label[40];    // who they are
    char value[40];    // what they do
    char status[24];   // what they are doing about it right now
    int  selectable;
} LoungeRow;

void lounge_build(void);
int  lounge_row_count(void);
const LoungeRow* lounge_get_row(int index);

// Talking to someone. Nothing happens yet; returns 0 until it does.
int  lounge_activate(int index);

int  lounge_next_selectable(int index, int dir);
int  lounge_first_selectable(void);

#endif // LOUNGE_H
