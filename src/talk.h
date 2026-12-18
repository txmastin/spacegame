#ifndef TALK_H
#define TALK_H

/* A conversation with one person: a greeting, a few questions, and answers
   that depend on how much they like you. No graphics here; the station draws
   whatever this reports. */

void talk_begin(int person);
int  talk_person(void);           // -1 when nobody is being talked to

const char* talk_reply(void);     // what they last said

#define TALK_MAX_OPTIONS 10  // at least every question there is (talk.c checks)
int         talk_option_count(void);
const char* talk_option(int index);

// Picks an option. Returns 0 if that ended the conversation.
int talk_choose(int index);

void talk_end(void);

// After a choice: they offered to teach you to fight (a mercenary). Reading
// it clears it; the station opens their training then.
int talk_take_training(void);

#endif // TALK_H
