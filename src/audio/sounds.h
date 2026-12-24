/*
 * sounds: what the game can play, by what it is for. The engine names the
 * kinds and decides when each plays (soundscape.h); the recordings come from
 * a content pack (content.h), as Ogg Vorbis files compiled into the program.
 * The public build has none and is silent.
 */
#ifndef VEREDAS_SOUNDS_H
#define VEREDAS_SOUNDS_H

#include <stdint.h>

/* Three families, in this order: the music; the ambiences, which go round and
 * round, each at a loudness of its own; and the short sounds. The numbers are
 * the pack table's `kind`. */
enum {
    SOUND_MUSIC, /* one entry per piece, as many as the pack likes */
    SOUND_MUSIC_NIGHT, /* lies over any piece in the dark, going round and
                        * round, so all of them must be in its key */

    SOUND_WIND,       /* over open land, and louder in the sky */
    SOUND_WATER,      /* a shore, by how much water is in view */
    SOUND_BIRDS,      /* by day, most in spring */
    SOUND_NIGHT,      /* crickets in the dark, not in winter */
    SOUND_UNDERWATER, /* the underwater level, in place of all the others */
    SOUND_SNOWSTORM,  /* the hard winter weather */
    SOUND_DROUGHT,    /* the drought weather */

    SOUND_BITE,   /* a bite or a blow lands in view */
    SOUND_SPLASH, /* into or out of the water */
    SOUND_FALL,   /* a body falls */
    SOUND_RUN,    /* a run starts or a pounce lands */
    SOUND_COURT,  /* a courtship begins */
    SOUND_CLICK,  /* a button pressed */
    SOUND_NOTICE, /* a notice of something rare */
    SOUND_LOSS,   /* the followed animal died */

    SOUND_KINDS
};

enum {
    SOUND_AMBIENCE_FIRST = SOUND_WIND,
    SOUND_AMBIENCES = SOUND_DROUGHT - SOUND_WIND + 1,
    SOUND_SHORT_FIRST = SOUND_BITE,
};

/* One recording: the file's bytes, from start up to but not including end.
 * Two pointers rather than a size: a pack that has the assembler paste files
 * in (.incbin) knows both ends as addresses when compiling, but a size only
 * when linking, too late for a static table. Several entries of one kind are
 * takes of it, and one is picked each time it plays. */
typedef struct SoundFile {
    int kind; /* a SOUND_ value */
    const uint8_t *start, *end;
    /* For music: the seasons it is for, a bit each (1 << SEASON_SPRING and so
     * on, years.h), or 0 for all of them. */
    int seasons;
} SoundFile;

#endif
