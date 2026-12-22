#ifndef JOURNAL_H
#define JOURNAL_H

#include "job.h"
#include "mission.h"

/* The journal: what you've been up to, in your own words, a dated entry at a
   time (the running account), and your jobs as lists of things to do that
   tick off as you go. Kept in the save. */

#define JOURNAL_ENTRIES 96    // the oldest go once it is full
#define JOURNAL_TEXT   220
#define JOURNAL_DONE     6    // finished jobs kept, ticked off or failed

typedef struct {
    int   day;
    short minute;             // of the day
    char  text[JOURNAL_TEXT];
} JournalEntry;

typedef struct {
    Job           job;        // as it stood when it ended
    unsigned char failed;
    int           day;
} JournalDone;

// A space contract that ended: paid, or lost with the ship.
typedef struct {
    Mission       mission;    // as it stood when it ended
    unsigned char failed;
    int           day;
} JournalContract;

typedef struct {
    JournalEntry entries[JOURNAL_ENTRIES];
    int          count;
    JournalDone  done[JOURNAL_DONE];
    int          done_count;
    JournalContract contracts[JOURNAL_DONE];
    int          contract_count;
} JournalRecord;

void journal_init(void);                      // a new game: blank pages
void journal_add(const char* fmt, ...);       // an entry, dated now
void journal_job_closed(const Job* job, int failed);
void journal_contract_closed(const Mission* m, int failed);

#endif
