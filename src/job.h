#ifndef JOB_H
#define JOB_H

/* Odd jobs inside the stations: the on-foot cousin of the space contracts.
   People with a faction behind them post work on their district's contract
   board, and will offer it if you ask. About one new job goes up a day
   (some days none, some two), never more than JOB_POSTED_MAX waiting in all.

     Deliver  the giver hands you something; take it to someone else.
     Fetch    go and collect something from someone; bring it back.
     Cull     clear a group of rats, thugs or pirates out of a tunnel; report
              back.

     Recover  something lost in the underways, on floor 3 to 6 under one of
              the giver's passages: one of the foes on that floor has it.
              Put them down till it turns up, and bring it back.

     Wanted   someone is looking for a piece of the better salvage (a sensor
              core, a nav processor...): find one, as foes drop them, and
              bring it. They pay well over what a trader would.

     Passenger someone wants passage to another station: they follow you
              on foot and come along however you travel, and get off when
              you arrive. They stay in that station's hostel, and after a
              few days want taking home again.

   Deliveries and fetches sometimes have more to them (JobTwist): due in
   three days, a thug waiting at the far end, or a drop after dark.

   A finished job pays in credits, makes the giver like you more, gives their
   faction a little ground, and starts a rumor about you. A failed one costs
   you the giver's goodwill. No graphics here. */

#define JOB_MAX          32
#define JOB_ACTIVE_MAX    5
#define JOB_POSTED_DAYS   6    // unaccepted work goes stale after this
#define JOB_POSTED_MAX    9    // waiting to be taken, every station together

typedef enum { JOB_DELIVER, JOB_FETCH, JOB_CULL, JOB_PASSENGER, JOB_RECOVER, JOB_WANTED } JobKind;

// What else there is to a delivery or a fetch.
typedef enum {
    TWIST_NONE,
    TWIST_RUSH,       // due within JOB_RUSH_DAYS of taking it; late, it fails
    TWIST_AMBUSH,     // a thug is waiting where you're going (you aren't told)
    TWIST_NIGHT_DROP  // deliver: left at a quiet spot after dark, not handed over
} JobTwist;

#define JOB_RUSH_DAYS 3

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
    signed char   group;      // cull: the foes' group; recover: the passage's (deep_group_of_passage)
    signed char   foe_kind;   // cull: what they are, for the text; wanted: the Salvage
    short         killed, needed;   // recover: `needed` is the floor it is on
    int           reward;
    int           posted_day;
    char          item[32];   // "a sealed case"
    unsigned char twist;      // JobTwist
    unsigned char sprung;     // the ambush has happened
    signed char   dest;       // passenger: the station they want; night drop: the drop's station
    short         drop_x, drop_y;
    int           due_day;    // rush: the last day it counts
} Job;

// A job's title, from the job itself (a finished one, say).
void job_title_of(const Job* job, char* out, int size);

/* The job as a list of things to do, for the journal: each step's words and
   whether it is done. `finished`: the job is over and done, every step
   ticked. Returns how many steps. */
#define JOB_STEPS_MAX  4
#define JOB_STEP_TEXT 256
int job_checklist(const Job* job, int finished, char lines[][JOB_STEP_TEXT], int done[], int max);

void job_init(void);
void job_start(void);        // a new game's first postings: one or two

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
// Why taking job `j` isn't possible, or NULL if it is.
const char* job_accept_problem(int j);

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
// What to say about it: "Job done. Go back and tell them.", or what turned up.
const char* job_ready_line(void);

/* Something gone wrong to tell the player about (a rush job missed), once;
   NULL when nothing has. */
const char* job_take_failed_notice(void);

/* Called every frame you're on foot on a station (not in a cave). Keeps any
   passenger at your heels and lets them off at their station (`said` gets
   their goodbye, else is emptied). */
void job_on_station(int station, int px, int py, char* said, int said_size);

/* An ambush due where you are now: the job, with what the thug says in
   `line`; -1 if none. Mark it sprung with job_ambush_sprung once the thug
   is down on the deck. */
int  job_ambush_due(int station, int district, char* line, int line_size);
void job_ambush_sprung(int j);
/* You lost to the thug: they took what you were carrying for every job
   whose ambush has been sprung. Those jobs fail, and the givers like you
   less (told through job_take_failed_notice). */
void job_robbed(void);

/* A night drop's spot at (x, y) on this station: the job, or -1. */
int  job_drop_at(int station, int x, int y);
// For marking them: the drop spots of the jobs you've taken, on `station`.
int  job_drop_spots(int station, int xs[], int ys[], int max);

// "Clear the vent rats out of the Service Tunnel" -- what it is.
void job_title(int j, char* out, int size);
// "Take it to Vale Ordonez in The Hub, Kestrel Port." -- what to do next.
void job_next_step(int j, char* out, int size);
// The line on the board: title, giver, pay.
void job_board_line(int j, int here, char* out, int size);   // here: the board's district
// How the giver puts it, when you ask for work.
void job_pitch(int j, char* out, int size);
/* Whether someone talks about work curtly: the shady (the Black Market,
   pirates) and anyone who doesn't like you. Everyone else is friendly. */
#define JOB_LIKING_FOR_WARMTH 25
int  job_person_gruff(int person);

// After a load (deep.c): old culls' tunnel groups, as the floors' groups.
void job_tunnels_closed(void);

#endif // JOB_H
