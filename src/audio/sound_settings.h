/*
 * sound_settings: the player's volumes, kept between sittings in a small text
 * file ("music 7", "effects 7", "muted 0") beside the saves folder. Not part
 * of a world: a save never holds them.
 */
#ifndef VEREDAS_SOUND_SETTINGS_H
#define VEREDAS_SOUND_SETTINGS_H

#include <stdbool.h>

/* Volumes go from 0 to this. */
#define SOUND_VOLUME_MAX 10

typedef struct {
    int music, effects;
    bool muted;
} SoundSettings;

/* What a first sitting starts with. */
SoundSettings sound_settings_default(void);
/* Reads the file at path into *s. A missing file, line or number leaves that
 * setting as it was in *s, and a number past the ends becomes the nearest one
 * allowed: a damaged file never stops the game. */
void sound_settings_read(SoundSettings *s, const char *path);
/* False when the file could not be written; the sitting goes on without. */
bool sound_settings_write(const SoundSettings *s, const char *path);
/* A volume as the number samples are multiplied by: 0 to 1, along a square,
 * since ears hear half the samples as much more than half as loud. */
float sound_volume_gain(int volume);

#endif
