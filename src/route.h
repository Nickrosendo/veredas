/*
 * route: the season routes (the goals that last plan, section 4) and the way
 * round water and rock (design C of the plan).
 *
 * Season places. Every creature notes where it eats best while a season
 * passes: its feeding rate (the energy of its meals, averaged over about
 * feed_window ticks) is compared with the best so far this season, and the
 * cell where it beat it is kept. When the season ends, that cell becomes the
 * season's place, and it stays until the same season ends next year. So next
 * summer it remembers last summer's pasture. A young one takes its mother's
 * places when it grows up (season_inherit), which is how a route passes down
 * a family line. Whether it ever goes back is its brain's: a sense says how
 * far this season's place lies (SENSE_SEASON_FAR), a want can take up the
 * goal AIM_SEASON (goal.h), and founders are born with an instinct linking
 * the two (genome.c), which their children inherit and mutate.
 *
 * The way. A creature holding a goal whose straight way is closed by ground
 * its body cannot stand on (water for a walker, land for a sea animal, rock
 * for both) follows the edge of what blocks it, keeping it on one side, until
 * it is nearer the target than where the edge began and the straight way is
 * open again: the "bug" way robots use, no map searched. Its goal senses then
 * point along the edge instead of at the target. Nothing steers it: what it
 * does with the senses is up to its brain, as before.
 */
#ifndef VEREDAS_ROUTE_H
#define VEREDAS_ROUTE_H

#include <stdbool.h>

#include "creature.h"
#include "settings.h"
#include "world.h"

/* Which side the edge it follows is kept on (Aim.edge). */
enum { ROUTE_STRAIGHT, ROUTE_WALL_LEFT, ROUTE_WALL_RIGHT };

/* After everyone acted, for the living creature in slot idx: its feeding rate
 * from this tick's meals (meal_tick, so before the lessons set it back to 0),
 * where it has eaten best this season, the season's place when `ended` is a
 * SEASON_ value (the season that ended as this tick began; -1 on every other
 * tick), and its mother's places on the tick it grows up. Draws no random
 * numbers. Does nothing with season_routes at 0. */
void route_note(Pool *p, int idx, const Settings *s, int ended);

/* The place c remembers for this season (a SEASON_ value) into *x, *y, and
 * true; false when it knows none. */
bool route_place(const Creature *c, int season, int *x, int *y);

/* The heading c should step in now on the way to its held goal's target, or
 * -1 when it heads straight for it (its goal senses point at the target, as
 * they always did). Writes into *edge c's goal with the edge state it should
 * keep after this tick (Aim.edge and the fields after it): the senses and the
 * goal rule both call this on the same tick, and get the same answer, since
 * it reads only the creature, the ground and the settings. Always -1 for a
 * flyer up in the air: no ground blocks the sky. */
int route_way(const World *w, const Creature *c, const Settings *s, Aim *edge);

#endif
