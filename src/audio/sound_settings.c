#include "sound_settings.h"

#include <stdio.h>
#include <string.h> /* strcmp */

#include "files.h" /* files_open */

SoundSettings sound_settings_default(void)
{
    return (SoundSettings){.music = 7, .effects = 7, .muted = false};
}

static int within(int value, int most)
{
    return value < 0 ? 0 : value > most ? most : value;
}

void sound_settings_read(SoundSettings *s, const char *path)
{
    FILE *f = files_open(path, "rb");
    if (f == NULL) {
        return;
    }
    char line[64];
    while (fgets(line, sizeof(line), f) != NULL) {
        char name[16];
        int value;
        /* %15s stops one short of the array, leaving room for the '\0'. sscanf
         * returns how many it filled: a line that is not a word and a number
         * is passed over. */
        if (sscanf(line, "%15s %d", name, &value) != 2) {
            continue;
        }
        if (strcmp(name, "music") == 0) {
            s->music = within(value, SOUND_VOLUME_MAX);
        } else if (strcmp(name, "effects") == 0) {
            s->effects = within(value, SOUND_VOLUME_MAX);
        } else if (strcmp(name, "muted") == 0) {
            s->muted = value != 0;
        } else if (strcmp(name, "music_off") == 0) {
            s->music_off = value != 0;
        } else if (strcmp(name, "effects_off") == 0) {
            s->effects_off = value != 0;
        }
    }
    fclose(f);
}

bool sound_settings_write(const SoundSettings *s, const char *path)
{
    FILE *f = files_open(path, "wb");
    if (f == NULL) {
        return false;
    }
    bool ok = fprintf(f, "music %d\neffects %d\nmusic_off %d\neffects_off %d\nmuted %d\n",
                      s->music, s->effects, s->music_off ? 1 : 0,
                      s->effects_off ? 1 : 0, s->muted ? 1 : 0) > 0;
    /* fclose writes what is still waiting, so it can fail as well. */
    return fclose(f) == 0 && ok;
}

bool sound_part_silent(const SoundSettings *s, int part)
{
    return s->muted || (part == MIXER_MUSIC ? s->music_off : s->effects_off);
}

bool sound_silent(const SoundSettings *s)
{
    return sound_part_silent(s, MIXER_MUSIC) && sound_part_silent(s, MIXER_EFFECTS);
}

void sound_toggle_all(SoundSettings *s)
{
    if (!sound_silent(s)) {
        s->muted = true;
        return;
    }
    s->muted = false;
    if (sound_silent(s)) { /* each was muted by itself as well */
        s->music_off = false;
        s->effects_off = false;
    }
}

void sound_hear_part(SoundSettings *s, int part)
{
    if (s->muted) { /* the other one was silent, and stays so */
        s->muted = false;
        s->music_off = true;
        s->effects_off = true;
    }
    if (part == MIXER_MUSIC) {
        s->music_off = false;
    } else {
        s->effects_off = false;
    }
}

void sound_toggle_part(SoundSettings *s, int part)
{
    if (sound_part_silent(s, part)) {
        sound_hear_part(s, part);
    } else if (part == MIXER_MUSIC) {
        s->music_off = true;
    } else {
        s->effects_off = true;
    }
}

float sound_volume_gain(int volume)
{
    float v = (float)within(volume, SOUND_VOLUME_MAX) / (float)SOUND_VOLUME_MAX;
    return v * v;
}
