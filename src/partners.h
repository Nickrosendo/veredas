/*
 * partners: whether an animal ready to breed (grown, fed enough, awake and
 * wishing to mate now) has a partner of its own kind near, for the followed
 * animal's card ("no partner of its kind nearby"; the same-species mating
 * plan, slice 4). Only reads the world: a const Sim *, no
 * random numbers, no cache written, so the card can never change a world.
 *
 * "Of its kind" is what the mating rule allows once it has faded in: drawn as
 * the same animal (creature_kind), or close family (kinship at mate_kin_pass
 * or more). "Near" is as far as it sees, at least mate_reach: a partner it
 * can see it can walk to.
 */
#ifndef VEREDAS_PARTNERS_H
#define VEREDAS_PARTNERS_H

#include <stdbool.h>
#include <stdint.h>

#include "sim.h"

typedef enum {
    PARTNERS_NOT_ASKED, /* the rule is off or still fading in: nothing to say */
    PARTNERS_NOT_READY, /* not grown, fed, awake and wishing to mate */
    PARTNERS_NEAR,      /* ready, and one of its kind is near */
    PARTNERS_NONE       /* ready, and none of its kind is near */
} PartnersNear;

/* The look itself, at the world's tick: up to (2r + 1)^2 cells of the ground
 * and of the sky, r the reach above; kinship is worked out only for a grown
 * animal drawn otherwise, and the look stops at the first partner. */
PartnersNear partners_near(const Sim *s, const Creature *c);

/* The card shows the line only once it has held this many ticks in a row (5
 * seconds at the default 2 ticks a second), so a partner stepping in and out
 * of sight, or energy rocking about the mating line, does not make it blink. */
#define PARTNERS_STEADY 10u

/* The card's memory of the look, for one animal: one look per world tick,
 * however many frames draw it. Plain numbers, copied by assignment. */
typedef struct {
    uint32_t id;      /* the animal looked at */
    bool known;       /* id and the rest mean something */
    uint64_t tick;    /* the world's tick of the last look */
    uint64_t since;   /* the tick from which PARTNERS_NONE has held */
    bool none;        /* the last look was PARTNERS_NONE */
} PartnersWatch;

/* Looks again when the animal or the world's tick changed, and says whether
 * the card should say "no partner of its kind nearby": PARTNERS_NONE at this
 * tick and at every look of the last PARTNERS_STEADY ticks. A tick that went
 * back (a load, a rewind) starts again. */
bool partners_lonely(PartnersWatch *w, const Sim *s, const Creature *c);

/* The card's words for it. */
#define PARTNERS_LINE "no partner of its kind nearby"

#endif
