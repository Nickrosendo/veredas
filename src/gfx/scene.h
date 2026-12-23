/*
 * scene: draws one frame of the world into a canvas, from the simulation,
 * the camera, the sprites and tiles and the animation memory. Reads the
 * simulation only: no writes through the Sim, and none of its random numbers.
 */
#ifndef VEREDAS_SCENE_H
#define VEREDAS_SCENE_H

#include <stdbool.h>
#include <stdint.h>

#include "anim.h"
#include "camera.h"
#include "canvas.h"
#include "family.h"
#include "font.h"
#include "ui.h" /* UI_BAR_H */
#include "inspect.h"
#include "panel.h"
#include "particles.h"
#include "sim.h"
#include "ramp.h"
#include "sprite.h"
#include "tiles.h"
#include "vfx.h"

/* The overlays' clock step: glints, foam, sway, rain. While paused they are
 * what moves, so the window redraws once a step. */
#define SCENE_AMBIENT_MS 100u
/* While paused the scenery steps half as often: five pictures a second instead
 * of ten, which keeps a paused window inside its CPU rule (Nicolas's pick,
 * 2026-11-08). A whole number of running steps, so a paused picture is one a
 * running window would also have shown. */
#define SCENE_PAUSED_AMBIENT_MS (2u * SCENE_AMBIENT_MS)
/* The ground layer's water drift step: the slow ripple is redrawn this often. */
#define SCENE_DRIFT_MS 500u
/* How long the soil's colours may lag behind the world, in window time: the
 * soil changes so slowly that a second is never seen (controller's call). */
#define SCENE_COLOUR_MS 1000u
/* A sea body seen from the surface (the levels design, 5.2): it is painted as
 * keep / 256 of its own colours and the rest of the water under it, much in
 * deep water and little in the shallows, where it is half out. And it sways:
 * a drift of SCENE_SWAY_X art pixels either way and SCENE_SWAY_Y up and down,
 * once round in SCENE_SWAY_MS of body time. Tuned by eye in the window. */
#define SCENE_SEA_KEEP_DEEP 120
#define SCENE_SEA_KEEP_SHALLOW 200
#define SCENE_SWAY_MS 4200u
#define SCENE_SWAY_X 1.2f
#define SCENE_SWAY_Y 0.8f
/* The underwater level (the levels design, 5.3), tuned by eye in the window.
 * Land seen from under the water is its own colours mixed SCENE_SHORE_DIM of
 * the way to a dark blue: a dim shore. A land body there is a faint dark
 * shape, SCENE_SHAPE_KEEP 256ths of a dark colour over what is under it. A sea
 * body casts a soft shadow on the floor, SCENE_FLOOR_SHADOW_DROP art pixels
 * below its feet, keeping SCENE_FLOOR_SHADOW_KEEP 256ths of the light. Wide
 * patches of light drift over the floor from SCENE_SEA_LIGHT_SHARE of the water
 * cells, adding up to SCENE_SEA_LIGHT_KEEP 256ths of a pale sea light at their
 * middle (half of it at their edge). */
#define SCENE_SHORE_DIM 0.6f
#define SCENE_SHAPE_KEEP 160
#define SCENE_FLOOR_SHADOW_DROP 5
#define SCENE_FLOOR_SHADOW_KEEP 196
#define SCENE_SEA_LIGHT_SHARE 0.045f
#define SCENE_SEA_LIGHT_KEEP 40
/* The sky (the levels design, 5.5), tuned by eye in the window. From the sky
 * the surface is its own colours mixed SCENE_SKY_DIM of the way to a pale haze;
 * a walker there is a faint shape, SCENE_SHAPE_KEEP of a grey-blue. A flyer up
 * is drawn SCENE_AIR_RISE art pixels above its cell, with a small shadow on the
 * ground keeping SCENE_AIR_SHADOW_KEEP 256ths of the light (lighter than a
 * walker's: it is further from the ground); going up or coming down it glides
 * between the ground and that height, its shadow shrinking or growing (the
 * swoop). Clouds of four faint puffs drift over the sky from SCENE_CLOUD_SHARE
 * of the cells of a cloud field, each puff about SCENE_CLOUD_KEEP / 2 256ths
 * of white, more where the puffs overlap. */
#define SCENE_SKY_DIM 0.5f
#define SCENE_AIR_RISE 10
#define SCENE_AIR_SHADOW_KEEP 212
/* The livelier hunting design (5.3): a diving flyer's streak keeps this many
 * 256ths of white over what is under it; a glide down splashes when its rise
 * falls under SCENE_SPLASH_AT, with SCENE_SPLASH_DROPS drops. */
#define SCENE_STREAK_KEEP 96
#define SCENE_SPLASH_AT 0.3f
#define SCENE_SPLASH_DROPS 10
#define SCENE_CLOUD_SHARE 0.02f
#define SCENE_CLOUD_KEEP 110
/* The clouds' wind and rain (the air half's talk, 2026-11-21): they drift
 * SCENE_WIND_CELLS cells a second in one direction per world; where it rains
 * (rain 0..1) up to SCENE_CLOUD_RAIN_SHARE more of the cells hold one, each up
 * to SCENE_CLOUD_RAIN_THICK times thicker, fading in over SCENE_CLOUD_FADE of
 * the share; the loop looks SCENE_CLOUD_REACH cells past the view. */
#define SCENE_WIND_CELLS 0.12
#define SCENE_CLOUD_RAIN_SHARE 0.035f
/* How far into its fall (ANIM_FALL_MS) a dying body reaches the ground, when
 * its puff of dust plays (the animated effects plan). */
#define SCENE_FALL_PUFF_MS 600u
/* An animal shows at most one drawn blood burst in this much body time
 * (window time), however many blows it takes; the spark shows each blow. */
#define SCENE_BLOOD_GAP_MS 2000u
#define SCENE_CLOUD_RAIN_THICK 0.6f
#define SCENE_CLOUD_FADE 0.005f
#define SCENE_CLOUD_REACH 3
/* The number of tree pictures: 2 sizes, VEG_MAX densities, big or not, bare or
 * not, fruit or not (a content pack's drawn fruit trees), TILE_VARIANTS variants
 * and 3 sways. */
#define SCENE_TREES (2 * VEG_MAX * 2 * 2 * 2 * TILE_VARIANTS * 3)

/* What is drawn back to front: a tree or a body, standing at (foot_x, foot_y)
 * on the canvas. index is the tree's cell or the body's slot. */
enum { SCENE_ITEM_TREE, SCENE_ITEM_BODY, SCENE_ITEM_FALL };
typedef struct {
    int32_t foot_y, foot_x;
    int16_t kind;
    int32_t index;
} SceneItem;

/* The part of a tree picture its ink fills; right and bottom are the last. */
typedef struct {
    int8_t left, top, right, bottom;
} TreeBox;

/* How many steps the water's sine table has: a power of two, so a step number
 * is wrapped into the table with & (SCENE_SINE_STEPS - 1). */
#define SCENE_SINE_STEPS 1024

/* One cell's ground colours as pixels: [EDGE_NONE] the plain three steps, each
 * other edge's three worked out the first time a pixel needs them (bit e of
 * done says edge e is ready), as most cells use only one or two edges. And what
 * they were worked out from: if a cell's ground is unchanged at the next
 * redraw (most of it changes only every few dozen ticks), they are kept. */
typedef struct {
    uint32_t pixel[EDGE_KINDS][3];
    uint32_t done;
    bool known; /* false: worked out from nothing yet */
    int level;  /* the level (levels.h) they were worked out for */
    int cell, terrain, region;
    float fertility, water, snow;
} GroundPixels;

/* Index 0 of each table's first dimension is the 16-pixel size, 1 the
 * 8-pixel size. These are arrays of arrays, all one block inside the Scene:
 * rain[s][v][f] is a row table of 16 numbers, with no pointers to follow. */
typedef struct {
    /* The creatures' pictures, kept picture by picture (sprite.h). */
    SpriteCache sprites;
    /* Per pool slot: its creature's colours, and the id and species they were
     * made for (palette_species PALETTE_NONE: not made yet); they are made
     * again when either changes. And the body each slot is drawn as this frame. */
    SpritePalette *palettes;
    uint32_t *palette_id;
    uint8_t *palette_species;
    uint8_t *palette_grey; /* the grey step each was made with (slot_palette) */
    SpriteBody *bodies;
    int slots;
    Anim anim;
    /* Dust, leaves, blood, fur and z's: a pool inside the Scene (40 KB), so
     * nothing is allocated for them. */
    Particles particles;
    /* The drawn effects playing (vfx.h; about 9 KB, inside the Scene too),
     * the content pack's picture for each kind (NULL: none, so particles
     * instead), and for this frame whether they show at this zoom and the
     * camera's level, which colours the dust. */
    Vfx vfx;
    const VfxArt *vfx_art[VFX_KINDS];
    bool vfx_on;
    int vfx_level;
    uint16_t rain[2][TILE_VARIANTS][TILE_RAIN_FRAMES][16];
    uint8_t bones[2][TILE_VARIANTS][TILE_MAX * TILE_MAX];
    /* The ground's autotiles, built as their keys are first seen, of every
     * size the zoom steps use, kept until the cache needs their room. */
    TileCache tiles;
    /* Each visible cell's colours, plus a ring of one cell around the view,
     * since a tile's ragged edge shows its neighbours' ground. Worked out on a
     * whole redraw, and at most once a SCENE_COLOUR_MS after; the blocks grow
     * only when the view needs more cells. */
    GroundRamp *cell_ramps;
    GroundPixels *cell_pixels; /* the same cells' colours as pixels */
    /* For the same cells: what the cell's carrion looked like when drawn (0:
     * none), and whether it must be drawn again in this redraw. */
    uint32_t *cell_cover;
    bool *cell_dirty;
    int cell_ramps_capacity;
    /* Every tree picture, built at scene_init (see scene.c, tree_at), and
     * the box each one's ink fills, so drawing skips the empty part. */
    TreePicture *trees;
    TreeBox tree_box[SCENE_TREES];
    /* What is drawn back to front, each frame. Room for every body and every
     * cell of the view with its ring; grown only on a zoom or a resize. */
    SceneItem *items;
    SceneItem *items_spare; /* as many again, for merging two sorted lists */
    int items_capacity;
    int item_count; /* how many items the last frame drew */
    AnimPose *poses; /* each slot's pose this frame, for bodies drawn as items */
    /* The falling bodies this frame (the longer fights plan, Task 5), by
     * their index in the anim's ring: pose, fade, body as it died, its
     * picture's body and colours. And the body clock of the last
     * scene_update, how many falls showed then and the frame before: while
     * any shows, the ground's bones are looked at every frame, so a body's
     * bones appear as it starts to fade, not at the next tick. */
    AnimPose fall_poses[FALLS_KEPT];
    float fall_fade[FALLS_KEPT];
    const Creature *fall_body[FALLS_KEPT];
    SpriteBody fall_sprites[FALLS_KEPT];
    SpritePalette fall_palettes[FALLS_KEPT];
    uint64_t body_ms;
    /* The clock of the scene_update before the last one, and whether the
     * last one's moments are still to be shown (scene.c, moment_now). */
    uint64_t moments_after;
    bool moments_fresh;
    /* How deep the night is this frame, 0 to 1 (scene_draw_world): dark
     * bodies get a moonlit rim by it. */
    float night;
    int falls_showing, falls_showed;
    /* Every cell's tile key, and the terrain they were worked out from: keys
     * change only when the terrain does, so they are not redone each redraw. */
    uint32_t *keys;
    uint8_t *keys_terrain;
    int keys_capacity;
    bool keys_valid;
    /* The map's props (props.h): the table, content_get's unless a test sets
     * another before the first frame, and every cell's prop (an index into
     * it, or PROP_NONE), worked out with the keys, as they follow the terrain
     * alone. cell_props is NULL while prop_count is 0. */
    const struct PropArt *prop_art;
    int prop_count;
    int16_t *cell_props;
    /* sin over one turn in steps, for the water's slow ripple. */
    float sine[SCENE_SINE_STEPS];
    /* The ground as last drawn, and what it was drawn from. Most frames fall
     * between two ticks and have the same ground, so they only copy it. */
    Canvas ground;
    bool ground_valid;
    bool ground_tiled; /* drawn as tiles: cells can be redrawn one by one */
    /* Tests only: true draws a sea body clear and still (still without a
     * shadow), so a test can compare it with the surface look. */
    bool sea_clear;
    uint64_t ground_tick;
    uint64_t ground_drift_step; /* water_ms / SCENE_DRIFT_MS, not wrapped */
    uint64_t ground_colour_ms;  /* water_ms when the cells' colours were worked out */
    bool ground_colours_pending; /* a tick came since, its colours not shown yet */
    int ground_zoom;
    int ground_level; /* the level (levels.h) it shows */
    int ground_season; /* the season (years.h) its props were coloured for */
    /* Which cells it shows and where (camera_cells): all the ground takes
     * from the camera's place. A pan of less than a pixel moves the camera
     * but not one cell's pixels, and keeps the layer (2026-12-06; it was the
     * camera's exact centre before, so every such pan drew it all again). */
    CameraCells ground_cells;
} Scene;

/* How the window is divided, in pixels. */
/* The top line and the bar of buttons along the bottom. */
#define SCENE_BAR_H UI_BAR_H
#define SCENE_PANEL_W (PANEL_COLS * FONT_W)
/* Below this the window shows only a message. */
#define SCENE_MIN_COLS 20
#define SCENE_MIN_ROWS 6
#define SCENE_MIN_W (SCENE_MIN_COLS * FONT_W)
#define SCENE_MIN_H (SCENE_MIN_ROWS * FONT_H)
/* A hit shows as a scar for this many ticks, a year at the default calendar. */
#define SCENE_SCAR_TICKS 100u
/* A panel keeps at least this many text rows before the bodies get any: enough
 * for all of its lines but the family colours. */
#define SCENE_PANEL_MIN_ROWS 19
/* Rows for the enlarged view: a caption, then six of body (96 pixels). And for
 * the strip: a caption, then two lines of bodies, 48 pixels each. */
#define SCENE_ENLARGED_ROWS 7
#define SCENE_STRIP_ROWS 7
/* The enlarged view's box: the panel's width less a text column each side. */
#define SCENE_ENLARGED_W (SCENE_PANEL_W - 2 * FONT_W)
#define SCENE_ENLARGED_H ((SCENE_ENLARGED_ROWS - 1) * FONT_H)
/* The strip: SCENE_STRIP_COLUMNS bodies a line, SCENE_STRIP_LINES lines, each
 * body in a cell of its own. The panel is 160 pixels wide: four cells of 40. */
#define SCENE_STRIP_COLUMNS 4
#define SCENE_STRIP_LINES 2
#define SCENE_STRIP_CELL_W (SCENE_PANEL_W / SCENE_STRIP_COLUMNS)
#define SCENE_STRIP_CELL_H ((SCENE_STRIP_ROWS - 1) * FONT_H / SCENE_STRIP_LINES)

/* The top line on top, the bar of buttons below, the world between them and the
 * panel on the right. When the window is narrow the panel goes first. */
typedef struct {
    bool too_small;
    bool has_panel;
    int view_x, view_y, view_w, view_h;
    int panel_x, panel_y, panel_rows;
    /* Below the panel's text, family_rows rows from pixel family_y. */
    bool show_enlarged, show_strip;
    int family_y, family_rows;
    int help_y;
} Layout;

void scene_layout(Layout *l, int window_w, int window_h);

/* False when memory runs out; nothing to free then. */
bool scene_init(Scene *sc, const Sim *s);
void scene_free(Scene *sc);
/* After r: ids start again, so everything remembered is wrong. */
void scene_reset(Scene *sc);
/* Which step of the overlays' clock this time is in. While paused the water,
 * the grass and the trees are all that moves, and only once a step, so a frame
 * where this has not changed need not be drawn. */
int scene_ambient_frame(uint64_t water_ms);
/* The same, for a paused or dead world: one step per SCENE_PAUSED_AMBIENT_MS. */
int scene_paused_frame(uint64_t water_ms);
/* Once per frame, after the frame's ticks. body_ms is the body clock, which
 * stops while paused: fights advance by it. */
void scene_update(Scene *sc, const Sim *s, int ticks_per_second, uint64_t body_ms);
/*
 * Draws the camera's view with its top left corner at (view_x, view_y).
 * tick_fraction (0..1) is how far the frame is towards the next tick.
 * water_ms drives the water and keeps running while paused; body_ms drives
 * the creatures' breathing, and stops while paused.
 */
void scene_draw_world(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                      float tick_fraction, uint64_t water_ms, uint64_t body_ms,
                      int view_x, int view_y);

/* The followed creature, doing what it does in the world this moment (its
 * action, frame, blinks, facing and flash), from the detailed pictures at
 * scale 2, or 1 when its resting picture would not fit, standing on a strip of
 * ground (ground_strip.h) with its shadow. A SCENE_ENLARGED_W by SCENE_ENLARGED_H box,
 * top left corner at (x, y). */
void scene_draw_followed(Scene *sc, Canvas *c, const Sim *s,
                         const Creature *followed, uint64_t now_ms, int x, int y);
/* A family's average body in the same box, the same way, resting: its species
 * from its founder's id (lineage), its role and its mean real size, as a living
 * member's is picked. now_ms is the body clock: it breathes and blinks. */
void scene_draw_sample(Scene *sc, Canvas *c, const FamilySample *sample,
                       uint32_t lineage, uint64_t now_ms, int x, int y);
/* A portrait in any box (x, y, w, h): body, from the detailed pictures,
 * resting on a strip of ground with its shadow, as large as fits up to
 * max_scale. body need not be in the pool: the death card draws a copy of the
 * dead animal's body kept from its fall. still: its eyes shut and no breath
 * (the dead); else it breathes and blinks by now_ms (the child offered). */
void scene_draw_portrait(Scene *sc, Canvas *c, const Sim *s, const Creature *body,
                         bool still, uint64_t now_ms, int max_scale, int x, int y,
                         int w, int h);
/* A dead animal lying where it fell, its fall's last picture with the eyes
 * shut, over everything drawn so far: the death card shows which animal it is
 * about, whoever has walked onto the place since. Clipped to the view; nothing
 * at the World zoom, whose bodies are squares. body need not be in the pool. */
void scene_draw_fallen(Scene *sc, Canvas *c, const Camera *cam, const Sim *s,
                       const Creature *body, int view_x, int view_y);
/* The same for a family's sample (scene_draw_sample's body), still: the death
 * card's picture when the body itself was not kept (a restored decision). */
void scene_draw_portrait_sample(Scene *sc, Canvas *c, const FamilySample *sample,
                                uint32_t lineage, int max_scale, int x, int y, int w,
                                int h);
/* A family's bodies over time, resting at Normal size on a strip of ground,
 * oldest first, in cells of SCENE_STRIP_CELL_W by SCENE_STRIP_CELL_H: as many
 * columns as fit in w (at most SCENE_STRIP_COLUMNS), then the next line, for
 * at most SCENE_STRIP_LINES lines. Nothing when the family has no record. */
void scene_draw_strip(Scene *sc, Canvas *c, const Families *f, uint32_t lineage,
                      int x, int y, int w);
/* The same strip from samples already taken out of the records
 * (family_strip's n samples), for a screen that may not read the records
 * while another thread updates them (the window during the ancestors' years). */
void scene_draw_strip_samples(Scene *sc, Canvas *c, const FamilySample *samples,
                              int n, uint32_t lineage, int x, int y, int w);
/* A click at world point (wx, wy): follows the nearest creature within two
 * cells, going round the world's edges, or lets go when there is none. */
void scene_click(Inspect *in, const Sim *s, float wx, float wy);
/* Once per frame, after scene_update. Moves the camera to the followed creature
 * as drawn, between cells if it is gliding. Returns that creature, or NULL when
 * nobody is followed: if it has just died, the camera stays where it was. */
/* Where the falling body of the animal with this id lies, while it shows
 * (anim_fall): for the camera to stay on a followed animal's fall until it is
 * over. When level is supplied, it receives the level where the body lies;
 * when down is, whether the body has reached the ground and lies there. */
bool scene_fall_of(const Scene *sc, const Sim *s, uint32_t id, float *x, float *y,
                   int *level, bool *down);
const Creature *scene_follow(const Scene *sc, Camera *cam, Inspect *in,
                             const Sim *s, float tick_fraction);
/* Corner marks around the followed creature's picture, over the world. The
 * Scene is not const here: the picture may have to be drawn into its cache. */
void scene_draw_cursor(Scene *sc, Canvas *c, const Camera *cam,
                       const Sim *s, const Creature *followed,
                       float tick_fraction, int view_x, int view_y);

/*
 * Names on the map, at the two closest zooms only, where a name fits beside a
 * body: the followed creature's, the one whose life story page is open
 * (storied, which may be another creature, or a dead one, which gets none),
 * and, while one is followed, its family's (watch_kin): its parents, brothers,
 * sisters and young, and then the rest of its family line, those of its family
 * name, SCENE_FAMILY_NAMES in all at most.
 * Nobody else is named: a name over every giant cluttered the view. The story's
 * creature and the family are left out on a level they do not live on (a land
 * animal seen from underwater or the sky). No two names overlap: the followed
 * creature's is placed first, under its body; the story's goes under its own,
 * else above it, else a row lower. The family's come after, close family before
 * the rest of the line and those standing nearest the followed creature first,
 * each above its body, else under it, else a row higher (the line's only above
 * or under), and clear of the followed creature's picture too. A name with no
 * free place is left out, and so is one that would reach past the view. The
 * family's are quieter: a dim colour that says parent, sibling or young, and a
 * grey on a see-through box for the line. followed and storied may be NULL, and may be the
 * same creature.
 */
#define SCENE_FAMILY_NAMES 60
void scene_draw_names(Scene *sc, Canvas *c, const Camera *cam,
                      const Sim *s, const Creature *followed,
                      const Creature *storied, float tick_fraction,
                      int view_x, int view_y);

/*
 * The game over screen, a box in the middle of the area with its top left corner
 * at (x, y), holding the app's lines and then the keys. It draws nothing outside
 * the area, cutting what does not fit, and it reads only the Sim's seed and
 * records: nothing about any creature, as none is left.
 */
void scene_draw_game_over(Canvas *c, const Sim *s, const char *keys, int x, int y,
                          int w, int h);

#endif
