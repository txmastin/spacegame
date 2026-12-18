#ifndef JOB_H
#define JOB_H

/* Odd jobs inside the stations: the on-foot cousin of the space contracts.
   People with a faction behind them post work on their district's contract
   board, and will offer it if you ask. The daily update keeps a few going in
   every district, so there is always something.

     Deliver  the giver hands you something; take it to someone else.
     Fetch    go and collect something from someone; bring it back.
     Cull     clear a group of rats, thugs or pirates out of a tunnel; report
              back.

   A finished job pays in credits, makes the giver like you more, gives their
   faction a little ground, and starts a rumor about you. No graphics here. */

#define JOB_MAX          32
#define JOB_ACTIVE_MAX    5
#define JOB_POSTED_DAYS   5    // unaccepted work goes stale after this

typedef enum { JOB_DELIVER, JOB_FETCH, JOB_CULL } JobKind;

typedef enum {
    JOB_FREE,
    JOB_POSTED,     // on the board, not taken
    JOB_ACTIVE,     // taken: carrying the parcel, or on the way to it
    JOB_READY       // the hard part is done; go back to the giver
} JobState;

typedef struct {
    unsigned char kind;       // JobKind
    unsigned char state;      // JobState
    short         giver;      // person
    short         other;      // recipient or holder; -1 for a cull
    signed char   station;    // the giver's
    signed char   district;   // the giver's: where it is posted
    signed char   group;      // cull: the foes' group
    signed char   foe_kind;   // cull: what they are, for the text
    short         killed, needed;
    int           reward;
    int           posted_day;
    char          item[32];   // "a sealed case"
} Job;

void job_init(void);

// One day: stale postings come down, new ones go up. Called by the daily update.
void job_daily(int today);

int        job_count(void);            // slots
const Job* job_get(int j);

// Work posted in a district and not yet taken, and work you have taken.
int job_posted_in(int district, int out[], int max);
int job_active(int out[], int max);

// What the giver has on offer, if anything (-1).
int job_offered_by(int person);

// Takes a posted job. Returns 0 if you already have as many as you can carry.
int job_accept(int j);

/* What talking to this person can do for one of your jobs: hand over, pick
   up, or report in. Returns the job, or -1. */
int job_step_with(int person);

/* Does that step. Returns the credits paid (0 if the job carries on, as when
   you have just picked something up). */
int job_do_step(int j);

// A foe you put down. Counts toward any cull of its group.
void job_foe_down(int foe);

// Once, after something you did finished a job's hard part: "Job done".
int job_take_ready_notice(void);

// "Clear the vent rats out of the Service Tunnel" -- what it is.
void job_title(int j, char* out, int size);
// "Take it to Vale Ordonez in The Hub, Kestrel Port." -- what to do next.
void job_next_step(int j, char* out, int size);
// The line on the board: title, giver, pay.
void job_board_line(int j, int here, char* out, int size);   // here: the board's district
// How the giver puts it, when you ask for work.
void job_pitch(int j, char* out, int size);

#endif // JOB_H
