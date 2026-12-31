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

// The listed static that holds `p`, or NULL if it is no one's own.
static const Entry* entry_of(const void* p) {
    const unsigned char* q = p;
    for (int i = 0; i < entry_count; i++) {
        const unsigned char* v = entries[i].var;
        if (q >= v && q < v + entries[i].size) return &entries[i];
    }
    return NULL;
}

void* session_var_for(int who, void* var) {
    if (who < 0 || who >= SESSION_PLAYERS || who == current) return var;
    const Entry* e = entry_of(var);
    if (!e) return var;   // shared: the same for everyone
    return kept[who] + e->at + ((unsigned char*)var - (unsigned char*)e->var);
}

void session_gather(int who, const void* base, size_t size, void* out) {
    memcpy(out, base, size);
    if (who < 0 || who >= SESSION_PLAYERS || who == current) return;
    const unsigned char* b = base;
    for (int i = 0; i < entry_count; i++) {
        const Entry* e = &entries[i];
        const unsigned char* v = e->var;
        if (v < b || v + e->size > b + size) continue;
        memcpy((unsigned char*)out + (v - b), kept[who] + e->at, e->size);
    }
}

static int present[SESSION_PLAYERS] = { 1 };   // player 1 always
void session_set_present(int who, int on) { if (who > 0 && who < SESSION_PLAYERS) present[who] = on ? 1 : 0; }
int  session_present(int who) { return who >= 0 && who < SESSION_PLAYERS && present[who]; }
void session_set_players(int n) { for (int w = 1; w < SESSION_PLAYERS; w++) present[w] = w < n; }
int  session_players(void) { int n = 0; for (int w = 0; w < SESSION_PLAYERS; w++) n += present[w]; return n; }
