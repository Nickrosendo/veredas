/*
 * grudge: an animal killed by another leaves its young with a grudge against
 * the killer (the grudges plan, 2026-12-23). All its living young take one, by
 * mother or father, small or grown, but for close family of the killer
 * (family_peace); each keeps its first while that killer lives. When the killer
 * dies, however it dies, the grudges against it are over, and with grudge_feud
 * an avenger's kill leaves grudges of its own.
 *
 * Behind the setting grudges: at 0 none is ever taken and the world is as if
 * this were not here. No brain sense or output: the rules here read only what
 * the Creature holds, never its life story.
 */
#ifndef VEREDAS_GRUDGE_H
#define VEREDAS_GRUDGE_H

#include <stdbool.h>

#include "creature.h"
#include "settings.h"

/* Grudge.held: which parent it was; 0 for no grudge. */
enum { GRUDGE_NONE, GRUDGE_MOTHER, GRUDGE_FATHER };

/* Whether young may hold a grudge against killer: anyone but itself and its
 * close family. A killer drawn as the same animal is no exception (Nicolas,
 * 2026-12-23). */
bool grudge_allowed(const Pool *p, const Creature *young, const Creature *killer,
                    const Settings *s);
/* The living animal c's grudge is against, or NULL: none held, or it is dead,
 * its slot free or another's. */
const Creature *grudge_killer(const Pool *p, const Creature *c);
/* Called for every death of c, before its slot is given up: ends the grudges
 * against it, and, killed is true for a death by wounds, gives its living young
 * theirs against whoever landed the last hit, if that one lives. Returns how
 * many took one. Draws no random numbers. */
int grudge_on_death(Pool *p, const Creature *c, bool killed, const Settings *s);

#endif
