/* The volumes kept between sittings (audio/sound_settings.h). */
#include "test.h"

#include <stdio.h>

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

int main(void)
{
    SoundSettings first = sound_settings_default();
    CHECK(first.music > 0 && first.music <= SOUND_VOLUME_MAX);
    CHECK(first.effects > 0 && first.effects <= SOUND_VOLUME_MAX);
    CHECK(!first.muted);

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
