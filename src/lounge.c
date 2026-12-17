#include "lounge.h"
#include "people.h"

#include <stdio.h>
#include <string.h>

static LoungeRow rows[LOUNGE_MAX_ROWS];
static int row_count = 0;

static LoungeRow* push_row(LoungeRowKind kind, int selectable) {
    if (row_count >= LOUNGE_MAX_ROWS) return NULL;

    LoungeRow* row = &rows[row_count++];
    memset(row, 0, sizeof(*row));
    row->kind = kind;
    row->selectable = selectable;
    row->person = -1;
    return row;
}

static const char* mood(int liking) {
    if (liking < 25) return "cold";
    if (liking < 50) return "neutral";
    if (liking < 75) return "friendly";
    return "warm";
}

void lounge_build(int station, int building) {
    row_count = 0;

    LoungeRow* header = push_row(LOUNGE_ROW_HEADER, 0);
    if (!header) return;
    snprintf(header->label, sizeof(header->label), "AT THE BAR");

    int present[LOUNGE_MAX_ROWS];
    int n = people_in_building(station, building, present, LOUNGE_MAX_ROWS - 1);
    for (int i = 0; i < n; i++) {
        const Person* p = people_get(present[i]);
        LoungeRow* row = push_row(LOUNGE_ROW_PERSON, 1);
        if (!row) return;
        row->person = present[i];
        snprintf(row->label,  sizeof(row->label),  "%s", p->name);
        snprintf(row->value,  sizeof(row->value),  "%s", p->title);
        snprintf(row->status, sizeof(row->status), "%s", mood(p->liking));
    }

    if (n == 0) {
        LoungeRow* empty = push_row(LOUNGE_ROW_HEADER, 0);
        if (empty) snprintf(empty->label, sizeof(empty->label), "  nobody in tonight");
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
    const LoungeRow* row = lounge_get_row(index);
    return (row && row->selectable) ? row->person : -1;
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

int lounge_row_for_person(int person) {
    for (int i = 0; i < row_count; i++)
        if (rows[i].person == person) return i;
    return lounge_first_selectable();
}
