/*
 * art: drawn frames for a species, used in place of the skeleton's body when
 * there are some. The frames come from PixelLab (tools/art/pixellab_to_c.py
 * turns them into art_data.c), already in the engine's inks, so a family's
 * palette recolours them like any drawn body. Every body of a species uses
 * them, whatever its genes; plates, a horn or a fin the frames do not show
 * are painted over them as layers. Pure: the same arguments always give
 * the same pixels.
 */
#ifndef VEREDAS_ART_H
#define VEREDAS_ART_H

#include <stdbool.h>
#include <stddef.h> /* NULL, for art_data.c */
#include <stdint.h>

#include "skeleton.h" /* SkeletonRaster, ACTION_COUNT, the INK_ values */

/* One frame: w * h inks, row by row. (ax, ay) is the anchor, the point of
 * the standing pose's middle at its lowest row, in this frame's pixels; it
 * can lie outside the frame (a crouch's box ends above it). (ex, ey) is the
 * eye's pixel, where the game draws its own eye, or -1, -1 for none. */
typedef struct {
    int16_t w, h, ax, ay, ex, ey;
    const uint8_t *ink;
} ArtFrame;

/* One action's frames, played in order; frames 0 means none drawn. */
typedef struct {
    int16_t frames;
    const ArtFrame *frame;
} ArtClip;

/* The parts a species' frames already show, as bits of ArtSet.covers: an
 * otter's frames are a swimmer's body, an armadillo's are all shell. A
 * covered part gets no layer painted over the frames. */
enum { ART_COVERS_ARMOUR = 1u << 0, ART_COVERS_WEAPON = 1u << 1,
       ART_COVERS_SWIM = 1u << 2 };

/* The parts painted over the frames as layers, in the order they are drawn:
 * a horn goes on last so plates never cover it. No swim layer is painted: a
 * swimming body keeps its species' own body (Nicolas, 2026-11-13), since the
 * gene only makes shallows cheap and land dear. The slot stays so the order
 * and the data layout need no change. */
enum { ART_PART_ARMOUR, ART_PART_SWIM, ART_PART_WEAPON, ART_PART_COUNT };
/* A part's two sizes: the game shows a part from a rounded gene of 2/3
 * (medium) and draws it bigger at 1 (full). */
enum { ART_SIZE_MEDIUM, ART_SIZE_FULL, ART_SIZE_COUNT };

/* A species' clips, by ACTION_ value, and how wide and tall its standing
 * pose is in art pixels: its area is matched to the skeleton's standing body,
 * so the genes still decide how big it is drawn.
 * layer[part][size] is that part's layer, ACTION_COUNT clips like clip, or
 * NULL when none was painted. A layer clip has its base clip's frame count,
 * frame N over frame N; each layer frame holds only the part's pixels, cut
 * to their own box, with the base frame's anchor given in the layer's own
 * pixels and no eye. */
/* The struct has a tag, ArtSet, as well as the short name, so content.h
 * can name it (struct ArtSet) without including this header. */
typedef struct ArtSet {
    int species;
    unsigned covers;  /* ART_COVERS_ bits */
    int16_t stand_w, stand_h;
    const ArtClip *clip;  /* ACTION_COUNT of them */
    const ArtClip *layer[ART_PART_COUNT][ART_SIZE_COUNT];
    /* A flyer's clips for a body up in the air (BodyTraits.aloft): wings
     * spread instead of folded. ACTION_COUNT of them like clip, or NULL for a
     * species with none; an action with no frames here falls back to clip's
     * (a bird comes down to graze, bite and sleep). No layer is painted over
     * them: a flyer's frames cover every part. */
    const ArtClip *clip_aloft;
    /* The body seen from behind (walking up the screen) and from the front
     * (walking down), by ART_FACING_NORTH - 1 and ART_FACING_SOUTH - 1:
     * ACTION_COUNT clips each like clip, or NULL for none (the engaging
     * animals plan, step 1). An action with no frames there keeps the side
     * view. clip_aloft_facing is the same up in the air. */
    const ArtClip *clip_facing[2];
    const ArtClip *clip_aloft_facing[2];
    /* The parts over clip_facing, by facing - 1 like it, then by part and
     * size like layer: made from the back and front frames' own pixels
     * (tools/art/gen_parts.py, 2026-12-17), for the actions the head is up
     * in. A body showing a part with no such layer for its action and facing
     * keeps the side view, part and all. Up in the air none is painted. */
    const ArtClip *layer_facing[2][ART_PART_COUNT][ART_SIZE_COUNT];
} ArtSet;

/* Which way a body is drawn: from the side (flipped for facing left), or
 * seen from behind or from the front. */
enum { ART_FACING_SIDE, ART_FACING_NORTH, ART_FACING_SOUTH, ART_FACINGS };

/* In art_data.c, generated. */
extern const ArtSet ART_SETS[];
extern const int ART_SET_COUNT;

/* The species' set of frames, or NULL when it has none: the content pack's
 * (content.h) when it has one for the species, the built-in one otherwise. */
const ArtSet *art_set(int species);
/* The species' set among count sets at sets, or NULL (also for sets NULL). */
const ArtSet *art_set_in(const ArtSet *sets, int count, int species);
/* The clip for this species and action, or NULL when it has none. Of the
 * traits (the rounded ones) only aloft changes the answer: a body up in the
 * air takes the set's clip_aloft for the action when it has frames there, its
 * ground clip otherwise. Parts never do: every body is drawn from its
 * species' frames. */
const ArtClip *art_clip(int species, int action, const BodyTraits *traits);
/* The clip for this species and action seen from that facing
 * (ART_FACING_NORTH or ART_FACING_SOUTH), or NULL when there are no such
 * frames, or the body shows a part painted as a layer that has no layer for
 * this facing and action (art_layers_facing; it would vanish): then the body
 * keeps the side view. Up in the air only the air's facing clips count.
 * ART_FACING_SIDE gives art_clip. */
const ArtClip *art_clip_facing(int species, int action, const BodyTraits *traits,
                               int facing);
/* The same for one set (NULL gives NULL). */
const ArtClip *art_clip_facing_in(const ArtSet *set, int action, const BodyTraits *traits,
                                  int facing);
/* The clip every body has that stands in for one of the fight's three when
 * there is no art for it (the longer fights plan, section 3): stance and
 * hurt, rest (the flash and the push show the hurt); fall, sleep. Any other
 * action is its own. */
int art_fallback(int action);
/* The action a body of this species and these traits is drawn with for
 * `action`: action itself when it is one of the old seven, or when its
 * species has art for it and the body shows no part painted as a layer (a
 * horn, armour: the fight's clips have no layers yet, so a layer would vanish
 * in them); else art_fallback(action). */
int art_action(int species, int action, const BodyTraits *traits);
/* The same for one set (NULL gives NULL). */
const ArtClip *art_clip_in(const ArtSet *set, int action, const BodyTraits *traits);
/* The layers this body shows for this action, one slot per ART_PART_ value
 * (NULL where it shows none); returns how many slots are filled. A part shows
 * when its rounded gene is at PART_FROM or above, the species' frames do not
 * cover it, and a layer was painted: the full one at a gene of 1, the medium
 * one below, or the full one when no medium layer was painted yet. A body
 * drawn from an air clip shows none. */
int art_layers(int species, int action, const BodyTraits *traits,
               const ArtClip *out[ART_PART_COUNT]);
/* The same seen from a facing: ART_FACING_SIDE is art_layers; NORTH or
 * SOUTH gives the layers made for the back or front frames (ArtSet's
 * layer_facing), and sets *missing (when not NULL) to how many parts the
 * body shows from the side that have no such layer for this action. */
int art_layers_facing(int species, int action, const BodyTraits *traits, int facing,
                      const ArtClip *out[ART_PART_COUNT], int *missing);
/* The same for one set (NULL gives 0, every slot NULL). */
int art_layers_facing_in(const ArtSet *set, int action, const BodyTraits *traits, int facing,
                         const ArtClip *out[ART_PART_COUNT], int *missing);
/* How many grid pixels one art pixel becomes so that the art's standing pose
 * covers as much as a standing body of w by h grid pixels: the square root of
 * the two areas' ratio, so a long low drawing next to a tall drawn body is
 * neither stretched nor much smaller. 0 when the species has no art or a size
 * is not positive. */
float art_scale_for(int species, int w, int h);

/*
 * Draws frame `frame` of clip into r, whose grid (w, h, ox, oy) is already
 * set: the anchor goes at (anchor_x, anchor_y) and every art pixel is `scale`
 * grid pixels (below 1 shrinks it). Each grid pixel takes the ink most of its
 * art pixels have, or none when fewer than a third are inked; then every inked
 * fur pixel next to an empty one becomes the outline, so a shrunk body keeps one,
 * and a base pixel under the outline turns light, one over it shadow, for
 * the rim of light the skeleton's bodies have.
 * Before the outline, each layer in layers (ART_PART_COUNT slots, NULL ones
 * skipped; layers itself may be NULL) is drawn over the frame in slot order:
 * a grid pixel takes the layer's ink when any of its samples is a fin or horn
 * pixel, so a part one art pixel thin survives a shrink, or when a third are
 * armour pixels, the frame's own rule.
 * Sets the ink, the part (PART_BODY where inked, PART_SHELL under armour,
 * PART_HORN under a horn), the inked box, and the eye (-1, -1 for none).
 * frame is taken modulo the clip's frames.
 */
void art_raster(SkeletonRaster *r, const ArtClip *clip, const ArtClip *const *layers,
                int frame, float scale, float anchor_x, float anchor_y);

#endif
