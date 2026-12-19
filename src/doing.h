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

#include <stddef.h>

#include "creature.h"
#include "sim.h"

/* The longest line doing_text writes, with its '\0': "fighting " and a name
 * of up to 15 letters fit with room to spare. */
#define DOING_LEN 48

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

#endif
