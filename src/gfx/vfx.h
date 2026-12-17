/*
 * vfx: short drawn effects on the map (the animated effects plan,
 * 2026-12-16): a spark where a bite lands, a burst of blood from the wound,
 * dust kicked up by a start or a pounce, a splash where an animal goes into
 * or out of the water, a puff where a body falls, a sparkle over a courting
 * pair. Each is a few frames of pixel art from a content pack, played once.
 *
 * Drawing only, like the particles: a fixed pool inside its owner (no
 * malloc), aged by the body clock, and no random numbers at all, so the
 * simulation's are never touched. A build without the pack has no effect
 * pictures; the scene then sends up its particles as before.
 */
#ifndef VEREDAS_VFX_H
#define VEREDAS_VFX_H

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"
#include "canvas.h"

/* Room for this many effects playing at once. Each lasts under a second, so
 * even a busy view seldom has more than a few dozen; a full pool drops
 * newcomers, as the particles do. */
#define VFX_MAX 96

/* The effects, one picture each. The numbers are the pack table's `kind`. */
enum {
    VFX_HIT,    /* a bite lands: a hot spark at the point of contact */
    VFX_BLOOD,  /* the wound: a red burst flying away from the attacker */
    VFX_DUST,   /* a run starts or a pounce lands: dust out to both sides */
    VFX_SPLASH, /* into or out of the water, or a flyer touching down on it */
    VFX_DEATH,  /* a body falls: a puff of dust round it */
    VFX_COURT,  /* courting begins: a pink sparkle over the head */
    VFX_KINDS
};

/*
 * The inks a picture's pixels hold: 0 is no pixel, then four shades from
 * dark to bright. The pictures carry no colours of their own: the scene
 * picks the four colours when the effect starts, so the same dust takes the
 * colour of the ground it is kicked off and the same splash could be mud.
 */
enum { VFX_INK_NONE, VFX_INK_DARK, VFX_INK_MID, VFX_INK_LIGHT, VFX_INK_BRIGHT, VFX_INKS };

/*
 * One effect's frames, as a content pack's table holds them (written by
 * tools/art/vfx_to_c.py). pixels holds frames pictures of w by h inks, one
 * after the other, each row by row; (ox, oy) is the anchor inside a frame,
 * the pixel put on the effect's place in the world. Drawn facing right; a
 * flipped effect is mirrored about the anchor.
 */
typedef struct VfxArt {
    int kind;      /* a VFX_ value */
    int w, h;      /* one frame, in art pixels (a cell is 16) */
    int ox, oy;    /* the anchor */
    int frames;
    int frame_ms;  /* how long each frame shows */
    const uint8_t *pixels;
} VfxArt;

/* One effect playing: which picture, where its anchor is in art pixels of the
 * world, mirrored or not, its age in body milliseconds, and the canvas pixel
 * for each ink (ink[0] unused). */
typedef struct {
    const VfxArt *art;
    float x, y;
    bool flip;
    uint32_t age_ms;
    uint32_t ink[VFX_INKS];
} VfxPlay;

/* p[0 .. count - 1] are playing; plays counts those started, by kind;
 * last_ms is the body clock at the last step, started false until the
 * first. */
typedef struct {
    VfxPlay p[VFX_MAX];
    int count;
    /* How many of each kind have started since vfx_init, for the tests. */
    uint32_t plays[VFX_KINDS];
    uint64_t last_ms;
    bool started;
} Vfx;

/* The table's entry for kind, or NULL: none in the table (or no table). */
const VfxArt *vfx_find(const VfxArt *table, int count, int kind);
/* Whether a table entry is sound: a known kind, 1 to 64 pixels a side, an
 * anchor inside, 1 to 32 frames of 20 to 500 ms, and every ink below
 * VFX_INKS. The tests hold every pack entry to it. */
bool vfx_art_valid(const VfxArt *a);

/* Empty, the clock not started. */
void vfx_init(Vfx *v);
/* Empty again (a new world): the same as vfx_init. */
void vfx_reset(Vfx *v);
/* Starts art at (x, y) in art pixels, mirrored when flip, in the four colours
 * dark to bright. False, and nothing starts, when art is NULL or the pool is
 * full. */
bool vfx_start(Vfx *v, const VfxArt *art, float x, float y, bool flip,
               const uint32_t colours[4]);
/* The frame an effect of this age shows, or -1 once it is over. */
int vfx_frame(const VfxArt *art, uint32_t age_ms);
/* Ages every effect by the body time since the last step and drops those
 * that are over. The same body_ms twice (paused): nothing changes. */
void vfx_step(Vfx *v, uint64_t body_ms);
/* Every effect in the camera's view, the view's corner at (view_x, view_y),
 * inside clip: at Close and Normal only. Further out an art pixel is smaller
 * than a screen pixel, so the scene shows particles there instead. */
void vfx_draw(const Vfx *v, Canvas *c, const Camera *cam, int view_x, int view_y,
              CanvasClip clip);
/* Whether vfx_draw draws anything at this camera's zoom. */
bool vfx_shows(const Camera *cam);

#endif
