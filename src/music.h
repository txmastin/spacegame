#ifndef MUSIC_H
#define MUSIC_H

/* Music, and the little sounds. Everything here is safe to call with no sound device: the game
   just runs silent. */

void music_init(void);       // opens the audio device; call once after SDL_Init
void music_shutdown(void);

// The start menu's song, looping, if it isn't playing already.
void music_play_menu(void);

/* The game's song, looping for as long as the game runs: whatever is
   playing fades out over `fade_out_ms` first, then it fades in. */
void music_play_game(int fade_out_ms);

// Landed on an asteroid: its own song, looping, the same way (nothing if it's on already).
void music_play_asteroid(int fade_out_ms);

// Once a frame: starts the next song when the last has faded.
void music_update(void);

// Fades out whatever is playing over `ms` milliseconds.
void music_fade_out(int ms);

// One soft click of text being typed out, its pitch a little different each time.
void sound_type_click(void);

// A reaction's little sound: a Mood (emote.h).
void sound_emote(int mood);

#endif // MUSIC_H
