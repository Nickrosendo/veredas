/*
 * achieve: when each of the game's achievements is earned. Only the rules: the
 * window tells the content pack (content.h, Content.earned), and what shows or
 * keeps an achievement is the pack's business, so nothing here knows of a shop.
 *
 * Like the notices, it only reads the world: it takes a const Sim *, draws no
 * random number and allocates nothing, so looking can never change what happens.
 *
 * The rules they share (the owner's decisions, 2026-12-24):
 *   - "your animal" is one the player follows by their own choice, or has
 *     starred: never the camera's own pick, nor a starred family's members;
 *   - what happened before the player chose it does not count;
 *   - nor does what happened during a skip, in the ancestors' years, or in the
 *     branch not on screen: the first look after one takes the world as known;
 *   - Documentary and Sandbox count alike.
 *
 * An AchieveWatch is about one world, as Notices is, and holds no pointers, so
 * a branch gets a copy by assignment.
 */
#ifndef VEREDAS_ACHIEVE_H
#define VEREDAS_ACHIEVE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h> /* FILE */

#include "notices.h"
#include "sim.h"

/* The achievements, in the list's order. A set of them is a uint32_t with bit
 * k for achievement k (ACHIEVE_BIT). */
enum {
    ACHIEVE_HELLO_YOU,          /* one animal followed for a season */
    ACHIEVE_NAME_TO_REMEMBER,   /* an animal starred */
    ACHIEVE_LIFE_IN_LINES,      /* your animal's story opened after it died */
    ACHIEVE_FIRST_STEP_TO_LAST, /* followed from its first season to its death */
    ACHIEVE_THREE_GENERATIONS,  /* followed: an animal, its young, and theirs */
    ACHIEVE_NEW_ARRIVAL,        /* your animal has young */
    ACHIEVE_FIRST_HUNT,         /* it makes its first kill */
    ACHIEVE_STILL_STANDING,     /* it survives a fight that wounded it badly */
    ACHIEVE_LONG_SLEEP,         /* it wakes from a deep sleep */
    ACHIEVE_WANDERER,           /* it settles in new lands three times */
    ACHIEVE_ELDER,              /* it becomes the oldest alive */
    ACHIEVE_GIANT,              /* it grows to giant size */
    ACHIEVE_OTHER_SIDE,         /* it is killed, and you follow its killer */
    ACHIEVE_HERD_REMEMBERS,     /* its herd drives off a killer, or drives it off */
    ACHIEVE_FROM_ABOVE,         /* it makes a kill from the air */
    ACHIEVE_BELOW_THE_SURFACE,  /* a sea animal, it kills a sea animal */
    ACHIEVE_SOMETHING_NEW,      /* a new kind of animal is born */
    ACHIEVE_LEAVING_THE_LAND,   /* a family takes to the sea or the air */
    ACHIEVE_WORKED_IT_OUT,      /* a family's tactic is seen for the first time */
    ACHIEVE_QUARTER_CENTURY,    /* one world watched for 25 of its years */
    ACHIEVE_GIFT_THAT_LASTS,    /* a trait you gave spreads past 10 animals */
    ACHIEVE_HARD_WINTER,        /* it lives through a hard winter you started */
    ACHIEVE_WHAT_IF,            /* a split world, one changed, and compared */
    ACHIEVE_COUNT
};
#define ACHIEVE_BIT(k) (UINT32_C(1) << (k))

/* The name an achievement goes by outside the game, such as "HELLO_YOU": never
 * change one once a player may have earned it. And its title, "Hello, You".
 * "?" for a number that is none of them. */
const char *achieve_id(int k);
const char *achieve_title(int k);

/* How many times your animal must settle in new lands, and how many years one
 * world must be watched. */
enum { ACHIEVE_MOVES = 3, ACHIEVE_YEARS = 25 };
/* The most animals that are the player's at once: every star, and the one
 * followed. */
enum { ACHIEVE_LIVES = NOTICE_STARRED + 1 };
/* How many of the animals the player chose in this world are remembered. */
enum { ACHIEVE_CHOSEN = 64 };

/* An animal the player chose at some time in this world. */
typedef struct {
    uint32_t id;
    uint32_t parents[2]; /* mean something only while born_here */
    bool born_here;      /* its parents are known: not a founder, seen alive */
    bool followed;       /* followed, not only starred */
} AchieveChosen;

/* What a saved world must bring back, kept with its viewing details
 * (watch_store.h): without it, 25 years would have to be watched in one
 * sitting, two hours at the normal speed. */
typedef struct {
    uint64_t watched; /* ticks of this world watched, skips not counted */
    /* The follow under way: whom, for how many ticks, and whether it began in
     * the animal's first season. */
    bool following, from_first;
    uint32_t followed;
    uint64_t followed_ticks;
    int chosen_count;
    AchieveChosen chosen[ACHIEVE_CHOSEN]; /* oldest first */
} AchieveKept;

/* One of the player's animals, as the last look left it. */
typedef struct {
    uint32_t id;
    int slot;         /* in the pool: the id tells whether it is still its */
    LifeTally last;
    uint32_t moves_from;  /* its moves when it became the player's */
    uint32_t events_seen; /* its events noted, as of the last look */
    uint32_t driven_at;   /* Creature.driven_at then */
    bool charging;        /* going at a killer with its herd then... */
    uint32_t charge_at;   /* ...at this one */
    bool wounded;         /* badly wounded, and that fight not over */
    uint64_t winter;      /* the end of a hard winter it was yours for the start
                           * of; 0 for none */
} AchieveLife;

typedef struct {
    bool looked;           /* the last look counted: there is a before */
    uint64_t tick;         /* the world's tick at the last look */
    uint64_t since;        /* the tick of the first look since a break */
    uint32_t notices_seen; /* Notices.total at the last look */
    uint64_t winter;       /* the end of the hard winter known of, 0 for none */
    bool story_open;
    uint32_t story;
    int lives_count;
    AchieveLife lives[ACHIEVE_LIVES];
    /* The ids asked for at the last look, living or not: the pool is searched
     * only when these change. */
    int wanted_count;
    uint32_t wanted[ACHIEVE_LIVES];
    AchieveKept kept;
} AchieveWatch;

/* What the player is watching this frame. The starred animals are not here:
 * they are the Notices' (notices.h, starred). */
typedef struct {
    bool counts;   /* false in the ancestors' years and during a skip */
    bool following; /* by the player's own choice, not the camera's */
    uint32_t followed;
    bool story_open; /* a life story page, and whose */
    uint32_t story;
    bool mourning; /* a death card or link of an animal the player chose */
    uint32_t mourned;
} AchieveView;

/* Looks at the world and returns the achievements earned by what happened
 * since the last look. One can be returned many times (25 years watched stay
 * watched): the caller tells of each once. Call it every frame, after
 * notices_check on the same world. */
uint32_t achieve_look(AchieveWatch *w, const Sim *s, const Notices *n,
                      const AchieveView *v);
/* The watch was broken (another branch shown): the next look takes the world as
 * known, and the follow under way starts again. The years watched stay. */
void achieve_rest(AchieveWatch *w);
/* Tells of what was earned: each achievement in got that is not in *told yet is
 * added to it, printed to out as "earned HELLO_YOU (Hello, You)" unless out is
 * NULL, and passed to earned (Content.earned, content.h) unless that is NULL. */
void achieve_tell(uint32_t *told, uint32_t got, void (*earned)(const char *id), FILE *out);
/* The player followed the killer of this dead animal, from its death card: the
 * achievement's bit when it was an animal of theirs, else 0. */
uint32_t achieve_followed_killer(const AchieveWatch *w, uint32_t victim);
/* The player opened the comparison of the two branches of a split world: the
 * bit when something was done in one that was not in the other, else 0. */
uint32_t achieve_compared(const Sim *a, const Sim *b);

#endif
