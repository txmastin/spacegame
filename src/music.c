#include "music.h"

#include <SDL.h>
#include <SDL_mixer.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "emote.h"

#define MENU_SONG "assets/music/intro.mp3"
#define GAME_SONG   "assets/music/gameloop.mp3"   // the game's own, round and round
#define COMBAT_SONG "assets/music/loop2.mp3"      // while there's a fight on
#define ASTEROID_SONG "assets/music/asteroidloop.mp3"   // walking about on a rock
#define MUSIC_VOLUME 72   // of MIX_MAX_VOLUME (128): under the talk and the game

static int ready = 0;
static Mix_Music* menu_song = NULL;
static Mix_Music* game_song = NULL;
static Mix_Music* combat_song = NULL;
static Mix_Music* asteroid_song = NULL;
static Mix_Music* wanted = NULL;      // the song playing, or on its way
static Mix_Music* playing = NULL;     // the song actually playing (or fading out)

/* Where each song got to, so coming back to one picks it up there rather
   than at its start every time. */
#define PLACES 6
static struct { Mix_Music* song; double at; } places[PLACES];

static double place_of(Mix_Music* song) {
    for (int i = 0; i < PLACES; i++) if (places[i].song == song) return places[i].at;
    return 0.0;
}

static void remember_place(Mix_Music* song, double at) {
    if (!song || at < 0.0) return;
    double length = Mix_MusicDuration(song);
    if (length > 0.0 && at >= length) at = 0.0;   // at the very end: round again
    for (int i = 0; i < PLACES; i++)
        if (places[i].song == song || !places[i].song) { places[i].song = song; places[i].at = at; return; }
}

// Fades `song` in from wherever it was left, looping.
static void resume(Mix_Music* song, int fade_in_ms) {
    if (Mix_FadeInMusicPos(song, -1, fade_in_ms, place_of(song)) != 0)
        Mix_FadeInMusic(song, -1, fade_in_ms);   // can't seek this one: from the top
    playing = song;
}
static Mix_Music* next_song = NULL;   // to start once the one playing has faded
static int next_fade_in = 0;

/* The typing click, made here rather than loaded: a soft wooden tick, a
   little sine knock under a breath of filtered noise, gone in 30 ms. A few
   of them a shade apart in pitch, picked at random so it never drones. */
#define CLICKS      7
#define CLICK_RATE  44100
#define CLICK_LEN   (CLICK_RATE * 30 / 1000)
static Mix_Chunk* clicks[CLICKS];

static void put_le(Uint8* p, Uint32 v, int bytes) {
    for (int i = 0; i < bytes; i++) p[i] = (Uint8)(v >> (8 * i));
}

/* A sound made here: `n` samples of mono at CLICK_RATE, -1..1, wrapped as a
   16-bit WAV in memory so the mixer converts it to whatever it runs at. */
static Mix_Chunk* chunk_from(const float* samples, int n) {
    static Uint8 wav[44 + CLICK_RATE * 2];   // up to a second
    if (n > CLICK_RATE) n = CLICK_RATE;
    memcpy(wav, "RIFF", 4);  put_le(wav + 4, (Uint32)(36 + n * 2), 4);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put_le(wav + 16, 16, 4); put_le(wav + 20, 1, 2); put_le(wav + 22, 1, 2);
    put_le(wav + 24, CLICK_RATE, 4); put_le(wav + 28, CLICK_RATE * 2, 4);
    put_le(wav + 32, 2, 2); put_le(wav + 34, 16, 2);
    memcpy(wav + 36, "data", 4); put_le(wav + 40, (Uint32)(n * 2), 4);
    for (int i = 0; i < n; i++) {
        float v = samples[i] < -1.0f ? -1.0f : samples[i] > 1.0f ? 1.0f : samples[i];
        put_le(wav + 44 + i * 2, (Uint16)(Sint16)(v * 32000.0f), 2);
    }
    return Mix_LoadWAV_RW(SDL_RWFromConstMem(wav, (int)(44 + n * 2)), 1);
}

static Mix_Chunk* make_click(float pitch, unsigned seed) {
    static float out[CLICK_LEN];
    float low = 0.0f;
    for (int i = 0; i < CLICK_LEN; i++) {
        float t = (float)i / CLICK_RATE;
        float attack = t < 0.0015f ? t / 0.0015f : 1.0f;   // no snap at the start
        float knock = sinf(2.0f * 3.14159265f * 520.0f * pitch * t) * expf(-t / 0.006f);
        seed = seed * 1103515245u + 12345u;
        float noise = ((seed >> 9) & 0xffff) / 32768.0f - 1.0f;
        low += (noise - low) * 0.18f;                        // muffled: no hiss
        float s = attack * (0.75f * knock + 0.5f * low * expf(-t / 0.003f));
        out[i] = s * 9000.0f / 32000.0f;
    }
    return chunk_from(out, CLICK_LEN);
}

/* The reactions' sounds (emote.h), soft like the clicks:
   good, two notes up, one a hop; neutral, a breath out; bad, two notes
   sliding down, one a shake. */
static Mix_Chunk* moods[MOOD_COUNT];

// A note from `at` seconds, `len` long, sliding f0 to f1, rounded at both ends.
static void note(float* out, int n, float at, float len, float f0, float f1, float level) {
    float phase = 0.0f;
    for (int i = (int)(at * CLICK_RATE); i < n && i < (int)((at + len) * CLICK_RATE); i++) {
        float u = (i - at * CLICK_RATE) / (len * CLICK_RATE);   // 0..1 through it
        float f = f0 + (f1 - f0) * u;
        phase += 2.0f * 3.14159265f * f / CLICK_RATE;
        float env = sinf(3.14159265f * u);                      // swells and fades
        env *= env;
        out[i] += level * env * (sinf(phase) + 0.25f * sinf(2.0f * phase));
    }
}

/* A purr: a low rumble, pulsed some 26 times a second (a cat's larynx),
   over two breaths: a longer one out, a softer one in. Muffled noise with a
   low hum under it, so small speakers that can't play the pulse itself
   still give its flutter. */
static Mix_Chunk* purr;

static Mix_Chunk* make_purr(void) {
    enum { N = CLICK_RATE * 95 / 100 };
    static float out[N];
    unsigned seed = 2718u;
    float low = 0.0f, lower = 0.0f, phase = 0.0f;
    const float out_len = 0.52f, gap = 0.06f, in_len = 0.34f;
    for (int i = 0; i < N; i++) {
        float t = (float)i / CLICK_RATE;
        float breath;   // how loud this breath is, swelling and fading
        if (t < out_len)                      breath = sinf(3.14159265f * t / out_len);
        else if (t < out_len + gap)           breath = 0.0f;
        else if (t < out_len + gap + in_len)  breath = 0.6f * sinf(3.14159265f * (t - out_len - gap) / in_len);
        else                                  breath = 0.0f;
        float rate = t < out_len ? 25.5f : 27.5f;          // a shade quicker breathing in
        phase += 2.0f * 3.14159265f * rate / CLICK_RATE;
        float pulse = 0.5f + 0.5f * sinf(phase);
        pulse = pulse * pulse * pulse;                      // short knocks, not a wobble
        seed = seed * 1103515245u + 12345u;
        float noise = ((seed >> 9) & 0xffff) / 32768.0f - 1.0f;
        low += (noise - low) * 0.05f;
        lower += (low - lower) * 0.12f;                     // down to a rumble
        float hum = sinf(2.0f * 3.14159265f * 95.0f * t) + 0.5f * sinf(2.0f * 3.14159265f * 190.0f * t);
        out[i] = breath * pulse * (lower * 3.2f + hum * 0.16f);
    }
    return chunk_from(out, N);
}

static Mix_Chunk* make_mood(Mood mood) {
    enum { N = CLICK_RATE * 6 / 10 };
    static float out[N];
    memset(out, 0, sizeof(out));
    switch (mood) {
        case MOOD_GOOD:   // one on each hop: they land at 0 and 0.21 s
            note(out, N, 0.00f, 0.075f, 620.0f, 700.0f, 0.30f);
            note(out, N, 0.21f, 0.085f, 820.0f, 900.0f, 0.26f);
            break;
        case MOOD_NEUTRAL: {   // air through the nose, low and muffled
            unsigned seed = 4242u;
            float low = 0.0f, lower = 0.0f;
            for (int i = 0; i < CLICK_RATE * 22 / 100; i++) {
                float u = (float)i / (CLICK_RATE * 22 / 100);
                seed = seed * 1103515245u + 12345u;
                float noise = ((seed >> 9) & 0xffff) / 32768.0f - 1.0f;
                low += (noise - low) * 0.08f;
                lower += (low - lower) * 0.15f;
                float env = u < 0.2f ? u / 0.2f : (1.0f - u) / 0.8f;
                out[i] = lower * env * 2.2f;
            }
            note(out, N, 0.0f, 0.18f, 150.0f, 120.0f, 0.10f);
            break;
        }
        case MOOD_BAD:    // two "nuh"s, each lower, on the shakes
            note(out, N, 0.00f, 0.13f, 300.0f, 250.0f, 0.30f);
            note(out, N, 0.26f, 0.15f, 250.0f, 195.0f, 0.30f);
            break;
        default:
            return NULL;
    }
    return chunk_from(out, N);
}

void music_init(void) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        SDL_Log("No audio: %s", SDL_GetError());
        return;
    }
    if ((Mix_Init(MIX_INIT_MP3) & MIX_INIT_MP3) == 0)
        SDL_Log("No MP3 support: %s", Mix_GetError());
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) != 0) {
        SDL_Log("Couldn't open audio: %s", Mix_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return;
    }
    ready = 1;
    Mix_VolumeMusic(MUSIC_VOLUME);
    for (int i = 0; i < CLICKS; i++) {
        clicks[i] = make_click(0.88f + 0.04f * i, 7919u * (i + 1));
        if (clicks[i]) Mix_VolumeChunk(clicks[i], 40);
    }
    for (int m = MOOD_NONE + 1; m < MOOD_COUNT; m++) {
        moods[m] = make_mood((Mood)m);
        if (moods[m]) Mix_VolumeChunk(moods[m], 56);
    }
    purr = make_purr();
    if (purr) Mix_VolumeChunk(purr, 45);
}

void music_shutdown(void) {
    if (!ready) return;
    Mix_HaltMusic();
    Mix_HaltChannel(-1);
    for (int i = 0; i < CLICKS; i++) {
        if (clicks[i]) Mix_FreeChunk(clicks[i]);
        clicks[i] = NULL;
    }
    for (int m = 0; m < MOOD_COUNT; m++) {
        if (moods[m]) Mix_FreeChunk(moods[m]);
        moods[m] = NULL;
    }
    if (purr) Mix_FreeChunk(purr);
    purr = NULL;
    if (menu_song) Mix_FreeMusic(menu_song);
    if (game_song) Mix_FreeMusic(game_song);
    if (combat_song) Mix_FreeMusic(combat_song);
    if (asteroid_song) Mix_FreeMusic(asteroid_song);
    menu_song = game_song = combat_song = asteroid_song = next_song = wanted = playing = NULL;
    Mix_CloseAudio();
    Mix_Quit();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    ready = 0;
}

void music_play_menu(void) {
    if (!ready) return;
    if (!menu_song) {
        menu_song = Mix_LoadMUS(MENU_SONG);
        if (!menu_song) { SDL_Log("Couldn't load %s: %s", MENU_SONG, Mix_GetError()); ready = 0; return; }
    }
    next_song = NULL;
    wanted = menu_song;
    if (playing == menu_song && Mix_PlayingMusic() && !Mix_FadingMusic()) return;
    if (Mix_PlayingMusic() && playing) remember_place(playing, Mix_GetMusicPosition(playing));
    Mix_HaltMusic();
    resume(menu_song, 800);
}

void music_fade_out(int ms) {
    if (ready && Mix_PlayingMusic()) Mix_FadeOutMusic(ms);
}

// Moves over to `song` (loading it the first time), unless it's already the one.
static void switch_to(Mix_Music** song, const char* path, int fade_out_ms, int fade_in_ms) {
    if (!ready) return;
    if (!*song) {
        *song = Mix_LoadMUS(path);
        if (!*song) { SDL_Log("Couldn't load %s: %s", path, Mix_GetError()); return; }
    }
    if (wanted == *song) return;
    wanted = *song;
    next_song = *song;
    next_fade_in = fade_in_ms;
    if (Mix_PlayingMusic()) Mix_FadeOutMusic(fade_out_ms);
}

void music_play_game(int fade_out_ms) { switch_to(&game_song, GAME_SONG, fade_out_ms, 2000); }

/* A fight: its song, quick, from the top each time; the one it broke into
   is kept where it was, and picks up from there once the fight is done. */
void music_play_combat(void) {
    if (!ready || (combat_song && wanted == combat_song)) return;
    switch_to(&combat_song, COMBAT_SONG, 500, 300);
    if (combat_song) remember_place(combat_song, 0.0);
}
// The underways: the fight's song as their own, carried on from where it was rather than started over.
void music_play_underway(int fade_out_ms) { switch_to(&combat_song, COMBAT_SONG, fade_out_ms, 2000); }
void music_play_asteroid(int fade_out_ms) { switch_to(&asteroid_song, ASTEROID_SONG, fade_out_ms, 2000); }

void music_update(void) {
    if (!ready) return;
    // Keep track of where the song is, right up till it has faded away.
    if (playing && Mix_PlayingMusic()) remember_place(playing, Mix_GetMusicPosition(playing));
    if (Mix_PlayingMusic()) return;
    if (!next_song) return;
    resume(next_song, next_fade_in);   // round and round, from where it was
    next_song = NULL;
}

void sound_type_click(void) {
    if (!ready) return;
    Mix_Chunk* k = clicks[rand() % CLICKS];
    if (k) Mix_PlayChannel(-1, k, 0);   // none free: this one is skipped
}

void sound_purr(void) {
    if (!ready || !purr) return;
    Mix_PlayChannel(-1, purr, 0);
}

void sound_emote(int mood) {
    if (!ready || mood <= MOOD_NONE || mood >= MOOD_COUNT || !moods[mood]) return;
    Mix_PlayChannel(-1, moods[mood], 0);
}
