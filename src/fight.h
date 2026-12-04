/*
 * fight: the fight state (rules 14). A landed hit joins attacker and target:
 * each animal has one opponent, the newest that hit it or that it hit. While
 * engaged, its brain's usual actions mean something in the fight (creature_act):
 * an attack strikes the opponent, a rest braces, a move tries to break away.
 * A hit takes at most a share of the target's health (the cap), and wind,
 * spent by swings and hits, scales the odds of landing one. No new senses and
 * no new brain outputs: prices and chances only, nothing scripted.
 *
 * Only reads and small writes on creatures; creature.c does the acting.
 */
#ifndef VEREDAS_FIGHT_H
#define VEREDAS_FIGHT_H

#include <stdbool.h>

/* Creature, Pool, World and Settings. creature.h includes world.h and
 * settings.h itself; this header never includes creature.c's other headers,
 * and creature.h never includes this one, so no header needs another first. */
#include "creature.h"
#include "settings.h"
#include "world.h"

/* The most of the target's unhurt health one hit may take, as a share:
 * fight_hit_cap for an attacker the target's size or smaller, rising in a
 * straight line to fight_hit_cap_big at fight_big_ratio times its size and
 * beyond; fight_dive_cap for a dive, whatever the sizes. */
float fight_cap(float attacker_size, float target_size, bool dive,
                const Settings *s);
/* The slot of creature idx's opponent, or -1 for none: no link (fight_slot
 * -1; fight_with 0 alone says nothing, as 0 is a real id), a slot out of
 * range, an opponent dead, at 0 health or not the one linked (its slot reused
 * by a newborn), more than fight_quiet ticks since a hit landed between them,
 * either one up in the air, or the two not side by side (diagonals count;
 * the world wraps). Reads only. */
int fight_opponent(const World *w, const Pool *p, int idx, const Settings *s);
/* Joins creatures a and b: each one's opponent becomes the other, whoever it
 * fought before, and the fight's clock starts at p->now. */
void fight_join(Pool *p, int a, int b);
/* Ends c's side of a fight: no opponent. */
void fight_end(Creature *c);
/* What c's wind leaves of its odds of landing a hit: 0.5 + 0.5 * wind, so
 * half out of breath and whole when rested. */
float fight_hit_share(const Creature *c);
/* The chance that c breaks away from o: v^2 / (v^2 + o^2), with each side's
 * speed scaled the same way by its wind. 0.5 when neither can move. */
float fight_escape_chance(const Creature *c, const Creature *o,
                          const Settings *s);

#endif
