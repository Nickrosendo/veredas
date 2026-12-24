/*
 * content: what an optional content pack adds to the engine. The public build
 * has none (content_none.c); the paid build is the same engine with a private
 * pack compiled in by `make CONTENT=../veredas-content`, whose own file
 * defines content_get instead. Exactly one definition is linked, chosen by the
 * Makefile, so the engine never names anything private and needs no call at
 * start-up to learn what the pack holds.
 */
#ifndef VEREDAS_CONTENT_H
#define VEREDAS_CONTENT_H

#include <stdbool.h>

/* The longest pack name a save can record, in bytes, not counting the '\0'. */
#define CONTENT_NAME_MAX 31

/* art.h's type. Naming the struct here without its fields (an incomplete
 * type) is enough to hold pointers to it, so this core header does not pull
 * in the drawing side's headers. */
struct ArtSet;
/* tiles.h's drawn tree, the same way. */
struct TreeArt;
/* props.h's map prop, the same way. */
struct PropArt;
/* vfx.h's, the same way. */
struct VfxArt;
/* sounds.h's recording, the same way. */
struct SoundFile;

typedef struct {
    /* The pack's name, as a world that needs it records it: "" for none. */
    const char *name;
    /* Drawn frames that take the place of the built-in ones for their species
     * (art.c looks here first): art_set_count of them, or NULL and 0. */
    const struct ArtSet *art_sets;
    int art_set_count;
    /* Drawn trees that take the place of the built ones (tiles.h,
     * tiles_build_plant_tree): tree_count of them, or NULL and 0. */
    const struct TreeArt *trees;
    int tree_count;
    /* Small things drawn lying on the map (props.h): rocks, bones, nests,
     * reeds, logs, flowers, shells. prop_count of them, or NULL and 0: then
     * the map has none. */
    const struct PropArt *props;
    int prop_count;
    /* Drawn effects (vfx.h): a spark, blood, dust, a splash... at most one
     * per kind, vfx_count of them, or NULL and 0: then the scene keeps its
     * particles for those moments. */
    const struct VfxArt *vfx;
    int vfx_count;
    /* Music, ambiences and short sounds (sounds.h): sound_count recordings, or
     * NULL and 0: then the game is silent and has no sound keys. */
    const struct SoundFile *sounds;
    int sound_count;
    /* Told once a run, as the player earns it, of each achievement: id is its
     * lasting name (achieve_id in achieve.h), such as "HELLO_YOU", in memory
     * that is never freed. Called on the window's own thread, between two
     * frames, so it must be quick. NULL for a pack that keeps none. */
    void (*earned)(const char *id);
} Content;

/* The pack this program was built with. Never NULL. */
const Content *content_get(void);

/* Whether this build can open a world that needs the pack called `needs`:
 * true for "" (a world that needs none) and for this build's own pack. */
bool content_has(const char *needs);

#endif
