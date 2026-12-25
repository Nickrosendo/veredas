/*
 * Sound in the real window program (window_rig.h), on a pretend device: what
 * its thread would be given, and what p, b, the box's keys and its buttons do.
 * With no content pack there is nothing to play, and the test is that nothing
 * at all happens.
 */
#include "window_rig.h"

#define WORLD "--seed 3 --size 64x32 --speed 5 --zoom close --window 640x400 --frames 200 "

static uint64_t quiet_sum;

/* The loudest sample of the next tenth of a second. */
static int loudest(void)
{
    static int16_t out[2 * 4410];
    audio_fill(audio_arg, out, 4410);
    int most = 0;
    for (int i = 0; i < 2 * 4410; i++) {
        most = abs(out[i]) > most ? abs(out[i]) : most;
    }
    return most;
}

static bool shows(int k)
{
    for (int i = 0; i < app->ui.n_shown; i++) {
        if (app->ui.shown[i].key == k) {
            return true;
        }
    }
    return false;
}

static void click_on(int k)
{
    for (int i = app->ui.n_shown - 1; i >= 0; i--) {
        const UiHit *h = &app->ui.shown[i];
        if (h->key == k) {
            push((Event){.kind = EV_DOWN, .x = h->x + 2, .y = h->y + 2});
            push((Event){.kind = EV_UP, .x = h->x + 2, .y = h->y + 2});
            return;
        }
    }
    CHECK(!"no such button");
}

static void nothing(long n)
{
    if (n == 10) {
        CHECK(!audio_open); /* a --frames run without --sound */
    }
}

/* A build without sounds: no device even when asked, and dead keys. */
static void none(long n)
{
    CHECK(!audio_open);
    if (n == 10) {
        key('p');
        key('b');
    }
    if (n == 12) {
        CHECK(!app->sound_open && !shows(UI_KEY_SOUND_CLOSE));
        CHECK(!shows(UI_KEY_SOUND));
        CHECK(!app->sound.settings.muted);
    }
}

static void heard(long n)
{
    static SoundSettings before;
    static int music;
    if (n == 0) {
        app->sound.keep = false; /* the player's own file stays as it is */
        app->sound.settings = sound_settings_default();
        CHECK(audio_open);
    }
    if (n < 20 || n > 120) {
        (void)loudest(); /* the device goes on asking */
    }
    if (n == 20) {
        for (int i = 0; i < 20; i++) { /* the wind has come up by now */
            (void)loudest();
        }
        CHECK(loudest() > 20);
        key('b');
    }
    if (n == 22) {
        (void)loudest(); /* fading */
        CHECK(app->sound.settings.muted);
        CHECK(loudest() == 0);
        key('b');
    }
    if (n == 24) {
        (void)loudest();
        CHECK(loudest() > 20);
        before = app->sound.settings;
        key(KEY_LEFT); /* no box open: the view's */
        key('p');
    }
    if (n == 26) {
        CHECK(app->sound_open && shows(UI_KEY_SOUND_CLOSE));
        CHECK(app->sound.settings.music == before.music);
        music = app->sound.settings.music;
        key(KEY_LEFT);
        key(KEY_DOWN);
        key(KEY_RIGHT);
        key(KEY_RIGHT);
    }
    if (n == 28) {
        CHECK(app->sound.settings.music == music - 1);
        CHECK(app->sound.settings.effects == before.effects + 2);
        click_on(UI_KEY_SOUND_MORE_FIRST + SOUND_ROW_MUSIC);
    }
    if (n == 30) {
        CHECK(app->sound.settings.music == music);
        CHECK(app->sound.heard[SOUND_CLICK] > 0);
        click_on(UI_KEY_MUTE);
    }
    if (n == 32) {
        CHECK(app->sound.settings.muted && app->sound_open);
        for (int i = 0; i < 2 * SOUND_VOLUME_MAX; i++) {
            key(KEY_RIGHT);
        }
    }
    if (n == 34) { /* a volume turned is a wish to hear it; and there is a top */
        CHECK(!app->sound.settings.muted);
        CHECK(app->sound.settings.music == SOUND_VOLUME_MAX);
        /* Only the one turned: the effects wait for a click of their own. */
        CHECK(app->sound.mixer.groups[MIXER_EFFECTS].target == 0.0f);
        click_on(UI_KEY_SOUND_MUTE_FIRST + SOUND_ROW_EFFECTS);
        click_on(UI_KEY_SOUND_CLOSE);
    }
    if (n == 36) {
        CHECK(!app->sound_open);
        key('p');
        key(KEY_ESCAPE);
    }
    if (n == 38) {
        CHECK(!app->sound_open);
        /* With the mouse alone: the bar's button, then the music's mute. */
        before = app->sound.settings;
        click_on(UI_KEY_SOUND);
    }
    if (n == 40) {
        CHECK(app->sound_open);
        click_on(UI_KEY_SOUND_MUTE_FIRST + SOUND_ROW_MUSIC);
    }
    if (n == 42) {
        CHECK(app->sound.mixer.groups[MIXER_MUSIC].target == 0.0f);
        CHECK(app->sound.mixer.groups[MIXER_EFFECTS].target > 0.0f);
        CHECK(app->sound.settings.music == before.music);
        click_on(UI_KEY_SOUND_MUTE_FIRST + SOUND_ROW_EFFECTS);
    }
    if (n == 44) {
        CHECK(app->sound.mixer.groups[MIXER_EFFECTS].target == 0.0f);
        click_on(UI_KEY_SOUND_MUTE_FIRST + SOUND_ROW_MUSIC);
    }
    if (n == 46) { /* back at the volume it had, the effects still off */
        CHECK(app->sound.mixer.groups[MIXER_MUSIC].target ==
              sound_volume_gain(before.music));
        CHECK(app->sound.mixer.groups[MIXER_EFFECTS].target == 0.0f);
        key(KEY_UP); /* from the row last changed, the music, to the effects */
        key('\r');
    }
    if (n == 48) { /* Enter mutes or unmutes the chosen row */
        CHECK(app->sound.mixer.groups[MIXER_EFFECTS].target ==
              sound_volume_gain(before.effects));
        click_on(UI_KEY_SOUND_CLOSE);
    }
    if (n == 190) { /* four seconds in: the music */
        CHECK(app->sound.heard[SOUND_MUSIC] == 1);
    }
}

/* The music through a day at the default speed: the piece starts in the
 * daylight alone, the night layer comes up over it in the dark, and goes when
 * the world is made to run too fast for nights to be heard. */
static void night(long n)
{
    const Fade *layer = &app->sound.mixer.streams[1].gain;
    (void)loudest(); /* the device goes on asking */
    if (n == 0) {
        app->sound.keep = false;
        app->sound.settings = sound_settings_default();
    }
    if (n == 180) { /* six seconds in: tick 12 of a day of 60 */
        CHECK(app->sound.heard[SOUND_MUSIC] == 1);
        CHECK(layer->target == 0.0f);
    }
    if (n == 330) { /* eleven: tick 22, dark */
        CHECK(app->sound.heard[SOUND_MUSIC_NIGHT] == 1);
        CHECK(layer->target > 0.5f);
        CHECK(app->sound.mixer.streams[1].group == MIXER_MUSIC);
        key('+'); /* 5 a second */
    }
    if (n == 335) {
        CHECK(layer->target == 0.0f);
        CHECK(layer->now > 0.0f); /* going down, not cut off */
        CHECK(app->sound.heard[SOUND_MUSIC] == 1); /* the piece goes on */
        CHECK(mixer_stream_on(&app->sound.mixer, 0));
    }
}

/* No device: the game goes on, and the box says so. */
static void deaf(long n)
{
    if (n == 10) {
        CHECK(!app->sound.open);
        app->sound.keep = false;
        key('p');
        key('b');
    }
    if (n == 12) {
        CHECK(app->sound_open && app->sound.settings.muted);
    }
}

int main(void)
{
    run(WORLD, nothing);
    quiet_sum = last_sum;
    if (!sound_out_any()) {
        run(WORLD "--sound", none);
        CHECK(last_sum == quiet_sum);
    } else {
        run(WORLD "--sound", heard);
        CHECK(!audio_open); /* closed on leaving */
        CHECK(last_sum == quiet_sum);
        run("--seed 3 --size 64x32 --speed 2 --zoom close --window 640x400 --frames 340 "
            "--sound",
            night);
        run(WORLD "--no-sound --sound", nothing);
        no_audio = true;
        run(WORLD "--sound", deaf);
        CHECK(last_sum == quiet_sum);
    }
    TEST_SUMMARY();
}
