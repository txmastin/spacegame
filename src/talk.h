#ifndef TALK_H
#define TALK_H

/* A conversation with one person: a greeting, a few questions, and answers
   that depend on how much they like you. No graphics here; the station draws
   whatever this reports. */

void talk_begin(int person);
int  talk_person(void);           // -1 when nobody is being talked to

const char* talk_reply(void);     // what they last said

#define TALK_MAX_OPTIONS 6
int         talk_option_count(void);
const char* talk_option(int index);

// Picks an option. Returns 0 if that ended the conversation.
int talk_choose(int index);

void talk_end(void);

#endif // TALK_H
