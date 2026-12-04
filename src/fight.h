/*
 * fight: the fight state (rules 14). A landed hit joins attacker and target:
 * each animal has one opponent, the newest that hit it or that it hit. While
 * engaged, its brain's usual actions mean something in the fight (creature_act):
 * an attack strikes the opponent, a rest braces, a move tries to break away.
 * A hit takes at most a share of the target's health (the cap), and wind,
 * spent by swings and hits, scales the odds of landing one. A flyer's move
 * in a fight takes it up when the sky above is free, which ends the fight.
 * Stoop and grapple: a flyer that opened a fight with a dive keeps the dive's
 * cap against that animal on the ground and does not miss it, and the animal
 * it grips cannot walk away (it can still brace or strike back). A sea hunter
 * that bites a sea animal holds it the same way, with its jaws, but without
 * the dive's cap or the sure strike. No new senses and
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
/* The ways one animal can hold another in a fight (Creature.fight_grip). The
 * held animal cannot walk or swim away from its holder (it can still brace or
 * strike back). */
enum {
    GRIP_NONE = 0,
    /* A flyer that stooped on it: its strikes keep the dive's cap and do not
     * miss, and a kill is a kill from the sky. */
    GRIP_TALONS = 1,
    /* A sea hunter that bit a sea animal: it holds on in open water, where
     * prey would otherwise swim off and heal; each bite must still land. */
    GRIP_JAWS = 2
};
/* How creature idx holds the creature in slot: a GRIP_ value, GRIP_NONE
 * unless it holds that same animal still (the slot and its id). Reads only. */
int fight_grip_at(const Pool *p, int idx, int slot);
/* What c's wind leaves of its odds of landing a hit: 0.5 + 0.5 * wind, so
 * half out of breath and whole when rested. */
float fight_hit_share(const Creature *c);
/* The chance that c breaks away from o: v^2 / (v^2 + o^2), with each side's
 * speed scaled the same way by its wind. 0.5 when neither can move. */
float fight_escape_chance(const Creature *c, const Creature *o,
                          const Settings *s);

/* The territorial drive's warning. territory_warn: creature owner threatens
 * the creature in slot stranger. The stranger is scared of the owner's cell
 * as by the clearest attack it could notice (alarm_scare, so its danger
 * senses point it away), woken, and its held action ends so its brain
 * chooses again; the owner remembers whom it warned and when. */
void territory_warn(Pool *p, int owner, int stranger);
/* Ends c's warning: it has warned nobody. */
void territory_forget(Creature *c);
/* The slot of the stranger creature idx is warning off, or -1: a warning
 * given at most 2 * territory_grace ticks ago, to an animal still alive in
 * the slot it had (same id). For the words on the card; reads only. */
int territory_warned(const Pool *p, int idx, const Settings *s);
/* The slot of an animal on one of the eight cells around creature idx that is
 * warning it off (territory_warned says idx), or -1. Reads only. */
int territory_warner(const World *w, const Pool *p, int idx, const Settings *s);

#endif
