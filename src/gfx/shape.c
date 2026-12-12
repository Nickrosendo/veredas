#include "shape.h"

#include <math.h>   /* lroundf */
#include <string.h> /* memcpy, memset */

#include "art.h" /* the ART_FACING_ values */

bool shape_any(const Shape *sh)
{
    return sh->legs != 0 || sh->squash != 0 || sh->narrow != 0 || sh->head != 0 ||
           sh->big_eye;
}

/* The pixels of the grid in use, w * h, as one buffer on the stack: the
 * largest grid is SKELETON_DETAIL_W by SKELETON_DETAIL_H, 10,800 bytes. A
 * local, not a static, as pictures may be drawn from more than one thread. */
typedef struct {
    uint8_t ink[SKELETON_DETAIL_W * SKELETON_DETAIL_H];
} Grid;

/* Which of the n lines from lo (rows or columns) are taken out: k of them,
 * spread evenly, the middle of each k-th share. gone[i] is true for line
 * lo + i. */
static void spread(bool *gone, int n, int k)
{
    memset(gone, 0, (size_t)n * sizeof(bool));
    for (int i = 0; i < k; i++) {
        /* (2i + 1) n / 2k: the middle of the i-th of k equal shares, in
         * whole numbers, so no two lines are the same while k <= n. */
        int at = (2 * i + 1) * n / (2 * k);
        gone[at < n ? at : n - 1] = true;
    }
}

/* How many rows (or columns) a step takes out of a band of n: steps sixths
 * of it, but at least one for a step above 0 and at most half the band. */
static int lines_for(int steps, int n, float per_step)
{
    if (steps <= 0 || n < 2) {
        return 0;
    }
    int k = (int)lroundf((float)steps * per_step * (float)n);
    k = k < 1 ? 1 : k;
    return k > n / 2 ? n / 2 : k;
}

/* Takes k rows out of rows [lo, hi) of r, spread evenly; everything above
 * them drops by the rows taken out below it, so the feet stay on the ground.
 * *eye_y moves with its row. */
static void drop_rows(SkeletonRaster *r, int lo, int hi, int k, int *eye_y)
{
    if (k <= 0 || hi - lo < 2) {
        return;
    }
    bool gone[SKELETON_DETAIL_H];
    spread(gone, hi - lo, k);
    Grid g;
    memcpy(g.ink, r->ink, (size_t)(r->w * r->h));
    memset(r->ink, 0, (size_t)(r->w * r->h));
    /* From the bottom up: `below` counts the rows taken out under row y. */
    int below = 0;
    int eye_to = *eye_y;
    for (int y = r->h - 1; y >= 0; y--) {
        bool out = y >= lo && y < hi && gone[y - lo];
        if (out) {
            below++;
            continue;
        }
        if (y == *eye_y) {
            eye_to = y + below;
        }
        int to = y + below;
        memcpy(r->ink + to * r->w, g.ink + y * r->w, (size_t)r->w);
    }
    if (*eye_y >= 0) {
        *eye_y = eye_to;
    }
}

/* Takes k columns out of columns [lo, hi), spread evenly; each side closes
 * in towards the ground point's column, so the body stays over its feet. */
static void drop_columns(SkeletonRaster *r, int lo, int hi, int k, int *eye_x)
{
    if (k <= 0 || hi - lo < 2) {
        return;
    }
    bool gone[SKELETON_DETAIL_W];
    spread(gone, hi - lo, k);
    Grid g;
    memcpy(g.ink, r->ink, (size_t)(r->w * r->h));
    memset(r->ink, 0, (size_t)(r->w * r->h));
    int mid = r->ox;
    /* Left of the middle, from it leftwards: each column moves right by the
     * columns taken out between it and the middle. Right of it, the same
     * the other way. */
    for (int side = -1; side <= 1; side += 2) {
        int moved = 0;
        int x = side < 0 ? mid - 1 : mid;
        for (; x >= 0 && x < r->w; x += side) {
            if (x >= lo && x < hi && gone[x - lo]) {
                moved++;
                continue;
            }
            int to = x - side * moved;
            if (x == *eye_x) {
                *eye_x = to;
            }
            for (int y = 0; y < r->h; y++) {
                r->ink[y * r->w + to] = g.ink[y * r->w + x];
            }
        }
    }
}

/* Bends the head end: every pixel above row `cut` in columns [from, x1) moves
 * down (or up, for a negative head) by head pixels at the nose, less towards
 * `from`; a pixel at the nose by all of head (every column by all of it when
 * even). A head raised leaves a gap
 * under it, filled with the pixel just above the cut: the neck stretches. */
static void bend_head(SkeletonRaster *r, int from, int x1, int cut, int head,
                      bool even, int *eye_x, int *eye_y)
{
    int span = x1 - from;
    if (span < 1 || cut < 1 || head == 0) {
        return;
    }
    Grid g;
    memcpy(g.ink, r->ink, (size_t)(r->w * r->h));
    int eye_to = *eye_y;
    for (int x = from; x < x1; x++) {
        int shift = even ? head
                         : (int)lroundf((float)head * (float)(x - from + 1) / (float)span);
        if (shift == 0) {
            continue;
        }
        for (int y = 0; y < cut; y++) {
            r->ink[y * r->w + x] = INK_NONE;
        }
        for (int y = 0; y < cut; y++) {
            uint8_t k = g.ink[y * r->w + x];
            int to = y + shift;
            if (x == *eye_x && y == *eye_y) {
                eye_to = to;
            }
            if (k == INK_NONE || to < 0 || to >= r->h) {
                continue;
            }
            r->ink[to * r->w + x] = k;
        }
        /* Raised: the rows between the moved part and the cut get the pixel
         * at the cut's top row, so head and body stay joined. */
        for (int y = cut + shift; y < cut && shift < 0; y++) {
            if (y >= 0 && r->ink[y * r->w + x] == INK_NONE) {
                r->ink[y * r->w + x] = g.ink[(cut - 1) * r->w + x];
            }
        }
    }
    *eye_y = eye_to;
}

/* The inked box, worked out again after the pixels moved. */
static void inked_box(SkeletonRaster *r)
{
    int x0 = r->w, y0 = r->h, x1 = 0, y1 = 0;
    for (int y = 0; y < r->h; y++) {
        for (int x = 0; x < r->w; x++) {
            if (r->ink[y * r->w + x] != INK_NONE) {
                x0 = x < x0 ? x : x0;
                x1 = x + 1 > x1 ? x + 1 : x1;
                y0 = y < y0 ? y : y0;
                y1 = y + 1 > y1 ? y + 1 : y1;
            }
        }
    }
    if (x1 <= x0) {
        x0 = y0 = x1 = y1 = 0; /* nothing inked: an empty box */
    }
    r->x0 = x0;
    r->y0 = y0;
    r->x1 = x1;
    r->y1 = y1;
}

void shape_raster(SkeletonRaster *r, const Shape *sh, int facing)
{
    if (!shape_any(sh) || r->x1 <= r->x0 || r->y1 <= r->y0) {
        return;
    }
    int eye_x = r->eye_x, eye_y = r->eye_y;
    /* Rounder: columns out of the middle 80 %, so the nose and the tail
     * stay. 7 % of the length a step. */
    int w = r->x1 - r->x0;
    int lo = r->x0 + w / 10, hi = r->x1 - w / 10;
    drop_columns(r, lo, hi, lines_for(sh->narrow, hi - lo, 0.09f), &eye_x);
    /* Lower legs: rows out of the leg band, a sixth of it a step. */
    int h = r->y1 - r->y0;
    int band = (int)lroundf((float)h * SHAPE_LEG_BAND);
    drop_rows(r, r->y1 - band, r->y1, lines_for(sh->legs, band, 1.0f / 6.0f), &eye_y);
    /* Lying down: rows out of the whole body, 15 % of it a step. */
    drop_rows(r, r->y0, r->y1, lines_for(sh->squash, h, 0.15f), &eye_y);
    inked_box(r);
    if (sh->head != 0 && r->x1 > r->x0) {
        w = r->x1 - r->x0;
        h = r->y1 - r->y0;
        int cut = r->y0 + (int)lroundf((float)h * SHAPE_HEAD_BAND);
        /* A big body bends twice as far, so an elephant's head shows it. */
        int head = sh->head * (h >= 28 ? 2 : 1);
        if (facing == ART_FACING_SIDE) {
            int from = r->x0 + (int)lroundf((float)w * SHAPE_HEAD_FROM);
            bend_head(r, from, r->x1, cut, head, false, &eye_x, &eye_y);
        } else {
            /* Seen from behind or the front the head is in the middle, on
             * top: the top part of the body moves as a whole. */
            bend_head(r, r->x0, r->x1, r->y0 + (int)lroundf((float)h * 0.45f), head,
                      true, &eye_x, &eye_y);
        }
        inked_box(r);
    }
    r->eye_x = r->eye_x >= 0 ? eye_x : -1;
    r->eye_y = r->eye_y >= 0 ? eye_y : -1;
    if (sh->big_eye) {
        r->eye_big = true;
    }
}
