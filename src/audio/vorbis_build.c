/*
 * Compiles stb_vorbis (vendor/stb_vorbis.c, by Sean Barrett, MIT licence:
 * licenses/stb_vorbis.txt), which reads Ogg Vorbis sound files, just as it was
 * published. Including a .c file pastes it in here, so the two lines about
 * warnings reach it: they are for our own code, not for a library we do not
 * change. mixer.c is the only file that uses it.
 */
#define STB_VORBIS_NO_STDIO        /* the files are already in memory */
#define STB_VORBIS_NO_PUSHDATA_API /* nor do they arrive in pieces */
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wshadow"
#include "vendor/stb_vorbis.c"
