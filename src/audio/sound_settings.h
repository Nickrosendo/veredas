/*
 * sound_settings: the player's volumes, kept between sittings in a small text
 * file ("music 7", "effects 7", "music_off 0", ...) beside the saves folder.
 * Not part of a world: a save never holds them.
 *
 * Muting is never a volume of 0: it is kept apart, so unmuting brings back the
 * volume that was chosen.
 */
#ifndef VEREDAS_SOUND_SETTINGS_H
#define VEREDAS_SOUND_SETTINGS_H

#include <stdbool.h>

#include "mixer.h" /* MIXER_MUSIC, MIXER_EFFECTS: which of the two */

/* Volumes go from 0 to this. */
#define SOUND_VOLUME_MAX 10

typedef struct {
    int music, effects;
    bool music_off, effects_off; /* each muted by itself */
    bool muted;                  /* all sound off, whatever those two say */
} SoundSettings;

/* What a first sitting starts with. */
SoundSettings sound_settings_default(void);
/* Reads the file at path into *s. A missing file, line or number leaves that
 * setting as it was in *s, and a number past the ends becomes the nearest one
 * allowed: a damaged file never stops the game. */
void sound_settings_read(SoundSettings *s, const char *path);
/* False when the file could not be written; the sitting goes on without. */
bool sound_settings_write(const SoundSettings *s, const char *path);
/* Whether this one (MIXER_MUSIC or MIXER_EFFECTS) cannot be heard, muted by
 * itself or with everything; and whether neither can. A volume of 0 is not
 * muted. */
bool sound_part_silent(const SoundSettings *s, int part);
bool sound_silent(const SoundSettings *s);
/* All sound off or on. On again, one muted by itself stays muted; when both
 * are, both come back, so that this always brings back something to hear. */
void sound_toggle_all(SoundSettings *s);
/* One muted or unmuted. Unmuted while all sound is off, it comes back alone. */
void sound_toggle_part(SoundSettings *s, int part);
/* Makes this one heard, as sound_toggle_part does, unless it already is. */
void sound_hear_part(SoundSettings *s, int part);
/* A volume as the number samples are multiplied by: 0 to 1, along a square,
 * since ears hear half the samples as much more than half as loud. */
float sound_volume_gain(int volume);

#endif
