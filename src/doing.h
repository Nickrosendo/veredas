/*
 * doing: one short line on what a creature is doing and why, for the card in
 * the window and the inspect panel in the terminal.
 *
 * Read from what the creature holds and from its last few ticks (intent.h),
 * so the line tells what it is after: a creature walking to food that turns
 * and pauses on the way is still walking to food. Nothing it reads is part of
 * the world's rules, so the simulation is exactly as it was (the same
 * fingerprint).
 */
#ifndef VEREDAS_DOING_H
#define VEREDAS_DOING_H

#include <stdbool.h>
#include <stddef.h>

#include "creature.h"
#include "sim.h"

/* The longest line doing_text writes, with its '\0', in any language:
 * tests/test_lang.c checks the longest with a name of 15 letters. */
#define DOING_LEN 96

/* Writes the line for c, a living creature in s, into out (size bytes,
 * always ended with '\0'). The first case that fits wins: asleep (hibernating,
 * for the night, napping); a fight this tick or lately ("hunting X",
 * "fighting X"); hit lately ("running from X", "attacked by X"); getting away from an attack
 * it noticed ("fleeing an attack"); a meal lately
 * ("grazing", "eating fruit", "feeding on a carcass", ...); after a mate;
 * moving ("walking to food" while closing on a remembered meal, "searching for
 * food" when hungry, "travelling", "wandering"); turning ("looking around");
 * resting. With no history (a test's creature, a loaded world before its
 * first tick) the tick alone decides, and moving with no reason it can tell
 * is "on the move": one step cannot tell wandering from travelling. */
void doing_text(const Sim *s, const Creature *c, char *out, size_t size);

/* What a grudge says of c on its card while it is not going at the killer:
 * "remembers Baedalous, its mother's killer". False, and out empty, when it
 * holds none. */
bool doing_grudge_text(const Sim *s, const Creature *c, char *out, size_t size);
/* How many living animals hold a grudge for the dead animal with this id. */
int doing_remembering(const Sim *s, uint32_t dead);
/* The death card's line for them: "Its 2 young will remember Baedalous", after
 * the killer's id. Empty for none. */
void doing_remember_text(int young, uint32_t killer, char *out, size_t size);

#endif
