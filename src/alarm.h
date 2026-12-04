/*
 * alarm: noticing an attack nearby (the notice and run design, 2026-12-03). A
 * hit that lands can be seen or heard by the animals around; one that notices
 * remembers where, for a while (Creature.danger), and its brain is told
 * (SENSE_DANGER_, brain.h). Nothing here moves anybody: whether to run is the
 * brain's choice.
 */
#ifndef VEREDAS_ALARM_H
#define VEREDAS_ALARM_H

#include <stdbool.h>

#include "creature.h"
#include "rng.h"
#include "settings.h"
#include "world.h"

/* A hit that newly scares at least this many animals that are no hunters is
 * a group scattering: an event in the story of the most scared of them. */
#define SCATTER_MIN 4

/* The areas an attack can be noticed in, as bits. */
enum { AREA_LAND = 1 << 0, AREA_SEA = 1 << 1, AREA_SKY = 1 << 2 };
/* The area c is in now: the sky while up, else the sea for a sea body or
 * anyone on deep water, else the land. */
int alarm_area(const World *w, const Creature *c);

/* How clearly c sees an attack at (x, y) now, 0 to 1, the chance that it
 * notices it by sight and how much that scares it: view_clarity at its own
 * creature_view_sight, less and less the farther behind it the place lies,
 * down to notice_behind of it straight behind. 0 asleep. The fear is its
 * square root. */
float alarm_sight(const World *w, const Creature *c, int x, int y, float light,
                  const Settings *s);
/* The same for hearing it from d cells away, alike for every animal: a kill
 * is heard farther than a hit that does not kill. 0 for a hibernator. */
float alarm_sound(const Creature *c, float d, bool killed, const Settings *s);

/* Raises c's fear of the place (x, y) to how, if it is higher than the fear
 * it has; else changes nothing. True when it was raised. */
bool alarm_scare(Creature *c, int x, int y, float how);

/* A hit by the creature in slot attacker on the one in slot target has landed:
 * everyone around who is in an area it can be noticed in, but those two, the
 * attacker's relatives and the dying, may notice. Draws from r only while the
 * outcome is in doubt. Returns how many were scared who were not before. */
int alarm_attack(const World *w, Pool *p, int attacker, int target, bool killed,
                 const Settings *s, Rng *r);

/* What danger is left after one more tick, from 1 to 0 in danger_ticks. */
float alarm_fade(float danger, const Settings *s);

/* The SENSE_DANGER_ senses for a danger remembered at (x, y); none at 0. */
void alarm_sense(const World *w, const Creature *c, float danger, int x, int y,
                 Senses *out);

#endif
