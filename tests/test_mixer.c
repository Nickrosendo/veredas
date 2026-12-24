/* The mixer (audio/mixer.h), on two made-up tones: what comes out, sample by
 * sample. */
#include "test.h"

#include <math.h>
#include <stdlib.h> /* abs */
#include <string.h> /* memset */

#include "mixer.h"
#include "tone_ogg.h"

enum { BLOCK = 4410 }; /* a tenth of a second */
static int16_t out[2 * BLOCK];
static Mixer mixer;

/* The largest sample of one channel (0 left, 1 right) from frame `from` on. */
static int peak(int channel, int from)
{
    int most = 0;
    for (int i = from; i < BLOCK; i++) {
        int v = abs(out[2 * i + channel]);
        most = v > most ? v : most;
    }
    return most;
}

/* The largest step between neighbouring samples on the left. The tone at half
 * of full loudness steps 0.5 * 32767 * 2 pi / 100 = 1,029 at its steepest, so a
 * jump well over that is a click. */
static int steepest(void)
{
    int most = 0;
    for (int i = 1; i < BLOCK; i++) {
        int d = abs(out[2 * i] - out[2 * i - 2]);
        most = d > most ? d : most;
    }
    return most;
}

static void test_silence(void)
{
    mixer_init(&mixer);
    memset(out, 1, sizeof(out));
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) == 0 && peak(1, 0) == 0);
    mixer_free(&mixer);
}

static void test_a_clip_plays_once(void)
{
    mixer_init(&mixer);
    int clip = mixer_add_clip(&mixer, TONE_MONO, (int)sizeof(TONE_MONO));
    CHECK(clip == 0);
    CHECK(mixer.clips[0].count == 8820); /* 0.2 s */
    CHECK(mixer_play(&mixer, clip, MIXER_EFFECTS, 1.0f));
    mixer_fill(&mixer, out, BLOCK);
    /* Half of full loudness, the same on both sides. */
    CHECK(abs(peak(0, 0) - 16384) < 800);
    CHECK(peak(0, 0) == peak(1, 0));
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) > 15000);
    mixer_fill(&mixer, out, BLOCK); /* 0.2 s have gone */
    CHECK(peak(0, 0) == 0);
    CHECK(mixer.voices[0].clip == -1); /* its place is free again */
    mixer_free(&mixer);
}

static void test_gains(void)
{
    mixer_init(&mixer);
    int clip = mixer_add_clip(&mixer, TONE_MONO, (int)sizeof(TONE_MONO));
    CHECK(mixer_play(&mixer, clip, MIXER_EFFECTS, 0.25f));
    mixer_fill(&mixer, out, BLOCK);
    CHECK(abs(peak(0, 0) - 4096) < 250);
    /* The effects' volume at nothing silences it, with no click on the way. */
    CHECK(mixer_play(&mixer, clip, MIXER_EFFECTS, 1.0f));
    mixer_group_gain(&mixer, MIXER_EFFECTS, 0.0f);
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) > 8000); /* fading, not cut */
    CHECK(steepest() < 1700);
    CHECK(peak(0, MIXER_RATE * MIXER_GROUP_FADE_MS / 1000 + 1) == 0);
    /* The music's is another. */
    CHECK(mixer_play(&mixer, clip, MIXER_MUSIC, 1.0f));
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) > 15000);
    mixer_free(&mixer);
}

/* Many at once are cut at the top, and a full mixer refuses more. */
static void test_too_loud_and_too_many(void)
{
    mixer_init(&mixer);
    int clip = mixer_add_clip(&mixer, TONE_MONO, (int)sizeof(TONE_MONO));
    for (int i = 0; i < MIXER_VOICES; i++) {
        CHECK(mixer_play(&mixer, clip, MIXER_EFFECTS, 1.0f));
    }
    CHECK(!mixer_play(&mixer, clip, MIXER_EFFECTS, 1.0f));
    CHECK(mixer.started == MIXER_VOICES);
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) == 32767);
    /* The tone starts upwards: its first quarter period never goes below 0,
     * as it would if the sum wrapped round. */
    for (int i = 0; i < 40; i++) {
        CHECK(out[2 * i] >= -200);
    }
    CHECK(!mixer_play(&mixer, 7, MIXER_EFFECTS, 1.0f)); /* no such clip */
    CHECK(!mixer_play(&mixer, -1, MIXER_EFFECTS, 1.0f));
    mixer_free(&mixer);
}

static void test_a_stream_in_stereo_ends(void)
{
    mixer_init(&mixer);
    CHECK(!mixer_stream_on(&mixer, 0));
    CHECK(mixer_stream_open(&mixer, 0, TONE_STEREO, (int)sizeof(TONE_STEREO), false,
                            MIXER_MUSIC));
    CHECK(mixer_stream_on(&mixer, 0));
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) == 0); /* silent until it is given a loudness */
    mixer_stream_gain(&mixer, 0, 1.0f, 0);
    for (int k = 0; k < 4; k++) {
        mixer_fill(&mixer, out, BLOCK);
        CHECK(peak(0, 0) > 15000);
        CHECK(peak(1, 0) < 400); /* the right is silent */
        CHECK(mixer_stream_on(&mixer, 0));
    }
    mixer_fill(&mixer, out, BLOCK); /* the last tenth */
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) == 0);
    CHECK(!mixer_stream_on(&mixer, 0));
    mixer_free(&mixer);
}

static void test_a_loop_has_no_seam(void)
{
    mixer_init(&mixer);
    CHECK(mixer_stream_open(&mixer, 3, TONE_STEREO, (int)sizeof(TONE_STEREO), true,
                            MIXER_EFFECTS));
    mixer_stream_gain(&mixer, 3, 1.0f, 0);
    for (int k = 0; k < 23; k++) { /* 2.3 s of a recording of 0.5 s */
        mixer_fill(&mixer, out, BLOCK);
        CHECK(peak(0, 0) > 15000);
        CHECK(steepest() < 1500);
    }
    CHECK(mixer_stream_on(&mixer, 3));
    mixer_free(&mixer);
}

static void test_a_stream_fades(void)
{
    mixer_init(&mixer);
    CHECK(mixer_stream_open(&mixer, 1, TONE_MONO, (int)sizeof(TONE_MONO), true,
                            MIXER_EFFECTS));
    mixer_stream_gain(&mixer, 1, 1.0f, 200);
    mixer_fill(&mixer, out, BLOCK);
    int half = peak(0, 0);
    CHECK(half > 7000 && half < 9000); /* half way there after 100 ms */
    mixer_fill(&mixer, out, BLOCK);
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) > 15000);
    mixer_stream_gain(&mixer, 1, 0.0f, 100);
    mixer_fill(&mixer, out, BLOCK);
    mixer_fill(&mixer, out, BLOCK);
    CHECK(peak(0, 0) == 0);
    CHECK(mixer_stream_on(&mixer, 1)); /* quiet, not over */
    mixer_free(&mixer);
}

static void test_bad_files_are_refused(void)
{
    static const uint8_t junk[64] = {'O', 'g', 'g', 'S', 1, 2, 3};
    mixer_init(&mixer);
    CHECK(mixer_add_clip(&mixer, junk, (int)sizeof(junk)) == -1);
    CHECK(mixer_add_clip(&mixer, junk, 0) == -1);
    CHECK(mixer_add_clip(&mixer, TONE_MONO, 40) == -1); /* cut short */
    CHECK(!mixer_stream_open(&mixer, 0, junk, (int)sizeof(junk), true, MIXER_MUSIC));
    CHECK(!mixer_stream_on(&mixer, 0));
    CHECK(!mixer_stream_open(&mixer, MIXER_STREAMS, TONE_MONO, (int)sizeof(TONE_MONO),
                             true, MIXER_MUSIC));
    CHECK(mixer.clip_count == 0);
    /* Opening over a playing one takes its place. */
    CHECK(mixer_stream_open(&mixer, 0, TONE_MONO, (int)sizeof(TONE_MONO), true, MIXER_MUSIC));
    CHECK(mixer_stream_open(&mixer, 0, TONE_STEREO, (int)sizeof(TONE_STEREO), true,
                            MIXER_MUSIC));
    CHECK(mixer_stream_on(&mixer, 0));
    mixer_free(&mixer);
}

int main(void)
{
    test_silence();
    test_a_clip_plays_once();
    test_gains();
    test_too_loud_and_too_many();
    test_a_stream_in_stereo_ends();
    test_a_loop_has_no_seam();
    test_a_stream_fades();
    test_bad_files_are_refused();
    TEST_SUMMARY();
}
