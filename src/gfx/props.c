#include "props.h"

#include "gfx_hash.h" /* gfx_hash */
#include "years.h"    /* SEASON_ */

/* The gfx_hash streams this file uses: its own numbers, so a prop's place
 * never follows another drawing's (tufts use 20-39, glints 5 and 6). */
enum { HASH_WHETHER = 90, HASH_WHICH = 91, HASH_SHIFT_X = 92, HASH_SHIFT_Y = 93 };

/*
 * How often each kind lies on a cell, by its ground: a cell's hash below the
 * first share gets the first kind, below the second the second, and so on.
 * The shares add up, so a hash at or above the last gets nothing. Low on
 * purpose: about one soil cell in twelve has a prop, so the map does not get
 * busy (tuned by eye on the screenshots, 2026-12-16).
 */
typedef struct {
    int kind;
    float upto; /* the running total of the shares, 0..1 */
} Band;

/* Rock ground: boulders and stones. */
static const Band ON_ROCK[] = {{PROP_ROCK, 0.10f}};
/* Soil beside the water, with the open water near (a beach): shells and
 * driftwood, and a few reeds. */
static const Band ON_BEACH[] = {{PROP_SHORE, 0.10f}, {PROP_REEDS, 0.13f}};
/* Soil beside water with no open water near (a pond's or a river's bank). */
static const Band ON_BANK[] = {{PROP_REEDS, 0.14f}, {PROP_SHORE, 0.155f}};
/* Soil beside rock ground: stones fallen from it. */
static const Band BY_ROCK[] = {{PROP_ROCK, 0.06f}, {PROP_BURROW, 0.07f}};
/* Any other soil. */
static const Band INLAND[] = {
    {PROP_ROCK, 0.008f},    {PROP_BONES, 0.012f},   {PROP_NEST, 0.016f},
    {PROP_BURROW, 0.022f},  {PROP_MOUND, 0.026f},   {PROP_LOG, 0.036f},
    {PROP_FLOWERS, 0.062f}, {PROP_GRASS, 0.082f},
};
/* The largest last share above: a hash at or above it gets nothing on any
 * ground, so the neighbours need not be looked at. */
#define PROP_MOST 0.155f

/* sizeof an array over sizeof one element: how many it holds. Only works on
 * a real array, not on a pointer to one (that would be the pointer's size). */
#define BANDS(a) ((int)(sizeof(a) / sizeof((a)[0])))

static int kind_in(const Band *bands, int n, float h)
{
    for (int k = 0; k < n; k++) {
        if (h < bands[k].upto) {
            return bands[k].kind;
        }
    }
    return -1;
}

/* Which kind of prop the cell's ground and hash h ask for, -1 for none. */
static int kind_for(const World *w, int x, int y, float h)
{
    int terrain = w->terrain[world_idx(w, x, y)];
    if (terrain == TERRAIN_ROCK) {
        return kind_in(ON_ROCK, BANDS(ON_ROCK), h);
    }
    if (terrain != TERRAIN_SOIL) {
        return -1; /* nothing lies on the water */
    }
    /* The ground around it: the 8 neighbours for water and rock, the 5 by 5
     * square for open (deep) water. world_idx wraps round the world's edges. */
    bool wet = false, rock = false;
    int deep = 0;
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int t = w->terrain[world_idx(w, x + dx, y + dy)];
            bool touching = dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1;
            deep += t == TERRAIN_WATER ? 1 : 0;
            wet = wet || (touching && (t == TERRAIN_WATER || t == TERRAIN_SHALLOW));
            rock = rock || (touching && t == TERRAIN_ROCK);
        }
    }
    if (wet) {
        return deep >= 4 ? kind_in(ON_BEACH, BANDS(ON_BEACH), h)
                         : kind_in(ON_BANK, BANDS(ON_BANK), h);
    }
    if (rock) {
        return kind_in(BY_ROCK, BANDS(BY_ROCK), h);
    }
    return kind_in(INLAND, BANDS(INLAND), h);
}

int props_pick(const World *w, int x, int y, const PropArt *arts, int count)
{
    if (count <= 0) {
        return PROP_NONE;
    }
    float h = gfx_hash(x, y, HASH_WHETHER);
    if (h >= PROP_MOST) {
        return PROP_NONE; /* most cells: no need to look round */
    }
    int kind = kind_for(w, x, y, h);
    if (kind < 0) {
        return PROP_NONE;
    }
    int of_kind = 0;
    for (int k = 0; k < count; k++) {
        of_kind += arts[k].kind == kind ? 1 : 0;
    }
    if (of_kind == 0) {
        return PROP_NONE;
    }
    /* The nth of the kind: a second hash, so which prop does not follow
     * whether there is one. */
    int nth = (int)(gfx_hash(x, y, HASH_WHICH) * (float)of_kind);
    for (int k = 0; k < count; k++) {
        if (arts[k].kind == kind && nth-- == 0) {
            return k;
        }
    }
    return PROP_NONE; /* not reached: nth < of_kind */
}

void props_place(const PropArt *a, int x, int y, int *lx, int *ly)
{
    /* The room left either side inside the cell's outer ring (1 pixel). */
    int room_x = (16 - 2 - a->w) / 2;
    int room_y = 16 - 2 - a->h;
    int shift_x = room_x > 2 ? 2 : room_x;
    int shift_y = room_y > 1 ? 1 : room_y;
    *lx = (16 - a->w) / 2 + (int)(gfx_hash(x, y, HASH_SHIFT_X) * (float)(2 * shift_x + 1)) -
          shift_x;
    *ly = 16 - 1 - a->h - (int)(gfx_hash(x, y, HASH_SHIFT_Y) * (float)(shift_y + 1));
}

float props_greenness(const GroundRamp *ground)
{
    Colour c = ground->c[1];
    /* Grass's middle colour is about 38 greener than its red and blue, dirt's
     * about -2, snow's about 0. */
    float g = ((float)c.g - ((float)c.r + (float)c.b) / 2.0f - 4.0f) / 28.0f;
    return g < 0.0f ? 0.0f : (g > 1.0f ? 1.0f : g);
}

/* How green the ground must be for flowers, tufts and green_only props to
 * show. */
#define PROP_GREEN_ENOUGH 0.25f

bool props_shows(const GroundRamp *ground, const PropArt *a)
{
    if (a->kind != PROP_FLOWERS && a->kind != PROP_GRASS && !a->green_only) {
        return true;
    }
    return props_greenness(ground) >= PROP_GREEN_ENOUGH;
}

/* The prop's own colours, before the ground is mixed in: light, middle and
 * dark where an ink set has three, light and dark where it has two. */
static const Colour STONE[3] = {{172, 168, 160}, {128, 126, 122}, {84, 84, 88}};
static const Colour BONE[2] = {{226, 216, 194}, {170, 156, 134}};
static const Colour WOOD[2] = {{130, 94, 58}, {86, 58, 36}};
static const Colour EARTH[2] = {{168, 118, 74}, {118, 80, 50}};
static const Colour GREEN[3] = {{126, 170, 70}, {82, 134, 52}, {44, 86, 38}};
static const Colour HOLE = {30, 24, 20};

/* How far each season turns green to straw, as the plants' leaves go. */
static const float SEASON_WITHER[SEASON_COUNT] = {0.0f, 0.1f, 0.5f, 0.8f};

void props_colours(const GroundRamp *ground, const PropArt *a, int season,
                   Colour out[PROP_INKS])
{
    const Colour *light = &ground->c[2], *middle = &ground->c[1], *dark = &ground->c[0];
    out[PROP_INK_NONE] = *middle;
    out[PROP_STONE_LIGHT] = palette_mix(STONE[0], *light, 0.25f);
    out[PROP_STONE] = palette_mix(STONE[1], *middle, 0.25f);
    out[PROP_STONE_DARK] = palette_mix(STONE[2], *dark, 0.25f);
    out[PROP_BONE_LIGHT] = palette_mix(BONE[0], *light, 0.15f);
    out[PROP_BONE_DARK] = palette_mix(BONE[1], *middle, 0.15f);
    out[PROP_WOOD_LIGHT] = palette_mix(WOOD[0], *middle, 0.2f);
    out[PROP_WOOD_DARK] = palette_mix(WOOD[1], *dark, 0.2f);
    out[PROP_EARTH_LIGHT] = palette_mix(EARTH[0], *middle, 0.4f);
    out[PROP_EARTH_DARK] = palette_mix(EARTH[1], *dark, 0.4f);
    float green = props_greenness(ground);
    int s = season < 0 || season >= SEASON_COUNT ? SEASON_SPRING : season;
    float wither = SEASON_WITHER[s];
    float dry = (1.0f - green) * 0.7f;
    wither = dry > wither ? dry : wither;
    static const float STRAW_SHADE[3] = {0.1f, 0.0f, -0.35f};
    const Colour *step[3] = {light, middle, dark};
    for (int k = 0; k < 3; k++) {
        Colour straw = ramp_shade(PALETTE_WITHERED, STRAW_SHADE[k]);
        Colour leaf = palette_mix(GREEN[k], straw, wither);
        out[PROP_GREEN_LIGHT + k] = palette_mix(leaf, *step[k], 0.2f);
    }
    Colour accent = {a->accent[0], a->accent[1], a->accent[2]};
    bool blooms = (s == SEASON_SPRING || s == SEASON_SUMMER) && green > 0.3f;
    if (a->kind == PROP_FLOWERS && !blooms) {
        out[PROP_ACCENT] = out[PROP_GREEN_LIGHT];
        out[PROP_ACCENT_DARK] = out[PROP_GREEN];
    } else if (a->kind == PROP_FLOWERS) {
        /* Petals in bloom, lifted towards white and kept off the ground's
         * colour, so they read on dark grass (the owner's look, 2026-12-16). */
        out[PROP_ACCENT] = ramp_shade(accent, 0.2f);
        out[PROP_ACCENT_DARK] = ramp_shade(accent, -0.1f);
    } else {
        out[PROP_ACCENT] = palette_mix(accent, *middle, 0.1f);
        out[PROP_ACCENT_DARK] = palette_mix(ramp_shade(accent, -0.35f), *dark, 0.1f);
    }
    out[PROP_HOLE] = palette_mix(HOLE, *dark, 0.15f);
    out[PROP_OUTLINE] = ramp_shade(*dark, -0.55f);
}
