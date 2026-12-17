#include "lounge.h"

#include <stdio.h>
#include <string.h>

static LoungeRow rows[LOUNGE_MAX_ROWS];
static int row_count = 0;

/* Placeholder regulars. They stand in for the cast until there is dialogue to
   hang on them, so nothing here reads any game state yet. */
static const struct {
    const char* name;
    const char* trade;
    const char* doing;
} REGULARS[] = {
    { "Vale Ordonez",   "Freight broker",    "waiting"  },
    { "Sgt. Imre Koss", "Port Authority",    "off duty" },
    { "Nine of Cups",   "Prospector",        "drinking" },
    { "Tam Bellweather","Salvage rat",       "talking"  },
    { "Dr. Ferrous",    "Refinery chemist",  "reading"  }
};
#define REGULAR_COUNT ((int)(sizeof(REGULARS) / sizeof(REGULARS[0])))

static LoungeRow* push_row(LoungeRowKind kind, int selectable) {
    if (row_count >= LOUNGE_MAX_ROWS) return NULL;

    LoungeRow* row = &rows[row_count++];
    memset(row, 0, sizeof(*row));
    row->kind = kind;
    row->selectable = selectable;
    return row;
}

void lounge_build(void) {
    row_count = 0;

    LoungeRow* header = push_row(LOUNGE_ROW_HEADER, 0);
    if (!header) return;
    snprintf(header->label, sizeof(header->label), "AT THE BAR");

    for (int i = 0; i < REGULAR_COUNT; i++) {
        LoungeRow* row = push_row(LOUNGE_ROW_PERSON, 1);
        if (!row) return;
        snprintf(row->label,  sizeof(row->label),  "%s", REGULARS[i].name);
        snprintf(row->value,  sizeof(row->value),  "%s", REGULARS[i].trade);
        snprintf(row->status, sizeof(row->status), "%s", REGULARS[i].doing);
    }
}

int lounge_row_count(void) {
    return row_count;
}

const LoungeRow* lounge_get_row(int index) {
    if (index < 0 || index >= row_count) return NULL;
    return &rows[index];
}

int lounge_activate(int index) {
    (void)index;   // no one has anything to say yet
    return 0;
}

int lounge_next_selectable(int index, int dir) {
    if (row_count == 0) return 0;

    for (int step = 1; step <= row_count; step++) {
        int candidate = (index + dir * step) % row_count;
        if (candidate < 0) candidate += row_count;
        if (rows[candidate].selectable) return candidate;
    }
    return index;
}

int lounge_first_selectable(void) {
    for (int i = 0; i < row_count; i++)
        if (rows[i].selectable) return i;
    return 0;
}
