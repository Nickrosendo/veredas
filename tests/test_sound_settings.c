/* The volumes kept between sittings (audio/sound_settings.h). */
#include "test.h"

#include <stdio.h>

#include "mixer.h" /* MIXER_MUSIC, MIXER_EFFECTS */
#include "sound_settings.h"

#define PATH "test_sound_settings.tmp"

static void put(const char *text)
{
    FILE *f = fopen(PATH, "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fputs(text, f);
        fclose(f);
    }
}

/* Muting: apart for music and effects, and all at once; no volume changes. */
static void test_muting(void)
{
    SoundSettings s = {.music = 4, .effects = 9};
    CHECK(!sound_part_silent(&s, MIXER_MUSIC) && !sound_part_silent(&s, MIXER_EFFECTS));
    sound_toggle_part(&s, MIXER_MUSIC);
    CHECK(sound_part_silent(&s, MIXER_MUSIC) && !sound_part_silent(&s, MIXER_EFFECTS));
    CHECK(!sound_silent(&s));
    CHECK(s.music == 4 && s.effects == 9);

    /* All off and on again: the music, muted before, stays so. */
    sound_toggle_all(&s);
    CHECK(sound_silent(&s) && sound_part_silent(&s, MIXER_EFFECTS));
    sound_toggle_all(&s);
    CHECK(sound_part_silent(&s, MIXER_MUSIC) && !sound_part_silent(&s, MIXER_EFFECTS));

    /* Each muted by hand is all silent too, and one press brings both back. */
    sound_toggle_part(&s, MIXER_EFFECTS);
    CHECK(sound_silent(&s));
    sound_toggle_all(&s);
    CHECK(!sound_part_silent(&s, MIXER_MUSIC) && !sound_part_silent(&s, MIXER_EFFECTS));

    /* With all off, unmuting one brings back that one only. */
    sound_toggle_all(&s);
    sound_toggle_part(&s, MIXER_EFFECTS);
    CHECK(sound_part_silent(&s, MIXER_MUSIC) && !sound_part_silent(&s, MIXER_EFFECTS));
    /* A volume turned is a wish to hear it; one heard already stays as it is. */
    sound_hear_part(&s, MIXER_MUSIC);
    sound_hear_part(&s, MIXER_MUSIC);
    CHECK(!sound_part_silent(&s, MIXER_MUSIC) && !sound_part_silent(&s, MIXER_EFFECTS));
    CHECK(s.music == 4 && s.effects == 9);
}

/* Both are kept in the file, and a file from before them still reads. */
static void test_muting_kept(void)
{
    SoundSettings mine = {.music = 3, .effects = 8, .music_off = true};
    CHECK(sound_settings_write(&mine, PATH));
    SoundSettings s = sound_settings_default();
    sound_settings_read(&s, PATH);
    CHECK(s.music == 3 && s.music_off && !s.effects_off && !s.muted);
    mine.music_off = false;
    mine.effects_off = true;
    CHECK(sound_settings_write(&mine, PATH));
    sound_settings_read(&s, PATH);
    CHECK(s.effects == 8 && !s.music_off && s.effects_off);
    s = sound_settings_default();
    put("music 2\neffects 5\nmuted 0\n");
    sound_settings_read(&s, PATH);
    CHECK(s.music == 2 && s.effects == 5 && !s.music_off && !s.effects_off);
    remove(PATH);
}

int main(void)
{
    test_muting();
    test_muting_kept();
    SoundSettings first = sound_settings_default();
    CHECK(first.music > 0 && first.music <= SOUND_VOLUME_MAX);
    CHECK(first.effects > 0 && first.effects <= SOUND_VOLUME_MAX);
    CHECK(!first.muted && !first.music_off && !first.effects_off);

    /* No file yet: as given. */
    remove(PATH);
    SoundSettings s = first;
    sound_settings_read(&s, PATH);
    CHECK(s.music == first.music && s.effects == first.effects && !s.muted);

    SoundSettings mine = {.music = 0, .effects = 10, .muted = true};
    CHECK(sound_settings_write(&mine, PATH));
    sound_settings_read(&s, PATH);
    CHECK(s.music == 0 && s.effects == 10 && s.muted);

    /* Damaged: what can be read is, the rest stays. */
    s = first;
    put("music 99\nnonsense\neffects lots\nmuted\n\n");
    sound_settings_read(&s, PATH);
    CHECK(s.music == SOUND_VOLUME_MAX && s.effects == first.effects && !s.muted);
    put("music -5\nmuted 1");
    sound_settings_read(&s, PATH);
    CHECK(s.music == 0 && s.muted);
    remove(PATH);

    CHECK(!sound_settings_write(&mine, "no-such-folder/sound.txt"));

    CHECK(sound_volume_gain(0) == 0.0f);
    CHECK(sound_volume_gain(SOUND_VOLUME_MAX) == 1.0f);
    CHECK(sound_volume_gain(5) == 0.25f);
    TEST_SUMMARY();
}
