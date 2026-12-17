/*
 * tiles: the pictures of the ground, plants, carrion and marks. The ground is
 * built as autotiles: each cell's picture depends on which kind of ground its
 * eight neighbours are, so edges between kinds come out ragged, with earthen
 * banks above the water. Colours are chosen by scene, not here: a tile holds,
 * for each pixel, which cell it shows, how light it is and what edge it is on.
 */
#ifndef VEREDAS_TILES_H
#define VEREDAS_TILES_H

#include <stdbool.h>
#include <stdint.h>

#include "world.h" /* World */

/* The one-colour marks still drawn the old way: rain streaks, drawn over the
 * ground each frame. (A fight's slash and a meal's crumbs were here too, until
 * the attack itself and the particles, particles.h, replaced them.) */
enum { TILE_RAIN, TILE_KINDS };
#define TILE_VARIANTS 4
/* How many pictures rain cycles through, one per step of the scene's ambient
 * clock. */
#define TILE_RAIN_FRAMES 4

/*
 * Draws one symbol into rows, as canvas_mask reads it. size is 16 or 8;
 * rows beyond size are set to 0. variant picks one of TILE_VARIANTS forms
 * (rain only). frame picks the picture of its cycle.
 */
void tiles_build(uint16_t rows[16], int kind, int variant, int size, int frame);

/* Which variant a cell uses: a hash of its position, so it never changes,
 * and never touches the simulation's random numbers. */
int tiles_variant(int x, int y);

/* ---- The ground as autotiles ---- */

/* The largest tile built: Close draws 16 at scale 2. */
#define TILE_MAX 16
#define TILE_GROUND_VARIANTS 8
/* The four kinds of ground a tile tells apart. */
enum { CLASS_WATER, CLASS_SHALLOW, CLASS_SOIL, CLASS_ROCK };
/* A TERRAIN_ value to a CLASS_ value. */
int tiles_class(int terrain);
/* 0..TILE_GROUND_VARIANTS - 1, a hash of the position. */
int tiles_ground_variant(int x, int y);
/*
 * What a cell's tile is built from: its ground variant in bits 0..2, then the
 * classes of the 3 by 3 cells around it (wrapped round the world's edges),
 * 2 bits each in reading order, the cell itself in the middle (bits 11..12).
 */
uint32_t tiles_key(const World *w, int x, int y);
/*
 * How far a pixel of a tile looks for its ground: the ragged edge. A function
 * of its place (lx, ly) in the tile only, so neighbouring tiles agree on where
 * their edge lies.
 */
void tiles_jitter(int size, int lx, int ly, int *jx, int *jy);

/* One pixel's code: which of the 9 cells it shows (0..8 in reading order, 4 is
 * the cell itself), its shade (0 dark, 1 middle, 2 light) and its edge. */
#define TILE_SOURCE(code) ((code) & 15u)
#define TILE_SHADE(code) (((code) >> 4) & 3u)
#define TILE_EDGE(code) (((code) >> 6) & 15u)
/* Water touching land: foam comes and goes here. Bank pixels get it too; the
 * bank's colour wins over the foam, as in v9. */
#define TILE_FOAM 0x400u
/* Where shallow and deep water meet, a pixel may wear the other water's colour,
 * in a dithered band a few pixels wide, so the border does not follow the cell
 * grid in hard steps. 0: its own; else which of the 9 cells it borrows, plus 1. */
#define TILE_ALT(code) (((code) >> 11) & 15u)
/* EDGE_ROCK_LIT_SPECK: both at once, lit and then darkened (v9:546). */
enum { EDGE_NONE, EDGE_BANK, EDGE_BANK_DARK, EDGE_SHADOW, EDGE_ROCK_LIT,
       EDGE_ROCK_SPECK, EDGE_GRASS_SPECK, EDGE_ROCK_LIT_SPECK, EDGE_KINDS };
/* The class of a key's cell, source 0..8 as TILE_SOURCE gives it. */
int tiles_key_class(uint32_t key, int source);
/* Fills code[0 .. size * size - 1], row after row, for a tile of this key.
 * size is 16 or 8. */
void tiles_build_auto(uint16_t *code, uint32_t key, int size);

/*
 * Tiles are built the first time their key is seen, and kept: a fixed table of
 * entries, the one unused longest replaced when it is full. Finding a key goes
 * through a chained hash: head[b] is the first entry of bucket b, next[e] the
 * entry after e in its bucket, -1 ending a chain. Indexes, not pointers, so the
 * lists stay valid however the table is laid out.
 */
typedef struct {
    uint32_t key;
    int size;
    uint32_t last_used; /* the cache's clock when it was last asked for */
    bool used, has_foam;
    bool has_wet; /* any pixel of water: redrawn when only the water moves */
    uint16_t code[TILE_MAX * TILE_MAX];
    /*
     * The same picture, ready to paint fast. A tile uses only a few different
     * codes ("looks"), so a drawing works out one colour per look, and each
     * pixel only picks its look's colour. look[k] is a code without its foam
     * bit, with TILE_INK_WET set for water. A look of land takes one colour
     * slot, a look of water three (one per shade, chosen per pixel as the
     * water moves), in the order of the looks. ink[i] is pixel i's first
     * slot, with TILE_INK_WET set for water.
     */
    uint16_t look[TILE_MAX * TILE_MAX];
    int looks;
    uint16_t ink[TILE_MAX * TILE_MAX];
    /* The pixels where foam can show: water touching land, not under a bank
     * (the bank's colour wins there). foams of them, each an index into
     * code[]; a tile has at most 256 pixels, so one byte each is enough. */
    uint8_t foam[TILE_MAX * TILE_MAX];
    int foams;
} TileEntry;
#define TILE_INK_WET 0x8000u
#define TILE_INK_SLOT(ink) ((ink) & 0x7FFFu)

typedef struct {
    TileEntry *entries;
    int capacity;
    int32_t *head, *next;
    uint32_t clock;
    long builds; /* how many tiles were built since init: for tests and measuring */
} TileCache;

/* False when memory runs out; nothing to free then. The scene uses 2048. */
bool tiles_cache_init(TileCache *c, int entries);
/* Frees the table and empties *c; safe to call twice. */
void tiles_cache_free(TileCache *c);
/* Forgets every tile (scene_reset: a new world). builds keeps counting. */
void tiles_cache_reset(TileCache *c);
/* The tile of this key at this size, built now if it is not kept. NULL only on
 * a cache that failed to initialise. */
const TileEntry *tiles_cache_get(TileCache *c, uint32_t key, int size);

/* ---- Trees ---- */

/* A tree's picture, large enough for the biggest crown at the 16-pixel size,
 * with room to lean. */
#define TREE_W 24
#define TREE_H 28
/* What each pixel of a tree is; the scene picks the colours per plant. */
enum { TREE_NONE, TREE_TRUNK_LIGHT, TREE_TRUNK_DARK, TREE_CROWN_LIGHT, TREE_CROWN,
       TREE_CROWN_DARK, TREE_CROWN_FLECK, TREE_FRUIT, TREE_BRANCH, TREE_INKS };
/* ink is TREE_W by TREE_H, row after row. (foot_x, foot_y) is the pixel the
 * trunk stands on: the scene puts it at the same place in every cell. The
 * shadow is an ellipse of these radii, drawn by the scene under the tree. */
typedef struct {
    uint8_t ink[TREE_W * TREE_H];
    int foot_x, foot_y, shadow_rx, shadow_ry;
} TreePicture;
/* density 1..VEG_MAX; big: a leaf tree that gives shade; bare: branches only;
 * sway -1, 0 or 1: how far the crown's top half leans. size 16 or 8. variant
 * is 0..TILE_VARIANTS - 1. */
void tiles_build_tree(TreePicture *out, int density, bool big, bool bare,
                      int variant, int sway, int size);
/* Every crown carries TREE_FRUIT pixels (3 to 5, by hash); the scene colours
 * them as fruit when the plant offers fruit and holds a whole one, else as
 * crown. So fruit needs no picture of its own. */

/*
 * Drawn trees (the trees pilot, 2026-12-16): a content pack may hold trees
 * drawn in PixelLab, converted by tools/art/trees_to_c.py into the same TREE_
 * inks, so the scene still colours them per plant. One picture of a tree: its
 * inks w by h, row after row, cut to the inked box; (foot_x, foot_y) is the
 * bottom pixel of its trunk, on the box's last row; shadow_rx the shadow's
 * reach either side of the foot.
 */
typedef struct {
    uint8_t w, h, foot_x, foot_y, shadow_rx;
    const uint8_t *ink;
} TreeArtPicture;

/* The tier of a drawn tree: TREE_TIER_DENSITY1 + density - 1 for a plant of
 * that density, TREE_TIER_BIG for a leaf tree that gives shade. */
enum { TREE_TIER_DENSITY1 = 0, TREE_TIER_BIG = VEG_MAX, TREE_TIERS };

/* One drawn tree: which plants it may stand for (its tier, bare or in leaf,
 * for a plant offering fruit or not) and its pictures at the 16- and 8-pixel
 * sizes. The struct is named, not only typedef'd, so content.h can point at
 * it without including this header. */
typedef struct TreeArt {
    const char *name;
    uint8_t tier;
    bool bare, fruit;
    TreeArtPicture size16, size8;
} TreeArt;

/* The most inked pixels across from the foot either way, and above it, that a
 * drawn tree may have: with the sway's one pixel it still keeps off the
 * picture's outer ring (the converter checks its trees against these). */
#define TREE_ART_REACH_X (TREE_W / 2 - 3)
#define TREE_ART_REACH_UP (TREE_H - 6)

/*
 * The tree from arts[0 .. count - 1] for a plant like this: those of its tier
 * and bare or not, the fruit ones for a plant offering fruit when there are
 * any (else the others), and among them the variant-th, round again. Its
 * pixels go where tiles_build_tree's would, with the crown's top half leaning
 * by sway, and a crown with fewer than 3 fruit pixels gets 3 to 5 as the
 * built tree does. False, with *out left as it was, when no art fits: the
 * caller then builds the tree.
 */
bool tiles_build_art_tree(TreePicture *out, const TreeArt *arts, int count,
                          int density, bool big, bool bare, bool fruit, int variant,
                          int sway, int size);

/* The tree the scene draws for a plant: the content pack's drawn tree when it
 * has one for it (content.h), else tiles_build_tree's. */
void tiles_build_plant_tree(TreePicture *out, int density, bool big, bool bare,
                            bool fruit, int variant, int sway, int size);

/*
 * Carrion: bones on a dried stain. Fills ink[0 .. size * size - 1], row after
 * row (and sets the rest of the TILE_MAX * TILE_MAX to 0), each 0 for nothing,
 * 1 bone light, 2 bone dark, 3 stain. variant is 0..TILE_VARIANTS - 1.
 */
void tiles_build_bones(uint8_t ink[TILE_MAX * TILE_MAX], int variant, int size);

#endif
