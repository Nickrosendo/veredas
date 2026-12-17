/*
 * props: small things lying on the map, drawn and nothing more (the map props
 * batch, 2026-12-16): rocks and boulders, old bones, bird nests, burrows,
 * reeds at the water's edge, termite mounds, fallen logs and stumps, flowers
 * and grass tufts, shells and driftwood on the shore. They come from a
 * content pack (content.h), drawn in PixelLab and converted by
 * tools/art/props_to_c.py; a build without one has none.
 *
 * Nothing here touches the simulation: where a prop lies is a hash of its
 * cell and of the ground around it, so the same world always shows the same
 * props, and the simulation's random numbers are never drawn.
 */
#ifndef VEREDAS_PROPS_H
#define VEREDAS_PROPS_H

#include <stdbool.h>
#include <stdint.h>

#include "palette.h" /* Colour */
#include "ramp.h"    /* GroundRamp */
#include "world.h"   /* World */

/* What a prop is: which ground it lies on, and how often. */
enum { PROP_ROCK, PROP_BONES, PROP_NEST, PROP_BURROW, PROP_REEDS, PROP_MOUND,
       PROP_LOG, PROP_FLOWERS, PROP_GRASS, PROP_SHORE, PROP_KINDS };

/*
 * The inks a prop is drawn in. The scene colours each from the cell's ground
 * colours (props_colours), so a prop is lit, dried and snowed on with the
 * ground it lies on: stone, bone, wood and earth tinted by it, green that
 * withers where the ground is dry and whitens under snow, and an accent (a
 * flower's petals, a nest's eggs) that is the prop's own colour. The
 * outline is the ground's darkest colour, darker still, so a prop stands out
 * on grass, dirt and snow alike.
 */
enum { PROP_INK_NONE, PROP_STONE_LIGHT, PROP_STONE, PROP_STONE_DARK, PROP_BONE_LIGHT,
       PROP_BONE_DARK, PROP_WOOD_LIGHT, PROP_WOOD_DARK, PROP_EARTH_LIGHT,
       PROP_EARTH_DARK, PROP_GREEN_LIGHT, PROP_GREEN, PROP_GREEN_DARK, PROP_ACCENT,
       PROP_ACCENT_DARK, PROP_HOLE, PROP_OUTLINE, PROP_INKS };

/* The largest prop: it is drawn inside its 16-pixel cell, into the ground
 * layer, so it must leave the cell's outer ring free. */
#define PROP_MAX_W 14
#define PROP_MAX_H 14

/*
 * One prop: its kind, its accent colour, and its inks w by h, row after row,
 * cut to the inked box. Only the 16-pixel size: at Far (8 pixels a cell)
 * props would be specks, so none are drawn. The struct is named, not only
 * typedef'd, so content.h can point at it without including this header.
 */
typedef struct PropArt {
    const char *name;
    uint8_t kind;
    uint8_t w, h;
    uint8_t accent[3]; /* red, green, blue */
    const uint8_t *ink;
    /* Drawn on green ground only: a spiky, twiggy prop (an antler, a stump's
     * roots) that on bare soil or by rock reads as an insect or a small
     * animal. Last, so a table written before it leaves it false. */
    bool green_only;
} PropArt;

/* No prop on a cell. */
#define PROP_NONE (-1)

/*
 * Which of arts[0 .. count - 1] lies on cell (x, y), or PROP_NONE: chosen by
 * its ground (rock, soil, soil by the water, by the open water) and by a hash
 * of the place, among the props of the chosen kind (none when the table has
 * none of it). Depends on the terrain alone, so it is worked out again only
 * when the terrain changes.
 */
int props_pick(const World *w, int x, int y, const PropArt *arts, int count);

/* Where a prop's top-left pixel goes inside its 16-pixel cell: centred, its
 * feet on the cell's lower part, shifted a little by a hash of the place. */
void props_place(const PropArt *a, int x, int y, int *lx, int *ly);

/*
 * The colour of each ink for a prop lying on ground of these colours (dark,
 * middle, light) in this season (a SEASON_ value). out[PROP_INK_NONE] is
 * unused. Green turns to straw in autumn and winter, as the plants' leaves
 * do, and on dry ground; a flower blooms only in spring and summer on green
 * ground, its petals otherwise turned to its leaves.
 */
void props_colours(const GroundRamp *ground, const PropArt *a, int season,
                   Colour out[PROP_INKS]);

/*
 * Whether a prop shows on ground of these colours: flowers, grass tufts and
 * the props marked green_only only where the ground is green (on bare dirt,
 * sand, rock or snow their stalks and spikes read as specks, or as small
 * animals); every other prop always. Reeds lie only at the water's edge
 * (props_pick), and show there on any ground.
 */
bool props_shows(const GroundRamp *ground, const PropArt *a);

/* How green ground of these colours looks, 0 (dirt, straw, snow) to 1. */
float props_greenness(const GroundRamp *ground);

#endif
