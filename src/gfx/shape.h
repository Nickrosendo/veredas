/*
 * shape: a body's posture, changed on a picture already drawn (the
 * engaging-animals plan, step 2, "the body tells the story"). A hungry animal
 * walks lower with its head down, a young one has short legs and a big eye,
 * one lying down sinks to the ground, a sleeper curls. The frames come from
 * PixelLab and show none of this; rather than ask for a set of frames for
 * every state, the picture is bent here: rows taken out of the legs or the
 * whole body, columns out of the middle, the head end sheared up or down.
 * Pure: the same raster and shape always give the same pixels.
 */
#ifndef VEREDAS_SHAPE_H
#define VEREDAS_SHAPE_H

#include <stdbool.h>
#include <stdint.h>

#include "skeleton.h" /* SkeletonRaster */

/* The largest value of each step. */
#define SHAPE_LEGS_MAX 3
#define SHAPE_SQUASH_MAX 3
#define SHAPE_NARROW_MAX 3
#define SHAPE_HEAD_MAX 3

/* How a picture is bent; all 0 leaves it as drawn.
 * legs: 0 to 3, the legs shorter (rows out of the lowest SHAPE_LEG_BAND of
 * the body), so it stands lower. squash: 0 to 3, the whole body lower
 * (rows out of all of it), for lying down. narrow: 0 to 3, the body shorter
 * from nose to tail (columns out of its middle), rounder. head: -3 to 3,
 * the front of the body (the head end) bent down (+) or up (-) by that many
 * pixels at the nose. big_eye: the eye drawn large, as a young one's. */
typedef struct {
    uint8_t legs, squash, narrow;
    int8_t head;
    bool big_eye;
} Shape;

/* The share of the body's height that is legs, and of its length that is
 * the head end. */
#define SHAPE_LEG_BAND 0.35f
#define SHAPE_HEAD_FROM 0.62f
#define SHAPE_HEAD_BAND 0.65f

/* Whether sh changes anything. */
bool shape_any(const Shape *sh);
/* Bends the picture in r (its ink, inked box and eye; the ground point stays)
 * by sh. facing is an ART_FACING_ value: from the side the head end is the
 * right (pictures are kept facing right), from behind or the front the head
 * is the top middle, and only bends down or up as a whole. */
void shape_raster(SkeletonRaster *r, const Shape *sh, int facing);

#endif
