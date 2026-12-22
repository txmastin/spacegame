#ifndef MAIL_H
#define MAIL_H

/* Your post: letters and packages sent to you, waiting at the Post Office
   in Kestrel Port till you come for them. A letter is read; a package is
   collected (credits inside go to you). Part of the world, so it's saved. */

#define MAIL_MAX 16

typedef enum { MAIL_LETTER, MAIL_PACKAGE } MailKind;
typedef enum { MAIL_WAITING, MAIL_READ } MailState;   // a package read is a package collected

typedef struct {
    unsigned char kind;       // MailKind
    unsigned char state;      // MailState
    unsigned char used;
    unsigned char pad;
    int  day;                 // when it arrived
    int  credits;             // inside a package
    char from[32];
    char subject[48];
    char body[240];
} Mail;

typedef struct {
    Mail items[MAIL_MAX];
} MailRecord;

// Something for you, at the Post Office from today. The oldest read item
// makes room when the box is full. 0 if there's no room at all.
int mail_send(MailKind kind, const char* from, const char* subject, const char* body, int credits);

int mail_count(void);                 // in the box, newest first by index
const Mail* mail_get(int index);
int mail_waiting(void);               // not yet read or collected
// Opens it: a letter is marked read; a package's credits are yours.
// Returns the credits it held.
int mail_open(int index);

#endif
