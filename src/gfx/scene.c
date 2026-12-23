#include "scene.h"

#include <math.h>   /* floorf, sinf */
#include <stdio.h>  /* snprintf */
#include <stdlib.h> /* free, malloc, realloc */
#include <string.h> /* memcmp, memcpy, strlen */

#include "app.h"
#include "art.h"       /* ART_FACING_SIDE */
#include "chronicle.h" /* name_from_id */
#include "climate.h" /* climate_region, climate_region_hue */
#include "flora.h"   /* plant_gives_shade, plant_is_bare */
#include "gfx_hash.h"
#include "ground_strip.h" /* ground_strip_draw, GROUND_STRIP_ROWS */
#include "levels.h"  /* LEVEL_UNDERWATER */
#include "text.h"    /* text_draw, text_width, text_cut */
#include "content.h" /* content_get: the pack's effect pictures */
#include "pose.h"    /* pose_frame, pose_cycle_seconds, pose_eyes */
#include "props.h"   /* props_pick, props_place, props_colours */
#include "content.h" /* content_get: the pack's props */
#include "palette.h"
#include "plankton.h" /* PLANKTON_STEP */
#include "fish.h"     /* FISH_SHOWN */
#include "watch.h"    /* watch_kin */
#include "years.h"   /* years_season_of */

/* No palette has been made for a pool slot yet. */
#define PALETTE_NONE 0xFFu
/* How many autotiles the scene keeps. Real maps use a few hundred keys. */
#define SCENE_TILE_CACHE 2048
#define TWO_PI 6.2831853f
/* The particles' own generator's seed (plan's call). */
#define PARTICLES_SEED 0x2545F491u

/* The near-black behind names and the panel's bodies; outside the world it is
 * true black. */
static const Colour BACKGROUND = {6, 6, 8};
/* Names, the cursor's corners, and leaves mixed with it. */
static const Colour WHITE = {245, 240, 235};
/* The names of a followed animal's family, quieter than its own white: a
 * parent's sand, a brother's or sister's blue, a young one's green, and a grey
 * for the rest of its family line. */
static const Colour NAME_PARENT = {206, 172, 110};
static const Colour NAME_SIBLING = {128, 164, 206};
static const Colour NAME_YOUNG = {134, 186, 124};
static const Colour NAME_LINE = {152, 148, 142};
/* How much of the near-black stands behind a line's names, in 256ths. */
#define NAME_FAINT_KEEP 130
/* Bones; and the colour of carrion: a little is pale bone, a lot dark red. */
static const Colour BONE = {196, 176, 150};
/* A cut not healed yet: a pale pink, to be seen on any family's colour. */
static const Colour SCAR = {255, 170, 160};

/* How far a region's colour tints a cell's ground colours, and the flat colour
 * of a cell at the furthest zoom. Small, so the ground stays ground. */
#define REGION_TINT 0.14f
#define REGION_TINT_FLAT 0.12f
/* The pale saturation plant-eaters are drawn in, so a body that matches its
 * region looks like that region's tint, only brighter. */
#define REGION_SATURATION 0.55f

static uint32_t to_pixel(Colour c)
{
    return canvas_rgb(c.r, c.g, c.b);
}

/* The whole canvas, for drawing that only the canvas's edges need to stop. */
static CanvasClip whole(const Canvas *c)
{
    return (CanvasClip){0, 0, c->w, c->h};
}

/* Marks every kept cell colour as unknown: after a new world, or when the
 * blocks were just allocated and hold nothing yet. */
static void forget_cell_colours(Scene *sc)
{
    for (int i = 0; i < sc->cell_ramps_capacity; i++) {
        sc->cell_pixels[i].known = false;
    }
}

/* Which of the SCENE_TREES pictures a tree uses. size_level 0 is the 16-pixel
 * size, 1 the 8-pixel one; density 1..VEG_MAX; sway -1..1. */
static int tree_at(int size_level, int density, bool big, bool bare, bool fruit,
                   int variant, int sway)
{
    int k = size_level * VEG_MAX + (density - 1);
    k = k * 2 + (big ? 1 : 0);
    k = k * 2 + (bare ? 1 : 0);
    k = k * 2 + (fruit ? 1 : 0);
    k = k * TILE_VARIANTS + variant;
    return k * 3 + (sway + 1);
}

/* Every tree picture once, and the box its ink fills. False when memory runs
 * out. */
static bool build_trees(Scene *sc)
{
    sc->trees = malloc((size_t)SCENE_TREES * sizeof(TreePicture));
    if (sc->trees == NULL) {
        return false;
    }
    for (int z = 0; z < 2; z++) {
        for (int d = 1; d <= VEG_MAX; d++) {
            for (int big = 0; big <= 1; big++) {
                for (int bare = 0; bare <= 1; bare++) {
                    for (int fruit = 0; fruit <= 1; fruit++) {
                        for (int v = 0; v < TILE_VARIANTS; v++) {
                            for (int sway = -1; sway <= 1; sway++) {
                                int k = tree_at(z, d, big == 1, bare == 1, fruit == 1,
                                                v, sway);
                                tiles_build_plant_tree(&sc->trees[k], d, big == 1,
                                                       bare == 1, fruit == 1, v, sway,
                                                       z == 0 ? 16 : 8);
                            }
                        }
                    }
                }
            }
        }
    }
    for (int k = 0; k < SCENE_TREES; k++) {
        TreeBox b = {TREE_W, TREE_H, -1, -1};
        for (int i = 0; i < TREE_W * TREE_H; i++) {
            if (sc->trees[k].ink[i] != TREE_NONE) {
                int x = i % TREE_W, y = i / TREE_W;
                /* The casts: int8_t holds -128..127, and 0..TREE_H fits. */
                b.left = (int8_t)(x < b.left ? x : b.left);
                b.top = (int8_t)(y < b.top ? y : b.top);
                b.right = (int8_t)(x > b.right ? x : b.right);
                b.bottom = (int8_t)(y > b.bottom ? y : b.bottom);
            }
        }
        sc->tree_box[k] = b;
    }
    return true;
}

/* The per-slot blocks of the creatures' colours and bodies. False when memory
 * runs out; whatever was allocated is then in sc, for free_slot_blocks. */
static bool alloc_slot_blocks(Scene *sc, int slots)
{
    size_t n = (size_t)slots;
    sc->slots = slots;
    sc->palettes = malloc(n * sizeof(SpritePalette));
    sc->palette_id = malloc(n * sizeof(uint32_t));
    sc->palette_species = malloc(n);
    sc->palette_grey = calloc(n, 1);
    sc->bodies = malloc(n * sizeof(SpriteBody));
    if (sc->palettes == NULL || sc->palette_id == NULL || sc->palette_species == NULL ||
        sc->palette_grey == NULL || sc->bodies == NULL) {
        return false;
    }
    /* memset fills a block with one byte: every slot "no palette yet". */
    memset(sc->palette_species, PALETTE_NONE, n);
    return true;
}

static void free_slot_blocks(Scene *sc)
{
    free(sc->palettes); /* free(NULL) does nothing */
    free(sc->palette_id);
    free(sc->palette_species);
    free(sc->palette_grey);
    free(sc->bodies);
    sc->palettes = NULL;
    sc->palette_id = NULL;
    sc->palette_species = NULL;
    sc->palette_grey = NULL;
    sc->bodies = NULL;
    sc->slots = 0;
}

bool scene_init(Scene *sc, const Sim *s)
{
    /* Set one by one, as every field here: a Scene may be made on the stack,
     * where it starts as whatever was in that memory. */
    sc->body_ms = 0;
    sc->moments_after = 0;
    sc->moments_fresh = false;
    sc->night = 0.0f;
    sc->falls_showing = 0;
    sc->falls_showed = 0;
    if (!sprite_cache_init(&sc->sprites, SPRITE_ENTRIES, SPRITE_DETAIL_ENTRIES)) {
        return false;
    }
    if (!alloc_slot_blocks(sc, s->pool.capacity)) {
        free_slot_blocks(sc);
        sprite_cache_free(&sc->sprites);
        return false;
    }
    if (!anim_init(&sc->anim, s->pool.capacity)) {
        free_slot_blocks(sc);
        sprite_cache_free(&sc->sprites);
        return false;
    }
    if (!tiles_cache_init(&sc->tiles, SCENE_TILE_CACHE)) {
        free_slot_blocks(sc);
        sprite_cache_free(&sc->sprites);
        anim_free(&sc->anim);
        return false;
    }
    sc->poses = malloc((size_t)s->pool.capacity * sizeof(AnimPose));
    /* Sized by the first frame. An empty canvas allocates nothing, so this
     * cannot fail today; checked anyway, like every other allocation. */
    if (sc->poses == NULL || !build_trees(sc) || !canvas_init(&sc->ground, 0, 0)) {
        free(sc->poses); /* free(NULL) does nothing */
        free(sc->trees);
        free_slot_blocks(sc);
        sprite_cache_free(&sc->sprites);
        anim_free(&sc->anim);
        tiles_cache_free(&sc->tiles);
        return false;
    }
    sc->ground_valid = false;
    sc->ground_tiled = false;
    sc->sea_clear = false;
    sc->ground_colours_pending = false;
    /* Allocated by the first frame that draws tiles. */
    sc->cell_ramps = NULL;
    sc->cell_pixels = NULL;
    sc->cell_cover = NULL;
    sc->cell_dirty = NULL;
    sc->cell_ramps_capacity = 0;
    sc->keys = NULL;
    sc->keys_terrain = NULL;
    sc->keys_capacity = 0;
    sc->keys_valid = false;
    sc->prop_art = content_get()->props;
    sc->prop_count = content_get()->prop_count;
    sc->cell_props = NULL;
    sc->ground_season = -1;
    sc->items = NULL;
    sc->items_spare = NULL;
    sc->items_capacity = 0;
    sc->item_count = 0;
    particles_init(&sc->particles, PARTICLES_SEED);
    vfx_init(&sc->vfx);
    const Content *pack = content_get();
    for (int k = 0; k < VFX_KINDS; k++) {
        sc->vfx_art[k] = vfx_find(pack->vfx, pack->vfx_count, k);
    }
    sc->vfx_on = false;
    sc->vfx_level = LEVEL_SURFACE;
    for (int i = 0; i < SCENE_SINE_STEPS; i++) {
        sc->sine[i] = sinf((float)i * TWO_PI / (float)SCENE_SINE_STEPS);
    }
    /* Every symbol once, here, so drawing a frame only copies bits. */
    for (int z = 0; z < 2; z++) {
        int size = z == 0 ? 16 : 8;
        for (int v = 0; v < TILE_VARIANTS; v++) {
            for (int f = 0; f < TILE_RAIN_FRAMES; f++) {
                tiles_build(sc->rain[z][v][f], TILE_RAIN, v, size, f);
            }
            tiles_build_bones(sc->bones[z][v], v, size);
        }
    }
    return true;
}

void scene_free(Scene *sc)
{
    sprite_cache_free(&sc->sprites);
    free_slot_blocks(sc);
    anim_free(&sc->anim);
    tiles_cache_free(&sc->tiles);
    /* free(NULL) does nothing, so blocks never allocated are fine here. */
    free(sc->cell_ramps);
    free(sc->cell_pixels);
    free(sc->cell_cover);
    free(sc->cell_dirty);
    free(sc->keys);
    free(sc->keys_terrain);
    free(sc->cell_props);
    free(sc->trees);
    free(sc->items);
    free(sc->items_spare);
    free(sc->poses);
    sc->cell_ramps = NULL;
    sc->cell_pixels = NULL;
    sc->cell_cover = NULL;
    sc->cell_dirty = NULL;
    sc->cell_ramps_capacity = 0;
    sc->keys = NULL;
    sc->keys_terrain = NULL;
    sc->cell_props = NULL;
    sc->keys_capacity = 0;
    sc->keys_valid = false;
    sc->trees = NULL;
    sc->items = NULL;
    sc->items_spare = NULL;
    sc->items_capacity = 0;
    sc->poses = NULL;
    canvas_free(&sc->ground);
}

void scene_reset(Scene *sc)
{
    sprite_cache_reset(&sc->sprites);
    /* A new world's creature can have an old one's id in the same slot. */
    memset(sc->palette_species, PALETTE_NONE, (size_t)sc->slots);
    anim_reset(&sc->anim);
    sc->falls_showing = sc->falls_showed = 0; /* no falls from the old world */
    particles_reset(&sc->particles); /* no blood from the old world's fights */
    vfx_reset(&sc->vfx);
    tiles_cache_reset(&sc->tiles);
    sc->keys_valid = false;
    forget_cell_colours(sc); /* a new world's cell can match an old one's index */
    sc->ground_valid = false; /* a new world can have the same tick number */
}

void scene_update(Scene *sc, const Sim *s, int ticks_per_second, uint64_t body_ms)
{
    anim_update(&sc->anim, s, ticks_per_second, body_ms);
    /* The stretch this update's moments fall in (moment_now). A clock gone
     * back is a new world, whose moments all start afresh. */
    sc->moments_after = body_ms >= sc->body_ms ? sc->body_ms : 0;
    sc->moments_fresh = true;
    sc->body_ms = body_ms;
    sc->falls_showed = sc->falls_showing;
    sc->falls_showing = anim_falls_showing(&sc->anim, s, body_ms);
}

int scene_ambient_frame(uint64_t water_ms)
{
    /* Cut to 30 bits so it fits an int; it only has to differ from the last
     * frame's, and wraps once in about three years of window time. */
    return (int)((water_ms / SCENE_AMBIENT_MS) & 0x3FFFFFFFu);
}

int scene_paused_frame(uint64_t water_ms)
{
    return (int)((water_ms / SCENE_PAUSED_AMBIENT_MS) & 0x3FFFFFFFu);
}

/* A plant's colour, turning to straw as it withers. */
static Colour plant_colour(const Sim *s, int i)
{
    const World *w = &s->world;
    Colour plant = palette_plant(&w->plant[i]);
    if (w->veg_wither[i] == 0) {
        return plant;
    }
    int shade = palette_wither_shade(w->veg_wither[i], s->set.veg_wither_ticks);
    return palette_mix(plant, PALETTE_WITHERED,
                       (float)shade / (float)PALETTE_WITHER_SHADES);
}

static Colour carrion_colour(const Sim *s, int i)
{
    float energy = s->world.carrion[i];
    float amount = energy / (energy + s->set.bite_meat_energy);
    return palette_mix(BONE, PALETTE_CARRION, amount);
}

/*
 * The colour a body must wear to match this cell's region, as a creature of
 * that hue is drawn: through render_display_hue, the same squeeze creatures go
 * through. Without it the tint would show the raw hue, and a matching creature
 * would look nothing like its ground. False for deep water and rock.
 */
static bool region_colour(const Sim *s, int i, Colour *out)
{
    int region = climate_region(&s->world, i, &s->set);
    if (region == REGION_NONE) {
        return false; /* -1: not an index, so climate_region_hue is not asked */
    }
    *out = palette_hue(render_display_hue(climate_region_hue(region)),
                       REGION_SATURATION);
    return true;
}

/* A cell's three ground colours, from its kind of ground alone: soil changes
 * with its fertility, water and snow. */
static GroundRamp base_ramp(const Sim *s, int i)
{
    const World *w = &s->world;
    switch (w->terrain[i]) {
    case TERRAIN_WATER: return RAMP_WATER;
    case TERRAIN_SHALLOW: return RAMP_SHALLOW;
    case TERRAIN_ROCK: return RAMP_ROCK;
    default: return ramp_soil(w->fertility[i], w->water[i], w->snow[i]);
    }
}

/* The sea floor seen from underwater (the levels design, 5.3): pale sand
 * under the shallows, a dark blue-green under deep water; and the dark blue
 * that land fades to, seen from below the surface. Tuned by eye. */
static const GroundRamp SEA_SAND = {{{120, 136, 116}, {146, 160, 130}, {172, 182, 146}}};
static const GroundRamp SEA_DEEP = {{{18, 52, 64}, {26, 68, 78}, {36, 84, 90}}};
static const Colour SHORE_DIM = {10, 20, 34};
/* The haze the surface fades to seen from the sky, and the colour a walker
 * there is drawn in. */
static const Colour SKY_HAZE = {158, 182, 204};
static const Colour SKY_SHAPE = {78, 92, 112};

/* The colours a cell's tile is drawn in: its ground's, with a little of its
 * region's colour. Underwater, water cells are the sea floor and land is dim. */
static GroundRamp cell_ramp(const Sim *s, int i, int level)
{
    bool under = level == LEVEL_UNDERWATER;
    int terrain = s->world.terrain[i];
    bool wet = terrain == TERRAIN_WATER || terrain == TERRAIN_SHALLOW;
    GroundRamp g = !under || !wet ? base_ramp(s, i)
                   : terrain == TERRAIN_SHALLOW ? SEA_SAND
                                                : SEA_DEEP;
    Colour region;
    if (region_colour(s, i, &region)) {
        g = ramp_ground_mix(g, region, REGION_TINT);
    }
    if (under && !wet) {
        g = ramp_ground_mix(g, SHORE_DIM, SCENE_SHORE_DIM);
    }
    if (level == LEVEL_SKY) {
        g = ramp_ground_mix(g, SKY_HAZE, SCENE_SKY_DIM);
    }
    return g;
}

/* A cell as one flat colour, for the furthest zoom: its ground's middle colour,
 * under its carrion or plant. */
static Colour flat_ground(const Sim *s, int i)
{
    const World *w = &s->world;
    if (w->terrain[i] != TERRAIN_SOIL) {
        return base_ramp(s, i).c[1];
    }
    /* Only the middle step: working out all three would waste two. */
    Colour ground = ramp_soil_step(w->fertility[i], w->water[i], w->snow[i], 1);
    if (w->carrion[i] > 0.0f) {
        return carrion_colour(s, i);
    }
    if (w->veg[i] > 0) {
        float t = (float)(w->veg[i] + 1) / (float)(VEG_MAX + 1);
        return palette_mix(ground, plant_colour(s, i), t);
    }
    return ground;
}

/* Too small for streaks: rain is a pale veil over the cell's colour. */
static Colour flat_colour(const Sim *s, int i)
{
    Colour ground = flat_ground(s, i);
    Colour region;
    if (region_colour(s, i, &region)) {
        ground = palette_mix(ground, region, REGION_TINT_FLAT);
    }
    return s->world.rain[i] > 0.0f ? palette_mix(ground, PALETTE_RAIN, 0.12f)
                                   : ground;
}

/* Steps of the sine table per radian. */
#define SINE_PER_RADIAN ((float)SCENE_SINE_STEPS / TWO_PI)
/* Added to a step number before it is cut to a whole number: a whole number of
 * turns, so the step it lands on is the same, and large enough that the number
 * is never negative. Converting a positive float to int drops its fraction,
 * which is then the same as rounding down, with no call to floorf. */
#define SINE_OFFSET (64.0f * (float)SCENE_SINE_STEPS)

/* The sine table at a step number (a float, any size above -SINE_OFFSET). */
static float sine_at(const Scene *sc, float step)
{
    /* & keeps the low bits: the step wrapped into the table. */
    return sc->sine[(int)(step + SINE_OFFSET) & (SCENE_SINE_STEPS - 1)];
}

/* A shade of 0..1 cut into the three steps of a ground colour. */
static int shade_step(float n)
{
    return n < 0.33f ? 0 : (n < 0.7f ? 1 : 2);
}

/*
 * The shade step of water at world pixel (ax, ay) whose wave is at wave
 * (0..1): shade_step of wave plus a little noise, (hash - 0.5) * 0.18, so
 * never more than 0.09 either way. The noise can only matter when the wave is
 * that close to a cut, so the hash is worked out only then (the margin is a
 * hair wider than 0.09, so rounding cannot change an answer).
 */
static int water_step(float wave, int ax, int ay)
{
    const float margin = 0.0901f;
    if (wave + margin < 0.33f) {
        return 0;
    }
    if (wave - margin >= 0.33f && wave + margin < 0.7f) {
        return 1;
    }
    if (wave - margin >= 0.7f) {
        return 2;
    }
    return shade_step(wave + (gfx_hash(ax, ay, 4) - 0.5f) * 0.18f);
}

/* A pixel's colour after its edge: banks are fixed colours, the rest darken or
 * lighten the ground under them. */
static Colour edge_colour(Colour c, unsigned edge)
{
    switch (edge) {
    case EDGE_BANK: return RAMP_BANK;
    case EDGE_BANK_DARK: return RAMP_BANK_DARK;
    case EDGE_SHADOW: return ramp_shade(c, -0.35f);
    case EDGE_ROCK_LIT: return ramp_shade(c, 0.25f);
    case EDGE_ROCK_SPECK: return ramp_shade(c, -0.4f);
    case EDGE_GRASS_SPECK: return ramp_shade(c, 0.25f);
    case EDGE_ROCK_LIT_SPECK: return ramp_shade(ramp_shade(c, 0.25f), -0.4f);
    default: return c;
    }
}

/* edge_colour, on a level: underwater the earthen banks, a fixed brown on the
 * surface, sink most of the way into the cell's own (dim or sea floor) colour. */
static Colour edge_colour_on(Colour c, unsigned edge, int level)
{
    Colour e = edge_colour(c, edge);
    if (level == LEVEL_UNDERWATER && (edge == EDGE_BANK || edge == EDGE_BANK_DARK)) {
        return palette_mix(e, c, SCENE_SHORE_DIM);
    }
    return e;
}

/* A cell's pixel at an edge and step, worked out the first time it is needed. */
static uint32_t edge_pixel(GroundPixels *gp, const GroundRamp *ramp,
                           unsigned edge, int step)
{
    if ((gp->done & (1u << edge)) == 0) {
        for (int k = 0; k < 3; k++) {
            gp->pixel[edge][k] = to_pixel(edge_colour_on(ramp->c[k], edge, gp->level));
        }
        gp->done |= 1u << edge;
    }
    return gp->pixel[edge][step];
}

/* A scale by scale block, cut at the canvas's edges. Written straight into the
 * pixels: the ground is the most drawn thing there is. */
static void put_block(Canvas *c, int x, int y, int scale, uint32_t colour)
{
    for (int j = y; j < y + scale; j++) {
        if (j < 0 || j >= c->h) {
            continue;
        }
        for (int i = x; i < x + scale; i++) {
            if (i >= 0 && i < c->w) {
                c->px[j * c->w + i] = colour;
            }
        }
    }
}

/* Where one cell is drawn, and what its tile needs to know. */
typedef struct {
    int x, y;    /* the cell, inside the world */
    int sx, sy;  /* its top left corner on the canvas */
    int size, scale;
    int ring_at; /* the cell's place in cell_ramps and cell_pixels */
    int ring_w;  /* how far apart two rows of those are */
    float time;  /* the water clock, in seconds */
    /* The water's three waves, in steps of the sine table per 16th of a
     * cell (water_waves): across, down, and the slow drift down. */
    float wave_x, wave_y, drift_y;
    int season; /* the season (years.h), for the props' colours */
} GroundCell;

/*
 * A wave of about per_unit radians per 16th of a cell, made to fit a whole
 * number of times into period 16ths (the world's width or height), in steps
 * of the sine table. The world wraps round, so the cells at its last column
 * stand beside those at its first: a wave that does not fit a whole number of
 * times jumps there, a line across the water where the stripes do not meet
 * (the tile seams seen underwater and from the sky, 2026-11-24). Rounded to
 * the nearest whole number of waves, at least one, so the look stays the same:
 * on the default 256 cells, 0.07 radians becomes 0.0706.
 */
static float whole_waves(float per_unit, int period)
{
    float turns = floorf(per_unit * (float)period / TWO_PI + 0.5f);
    if (turns < 1.0f) {
        turns = 1.0f;
    }
    return turns * (float)SCENE_SINE_STEPS / (float)period;
}

/* g's waves for the world w (whole_waves): the water's shade (v9:535),
 * sin(ax 0.07 + ay 0.18 + sin(ay 0.05 + t 0.4) 2), each term fitted to the
 * world's size in 16ths of a cell. */
static void water_waves(GroundCell *g, const World *w)
{
    g->wave_x = whole_waves(0.07f, w->w * 16);
    g->wave_y = whole_waves(0.18f, w->h * 16);
    g->drift_y = whole_waves(0.05f, w->h * 16);
}

/* The nine cells a tile can show, found once per tile rather than per pixel.
 * Source k is the cell dx = k % 3 - 1, dy = k / 3 - 1 from the tile's own. */
typedef struct {
    GroundPixels *pixels[9];
    const GroundRamp *ramps[9];
} TileCells;

/* The colour of one of a tile's looks at one shade step. */
static uint32_t look_pixel(const TileCells *t, uint16_t look, int step)
{
    int source = (int)TILE_SOURCE(look);
    unsigned alt = TILE_ALT(look);
    if (alt != 0) {
        source = (int)alt - 1; /* the other water's colour */
    }
    unsigned edge = TILE_EDGE(look);
    return edge == EDGE_NONE ? t->pixels[source]->pixel[EDGE_NONE][step]
                             : edge_pixel(t->pixels[source], t->ramps[source], edge, step);
}

/* One cell's ground, from its autotile: first a colour for each of the tile's
 * looks, then each pixel picks its look's colour; water picks among three by
 * the shade of the water at that point. */
static void draw_ground_tile(Scene *sc, Canvas *c, const GroundCell *g,
                             const TileEntry *tile)
{
    TileCells cells;
    for (int k = 0; k < 9; k++) {
        int at = g->ring_at + (k / 3 - 1) * g->ring_w + (k % 3 - 1);
        cells.pixels[k] = &sc->cell_pixels[at];
        cells.ramps[k] = &sc->cell_ramps[at];
    }
    /* A water look fills three slots, so at most three per pixel. */
    uint32_t palette[3 * TILE_MAX * TILE_MAX];
    int slots = 0;
    for (int k = 0; k < tile->looks; k++) {
        uint16_t look = tile->look[k];
        if ((look & TILE_INK_WET) != 0) {
            for (int step = 0; step < 3; step++) {
                palette[slots++] = look_pixel(&cells, look, step);
            }
        } else {
            palette[slots++] = look_pixel(&cells, look, (int)TILE_SHADE(look));
        }
    }
    /* Copied into locals: the pixel writes below could, as far as the compiler
     * knows, change any int in *g or *c, so it would read them again after
     * every write. A local whose address is never taken cannot be changed so. */
    int size = g->size, scale = g->scale, sx = g->sx, stride = c->w;
    uint32_t *px = c->px;
    int unit = 16 / size; /* the water's pattern is laid out in 16ths of a cell */
    float wave_x = g->wave_x; /* steps per 16th of a cell across */
    int span = size * scale;
    /* The whole tile on the canvas: no pixel needs its own check. */
    bool inside = sx >= 0 && g->sy >= 0 && sx + span <= c->w && g->sy + span <= c->h;
    int ax0 = g->x * size * unit;
    uint32_t row_pixels[TILE_MAX];
    for (int ly = 0; ly < size; ly++) {
        /* The water's shade (v9:535), in pixels of a 16-pixel tile:
         * sin(ax 0.07 + ay 0.18 + sin(ay 0.05 + t 0.4) 2) / 2 + 1/2 + noise,
         * its waves fitted to the world (water_waves). Everything but ax is
         * the same along a row, so it is added up here. */
        int ay = (g->y * size + ly) * unit;
        float drift = sine_at(sc, (float)ay * g->drift_y + g->time * 0.4f * SINE_PER_RADIAN);
        float row = (float)ay * g->wave_y + drift * 2.0f * SINE_PER_RADIAN;
        const uint16_t *inks = tile->ink + ly * size;
        for (int lx = 0; lx < size; lx++) {
            unsigned ink = inks[lx];
            if ((ink & TILE_INK_WET) == 0) {
                row_pixels[lx] = palette[ink];
            } else {
                int ax = ax0 + lx * unit;
                float wave = sine_at(sc, (float)ax * wave_x + row) * 0.5f + 0.5f;
                row_pixels[lx] = palette[TILE_INK_SLOT(ink) +
                                         (unsigned)water_step(wave, ax, ay)];
            }
        }
        /* The row onto the canvas, each pixel scale by scale. */
        int py = g->sy + ly * scale;
        if (inside && scale == 1) {
            /* memcpy copies a block of bytes: the whole row at once. */
            memcpy(px + py * stride + sx, row_pixels, (size_t)size * sizeof(uint32_t));
        } else if (inside) {
            for (int j = 0; j < scale; j++) {
                uint32_t *out = px + (py + j) * stride + sx;
                for (int lx = 0; lx < size; lx++) {
                    for (int i = 0; i < scale; i++) {
                        out[lx * scale + i] = row_pixels[lx];
                    }
                }
            }
        } else {
            for (int lx = 0; lx < size; lx++) {
                put_block(c, sx + lx * scale, py, scale, row_pixels[lx]);
            }
        }
    }
}

/* The colour of a cell's carrion stain, darkened and half sunk into the ground
 * so the bones stand out on it, the redder the more meat is left. */
static Colour stain_colour(const Scene *sc, const Sim *s, int i, int ring_at)
{
    return palette_mix(sc->cell_ramps[ring_at].c[1],
                       ramp_shade(carrion_colour(s, i), -0.35f), 0.5f);
}

/* What a cell's carrion looks like, as one number: 0 for none, else its stain's
 * pixel (never 0, as a pixel's top byte is 0xFF). When it differs from what
 * was drawn, the cell is drawn again. */
static uint32_t cover_of(const Scene *sc, const Sim *s, int i, int ring_at)
{
    const World *w = &s->world;
    if (w->terrain[i] != TERRAIN_SOIL || w->carrion[i] <= 0.0f) {
        return 0;
    }
    /* Under a body still falling or lying there, no bones yet. */
    if (sc->falls_showing > 0 &&
        anim_bones_hidden(&sc->anim, s, i % w->w, i / w->w, sc->body_ms)) {
        return 0;
    }
    return to_pixel(stain_colour(sc, s, i, ring_at));
}

/* Bones on a dried stain. */
static void draw_bones(Scene *sc, Canvas *c, const GroundCell *g, uint32_t stain)
{
    int z = g->size == 16 ? 0 : 1;
    int v = tiles_variant(g->x, g->y);
    Colour bone_dark = ramp_shade(BONE, -0.3f);
    const uint32_t colours[4] = {0, to_pixel(BONE), to_pixel(bone_dark), stain};
    canvas_picture(c, sc->bones[z][v], g->size, g->size, g->size, g->sx, g->sy,
                   g->scale, false, colours, whole(c));
}

/* Whether rain shows on a cell. Harder rain falls on more cells: variant 0
 * shows any rain, variant 3 only the heaviest. The variant is a hash of the
 * place, so this draws no random number from the simulation. */
static bool rain_shows(const World *w, int i, int variant)
{
    return w->rain[i] * (float)TILE_VARIANTS > (float)variant;
}

/* The blocks kept per cell of the view and its ring, grown to need cells.
 * False when memory runs out; what was there is kept, to free later. */
static bool grow_cell_blocks(Scene *sc, int need)
{
    if (need <= sc->cell_ramps_capacity) {
        return true;
    }
    /* Only a zoom or a resize shows more cells, so this runs only then.
     * realloc keeps the old block if it fails, so it is kept to free. */
    GroundRamp *ramps = realloc(sc->cell_ramps, (size_t)need * sizeof(GroundRamp));
    if (ramps == NULL) {
        return false;
    }
    sc->cell_ramps = ramps;
    GroundPixels *pixels = realloc(sc->cell_pixels, (size_t)need * sizeof(GroundPixels));
    if (pixels == NULL) {
        return false; /* capacity unchanged: the next frame tries again */
    }
    sc->cell_pixels = pixels;
    uint32_t *cover = realloc(sc->cell_cover, (size_t)need * sizeof(uint32_t));
    if (cover == NULL) {
        return false;
    }
    sc->cell_cover = cover;
    bool *dirty = realloc(sc->cell_dirty, (size_t)need * sizeof(bool));
    if (dirty == NULL) {
        return false;
    }
    sc->cell_dirty = dirty;
    sc->cell_ramps_capacity = need;
    forget_cell_colours(sc);
    return true;
}

/* Marks a cell of the ring to be drawn again, and the cells around it: their
 * tiles' ragged edges show its colours too. */
static void mark_with_neighbours(Scene *sc, int at, int ring_w, int ring_h)
{
    int r = at / ring_w, k = at % ring_w;
    for (int dr = -1; dr <= 1; dr++) {
        for (int dk = -1; dk <= 1; dk++) {
            int rr = r + dr, kk = k + dk;
            if (rr >= 0 && rr < ring_h && kk >= 0 && kk < ring_w) {
                sc->cell_dirty[rr * ring_w + kk] = true;
            }
        }
    }
}

/* Each visible cell's colours and the ring around them, into sc->cell_ramps
 * and sc->cell_pixels; a cell whose colours changed is marked dirty, with its
 * neighbours. False when the blocks could not grow: the caller then draws
 * flat colours. */
static bool fill_cell_ramps(Scene *sc, const Sim *s, const CameraCells *v, int level)
{
    int ring_w = v->cols + 2, ring_h = v->rows + 2;
    if (!grow_cell_blocks(sc, ring_w * ring_h)) {
        return false;
    }
    const World *w = &s->world;
    for (int r = 0; r < ring_h; r++) {
        for (int k = 0; k < ring_w; k++) {
            /* world_idx wraps: the ring's first row and column lie one cell
             * before the first visible one, which may be the world's far side. */
            int i = world_idx(w, v->first_x + k - 1, v->first_y + r - 1);
            int at = r * ring_w + k;
            GroundPixels *gp = &sc->cell_pixels[at];
            int region = climate_region(w, i, &s->set);
            /* Unchanged since the last redraw: its colours still hold. */
            if (gp->known && gp->level == level && gp->cell == i &&
                gp->terrain == w->terrain[i] &&
                gp->region == region && gp->fertility == w->fertility[i] &&
                gp->water == w->water[i] && gp->snow == w->snow[i]) {
                continue;
            }
            GroundRamp ramp = cell_ramp(s, i, level);
            /* The soil's fertility and water drift a little every tick, which
             * mostly leaves its colours the same to the byte: then nothing
             * needs drawing again, and the edges' colours still hold too. */
            bool same = gp->known && gp->level == level && gp->cell == i &&
                        memcmp(&ramp, &sc->cell_ramps[at], sizeof(ramp)) == 0;
            gp->known = true;
            gp->level = level;
            gp->cell = i;
            gp->terrain = w->terrain[i];
            gp->region = region;
            gp->fertility = w->fertility[i];
            gp->water = w->water[i];
            gp->snow = w->snow[i];
            if (same) {
                continue;
            }
            sc->cell_ramps[at] = ramp;
            for (int step = 0; step < 3; step++) {
                gp->pixel[EDGE_NONE][step] = to_pixel(ramp.c[step]);
            }
            gp->done = 1u << EDGE_NONE; /* the other edges when first needed */
            mark_with_neighbours(sc, at, ring_w, ring_h);
        }
    }
    return true;
}

/* Every cell's tile key, worked out again only when the terrain has changed
 * (in the program, only for a new world). False when memory runs out. */
static bool refresh_keys(Scene *sc, const World *w)
{
    int n = w->w * w->h;
    if (n > sc->keys_capacity) {
        /* Only the first frame, or a larger new world. */
        uint32_t *keys = realloc(sc->keys, (size_t)n * sizeof(uint32_t));
        if (keys == NULL) {
            return false;
        }
        sc->keys = keys;
        uint8_t *terrain = realloc(sc->keys_terrain, (size_t)n);
        if (terrain == NULL) {
            return false;
        }
        sc->keys_terrain = terrain;
        if (sc->prop_count > 0) {
            int16_t *props = realloc(sc->cell_props, (size_t)n * sizeof(int16_t));
            if (props == NULL) {
                return false;
            }
            sc->cell_props = props;
        }
        sc->keys_capacity = n;
        sc->keys_valid = false;
    }
    /* memcmp compares two blocks byte by byte: 0 when they are the same. */
    if (sc->keys_valid && memcmp(sc->keys_terrain, w->terrain, (size_t)n) == 0) {
        return true;
    }
    for (int y = 0; y < w->h; y++) {
        for (int x = 0; x < w->w; x++) {
            sc->keys[y * w->w + x] = tiles_key(w, x, y);
            if (sc->cell_props != NULL) {
                sc->cell_props[y * w->w + x] =
                    (int16_t)props_pick(w, x, y, sc->prop_art, sc->prop_count);
            }
        }
    }
    memcpy(sc->keys_terrain, w->terrain, (size_t)n);
    sc->keys_valid = true;
    return true;
}

/* Every cell the camera sees, as flat colours: the furthest zoom. */
static void draw_flat_cells(Canvas *c, const Camera *cam, const Sim *s,
                            const CameraCells *v, int view_x, int view_y)
{
    const World *w = &s->world;
    int ppc = camera_ppc(cam);
    for (int r = 0; r < v->rows; r++) {
        int y = (v->first_y + r) % w->h;
        for (int k = 0; k < v->cols; k++) {
            int x = (v->first_x + k) % w->w;
            canvas_rect(c, view_x + v->screen_x + k * ppc,
                        view_y + v->screen_y + r * ppc, ppc, ppc,
                        to_pixel(flat_colour(s, y * w->w + x)));
        }
    }
}

/* The drawing of the view's cells, set up once: draw_terrain and
 * redraw_fall_cells each fill in the cell. */
static GroundCell ground_cells_start(const Camera *cam, const Sim *s,
                                     const CameraCells *v, uint64_t water_ms)
{
    const World *w = &s->world;
    GroundCell g = {
        .size = camera_sprite_size(cam),
        .scale = camera_sprite_scale(cam),
        .ring_w = v->cols + 2,
        /* The time of the water's drift step, not of the frame: the layer is
         * redrawn once a step, so a redraw for a tick shows the same water. */
        .time = (float)(water_ms / SCENE_DRIFT_MS * SCENE_DRIFT_MS) / 1000.0f,
        .season = years_season_of(s->tick, s->set.ticks_per_year),
    };
    water_waves(&g, w);
    return g;
}

/*
 * A prop lying on a cell (props.h), drawn into the ground layer: it is
 * coloured from the cell's ground colours and the season, which redraw the
 * cell when they change, so it costs nothing on the frames between. Only at
 * the 16-pixel size: at Far a prop would be a speck of noise.
 */
static void draw_prop(Scene *sc, Canvas *c, const GroundCell *g, int prop)
{
    if (prop == PROP_NONE || g->size != 16) {
        return;
    }
    const PropArt *a = &sc->prop_art[prop];
    if (!props_shows(&sc->cell_ramps[g->ring_at], a)) {
        return;
    }
    Colour colours[PROP_INKS];
    props_colours(&sc->cell_ramps[g->ring_at], a, g->season, colours);
    uint32_t pixels[PROP_INKS];
    for (int k = 0; k < PROP_INKS; k++) {
        pixels[k] = to_pixel(colours[k]);
    }
    int lx, ly;
    props_place(a, g->x, g->y, &lx, &ly);
    canvas_picture(c, a->ink, a->w, a->w, a->h, g->sx + lx * g->scale,
                   g->sy + ly * g->scale, g->scale, false, pixels, whole(c));
}

/* One cell drawn again: its tile, its prop, then its bones when it has a
 * cover, and what it now shows noted, so the next look can tell a change. */
static void draw_cell(Scene *sc, Canvas *c, const GroundCell *g, const TileEntry *tile,
                      int prop, uint32_t cover)
{
    if (tile != NULL) {
        draw_ground_tile(sc, c, g, tile);
    }
    draw_prop(sc, c, g, prop);
    if (cover != 0) {
        draw_bones(sc, c, g, cover);
    }
    sc->cell_cover[g->ring_at] = cover;
}

/* The prop lying on cell i, PROP_NONE when there is none or no props. */
static int prop_of(const Scene *sc, int i)
{
    return sc->cell_props != NULL ? sc->cell_props[i] : PROP_NONE;
}

/* How much of the ground layer a redraw draws again. */
typedef enum {
    REDRAW_ALL,   /* every cell, its colours worked out where they changed */
    REDRAW_CELLS  /* only the dirty cells, and those with water if it drifted */
} Redraw;

/*
 * Every cell the camera sees. With REDRAW_CELLS the view is the one last drawn
 * whole, and only the cells marked dirty are drawn again, and also the cells
 * with water on them when drifted (the water's slow ripple moved on). True
 * when the cells were drawn as tiles, so a later call may redraw only some.
 */
static bool draw_terrain(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                         uint64_t water_ms, int view_x, int view_y, Redraw redraw,
                         bool drifted)
{
    const World *w = &s->world;
    CameraCells v;
    camera_cells(cam, &v);
    int size = camera_sprite_size(cam);
    if (size == 0 || !refresh_keys(sc, w) ||
        (redraw == REDRAW_ALL && !fill_cell_ramps(sc, s, &v, cam->level))) {
        draw_flat_cells(c, cam, s, &v, view_x, view_y);
        return false;
    }
    /* The tiles are kept across zoom changes: a tile is the same picture for
     * the same key and size at any zoom (Close and Normal even share their
     * 16-pixel tiles), and the cache tells sizes apart. Emptying it on each
     * zoom change made every zoom step build its tiles again (115-300 ms of
     * drawing, measured 2026-11-23); the cache's own oldest-first eviction
     * makes room when a zoom needs more. */
    int ppc = camera_ppc(cam);
    GroundCell g = ground_cells_start(cam, s, &v, water_ms);
    for (int r = 0; r < v.rows; r++) {
        g.y = (v.first_y + r) % w->h;
        g.sy = view_y + v.screen_y + r * ppc;
        for (int k = 0; k < v.cols; k++) {
            g.x = (v.first_x + k) % w->w;
            g.sx = view_x + v.screen_x + k * ppc;
            g.ring_at = (r + 1) * g.ring_w + (k + 1);
            int i = g.y * w->w + g.x;
            const TileEntry *tile = tiles_cache_get(&sc->tiles, sc->keys[i], size);
            if (redraw == REDRAW_CELLS && !sc->cell_dirty[g.ring_at] &&
                !(drifted && tile != NULL && tile->has_wet)) {
                continue; /* what was drawn is still right */
            }
            draw_cell(sc, c, &g, tile, prop_of(sc, i), cover_of(sc, s, i, g.ring_at));
        }
    }
    return true;
}

/*
 * Between two ticks, with no drift step and no colour change due, a cell's
 * look can change only where a body falls or has just faded: its bones are
 * hidden while it falls and lies, and show again once it fades (cover_of).
 * Nothing else under the camera changes until the next tick. So instead of
 * looking at every cell of the view (mark_changed_cells and draw_terrain,
 * about 28,000 cells at Far in full HD, every frame while any fall shows),
 * this looks only at the cells of the bodies in the ring of deaths, and draws
 * again those whose look changed, exactly as draw_terrain would: the same
 * pixels for a fraction of the work (the faster drawing study, 2026-12-05).
 */
static void redraw_fall_cells(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                              uint64_t water_ms)
{
    const World *w = &s->world;
    const Pool *p = &s->pool;
    if (p->falls == NULL) {
        return;
    }
    CameraCells v;
    camera_cells(cam, &v);
    int ppc = camera_ppc(cam);
    GroundCell g = ground_cells_start(cam, s, &v, water_ms);
    int written = p->falls_total < FALLS_KEPT ? (int)p->falls_total : FALLS_KEPT;
    for (int f = 0; f < written; f++) {
        const Creature *body = &p->falls[f].body;
        /* The view may show a world smaller than itself more than once: every
         * row and column the cell is drawn at. The % of a negative number is
         * negative in C, so the world's size is added first. */
        int r0 = ((body->y - v.first_y) % w->h + w->h) % w->h;
        int k0 = ((body->x - v.first_x) % w->w + w->w) % w->w;
        int i = body->y * w->w + body->x;
        for (int r = r0; r < v.rows; r += w->h) {
            for (int k = k0; k < v.cols; k += w->w) {
                g.x = body->x;
                g.y = body->y;
                g.sx = v.screen_x + k * ppc;
                g.sy = v.screen_y + r * ppc;
                g.ring_at = (r + 1) * g.ring_w + (k + 1);
                uint32_t cover = cover_of(sc, s, i, g.ring_at);
                if (cover != sc->cell_cover[g.ring_at]) {
                    draw_cell(sc, c, &g, tiles_cache_get(&sc->tiles, sc->keys[i], g.size),
                              prop_of(sc, i), cover);
                }
            }
        }
    }
}

static Colour creature_colour(const Creature *c)
{
    return palette_creature(c->genome.g[GENE_HUE], render_meat_share(c->level));
}

/* How many of its remembered hits a creature took in the last
 * SCENE_SCAR_TICKS ticks. Only the first hits_taken entries of the ring mean
 * anything (see Creature). */
static int recent_hit_count(const Creature *cr, uint64_t tick)
{
    uint32_t kept = cr->hits_taken < HITS_KEPT ? cr->hits_taken : HITS_KEPT;
    int n = 0;
    for (uint32_t k = 0; k < kept; k++) {
        /* Written as an addition: tick - when, on unsigned numbers, would wrap
         * round to a huge number if a hit were ever stamped after tick. */
        uint64_t when = cr->recent_hits[k].tick;
        if (when + SCENE_SCAR_TICKS >= tick) {
            n++;
        }
    }
    return n;
}

/* Where on the canvas the world shows, and whether it shows whole along each
 * axis. A whole axis is not repeated on screen, so a body hanging over its
 * edge must also be drawn on the other side, as the world wraps. */
typedef struct {
    CanvasClip clip;
    bool whole_x, whole_y;
    int world_px_w, world_px_h; /* the whole world's size in screen pixels */
} WorldArea;

static WorldArea world_area(const Camera *cam, int view_x, int view_y)
{
    CameraCells v;
    camera_cells(cam, &v);
    int ppc = camera_ppc(cam);
    int left = v.screen_x > 0 ? v.screen_x : 0;
    int top = v.screen_y > 0 ? v.screen_y : 0;
    int right = v.screen_x + v.cols * ppc;
    int bottom = v.screen_y + v.rows * ppc;
    right = right < cam->view_w ? right : cam->view_w;
    bottom = bottom < cam->view_h ? bottom : cam->view_h;
    WorldArea a;
    a.clip = (CanvasClip){view_x + left, view_y + top, right - left, bottom - top};
    a.world_px_w = cam->world_w * ppc;
    a.world_px_h = cam->world_h * ppc;
    a.whole_x = a.world_px_w <= cam->view_w;
    a.whole_y = a.world_px_h <= cam->view_h;
    return a;
}

/* True when the ground layer was drawn for this view: same size, zoom and
 * place. What else may have changed is for place_ground to find out. */
static bool ground_same_view(const Scene *sc, const Camera *cam)
{
    if (!(sc->ground_valid && sc->ground.w == cam->view_w &&
          sc->ground.h == cam->view_h && sc->ground_zoom == cam->zoom &&
          sc->ground_level == cam->level)) {
        return false;
    }
    /* The same cells at the same pixels: the ground drawn now would be the
     * one in the layer, wherever exactly the camera's centre is. */
    CameraCells v;
    camera_cells(cam, &v);
    const CameraCells *g = &sc->ground_cells;
    return v.first_x == g->first_x && v.first_y == g->first_y && v.cols == g->cols &&
           v.rows == g->rows && v.screen_x == g->screen_x && v.screen_y == g->screen_y;
}

/* Whether the terrain differs from the one the keys were worked out from. */
static bool terrain_changed(const Scene *sc, const World *w)
{
    int n = w->w * w->h;
    return !sc->keys_valid || n > sc->keys_capacity ||
           memcmp(sc->keys_terrain, w->terrain, (size_t)n) != 0;
}

/*
 * Which cells of the view must be drawn again: after a tick, those whose
 * carrion changed; when colours is true (with or without a tick), those whose
 * ground colours changed, with their neighbours. Clears the old marks first.
 */
static void mark_changed_cells(Scene *sc, const Camera *cam, const Sim *s,
                               bool ticked, bool colours)
{
    CameraCells v;
    camera_cells(cam, &v);
    int ring_w = v.cols + 2;
    int cells = ring_w * (v.rows + 2);
    for (int at = 0; at < cells; at++) {
        sc->cell_dirty[at] = false;
    }
    if (colours) {
        /* The blocks are already the view's size: this cannot fail here. */
        fill_cell_ramps(sc, s, &v, cam->level);
    }
    if (!ticked) {
        return;
    }
    const World *w = &s->world;
    for (int r = 0; r < v.rows; r++) {
        int y = (v.first_y + r) % w->h;
        for (int k = 0; k < v.cols; k++) {
            int x = (v.first_x + k) % w->w;
            int at = (r + 1) * ring_w + (k + 1);
            if (cover_of(sc, s, y * w->w + x, at) != sc->cell_cover[at]) {
                sc->cell_dirty[at] = true;
            }
        }
    }
}

/* Draws the view's ground, black around a world smaller than the view, at
 * (x, y). Both callers below need exactly this. True when drawn as tiles. */
static bool draw_ground(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                        uint64_t water_ms, int x, int y)
{
    /* True black around a world smaller than the view. Where the world is,
     * every cell's ground covers it, so nothing needs filling first. */
    CameraCells v;
    camera_cells(cam, &v);
    int ppc = camera_ppc(cam);
    bool covered = v.screen_x <= 0 && v.screen_y <= 0 &&
                   v.screen_x + v.cols * ppc >= cam->view_w &&
                   v.screen_y + v.rows * ppc >= cam->view_h;
    if (!covered) {
        canvas_rect(c, x, y, cam->view_w, cam->view_h, canvas_rgb(0, 0, 0));
    }
    return draw_terrain(sc, c, cam, s, water_ms, x, y, REDRAW_ALL, false);
}

/*
 * The ground into the frame, redrawn only where something in it has changed.
 * A new view draws it all. On the same view: a tick redraws the cells whose
 * carrion changed, and at most once a SCENE_COLOUR_MS those whose soil colour
 * changed (a change that slow is never seen); a new terrain draws it all; a
 * drift step redraws the cells with water. The World zoom's flat colours are
 * cheap, and redrawn whole on each tick, as before.
 * The layer goes into the frame darkened by keep / 256 (the night's first
 * pass, scene_draw_world); true when it did. False only when memory ran out
 * and the ground was drawn straight into the frame, not darkened.
 */
static bool place_ground(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                         uint64_t water_ms, int view_x, int view_y, int keep)
{
    uint64_t drift = water_ms / SCENE_DRIFT_MS;
    bool ticked = sc->ground_tick != s->tick;
    bool drifted = sc->ground_drift_step != drift;
    /* Unsigned: water_ms below the last refresh (a test going back in time)
     * is a new clock, and refreshes too. */
    bool due = water_ms < sc->ground_colour_ms ||
               water_ms - sc->ground_colour_ms >= SCENE_COLOUR_MS;
    /* A new season recolours every prop's green and flowers: the whole layer
     * is drawn again, four times a year. Without props, never. */
    int season = years_season_of(s->tick, s->set.ticks_per_year);
    bool season_turned = sc->prop_count > 0 && season != sc->ground_season;
    if (ground_same_view(sc, cam) && sc->ground_tiled && !season_turned) {
        /* A tick inside the second leaves its colour change for later; it is
         * remembered, so it still shows if no tick follows (paused, or the
         * world over). */
        if (ticked && !due) {
            sc->ground_colours_pending = true;
        }
        bool colours = (ticked || sc->ground_colours_pending) && due;
        /* While a body falls, or the frame after the last one faded, its
         * cell's bones may change between ticks: look again (cover_of). */
        bool recheck = ticked || sc->falls_showing > 0 || sc->falls_showed > 0;
        if (!recheck && !drifted && !colours) {
            canvas_copy_darkened(c, &sc->ground, view_x, view_y, keep);
            return true;
        }
        if (!ticked && !drifted && !colours) {
            redraw_fall_cells(sc, &sc->ground, cam, s, water_ms);
            canvas_copy_darkened(c, &sc->ground, view_x, view_y, keep);
            return true;
        }
        if (!(ticked && terrain_changed(sc, &s->world))) {
            mark_changed_cells(sc, cam, s, recheck, colours);
            if (colours) {
                sc->ground_colour_ms = water_ms;
                sc->ground_colours_pending = false;
            }
            draw_terrain(sc, &sc->ground, cam, s, water_ms, 0, 0, REDRAW_CELLS, drifted);
            sc->ground_tick = s->tick;
            sc->ground_drift_step = drift;
            canvas_copy_darkened(c, &sc->ground, view_x, view_y, keep);
            return true;
        }
    } else if (ground_same_view(sc, cam) && !ticked) {
        /* Flat colours (the World zoom): no water moves, so only a tick. */
        canvas_copy_darkened(c, &sc->ground, view_x, view_y, keep);
        return true;
    }
    /* Out of memory for the layer: draw straight into the frame instead. */
    bool same_size = sc->ground.w == cam->view_w && sc->ground.h == cam->view_h;
    if (!same_size && !canvas_resize(&sc->ground, cam->view_w, cam->view_h)) {
        sc->ground_valid = false;
        draw_ground(sc, c, cam, s, water_ms, view_x, view_y);
        return false; /* drawn straight into the frame: not darkened */
    }
    sc->ground_tiled = draw_ground(sc, &sc->ground, cam, s, water_ms, 0, 0);
    sc->ground_valid = true;
    sc->ground_tick = s->tick;
    sc->ground_drift_step = drift;
    sc->ground_colour_ms = water_ms;
    sc->ground_colours_pending = false;
    sc->ground_zoom = cam->zoom;
    sc->ground_level = cam->level;
    sc->ground_season = season;
    camera_cells(cam, &sc->ground_cells);
    canvas_copy_darkened(c, &sc->ground, view_x, view_y, keep);
    return true;
}

/* ---- What moves over the ground every frame: the overlays ---- */

/* The overlays' clock in seconds, at the start of its step. It goes round once
 * an hour, so the float keeps whole steps exact for the sines: an hour of
 * steps is 36,000, far inside a float's 24 bits. */
static float ambient_seconds(uint64_t water_ms)
{
    return (float)((water_ms / SCENE_AMBIENT_MS) % 36000u) * 0.1f;
}

/* sin of an angle in radians, from the table. */
static float sine_of(const Scene *sc, float radians)
{
    return sine_at(sc, radians * SINE_PER_RADIAN);
}

/* Rounds to the nearest whole number, halves away from zero, as v9's
 * Math.round does for these small numbers within a pixel. */
static int round_to_int(float f)
{
    return f >= 0.0f ? (int)(f + 0.5f) : -(int)(-f + 0.5f);
}

/* What the overlays need about the frame. */
typedef struct {
    CanvasClip clip; /* where the world shows on the canvas */
    float t;         /* the overlays' clock, in seconds */
    int size, scale;
    int rain_frame;
    uint32_t glint, glint_shadow, foam, foam_shadow;
    /* The night's first pass, done on the overlays' colours as they are
     * written when the ground came into the frame already darkened
     * (scene_draw_world); 256 when not. */
    int keep;
    /* The last colour darkened and what it became ({in, out}): neighbouring
     * overlay pixels mostly share a colour, so most need no darkening of
     * their own. It sits outside the Overlay, which is handed round as
     * const. */
    uint32_t *dark_memo;
} Overlay;

/* One pixel of an overlay at tile pixel (lx, ly) of the cell drawn at (sx, sy).
 * Most fall inside the clip at scale 1: those are written straight into the
 * pixels, as there are thousands a frame; the rest go through the clipped
 * drawing. o->clip lies inside the canvas, so inside it is inside both. */
static inline void overlay_pixel(Canvas *c, const Overlay *o, int sx, int sy, int lx, int ly,
                          uint32_t colour)
{
    int x = sx + lx * o->scale, y = sy + ly * o->scale;
    if (o->keep != 256) {
        if (colour != o->dark_memo[0]) {
            o->dark_memo[0] = colour;
            o->dark_memo[1] = canvas_darken_pixel(colour, o->keep);
        }
        colour = o->dark_memo[1];
    }
    if (o->scale == 1 && x >= o->clip.x && y >= o->clip.y &&
        x < o->clip.x + o->clip.w && y < o->clip.y + o->clip.h) {
        c->px[y * c->w + x] = colour;
        return;
    }
    canvas_pixel(c, x, y, o->scale, colour, o->clip);
}

/*
 * Glints (v9:540): on even rows of open water, runs of 5 pixels drifting 6
 * pixels a second, a run lit where its hash is above 0.93 and its own slow
 * wave is up. Coordinates are the world's, in pixels of the tile size.
 */
static void draw_glints(const Scene *sc, Canvas *c, const Overlay *o, const TileEntry *tile,
                        int x, int y, int sx, int sy)
{
    int size = o->size;
    float drift = o->t * 6.0f;
    int ax0 = x * size;
    /* The runs crossing this tile are the same on every row: worked out once
     * here rather than per row (the faster drawing study, 2026-12-06; the
     * same sums, so the same runs). */
    int first = (int)floorf(((float)ax0 + drift) / 5.0f);
    int last = (int)floorf(((float)(ax0 + size - 1) + drift) / 5.0f);
    for (int ly = 0; ly < size; ly++) {
        int ay = y * size + ly;
        if ((ay & 1) != 0) {
            continue;
        }
        int gy = ay >> 1; /* >> 1 halves, as v9's does */
        for (int gx = first; gx <= last; gx++) {
            if (gfx_hash(gx, gy, 5) <= 0.93f ||
                sine_of(sc, o->t * 2.0f + gfx_hash(gx, gy, 6) * 6.0f) <= 0.2f) {
                continue;
            }
            /* The run's pixels: floor((ax + drift) / 5) == gx. */
            int from = (int)ceilf((float)(5 * gx) - drift) - ax0;
            int to = (int)ceilf((float)(5 * gx + 5) - drift) - ax0; /* one past */
            from = from < 0 ? 0 : from;
            to = to > size ? size : to;
            for (int lx = from; lx < to; lx++) {
                int at = ly * size + lx;
                if ((tile->ink[at] & TILE_INK_WET) == 0) {
                    continue;
                }
                unsigned edge = TILE_EDGE(tile->code[at]);
                if (edge == EDGE_NONE || edge == EDGE_SHADOW) {
                    overlay_pixel(c, o, sx, sy, lx, ly,
                                  edge == EDGE_NONE ? o->glint : o->glint_shadow);
                }
            }
        }
    }
}

/* Foam on water touching land, coming and going in a slow wave (v9:543). */
static void draw_foam(const Scene *sc, Canvas *c, const Overlay *o, const TileEntry *tile,
                      int x, int y, int sx, int sy)
{
    int size = o->size;
    for (int k = 0; k < tile->foams; k++) {
        int at = tile->foam[k];
        int lx = at % size, ly = at / size;
        int ax = x * size + lx, ay = y * size + ly;
        if (sine_of(sc, o->t * 2.5f + (float)(ax + ay) * 0.35f) > 0.1f) {
            bool shadow = TILE_EDGE(tile->code[at]) == EDGE_SHADOW;
            overlay_pixel(c, o, sx, sy, lx, ly, shadow ? o->foam_shadow : o->foam);
        }
    }
}

/* Whether a tile's pixel shows soil. */
static bool pixel_is_soil(const TileEntry *tile, int size, int lx, int ly)
{
    return tiles_key_class(tile->key, (int)TILE_SOURCE(tile->code[ly * size + lx])) ==
           CLASS_SOIL;
}

/*
 * Grass tufts (v9:553): round(fertility * 3) per soil cell, placed by hash, each
 * five pixels of light grass swaying with a slow wave. Only where the tile shows
 * soil at the tuft and two pixels below it. The count is the plan's call. The
 * row is my choice: 2 + hash * (size - 4), where v9 has 2 + hash * 14, so at
 * the 16-pixel size the tuft's lowest row is 13, not 15, and the pixel two
 * below it stays in the same tile; reading the tile below would need its key
 * looked up for every tuft. The 8-pixel size scales the same way.
 */
static void draw_tufts(Scene *sc, Canvas *c, const Overlay *o, const Sim *s,
                       const TileEntry *tile, int x, int y, int sx, int sy, int ring_at)
{
    const World *w = &s->world;
    int i = y * w->w + x;
    int count = round_to_int(w->fertility[i] * 3.0f);
    if (count <= 0) {
        return;
    }
    count = count > 3 ? 3 : count;
    int size = o->size;
    uint32_t light = edge_pixel(&sc->cell_pixels[ring_at], &sc->cell_ramps[ring_at],
                                EDGE_GRASS_SPECK, 2);
    for (int n = 0; n < count; n++) {
        int lx = 1 + (int)(gfx_hash(x, y, 20 + n) * (float)(size - 2));
        int ly = 2 + (int)(gfx_hash(x, y, 30 + n) * (float)(size - 4));
        if (!pixel_is_soil(tile, size, lx, ly) || !pixel_is_soil(tile, size, lx, ly + 2)) {
            continue;
        }
        int ax = x * size + lx;
        int sway = round_to_int(sine_of(sc, o->t * 1.6f + (float)ax * 0.15f) * 0.8f);
        overlay_pixel(c, o, sx, sy, lx - 1, ly, light);
        overlay_pixel(c, o, sx, sy, lx + 1, ly, light);
        overlay_pixel(c, o, sx, sy, lx + sway, ly - 1, light);
        overlay_pixel(c, o, sx, sy, lx - 1 + sway, ly - 2, light);
        overlay_pixel(c, o, sx, sy, lx + 1 + sway, ly - 2, light);
    }
}

/* Rain streaks over a cell, kept inside the world's area. */
static void draw_rain(Scene *sc, Canvas *c, const Overlay *o, int x, int y, int sx,
                      int sy)
{
    int z = o->size == 16 ? 0 : 1;
    const uint16_t *rows = sc->rain[z][tiles_variant(x, y)][o->rain_frame];
    uint32_t colour = to_pixel(PALETTE_RAIN);
    for (int j = 0; j < o->size; j++) {
        /* A streak is a few bits a row: skip the empty rows at once. */
        for (unsigned bits = rows[j]; bits != 0; bits &= bits - 1) {
            /* bits & (bits - 1) clears the lowest set bit; __builtin_ctz
             * would find it faster, but is not plain C, so count instead. */
            int bit = 0;
            while (((bits >> bit) & 1u) == 0) {
                bit++;
            }
            /* Column i of a row is bit (size - 1 - i), as canvas_mask reads it. */
            overlay_pixel(c, o, sx, sy, o->size - 1 - bit, j, colour);
        }
    }
}

static WorldArea world_area(const Camera *cam, int view_x, int view_y);

/* The underwater overlays' colours: the light that falls through the surface
 * and the plankton's specks. */
static const Colour SEA_LIGHT = {176, 232, 214};
static const Colour PLANKTON_SPECK = {196, 232, 176};

/*
 * A patch of light drifting over the sea floor, on a few water cells (picked
 * by a hash of the cell, so the same cells every time): a wide soft ellipse,
 * about three cells across, its middle wandering a cell or so in slow sines of
 * the overlays' clock, its light swelling and fading. Soft at the edge because
 * it is two ellipses, the inner one adding light over the outer.
 */
static void draw_sea_light(const Scene *sc, Canvas *c, const Overlay *o, int x, int y,
                           int sx, int sy)
{
    float h = gfx_hash(x, y, 41);
    if (h >= SCENE_SEA_LIGHT_SHARE) {
        return;
    }
    float phase = gfx_hash(x, y, 42) * 6.2831853f;
    float span = (float)(o->size * o->scale); /* the cell's width on the canvas */
    float wander_x = sine_of(sc, o->t * 0.11f + phase) * 1.2f;
    float wander_y = sine_of(sc, o->t * 0.08f + phase * 1.7f) * 0.7f;
    int cx = sx + round_to_int(span * (0.5f + wander_x));
    int cy = sy + round_to_int(span * (0.5f + wander_y));
    /* Swells from a quarter of its light to all of it, and back. */
    float swell = 0.625f + 0.375f * sine_of(sc, o->t * 0.3f + phase * 2.3f);
    int keep = round_to_int((float)SCENE_SEA_LIGHT_KEEP * swell * 0.5f);
    uint32_t light = to_pixel(SEA_LIGHT);
    canvas_mix_ellipse(c, cx, cy, round_to_int(span * 1.5f), round_to_int(span * 0.8f),
                       light, keep, o->clip);
    canvas_mix_ellipse(c, cx, cy, round_to_int(span * 0.9f), round_to_int(span * 0.45f),
                       light, keep, o->clip);
}

/*
 * Plankton seen from below (the levels design, 5.3): faint specks on a deep
 * cell, one for each PLANKTON_STEP it holds (at most four), each at its own
 * hashed place drifting slowly across the cell and wrapping round it, so the
 * thick patches of the sea's food can be seen.
 */
static void draw_plankton(const Scene *sc, Canvas *c, const Overlay *o, const World *w,
                          int x, int y, int sx, int sy)
{
    int i = y * w->w + x;
    int count = (int)(w->plankton[i] / PLANKTON_STEP);
    count = count > 4 ? 4 : count;
    int size = o->size;
    uint32_t colour = to_pixel(PLANKTON_SPECK);
    for (int n = 0; n < count; n++) {
        float phase = gfx_hash(x, y, 50 + n);
        /* Half a pixel a second sideways, a slow bob up and down. */
        float drift = o->t * 0.5f + phase * (float)size;
        /* Whole turns of the cell taken off: the speck wraps round in it. The
         * int conversion drops the fraction, rounding down for these positive
         * numbers. */
        int lx = (int)drift % size;
        int ly = (int)(gfx_hash(x, y, 60 + n) * (float)(size - 2)) + 1 +
                 round_to_int(sine_of(sc, o->t * 0.7f + phase * 6.2831853f));
        ly = ly < 0 ? 0 : (ly >= size ? size - 1 : ly);
        overlay_pixel(c, o, sx, sy, lx, ly, colour);
    }
}

/* Shoals' glitter (the livelier hunting design, 5.3). */
static const Colour SHOAL_GLINT = {226, 240, 244};

/*
 * A shoal on one deep cell: one to three bright specks by how much fish it
 * holds, each at its own hashed place, wandering slowly round the cell and
 * flashing on and off on the overlays' clock, so a thick shoal twinkles and a
 * thin one barely shows. Drawn at every tile zoom, Far included, where a
 * speck is one pixel: the shoals are what a sea hunter is seen to chase.
 */
static void draw_shoal(const Scene *sc, Canvas *c, const Overlay *o, float fish, int x, int y,
                       int sx, int sy)
{
    /* 0.1 .. 1 of fish gives 1 .. 3 specks; the int conversion rounds down. */
    int count = 1 + (int)(fish * 2.5f);
    count = count > 3 ? 3 : count;
    int size = o->size;
    uint32_t colour = to_pixel(SHOAL_GLINT);
    for (int n = 0; n < count; n++) {
        float phase = gfx_hash(x, y, 80 + n);
        if (sine_of(sc, o->t * 3.0f + phase * 6.2831853f) < 0.1f) {
            continue; /* this speck is between flashes */
        }
        float wander = sine_of(sc, o->t * 0.4f + phase * 4.0f);
        int lx = (int)(phase * (float)(size - 2)) + 1 + round_to_int(wander);
        int ly = (int)(gfx_hash(x, y, 90 + n) * (float)(size - 2)) + 1;
        lx = lx < 0 ? 0 : (lx >= size ? size - 1 : lx);
        overlay_pixel(c, o, sx, sy, lx, ly, colour);
    }
}

/* Every visible deep cell's shoal, on the surface or underwater. */
static void draw_shoals(const Scene *sc, Canvas *c, const Overlay *o, const Camera *cam,
                        const World *w, int view_x, int view_y)
{
    CameraCells v;
    camera_cells(cam, &v);
    int ppc = camera_ppc(cam);
    for (int r = 0; r < v.rows; r++) {
        int y = (v.first_y + r) % w->h;
        int sy = view_y + v.screen_y + r * ppc;
        const float *row = &w->fish[y * w->w];
        for (int k = 0; k < v.cols; k++) {
            int x = (v.first_x + k) % w->w;
            /* Fish are 0 off deep water, so this also skips the land. */
            if (row[x] >= FISH_SHOWN) {
                draw_shoal(sc, c, o, row[x], x, y, view_x + v.screen_x + k * ppc, sy);
            }
        }
    }
}

/* The overlays of the underwater level: light on the floor and plankton, at
 * the two 16-pixel zooms only (at Far they would cost the most and show the
 * least). No glints, foam, grass or rain: those are the surface's. */
static void draw_sea_overlays(Scene *sc, Canvas *c, const Overlay *o, const Camera *cam,
                              const Sim *s, int view_x, int view_y)
{
    if (o->size != 16) {
        return;
    }
    const World *w = &s->world;
    CameraCells v;
    camera_cells(cam, &v);
    int ppc = camera_ppc(cam);
    for (int r = 0; r < v.rows; r++) {
        int y = (v.first_y + r) % w->h;
        int sy = view_y + v.screen_y + r * ppc;
        for (int k = 0; k < v.cols; k++) {
            int x = (v.first_x + k) % w->w;
            int sx = view_x + v.screen_x + k * ppc;
            int terrain = w->terrain[y * w->w + x];
            if (terrain == TERRAIN_WATER) {
                draw_plankton(sc, c, o, w, x, y, sx, sy);
            }
            if (terrain == TERRAIN_WATER || terrain == TERRAIN_SHALLOW) {
                draw_sea_light(sc, c, o, x, y, sx, sy);
            }
        }
    }
}

/* The sky's wind (the air half's talk, 2026-11-21): the world has no wind, so
 * it is the drawing's own, one direction per world from its rain seed, and the
 * clouds drift with it at SCENE_WIND_CELLS cells a second. The drift is worked
 * out in double from the window's millisecond clock, so it never jumps when a
 * float clock would wrap. */
static void sky_drift(const World *w, uint64_t water_ms, double *dx, double *dy)
{
    float angle = gfx_hash((int)(w->rain_seed & 0x7fff), (int)((w->rain_seed >> 15) & 0x7fff),
                           73) * 6.2831853f;
    double cells = (double)water_ms / 1000.0 * SCENE_WIND_CELLS;
    *dx = fmod(cells * cos((double)angle), (double)w->w);
    *dy = fmod(cells * sin((double)angle), (double)w->h);
    /* fmod keeps the sign of what it divides: brought into 0..w and 0..h. */
    if (*dx < 0.0) {
        *dx += (double)w->w;
    }
    if (*dy < 0.0) {
        *dy += (double)w->h;
    }
}

/* One cloud, if the cell of the cloud field (x, y) holds one, its middle at
 * (sx, sy) on the canvas (already moved by the wind). More cells hold one
 * where it rains: a cloud is there when its hash is under the share for the
 * rain below it, and it fades in over the last SCENE_CLOUD_FADE of that share,
 * so a cloud drifting into rain thickens instead of popping in. */
static void draw_cloud(const Scene *sc, Canvas *c, const Overlay *o, int x, int y,
                       int sx, int sy, float rain)
{
    float share = SCENE_CLOUD_SHARE + SCENE_CLOUD_RAIN_SHARE * rain;
    float h = gfx_hash(x, y, 71);
    if (h >= share) {
        return;
    }
    float fade = (share - h) / SCENE_CLOUD_FADE;
    if (fade > 1.0f) {
        fade = 1.0f;
    }
    float phase = gfx_hash(x, y, 72) * 6.2831853f;
    float span = (float)(o->size * o->scale);
    float swell = 0.7f + 0.3f * sine_of(sc, o->t * 0.12f + phase * 2.1f);
    /* Rain clouds are thicker as well as more. */
    float thick = 1.0f + SCENE_CLOUD_RAIN_THICK * rain;
    int keep = round_to_int((float)SCENE_CLOUD_KEEP * swell * 0.5f * fade * thick);
    if (keep <= 0) {
        return;
    }
    /* Four overlapping puffs, each faint: where they overlap the cloud is
     * whiter, so its edge fades in steps instead of one hard oval. The puffs'
     * places come from the field cell's hash, so every cloud has its own shape
     * and keeps it as it drifts. */
    uint32_t white = to_pixel(WHITE);
    float lean = gfx_hash(x, y, 74) - 0.5f; /* -0.5..0.5: which side is fuller */
    canvas_mix_ellipse(c, sx, sy, round_to_int(span * 2.8f), round_to_int(span * 1.0f), white,
                       keep / 2, o->clip);
    canvas_mix_ellipse(c, sx + round_to_int(span * lean), sy, round_to_int(span * 2.0f),
                       round_to_int(span * 0.75f), white, keep / 2, o->clip);
    canvas_mix_ellipse(c, sx - round_to_int(span * (0.9f - lean)),
                       sy - round_to_int(span * 0.25f), round_to_int(span * 1.1f),
                       round_to_int(span * 0.55f), white, keep / 2, o->clip);
    canvas_mix_ellipse(c, sx + round_to_int(span * (0.8f + lean)),
                       sy - round_to_int(span * 0.35f), round_to_int(span * 1.2f),
                       round_to_int(span * 0.6f), white, keep / 2, o->clip);
}

/* The overlays of the sky level: clouds drifting with the wind, at the two
 * 16-pixel zooms only, as for the sea. No glints, foam, grass or rain: those
 * are the surface's. The cloud field is the world's grid moved by the wind;
 * each visible cell asks which field cell is over it, and the loop reaches
 * SCENE_CLOUD_REACH cells past the view so a wide cloud whose middle is just
 * outside still shows its edge. */
static void draw_sky_overlays(Scene *sc, Canvas *c, const Overlay *o, const Camera *cam,
                              const World *w, uint64_t water_ms, int view_x, int view_y)
{
    if (o->size != 16) {
        return;
    }
    CameraCells v;
    camera_cells(cam, &v);
    int ppc = camera_ppc(cam);
    double dx, dy;
    sky_drift(w, water_ms, &dx, &dy);
    /* Whole cells of drift pick the field cell; the rest moves it on screen. */
    int shift_x = (int)dx, shift_y = (int)dy;
    int part_x = (int)((dx - (double)shift_x) * (double)ppc);
    int part_y = (int)((dy - (double)shift_y) * (double)ppc);
    const int reach = SCENE_CLOUD_REACH;
    for (int r = -reach; r < v.rows + reach; r++) {
        /* + w->h * 2 keeps the sum positive before %: C's % of a negative
         * number is negative. */
        int y = ((v.first_y + r) % w->h + w->h) % w->h;
        int fy = ((y - shift_y) % w->h + w->h) % w->h;
        int sy = view_y + v.screen_y + r * ppc + part_y;
        for (int k = -reach; k < v.cols + reach; k++) {
            int x = ((v.first_x + k) % w->w + w->w) % w->w;
            int fx = ((x - shift_x) % w->w + w->w) % w->w;
            float rain = w->rain[y * w->w + x];
            int sx = view_x + v.screen_x + k * ppc + part_x;
            draw_cloud(sc, c, o, fx, fy, sx + ppc / 2, sy + ppc / 2, rain);
        }
    }
}

/* Everything that moves over the ground layer, cell by visible cell: rain, water
 * glints, foam and grass tufts. Not at the World zoom, whose flat colours have
 * no room for them (its rain is a veil in the colour). */
static void draw_overlays(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                          uint64_t water_ms, int view_x, int view_y, int keep)
{
    int size = camera_sprite_size(cam);
    /* The colours in cell_pixels belong to the layer as last drawn whole. */
    if (size == 0 || !sc->ground_valid || !sc->ground_tiled) {
        return;
    }
    /* Starts on a colour no pixel has (a pixel's top byte is 0xFF). */
    uint32_t dark_memo[2] = {0, canvas_darken_pixel(0, keep < 0 ? 0 : (keep > 256 ? 256 : keep))};
    Overlay o = {
        .clip = world_area(cam, view_x, view_y).clip,
        .t = ambient_seconds(water_ms),
        .size = size,
        .scale = camera_sprite_scale(cam),
        .rain_frame = scene_ambient_frame(water_ms) % TILE_RAIN_FRAMES,
        .glint = to_pixel(RAMP_GLINT),
        .glint_shadow = to_pixel(ramp_shade(RAMP_GLINT, -0.35f)),
        .foam = to_pixel(RAMP_FOAM),
        .foam_shadow = to_pixel(ramp_shade(RAMP_FOAM, -0.35f)),
        /* Within 0..256, as canvas_darken_pixel needs. */
        .keep = keep < 0 ? 0 : (keep > 256 ? 256 : keep),
        .dark_memo = dark_memo,
    };
    if (cam->level == LEVEL_UNDERWATER) {
        draw_sea_overlays(sc, c, &o, cam, s, view_x, view_y);
        draw_shoals(sc, c, &o, cam, &s->world, view_x, view_y);
        return;
    }
    if (cam->level == LEVEL_SKY) {
        draw_sky_overlays(sc, c, &o, cam, &s->world, water_ms, view_x, view_y);
        return;
    }
    const World *w = &s->world;
    CameraCells v;
    camera_cells(cam, &v);
    int ppc = camera_ppc(cam);
    int ring_w = v.cols + 2;
    for (int r = 0; r < v.rows; r++) {
        int y = (v.first_y + r) % w->h;
        int sy = view_y + v.screen_y + r * ppc;
        for (int k = 0; k < v.cols; k++) {
            int x = (v.first_x + k) % w->w;
            int sx = view_x + v.screen_x + k * ppc;
            int i = y * w->w + x;
            const TileEntry *tile = tiles_cache_get(&sc->tiles, sc->keys[i], size);
            if (tile == NULL) {
                continue;
            }
            if (tile->has_wet) {
                draw_glints(sc, c, &o, tile, x, y, sx, sy);
                draw_foam(sc, c, &o, tile, x, y, sx, sy);
            }
            if (w->terrain[i] == TERRAIN_SOIL) {
                draw_tufts(sc, c, &o, s, tile, x, y, sx, sy, (r + 1) * ring_w + (k + 1));
            }
            if (rain_shows(w, i, tiles_variant(x, y))) {
                draw_rain(sc, c, &o, x, y, sx, sy);
            }
        }
    }
    draw_shoals(sc, c, &o, cam, w, view_x, view_y);
}

/* ---- Trees and bodies, back to front ---- */

/* Where copies of something drawn at one place also show: along an axis where
 * the whole world fits, one world to either side, as the world wraps. Fills
 * dx and dy (in screen pixels) and returns how many, the place itself first. */
static int copy_offsets(const WorldArea *a, int dx[9], int dy[9])
{
    int n = 0;
    dx[n] = 0;
    dy[n] = 0;
    n++;
    for (int oy = -1; oy <= 1; oy++) {
        for (int ox = -1; ox <= 1; ox++) {
            if ((ox == 0 && oy == 0) || (ox != 0 && !a->whole_x) ||
                (oy != 0 && !a->whole_y)) {
                continue;
            }
            dx[n] = ox * a->world_px_w;
            dy[n] = oy * a->world_px_h;
            n++;
        }
    }
    return n;
}

/* ---- Bodies: pictures from the cache, in their family's colours ---- */

/* How much light a body's shadow keeps, out of 256: v9's 0.55, as a tree's. */
#define BODY_SHADOW_KEEP 141

/* Which picture size a zoom level draws: Close draws the Normal pictures twice
 * as large (one pixel of art is then the same size on the ground and on a
 * body), Far its own half-size silhouettes. */
static int zoom_base(const Camera *cam)
{
    return cam->zoom == CAMERA_FAR ? SPRITE_BASE_FAR : SPRITE_BASE_NORMAL;
}

/* A creature's body at a picture size; a newborn, while it pops in, at the
 * smallest size level, as the old two-step pop drew it small. */
static SpriteBody creature_body(const Creature *cr, const Sim *s, const AnimPose *p,
                                int base)
{
    SpriteBody b = sprite_body(cr, &s->set, base);
    if (p != NULL && p->pop < 0.5f) {
        b.k_level = 0;
    }
    if (p != NULL) {
        /* The cast: an ART_FACING_ value, under 3. */
        b.facing = (uint8_t)p->facing;
        /* Its posture (step 2), but not at Far, where a body is a few pixels
         * and every posture would be one more picture to keep. */
        if (base != SPRITE_BASE_FAR) {
            b.shape = p->shape;
        }
        /* A young one is drawn smaller (the cast: a level under 8). */
        b.k_level = (uint8_t)(b.k_level > p->shrink ? b.k_level - p->shrink : 0);
    }
    return b;
}

/* The pool slot's colours, made again only when the slot holds another
 * creature or its species changed (a family's species can change with size). */
static const SpritePalette *slot_palette(Scene *sc, const Creature *cr, int slot,
                                         int species, float grey)
{
    /* Greyed with age in four steps (step 2), so a palette is made again
     * only when an old animal crosses one. */
    int step = (int)(grey * 3.0f + 0.5f);
    step = step < 0 ? 0 : (step > 3 ? 3 : step);
    if (sc->palette_species[slot] != species || sc->palette_id[slot] != cr->id ||
        sc->palette_grey[slot] != step) {
        sprite_palette(&sc->palettes[slot], species, cr->genome.g[GENE_HUE]);
        if (step > 0) {
            SpritePalette plain = sc->palettes[slot];
            sprite_palette_grey(&sc->palettes[slot], &plain, (float)step / 3.0f);
        }
        sc->palette_species[slot] = (uint8_t)species;
        sc->palette_id[slot] = cr->id;
        sc->palette_grey[slot] = (uint8_t)step; /* 0 to 3 */
    }
    return &sc->palettes[slot];
}

/* What one body is drawn with: its picture, its colours, and where its ground
 * point lands on the canvas. */
typedef struct {
    SpritePicture pic;
    const SpritePalette *palette;
    int foot_x, foot_y;
    int scale;
    bool flip;
    float eyes;  /* 1 open, 0.4 half shut, 0 shut */
    int keep;    /* 256ths of its own colour kept; the rest is what is under it */
} BodyDraw;

/* The canvas column of picture column gx: flipped about the ground point when
 * facing left (v9:453), so a body turns round where it stands. */
static int body_column(const BodyDraw *d, int gx)
{
    int lx = d->flip ? 2 * d->pic.ox - 1 - gx : gx;
    return d->foot_x + (lx - d->pic.ox) * d->scale;
}

static int body_row(const BodyDraw *d, int gy)
{
    return d->foot_y + (gy - d->pic.oy) * d->scale;
}

/* The canvas box the picture's ink covers; right and bottom are one past. */
static void body_box(const BodyDraw *d, int *left, int *top, int *right, int *bottom)
{
    int a = body_column(d, d->pic.x0), b = body_column(d, d->pic.x1 - 1);
    *left = a < b ? a : b;
    *right = (a > b ? a : b) + d->scale;
    *top = body_row(d, d->pic.y0);
    *bottom = body_row(d, d->pic.y1 - 1) + d->scale;
}

/* One picture pixel of the body moved by (dx, dy), inside clip. */
static void body_pixel(Canvas *c, const BodyDraw *d, int gx, int gy, int dx, int dy,
                       uint32_t colour, CanvasClip clip)
{
    canvas_mix_rect_clip(c, body_column(d, gx) + dx, body_row(d, gy) + dy, d->scale,
                         d->scale, colour, d->keep, clip);
}

/* The picture's ink, moved by (dx, dy). Written straight into the pixels when
 * it lies wholly inside, as there are hundreds of bodies. */
static void paint_body(Canvas *c, const BodyDraw *d, int dx, int dy, CanvasClip clip)
{
    const SpritePicture *p = &d->pic;
    if (p->x1 <= p->x0) {
        return; /* an empty picture */
    }
    int left, top, right, bottom;
    body_box(d, &left, &top, &right, &bottom);
    left += dx;
    right += dx;
    top += dy;
    bottom += dy;
    if (right <= clip.x || bottom <= clip.y || left >= clip.x + clip.w ||
        top >= clip.y + clip.h) {
        return;
    }
    /* A body seen through water mixes each pixel with the one under it, so
     * it takes the slower, careful path. */
    bool fits = left >= clip.x && top >= clip.y && right <= clip.x + clip.w &&
                bottom <= clip.y + clip.h && left >= 0 && top >= 0 && right <= c->w &&
                bottom <= c->h;
    bool inside = d->keep >= 256 && fits;
    int scale = d->scale;
    /* Across the picture, the canvas moves scale pixels a column, or back. */
    int step = d->flip ? -scale : scale;
    const uint32_t *colours = d->palette->ink;
    if (inside && scale == 1) {
        /* At Normal and Far a picture pixel is one canvas pixel: written
         * straight along the row, without the block loops below (most bodies
         * of a frame, 2026-12-06). The same pixels. */
        for (int gy = p->y0; gy < p->y1; gy++) {
            const uint8_t *row = p->ink + gy * p->w;
            uint32_t *out = c->px + (body_row(d, gy) + dy) * c->w + body_column(d, p->x0) + dx;
            for (int gx = p->x0; gx < p->x1; gx++, out += step) {
                uint8_t k = row[gx];
                if (k != INK_NONE) {
                    *out = colours[k];
                }
            }
        }
        return;
    }
    if (fits && scale == 1 && d->keep < 256) {
        /* A body seen from the next level, mixed with what is under it (in
         * the sky every body on the ground, hundreds a frame): each pixel
         * mixed right here, as canvas_mix_rect_clip would mix its one pixel,
         * without a call and a clip for each (2026-12-06). */
        int keep = d->keep < 0 ? 0 : d->keep;
        for (int gy = p->y0; gy < p->y1; gy++) {
            const uint8_t *row = p->ink + gy * p->w;
            uint32_t *out = c->px + (body_row(d, gy) + dy) * c->w + body_column(d, p->x0) + dx;
            for (int gx = p->x0; gx < p->x1; gx++, out += step) {
                uint8_t k = row[gx];
                if (k != INK_NONE) {
                    *out = canvas_mix_pixel(*out, colours[k], keep);
                }
            }
        }
        return;
    }
    for (int gy = p->y0; gy < p->y1; gy++) {
        const uint8_t *row = p->ink + gy * p->w;
        int py = body_row(d, gy) + dy;
        int px = body_column(d, p->x0) + dx;
        for (int gx = p->x0; gx < p->x1; gx++, px += step) {
            uint8_t k = row[gx];
            if (k == INK_NONE) {
                continue;
            }
            if (!inside) {
                canvas_mix_rect_clip(c, px, py, scale, scale, colours[k], d->keep, clip);
                continue;
            }
            for (int j = 0; j < scale; j++) {
                uint32_t *out = c->px + (py + j) * c->w + px;
                for (int i = 0; i < scale; i++) {
                    out[i] = colours[k];
                }
            }
        }
    }
}

/* The eye over the picture, open, half shut or shut (v9:483-492): larger in a
 * big-eyed species or a body above K 1.6, with a white glint when open. Far's
 * silhouettes have none. */
static void paint_eye(Canvas *c, const BodyDraw *d, int dx, int dy, CanvasClip clip)
{
    SpriteEyePixel eye[SPRITE_EYE_PIXELS_MAX];
    int n = sprite_eye_pixels(&d->pic, d->eyes, eye);
    for (int k = 0; k < n; k++) {
        body_pixel(c, d, d->pic.eye_x + eye[k].dx, d->pic.eye_y + eye[k].dy, dx, dy,
                   d->palette->ink[eye[k].ink], clip);
    }
}

/* Cuts not healed yet, a pale pink to be seen on any family's colour. */
static void paint_scars(Canvas *c, const BodyDraw *d, int count, int dx, int dy,
                        CanvasClip clip)
{
    if (count <= 0) {
        return;
    }
    int16_t at[64][2];
    int n = sprite_scar_pixels(&d->pic, count, at, 64);
    for (int k = 0; k < n; k++) {
        body_pixel(c, d, at[k][0], at[k][1], dx, dy, to_pixel(SCAR), clip);
    }
}

/* The whole body, moved by (dx, dy): picture, eye and scars. */
static void paint_creature(Canvas *c, const BodyDraw *d, int scars, int dx, int dy,
                           CanvasClip clip)
{
    paint_body(c, d, dx, dy, clip);
    paint_eye(c, d, dx, dy, clip);
    paint_scars(c, d, scars, dx, dy, clip);
}

/* What the body in pool slot `slot` is drawn with this frame, from the body
 * worked out for it in add_bodies. foot_y is the cell's bottom, as items sort
 * by; the ground point is ppc * 13 / 16 down the cell (plan's call). */
static BodyDraw world_body(Scene *sc, const Camera *cam, const Sim *s, int slot,
                           const SceneItem *it)
{
    int ppc = camera_ppc(cam);
    const SpriteBody *b = &sc->bodies[slot];
    const AnimPose *p = &sc->poses[slot];
    BodyDraw d;
    d.pic = sprite_picture(&sc->sprites, b, p->action, p->frame);
    d.palette = slot_palette(sc, &s->pool.items[slot], slot, b->species, p->grey);
    /* A creature being hit is pushed off its foot by the knock-back and the
     * tremble, both in cells; it still sorts by its own cell (it->foot_y). */
    d.foot_x = it->foot_x + round_to_int((p->knock_x + p->tremble) * (float)ppc);
    d.scale = camera_sprite_scale(cam);
    /* Its breath (anim.h), in art pixels; not at Far, where a body is a
     * silhouette of half the pixels. A blow from above or below pushes it
     * down or up (knock_y). */
    int bob = cam->zoom <= CAMERA_NORMAL ? p->bob * d.scale : 0;
    d.foot_y = it->foot_y - ppc + ppc * 13 / 16 + bob + round_to_int(p->knock_y * (float)ppc);
    /* Seen from behind or the front, a picture is never flipped. */
    d.flip = p->flip && d.pic.facing == ART_FACING_SIDE;
    d.eyes = p->eyes;
    d.keep = 256;
    return d;
}

/* The level a body is drawn on this frame: its home level (levels_home),
 * except that, seen from the sky or the surface, a flyer still gliding up or
 * down (its pose's rise above 0) is drawn as one in the air until it touches
 * the ground. Reads the pose
 * worked out for this frame, so only for bodies handed to the items. */
static int drawn_home(const Scene *sc, const Camera *cam, const Sim *s, int slot)
{
    /* Underwater sees nothing of the air: a bird gliding down onto the shore
     * is a shape there like any land body, once it is no longer up. */
    if (sc->poses[slot].rise > 0.0f && cam->level != LEVEL_UNDERWATER) {
        return LEVEL_SKY;
    }
    return levels_home(&s->pool.items[slot]);
}

/* The shadow under one body (v9:458), and its copies across a whole world's
 * edges. */
static void body_shadow(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                        const SceneItem *it, const WorldArea *area)
{
    /* A shadow says "above the ground you look at" (the levels design, 5.1):
     * a swimmer seen from the surface is under it, so it casts none; seen from
     * underwater it swims over the floor, so it casts a soft one further down;
     * a land body seen from underwater is on another level and casts none. */
    /* A flyer up casts a small, light shadow on the ground below it, seen
     * from the surface and from the sky; nothing underwater sees it. */
    int home = drawn_home(sc, cam, s, it->index);
    bool under = cam->level == LEVEL_UNDERWATER;
    bool aloft = home == LEVEL_SKY;
    /* The swoop: 1 fully up, 0 on the ground; the shadow grows and darkens
     * as the flyer comes down to meet it. */
    float rise = aloft ? sc->poses[it->index].rise : 0.0f;
    if (aloft ? under : home != cam->level) {
        return;
    }
    BodyDraw d = world_body(sc, cam, s, it->index, it);
    int cx = d.foot_x + d.pic.shadow_dx * (d.flip ? -1 : 1) * d.scale;
    int cy = under ? d.foot_y + SCENE_FLOOR_SHADOW_DROP * d.scale : d.foot_y;
    int keep = under ? SCENE_FLOOR_SHADOW_KEEP
               : aloft ? BODY_SHADOW_KEEP +
                             round_to_int((float)(SCENE_AIR_SHADOW_KEEP - BODY_SHADOW_KEEP) * rise)
                       : BODY_SHADOW_KEEP;
    /* Half as wide fully up: a bird's spread wings would cast a big one.
     * Divided by 1 + rise: 1 on the ground, 2 fully up. */
    float shrink = 1.0f + rise;
    int rx = (int)((float)(d.pic.shadow_rx * d.scale) / shrink);
    int ry = (int)((float)(d.pic.shadow_ry * d.scale) / shrink);
    int dx[9], dy[9];
    int copies = copy_offsets(area, dx, dy);
    for (int k = 0; k < copies; k++) {
        canvas_darken_ellipse(c, cx + dx[k], cy + dy[k], rx, ry, keep, area->clip);
    }
}

/* The colour of a land body seen from underwater, before it is mixed. */
static const Colour SHORE_SHAPE = {6, 14, 26};

/* How much of its own colour a sea body keeps seen from the surface: little in
 * deep water, more in the shallows. Its cell is the one it stands on in the
 * world, so the tint changes when it steps, as its sorting row does. */
static int sea_keep(const Sim *s, const Creature *cr)
{
    const World *w = &s->world;
    int cell = cr->y * w->w + cr->x;
    return w->terrain[cell] == TERRAIN_SHALLOW ? SCENE_SEA_KEEP_SHALLOW
                                               : SCENE_SEA_KEEP_DEEP;
}

/* A sea body's slow sway, in canvas pixels, at body time body_ms: sideways
 * once round a period, up and down twice, each body starting at its own point
 * of the period (from its id), so a shoal does not sway in step. The body
 * clock stops in a pause, and so does the sway. */
static void sea_sway(const Scene *sc, const Creature *cr, uint64_t body_ms, int scale,
                     int *dx, int *dy)
{
    /* The id times a large odd number spreads neighbouring ids apart; the
     * uint32_t product wraps, which is defined for unsigned numbers. */
    uint64_t shift = (uint64_t)(cr->id * 2654435769u) % SCENE_SWAY_MS;
    float u = (float)((body_ms + shift) % SCENE_SWAY_MS) / (float)SCENE_SWAY_MS;
    const float two_pi = 6.28318531f;
    *dx = round_to_int(SCENE_SWAY_X * (float)scale * sine_of(sc, two_pi * u));
    *dy = round_to_int(SCENE_SWAY_Y * (float)scale * sine_of(sc, 2.0f * two_pi * u + 1.0f));
}

/* A diving flyer's streak (the livelier hunting design, 5.3): while it
 * glides down, a faint pale line from where it is in the air down to the
 * ground, as wide as an art pixel, so a dive reads at Far zoom. lift is how
 * far above its feet it is drawn, in canvas pixels. */
static void dive_streak(Canvas *c, const BodyDraw *d, int lift, const WorldArea *area)
{
    int dx[9], dy[9];
    int copies = copy_offsets(area, dx, dy);
    for (int k = 0; k < copies; k++) {
        canvas_mix_rect_clip(c, d->foot_x + dx[k], d->foot_y - lift + dy[k], d->scale, lift,
                             to_pixel(WHITE), SCENE_STREAK_KEEP, area->clip);
    }
}

/* One body over what is behind it, and its copies across a whole world's
 * edges; at the World zoom a coloured square on its cell, as before. A sea
 * body is seen through the water and sways. */
static void draw_body(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                      const SceneItem *it, const WorldArea *area, uint64_t body_ms)
{
    const Creature *cr = &s->pool.items[it->index];
    int ppc = camera_ppc(cam);
    if (camera_sprite_size(cam) == 0) {
        canvas_rect(c, it->foot_x - ppc / 2, it->foot_y - ppc, ppc, ppc,
                    to_pixel(creature_colour(cr)));
        return;
    }
    /* Two levels away is hidden (the levels design, 5.1): a sea body seen
     * from the sky. (A flyer up seen from underwater is never handed here.) */
    if (cam->level == LEVEL_SKY && levels_home(cr) == LEVEL_UNDERWATER) {
        return;
    }
    BodyDraw d = world_body(sc, cam, s, it->index, it);
    /* Being bitten: every colour part of the way to white. The flashed
     * palette is a local here, in the function that paints with it: d keeps
     * only a pointer, and a local of world_body would be gone by now. */
    SpritePalette flashed;
    float flash = sc->poses[it->index].flash;
    if (flash > 0.0f) {
        sprite_palette_flash(&flashed, d.palette, flash);
        d.palette = &flashed;
    }
    /* At night a dark body keeps a faint moonlit rim. */
    SpritePalette moonlit;
    if (sc->night > 0.0f && sprite_palette_moonlit(&moonlit, d.palette, sc->night)) {
        d.palette = &moonlit;
    }
    int sway_x = 0, sway_y = 0;
    int scars = recent_hit_count(cr, s->tick);
    int home = drawn_home(sc, cam, s, it->index);
    bool under = cam->level == LEVEL_UNDERWATER;
    /* A body seen from a level next to its own, by the levels design's one
     * rule (5.1): a land body from underwater is a faint dark shape, a body on
     * the ground seen from the sky a faint grey-blue one; every ink the one
     * colour, mixed with what is under it; no scars, no flash. Declared out
     * here, not inside the if: d.palette points at it until the end. */
    SpritePalette shape;
    bool as_shape = false;
    Colour shape_colour = SHORE_SHAPE;
    if (home == LEVEL_UNDERWATER && !sc->sea_clear) {
        /* Underwater it is clear, on its own level; seen from the surface it
         * is mixed with the water. It sways on both. */
        d.keep = under ? 256 : sea_keep(s, cr);
        sea_sway(sc, cr, body_ms, d.scale, &sway_x, &sway_y);
    } else if (home == LEVEL_SURFACE && under) {
        as_shape = true;
    } else if (home == LEVEL_SURFACE && cam->level == LEVEL_SKY) {
        as_shape = true;
        shape_colour = SKY_SHAPE;
    } else if (home == LEVEL_SKY) {
        /* Up in the air: raised over its cell, part way while it glides up
         * or down (the swoop). */
        int lift = round_to_int((float)(SCENE_AIR_RISE * d.scale) * sc->poses[it->index].rise);
        if (cr->up == 0 && lift > 0 && !under) {
            dive_streak(c, &d, lift, area);
        }
        d.foot_y -= lift;
    }
    if (as_shape) {
        for (int k = 0; k < INK_COUNT; k++) {
            shape.ink[k] = to_pixel(shape_colour);
        }
        d.palette = &shape;
        d.keep = SCENE_SHAPE_KEEP;
        scars = 0;
    }
    int dx[9], dy[9];
    int copies = copy_offsets(area, dx, dy);
    for (int k = 0; k < copies; k++) {
        paint_creature(c, &d, scars, dx[k] + sway_x, dy[k] + sway_y, area->clip);
    }
}

/* The trunk's colours, fixed (v9:565). */
static const Colour TRUNK_LIGHT = {96, 62, 34};
static const Colour TRUNK_DARK = {70, 44, 24};
/* How much light a tree's shadow keeps, out of 256: v9's 0.55. */
#define TREE_SHADOW_KEEP 141

/* What one tree is drawn with this frame. */
typedef struct {
    const TreePicture *picture;
    TreeBox box;
    int x, y; /* the picture's top left corner on the canvas */
    int foot_x, foot_y; /* the foot pixel's corner on the canvas */
} TreeDraw;

/* The tree of the plant on cell i, whose cell's corner is at (sx, sy). */
static TreeDraw tree_draw(const Scene *sc, const Sim *s, int i, int sx, int sy,
                          int size, int scale, int season, float t)
{
    const World *w = &s->world;
    const Plant *p = &w->plant[i];
    int x = i % w->w, y = i / w->w;
    int density = w->veg[i] > VEG_MAX ? VEG_MAX : w->veg[i];
    bool big = plant_gives_shade(p, &s->set);
    bool bare = plant_is_bare(p, season);
    /* The sway (v9:566): round(sin(t * 1.3 + x) * 0.9), x the trunk's pixel. */
    int foot_px = x * size + size / 2 - 1;
    int sway = round_to_int(sine_of(sc, t * 1.3f + (float)foot_px) * 0.9f);
    int k = tree_at(size == 16 ? 0 : 1, density, big, bare, plant_offers_fruit(p),
                    tiles_variant(x, y), sway);
    TreeDraw d;
    d.picture = &sc->trees[k];
    d.box = sc->tree_box[k];
    /* The foot near the bottom middle of the cell, the same in every cell. */
    d.foot_x = sx + (size / 2 - 1) * scale;
    d.foot_y = sy + (size - 2) * scale;
    d.x = d.foot_x - d.picture->foot_x * scale;
    d.y = d.foot_y - d.picture->foot_y * scale;
    return d;
}

/* keep / 256 of pixel a and the rest of pixel b, channel by channel; the top
 * byte is a's. Each product is under 2^16, so 32-bit unsigned maths is safe. */
static uint32_t mix_pixel(uint32_t a, uint32_t b, uint32_t keep)
{
    uint32_t out = a & 0xFF000000u;
    for (int shift = 0; shift <= 16; shift += 8) {
        uint32_t x = (a >> shift) & 0xFFu, y = (b >> shift) & 0xFFu;
        out |= ((x * keep + y * (256u - keep)) >> 8) << shift;
    }
    return out;
}

/* A plant's tree colours: the crown from its colour lit and shaded, all turning
 * to straw as it withers; fruit shows only on a plant that offers it and holds
 * a whole one. */
static void tree_colours(const Sim *s, int i, uint32_t out[TREE_INKS], int level)
{
    const World *w = &s->world;
    const Plant *p = &w->plant[i];
    Colour base = palette_plant(p);
    float straw = 0.0f;
    if (w->veg_wither[i] != 0) {
        int shade = palette_wither_shade(w->veg_wither[i], s->set.veg_wither_ticks);
        straw = (float)shade / (float)PALETTE_WITHER_SHADES;
    }
    Colour light = palette_mix(ramp_shade(base, 0.22f), PALETTE_WITHERED, straw);
    Colour crown = palette_mix(base, PALETTE_WITHERED, straw);
    Colour dark = palette_mix(ramp_shade(base, -0.4f), PALETTE_WITHERED, straw);
    Colour fleck = palette_mix(ramp_shade(base, -0.25f), PALETTE_WITHERED, straw);
    bool fruit = plant_offers_fruit(p) && p->fruit >= 1.0f;
    out[TREE_NONE] = 0;
    out[TREE_TRUNK_LIGHT] = to_pixel(TRUNK_LIGHT);
    out[TREE_TRUNK_DARK] = to_pixel(TRUNK_DARK);
    out[TREE_CROWN_LIGHT] = to_pixel(light);
    out[TREE_CROWN] = to_pixel(crown);
    out[TREE_CROWN_DARK] = to_pixel(dark);
    out[TREE_CROWN_FLECK] = to_pixel(fleck);
    out[TREE_FRUIT] = fruit ? to_pixel(PALETTE_FRUIT) : to_pixel(crown);
    out[TREE_BRANCH] = to_pixel(TRUNK_DARK);
    if (level != LEVEL_SURFACE) {
        /* From underwater: every colour the shore's way to the dark blue; from
         * the sky, the haze's way to its pale blue. In whole numbers, as there
         * are thousands of trees at Far. Ink 0 (TREE_NONE) is never drawn, so
         * it is left as it is. */
        bool sky = level == LEVEL_SKY;
        float dim = sky ? SCENE_SKY_DIM : SCENE_SHORE_DIM;
        const uint32_t keep = (uint32_t)(256.0f * (1.0f - dim) + 0.5f);
        const uint32_t towards = to_pixel(sky ? SKY_HAZE : SHORE_DIM);
        for (int k = 1; k < TREE_INKS; k++) {
            out[k] = mix_pixel(out[k], towards, keep);
        }
    }
}

/* One tree picture with its corner at (x, y), inside clip. Written straight
 * into the pixels when it lies wholly inside, as there are many trees. */
static void paint_tree(Canvas *c, const TreeDraw *d, int x, int y, int scale,
                       const uint32_t colours[TREE_INKS], CanvasClip clip)
{
    const TreeBox *b = &d->box;
    if (b->right < 0) {
        return; /* an empty picture */
    }
    int left = x + b->left * scale, top = y + b->top * scale;
    int right = x + (b->right + 1) * scale, bottom = y + (b->bottom + 1) * scale;
    if (right <= clip.x || bottom <= clip.y || left >= clip.x + clip.w ||
        top >= clip.y + clip.h) {
        return;
    }
    bool inside = left >= clip.x && top >= clip.y && right <= clip.x + clip.w &&
                  bottom <= clip.y + clip.h && left >= 0 && top >= 0 &&
                  right <= c->w && bottom <= c->h;
    const uint8_t *ink = d->picture->ink;
    if (inside && scale == 1) {
        /* One canvas pixel a picture pixel: straight along the row, without
         * the block loops below (the same pixels). */
        for (int r = b->top; r <= b->bottom; r++) {
            uint32_t *out = c->px + (y + r) * c->w + x;
            for (int col = b->left; col <= b->right; col++) {
                uint8_t k = ink[r * TREE_W + col];
                if (k != TREE_NONE) {
                    out[col] = colours[k];
                }
            }
        }
        return;
    }
    for (int r = b->top; r <= b->bottom; r++) {
        for (int col = b->left; col <= b->right; col++) {
            uint8_t k = ink[r * TREE_W + col];
            if (k == TREE_NONE) {
                continue;
            }
            int px = x + col * scale, py = y + r * scale;
            if (!inside) {
                canvas_pixel(c, px, py, scale, colours[k], clip);
                continue;
            }
            for (int j = 0; j < scale; j++) {
                for (int i = 0; i < scale; i++) {
                    c->px[(py + j) * c->w + px + i] = colours[k];
                }
            }
        }
    }
}

/* Room for this many items; grown only when the view shows more cells. */
static bool grow_items(Scene *sc, int need)
{
    if (need <= sc->items_capacity) {
        return true;
    }
    SceneItem *items = realloc(sc->items, (size_t)need * sizeof(SceneItem));
    if (items == NULL) {
        return false;
    }
    sc->items = items;
    SceneItem *spare = realloc(sc->items_spare, (size_t)need * sizeof(SceneItem));
    if (spare == NULL) {
        return false; /* capacity unchanged: the next frame tries again */
    }
    sc->items_spare = spare;
    sc->items_capacity = need;
    return true;
}

/* The cells whose trees may show, along one axis: the visible ones, and where
 * the world does not fit, one more each side, as a crown reaches over its cell. */
static void tree_range(bool whole, int count, int *from, int *to)
{
    *from = whole ? 0 : -1;
    *to = whole ? count : count + 1; /* one past the last */
}

/* Every tree that may show, as items. */
static int add_trees(Scene *sc, const Camera *cam, const Sim *s, const WorldArea *area,
                     int view_x, int view_y, int n)
{
    int size = camera_sprite_size(cam);
    if (size == 0) {
        return n;
    }
    const World *w = &s->world;
    CameraCells v;
    camera_cells(cam, &v);
    int ppc = camera_ppc(cam);
    int scale = camera_sprite_scale(cam);
    int r0, r1, k0, k1;
    tree_range(area->whole_y, v.rows, &r0, &r1);
    tree_range(area->whole_x, v.cols, &k0, &k1);
    for (int r = r0; r < r1; r++) {
        for (int k = k0; k < k1; k++) {
            int i = world_idx(w, v.first_x + k, v.first_y + r);
            if (w->terrain[i] != TERRAIN_SOIL || w->veg[i] == 0) {
                continue;
            }
            int sx = view_x + v.screen_x + k * ppc;
            int sy = view_y + v.screen_y + r * ppc;
            /* Its foot, for sorting: the cell's bottom, the trunk's column. */
            sc->items[n++] = (SceneItem){.foot_y = sy + ppc,
                                         .foot_x = sx + (size / 2 - 1) * scale,
                                         .kind = SCENE_ITEM_TREE,
                                         .index = i};
        }
    }
    return n;
}

/* Every living body that may show, as items, its pose kept in sc->poses and
 * its body in sc->bodies. */
static int add_bodies(Scene *sc, const Camera *cam, const Sim *s, float tick_fraction,
                      uint64_t body_ms, int view_x, int view_y, int n)
{
    int ppc = camera_ppc(cam);
    int size = camera_sprite_size(cam);
    /* How far outside the view a body's foot may be and still reach into it:
     * the widest picture, either way. A coloured square stays on its cell. */
    int reach = size == 0 ? ppc : SPRITE_MAX_W * camera_sprite_scale(cam);
    int count = s->pool.capacity < sc->anim.capacity ? s->pool.capacity
                                                     : sc->anim.capacity;
    for (int i = 0; i < count; i++) {
        const Creature *cr = &s->pool.items[i];
        if (!cr->alive || !sc->anim.slots[i].seen) {
            continue;
        }
        AnimPose *p = &sc->poses[i];
        anim_pose(&sc->anim, s, i, tick_fraction, body_ms, p);
        int sx, sy;
        camera_to_screen(cam, p->x, p->y, &sx, &sy);
        /* A body off the view is skipped before any more work. */
        if (sx <= -reach || sy <= -reach || sx >= cam->view_w + reach ||
            sy >= cam->view_h + reach) {
            continue;
        }
        if (size != 0) {
            sc->bodies[i] = creature_body(cr, s, p, zoom_base(cam));
        }
        sc->items[n++] = (SceneItem){.foot_y = view_y + sy + ppc,
                                     .foot_x = view_x + sx + ppc / 2,
                                     .kind = SCENE_ITEM_BODY,
                                     .index = i};
    }
    return n;
}

/* Every falling body that may show, as items: its pose, fade and body kept in
 * sc's fall tables, by its index in the anim's ring. Only on its own level (a
 * sea body underwater, any other on the surface), and only where bodies are
 * pictures (not the World zoom's squares). */
static int add_falls(Scene *sc, const Camera *cam, const Sim *s, uint64_t body_ms,
                     int view_x, int view_y, int n)
{
    int size = camera_sprite_size(cam);
    if (size == 0 || sc->falls_showing == 0) {
        return n;
    }
    int ppc = camera_ppc(cam);
    int reach = SPRITE_MAX_W * camera_sprite_scale(cam);
    for (int k = 0; k < FALLS_KEPT; k++) {
        AnimPose *p = &sc->fall_poses[k];
        const Creature *cr;
        if (!anim_fall(&sc->anim, s, k, body_ms, p, &sc->fall_fade[k], &cr) ||
            levels_home(cr) != cam->level) {
            continue;
        }
        int sx, sy;
        camera_to_screen(cam, p->x, p->y, &sx, &sy);
        if (sx <= -reach || sy <= -reach || sx >= cam->view_w + reach ||
            sy >= cam->view_h + reach) {
            continue;
        }
        sc->fall_body[k] = cr;
        sc->fall_sprites[k] = creature_body(cr, s, p, zoom_base(cam));
        sc->items[n++] = (SceneItem){.foot_y = view_y + sy + ppc,
                                     .foot_x = view_x + sx + ppc / 2,
                                     .kind = SCENE_ITEM_FALL,
                                     .index = k};
    }
    return n;
}

/* Draws falling body k: the fall clip (or the sleep clip standing in for it),
 * the blow's flash fading, then the body fading into the ground: keep is how
 * much of the body shows, 256 all of it. No scars, no shadow: it is down. */
static void draw_fall(Scene *sc, Canvas *c, const Camera *cam, const SceneItem *it,
                      const WorldArea *area)
{
    int k = it->index;
    const AnimPose *p = &sc->fall_poses[k];
    const Creature *cr = sc->fall_body[k];
    const SpriteBody *b = &sc->fall_sprites[k];
    int ppc = camera_ppc(cam);
    BodyDraw d;
    d.pic = sprite_picture(&sc->sprites, b, p->action, p->frame);
    sprite_palette(&sc->fall_palettes[k], b->species, cr->genome.g[GENE_HUE]);
    d.palette = &sc->fall_palettes[k];
    /* Declared here, not inside the if: d.palette points at it until the end. */
    SpritePalette flashed;
    if (p->flash > 0.0f) {
        sprite_palette_flash(&flashed, d.palette, p->flash);
        d.palette = &flashed;
    }
    d.foot_x = it->foot_x;
    d.scale = camera_sprite_scale(cam);
    d.foot_y = it->foot_y - ppc + ppc * 13 / 16;
    d.flip = p->flip;
    d.eyes = p->eyes;
    /* Rounded to the nearest of 0..256; the cast is safe, fade is 0 to 1. */
    d.keep = (int)(256.0f * (1.0f - sc->fall_fade[k]) + 0.5f);
    int dx[9], dy[9];
    int copies = copy_offsets(area, dx, dy);
    for (int j = 0; j < copies; j++) {
        paint_creature(c, &d, 0, dx[j], dy[j], area->clip);
    }
}

void scene_draw_fallen(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                       const Creature *body, int view_x, int view_y)
{
    if (camera_sprite_size(cam) == 0) {
        return;
    }
    int ppc = camera_ppc(cam), sx, sy;
    camera_to_screen(cam, (float)body->x, (float)body->y, &sx, &sy);
    /* As draw_fall draws it once it lies still. */
    SpriteBody b = creature_body(body, s, NULL, zoom_base(cam));
    SpritePalette palette;
    sprite_palette(&palette, b.species, body->genome.g[GENE_HUE]);
    BodyDraw d;
    d.pic = sprite_picture(&sc->sprites, &b, ACTION_FALL, SPRITE_FRAMES[ACTION_FALL] - 1);
    d.palette = &palette;
    d.scale = camera_sprite_scale(cam);
    d.foot_x = view_x + sx + ppc / 2;
    d.foot_y = view_y + sy + ppc * 13 / 16;
    d.flip = body->heading == HEADING_WEST;
    d.eyes = 0.0f;
    d.keep = 256;
    WorldArea area = world_area(cam, view_x, view_y);
    int dx[9], dy[9];
    int copies = copy_offsets(&area, dx, dy);
    for (int j = 0; j < copies; j++) {
        paint_creature(c, &d, 0, dx[j], dy[j], area.clip);
    }
}

/* Whether item a is drawn before item b: by foot row, then column, then index
 * (then kind, for a tree and a body that share an index), so two items on the
 * same row always come in the same order and never flicker. */
static bool item_before(const SceneItem *a, const SceneItem *b)
{
    if (a->foot_y != b->foot_y) {
        return a->foot_y < b->foot_y;
    }
    if (a->foot_x != b->foot_x) {
        return a->foot_x < b->foot_x;
    }
    if (a->index != b->index) {
        return a->index < b->index;
    }
    return a->kind < b->kind;
}

/* Sorts items[0 .. n - 1] back to front by insertion: each item moves left
 * past the ones it goes before. Quick on a list that is nearly in order, as
 * the trees are; slow on one in no order (merge_sort, below). */
static void insertion_sort(SceneItem *items, int n)
{
    for (int k = 1; k < n; k++) {
        SceneItem item = items[k]; /* a struct is copied whole by = */
        int j = k - 1;
        while (j >= 0 && item_before(&item, &items[j])) {
            items[j + 1] = items[j];
            j--;
        }
        items[j + 1] = item;
    }
}

/* Merges the sorted runs from[lo .. mid - 1] and from[mid .. hi - 1] into
 * to[lo .. hi - 1]. On a tie the left run's item goes first, so the merge
 * keeps equal items in the order they came (it is "stable"). */
static void merge_runs(const SceneItem *from, SceneItem *to, int lo, int mid, int hi)
{
    int a = lo, b = mid;
    for (int out = lo; out < hi; out++) {
        bool take_a = b >= hi || (a < mid && !item_before(&from[b], &from[a]));
        to[out] = take_a ? from[a++] : from[b++];
    }
}

/*
 * Sorts items[0 .. n - 1] back to front by merging, with scratch (n items)
 * as the second buffer: runs of 1 are merged into runs of 2, those into runs
 * of 4, and so on, each pass from one buffer into the other. About n log n
 * comparisons whatever the order they arrive in; insertion takes about n * n
 * / 4 on a list in no order, which the bodies are (slot order), so for 1,000
 * bodies about 10,000 comparisons instead of 250,000.
 */
static void merge_sort(SceneItem *items, SceneItem *scratch, int n)
{
    SceneItem *from = items, *to = scratch;
    for (int width = 1; width < n; width *= 2) {
        for (int lo = 0; lo < n; lo += 2 * width) {
            int mid = lo + width < n ? lo + width : n;
            int hi = lo + 2 * width < n ? lo + 2 * width : n;
            merge_runs(from, to, lo, mid, hi);
        }
        /* The pass's output is the next pass's input: swap the two names. */
        SceneItem *t = from;
        from = to;
        to = t;
    }
    if (from != items) {
        memcpy(items, from, (size_t)n * sizeof(SceneItem));
    }
}

/*
 * Sorts the frame's items back to front: the trees (items[0 .. trees - 1],
 * added row by row, so already nearly in order) by insertion, the bodies (the
 * rest, in slot order, so in no order at all) by merging, then the two lists
 * merged through the spare block. The two ways give the same order:
 * item_before never calls two different items equal (index and kind tell
 * apart any two), so there is only one sorted order. Not the C library's
 * qsort: it may allocate memory for a large array, and nothing is allocated
 * per frame.
 */
static void sort_items(SceneItem *items, SceneItem *spare, int trees, int n)
{
    insertion_sort(items, trees);
    /* The spare block is free until the last merge: the bodies' scratch. */
    merge_sort(items + trees, spare, n - trees); /* items + trees: the bodies' start */
    int a = 0, b = trees, out = 0;
    while (a < trees || b < n) {
        bool take_a = b >= n || (a < trees && !item_before(&items[b], &items[a]));
        spare[out++] = take_a ? items[a++] : items[b++];
    }
    memcpy(items, spare, (size_t)n * sizeof(SceneItem));
}

/* Whether the body an item stands for is up in the air. */
static bool body_aloft(const Scene *sc, const Camera *cam, const Sim *s,
                       const SceneItem *it)
{
    return drawn_home(sc, cam, s, it->index) == LEVEL_SKY;
}

/* Draws the frame's trees and bodies: their shadows first, then each from the
 * back row to the front, then the flyers up in the air. */
static void draw_items(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                       float tick_fraction, uint64_t water_ms, uint64_t body_ms,
                       int view_x, int view_y)
{
    CameraCells v;
    camera_cells(cam, &v);
    int count = s->pool.capacity < sc->anim.capacity ? s->pool.capacity
                                                     : sc->anim.capacity;
    sc->item_count = 0;
    if (!grow_items(sc, count + FALLS_KEPT + (v.cols + 2) * (v.rows + 2))) {
        return; /* out of memory: no trees or bodies this frame */
    }
    WorldArea area = world_area(cam, view_x, view_y);
    int trees = add_trees(sc, cam, s, &area, view_x, view_y, 0);
    int n = add_bodies(sc, cam, s, tick_fraction, body_ms, view_x, view_y, trees);
    n = add_falls(sc, cam, s, body_ms, view_x, view_y, n);
    sort_items(sc->items, sc->items_spare, trees, n);
    sc->item_count = n;

    int size = camera_sprite_size(cam);
    int scale = camera_sprite_scale(cam);
    int ppc = camera_ppc(cam);
    int season = years_season_of(s->tick, s->set.ticks_per_year);
    float t = ambient_seconds(water_ms);
    int dx[9], dy[9];
    int copies = copy_offsets(&area, dx, dy);
    /* Seen from underwater, trees are on the shore, a level up; seen from the
     * sky, on the ground a level down: dimmed both ways, and they cast no
     * shadow. */
    bool under = cam->level != LEVEL_SURFACE;
    if (size > 0) {
        for (int k = 0; k < n; k++) {
            const SceneItem *it = &sc->items[k];
            if (it->kind == SCENE_ITEM_BODY) {
                body_shadow(sc, c, cam, s, it, &area);
                continue;
            }
            if (it->kind == SCENE_ITEM_FALL) {
                continue; /* down on the ground: no shadow */
            }
            if (under) {
                continue;
            }
            TreeDraw d = tree_draw(sc, s, it->index, it->foot_x - (size / 2 - 1) * scale,
                                   it->foot_y - ppc, size, scale, season, t);
            /* v9 puts the shadow 2 pixels right and 1 down of the foot. */
            int cx = d.foot_x + (2 * size / 16) * scale;
            int cy = d.foot_y + scale;
            for (int j = 0; j < copies; j++) {
                canvas_darken_ellipse(c, cx + dx[j], cy + dy[j],
                                      d.picture->shadow_rx * scale,
                                      d.picture->shadow_ry * scale, TREE_SHADOW_KEEP,
                                      area.clip);
            }
        }
    }
    for (int k = 0; k < n; k++) {
        const SceneItem *it = &sc->items[k];
        if (it->kind == SCENE_ITEM_TREE) {
            TreeDraw d = tree_draw(sc, s, it->index, it->foot_x - (size / 2 - 1) * scale,
                                   it->foot_y - ppc, size, scale, season, t);
            uint32_t colours[TREE_INKS];
            tree_colours(s, it->index, colours, cam->level);
            for (int j = 0; j < copies; j++) {
                paint_tree(c, &d, d.x + dx[j], d.y + dy[j], scale, colours, area.clip);
            }
            continue;
        }
        if (it->kind == SCENE_ITEM_FALL) {
            draw_fall(sc, c, cam, it, &area);
            continue;
        }
        if (!body_aloft(sc, cam, s, it)) {
            draw_body(sc, c, cam, s, it, &area, body_ms);
        }
    }
    /* Flyers up in the air last, over every tree and body on the ground, still
     * back to front among themselves. Underwater they are two levels away and
     * are not drawn at all. */
    if (cam->level == LEVEL_UNDERWATER) {
        return;
    }
    for (int k = 0; k < n; k++) {
        const SceneItem *it = &sc->items[k];
        if (it->kind == SCENE_ITEM_BODY && body_aloft(sc, cam, s, it)) {
            draw_body(sc, c, cam, s, it, &area, body_ms);
        }
    }
}

/* ---- Particles: dust, leaves, blood, fur and z's ---- */

/* How often a walker kicks up dust, a runner, a grazer's leaves and a
 * sleeper's z's, in body milliseconds (v9:655-658, 691). */
#define DUST_WALK_MS 400u
#define DUST_RUN_MS 180u
#define LEAF_MS 200u
#define Z_MS 1200u
/* Art pixels in a cell, whatever the zoom; and how far down a cell a body's
 * feet stand (world_body: ppc * 13 / 16). */
#define ART_CELL 16.0f
#define ART_FOOT 13.0f

static const Colour DUST = {176, 160, 128};
static const Colour Z_COLOUR = {220, 230, 255};
/* A courting animal's heart, every HEART_MS (step 2). */
#define HEART_MS 1500u
static const Colour HEART_COLOUR = {240, 110, 150};

/* The lengths of a creature's body in art pixels, at Normal, where an art
 * pixel is a screen pixel. */
static Anatomy art_anatomy(const Creature *cr, const Sim *s)
{
    SpriteBody b = sprite_body(cr, &s->set, SPRITE_BASE_NORMAL);
    Anatomy a;
    species_anatomy(&a, b.species, &b.traits, sprite_k(&b));
    return a;
}

/* A particle starting at (x, y) in art pixels; the other fields 0. */
static Particle particle_at(float x, float y, Colour colour, float life)
{
    return (Particle){.x = x, .y = y, .life = life, .colour = to_pixel(colour),
                      .kind = PARTICLE_DOT};
}

/* The effects' colours, dark to bright (the animated effects plan): a hot
 * spark, blood, water, the grey of a body's last puff, a courting pink.
 * Dust has none: it takes the ground's (dust_colours). Tuned by eye. */
static const Colour VFX_HIT_COLOURS[4] = {
    {150, 52, 14}, {240, 138, 36}, {255, 200, 70}, {255, 250, 228}};
static const Colour VFX_BLOOD_COLOURS[4] = {
    {92, 12, 26}, {150, 22, 36}, {204, 44, 44}, {238, 96, 80}};
static const Colour VFX_WATER_COLOURS[4] = {
    {52, 98, 160}, {104, 160, 214}, {176, 218, 242}, {240, 250, 255}};
static const Colour VFX_DEATH_COLOURS[4] = {
    {84, 80, 92}, {128, 124, 138}, {176, 172, 186}, {224, 222, 232}};
static const Colour VFX_COURT_COLOURS[4] = {
    {150, 40, 86}, {214, 76, 122}, {244, 132, 168}, {255, 214, 228}};

/* Starts effect kind with its anchor at (x, y) in art pixels, in colours[4],
 * mirrored when flip. False when it cannot show (no picture in this build,
 * a zoom too far out for it, or a full pool): the caller sends up its
 * particles instead. */
static bool play_vfx(Scene *sc, int kind, float x, float y, bool flip,
                     const Colour colours[4])
{
    if (!sc->vfx_on || sc->vfx_art[kind] == NULL) {
        return false;
    }
    uint32_t ink[4];
    for (int k = 0; k < 4; k++) {
        ink[k] = to_pixel(colours[k]);
    }
    return vfx_start(&sc->vfx, sc->vfx_art[kind], x, y, flip, ink);
}

/* Dust in the colours of the cell it is kicked off: the ground's own three
 * shades mixed toward the dust's sand, and a pale top. */
static void dust_colours(const Scene *sc, const Sim *s, int cell, Colour out[4])
{
    GroundRamp g = cell_ramp(s, cell, sc->vfx_level);
    out[0] = palette_dim(palette_mix(g.c[0], DUST, 0.4f), 0.8f);
    out[1] = palette_mix(g.c[1], DUST, 0.5f);
    out[2] = palette_mix(g.c[2], DUST, 0.6f);
    out[3] = palette_mix(g.c[2], WHITE, 0.5f);
}

/* Dust kicked up at slot's feet (fx, fy): a run starting or a pounce landing.
 * False when it cannot show. */
static bool play_dust(Scene *sc, const Sim *s, int slot, float fx, float fy, bool flip)
{
    const Creature *cr = &s->pool.items[slot];
    Colour colours[4];
    dust_colours(sc, s, cr->y * s->world.w + cr->x, colours);
    return play_vfx(sc, VFX_DUST, fx, fy, flip, colours);
}

/* Whether a slot's every-so-often particle is due, by its own timer; if so,
 * the timer is set to now. A timer ahead of the clock (a new world's clock
 * started again) counts as due. */
static bool puff_due(AnimSlot *m, uint64_t body_ms, uint64_t every_ms)
{
    if (m->puff_ms <= body_ms && body_ms - m->puff_ms < every_ms) {
        return false;
    }
    m->puff_ms = body_ms;
    return true;
}

/* Dust behind the feet (v9:655): a puff drifting backwards and up. */
static void emit_dust(Scene *sc, const Sim *s, int slot, float fx, float fy, float face)
{
    Anatomy a = art_anatomy(&s->pool.items[slot], s);
    Particle p = particle_at(fx - face * a.body_len * 0.6f, fy - 1.0f, DUST, 0.4f);
    p.vx = -face * 8.0f;
    p.vy = -5.0f;
    p.grav = 0.1f;
    particles_add(&sc->particles, &p); /* false when full: then no dust */
}

/* A leaf off the grazed plant (v9:658), in the plant's colour, lightened. */
static void emit_leaf(Scene *sc, const Sim *s, const AnimPose *pose)
{
    const World *w = &s->world;
    Colour plant = palette_plant(&w->plant[pose->target_y * w->w + pose->target_x]);
    Particles *ps = &sc->particles;
    float x = ((float)pose->target_x + 0.5f) * ART_CELL + (particles_random(ps) - 0.5f) * 8.0f;
    float y = ((float)pose->target_y + 0.5f) * ART_CELL;
    Particle p = particle_at(x, y, palette_mix(plant, WHITE, 0.4f), 0.6f);
    p.vx = (particles_random(ps) - 0.5f) * 40.0f;
    p.vy = -28.0f;
    p.grav = 1.0f;
    particles_add(ps, &p);
}

/* A Z rising from a sleeper (v9:691): above its lying body, drifting up and
 * right, no gravity. */
static void emit_z(Scene *sc, const Sim *s, int slot, float fx, float fy)
{
    Anatomy a = art_anatomy(&s->pool.items[slot], s);
    Particle p = particle_at(fx + 6.0f, fy - 2.0f * a.chest_r - 8.0f, Z_COLOUR, 1.6f);
    p.kind = PARTICLE_Z;
    p.vx = 3.0f;
    p.vy = -6.0f;
    particles_add(&sc->particles, &p);
}

/* A heart rising from a courting animal (step 2), like the sleeper's Z. */
static void emit_heart(Scene *sc, const Sim *s, int slot, float fx, float fy)
{
    Anatomy a = art_anatomy(&s->pool.items[slot], s);
    Particle p = particle_at(fx - 2.0f, fy - 2.0f * a.chest_r - 10.0f, HEART_COLOUR, 1.4f);
    p.kind = PARTICLE_HEART;
    p.vy = -7.0f;
    particles_add(&sc->particles, &p);
}

/* The bite lands (v9:689-690): seven drops of blood and five tufts of fur fly
 * from the victim's neck side, away from the attacker. toward is +1 when the
 * attacker stands east of the victim, -1 west. */
static void emit_blood(Scene *sc, const Sim *s, int victim, float fx, float fy,
                       float toward)
{
    const Creature *cr = &s->pool.items[victim];
    Anatomy a = art_anatomy(cr, s);
    /* The neck's side, as the mockup's 7 pixels in front of a deer and 12 up:
     * half the body along, and the legs and chest up (plan's call). */
    float x = fx + toward * a.body_len * 0.5f;
    float y = fy - (a.leg_len + a.chest_r);
    Particles *ps = &sc->particles;
    /* The drawn spark and burst when they can show: the burst is drawn
     * spraying right, so it is mirrored when the attacker stands east. Else
     * the seven drops, as before. The fur flies either way. The spark comes
     * with every blow; the burst at most once in SCENE_BLOOD_GAP_MS for each
     * animal (the owner's call after the first clips, 2026-12-17), so a long
     * fight does not hide its animals under blood. */
    play_vfx(sc, VFX_HIT, x, y, toward > 0.0f, VFX_HIT_COLOURS);
    bool effects = sc->vfx_on && sc->vfx_art[VFX_BLOOD] != NULL;
    AnimSlot *m = &sc->anim.slots[victim];
    /* blood_ms is 0 for never; a clock gone back (a new world) counts as due. */
    bool due = m->blood_ms == 0 || sc->body_ms < m->blood_ms ||
               sc->body_ms - m->blood_ms >= SCENE_BLOOD_GAP_MS;
    if (effects && due &&
        play_vfx(sc, VFX_BLOOD, x, y, toward > 0.0f, VFX_BLOOD_COLOURS)) {
        m->blood_ms = sc->body_ms > 0 ? sc->body_ms : 1;
    }
    for (int k = 0; k < 7 && !effects; k++) {
        Colour red = {(uint8_t)(176.0f + particles_random(ps) * 40.0f), 28, 40};
        Particle p = particle_at(x, y + particles_random(ps) * 3.0f, red,
                                 0.55f + particles_random(ps) * 0.2f);
        p.vx = -toward * (8.0f + particles_random(ps) * 30.0f);
        p.vy = -20.0f - particles_random(ps) * 25.0f;
        p.grav = 1.2f;
        particles_add(ps, &p);
    }
    /* The fur in the victim's own light colour: its palette was made when its
     * body was drawn, this frame. */
    uint32_t fur = sc->palettes[victim].ink[INK_LIGHT];
    for (int k = 0; k < 5; k++) {
        Particle p = particle_at(x, y, (Colour){0, 0, 0}, 0.8f);
        p.colour = fur;
        p.vx = -toward * (particles_random(ps) - 0.3f) * 30.0f;
        p.vy = -15.0f - particles_random(ps) * 15.0f;
        p.grav = 0.25f;
        particles_add(ps, &p);
    }
}

/* Water thrown up by a dive, or dust by a strike on land. */
static const Colour SPLASH = {200, 228, 240};

/* A flyer touching down from a glide (the livelier hunting design, 5.3): a
 * ring of drops or dust flying out from its feet, a few cells wide, water on
 * water and dust on land. */
static void emit_splash(Scene *sc, const Sim *s, int slot, float fx, float fy)
{
    const Creature *cr = &s->pool.items[slot];
    int cell = cr->y * s->world.w + cr->x;
    int terrain = s->world.terrain[cell];
    bool wet = terrain == TERRAIN_WATER || terrain == TERRAIN_SHALLOW;
    if (wet ? play_vfx(sc, VFX_SPLASH, fx, fy, false, VFX_WATER_COLOURS)
            : play_dust(sc, s, slot, fx, fy, false)) {
        return; /* drawn: no ring of drops */
    }
    Particles *ps = &sc->particles;
    for (int k = 0; k < SCENE_SPLASH_DROPS; k++) {
        /* Evenly round a circle, each drop a little off its place. */
        float angle = 6.2831853f * ((float)k + particles_random(ps) * 0.5f) /
                      (float)SCENE_SPLASH_DROPS;
        float speed = 30.0f + particles_random(ps) * 20.0f;
        Particle p = particle_at(fx, fy - 1.0f, wet ? SPLASH : DUST, 0.5f);
        p.vx = speed * sine_of(sc, angle + 1.5707963f); /* cos as a shifted sine */
        p.vy = speed * 0.5f * sine_of(sc, angle) - (wet ? 12.0f : 4.0f);
        p.grav = wet ? 0.8f : 0.2f;
        particles_add(ps, &p);
    }
}

/* A falling body hits the ground SCENE_FALL_PUFF_MS into its fall: a puff of
 * dust round it, once, when that moment is in (since, body_ms]. Drawn only:
 * a build without the picture shows the fall as before. */
static void emit_fall(Scene *sc, int k, uint64_t since, uint64_t body_ms)
{
    const AnimFall *f = &sc->anim.falls[k];
    uint64_t at = f->start_ms + SCENE_FALL_PUFF_MS;
    if (!f->on || at <= since || at > body_ms) {
        return;
    }
    const AnimPose *p = &sc->fall_poses[k];
    play_vfx(sc, VFX_DEATH, (p->x + 0.5f) * ART_CELL, p->y * ART_CELL + ART_FOOT, p->flip,
             VFX_DEATH_COLOURS);
}

/* The cells from slot a's creature to slot b's, the short way round the
 * world on both axes. */
static void cells_between(const Sim *s, int a, int b, int *dx, int *dy)
{
    int w = s->world.w, h = s->world.h;
    int x = s->pool.items[b].x - s->pool.items[a].x;
    int y = s->pool.items[b].y - s->pool.items[a].y;
    *dx = x > w / 2 ? x - w : (x < -w / 2 ? x + w : x);
    *dy = y > h / 2 ? y - h : (y < -h / 2 ? y + h : y);
}

/*
 * Whether a moment anim stamped (a run's start, a wade, a bite...) came in
 * the last scene_update, and has not been shown yet. anim stamps them with
 * the clock scene_update was given, which in the window is the clock of the
 * frame before the one being drawn (window_main.c's body_before): judged
 * against the drawing's own clock, as until 2026-12-16, a moment fell just
 * outside its stretch and the bite's blood never flew in the window.
 */
static bool moment_now(const Scene *sc, uint64_t stamp)
{
    return sc->moments_fresh && stamp > sc->moments_after && stamp <= sc->body_ms;
}

/* Whether a body item's feet are inside the view: only creatures that show
 * send up particles. */
static bool feet_in_view(const SceneItem *it, const Camera *cam, int view_x, int view_y)
{
    int ppc = camera_ppc(cam);
    int fy = it->foot_y - ppc + ppc * 13 / 16;
    return it->foot_x >= view_x && it->foot_x < view_x + cam->view_w && fy >= view_y &&
           fy < view_y + cam->view_h;
}

/* One body's particles and effects for the frame drawn at body_ms: those
 * that come every so often by their own timers, and those of the moments
 * the last scene_update brought (moment_now). */
static void emit_for(Scene *sc, const Sim *s, int slot, uint64_t body_ms,
                     bool under)
{
    AnimSlot *m = &sc->anim.slots[slot];
    const AnimPose *p = &sc->poses[slot];
    /* The feet, in art pixels of the world. */
    float fx = (p->x + 0.5f) * ART_CELL;
    float fy = p->y * ART_CELL + ART_FOOT;
    float face = p->flip ? -1.0f : 1.0f;
    /* A flyer near the end of a glide down: one splash per landing. The
     * landing is told apart by the tick it began on (up_tick). */
    if (!under && m->rise_glide && !m->up && p->rise > 0.0f &&
        p->rise < SCENE_SPLASH_AT && m->splash_tick != m->up_tick + 1) {
        m->splash_tick = m->up_tick + 1; /* + 1: 0 stays "none yet" */
        emit_splash(sc, s, slot, fx, fy);
    }
    /* The drawn effects' moments (none underwater but the bite's): a run
     * starting kicks up dust, a wade into or out of the water splashes, and
     * courting begins with a sparkle over the head. Each is a moment in this
     * stretch of body time, (since, body_ms], so it plays once. */
    bool on_ground = p->rise == 0.0f;
    if (!under && on_ground && p->action == ACTION_RUN && m->clip == ACTION_RUN &&
        m->prev_clip != ACTION_RUN && moment_now(sc, m->clip_ms)) {
        play_dust(sc, s, slot, fx, fy, p->flip);
    }
    if (!under && on_ground && moment_now(sc, m->wet_ms)) {
        play_vfx(sc, VFX_SPLASH, fx, fy, false, VFX_WATER_COLOURS);
    }
    if (!under && m->look == ANIM_LOOK_MATE && moment_now(sc, m->look_ms)) {
        Anatomy a = art_anatomy(&s->pool.items[slot], s);
        play_vfx(sc, VFX_COURT, fx, fy - 2.0f * a.chest_r - 6.0f, false,
                 VFX_COURT_COLOURS);
    }
    /* Underwater no dust, leaves or z's (the surface's); blood still shows. */
    if (under) {
        /* Nothing: skips to the bite below. */
    } else if (p->action == ACTION_WALK || p->action == ACTION_RUN) {
        if (puff_due(m, body_ms, p->action == ACTION_RUN ? DUST_RUN_MS : DUST_WALK_MS)) {
            emit_dust(sc, s, slot, fx, fy, face);
        }
    } else if (p->action == ACTION_GRAZE && p->bite == BITE_PLANT) {
        if (puff_due(m, body_ms, LEAF_MS)) {
            emit_leaf(sc, s, p);
        }
    } else if (p->action == ACTION_SLEEP) {
        if (puff_due(m, body_ms, Z_MS)) {
            emit_z(sc, s, slot, fx, fy);
        }
    } else if (p->action == ACTION_REST && m->look == ANIM_LOOK_MATE) {
        if (puff_due(m, body_ms, HEART_MS)) {
            emit_heart(sc, s, slot, fx, fy);
        }
    }
    /* Being bitten: did its attacker's bite land in this stretch of time?
     * Two clocks say so: the attack's picture crossing the bite (struck_ms,
     * the first strike of a fight) and a hit the simulation counted
     * (hurt_ms, every blow of a longer fight). The particles follow the
     * first only, as before; the drawn wound follows both, once for a blow
     * both clocks mark (within ANIM_EXCHANGE_MS of each other). */
    bool drawn_wounds = sc->vfx_on && sc->vfx_art[VFX_BLOOD] != NULL;
    bool hurt_now = moment_now(sc, m->hurt_ms);
    int by = m->hit_by;
    bool struck_now = false;
    if (by >= 0 && by < sc->anim.capacity) {
        const AnimSlot *a = &sc->anim.slots[by];
        bool same = a->victim_slot == slot && a->victim_id == s->pool.items[slot].id;
        struck_now = same && moment_now(sc, a->struck_ms);
    }
    if (struck_now) {
        const AnimSlot *a = &sc->anim.slots[by];
        int dx, dy;
        cells_between(s, slot, by, &dx, &dy);
        float toward = dx > 0 ? 1.0f : (dx < 0 ? -1.0f : -(float)a->face);
        /* Already wounded by this blow's counted hit a moment ago: no
         * second burst. hurt_ms is at most body_ms, so no wrap. */
        bool marked = drawn_wounds && m->hurt_ms > 0 && !hurt_now &&
                      m->hurt_ms <= sc->body_ms &&
                      sc->body_ms - m->hurt_ms < ANIM_EXCHANGE_MS;
        if (!marked) {
            emit_blood(sc, s, slot, fx, fy, toward);
        }
        /* The pounce lands: dust at the attacker's feet, on the ground.
         * Its cell is found from the victim's, dx and dy cells away the
         * short way round: its pose may be an old one when it is out of
         * view, the cells are this tick's. */
        if (!under && s->pool.items[by].up == 0) {
            play_dust(sc, s, by, fx + (float)dx * ART_CELL, fy + (float)dy * ART_CELL,
                      a->face < 0);
        }
    } else if (drawn_wounds && hurt_now) {
        /* A counted hit with no bite drawn just now: the spark and burst,
         * away from whoever struck (its slot, or else away from the way the
         * victim faces), unless the attack's bite already showed them. */
        int from = m->hurt_by;
        bool shown = from >= 0 && from < sc->anim.capacity &&
                     sc->anim.slots[from].struck_ms > 0 &&
                     sc->anim.slots[from].struck_ms <= sc->body_ms &&
                     sc->body_ms - sc->anim.slots[from].struck_ms < ANIM_EXCHANGE_MS;
        if (!shown) {
            float toward = p->flip ? -1.0f : 1.0f;
            if (from >= 0 && from < s->pool.capacity) {
                int dx, dy;
                cells_between(s, slot, from, &dx, &dy);
                toward = dx > 0 ? 1.0f : (dx < 0 ? -1.0f : toward);
            }
            emit_blood(sc, s, slot, fx, fy, toward);
        }
    }
}

/*
 * After the trees and bodies: ages the particles by the body clock, adds new
 * ones for the bodies in view, and draws them all. Emitting only when the
 * body clock has moved on means a paused window, which redraws for its water,
 * adds nothing; and a bite between two drawn frames still bleeds once.
 */
static void draw_particles(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                           uint64_t body_ms, int view_x, int view_y)
{
    Particles *ps = &sc->particles;
    bool was_started = ps->started;
    uint64_t since = ps->last_ms;
    particles_step(ps, body_ms);
    vfx_step(&sc->vfx, body_ms);
    sc->vfx_on = vfx_shows(cam);
    sc->vfx_level = cam->level;
    if (camera_sprite_size(cam) == 0) {
        return; /* squares, not bodies: nothing flies off them */
    }
    if (was_started && body_ms > since) {
        for (int k = 0; k < sc->item_count; k++) {
            const SceneItem *it = &sc->items[k];
            /* From the sky, the ground's dust and z's are a level down. */
            bool below = cam->level == LEVEL_SKY &&
                         it->kind == SCENE_ITEM_BODY &&
                         drawn_home(sc, cam, s, it->index) != LEVEL_SKY;
            if (it->kind == SCENE_ITEM_BODY && !below &&
                feet_in_view(it, cam, view_x, view_y)) {
                emit_for(sc, s, it->index, body_ms, cam->level == LEVEL_UNDERWATER);
            }
            if (it->kind == SCENE_ITEM_FALL && cam->level != LEVEL_UNDERWATER) {
                emit_fall(sc, it->index, since, body_ms);
            }
        }
        sc->moments_fresh = false; /* each update's moments show once */
    }
    WorldArea area = world_area(cam, view_x, view_y);
    particles_draw(ps, c, cam, view_x, view_y, area.clip);
    vfx_draw(&sc->vfx, c, cam, view_x, view_y, area.clip);
}

void scene_draw_world(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                      float tick_fraction, uint64_t water_ms, uint64_t body_ms,
                      int view_x, int view_y)
{
    if (cam->view_w == 0 || cam->view_h == 0) {
        return;
    }
    /* Night, in two passes. The ground ends at palette_ground_light of full
     * brightness and everything on it at palette_body_light: the second pass
     * darkens the ground again, so the first takes only the share that the
     * second will not. In 256ths, the canvas's whole-number form. */
    WorldArea area = world_area(cam, view_x, view_y);
    float light = years_light(s->tick, s->set.ticks_per_day);
    float body = palette_body_light(light);
    /* How deep the night is for the bodies' moonlit rims, 0 to 1. */
    float night = (1.0f - body) / 0.4f; /* body is 0.6 at darkest */
    sc->night = night > 1.0f ? 1.0f : (night > 0.0f ? night : 0.0f);
    int ground_keep = (int)(256.0f * palette_ground_light(light) / body + 0.5f);
    /* On the surface the first pass rides along with copying the ground into
     * the frame, and the overlays darken their own colours as they write
     * them: every overlay there is a solid pixel, so darkening it as it is
     * written gives the very pixel the pass would have, and the frame is
     * gone through once less (the faster drawing study, 2026-12-05).
     * Underwater and in the sky some overlays mix with what is under them,
     * which a darkening afterwards does not commute with: the pass stays. */
    bool fuse = cam->level == LEVEL_SURFACE;
    bool fused = place_ground(sc, c, cam, s, water_ms, view_x, view_y,
                              fuse ? ground_keep : 256) && fuse;
    draw_overlays(sc, c, cam, s, water_ms, view_x, view_y, fused ? ground_keep : 256);
    if (!fused) {
        canvas_darken_clip(c, ground_keep, area.clip);
    }
    draw_items(sc, c, cam, s, tick_fraction, water_ms, body_ms, view_x, view_y);
    draw_particles(sc, c, cam, s, body_ms, view_x, view_y);
    canvas_darken_clip(c, (int)(256.0f * body + 0.5f), area.clip);
}

/* Shares the panel's rows between its text and the bodies below it. */
static void split_panel(Layout *l, int rows)
{
    int spare = rows - SCENE_PANEL_MIN_ROWS;
    l->show_enlarged = spare >= SCENE_ENLARGED_ROWS;
    l->show_strip = spare >= SCENE_ENLARGED_ROWS + SCENE_STRIP_ROWS;
    l->family_rows = (l->show_enlarged ? SCENE_ENLARGED_ROWS : 0) +
                     (l->show_strip ? SCENE_STRIP_ROWS : 0);
    l->panel_rows = rows - l->family_rows;
    l->family_y = l->panel_y + l->panel_rows * FONT_H;
}

void scene_layout(Layout *l, int window_w, int window_h)
{
    *l = (Layout){0}; /* every field not named below becomes 0 or false */
    if (window_w < SCENE_MIN_W || window_h < SCENE_MIN_H) {
        l->too_small = true;
        return;
    }
    l->has_panel = window_w >= SCENE_MIN_W + SCENE_PANEL_W;
    l->view_y = SCENE_BAR_H;
    l->view_w = l->has_panel ? window_w - SCENE_PANEL_W : window_w;
    l->view_h = window_h - 2 * SCENE_BAR_H;
    l->help_y = window_h - SCENE_BAR_H;
    if (l->has_panel) {
        l->panel_x = l->view_w;
        l->panel_y = SCENE_BAR_H;
        split_panel(l, l->view_h / FONT_H);
    }
}

void scene_click(Inspect *in, const Sim *s, float wx, float wy)
{
    const World *w = &s->world;
    int cx = (int)wx; /* wx and wy are inside the world: never negative */
    int cy = (int)wy;
    int best_x = 0, best_y = 0, best_distance = -1;
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int distance = dx * dx + dy * dy;
            /* world_idx wraps, so a cell over the edge is found too. */
            int cell = world_idx(w, cx + dx, cy + dy);
            bool someone = w->occupant[cell] >= 0 || w->sky[SKY_LOW][cell] >= 0;
            if (someone && (best_distance < 0 || distance < best_distance)) {
                best_distance = distance;
                best_x = cx + dx;
                best_y = cy + dy;
            }
        }
    }
    if (best_distance < 0) {
        inspect_stop(in);
        return;
    }
    /* Into the world: % keeps the sign of a negative number, so add w first. */
    int x = (best_x + w->w) % w->w;
    int y = (best_y + w->h) % w->h;
    in->on = true;
    inspect_move(in, s, x - in->x, y - in->y, w->w, w->h);
}

/* How close, in cells, a fight's other side must be for the camera to frame
 * both. */
#define SCENE_FRAME_BOTH 4.0f

/* The slot of the creature fighting the one in `slot`, as the drawing shows it:
 * the victim of its attack, else whoever is striking it; -1 for none. */
static int fight_partner(const Anim *a, const Sim *s, int slot)
{
    const AnimSlot *m = &a->slots[slot];
    /* Engaged in a fight (fight.h): its opponent, wherever it stands beside
     * it, a gripped animal and its hunter included. */
    if (m->opponent >= 0 && m->opponent < a->capacity && a->slots[m->opponent].seen) {
        return m->opponent;
    }
    if (m->fight != FIGHT_NONE && m->victim_slot >= 0 &&
        m->victim_slot < a->capacity) {
        const Creature *v = &s->pool.items[m->victim_slot];
        if (v->alive && v->id == m->victim_id && a->slots[m->victim_slot].seen) {
            return m->victim_slot;
        }
    }
    if (m->hit_by >= 0 && m->hit_by < a->capacity && s->pool.items[m->hit_by].alive &&
        a->slots[m->hit_by].seen) {
        return m->hit_by;
    }
    return -1;
}

bool scene_fall_of(const Scene *sc, const Sim *s, uint32_t id, float *x, float *y,
                   int *level, bool *down)
{
    for (int k = 0; k < FALLS_KEPT; k++) {
        AnimPose p;
        float fade;
        const Creature *cr;
        if (anim_fall(&sc->anim, s, k, sc->body_ms, &p, &fade, &cr) && cr->id == id) {
            *x = p.x;
            *y = p.y;
            if (level != NULL) {
                *level = levels_home(cr);
            }
            if (down != NULL) {
                *down = p.eyes <= 0.0f; /* shut only once it lies (anim_fall) */
            }
            return true;
        }
    }
    return false;
}

const Creature *scene_follow(const Scene *sc, Camera *cam, Inspect *in,
                             const Sim *s, float tick_fraction)
{
    inspect_update(in, s);
    const Creature *cr = inspect_creature(in, s);
    if (cr == NULL) {
        return NULL;
    }
    /* Subtracting two pointers into one array gives the distance in elements,
     * not bytes: this is the creature's slot. */
    int slot = (int)(cr - s->pool.items);
    if (slot < sc->anim.capacity && sc->anim.slots[slot].seen) {
        AnimPose p;
        anim_pose(&sc->anim, s, slot, tick_fraction, 0, &p);
        float cx = p.x, cy = p.y;
        /* In a fight, both in the frame: the camera stands halfway between
         * the followed creature and the one it strikes or is struck by (the
         * meaningful lives plan, A5), while that one is close. */
        int partner = fight_partner(&sc->anim, s, slot);
        if (partner >= 0) {
            AnimPose q;
            anim_pose(&sc->anim, s, partner, tick_fraction, 0, &q);
            float dx = q.x - p.x, dy = q.y - p.y;
            /* The shorter way round the wrapped map. */
            float w = (float)s->world.w, h = (float)s->world.h;
            dx = dx > w / 2.0f ? dx - w : (dx < -w / 2.0f ? dx + w : dx);
            dy = dy > h / 2.0f ? dy - h : (dy < -h / 2.0f ? dy + h : dy);
            if (dx * dx + dy * dy <= SCENE_FRAME_BOTH * SCENE_FRAME_BOTH) {
                cx += dx / 2.0f;
                cy += dy / 2.0f;
            }
        }
        camera_centre_on(cam, cx, cy);
    }
    return cr;
}

/* The view box (right and bottom one past) of the body in this slot as drawn
 * now, with its cell's corner at view pixel (sx, sy): its picture's ink, or
 * its cell at the World zoom. */
static void drawn_box(Scene *sc, const Camera *cam, const Sim *s, int slot,
                      const AnimPose *p, int sx, int sy, int *left, int *top,
                      int *right, int *bottom)
{
    int ppc = camera_ppc(cam);
    *left = sx;
    *top = sy;
    *right = sx + ppc;
    *bottom = sy + ppc;
    if (camera_sprite_size(cam) == 0) {
        return;
    }
    SpriteBody b = creature_body(&s->pool.items[slot], s, p, zoom_base(cam));
    BodyDraw d;
    d.pic = sprite_picture(&sc->sprites, &b, p->action, p->frame);
    d.palette = NULL; /* only the box is wanted */
    d.scale = camera_sprite_scale(cam);
    /* Where world_body puts it: pushed by a blow, down with its breath. */
    d.foot_x = sx + ppc / 2 + round_to_int((p->knock_x + p->tremble) * (float)ppc);
    int bob = cam->zoom <= CAMERA_NORMAL ? p->bob * d.scale : 0;
    d.foot_y = sy + ppc * 13 / 16 + bob + round_to_int(p->knock_y * (float)ppc);
    d.flip = p->flip && d.pic.facing == ART_FACING_SIDE;
    d.eyes = p->eyes;
    d.keep = 256;
    if (d.pic.x1 > d.pic.x0) {
        body_box(&d, left, top, right, bottom);
    }
}

void scene_draw_cursor(Scene *sc, Canvas *c, const Camera *cam,
                       const Sim *s, const Creature *followed,
                       float tick_fraction, int view_x, int view_y)
{
    if (followed == NULL || cam->view_w == 0 || cam->view_h == 0) {
        return;
    }
    int slot = (int)(followed - s->pool.items);
    if (slot >= sc->anim.capacity || !sc->anim.slots[slot].seen) {
        return;
    }
    /* The pose drawn this frame (body clock and all), so the corners go
     * round the frame shown, not another of its clip. */
    AnimPose p;
    anim_pose(&sc->anim, s, slot, tick_fraction, sc->body_ms, &p);
    int sx, sy;
    camera_to_screen(cam, p.x, p.y, &sx, &sy);
    int ppc = camera_ppc(cam);
    /* Round the whole picture, two pixels out. */
    int bx0, by0, bx1, by1;
    drawn_box(sc, cam, s, slot, &p, sx, sy, &bx0, &by0, &bx1, &by1);
    int left = view_x + bx0 - 2;
    int top = view_y + by0 - 2;
    int right = view_x + bx1 + 1; /* the last column of the frame */
    int bottom = view_y + by1 + 1;
    int len = ppc < 8 ? 2 : ppc / 4;
    uint32_t white = to_pixel(WHITE);
    /* Each corner is two short lines. */
    canvas_rect(c, left, top, len, 1, white);
    canvas_rect(c, left, top, 1, len, white);
    canvas_rect(c, right - len + 1, top, len, 1, white);
    canvas_rect(c, right, top, 1, len, white);
    canvas_rect(c, left, bottom, len, 1, white);
    canvas_rect(c, left, bottom - len + 1, 1, len, white);
    canvas_rect(c, right - len + 1, bottom, len, 1, white);
    canvas_rect(c, right, bottom - len + 1, 1, len, white);
}

/* A name placed on the view: its box, in view pixels, and the name. The box of
 * a picture that names must keep off is one too, with no name. */
typedef struct {
    int x, y, w, h;
    Colour colour;
    bool faint; /* the ground shows through the box */
    char name[16];
} NameBox;

/* The most boxes at once: the followed creature's name and its picture, the
 * story's name, and the family's. */
#define NAME_BOXES (3 + SCENE_FAMILY_NAMES)

/* Whether box a, grown by a pixel all round, meets box b: names keep a pixel
 * of ground between them, so two never read as one. */
static bool names_meet(const NameBox *a, const NameBox *b)
{
    return a->x - 1 < b->x + b->w && b->x < a->x + a->w + 1 &&
           a->y - 1 < b->y + b->h && b->y < a->y + a->h + 1;
}

/* The box of the picture of the body in this slot, as drawn this frame. False
 * when the drawing side has not seen it yet. */
static bool picture_box(Scene *sc, const Camera *cam, const Sim *s, int slot,
                        float tick_fraction, NameBox *out)
{
    if (slot >= sc->anim.capacity || !sc->anim.slots[slot].seen) {
        return false;
    }
    AnimPose p;
    anim_pose(&sc->anim, s, slot, tick_fraction, sc->body_ms, &p);
    int sx, sy;
    camera_to_screen(cam, p.x, p.y, &sx, &sy);
    int left, top, right, bottom;
    drawn_box(sc, cam, s, slot, &p, sx, sy, &left, &top, &right, &bottom);
    *out = (NameBox){.x = left, .y = top, .w = right - left, .h = bottom - top};
    return true;
}

/* Finds a place for the name of the body in this slot that leaves the view
 * and the boxes already placed clear: under the body, as always when there
 * is room, else above it, else a row lower under it. With above, the other way
 * up: above it, else under it, else a row higher. tries is how many of the
 * three places to look at. False, and nothing
 * placed, when none is free: a name left out reads better than two names
 * over each other ("ThubaisRousougin"). */
static bool place_name(Scene *sc, const Camera *cam, const Sim *s, int slot,
                       float tick_fraction, bool above, int tries,
                       const NameBox *placed, int n_placed, NameBox *out)
{
    NameBox body;
    if (!picture_box(sc, cam, s, slot, tick_fraction, &body)) {
        return false;
    }
    out->faint = false;
    name_from_id(s->pool.items[slot].id, out->name, sizeof(out->name));
    /* A pixel of the background on each side, so the name reads over grass. */
    out->w = text_width(out->name) + 2;
    out->h = TEXT_H;
    /* Centred on the picture, a pixel clear of its ink. */
    out->x = (body.x + body.x + body.w) / 2 - out->w / 2;
    int under = body.y + body.h + 1, over = body.y - TEXT_H - 1;
    int row = TEXT_H + 1;
    int places[3] = {above ? over : under, above ? under : over,
                     above ? over - row : under + row};
    for (int t = 0; t < tries; t++) {
        out->y = places[t];
        if (out->x < 0 || out->y < 0 || out->x + out->w > cam->view_w ||
            out->y + TEXT_H > cam->view_h) {
            continue;
        }
        bool clear = true;
        for (int i = 0; i < n_placed && clear; i++) {
            clear = !names_meet(out, &placed[i]);
        }
        if (clear) {
            return true;
        }
    }
    return false;
}

static void draw_name(Canvas *c, const NameBox *b, int view_x, int view_y)
{
    if (b->faint) {
        canvas_mix_rect_clip(c, view_x + b->x, view_y + b->y, b->w, b->h,
                             to_pixel(BACKGROUND), NAME_FAINT_KEEP, whole(c));
    } else {
        canvas_rect(c, view_x + b->x, view_y + b->y, b->w, b->h, to_pixel(BACKGROUND));
    }
    text_draw(c, view_x + b->x + 1, view_y + b->y, b->name, to_pixel(b->colour));
}

/* Whether a name for cr would float over a dim land or sea it is not really
 * on: underwater, a land animal is a faint shape on the shore, a level up, and
 * from the sky the same for one on the ground below. */
static bool on_other_level(const Camera *cam, const Creature *cr)
{
    int home = levels_home(cr);
    return (cam->level == LEVEL_UNDERWATER && home != LEVEL_UNDERWATER) ||
           (cam->level == LEVEL_SKY && home != LEVEL_SKY);
}

/* One of the followed creature's family in the view. */
typedef struct {
    int slot;
    int far; /* how far it stands from the followed one, in cells squared */
    WatchKin kin;
} Relative;

/* The nearest relatives looked at for a name: more than are shown, so one
 * with no room leaves its place to the next. */
#define RELATIVES_TRIED (4 * SCENE_FAMILY_NAMES)

/* Whether a gets its name before b: close family before the rest of the line,
 * then the nearest, then the lower id. */
static bool names_first(const Sim *s, const Relative *a, const Relative *b)
{
    bool a_line = a->kin == WATCH_KIN_LINE, b_line = b->kin == WATCH_KIN_LINE;
    if (a_line != b_line) {
        return b_line;
    }
    if (a->far != b->far) {
        return a->far < b->far;
    }
    return s->pool.items[a->slot].id < s->pool.items[b->slot].id;
}

/* The followed creature's family in the view and on its level, but not the one
 * in the slot skip, in the order of names_first, at most RELATIVES_TRIED;
 * returns how many. Distances are between cells, so the order changes only when somebody
 * steps, not within a tick, and equal ones go by id: names do not flicker. */
static int near_relatives(const Camera *cam, const Sim *s, const Creature *followed,
                          int skip, Relative *out)
{
    const World *w = &s->world;
    int ppc = camera_ppc(cam);
    int n = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *cr = &s->pool.items[i];
        if (!cr->alive || i == skip) {
            continue;
        }
        WatchKin kin = watch_kin(followed, cr);
        if (kin == WATCH_KIN_NONE || on_other_level(cam, cr)) {
            continue;
        }
        int sx, sy;
        camera_to_screen(cam, (float)cr->x, (float)cr->y, &sx, &sy);
        if (sx <= -ppc || sy <= -ppc || sx >= cam->view_w || sy >= cam->view_h) {
            continue;
        }
        int dx = wrapped_delta(followed->x, cr->x, w->w);
        int dy = wrapped_delta(followed->y, cr->y, w->h);
        Relative r = {.slot = i, .far = dx * dx + dy * dy, .kin = kin};
        /* Kept sorted: those further off move down one, the last off the end. */
        int pos = n;
        while (pos > 0 && names_first(s, &r, &out[pos - 1])) {
            pos--;
        }
        if (pos == RELATIVES_TRIED) {
            continue;
        }
        n = n < RELATIVES_TRIED ? n + 1 : n;
        for (int k = n - 1; k > pos; k--) {
            out[k] = out[k - 1];
        }
        out[pos] = r;
    }
    return n;
}

static Colour kin_colour(WatchKin kin)
{
    switch (kin) {
    case WATCH_KIN_PARENT:
        return NAME_PARENT;
    case WATCH_KIN_SIBLING:
        return NAME_SIBLING;
    case WATCH_KIN_YOUNG:
        return NAME_YOUNG;
    default:
        return NAME_LINE;
    }
}

void scene_draw_names(Scene *sc, Canvas *c, const Camera *cam,
                      const Sim *s, const Creature *followed,
                      const Creature *storied, float tick_fraction,
                      int view_x, int view_y)
{
    if (camera_sprite_size(cam) != 16) {
        return; /* Far and World: bodies of 8 pixels or less, names would bury them */
    }
    NameBox placed[NAME_BOXES];
    int n_placed = 0;
    /* Pointer subtraction gives the slot: how many Creatures from the start
     * of the pool the pointer is, not how many bytes. */
    int followed_slot = followed != NULL ? (int)(followed - s->pool.items) : -1;
    int storied_slot = storied != NULL ? (int)(storied - s->pool.items) : -1;
    /* The followed creature first, so its name always has the place under
     * it. */
    if (followed_slot >= 0 &&
        place_name(sc, cam, s, followed_slot, tick_fraction, false, 3, placed, n_placed,
                   &placed[n_placed])) {
        placed[n_placed++].colour = WHITE;
    }
    /* The creature whose life story is open, when it is not the followed
     * one. */
    if (storied_slot >= 0 && storied_slot != followed_slot && storied->alive &&
        !on_other_level(cam, storied) &&
        place_name(sc, cam, s, storied_slot, tick_fraction, false, 3, placed, n_placed,
                   &placed[n_placed])) {
        placed[n_placed++].colour = WHITE;
    }
    /* The followed creature's family, off its picture as well. */
    if (followed_slot >= 0) {
        if (picture_box(sc, cam, s, followed_slot, tick_fraction, &placed[n_placed])) {
            n_placed++; /* its name stays "": nothing to draw */
        }
        Relative near[RELATIVES_TRIED];
        int n_near = near_relatives(cam, s, followed, storied_slot, near);
        int shown = 0;
        for (int i = 0; i < n_near && shown < SCENE_FAMILY_NAMES; i++) {
            bool line = near[i].kin == WATCH_KIN_LINE;
            if (place_name(sc, cam, s, near[i].slot, tick_fraction, true, line ? 2 : 3, placed,
                           n_placed, &placed[n_placed])) {
                placed[n_placed].colour = kin_colour(near[i].kin);
                placed[n_placed++].faint = line;
                shown++;
            }
        }
    }
    /* Drawn back to front, the followed creature's last, though no two
     * overlap. */
    for (int i = n_placed - 1; i >= 0; i--) {
        if (placed[i].name[0] != '\0') {
            draw_name(c, &placed[i], view_x, view_y);
        }
    }
}

/* ---- The panel's bodies: the enlarged view and the family strip ----
 *
 * Both stand their animals on a strip of ground (ground_strip.h). */

/* The largest scale, up to max_scale, at which the resting picture fits the
 * box with a pixel of air each side and the ground under it; else 1. Worked
 * out from the resting picture, not the frame drawn, so the scale does not
 * jump between frames of one cycle. */
static int scale_to_fit(const SpritePicture *rest, int w, int h, int max_scale)
{
    int ink_w = rest->x1 - rest->x0, ink_h = rest->y1 - rest->y0;
    for (int scale = max_scale; scale > 1; scale--) {
        if ((ink_w + 2) * scale <= w && (ink_h + GROUND_STRIP_ROWS + 1) * scale <= h) {
            return scale;
        }
    }
    return 1;
}

/*
 * One body on a strip of ground in the box (x, y, w, h): ground, shadow, then
 * body, eye and scars, all cut to the box. d holds the picture to draw, its
 * palette, flip, eyes and scale; this sets its foot. rest gives where the body
 * stands: its ground point one art pixel below the ground line, and its inked
 * box centred across the box, so the animal stays put while its frames change.
 */
static void draw_on_ground(Canvas *c, BodyDraw *d, const SpritePicture *rest, int scars,
                           int salt, int x, int y, int w, int h)
{
    CanvasClip clip = {x, y, w, h};
    int line_y = ground_strip_draw(c, x, y, w, h, d->scale, salt, clip);
    if (rest->x1 <= rest->x0 || d->pic.x1 <= d->pic.x0) {
        return; /* an empty picture */
    }
    /* Where the resting ink falls with the ground point at column 0: a copy
     * of d with the resting picture, since body_box reads the picture. */
    BodyDraw standing = *d;
    standing.pic = *rest;
    standing.foot_x = 0;
    standing.foot_y = 0;
    int left, top, right, bottom;
    body_box(&standing, &left, &top, &right, &bottom);
    d->foot_x = x + w / 2 - (left + right) / 2;
    d->foot_y = line_y + d->scale;
    int shadow_x = d->foot_x + d->pic.shadow_dx * (d->flip ? -1 : 1) * d->scale;
    canvas_darken_ellipse(c, shadow_x, d->foot_y, d->pic.shadow_rx * d->scale,
                          d->pic.shadow_ry * d->scale, BODY_SHADOW_KEEP, clip);
    paint_creature(c, d, scars, 0, 0, clip);
}

void scene_draw_followed(Scene *sc, Canvas *c, const Sim *s,
                         const Creature *followed, uint64_t now_ms, int x, int y)
{
    int slot = (int)(followed - s->pool.items);
    if (slot >= sc->anim.capacity || !sc->anim.slots[slot].seen) {
        return;
    }
    /* What it is doing in the world this moment: the same action, frame,
     * blink, facing and flash, from the detailed pictures. */
    AnimPose p;
    anim_pose(&sc->anim, s, slot, 0.0f, now_ms, &p);
    SpriteBody b = sprite_body(followed, &s->set, SPRITE_BASE_DETAIL);
    /* rest is a copy of the picture's description. Its ink pointer may be
     * reused by the next sprite_picture call, but only its numbers (its box
     * and ground point) are read after that. */
    SpritePicture rest = sprite_picture(&sc->sprites, &b, ACTION_REST, 0);
    /* Sized by the side view's rest, then drawn the way it faces. */
    b.facing = (uint8_t)p.facing; /* an ART_FACING_ value, under 3 */
    b.shape = p.shape;    /* its posture too (step 2) */
    BodyDraw d;
    d.pic = sprite_picture(&sc->sprites, &b, p.action, p.frame);
    d.palette = slot_palette(sc, followed, slot, b.species, p.grey);
    d.scale = scale_to_fit(&rest, SCENE_ENLARGED_W, SCENE_ENLARGED_H, 2);
    d.flip = p.flip && d.pic.facing == ART_FACING_SIDE;
    d.eyes = p.eyes;
    d.keep = 256; /* the panel draws every body clear */
    SpritePalette flashed;
    if (p.flash > 0.0f) {
        sprite_palette_flash(&flashed, d.palette, p.flash);
        d.palette = &flashed;
    }
    draw_on_ground(c, &d, &rest, recent_hit_count(followed, s->tick), b.species, x, y,
                   SCENE_ENLARGED_W, SCENE_ENLARGED_H);
}

/* A family's sample as a body: its species from the founder's id (lineage),
 * the role of its rounded traits and its mean real size, the choice
 * sprite_body makes for a living creature. */
static SpriteBody sample_body(const FamilySample *sample, uint32_t lineage, int base)
{
    BodyTraits rounded = species_round(&sample->traits);
    int species = species_pick(lineage, species_role(&rounded), sample->body_size);
    return sprite_body_of(&sample->traits, species, sample->body_size, base);
}

void scene_draw_sample(Scene *sc, Canvas *c, const FamilySample *sample,
                       uint32_t lineage, uint64_t now_ms, int x, int y)
{
    SpriteBody b = sample_body(sample, lineage, SPRITE_BASE_DETAIL);
    SpritePalette palette;
    sprite_palette(&palette, b.species, sample->hue);
    SpritePicture rest = sprite_picture(&sc->sprites, &b, ACTION_REST, 0);
    /* Resting and breathing, its pace and blinks from the founder's id as a
     * creature's come from its own. */
    int frame = pose_frame(now_ms, lineage, ACTION_REST,
                           pose_cycle_seconds(&b, ACTION_REST));
    BodyDraw d;
    d.pic = sprite_picture(&sc->sprites, &b, ACTION_REST, frame);
    d.palette = &palette;
    d.scale = scale_to_fit(&rest, SCENE_ENLARGED_W, SCENE_ENLARGED_H, 2);
    d.flip = false;
    d.eyes = pose_eyes(now_ms, lineage);
    d.keep = 256; /* the panel draws every body clear */
    draw_on_ground(c, &d, &rest, 0, b.species, x, y, SCENE_ENLARGED_W, SCENE_ENLARGED_H);
}

/* The portraits' common part: b resting in hue, frame and eyes as given,
 * scaled to fit the box. salt picks the ground strip's tufts. */
static void portrait_body(Scene *sc, Canvas *c, SpriteBody b, float hue, int frame,
                          float eyes, int max_scale, int salt, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    SpritePalette palette;
    sprite_palette(&palette, b.species, hue);
    SpritePicture rest = sprite_picture(&sc->sprites, &b, ACTION_REST, 0);
    BodyDraw d;
    d.pic = sprite_picture(&sc->sprites, &b, ACTION_REST, frame);
    d.palette = &palette;
    d.scale = scale_to_fit(&rest, w, h, max_scale);
    d.flip = false;
    d.eyes = eyes;
    d.keep = 256;
    draw_on_ground(c, &d, &rest, 0, salt, x, y, w, h);
}

void scene_draw_portrait(Scene *sc, Canvas *c, const Sim *s, const Creature *body,
                         bool still, uint64_t now_ms, int max_scale, int x, int y,
                         int w, int h)
{
    SpriteBody b = sprite_body(body, &s->set, SPRITE_BASE_DETAIL);
    int frame = still ? 0
                      : pose_frame(now_ms, body->id, ACTION_REST,
                                   pose_cycle_seconds(&b, ACTION_REST));
    float eyes = still ? 0.0f : pose_eyes(now_ms, body->id);
    portrait_body(sc, c, b, body->genome.g[GENE_HUE], frame, eyes, max_scale, b.species,
                  x, y, w, h);
}

void scene_draw_portrait_sample(Scene *sc, Canvas *c, const FamilySample *sample,
                                uint32_t lineage, int max_scale, int x, int y, int w,
                                int h)
{
    SpriteBody b = sample_body(sample, lineage, SPRITE_BASE_DETAIL);
    portrait_body(sc, c, b, sample->hue, 0, 0.0f, max_scale, b.species, x, y, w, h);
}

void scene_draw_strip(Scene *sc, Canvas *c, const Families *f, uint32_t lineage,
                      int x, int y, int w)
{
    FamilySample samples[FAMILY_STRIP];
    int n = family_strip(f, lineage, samples);
    scene_draw_strip_samples(sc, c, samples, n, lineage, x, y, w);
}

void scene_draw_strip_samples(Scene *sc, Canvas *c, const FamilySample *samples,
                              int n, uint32_t lineage, int x, int y, int w)
{
    int columns = w / SCENE_STRIP_CELL_W;
    if (columns > SCENE_STRIP_COLUMNS) {
        columns = SCENE_STRIP_COLUMNS;
    }
    /* Row by row, oldest first, never more rows than the strip has. */
    int shown = columns * SCENE_STRIP_LINES;
    for (int i = 0; i < n && i < shown; i++) {
        SpriteBody b = sample_body(&samples[i], lineage, SPRITE_BASE_NORMAL);
        SpritePalette palette;
        sprite_palette(&palette, b.species, samples[i].hue);
        BodyDraw d;
        d.pic = sprite_picture(&sc->sprites, &b, ACTION_REST, 0);
        d.palette = &palette;
        d.scale = 1;
        d.flip = false;
        d.eyes = 1.0f;
        d.keep = 256;
        /* draw_on_ground reads rest after d.pic: both are the same picture,
         * so a copy of the description serves. */
        SpritePicture rest = d.pic;
        draw_on_ground(c, &d, &rest, 0, i, x + (i % columns) * SCENE_STRIP_CELL_W,
                       y + (i / columns) * SCENE_STRIP_CELL_H, SCENE_STRIP_CELL_W,
                       SCENE_STRIP_CELL_H);
    }
}

/* One line in the box, cut with "..." to the pixels left inside it. */
static void over_line(Canvas *c, const char *text, int x, int y, int bottom,
                      int max_w, Colour fg)
{
    if (y + TEXT_H > bottom || max_w <= 0) {
        return;
    }
    /* text_draw stops at the terminator, so cutting means copying. */
    char cut[APP_OVER_COLS + 32];
    text_cut(text, max_w, cut, sizeof(cut));
    text_draw(c, x, y, cut, to_pixel(fg));
}

void scene_draw_game_over(Canvas *c, const Sim *s, const char *keys, int x, int y,
                          int w, int h)
{
    char lines[APP_OVER_LINES][APP_OVER_COLS];
    int n = app_game_over_lines(s, lines);
    int longest = text_width(keys);
    for (int i = 0; i < n; i++) {
        int len = text_width(lines[i]);
        longest = len > longest ? len : longest;
    }
    /* One empty line above, below, and before the keys; 8 pixels each side. */
    int box_w = longest + 2 * TEXT_FIXED_W;
    int box_h = (n + 4) * TEXT_H;
    box_w = box_w < w ? box_w : w;
    box_h = box_h < h ? box_h : h;
    if (box_w <= 0 || box_h <= 0) {
        return;
    }
    int left = x + (w - box_w) / 2;
    int top = y + (h - box_h) / 2;
    int bottom = top + box_h;
    canvas_rect(c, left, top, box_w, box_h, to_pixel(PALETTE_TEXT_BACKGROUND));
    int text_w = box_w - 2 * TEXT_FIXED_W;
    int text_x = left + TEXT_FIXED_W;
    for (int i = 0; i < n; i++) {
        over_line(c, lines[i], text_x, top + (i + 1) * TEXT_H, bottom, text_w,
                  PALETTE_TEXT);
    }
    over_line(c, keys, text_x, top + (n + 2) * TEXT_H, bottom, text_w, PALETTE_TEXT);
}
