#include "mixer.h"

#include <stddef.h> /* NULL */
#include <stdlib.h> /* malloc, free */

/* Only the names of the library's functions; its code is in vorbis_build.c. */
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_HEADER_ONLY
#include "vendor/stb_vorbis.c"

/* How many frames (a sample for each side) are worked out at once. Small: the
 * arrays for them are on the stack of the device's thread. */
enum { PIECE = 256 };
/* The longest short sound unpacked, in samples: ten seconds. Longer ones
 * belong in a stream. */
enum { CLIP_MAX = 10 * MIXER_RATE };

static void fade_to(Fade *r, float target, int fade_ms)
{
    int samples = fade_ms * MIXER_RATE / 1000;
    r->target = target;
    if (samples <= 0) {
        r->now = target;
    }
    r->step = samples > 0 ? (target - r->now) / (float)samples : 0.0f;
}

/* The loudness for the next sample. */
static float fade_next(Fade *r)
{
    if (r->now != r->target) {
        r->now += r->step;
        /* Arrived, or gone past, which adding up small steps can do. */
        if ((r->step >= 0.0f && r->now >= r->target) ||
            (r->step <= 0.0f && r->now <= r->target)) {
            r->now = r->target;
        }
    }
    return r->now;
}

void mixer_init(Mixer *m)
{
    *m = (Mixer){0};
    for (int i = 0; i < MIXER_VOICES; i++) {
        m->voices[i].clip = -1;
    }
    for (int i = 0; i < MIXER_GROUPS; i++) {
        m->groups[i] = (Fade){1.0f, 1.0f, 0.0f};
    }
}

static void close_stream(MixStream *st)
{
    if (st->file != NULL) {
        stb_vorbis_close(st->file);
    }
    *st = (MixStream){0};
}

void mixer_free(Mixer *m)
{
    for (int i = 0; i < MIXER_STREAMS; i++) {
        close_stream(&m->streams[i]);
    }
    for (int i = 0; i < m->clip_count; i++) {
        free(m->clips[i].samples);
    }
    mixer_init(m);
}

/* A decoder over the bytes, at its start; NULL when they are not a recording
 * the mixer can play. */
static stb_vorbis *open_file(const uint8_t *ogg, int size)
{
    if (ogg == NULL || size <= 0) {
        return NULL;
    }
    int error = 0;
    stb_vorbis *file = stb_vorbis_open_memory(ogg, size, &error, NULL);
    if (file != NULL && stb_vorbis_get_info(file).sample_rate != MIXER_RATE) {
        stb_vorbis_close(file);
        file = NULL;
    }
    return file;
}

int mixer_add_clip(Mixer *m, const uint8_t *ogg, int size)
{
    stb_vorbis *file = m->clip_count < MIXER_CLIPS ? open_file(ogg, size) : NULL;
    if (file == NULL) {
        return -1;
    }
    unsigned int length = stb_vorbis_stream_length_in_samples(file);
    float *samples = NULL;
    if (length > 0 && length <= CLIP_MAX) {
        samples = malloc(length * sizeof(samples[0]));
    }
    int count = 0;
    while (samples != NULL && count < (int)length) {
        int16_t piece[2 * PIECE];
        /* It counts the numbers it may write, not the frames, and returns
         * frames; a recording of one channel fills both sides. */
        int got = stb_vorbis_get_samples_short_interleaved(file, 2, piece, 2 * PIECE);
        if (got <= 0) {
            break;
        }
        for (int i = 0; i < got && count < (int)length; i++) {
            samples[count++] = ((float)piece[2 * i] + (float)piece[2 * i + 1]) * 0.5f;
        }
    }
    stb_vorbis_close(file);
    if (count == 0) {
        free(samples); /* free takes NULL and does nothing */
        return -1;
    }
    m->clips[m->clip_count] = (MixClip){samples, count};
    return m->clip_count++;
}

bool mixer_play(Mixer *m, int clip, int group, float gain)
{
    if (clip < 0 || clip >= m->clip_count) {
        return false;
    }
    for (int i = 0; i < MIXER_VOICES; i++) {
        if (m->voices[i].clip < 0) {
            m->voices[i] = (MixVoice){.clip = clip, .at = 0, .gain = gain, .group = group};
            m->started++;
            return true;
        }
    }
    return false;
}

bool mixer_stream_open(Mixer *m, int stream, const uint8_t *ogg, int size,
                       bool loop, int group)
{
    if (stream < 0 || stream >= MIXER_STREAMS) {
        return false;
    }
    MixStream *st = &m->streams[stream];
    close_stream(st);
    st->file = open_file(ogg, size);
    st->loop = loop;
    st->group = group;
    return st->file != NULL;
}

void mixer_stream_gain(Mixer *m, int stream, float gain, int fade_ms)
{
    if (stream >= 0 && stream < MIXER_STREAMS) {
        fade_to(&m->streams[stream].gain, gain, fade_ms);
    }
}

bool mixer_stream_on(const Mixer *m, int stream)
{
    return stream >= 0 && stream < MIXER_STREAMS && m->streams[stream].file != NULL;
}

void mixer_group_gain(Mixer *m, int group, float gain)
{
    fade_to(&m->groups[group], gain, MIXER_GROUP_FADE_MS);
}

/* Reads the stream's next frames into piece, going round when it loops, and
 * closing it when it has ended. Returns how many frames it has. */
static int read_stream(MixStream *st, int16_t *piece, int frames)
{
    int have = 0;
    bool from_start = false; /* two empty reads running: nothing in it */
    while (have < frames) {
        int got = stb_vorbis_get_samples_short_interleaved(st->file, 2, piece + 2 * have,
                                                           2 * (frames - have));
        if (got > 0) {
            have += got;
            from_start = false;
            continue;
        }
        if (!st->loop || from_start || !stb_vorbis_seek_start(st->file)) {
            close_stream(st);
            break;
        }
        from_start = true;
    }
    return have;
}

static void add_streams(Mixer *m, float *sum, float volume[MIXER_GROUPS][PIECE], int frames)
{
    for (int k = 0; k < MIXER_STREAMS; k++) {
        MixStream *st = &m->streams[k];
        if (st->file == NULL || (st->gain.now == 0.0f && st->gain.target == 0.0f)) {
            continue;
        }
        int16_t piece[2 * PIECE];
        int group = st->group; /* read_stream may close it, and clear these */
        Fade gain = st->gain;
        int have = read_stream(st, piece, frames);
        for (int i = 0; i < have; i++) {
            float g = fade_next(&gain) * volume[group][i];
            sum[2 * i] += g * (float)piece[2 * i];
            sum[2 * i + 1] += g * (float)piece[2 * i + 1];
        }
        if (st->file != NULL) {
            st->gain = gain;
        }
    }
}

static void add_voices(Mixer *m, float *sum, float volume[MIXER_GROUPS][PIECE], int frames)
{
    for (int k = 0; k < MIXER_VOICES; k++) {
        MixVoice *v = &m->voices[k];
        if (v->clip < 0) {
            continue;
        }
        const MixClip *clip = &m->clips[v->clip];
        for (int i = 0; i < frames && v->at < clip->count; i++, v->at++) {
            float x = clip->samples[v->at] * v->gain * volume[v->group][i];
            sum[2 * i] += x;
            sum[2 * i + 1] += x;
        }
        if (v->at >= clip->count) {
            v->clip = -1;
        }
    }
}

/* A float outside int16_t's range has no meaning converted to one (C calls it
 * undefined), so it is cut first. */
static int16_t to_sample(float x)
{
    return (int16_t)(x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x);
}

void mixer_fill(Mixer *m, int16_t *out, int frames)
{
    while (frames > 0) {
        int n = frames < PIECE ? frames : PIECE;
        float sum[2 * PIECE] = {0};
        float volume[MIXER_GROUPS][PIECE];
        for (int g = 0; g < MIXER_GROUPS; g++) {
            for (int i = 0; i < n; i++) {
                volume[g][i] = fade_next(&m->groups[g]);
            }
        }
        add_streams(m, sum, volume, n);
        add_voices(m, sum, volume, n);
        for (int i = 0; i < 2 * n; i++) {
            out[i] = to_sample(sum[i]);
        }
        out += 2 * n;
        frames -= n;
    }
}
