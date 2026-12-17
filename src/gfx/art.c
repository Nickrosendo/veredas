#include "art.h"

#include "content.h"

#include <math.h>   /* ceilf, floorf, sqrtf */
#include <string.h> /* memset */

/* The most samples taken across one grid pixel, each way: enough for a
 * picture shrunk to an eighth. */
#define ART_SAMPLES_MAX 8

const ArtSet *art_set_in(const ArtSet *sets, int count, int species)
{
    for (int i = 0; sets != NULL && i < count; i++) {
        if (sets[i].species == species) {
            return &sets[i];
        }
    }
    return NULL;
}

const ArtSet *art_set(int species)
{
    const Content *pack = content_get();
    const ArtSet *found = art_set_in(pack->art_sets, pack->art_set_count, species);
    return found != NULL ? found : art_set_in(ART_SETS, ART_SET_COUNT, species);
}

/* The set's air clip for this action when the body is up and one was drawn,
 * else NULL. action is in range. */
static const ArtClip *aloft_clip(const ArtSet *set, int action, const BodyTraits *traits)
{
    if (traits == NULL || !(traits->aloft > 0.5f) || set->clip_aloft == NULL) {
        return NULL;
    }
    const ArtClip *clip = &set->clip_aloft[action];
    return clip->frames > 0 ? clip : NULL;
}

const ArtClip *art_clip_in(const ArtSet *set, int action, const BodyTraits *traits)
{
    if (set == NULL || action < 0 || action >= ACTION_COUNT) {
        return NULL;
    }
    /* Parts never change the answer: every body uses its species' frames. */
    const ArtClip *up = aloft_clip(set, action, traits);
    if (up != NULL) {
        return up;
    }
    const ArtClip *clip = &set->clip[action];
    return clip->frames > 0 ? clip : NULL;
}

const ArtClip *art_clip(int species, int action, const BodyTraits *traits)
{
    return art_clip_in(art_set(species), action, traits);
}

int art_fallback(int action)
{
    switch (action) {
    case ACTION_STANCE:
    case ACTION_HURT:
        return ACTION_REST;
    case ACTION_FALL:
        return ACTION_SLEEP;
    default:
        return action;
    }
}

int art_action(int species, int action, const BodyTraits *traits)
{
    if (art_fallback(action) == action) {
        return action; /* one of the old seven */
    }
    if (art_clip(species, action, traits) == NULL) {
        return art_fallback(action);
    }
    const ArtClip *layers[ART_PART_COUNT];
    if (art_layers(species, art_fallback(action), traits, layers) > 0) {
        return art_fallback(action);
    }
    return action;
}

/* One part's layer clip for this action, or NULL: the size the gene asks
 * for, or the full one when that size was not painted. gene is the rounded
 * one, so 1 means full and anything from PART_FROM below it medium. table is
 * the set's layer, or one of its layer_facing, for this part: its
 * ART_SIZE_COUNT pointers. */
static const ArtClip *layer_for(const ArtClip *const table[ART_SIZE_COUNT], float gene,
                                int action)
{
    if (gene < PART_FROM) {
        return NULL;
    }
    int size = gene >= 1.0f ? ART_SIZE_FULL : ART_SIZE_MEDIUM;
    const ArtClip *clips = table[size];
    if (clips == NULL) {
        clips = table[ART_SIZE_FULL];
    }
    if (clips == NULL || clips[action].frames <= 0) {
        return NULL;
    }
    /* clips points at ACTION_COUNT clips in a row; + action steps to this
     * action's, the same as &clips[action]. */
    return clips + action;
}

int art_layers(int species, int action, const BodyTraits *traits,
               const ArtClip *out[ART_PART_COUNT])
{
    return art_layers_facing(species, action, traits, ART_FACING_SIDE, out, NULL);
}

int art_layers_facing(int species, int action, const BodyTraits *traits, int facing,
                      const ArtClip *out[ART_PART_COUNT], int *missing)
{
    return art_layers_facing_in(art_set(species), action, traits, facing, out, missing);
}

int art_layers_facing_in(const ArtSet *set, int action, const BodyTraits *traits, int facing,
                         const ArtClip *out[ART_PART_COUNT], int *missing)
{
    for (int p = 0; p < ART_PART_COUNT; p++) {
        out[p] = NULL;
    }
    if (missing != NULL) {
        *missing = 0;
    }
    if (set == NULL || action < 0 || action >= ACTION_COUNT ||
        facing < ART_FACING_SIDE || facing >= ART_FACINGS) {
        return 0;
    }
    /* A layer is cut frame for frame from a ground clip: none over an air one. */
    if (aloft_clip(set, action, traits) != NULL) {
        return 0;
    }
    /* Each part's gene, by ART_PART_ slot, and whether the frames cover it. */
    const float gene[ART_PART_COUNT] = {
        [ART_PART_ARMOUR] = traits->armour, [ART_PART_SWIM] = traits->swim,
        [ART_PART_WEAPON] = traits->weapon,
    };
    const unsigned covered[ART_PART_COUNT] = {
        [ART_PART_ARMOUR] = ART_COVERS_ARMOUR, [ART_PART_SWIM] = ART_COVERS_SWIM,
        [ART_PART_WEAPON] = ART_COVERS_WEAPON,
    };
    int filled = 0;
    for (int p = 0; p < ART_PART_COUNT; p++) {
        /* A covered part is in the frames already: no layer over it. */
        if (set->covers & covered[p]) {
            continue;
        }
        const ArtClip *side = layer_for(set->layer[p], gene[p], action);
        if (facing == ART_FACING_SIDE) {
            out[p] = side;
        } else {
            /* set->layer_facing[facing - 1][p] is an array of ART_SIZE_COUNT
             * pointers; passed to a function it becomes a pointer to its
             * first one, the same type layer_for takes. */
            out[p] = layer_for(set->layer_facing[facing - 1][p], gene[p], action);
            if (side != NULL && out[p] == NULL && missing != NULL) {
                (*missing)++;
            }
        }
        filled += out[p] != NULL;  /* a comparison is an int, 0 or 1, in C */
    }
    return filled;
}

float art_scale_for(int species, int w, int h)
{
    const ArtSet *set = art_set(species);
    if (set == NULL || set->stand_w <= 0 || set->stand_h <= 0 || w <= 0 || h <= 0) {
        return 0.0f;
    }
    /* The casts to float before multiplying: the products are small here, but
     * float keeps the division from rounding to a whole number. */
    return sqrtf(((float)w * (float)h) / ((float)set->stand_w * (float)set->stand_h));
}

static bool inked_at(const SkeletonRaster *r, int x, int y)
{
    if (x < 0 || y < 0 || x >= r->w || y >= r->h) {
        return false;
    }
    return r->ink[y * r->w + x] != INK_NONE;
}

/* Whether a pixel of this ink turns into the outline at the silhouette's
 * edge: the fur's shades and the mane's (a mane is as thick as fur), but not
 * a horn or a tusk, which can be one or two pixels thin and would turn all
 * outline. */
static bool takes_outline(uint8_t ink)
{
    return (ink >= INK_DEEP && ink <= INK_BELLY) ||
           (ink >= INK_MANE0 && ink < INK_MANE0 + 5);
}

/* Where each sample of a row (or a column) of grid pixels lands in a frame:
 * for grid pixel g of lo..hi-1 and sample s of `samples` across it, the art
 * pixel at[(g - lo) * samples + s], the anchor pixel's middle sitting on the
 * grid anchor's. Worked out once a picture, one axis at a time, so the
 * samples of every grid pixel are only looked up: x depends on the column
 * and y on the row, never on both. The sums are written exactly as before
 * they were split by axis, so each sample lands on the same art pixel. */
typedef struct {
    int lo, hi;
    int at[SKELETON_DETAIL_W * ART_SAMPLES_MAX];  /* the largest grid's width */
} SampleAxis;

static void sample_axis(SampleAxis *out, int lo, int hi, int samples, float scale,
                        float anchor_grid, int anchor_art)
{
    out->lo = lo;
    out->hi = hi;
    for (int g = lo; g < hi; g++) {
        for (int s = 0; s < samples; s++) {
            float p = (float)g + ((float)s + 0.5f) / (float)samples;
            float a = (float)anchor_art + 0.5f + (p - anchor_grid - 0.5f) / scale;
            out->at[(g - lo) * samples + s] = (int)floorf(a);
        }
    }
}

/* How many of one grid pixel's samples landed on each ink, kept from one
 * grid pixel to the next: count[k] is 0 for every ink but the n listed in
 * touched, so a pixel clears only the few inks it met instead of all
 * INK_COUNT of them (a picture has thousands of grid pixels, and a new
 * picture is made about 65 times a frame at Far on a crowded world,
 * 2026-12-06). Start it with counts_start. */
typedef struct {
    int count[INK_COUNT];
    uint8_t touched[INK_COUNT];
    int n;
} SampleCounts;

static void counts_start(SampleCounts *c)
{
    for (int k = 0; k < INK_COUNT; k++) {
        c->count[k] = 0;
    }
    c->n = 0;
}

/* Counts how many of grid pixel (gx, gy)'s samples land on each ink of frame
 * f into c, and returns how many landed on any ink. Each sample row's place in
 * the frame is looked up once for the whole row, and a sample outside the
 * frame is skipped, as art_ink's empty answer did. */
static int count_samples(const ArtFrame *f, const SampleAxis *xs, const SampleAxis *ys,
                         int gx, int gy, int samples, SampleCounts *c)
{
    int inked = 0;
    const int *ax = &xs->at[(gx - xs->lo) * samples];
    const int *ay = &ys->at[(gy - ys->lo) * samples];
    for (int sy = 0; sy < samples; sy++) {
        int y = ay[sy];
        if (y < 0 || y >= f->h) {
            continue;
        }
        /* The cast: y was checked against h, so the index fits. */
        const uint8_t *row = f->ink + (size_t)y * (size_t)f->w;
        for (int sx = 0; sx < samples; sx++) {
            int x = ax[sx];
            if (x < 0 || x >= f->w) {
                continue;
            }
            uint8_t ink = row[x];
            if (ink != INK_NONE && ink < INK_COUNT) {
                /* count[ink]++ == 0: the first sample on this ink lists it. */
                if (c->count[ink]++ == 0) {
                    c->touched[c->n++] = ink;
                }
                inked++;
            }
        }
    }
    return inked;
}

/* The ink most samples landed on, the lowest-numbered of a tie (as a loop
 * over every ink from 1 up, taking only a count strictly above the best,
 * gives), INK_NONE when none; and c cleared for the next grid pixel. */
static int counts_take_best(SampleCounts *c)
{
    int best = INK_NONE, best_count = 0;
    for (int i = 0; i < c->n; i++) {
        int k = c->touched[i];
        int v = c->count[k];
        if (v > best_count || (v == best_count && v > 0 && k < best)) {
            best = k;
            best_count = v;
        }
        c->count[k] = 0;
    }
    c->n = 0;
    return best;
}

/* c cleared for the next grid pixel, when its counts are not used. */
static void counts_clear(SampleCounts *c)
{
    for (int i = 0; i < c->n; i++) {
        c->count[c->touched[i]] = 0;
    }
    c->n = 0;
}

/* The grid columns lo..hi-1 where a frame `size` art pixels long, its anchor
 * pixel at `anchor_art`, can land when that pixel's middle sits on grid
 * position `anchor_grid`: sample_ink's sum turned round, so art 0 and art
 * `size` give the two ends. One pixel more on each side, so a float rounded
 * differently there cannot lose a sample; clamped to the grid's 0..limit.
 * Every grid pixel outside it would take only empty samples, so skipping it
 * draws the same picture: at far zoom the frame covers a few dozen of the
 * grid's 3,584 pixels, and each one takes up to 64 samples. */
static void frame_span(int size, int anchor_art, float scale, float anchor_grid,
                       int limit, int *lo, int *hi)
{
    float first = anchor_grid + 0.5f + (0.0f - (float)anchor_art - 0.5f) * scale;
    float last = anchor_grid + 0.5f + ((float)size - (float)anchor_art - 0.5f) * scale;
    int a = (int)floorf(first) - 1;
    int b = (int)ceilf(last) + 1;
    *lo = a < 0 ? 0 : (a > limit ? limit : a);
    *hi = b < 0 ? 0 : (b > limit ? limit : b);
}

/* The PART_ value a layer's pixels are given, by ART_PART_ slot. */
static const uint8_t LAYER_PART[ART_PART_COUNT] = {
    [ART_PART_ARMOUR] = PART_SHELL, [ART_PART_SWIM] = PART_BODY,
    [ART_PART_WEAPON] = PART_HORN,
};

/* Whether a part is thin enough to vanish in a shrink: a horn or a fin can be
 * one art pixel thick. Plates are as broad as the body under them. */
static const bool LAYER_THIN[ART_PART_COUNT] = {
    [ART_PART_ARMOUR] = false, [ART_PART_SWIM] = true, [ART_PART_WEAPON] = true,
};

/* Draws one layer frame over the raster: a grid pixel takes the layer ink
 * most of its layer samples have, when any sample is a layer pixel (thin
 * parts) or at least a third are (broad ones, like the frame itself: with
 * "any", plates swallowed a small body whole). The inked box (*x0..*y1)
 * grows to hold what is drawn. */
static void draw_layer(SkeletonRaster *r, const ArtFrame *f, uint8_t part, bool thin,
                       int samples, float scale, float anchor_x, float anchor_y,
                       int *x0, int *y0, int *x1, int *y1)
{
    int gx0, gx1, gy0, gy1;
    frame_span(f->w, f->ax, scale, anchor_x, r->w, &gx0, &gx1);
    frame_span(f->h, f->ay, scale, anchor_y, r->h, &gy0, &gy1);
    SampleAxis xs, ys;
    sample_axis(&xs, gx0, gx1, samples, scale, anchor_x, f->ax);
    sample_axis(&ys, gy0, gy1, samples, scale, anchor_y, f->ay);
    SampleCounts counts;
    counts_start(&counts);
    for (int gy = gy0; gy < gy1; gy++) {
        for (int gx = gx0; gx < gx1; gx++) {
            int inked = count_samples(f, &xs, &ys, gx, gy, samples, &counts);
            if (inked == 0 || (!thin && 3 * inked < samples * samples)) {
                counts_clear(&counts);
                continue;
            }
            /* A thin part's outline loses to its fill when a picture shrinks:
             * a horn two pixels of ivory wide inside a one-pixel outline
             * otherwise came out as a dark spike. */
            if (thin && inked > counts.count[INK_OUTLINE]) {
                counts.count[INK_OUTLINE] = 0;
            }
            int best = counts_take_best(&counts);
            r->ink[gy * r->w + gx] = (uint8_t)best;
            r->part[gy * r->w + gx] = part;
            *x0 = gx < *x0 ? gx : *x0;
            *y0 = gy < *y0 ? gy : *y0;
            *x1 = gx + 1 > *x1 ? gx + 1 : *x1;
            *y1 = gy + 1 > *y1 ? gy + 1 : *y1;
        }
    }
}

void art_raster(SkeletonRaster *r, const ArtClip *clip, const ArtClip *const *layers,
                int frame, float scale, float anchor_x, float anchor_y)
{
    size_t cells = (size_t)r->w * (size_t)r->h;
    memset(r->ink, INK_NONE, cells);
    memset(r->part, PART_NONE, cells);
    r->x0 = r->y0 = r->x1 = r->y1 = 0;
    r->eye_x = r->eye_y = -1;
    r->eye_big = false;
    r->shapes = 0;
    r->body_dx = 0.0f;
    if (clip == NULL || clip->frames <= 0 || !(scale > 0.0f)) {
        return;
    }
    int n = clip->frames;
    const ArtFrame *f = &clip->frame[(frame % n + n) % n];

    /* Samples per grid pixel each way: one when the art is not shrunk, more
     * when one grid pixel covers several art pixels. */
    int samples = (int)ceilf(1.0f / scale);
    samples = samples < 1 ? 1 : (samples > ART_SAMPLES_MAX ? ART_SAMPLES_MAX : samples);
    int total = samples * samples;

    bool any = false;
    int x0 = r->w, y0 = r->h, x1 = 0, y1 = 0;
    int gx0, gx1, gy0, gy1;
    frame_span(f->w, f->ax, scale, anchor_x, r->w, &gx0, &gx1);
    frame_span(f->h, f->ay, scale, anchor_y, r->h, &gy0, &gy1);
    /* Where every sample lands, worked out once for the whole frame (about
     * 4 KB each, on the stack). */
    SampleAxis xs, ys;
    sample_axis(&xs, gx0, gx1, samples, scale, anchor_x, f->ax);
    sample_axis(&ys, gy0, gy1, samples, scale, anchor_y, f->ay);
    /* How many samples landed on each ink: SampleCounts holds an array
     * sized by the enum's last value, as a C array's length must be known
     * when the program is compiled, and INK_COUNT is. */
    SampleCounts counts;
    counts_start(&counts);
    for (int gy = gy0; gy < gy1; gy++) {
        for (int gx = gx0; gx < gx1; gx++) {
            int inked = count_samples(f, &xs, &ys, gx, gy, samples, &counts);
            /* Fewer than a third of the samples inked: left empty. A third,
             * not a half, so a leg one art pixel wide survives a shrink to a
             * third (half lost the legs of the smallest wolves). */
            if (3 * inked < total || inked == 0) {
                counts_clear(&counts);
                continue;
            }
            int best = counts_take_best(&counts);
            /* The cast: best is an INK_ value, under INK_COUNT. */
            r->ink[gy * r->w + gx] = (uint8_t)best;
            r->part[gy * r->w + gx] = PART_BODY;
            any = true;
            x0 = gx < x0 ? gx : x0;
            y0 = gy < y0 ? gy : y0;
            x1 = gx + 1 > x1 ? gx + 1 : x1;
            y1 = gy + 1 > y1 ? gy + 1 : y1;
        }
    }
    /* The layers, in slot order, each its own frame of the same number. */
    for (int p = 0; layers != NULL && p < ART_PART_COUNT; p++) {
        const ArtClip *layer = layers[p];
        if (layer == NULL || layer->frames <= 0) {
            continue;
        }
        int ln = layer->frames;
        draw_layer(r, &layer->frame[(frame % ln + ln) % ln], LAYER_PART[p], LAYER_THIN[p],
                   samples, scale, anchor_x, anchor_y, &x0, &y0, &x1, &y1);
        any = any || x1 > x0;
    }
    if (!any) {
        return;
    }
    /* The silhouette's edge becomes the outline: only fur and mane shades, so
     * a horn one or two pixels thin keeps its colour instead of turning all
     * outline.
     * Changing a pixel to the outline keeps it inked, so the test of a later
     * pixel's neighbours gives the same answer whichever order they are
     * visited in. */
    for (int gy = y0; gy < y1; gy++) {
        for (int gx = x0; gx < x1; gx++) {
            uint8_t here = r->ink[gy * r->w + gx];
            if (takes_outline(here) &&
                (!inked_at(r, gx - 1, gy) || !inked_at(r, gx + 1, gy) ||
                 !inked_at(r, gx, gy - 1) || !inked_at(r, gx, gy + 1))) {
                r->ink[gy * r->w + gx] = INK_OUTLINE;
            }
        }
    }
    /* The rim: light under a top edge, shadow over a bottom one. Only base
     * pixels change and only into light or shadow, so no pixel's test is
     * changed by an earlier one. */
    for (int gy = y0; gy < y1; gy++) {
        for (int gx = x0; gx < x1; gx++) {
            uint8_t *ink = &r->ink[gy * r->w + gx];
            if (*ink != INK_BASE) {
                continue;
            }
            if (gy > 0 && r->ink[(gy - 1) * r->w + gx] == INK_OUTLINE) {
                *ink = INK_LIGHT;
            } else if (gy + 1 < r->h && r->ink[(gy + 1) * r->w + gx] == INK_OUTLINE) {
                *ink = INK_SHADOW;
            }
        }
    }
    r->x0 = x0;
    r->y0 = y0;
    r->x1 = x1;
    r->y1 = y1;
    if (f->ex >= 0 && f->ey >= 0) {
        /* The eye pixel's middle, taken to the grid the way the samples were. */
        float gx = anchor_x + 0.5f + ((float)f->ex + 0.5f - (float)f->ax - 0.5f) * scale;
        float gy = anchor_y + 0.5f + ((float)f->ey + 0.5f - (float)f->ay - 0.5f) * scale;
        int ex = (int)floorf(gx), ey = (int)floorf(gy);
        if (inked_at(r, ex, ey)) {
            r->eye_x = ex;
            r->eye_y = ey;
        }
    }
}

const ArtClip *art_clip_facing(int species, int action, const BodyTraits *traits,
                               int facing)
{
    return art_clip_facing_in(art_set(species), action, traits, facing);
}

const ArtClip *art_clip_facing_in(const ArtSet *set, int action, const BodyTraits *traits,
                                  int facing)
{
    if (facing == ART_FACING_SIDE) {
        return art_clip_in(set, action, traits);
    }
    if (set == NULL || action < 0 || action >= ACTION_COUNT ||
        (facing != ART_FACING_NORTH && facing != ART_FACING_SOUTH)) {
        return NULL;
    }
    bool up = traits != NULL && traits->aloft > 0.5f;
    const ArtClip *clips = up ? set->clip_aloft_facing[facing - 1]
                              : set->clip_facing[facing - 1];
    if (clips == NULL || clips[action].frames <= 0) {
        return NULL;
    }
    /* A painted part (a horn, plates) with no layer seen from behind or
     * from the front for this action (a lowered head's graze, bite or
     * strike): such a body keeps the side view, part and all. The fight's
     * clips have no layers of their own, so the clip they stand in for is
     * asked, as art_action does; a body showing a part never gets here with
     * one of them, as art_action gave it the clip it stands in for. */
    const ArtClip *layers[ART_PART_COUNT];
    int missing = 0;
    if (!up) {
        art_layers_facing_in(set, art_fallback(action), traits, facing, layers, &missing);
        if (missing > 0) {
            return NULL;
        }
    }
    return clips + action;
}
