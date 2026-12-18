/*
 * species: the numbers of each animal's body. Which animal a family is drawn
 * as (its role, the hash, the size swaps) moved to the core on 2026-12-18
 * (kind.h), unchanged, so the mating rule can read it; this file keeps the
 * drawing side. A port of the mockup's SPECIES,
 * ROLES and anatomy() (attack-v9.html, lines 89-128).
 */
#ifndef VEREDAS_SPECIES_H
#define VEREDAS_SPECIES_H

#include <stdbool.h>
#include <stdint.h>

#include "kind.h"    /* BodyTraits, the ROLE_ and SPECIES_ values, species_pick */
#include "palette.h" /* Colour */

/* How a species' body is built: four legs, one of the two legless sea bodies
 * (a fish-shaped one, and a shell with flippers), or a bird's (two legs, two
 * wings). */
enum { PLAN_LAND, PLAN_FISH, PLAN_TURTLE, PLAN_BIRD };
enum { EAR_POINTED, EAR_LEAF, EAR_ROUND, EAR_BIG, EAR_LONG, EAR_FLAP };
enum { TAIL_BUSHY, TAIL_TUFT, TAIL_PUFF, TAIL_TASSEL, TAIL_RING, TAIL_LONG,
       TAIL_THIN, TAIL_STUB, TAIL_PADDLE };
/* Features are bits of one number: a species has several at once. */
enum { FEATURE_ANTLERS = 1u << 0, FEATURE_CURL_HORNS = 1u << 1,
       FEATURE_LYRE_HORNS = 1u << 2, FEATURE_RHINO_HORN = 1u << 3,
       FEATURE_TUSKS = 1u << 4, FEATURE_TRUNK = 1u << 5, FEATURE_MANE = 1u << 6,
       FEATURE_NECK_MANE = 1u << 7, FEATURE_BEARD = 1u << 8, FEATURE_SHELL = 1u << 9,
       FEATURE_STRIPES = 1u << 10, FEATURE_SIDE_STRIPE = 1u << 11,
       FEATURE_STOCKINGS = 1u << 12, FEATURE_MASK = 1u << 13,
       FEATURE_PALE_FACE = 1u << 14, FEATURE_FOLDS = 1u << 15 };

typedef struct {
    const char *name;
    int role;
    Colour look;      /* the mockup's colour: its saturation and lightness are used, the hue is the family's */
    float scale, body_len, chest, hip, leg_len, leg_w, neck_len, neck_angle,
          skull, muzzle, muzzle_r, ear_size;  /* multipliers, 1 by default; neck_angle is added, 0 by default */
    int ear, tail;
    bool hoof, pillar, hop, feline;
    unsigned features;
    Colour stripe; float stripe_freq;
    int plan;  /* a PLAN_ value; rows that leave it out are PLAN_LAND (0) */
} Species;
extern const Species SPECIES[SPECIES_COUNT];

#define SPECIES_K_LEVELS 8
/* The scale a body is drawn at, by size level. */
extern const float SPECIES_K[SPECIES_K_LEVELS];
/* The level of a real size: below 0.5, 1, 2, SPRITE_TWO_TILES, 4.5,
 * SPRITE_THREE_TILES, 9 give levels 0 to 6; anything larger gives 7. A size
 * that is not a number gives 0. */
int species_k_level(float real_size);

typedef struct {
    int species; float k;
    float body_len, chest_r, hip_r, leg_len, leg_w, neck_len, neck_angle, skull,
          muzzle, muzzle_r, ear_size, step_hz, stride, horn_scale, shell_scale;
    bool eye_big;
    BodyTraits g;   /* the rounded genes */
} Anatomy;
/* The mockup's anatomy(): the lengths of one body, from its species, its
 * rounded genes and the scale k (which already includes the species' scale). */
void species_anatomy(Anatomy *out, int species, const BodyTraits *rounded, float k);

#endif
