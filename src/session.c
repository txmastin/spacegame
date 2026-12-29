#include "session.h"

#include <stdlib.h>
#include <string.h>

/* Every listed static: where it lives, and how big. The players' values are
   kept end to end in one buffer each, in the same order; `start` holds what
   they all were when the program began. */
typedef struct {
    void* var;
    size_t size, at;   // `at`: where it sits in each player's buffer
    const char* name;
} Entry;

static Entry* entries = NULL;
static int entry_count = 0, entry_room = 0;
static size_t total = 0;
static unsigned char* kept[SESSION_PLAYERS];   // each player's values while not current
static unsigned char* start = NULL;            // the values everything began with
static int current = 0;

void session_register(void* var, size_t size, const char* name) {
    if (entry_count == entry_room) {
        entry_room = entry_room ? entry_room * 2 : 64;
        entries = realloc(entries, sizeof(Entry) * (size_t)entry_room);
    }
    entries[entry_count++] = (Entry){ var, size, total, name };
    total += size;
    // The starting values, as they are now: before main() runs.
    start = realloc(start, total);
    memcpy(start + total - size, var, size);
    for (int w = 0; w < SESSION_PLAYERS; w++) {
        kept[w] = realloc(kept[w], total);
        memcpy(kept[w] + total - size, var, size);
    }
}

int session_current(void) { return current; }

void session_use(int who) {
    if (who < 0 || who >= SESSION_PLAYERS || who == current) return;
    for (int i = 0; i < entry_count; i++) {
        const Entry* e = &entries[i];
        memcpy(kept[current] + e->at, e->var, e->size);
        memcpy(e->var, kept[who] + e->at, e->size);
    }
    current = who;
}

void session_reset(int who) {
    if (who < 0 || who >= SESSION_PLAYERS || who == current || !start) return;
    memcpy(kept[who], start, total);
}

void session_copy_current(int to) {
    if (to < 0 || to >= SESSION_PLAYERS || to == current) return;
    for (int i = 0; i < entry_count; i++)
        memcpy(kept[to] + entries[i].at, entries[i].var, entries[i].size);
}
