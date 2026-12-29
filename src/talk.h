#ifndef TALK_H
#define TALK_H

#include "story.h"

/* A conversation with one person: a greeting, a few questions, and answers
   that depend on how much they like you. No graphics here; the station draws
   whatever this reports. */

void talk_begin(int person);
int  talk_person(void);           // -1 when nobody is being talked to

const char* talk_reply(void);     // what they last said
// Who said it, when it was someone else (a scene in a story); else "".
const char* talk_reply_speaker(void);
// The reply is something happening, not said: no quote marks.
int talk_reply_narration(void);
// How the last thing said went down, theirs and yours: a Mood (emote.h)
// each, MOOD_NONE for nothing to show. Reading clears them.
void talk_take_moods(int* them, int* you);
// Someone else on the deck reacting to it (a people index, -1 if nobody),
// and how. Reading clears it.
int talk_take_other_mood(int* mood);
// Whether their reaction waits till the words are out (read once).
int talk_take_late(void);
// A line for the screen's notice from the last thing said (read once), or NULL.
const char* talk_take_notice(void);
// Mid-conversation, what's said next comes from a story's scene.
void talk_show(const StoryReply* said);
// Starts a conversation that opens on `said` (story.h) instead of a greeting.
void talk_begin_with(int person, const StoryReply* said);
// What they called after you as you left, once; NULL if nothing.
const char* talk_take_parting(void);

#define TALK_MAX_OPTIONS 16  // at least every question there is (talk.c checks)
int         talk_option_count(void);
const char* talk_option(int index);
// Whether that option starts or has to do with a mission or contract (drawn apart).
int talk_option_is_mission(int index);

// Picks an option. Returns 0 if that ended the conversation.
int talk_choose(int index);

void talk_end(void);

// After a choice: they offered to teach you to fight (a mercenary). Reading
// it clears it; the station opens their training then.
int talk_take_training(void);
// After a choice: Port Development's liaison is showing you its contracts.
// Reading it clears it; the station opens that list then.
int talk_take_contracts(void);

#endif // TALK_H
