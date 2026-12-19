#include "test.h"

#include <string.h> /* memcmp, memcpy */

#include "art.h"
#include "content.h" /* content_get */
#include "sprite.h"

/* All nine traits at one value. */
static BodyTraits all_traits(float v)
{
    BodyTraits t = {v, v, v, v, v, v, v, v, v, 0, 0, 0};
    return t;
}

/* The lab's hunter genes: long legs (0.5, rounded to 2/3), no other part. */
static BodyTraits hunter(void)
{
    BodyTraits t = {0.85f, 0.5f, 0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0, 0, 0};
    return species_round(&t);
}

/* A raster with the small grid set, as skeleton_raster leaves it. */
static void small_grid(SkeletonRaster *r)
{
    r->w = SKELETON_W;
    r->h = SKELETON_H;
    r->ox = SKELETON_OX;
    r->oy = SKELETON_OY;
}

/* Every land species has frames for every action; a species with no art set
 * (the sea's four in the public build, and one past the last species) has
 * none, and is drawn by the skeleton. */
static void test_clips(void)
{
    BodyTraits t = hunter();
    for (int sp = 0; sp < SPECIES_COUNT; sp++) {
        if (SPECIES[sp].plan != PLAN_LAND) {
            if (content_get()->art_sets == NULL) {
                CHECK(art_clip(sp, ACTION_REST, &t) == NULL);
            }
            continue;
        }
        for (int a = 0; a < ACTION_DRAWN; a++) {
            const ArtClip *clip = art_clip(sp, a, &t);
            CHECK(clip != NULL && clip->frames > 0);
        }
        CHECK(art_scale_for(sp, 30, 20) > 0.0f);
    }
    for (int a = 0; a < ACTION_DRAWN; a++) {
        CHECK(art_clip(SPECIES_COUNT, a, &t) == NULL);
    }
    CHECK(art_clip(SPECIES_WOLF, -1, &t) == NULL);
    CHECK(art_clip(SPECIES_WOLF, ACTION_COUNT, &t) == NULL);
    CHECK(art_scale_for(SPECIES_COUNT, 30, 20) == 0.0f);
    CHECK(art_scale_for(SPECIES_WOLF, 0, 20) == 0.0f);
}

/* Plates, a horn, a fin or long legs keep the species' frames: a part the
 * frames do not show is painted over them as a layer, never by falling back
 * to the skeleton's body. */
static void test_parts_keep_frames(void)
{
    BodyTraits t = hunter();
    t.armour = 1.0f;
    CHECK(art_clip(SPECIES_WOLF, ACTION_REST, &t) != NULL);
    t = hunter();
    t.weapon = 2.0f / 3.0f;
    CHECK(art_clip(SPECIES_WOLF, ACTION_REST, &t) != NULL);
    t = hunter();
    t.swim = 1.0f;
    CHECK(art_clip(SPECIES_WOLF, ACTION_REST, &t) != NULL);
    t = hunter();
    t.legs = 1.0f;
    CHECK(art_clip(SPECIES_WOLF, ACTION_REST, &t) != NULL);
    BodyTraits all = all_traits(1.0f);
    for (int sp = 0; sp < SPECIES_COUNT; sp++) {
        if (SPECIES[sp].plan != PLAN_LAND) {
            continue; /* no frames in the public build: the skeleton draws it */
        }
        CHECK(art_clip(sp, ACTION_WALK, &all) != NULL);
    }
}

/* A set with an air clip list: a body up in the air takes the air clip for
 * an action that has one and its ground clip for one that has none; a body
 * on the ground always takes the ground clip; a set with no air list
 * (clip_aloft NULL) gives the ground clip up there too. */
static void test_aloft_clip(void)
{
    static const uint8_t ink[1] = {INK_BASE};
    static const ArtFrame frame[1] = {{1, 1, 0, 0, -1, -1, ink}};
    static ArtClip ground[ACTION_COUNT], air[ACTION_COUNT];
    for (int a = 0; a < ACTION_DRAWN; a++) {
        ground[a] = (ArtClip){1, frame};
        air[a] = (ArtClip){0, NULL};
    }
    air[ACTION_WALK] = (ArtClip){1, frame};
    ArtSet set = {SPECIES_EAGLE, 0, 1, 1, ground, {{NULL, NULL}, {NULL, NULL}, {NULL, NULL}},
                  air, {NULL, NULL}, {NULL, NULL},
                  {{{NULL, NULL}, {NULL, NULL}, {NULL, NULL}}, {{NULL, NULL}, {NULL, NULL}, {NULL, NULL}}}};
    BodyTraits up = hunter(), down = hunter();
    up.aloft = 1.0f;
    down.aloft = 0.0f;
    CHECK(art_clip_in(&set, ACTION_WALK, &up) == &air[ACTION_WALK]);
    CHECK(art_clip_in(&set, ACTION_WALK, &down) == &ground[ACTION_WALK]);
    CHECK(art_clip_in(&set, ACTION_SLEEP, &up) == &ground[ACTION_SLEEP]);
    CHECK(art_clip_in(&set, ACTION_SLEEP, &down) == &ground[ACTION_SLEEP]);
    set.clip_aloft = NULL;
    CHECK(art_clip_in(&set, ACTION_WALK, &up) == &ground[ACTION_WALK]);
    CHECK(art_clip_in(NULL, ACTION_WALK, &up) == NULL);
    CHECK(art_clip_in(&set, ACTION_COUNT, &up) == NULL);
    /* The public build's frames have no air lists: up or down, the same clip. */
    for (int s = 0; s < ART_SET_COUNT; s++) {
        CHECK(ART_SETS[s].clip_aloft == NULL);
    }
    CHECK(art_clip(SPECIES_WOLF, ACTION_WALK, &up) == art_clip(SPECIES_WOLF, ACTION_WALK, &down));
}

/* The public build has no north or south frames: every body asked for one
 * gets none, so it keeps the side view; the side facing is art_clip's. A pack
 * (make CONTENT=...) may bring its own: the wolf, which has no painted part,
 * then gets the pack's walk seen from behind or the front, and none where the
 * pack has none. */
static void test_facing_clip(void)
{
    BodyTraits t = hunter();
    for (int s = 0; s < ART_SET_COUNT; s++) {
        CHECK(ART_SETS[s].clip_facing[0] == NULL && ART_SETS[s].clip_facing[1] == NULL);
        CHECK(ART_SETS[s].clip_aloft_facing[0] == NULL &&
              ART_SETS[s].clip_aloft_facing[1] == NULL);
    }
    const ArtSet *wolf = art_set(SPECIES_WOLF);
    CHECK(wolf != NULL);
    for (int f = ART_FACING_NORTH; wolf != NULL && f <= ART_FACING_SOUTH; f++) {
        const ArtClip *clips = wolf->clip_facing[f - 1];
        bool drawn = clips != NULL && clips[ACTION_WALK].frames > 0;
        CHECK(drawn == (content_get()->art_set_count > 0));
        CHECK(art_clip_facing(SPECIES_WOLF, ACTION_WALK, &t, f) ==
              (drawn ? &clips[ACTION_WALK] : NULL));
    }
    CHECK(art_clip_facing(SPECIES_WOLF, ACTION_WALK, &t, ART_FACING_SIDE) ==
          art_clip(SPECIES_WOLF, ACTION_WALK, &t));
    CHECK(art_clip_facing(SPECIES_WOLF, ACTION_WALK, &t, 7) == NULL);
    /* Nor has it layers for them. */
    for (int s = 0; s < ART_SET_COUNT; s++) {
        for (int f = 0; f < 2; f++) {
            for (int p = 0; p < ART_PART_COUNT; p++) {
                CHECK(ART_SETS[s].layer_facing[f][p][ART_SIZE_MEDIUM] == NULL &&
                      ART_SETS[s].layer_facing[f][p][ART_SIZE_FULL] == NULL);
            }
        }
    }
}

/* A made-up set seen from behind: walk and graze frames there, plates over
 * both from the side but only over the walk from behind. A plated body
 * walking up the screen gets the back frames with the back plates; grazing,
 * whose back plates were not made, it keeps the side view; from the front,
 * with no frames at all, too. A body with no plates gets the back frames
 * for both; a horn with no layer from any side changes nothing. */
static void test_facing_layers(void)
{
    static const uint8_t ink[1] = {INK_BASE};
    static const ArtFrame frame[1] = {{1, 1, 0, 0, -1, -1, ink}};
    static ArtClip side[ACTION_COUNT], back[ACTION_COUNT];
    static ArtClip plates[ACTION_COUNT], back_plates[ACTION_COUNT];
    for (int a = 0; a < ACTION_COUNT; a++) {
        side[a] = plates[a] = (ArtClip){(int16_t)(a < ACTION_DRAWN), frame};
        back[a] = back_plates[a] = (ArtClip){0, NULL};
    }
    back[ACTION_WALK] = back[ACTION_GRAZE] = (ArtClip){1, frame};
    back_plates[ACTION_WALK] = (ArtClip){1, frame};
    ArtSet set = {SPECIES_GAZELLE, 0, 1, 1, side,
                  {{NULL, plates}, {NULL, NULL}, {NULL, NULL}}, NULL, {back, NULL},
                  {NULL, NULL}, {{{NULL, NULL}, {NULL, NULL}, {NULL, NULL}}, {{NULL, NULL}, {NULL, NULL}, {NULL, NULL}}}};
    set.layer_facing[ART_FACING_NORTH - 1][ART_PART_ARMOUR][ART_SIZE_FULL] = back_plates;
    BodyTraits plated = all_traits(0.0f);
    plated.armour = 1.0f;
    CHECK(art_clip_facing_in(&set, ACTION_WALK, &plated, ART_FACING_NORTH) ==
          &back[ACTION_WALK]);
    CHECK(art_clip_facing_in(&set, ACTION_GRAZE, &plated, ART_FACING_NORTH) == NULL);
    CHECK(art_clip_facing_in(&set, ACTION_WALK, &plated, ART_FACING_SOUTH) == NULL);
    /* The layers: the back plates from behind, the side ones from the side
     * (the medium gene takes the full layer, as no medium one was made). */
    const ArtClip *out[ART_PART_COUNT];
    int missing = -1;
    CHECK(art_layers_facing_in(&set, ACTION_WALK, &plated, ART_FACING_NORTH, out,
                               &missing) == 1);
    CHECK(out[ART_PART_ARMOUR] == &back_plates[ACTION_WALK] && missing == 0);
    CHECK(art_layers_facing_in(&set, ACTION_GRAZE, &plated, ART_FACING_NORTH, out,
                               &missing) == 0);
    CHECK(out[ART_PART_ARMOUR] == NULL && missing == 1);
    plated.armour = 2.0f / 3.0f;
    CHECK(art_layers_facing_in(&set, ACTION_WALK, &plated, ART_FACING_SIDE, out,
                               &missing) == 1);
    CHECK(out[ART_PART_ARMOUR] == &plates[ACTION_WALK] && missing == 0);
    BodyTraits bare = all_traits(0.0f);
    CHECK(art_clip_facing_in(&set, ACTION_GRAZE, &bare, ART_FACING_NORTH) ==
          &back[ACTION_GRAZE]);
    BodyTraits horned = all_traits(0.0f);
    horned.weapon = 1.0f;
    CHECK(art_clip_facing_in(&set, ACTION_GRAZE, &horned, ART_FACING_NORTH) ==
          &back[ACTION_GRAZE]);
    /* A covered part asks for no layer, from any side. */
    set.covers = ART_COVERS_ARMOUR;
    plated.armour = 1.0f;
    CHECK(art_clip_facing_in(&set, ACTION_GRAZE, &plated, ART_FACING_NORTH) ==
          &back[ACTION_GRAZE]);
    CHECK(art_clip_facing_in(NULL, ACTION_WALK, &plated, ART_FACING_NORTH) == NULL);
    CHECK(art_layers_facing_in(NULL, ACTION_WALK, &plated, ART_FACING_NORTH, out,
                               &missing) == 0);
}

/* With a pack (make CONTENT=...): every land species with back and front
 * frames and a part painted from the side has that part from behind and in
 * front too, for its rest, walk and run and (since 2026-12-18) its graze,
 * bite and attack, in both sizes, frame for frame over the facing's clip; so
 * a gazelle with a horn and plates walking, running, grazing, biting or
 * striking up or down the screen is drawn from behind or the front, horn and
 * plates and all. Every species with back and front frames of its graze, bite
 * and attack shows them to a body showing every part it can, and the four
 * birds on the ground have them. The public build has none. */
static void test_facing_layers_in_pack(void)
{
    const int moving[6] = {ACTION_REST,  ACTION_WALK, ACTION_RUN,
                           ACTION_GRAZE, ACTION_BITE, ACTION_ATTACK};
    int checked = 0;
    for (int species = 0; species < SPECIES_COUNT; species++) {
        const ArtSet *set = art_set(species);
        for (int f = 0; set != NULL && f < 2; f++) {
            const ArtClip *clips = set->clip_facing[f];
            if (clips == NULL) {
                continue;
            }
            for (int p = 0; p < ART_PART_COUNT; p++) {
                for (int z = 0; z < ART_SIZE_COUNT; z++) {
                    const ArtClip *layer = set->layer_facing[f][p][z];
                    CHECK((layer == NULL) == (set->layer[p][z] == NULL));
                    for (int m = 0; layer != NULL && m < 6; m++) {
                        int a = moving[m];
                        CHECK(layer[a].frames == clips[a].frames);
                        checked += layer[a].frames > 0;
                    }
                }
            }
        }
    }
    CHECK((checked > 0) == (content_get()->art_set_count > 0));
    if (content_get()->art_set_count == 0) {
        return;
    }
    BodyTraits t = all_traits(0.0f);
    t.armour = 1.0f;
    t.weapon = 1.0f;
    const ArtSet *gazelle = art_set(SPECIES_GAZELLE);
    CHECK(gazelle != NULL);
    for (int f = ART_FACING_NORTH; gazelle != NULL && f <= ART_FACING_SOUTH; f++) {
        for (int m = 0; m < 6; m++) {
            int a = moving[m];
            CHECK(art_clip_facing(SPECIES_GAZELLE, a, &t, f) ==
                  &gazelle->clip_facing[f - 1][a]);
            const ArtClip *out[ART_PART_COUNT];
            int missing = -1;
            CHECK(art_layers_facing(SPECIES_GAZELLE, a, &t, f, out, &missing) == 2);
            CHECK(missing == 0);
            CHECK(out[ART_PART_ARMOUR] == &gazelle->layer_facing[f - 1][ART_PART_ARMOUR]
                                                               [ART_SIZE_FULL][a]);
            CHECK(out[ART_PART_WEAPON] == &gazelle->layer_facing[f - 1][ART_PART_WEAPON]
                                                               [ART_SIZE_FULL][a]);
        }
    }
    /* Every body showing every part: wherever the back or front clip of an
     * action done in place exists, it is the one drawn. */
    const int in_place[3] = {ACTION_GRAZE, ACTION_BITE, ACTION_ATTACK};
    BodyTraits all = all_traits(1.0f);
    all.aloft = 0.0f;
    for (int species = 0; species < SPECIES_COUNT; species++) {
        const ArtSet *set = art_set(species);
        for (int f = 0; set != NULL && f < 2; f++) {
            for (int m = 0; set->clip_facing[f] != NULL && m < 3; m++) {
                int a = in_place[m];
                if (set->clip_facing[f][a].frames > 0) {
                    CHECK(art_clip_facing(species, a, &all, f + 1) ==
                          &set->clip_facing[f][a]);
                }
            }
        }
    }
    /* The birds on the ground peck, bite and strike from behind and the front. */
    const int birds[4] = {SPECIES_EAGLE, SPECIES_VULTURE, SPECIES_PARROT, SPECIES_OWL};
    for (int b = 0; b < 4; b++) {
        for (int f = ART_FACING_NORTH; f <= ART_FACING_SOUTH; f++) {
            for (int m = 0; m < 3; m++) {
                CHECK(art_clip_facing(birds[b], in_place[m], &t, f) != NULL);
            }
        }
    }
}

/* Whether row y of frame f has an inked pixel in columns x0..x1. */
static bool row_inked(const ArtFrame *f, int y, int x0, int x1)
{
    for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < f->w; x++) {
        if (f->ink[y * f->w + x] != INK_NONE) {
            return true;
        }
    }
    return false;
}

/* The inked columns of row y, first and last, as *lo and *hi; false when the
 * row is empty. */
static bool row_span(const ArtFrame *f, int y, int *lo, int *hi)
{
    *lo = f->w;
    *hi = -1;
    for (int x = 0; x < f->w; x++) {
        if (f->ink[y * f->w + x] != INK_NONE) {
            *lo = x < *lo ? x : *lo;
            *hi = x;
        }
    }
    return *hi >= 0;
}

/* With a pack: every back and front set stands on its feet (2026-12-19). The
 * rest's first frame's anchor row is inked, and whatever lies below it (a
 * tail toward the viewer, the beaver's and the otter's from behind) comes
 * down between two feet on that row: the anchor row has pixels wholly left
 * and wholly right of every pixel below it, so the view stands where the
 * side view's feet do, not on the tail's tip. The public build has none. */
static void test_facing_feet_anchor(void)
{
    int sets = 0, hanging = 0;
    for (int species = 0; species < SPECIES_COUNT; species++) {
        const ArtSet *set = art_set(species);
        for (int f = 0; set != NULL && f < 2; f++) {
            const ArtClip *clips = set->clip_facing[f];
            if (clips == NULL || clips[ACTION_REST].frames == 0) {
                continue;
            }
            const ArtFrame *fr = &clips[ACTION_REST].frame[0];
            sets++;
            CHECK(fr->ay >= 0 && fr->ay < fr->h);
            if (fr->ay < 0 || fr->ay >= fr->h) {
                continue;
            }
            CHECK(row_inked(fr, fr->ay, 0, fr->w - 1));
            int lo = fr->w, hi = -1;
            for (int y = fr->ay + 1; y < fr->h; y++) {
                int a, b;
                if (row_span(fr, y, &a, &b)) {
                    lo = a < lo ? a : lo;
                    hi = b > hi ? b : hi;
                }
            }
            if (hi < 0) {
                continue; /* nothing below the feet */
            }
            hanging++;
            CHECK(row_inked(fr, fr->ay, 0, lo - 1));
            CHECK(row_inked(fr, fr->ay, hi + 1, fr->w - 1));
        }
    }
    CHECK((sets > 0) == (content_get()->art_set_count > 0));
    /* the beaver and the otter from behind, their tails on the ground */
    CHECK((hanging >= 2) == (content_get()->art_set_count > 0));
}

/* Every frame of the generated data is in range: inks, sizes, eye. */
static void test_data_in_range(void)
{
    for (int s = 0; s < ART_SET_COUNT; s++) {
        CHECK(ART_SETS[s].stand_w > 0 && ART_SETS[s].stand_h > 0);
        for (int a = 0; a < ACTION_DRAWN; a++) {
            const ArtClip *clip = &ART_SETS[s].clip[a];
            for (int i = 0; i < clip->frames; i++) {
                const ArtFrame *f = &clip->frame[i];
                CHECK(f->w > 0 && f->h > 0);
                CHECK(f->w <= SKELETON_DETAIL_W && f->h <= SKELETON_DETAIL_H);
                bool inks_ok = true;
                for (int k = 0; k < f->w * f->h; k++) {
                    inks_ok = inks_ok && f->ink[k] < INK_COUNT;
                }
                CHECK(inks_ok);
                CHECK((f->ex == -1 && f->ey == -1) ||
                      (f->ex >= 0 && f->ex < f->w && f->ey >= 0 && f->ey < f->h));
            }
        }
    }
}

/* At scale 1 the frame comes out at its own size, its lowest row on the
 * anchor; at a half, about half as wide. */
static void test_raster_scale(void)
{
    static SkeletonRaster r;
    BodyTraits t = hunter();
    const ArtClip *clip = art_clip(SPECIES_WOLF, ACTION_REST, &t);
    const ArtFrame *f = &clip->frame[0];
    small_grid(&r);
    art_raster(&r, clip, NULL, 0, 1.0f, 30.0f, 48.0f);
    CHECK(r.x1 - r.x0 == f->w);
    CHECK(r.y1 - r.y0 == f->h);
    CHECK(r.y1 - 1 == 48);  /* the standing pose's lowest row is the anchor's */
    CHECK(r.eye_x >= r.x0 && r.eye_x < r.x1);  /* the standing wolf has an eye */
    art_raster(&r, clip, NULL, 0, 0.5f, 30.0f, 48.0f);
    int w = r.x1 - r.x0;
    CHECK(w >= f->w / 2 - 2 && w <= f->w / 2 + 2);
    /* Nothing at all for a scale of 0. */
    art_raster(&r, clip, NULL, 0, 0.0f, 30.0f, 48.0f);
    CHECK(r.x1 == r.x0);
}

/* The silhouette's fur edge is the outline, at every scale; and the same
 * arguments give the same pixels. */
static void test_raster_outline_and_pure(void)
{
    static SkeletonRaster r;
    static uint8_t first[SKELETON_W * SKELETON_H];
    BodyTraits t = hunter();
    const float scales[] = {0.3f, 0.55f, 0.8f, 1.0f};
    for (int a = 0; a < ACTION_DRAWN; a++) {
        const ArtClip *clip = art_clip(SPECIES_WOLF, a, &t);
        for (int s = 0; s < 4; s++) {
            small_grid(&r);
            art_raster(&r, clip, NULL, 1, scales[s], 30.0f, 48.0f);
            bool edges_ok = true;
            for (int y = 0; y < r.h; y++) {
                for (int x = 0; x < r.w; x++) {
                    uint8_t ink = r.ink[y * r.w + x];
                    bool edge = x == 0 || y == 0 || x == r.w - 1 || y == r.h - 1 ||
                                r.ink[y * r.w + x - 1] == INK_NONE ||
                                r.ink[y * r.w + x + 1] == INK_NONE ||
                                r.ink[(y - 1) * r.w + x] == INK_NONE ||
                                r.ink[(y + 1) * r.w + x] == INK_NONE;
                    bool fur = ink >= INK_DEEP && ink <= INK_BELLY;
                    if (fur && edge) {
                        edges_ok = false;
                    }
                }
            }
            CHECK(edges_ok);
            memcpy(first, r.ink, sizeof first);
            art_raster(&r, clip, NULL, 1, scales[s], 30.0f, 48.0f);
            CHECK(memcmp(first, r.ink, sizeof first) == 0);
        }
    }
}

/* ---- Layers, on hand-made frames ---- */

/* A 4 x 4 block of base fur, its anchor at the bottom row's third pixel. */
static const uint8_t BLOCK_INK[16] = {
    INK_BASE, INK_BASE, INK_BASE, INK_BASE, INK_BASE, INK_BASE, INK_BASE, INK_BASE,
    INK_BASE, INK_BASE, INK_BASE, INK_BASE, INK_BASE, INK_BASE, INK_BASE, INK_BASE,
};
static const ArtFrame BLOCK_FRAME = {4, 4, 2, 3, -1, -1, BLOCK_INK};
static const ArtClip BLOCK = {1, &BLOCK_FRAME};

/* A horn one pixel wide and two tall, standing on the block's top row above
 * the anchor's column: the layer's own pixel (0, 0) is the block's (2, -2),
 * so the block's anchor (2, 3) is (0, 5) in the layer's pixels. */
static const uint8_t HORN_INK[2] = {INK_HORN0 + 2, INK_HORN0 + 2};
static const ArtFrame HORN_FRAME = {1, 2, 0, 5, -1, -1, HORN_INK};
static const ArtClip HORN = {1, &HORN_FRAME};

/* One plate on the block's pixel (2, 1), and a horn pixel on the same spot. */
static const uint8_t PLATE_INK[1] = {INK_SHELL1 + 1};
static const ArtFrame PLATE_FRAME = {1, 1, 0, 2, -1, -1, PLATE_INK};
static const ArtClip PLATE = {1, &PLATE_FRAME};
static const uint8_t SPOT_INK[1] = {INK_HORN0 + 4};
static const ArtFrame SPOT_FRAME = {1, 1, 0, 2, -1, -1, SPOT_INK};
static const ArtClip SPOT = {1, &SPOT_FRAME};

/* A layer is drawn over the frame, sticks out above it, and the box grows. */
static void test_layer_drawn_on_top(void)
{
    static SkeletonRaster r;
    small_grid(&r);
    const ArtClip *layers[ART_PART_COUNT] = {NULL, NULL, &HORN};
    art_raster(&r, &BLOCK, layers, 0, 1.0f, 30.0f, 48.0f);
    /* The block covers grid x 28..31, y 45..48; the horn x 30, y 43..44. */
    CHECK(r.ink[43 * r.w + 30] == INK_HORN0 + 2);
    CHECK(r.ink[44 * r.w + 30] == INK_HORN0 + 2);
    CHECK(r.part[43 * r.w + 30] == PART_HORN);
    CHECK(r.y0 == 43 && r.y1 == 49 && r.x0 == 28 && r.x1 == 32);
    /* Without the layer the box starts at the block's top. */
    art_raster(&r, &BLOCK, NULL, 0, 1.0f, 30.0f, 48.0f);
    CHECK(r.y0 == 45);
}

/* Shrunk to a quarter, the horn is half a grid pixel tall: a frame pixel
 * would be dropped (fewer than a third of the samples), a horn pixel is
 * kept. */
static void test_layer_any_sample(void)
{
    static SkeletonRaster r;
    small_grid(&r);
    const ArtClip *layers[ART_PART_COUNT] = {NULL, NULL, &HORN};
    art_raster(&r, &BLOCK, layers, 0, 0.25f, 30.0f, 48.0f);
    int horn = 0;
    for (int i = 0; i < r.w * r.h; i++) {
        horn += r.part[i] == PART_HORN;
    }
    CHECK(horn >= 1);
    /* Armour is broad and keeps the frame's rule: one plate pixel shrunk to
     * a quarter is gone. */
    const ArtClip *plate[ART_PART_COUNT] = {&PLATE, NULL, NULL};
    art_raster(&r, &BLOCK, plate, 0, 0.25f, 30.0f, 48.0f);
    int shell = 0;
    for (int i = 0; i < r.w * r.h; i++) {
        shell += r.part[i] == PART_SHELL;
    }
    CHECK(shell == 0);
}

/* Armour and a horn on the same pixel: the horn, drawn last, wins; the plate
 * alone is armour, marked as shell. */
static void test_layer_order(void)
{
    static SkeletonRaster r;
    small_grid(&r);
    const ArtClip *plate_only[ART_PART_COUNT] = {&PLATE, NULL, NULL};
    art_raster(&r, &BLOCK, plate_only, 0, 1.0f, 30.0f, 48.0f);
    CHECK(r.ink[46 * r.w + 30] == INK_SHELL1 + 1);
    CHECK(r.part[46 * r.w + 30] == PART_SHELL);
    const ArtClip *both[ART_PART_COUNT] = {&PLATE, NULL, &SPOT};
    art_raster(&r, &BLOCK, both, 0, 1.0f, 30.0f, 48.0f);
    CHECK(r.ink[46 * r.w + 30] == INK_HORN0 + 4);
    CHECK(r.part[46 * r.w + 30] == PART_HORN);
}

/* art_layers on the real sets: nothing under PART_FROM, nothing for a part
 * the frames cover, nothing for a bad action; every slot NULL then. */
static void test_art_layers_pick(void)
{
    const ArtClip *out[ART_PART_COUNT];
    BodyTraits none = all_traits(0.0f);
    CHECK(art_layers(SPECIES_OTTER, ACTION_REST, &none, out) == 0);
    CHECK(out[0] == NULL && out[1] == NULL && out[2] == NULL);
    BodyTraits all = all_traits(1.0f);
    art_layers(SPECIES_ARMADILLO, ACTION_REST, &all, out);
    CHECK(out[ART_PART_ARMOUR] == NULL);  /* its frames are all shell */
    art_layers(SPECIES_OTTER, ACTION_REST, &all, out);
    CHECK(out[ART_PART_SWIM] == NULL);    /* its frames are a swimmer's */
    CHECK(art_layers(SPECIES_OTTER, ACTION_COUNT, &all, out) == 0);
    /* An otter with plates and a horn gets both layers; with a medium gene
     * (2/3) it gets the medium layer, a different, smaller one. */
    BodyTraits armed = all_traits(0.0f);
    armed.armour = 1.0f;
    armed.weapon = 1.0f;
    CHECK(art_layers(SPECIES_OTTER, ACTION_WALK, &armed, out) == 2);
    CHECK(out[ART_PART_ARMOUR] != NULL && out[ART_PART_WEAPON] != NULL);
    const ArtClip *full_armour = out[ART_PART_ARMOUR];
    armed.armour = 2.0f / 3.0f;
    art_layers(SPECIES_OTTER, ACTION_WALK, &armed, out);
    CHECK(out[ART_PART_ARMOUR] != NULL && out[ART_PART_ARMOUR] != full_armour);
    /* Generated parts come in both sizes: every species with a full layer
     * has a medium one, so art.c's fall-back to the full layer is unused. */
    for (int s = 0; s < ART_SET_COUNT; s++) {
        for (int p = 0; p < ART_PART_COUNT; p++) {
            CHECK((ART_SETS[s].layer[p][ART_SIZE_FULL] == NULL) ==
                  (ART_SETS[s].layer[p][ART_SIZE_MEDIUM] == NULL));
        }
    }
    /* A gene of 1/3 shows no part. */
    armed.armour = 1.0f / 3.0f;
    art_layers(SPECIES_OTTER, ACTION_WALK, &armed, out);
    CHECK(out[ART_PART_ARMOUR] == NULL);
    /* A swimming wolf keeps its own body: swim layers are never painted
     * (Nicolas, 2026-11-13; the gene only changes what steps cost). */
    BodyTraits swimmer = all_traits(0.0f);
    swimmer.swim = 1.0f;
    CHECK(art_layers(SPECIES_WOLF, ACTION_RUN, &swimmer, out) == 0);
    for (int s = 0; s < ART_SET_COUNT; s++) {
        CHECK(ART_SETS[s].layer[ART_PART_SWIM][ART_SIZE_MEDIUM] == NULL);
        CHECK(ART_SETS[s].layer[ART_PART_SWIM][ART_SIZE_FULL] == NULL);
    }
    CHECK(art_layers(SPECIES_COUNT, ACTION_REST, &all, out) == 0);
}

/* Every painted layer has its base clip's frame count, frame N over frame N,
 * and its frames are in range like the base frames. */
static void test_layers_match_clips(void)
{
    for (int s = 0; s < ART_SET_COUNT; s++) {
        for (int p = 0; p < ART_PART_COUNT; p++) {
            for (int z = 0; z < ART_SIZE_COUNT; z++) {
                const ArtClip *clips = ART_SETS[s].layer[p][z];
                for (int a = 0; clips != NULL && a < ACTION_DRAWN; a++) {
                    CHECK(clips[a].frames == ART_SETS[s].clip[a].frames);
                    for (int i = 0; i < clips[a].frames; i++) {
                        const ArtFrame *f = &clips[a].frame[i];
                        CHECK(f->w > 0 && f->h > 0 && f->ex == -1 && f->ey == -1);
                        bool inks_ok = true;
                        for (int k = 0; k < f->w * f->h; k++) {
                            inks_ok = inks_ok && f->ink[k] < INK_COUNT;
                        }
                        CHECK(inks_ok);
                    }
                }
            }
        }
    }
}

/* Through the cache: art on draws the frames, off the skeleton, and turning
 * it over forgets the pictures kept. */
static void test_cache_art_switch(void)
{
    static SpriteCache c;
    CHECK(sprite_cache_init(&c, 32, 4));
    CHECK(c.art);
    BodyTraits t = all_traits(0.0f);
    t.size = 0.85f;
    t.meat = 1.0f;
    SpriteBody b = sprite_body_of(&t, SPECIES_WOLF, 2.5f, SPRITE_BASE_NORMAL);
    SpritePicture with_art = sprite_picture(&c, &b, ACTION_WALK, 0);
    int art_w = with_art.w, art_h = with_art.h;
    CHECK(with_art.eye_x >= 0);
    long builds = c.builds;
    sprite_cache_set_art(&c, true);  /* no change: nothing forgotten */
    sprite_picture(&c, &b, ACTION_WALK, 0);
    CHECK(c.builds == builds);
    sprite_cache_set_art(&c, false);
    SpritePicture drawn = sprite_picture(&c, &b, ACTION_WALK, 0);
    CHECK(c.builds == builds + 1);
    CHECK(drawn.w != art_w || drawn.h != art_h);
    /* The art's standing body covers about what the skeleton's does. */
    SpritePicture stand_drawn = sprite_picture(&c, &b, ACTION_REST, 0);
    sprite_cache_set_art(&c, true);
    SpritePicture stand_art = sprite_picture(&c, &b, ACTION_REST, 0);
    int area_drawn = stand_drawn.w * stand_drawn.h, area_art = stand_art.w * stand_art.h;
    CHECK(area_art * 4 >= area_drawn * 3 && area_art * 4 <= area_drawn * 5);
    /* Far has no eye, art or not. */
    SpriteBody far = sprite_body_of(&t, SPECIES_WOLF, 2.5f, SPRITE_BASE_FAR);
    SpritePicture pf = sprite_picture(&c, &far, ACTION_REST, 0);
    CHECK(pf.eye_x == -1 && pf.eye_y == -1);
    /* Every action and size fits its grid. */
    for (int level = 0; level < 8; level++) {
        float sizes[8] = {0.3f, 0.7f, 1.5f, 2.5f, 3.5f, 5.0f, 7.0f, 10.0f};
        SpriteBody bl = sprite_body_of(&t, SPECIES_WOLF, sizes[level], SPRITE_BASE_NORMAL);
        for (int a = 0; a < ACTION_DRAWN; a++) {
            SpritePicture p = sprite_picture(&c, &bl, a, 5);
            CHECK(p.w > 0 && p.w <= SKELETON_W && p.h > 0 && p.h <= SKELETON_H);
        }
    }
    sprite_cache_free(&c);
}

/* FNV-1a over a byte block, carried on from h: a pixel's bytes mixed into a
 * running number, so one number stands for many pictures. */
static uint64_t mix_bytes(uint64_t h, const void *bytes, size_t n)
{
    const uint8_t *b = bytes;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ b[i]) * 1099511628211u;
    }
    return h;
}

/* The pixels art_raster drew on 2026-11-17, before it learned to sample only
 * where the frame lands: every species, action, the first two frames, with
 * every part painted over, at five shrinks and two anchors (one so far left
 * that the body runs off the grid). The number below is what the old loop
 * gave. A change to what the frames look like re-pins it, with a reason in
 * the commit; a speed change never may. */
#define RASTER_PIN 0x8568525c92b4d6a6u
static void test_raster_pinned(void)
{
    static SkeletonRaster r;
    BodyTraits t = all_traits(1.0f);
    const float scales[] = {1.0f, 0.6f, 0.33f, 0.2f, 0.125f};
    const float anchors[2][2] = {{30.0f, 48.0f}, {3.5f, 20.0f}};
    uint64_t h = 1469598103934665603u;
    /* The seventeen land species: the sea's have no built-in frames. */
    for (int sp = 0; sp < SPECIES_SHARK; sp++) {
        for (int a = 0; a < ACTION_DRAWN; a++) {
            const ArtClip *clip = art_clip(sp, a, &t);
            const ArtClip *layers[ART_PART_COUNT];
            art_layers(sp, a, &t, layers);
            for (int fr = 0; fr < 2; fr++) {
                for (size_t s = 0; s < sizeof scales / sizeof scales[0]; s++) {
                    for (int k = 0; k < 2; k++) {
                        small_grid(&r);
                        art_raster(&r, clip, layers, fr, scales[s], anchors[k][0],
                                   anchors[k][1]);
                        size_t cells = (size_t)r.w * (size_t)r.h;
                        h = mix_bytes(h, r.ink, cells);
                        h = mix_bytes(h, r.part, cells);
                        int box[6] = {r.x0, r.y0, r.x1, r.y1, r.eye_x, r.eye_y};
                        h = mix_bytes(h, box, sizeof box);
                    }
                }
            }
        }
    }
    if (h != RASTER_PIN) {
        fprintf(stderr, "test_raster_pinned: got 0x%llxu\n", (unsigned long long)h);
    }
    CHECK(h == RASTER_PIN);
}

int main(void)
{
    test_clips();
    test_parts_keep_frames();
    test_aloft_clip();
    test_facing_clip();
    test_facing_layers();
    test_facing_layers_in_pack();
    test_facing_feet_anchor();
    test_data_in_range();
    test_raster_scale();
    test_raster_outline_and_pure();
    test_layer_drawn_on_top();
    test_layer_any_sample();
    test_layer_order();
    test_art_layers_pick();
    test_layers_match_clips();
    test_cache_art_switch();
    test_raster_pinned();
    TEST_SUMMARY();
}
