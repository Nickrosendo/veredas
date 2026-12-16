/*
 * intent: the last few ticks of every creature, kept so the line on what it is
 * doing (doing.h) can tell what it is after rather than what it did this one
 * tick. Brains decide again every tick, so a creature walking to food also
 * turns, rests and bites on the way; read tick by tick, its line changed about
 * every 2.5 seconds (the meaningful lives plan, 2026-12-01).
 *
 * Written once at the end of every tick from what the creatures did, and read
 * by no rule: neither saved nor fingerprinted, like the tactic watch. A copy
 * or a load starts with no history, and the line falls back on the tick.
 */
#ifndef VEREDAS_INTENT_H
#define VEREDAS_INTENT_H

#include <stdbool.h>
#include <stdint.h>

#include "creature.h"

/* How many ticks each creature's history holds. */
#define INTENT_KEEP 16

/* What a tick held besides the action: IN_ATE, it ate something; IN_WISH, it
 * wished to mate; IN_FRESH, it knew a meal place it still remembered. */
enum { IN_ATE = 1, IN_WISH = 2, IN_FRESH = 4 };

/* One tick of one creature. */
typedef struct {
    uint8_t kind;    /* the ACT_ it did */
    uint8_t flags;   /* IN_ bits */
    int16_t x, y;    /* the cell it ended the tick on */
    uint32_t target; /* the id it attacked, INTENT_NOBODY for none */
    /* How far it was from its remembered meal place, in steps (the larger of
     * the two distances across the wrapped map); meaningful with IN_FRESH. */
    uint16_t to_meal;
    /* With IN_ATE: what it ate, as its bite reads after the meal (an
     * INTENT_FOOD_ value; FOOD_SOME when the meal left nothing to tell by). */
    uint8_t food;
} IntentStep;

enum {
    INTENT_FOOD_SOME,
    INTENT_FOOD_LEAVES,
    INTENT_FOOD_FRUIT,
    INTENT_FOOD_PLANKTON,
    INTENT_FOOD_CARRION,
    INTENT_FOOD_FISH
};

/* No target: not an id, since ids start at 0. */
#define INTENT_NOBODY UINT32_MAX

/* What a creature is after, read from its history: the line on what it is
 * doing (doing.h) puts it in words, and the drawing may pose by it. */
typedef enum {
    GOAL_REST,
    GOAL_SLEEP,
    GOAL_FIGHT,   /* struck lately: hunting or fighting */
    GOAL_HIT,     /* struck by someone lately, not striking back */
    GOAL_FLEE,    /* afraid of an attack it noticed, getting away from it */
    GOAL_EAT,     /* a meal lately and still at it */
    GOAL_MATE,    /* wishing to mate, or trying lately */
    GOAL_TO_FOOD, /* moving, closing on the meal place it remembers */
    GOAL_SEARCH,  /* moving or looking round, hungry */
    GOAL_TRAVEL,  /* moving far, not hungry */
    GOAL_WANDER,  /* moving about one place, not hungry */
    GOAL_LOOK,    /* turning on the spot, not hungry */
    /* Holding a goal (goal.h; GOAL_TO_FOOD too when it holds AIM_FOOD): no
     * reading needed, the card says the goal it holds. */
    GOAL_TO_HOME, /* holding AIM_HOME: going home to sleep */
    GOAL_TO_HERD, /* holding AIM_HERD: going to its herd */
    GOAL_TO_SEASON, /* holding AIM_SEASON: going to this season's place */
    GOAL_TO_QUARRY, /* holding AIM_QUARRY: chasing one animal */
    GOAL_COUNT
} Goal;

/* A calm goal is shown once the history has said it this many ticks running;
 * until then the one shown stays. Sleep, a fight, a hit and a meal show at
 * once. */
#define INTENT_SETTLE 4

/* One pool slot's history: steps[(n - 1) % INTENT_KEEP] is the newest. */
typedef struct {
    uint32_t id;      /* whose history it is; a slot's next owner starts anew */
    uint64_t tick;    /* the tick of its newest step */
    uint32_t n;       /* steps recorded, counting past INTENT_KEEP */
    IntentStep steps[INTENT_KEEP];
    /* The goal shown, the goal the newest ticks say, and for how many ticks
     * running they have said it (Goal values; see INTENT_SETTLE). */
    uint8_t shown, wanted, wanted_for;
} IntentSlot;

typedef struct {
    IntentSlot *slots; /* pool capacity entries */
    int capacity;
} Intents;

struct Sim;

/* False when memory runs out; intents_free is safe after that. */
bool intents_init(Intents *t, int capacity);
void intents_free(Intents *t);
/* Forgets every history: a new world. */
void intents_clear(Intents *t);
/* Records the tick just done (s->tick - 1) for every living creature. Reads
 * the Sim, writes only t. */
void intents_note(Intents *t, const struct Sim *s);
/* The goal shown for the creature in slot `slot` with id `id`, or -1 when no
 * current history is kept for it (as intents_recent). */
int intents_goal(const Intents *t, int slot, uint32_t id, uint64_t tick);
/* The step intents_note would record for the creature in slot idx now. */
IntentStep intent_step_now(const struct Sim *s, int idx);
/* The goal its steps say, newest first (n of them, at least 1), with nothing
 * held over from earlier ticks: what intents_note feeds the settling, and
 * what a creature with no history is read by. */
Goal intent_classify(const struct Sim *s, const Creature *c,
                     const IntentStep *steps, int n);
/* Copies the history of the creature in pool slot `slot` with id `id`, newest
 * first, into out (at most max steps), and returns how many: 0 when none was
 * kept for it, or when its newest step is older than tick - 1 (s->tick after
 * the step that recorded it), so a history is never read across a gap. */
int intents_recent(const Intents *t, int slot, uint32_t id, uint64_t tick,
                   IntentStep *out, int max);

#endif
