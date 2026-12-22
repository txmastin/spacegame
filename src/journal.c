#include "journal.h"
#include "world.h"
#include "clock.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static JournalRecord* J(void) { return &world.journal; }

void journal_init(void) { memset(&world.journal, 0, sizeof(world.journal)); }

void journal_add(const char* fmt, ...) {
    JournalRecord* j = J();
    if (j->count == JOURNAL_ENTRIES) {
        memmove(&j->entries[0], &j->entries[1], sizeof(j->entries[0]) * (JOURNAL_ENTRIES - 1));
        j->count--;
    }
    JournalEntry* e = &j->entries[j->count++];
    e->day = clock_day();
    e->minute = (short)(clock_hour() * 60 + clock_minute());
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->text, sizeof(e->text), fmt, ap);
    va_end(ap);
}

void journal_contract_closed(const Mission* m, int failed) {
    JournalRecord* j = J();
    if (j->contract_count == JOURNAL_DONE) {
        memmove(&j->contracts[0], &j->contracts[1], sizeof(j->contracts[0]) * (JOURNAL_DONE - 1));
        j->contract_count--;
    }
    JournalContract* c = &j->contracts[j->contract_count++];
    c->mission = *m;
    c->failed = (unsigned char)(failed != 0);
    c->day = clock_day();
}

void journal_job_closed(const Job* job, int failed) {
    JournalRecord* j = J();
    if (j->done_count == JOURNAL_DONE) {
        memmove(&j->done[0], &j->done[1], sizeof(j->done[0]) * (JOURNAL_DONE - 1));
        j->done_count--;
    }
    JournalDone* d = &j->done[j->done_count++];
    d->job = *job;
    d->failed = (unsigned char)(failed != 0);
    d->day = clock_day();
}

