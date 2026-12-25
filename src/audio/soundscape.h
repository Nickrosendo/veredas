/*
 * soundscape: decides what should be heard, from what the screen shows. The
 * window tells it a few facts each frame; it answers how loud each ambience
 * should be, which short sounds start now, and when the next piece of music
 * does. Only rules: it plays nothing, reads no clock of its own and never sees
 * the simulation, so sound cannot change a world, and a test can walk it
 * through an hour in a moment.
 */
#ifndef VEREDAS_SOUNDSCAPE_H
#define VEREDAS_SOUNDSCAPE_H

#include <stdbool.h>
#include <stdint.h>

#include "sounds.h"
#include "vfx.h" /* VFX_KINDS: the drawn effects bring the short sounds */

/* The quiet between two pieces of music, at least and at most, and the wait
 * before the first. */
#define MUSIC_GAP_MIN_MS 60000u
#define MUSIC_GAP_MAX_MS 120000u
#define MUSIC_FIRST_MS 4000u
/* A new season need not wait for that: its piece starts this long after the
 * last one ended. Only while a season lasts at least as long as a piece does,
 * about a minute: in shorter ones the music would never rest. */
#define MUSIC_REST_MS 10000u
#define MUSIC_SEASON_MIN_MS 60000
/* The night layer is heard only when the dark, a third of a day, lasts this
 * long: time to fade in, be there, and fade out. With days of 60 ticks that is
 * at 1 and 2 ticks a second (20 and 10 seconds of dark); at 5 it is 4 seconds,
 * and a layer that came and went that often would only be restless. */
#define NIGHT_MIN_MS 8000
/* The most pieces a pack's music is chosen from. */
enum { MUSIC_PIECES_MAX = 16 };
/* The most short sounds started in one frame. */
enum { SOUND_CUES_MAX = 8 };

/* What the window shows at a frame. */
typedef struct {
    uint64_t now_ms;      /* the window's clock */
    bool world;           /* a living world is on screen: not its ancestors, not
                           * a skip ahead, not one that has died out */
    bool still;           /* paused, or waiting on a question */
    int zoom;             /* a CAMERA_ value */
    int level;            /* a LEVEL_ value */
    int speed;            /* ticks a second */
    float light;          /* years_light: 1 at noon, 0 at midnight */
    int season;           /* a SEASON_ value; spring before there is a world */
    int ticks_per_year, ticks_per_day; /* the world's settings: with speed, how
                           * long a season and a night last for the player */
    int weather;          /* a WEATHER_ value, and how strongly it is drawn */
    float weather_strength;
    float water;          /* the share of the view that is water, 0 to 1 */
    uint32_t effects[VFX_KINDS]; /* Vfx.plays: drawn effects started so far */
    uint32_t notices;     /* Notices.total */
    bool loss;            /* the followed animal's death card is up */
    uint32_t clicks;      /* buttons pressed so far */
    int pieces;           /* pieces of music there are */
    int piece_seasons[MUSIC_PIECES_MAX]; /* SoundFile.seasons of each */
    bool music_on;        /* one is playing */
} SoundFacts;

typedef struct {
    int kind; /* a SOUND_ value */
    float gain;
} SoundCue;

typedef struct {
    float ambience[SOUND_AMBIENCES]; /* by kind - SOUND_AMBIENCE_FIRST */
    SoundCue cues[SOUND_CUES_MAX];
    int cue_count;
    int music; /* the piece to start now, or -1 */
    float night; /* how loud the night layer over the music is, 0 to 1 */
} SoundOrders;

typedef struct {
    bool started;
    /* The counts at the last frame: what has been added since is new. */
    uint32_t effects[VFX_KINDS];
    uint32_t notices, clicks;
    bool loss;
    uint64_t heard_ms[SOUND_KINDS]; /* when each kind last started, plus 1; 0 never */
    /* The music: how often each piece has started, the last one, and when the
     * next may start. */
    uint32_t plays[MUSIC_PIECES_MAX];
    int last;
    int season; /* the one the last piece was picked in */
    bool was_on;
    uint64_t next_ms, rest_ms; /* rest_ms: when it may, should the season be new */
    uint32_t random; /* its own numbers: the world's are never drawn from */
} Soundscape;

/* seed makes the music's order and gaps: any number, another each sitting. */
void soundscape_init(Soundscape *s, uint32_t seed);
void soundscape_step(Soundscape *s, const SoundFacts *f, SoundOrders *out);
/* How much of an animal's sound reaches the view, 0 to 1: less further out and
 * at higher speeds, where hundreds of animals would only be noise; none from
 * Far on, nor at 60 ticks a second. */
float soundscape_reach(int zoom, int speed);

#endif
