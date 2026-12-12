/*
 * goal: the held goal (the goals that last plan, design A). Every tick its
 * brain answers, a creature's wants (Action.want, one per AIM_ kind) are
 * weighed here: one above goal_take with a target far enough away is taken up
 * and held, and the held one is kept until the creature arrives, gives up,
 * another want beats it, its time runs out, or something urgent breaks it.
 * How firmly it holds is the resolve gene (GENE_RESOLVE, genome.h).
 *
 * Nothing here steers: holding a goal only gives the creature four senses
 * (SENSE_GOAL_, brain.h, filled in by creature_sense) telling it which way its
 * target lies, and what it
 * does with them is up to its brain, like every other sense. Founders are
 * born with an instinct to turn towards it and walk on (genome.c); children
 * inherit and mutate that like any other weight.
 */
#ifndef VEREDAS_GOAL_H
#define VEREDAS_GOAL_H

#include <stdbool.h>

#include "brain.h"
#include "creature.h"
#include "settings.h"
#include "world.h"

/* The goal measures count goals taken up with a target this far away or more
 * (the plan's pass bar 3: "of the goals taken up with a target 10 or more
 * cells away, at least half end within 3 cells of it"). */
#define GOAL_FAR_CELLS 10

/* How many ticks c may hold a goal: goal_time_min plus its resolve gene times
 * goal_time_span, rounded down. */
int goal_time_limit(const Creature *c, const Settings *s);

/* The cell a goal of this kind would aim at for c now, into *x and *y, and
 * true; false when it has none: no fresh meal place (AIM_FOOD), no home
 * (AIM_HOME), no herd-mate seen two cells away or more (AIM_HERD; in->herd_x
 * and herd_y). Reads only. */
bool goal_target(const World *w, const Pool *p, const Creature *c,
                 const Senses *in, int kind, const Settings *s, int *x, int *y);

/* Steps from c to (x, y): the larger of the two distances across the wrapped
 * map, as every sense counts them. */
int goal_cells(const World *w, const Creature *c, int x, int y);

/* Weighs creature idx's goal after its brain answered a with senses in:
 * ends the held one if it should end, refreshes its target, or takes one up.
 * Draws no random numbers. Counts every ending in p's measures. Does nothing
 * with held_goal at 0 but drop any goal held (a loaded world, a setting
 * changed). */
void goal_update(const World *w, Pool *p, int idx, const Senses *in, const Action *a,
                 const Settings *s);

/* Ends c's goal now, counting how in p's measures. Nothing when it holds none. */
void goal_end(Pool *p, Creature *c, int how);

#endif
