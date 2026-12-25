#include "sound_out.h"

#include <stddef.h> /* NULL */

#include "content.h"
#include "platform.h"
#include "userdir.h"

#define SETTINGS_FILE "sound.txt"
/* The music has the mixer's first stream, its night layer the next, and the
 * ambiences the ones after them. */
enum { STREAM_MUSIC, STREAM_NIGHT, STREAM_AMBIENCE };
_Static_assert((int)STREAM_AMBIENCE + (int)SOUND_AMBIENCES <= (int)MIXER_STREAMS,
               "the mixer has a stream for the music, its night layer and every ambience");
/* How long an ambience takes to its new loudness. */
#define AMBIENCE_FADE_MS 1200
/* And the night layer: longer, for when it goes other than by the light: the
 * piece ends, or the player speeds the world up. */
#define NIGHT_FADE_MS 2000

bool sound_out_any(void)
{
    return content_get()->sound_count > 0;
}

void sound_out_init(SoundOut *so)
{
    const Content *pack = content_get();
    *so = (SoundOut){.files = pack->sounds, .settings = sound_settings_default()};
    so->count = pack->sound_count < SOUND_FILES_MAX ? pack->sound_count : SOUND_FILES_MAX;
    mixer_init(&so->mixer);
}

static int file_size(const SoundFile *f)
{
    return (int)(f->end - f->start); /* a few MB at most: well inside an int */
}

/* The volumes, given to the mixer. Muted is nothing: the music goes on
 * unheard, so it does not begin again at every b. */
static void set_volumes(SoundOut *so)
{
    const SoundSettings *s = &so->settings;
    mixer_group_gain(&so->mixer, MIXER_MUSIC,
                     sound_part_silent(s, MIXER_MUSIC) ? 0.0f : sound_volume_gain(s->music));
    mixer_group_gain(&so->mixer, MIXER_EFFECTS,
                     sound_part_silent(s, MIXER_EFFECTS) ? 0.0f
                                                         : sound_volume_gain(s->effects));
}

/* The device's thread asks for its next samples here. platform_sdl.c holds the
 * device's lock round it, as platform_audio_lock does for this file. */
static void feed_device(void *arg, int16_t *out, int frames)
{
    mixer_fill(arg, out, frames);
}

/* Unpacks the short sounds, opens the ambiences (silent still) and lists the
 * music. */
static void load_pack(SoundOut *so)
{
    for (int i = 0; i < so->count; i++) {
        const SoundFile *f = &so->files[i];
        so->clip[i] = -1;
        if (f->kind == SOUND_MUSIC) {
            if (so->pieces < MUSIC_PIECES_MAX) {
                so->music[so->pieces++] = i;
            }
        } else if (f->kind == SOUND_MUSIC_NIGHT) {
            mixer_stream_open(&so->mixer, STREAM_NIGHT, f->start, file_size(f), true,
                              MIXER_MUSIC);
        } else if (f->kind < SOUND_SHORT_FIRST) {
            mixer_stream_open(&so->mixer, STREAM_AMBIENCE + f->kind - SOUND_AMBIENCE_FIRST,
                              f->start, file_size(f), true, MIXER_EFFECTS);
        } else {
            so->clip[i] = mixer_add_clip(&so->mixer, f->start, file_size(f));
        }
    }
}

bool sound_out_start(SoundOut *so, uint32_t seed)
{
    if (so->count == 0) {
        return false;
    }
    so->keep = true;
    char path[4096];
    if (userdir_data_file_here(path, sizeof(path), SETTINGS_FILE, false)) {
        sound_settings_read(&so->settings, path);
    }
    load_pack(so);
    set_volumes(so);
    soundscape_init(&so->scape, seed);
    so->open = platform_audio_open(MIXER_RATE, feed_device, &so->mixer);
    return so->open;
}

void sound_out_stop(SoundOut *so)
{
    /* The device first: once it is closed its thread asks for no more, and the
     * mixer's memory can go. */
    if (so->open) {
        platform_audio_close();
        so->open = false;
    }
    mixer_free(&so->mixer);
}

/* Plays a take of a kind: the ones the pack has, by turns. */
static void play_kind(SoundOut *so, int kind, float gain)
{
    int takes[SOUND_FILES_MAX], n = 0;
    for (int i = 0; i < so->count; i++) {
        if (so->files[i].kind == kind && so->clip[i] >= 0) {
            takes[n++] = so->clip[i];
        }
    }
    if (n > 0 && mixer_play(&so->mixer, takes[so->takes++ % (uint32_t)n], MIXER_EFFECTS, gain)) {
        so->heard[kind]++;
    }
}

static void play_music(SoundOut *so, int piece)
{
    const SoundFile *f = &so->files[so->music[piece]];
    if (mixer_stream_open(&so->mixer, STREAM_MUSIC, f->start, file_size(f), false,
                          MIXER_MUSIC)) {
        mixer_stream_gain(&so->mixer, STREAM_MUSIC, 1.0f, 0);
        so->heard[SOUND_MUSIC]++;
    }
}

/* Brings a stream that goes round and round to its new loudness; asked is the
 * one last asked for. */
static void follow(SoundOut *so, int stream, int kind, float *asked, float gain, int fade_ms)
{
    float change = gain - *asked;
    bool off = gain == 0.0f && *asked != 0.0f;
    /* Only a change an ear could tell starts a new fade: one begun afresh
     * every frame would never arrive. */
    if (off || change > 0.02f || change < -0.02f) {
        if (*asked == 0.0f) {
            so->heard[kind]++;
        }
        *asked = gain;
        mixer_stream_gain(&so->mixer, stream, gain, fade_ms);
    }
}

void sound_out_frame(SoundOut *so, SoundFacts *f)
{
    if (!so->open) {
        return;
    }
    /* One lock for the frame: the device's thread waits for it, and has two
     * hundredths of a second in hand; this takes far less than one. */
    platform_audio_lock();
    f->pieces = so->pieces;
    for (int i = 0; i < so->pieces; i++) {
        f->piece_seasons[i] = so->files[so->music[i]].seasons;
    }
    f->music_on = mixer_stream_on(&so->mixer, STREAM_MUSIC);
    SoundOrders orders;
    soundscape_step(&so->scape, f, &orders);
    for (int i = 0; i < SOUND_AMBIENCES; i++) {
        follow(so, STREAM_AMBIENCE + i, SOUND_AMBIENCE_FIRST + i, &so->ambience[i],
               orders.ambience[i], AMBIENCE_FADE_MS);
    }
    follow(so, STREAM_NIGHT, SOUND_MUSIC_NIGHT, &so->night, orders.night, NIGHT_FADE_MS);
    for (int i = 0; i < orders.cue_count; i++) {
        play_kind(so, orders.cues[i].kind, orders.cues[i].gain);
    }
    if (orders.music >= 0) {
        play_music(so, orders.music);
    }
    platform_audio_unlock();
}

void sound_out_set(SoundOut *so, SoundSettings settings)
{
    so->settings = settings;
    if (so->open) {
        platform_audio_lock();
        set_volumes(so);
        platform_audio_unlock();
    }
    char path[4096];
    if (so->keep && userdir_data_file_here(path, sizeof(path), SETTINGS_FILE, true)) {
        (void)sound_settings_write(&so->settings, path); /* or next time as before */
    }
}
