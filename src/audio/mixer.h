/*
 * mixer: adds every sound playing into one stream of samples for the sound
 * device. Pure arithmetic on memory: no SDL, no clock, no files, so the tests
 * read its samples directly.
 *
 * Two kinds of player. A stream (the music, each ambience) is read from its
 * compressed bytes as it plays, a few hundredths of a second at a time, so ten
 * minutes of music costs kilobytes of memory, not a hundred megabytes. A
 * voice is one playing of a short sound, whose samples were all unpacked once
 * at the start.
 *
 * No locks inside. The sound device calls mixer_fill from a thread of its own,
 * so the window holds the device's lock round every other call here
 * (window/sound_out.c).
 */
#ifndef VEREDAS_MIXER_H
#define VEREDAS_MIXER_H

#include <stdbool.h>
#include <stdint.h>

/* Samples a second, on each of the two channels. Every recording must have
 * this rate: nothing here converts one to another. */
#define MIXER_RATE 44100
/* How many streams, unpacked sounds and voices there is room for. */
enum { MIXER_STREAMS = 8, MIXER_CLIPS = 32, MIXER_VOICES = 16 };
/* The two volumes the player sets. */
enum { MIXER_MUSIC, MIXER_EFFECTS, MIXER_GROUPS };
/* How long a change of a group's volume takes: a jump would click. */
#define MIXER_GROUP_FADE_MS 80

/* stb_vorbis's decoder. Named without its fields, as content.h does, so only
 * mixer.c sees that library. */
struct stb_vorbis;

/* A loudness on its way to a new one: step is added every sample until it
 * arrives. */
typedef struct {
    float now, target, step;
} Fade;

typedef struct {
    struct stb_vorbis *file; /* NULL: nothing in this place */
    bool loop;
    int group;
    Fade gain;
} MixStream;

typedef struct {
    float *samples; /* one channel, from malloc */
    int count;
} MixClip;

typedef struct {
    int clip; /* -1: free */
    int at;   /* the next sample */
    float gain;
    int group;
} MixVoice;

typedef struct {
    MixStream streams[MIXER_STREAMS];
    MixClip clips[MIXER_CLIPS];
    int clip_count;
    MixVoice voices[MIXER_VOICES];
    Fade groups[MIXER_GROUPS];
    uint32_t started; /* voices started since mixer_init, for the tests */
} Mixer;

/* Silent, with room for everything, both groups at full. */
void mixer_init(Mixer *m);
/* Gives back all its memory. The device must have stopped calling fill. */
void mixer_free(Mixer *m);

/* Unpacks a short sound and returns its number for mixer_play, or -1: not an
 * Ogg Vorbis file, another rate, no room or no memory. Stereo becomes one
 * channel. The bytes are not needed afterwards. */
int mixer_add_clip(Mixer *m, const uint8_t *ogg, int size);
/* Plays a clip once at gain (1 is as recorded). False with every voice busy
 * or no such clip. */
bool mixer_play(Mixer *m, int clip, int group, float gain);

/* Starts a recording in a stream's place, in place of any there, silent until
 * mixer_stream_gain. The bytes must stay for as long as it plays. False, the
 * place then empty, for anything mixer_add_clip would refuse. */
bool mixer_stream_open(Mixer *m, int stream, const uint8_t *ogg, int size,
                       bool loop, int group);
/* Its loudness, reached evenly over fade_ms. A stream at 0 stands still and
 * costs nothing: it goes on from there when it is wanted again. */
void mixer_stream_gain(Mixer *m, int stream, float gain, int fade_ms);
/* Whether it is still going: false for an empty place, and once a recording
 * that does not loop has come to its end. */
bool mixer_stream_on(const Mixer *m, int stream);
/* A group's volume, over MIXER_GROUP_FADE_MS. */
void mixer_group_gain(Mixer *m, int group, float gain);

/* The next frames samples of everything, left and right by turns, so out
 * holds 2 * frames. Loud moments are cut at the largest value, never wrapped
 * round into noise. */
void mixer_fill(Mixer *m, int16_t *out, int frames);

#endif
