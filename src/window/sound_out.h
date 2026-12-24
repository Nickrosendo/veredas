/*
 * sound_out: the window's sound: the pack's recordings (sounds.h) in a mixer,
 * the mixer on the computer's sound device (platform.h), and what the
 * soundscape decides carried out once a frame. No device, or none that opens,
 * leaves the game silent and otherwise the same.
 */
#ifndef VEREDAS_SOUND_OUT_H
#define VEREDAS_SOUND_OUT_H

#include <stdbool.h>
#include <stdint.h>

#include "mixer.h"
#include "sound_settings.h"
#include "sounds.h"
#include "soundscape.h"

/* The most recordings a pack may have. */
enum { SOUND_FILES_MAX = 48 };

typedef struct {
    const SoundFile *files;
    int count;
    int clip[SOUND_FILES_MAX]; /* each short sound's number in the mixer, or -1 */
    int music[MUSIC_PIECES_MAX]; /* the pieces, as places in files */
    int pieces;
    Mixer mixer;
    Soundscape scape;
    SoundSettings settings;
    float ambience[SOUND_AMBIENCES]; /* as last asked of the mixer */
    float night;                     /* the same, of the music's night layer */
    bool open;   /* a device is playing */
    bool keep;   /* settings are read from and written to the player's file */
    uint32_t takes; /* which take of a sound comes next */
    uint32_t heard[SOUND_KINDS]; /* how many of each kind started, for --hits */
} SoundOut;

/* Whether the pack this program was built with has any sounds. */
bool sound_out_any(void);
/* Ready, silent, at the first sitting's volumes, with the pack's recordings.
 * Must be called before the others. */
void sound_out_init(SoundOut *so);
/* Reads the player's volumes and opens the device; seed makes the music's
 * order. False when nothing will be heard: no sounds in this build, or no
 * device. so must stay where it is until sound_out_stop: the device's thread
 * reads its mixer. */
bool sound_out_start(SoundOut *so, uint32_t seed);
void sound_out_stop(SoundOut *so);
/* One frame. Fills in what f says of the music itself. */
void sound_out_frame(SoundOut *so, SoundFacts *f);
/* Sets the volumes and remembers them. */
void sound_out_set(SoundOut *so, SoundSettings settings);

#endif
