#include "genome.h"

#include <assert.h> /* static_assert */
#include <math.h>   /* fabsf, floorf, isfinite */
#include <stdbool.h>

#include "brain.h" /* the senses and actions the instinct is made of */

/* Two values "nearly match" for genome_kinship when they differ by less
 * than this. Random genomes rarely match (about 1 value in 20); a child
 * keeps every value it did not mutate. */
#define KIN_TOLERANCE 0.05f
/* GENOME_LEN rounded down to a multiple of 8. At -O2, GCC only runs a loop
 * several values at a time when the count divides evenly into its blocks, so
 * genome_kinship counts this many in one loop and the few left in another.
 * ~7 is the bits 0b...11111000: & with it clears the last three bits. */
#define KIN_BLOCKED (GENOME_LEN & ~7)

static float clamp(float v, float lo, float hi)
{
    if (v < lo) {
        return lo;
    }
    return v > hi ? hi : v;
}

/* Hue is an angle round the colour wheel stored as 0..1, so 1.0 is the
 * same colour as 0.0: a step past either end comes back in at the other. */
static float wrap01(float v)
{
    v -= floorf(v); /* floorf(-0.2f) is -1.0f, so -0.2 becomes 0.8 */
    /* A tiny negative v gives 1 - tiny, which rounds to exactly 1.0f in a
     * float; 1.0 is outside 0..1 (1 excluded) but means 0. */
    return v >= 1.0f ? 0.0f : v;
}

void genome_random(Genome *g, Rng *r, const Settings *s)
{
    for (int i = 0; i < GENE_TRAITS; i++) {
        g->g[i] = rng_unit(r); /* 0 <= x < 1, so hue is below 1 too */
    }
    for (int i = GENE_TRAITS; i < GENOME_LEN; i++) {
        float w = rng_normal(r) * s->weight_start_spread;
        g->g[i] = clamp(w, -s->weight_limit, s->weight_limit);
    }
}

/* The recipe, one row per weight: into hidden value h from sense i (NET_IN for
 * the hidden value's bias), or from hidden value j (NET_HIDDEN for the output's
 * bias) into output o. The four hidden values mean, roughly:
 *   0 "food within a bite": +0.96 with it, -0.96 without;
 *   1 "the way to turn": plants to the left minus the right, and less strongly
 *     a remembered meal to the left minus the right;
 *   2 "the way ahead is good": plants or a remembered meal ahead, not blocked;
 *   3 "hungry, and nothing in sight or in mind": hunger, less everything seen,
 *     in reach or remembered.
 * Worked through by hand in the study doc of 2026-11-12; checked by
 * test_instinct_habit (tests/test_brain.c). */
typedef struct {
    bool into_hidden; /* true: sense i into hidden h; false: hidden j into output o */
    int to, from;     /* h and i, or o and j */
    float value;
} InstinctWeight;

/* The plant value of view v, as a sense position (brain.h). */
#define PLANT_IN(v) (SENSE_VIEWS + (v) * VIEW_VALUES + VIEW_PLANT)
/* The same for the hunter value. */
#define HUNTER_IN(v) (SENSE_VIEWS + (v) * VIEW_VALUES + VIEW_HUNTER)

/* The output that calls: it comes after the actions' and the memory's. */
#define CALL_OUT (ACT_COUNT + MEMORY_VALUES)
/* The wants come after the call, one per goal kind (AIM_FOOD first). */
#define WANT_OUT (CALL_OUT + 1)

static const InstinctWeight INSTINCT[] = {
    /* hidden 0: food within a bite */
    {true, 0, SENSE_REACH_FOOD, 4.0f},
    {true, 0, NET_IN, -2.0f},
    /* hidden 1: the way to turn, + for left */
    {true, 1, PLANT_IN(VIEW_LEFT), 4.0f},
    {true, 1, PLANT_IN(VIEW_RIGHT), -4.0f},
    {true, 1, SENSE_PLACE_LEFT, 2.0f},
    {true, 1, SENSE_PLACE_RIGHT, -2.0f},
    /* Blocked ahead: turn left, away from the rock or the body in the way,
     * rather than walk into it and be sidestepped at random (B7). */
    {true, 1, SENSE_BLOCKED, 3.0f},
    /* B8: a young one turns towards its mother, a tired one towards home,
     * and anyone away from a hunter: one to the left turns it right, one
     * ahead turns it left. */
    {true, 1, SENSE_MOTHER_LEFT, 4.0f},
    {true, 1, SENSE_MOTHER_RIGHT, -4.0f},
    {true, 1, SENSE_HOME_LEFT, 1.5f},
    {true, 1, SENSE_HOME_RIGHT, -1.5f},
    {true, 1, HUNTER_IN(VIEW_LEFT), -3.0f},
    {true, 1, HUNTER_IN(VIEW_RIGHT), 3.0f},
    {true, 1, HUNTER_IN(VIEW_AHEAD), 2.0f},
    /* Gorge, then hunt (rules 15): a hunter turns towards prey it smells,
     * and walks on when the smell lies ahead. The senses are 0 for everyone
     * but hunters by genes, so plant-eaters are not moved by these. */
    {true, 1, SENSE_PREY_LEFT, 3.0f},
    {true, 1, SENSE_PREY_RIGHT, -3.0f},
    {true, 2, SENSE_PREY_AHEAD, 3.0f},
    /* The herd (rules 16): walk on when relatives lie ahead; the turn
     * towards them is hidden 9's, below. */
    {true, 2, SENSE_HERD_AHEAD, 4.0f},
    /* hidden 2: the way ahead is good */
    {true, 2, PLANT_IN(VIEW_AHEAD), 4.0f},
    {true, 2, SENSE_PLACE_AHEAD, 2.0f},
    {true, 2, SENSE_BLOCKED, -4.0f},
    {true, 2, SENSE_MOTHER_AHEAD, 4.0f}, /* B8: on towards her, or home */
    {true, 2, SENSE_HOME_AHEAD, 1.5f},
    {true, 2, HUNTER_IN(VIEW_AHEAD), -4.0f}, /* never on towards a hunter */
    {true, 2, NET_IN, -0.5f},
    /* hidden 3: hungry with nothing in sight or in mind */
    {true, 3, SENSE_HUNGER, 3.0f},
    {true, 3, PLANT_IN(VIEW_AHEAD), -4.0f},
    {true, 3, PLANT_IN(VIEW_LEFT), -4.0f},
    {true, 3, PLANT_IN(VIEW_RIGHT), -4.0f},
    {true, 3, SENSE_REACH_FOOD, -4.0f},
    {true, 3, SENSE_PLACE_LEFT, -2.0f},
    {true, 3, SENSE_PLACE_AHEAD, -2.0f},
    {true, 3, SENSE_PLACE_RIGHT, -2.0f},
    {true, 3, NET_IN, -1.5f},
    /* hidden 4 (B8): afraid. 4 * fear - 2: above 0 from a fear of a half. */
    {true, 4, SENSE_FEAR, 4.0f},
    {true, 4, NET_IN, -2.0f},
    /* hidden 5 (B8): tired, and sleepier in the dark. 4 * tired - 4 *
     * light - 1: at noon (light 1) above 0 only past a day and a quarter
     * awake, at midnight (light 0) past a quarter of one. SENSE_DAY_COS is
     * the light itself (years_light). At 2.5 and -1.5 creatures slept 1.6
     * times as much in the dark as in the light, here 2 times, with births
     * and deaths alike (make balance, 2026-12-03). */
    {true, 5, SENSE_TIRED, 4.0f},
    {true, 5, SENSE_DAY_COS, -4.0f},
    {true, 5, NET_IN, -1.0f},
    /* hidden 6 and 8 (the notice and run design): an attack it noticed lies to
     * the left, so turn right; or to the right or ahead, so turn left. Values
     * of their own, not hidden 1, where a plant on the same side outpulls
     * them. 4 * 2 - 4 with it, -4 without: as far
     * either side of 0 as weights of 4 allow, so that founders, whose other
     * weights are random, mostly still tell the two apart. A meat-eater feels
     * -2, so -8 - 4, which to these is as calm as 0: it starts with no urge. The
     * recipe is the same for everyone: left out of hunter founders, it was
     * missing from a quarter of plant-eaters after 10 years (2026-12-04),
     * their children being as often plant-eaters. */
    {true, 6, SENSE_DANGER_LEFT, 4.0f},
    {true, 6, NET_IN, -4.0f},
    {true, 8, SENSE_DANGER_RIGHT, 4.0f},
    {true, 8, SENSE_DANGER_AHEAD, 4.0f},
    {true, 8, NET_IN, -4.0f},
    /* hidden 9 (rules 16): the way to the herd, + for left. A value of its
     * own, not hidden 1: plants are in view nearly everywhere, and there they
     * outpulled it (2026-12-11, at 2 and at 4 in hidden 1, the share of
     * plant-eaters with a relative within 5 cells hardly moved). Here it
     * weighs on turning as much as hidden 1 does, so of two ways with food
     * the one with the family wins: groups drift to food together. */
    {true, 9, SENSE_HERD_LEFT, 4.0f},
    {true, 9, SENSE_HERD_RIGHT, -4.0f},
    /* The held goal (the goals that last plan, design A): turn towards its
     * target in hidden 9, beside the herd, which a goal to follow the herd
     * points the same way as; walk on when it lies ahead, in hidden 2. */
    {true, 9, SENSE_GOAL_LEFT, 4.0f},
    {true, 9, SENSE_GOAL_RIGHT, -4.0f},
    /* and in hidden 1, the way to turn, as strongly as plants: the two turn
     * values together outweigh the habit of walking on, which hidden 9 alone
     * did not (2026-12-12: animals with the goal to one side walked on about
     * twice as often as they turned to it). */
    {true, 1, SENSE_GOAL_LEFT, 4.0f},
    {true, 1, SENSE_GOAL_RIGHT, -4.0f},
    {true, 2, SENSE_GOAL_AHEAD, 4.0f},
    /* and not on while it lies to a side (or behind, which reads on a side):
     * founders walk on by habit (moving's output is about 4 when calm), and
     * a walk that does not turn first goes past the goal (2026-12-12: with
     * this missing, goals were walked away from more often than towards). */
    {true, 2, SENSE_GOAL_LEFT, -4.0f},
    {true, 2, SENSE_GOAL_RIGHT, -4.0f},
    /* hidden 10: herd-mates in sight and none beside it, the want to follow
     * the herd. 4 * pull - 4 * kin around - 2: one herd-mate at half the
     * reach (a pull of about 0.5) is just over 0; one beside it, or none in
     * sight, is well under. */
    {true, 10, SENSE_HERD_LEFT, 4.0f},
    {true, 10, SENSE_HERD_AHEAD, 4.0f},
    {true, 10, SENSE_HERD_RIGHT, 4.0f},
    {true, 10, SENSE_KIN_NEAR, -4.0f},
    {true, 10, NET_IN, -2.0f},
    /* hidden 11: hungry and remembering a good meal, with nothing within a
     * bite, the want to go back to it. 4 * hunger + 3 * fresh - 3 * reach - 4:
     * half hungry and a fresh memory is above 0, fed or forgotten is not. */
    {true, 11, SENSE_HUNGER, 4.0f},
    {true, 11, SENSE_PLACE_FRESH, 3.0f},
    {true, 11, SENSE_REACH_FOOD, -3.0f},
    {true, 11, NET_IN, -4.0f},
    /* hidden 12: on its way, a goal held (one of the three ways is 1 then):
     * tanh(4), almost 1, with a goal, and with none exactly 0, since it has no
     * bias; so what it adds to an output needs no bias row to cancel it, and
     * a bias row would not fit (the limit of 4 on a weight). */
    {true, 12, SENSE_GOAL_LEFT, 4.0f},
    {true, 12, SENSE_GOAL_AHEAD, 4.0f},
    {true, 12, SENSE_GOAL_RIGHT, 4.0f},
    /* hidden 13 (the season routes): this season's place lies far off, the
     * want to go there. 4 * far - 2 (far is cells / 24): 0 at 12 cells, near
     * 1 at 24 or more, well under 0 with no place to go to. */
    {true, 13, SENSE_SEASON_FAR, 4.0f},
    {true, 13, NET_IN, -2.0f},
    /* hidden 14 (the quarry, rules 21): hungry with prey smelled near, the
     * want to single one animal out. 4 * hunger + 4 * near - 4: a hunter half
     * hungry with prey a few cells off is above 0; fed, or with nothing
     * smelled, it is not. Only a hunter smells prey (SENSE_PREY_NEAR), so a
     * plant-eater's is always below 0. Nothing here says how to close in:
     * creeping, flanking and waiting are left to learning and selection. */
    {true, 14, SENSE_HUNGER, 4.0f},
    {true, 14, SENSE_PREY_NEAR, 4.0f},
    {true, 14, NET_IN, -4.0f},
    /* hidden 7: afraid of an attack, wherever it lies. */
    {true, 7, SENSE_DANGER_NEAR, 4.0f},
    {true, 7, NET_IN, -4.0f},
    /* the outputs. What hidden 6 to 8 add is written w * hidden + w: calm,
     * they are tanh(-4), almost -1, so a calm creature is pushed nowhere.
     * The w parts are in the outputs' biases. */
    {false, ACT_BITE, 0, 4.0f},
    /* Afraid of an attack: not eating, not asleep, walking on; with the place
     * not yet behind it, not walking on but turning; and calling. */
    {false, ACT_BITE, 7, -4.0f},
    {false, ACT_BITE, NET_HIDDEN, -4.0f},
    {false, ACT_SLEEP, 7, -2.0f},
    {false, ACT_MOVE, 7, 4.0f},
    {false, ACT_MOVE, 6, -4.0f},
    {false, ACT_MOVE, 8, -4.0f},
    {false, ACT_TURN_LEFT, 8, 4.0f},
    {false, ACT_TURN_RIGHT, 6, 4.0f},
    {false, ACT_TURN_RIGHT, NET_HIDDEN, 4.0f},
    {false, CALL_OUT, 7, 3.0f},
    {false, ACT_MOVE, 0, -2.0f},
    {false, ACT_MOVE, 2, 3.0f},
    /* Searching walks (the meaningful lives plan, B7): 1.25 * hidden 3 +
     * 1.25 is 0 when hidden 3 is at its floor of -1 and up to 2.5 at +1, so
     * hunger with nothing in sight only ever adds to walking on, and a fed
     * creature is not pushed to move. Before, the search turned right on the
     * spot (a quarter of all choices on seed 1), circling where there was
     * nothing to find. */
    {false, ACT_MOVE, 3, 1.25f},
    /* 2.25 for the search above, 1.5 for fear below (B8), and (4 - 8)
     * for hidden 6 to 8: one row each weight, so the biases are one. */
    {false, ACT_MOVE, NET_HIDDEN, -0.25f},
    {false, ACT_TURN_LEFT, 1, 3.0f},
    {false, ACT_TURN_LEFT, NET_HIDDEN, 3.5f}, /* -0.5, and 4 for hidden 8 */
    {false, ACT_TURN_RIGHT, 1, -3.0f},
    {false, ACT_TURN_LEFT, 9, 3.0f},
    {false, ACT_TURN_RIGHT, 9, -3.0f},
    /* A little turning while searching, so the walk bends now and then:
     * 0.5 * hidden 3 is -0.5 at its floor, the same as turning left's -0.5, so
     * a creature not searching turns either way alike. */
    {false, ACT_TURN_RIGHT, 3, 0.5f},
    /* Afraid, it keeps moving and does not stop to eat or rest: each written
     * w * hidden + w, so a calm creature (hidden 4 at -1) is not pushed at
     * all. Moving's bias is in its row above; biting's -1 cancels the +1 it
     * had, and -1 * hidden 4 gives it back its +1 while calm (the bias it
     * has above is hidden 7's). */
    {false, ACT_MOVE, 4, 1.5f},
    {false, ACT_BITE, 4, -1.0f},
    {false, ACT_REST, 4, -1.0f},
    {false, ACT_REST, NET_HIDDEN, -1.0f},
    /* Tired, it sleeps: 2 * hidden 5 + 2, nothing when rested. The + 2 and
     * hidden 7's - 2 above cancel, so there is no bias row. */
    {false, ACT_SLEEP, 5, 2.0f},
    /* On its way (hidden 12), it does not stop to eat, rest or sleep; with
     * no goal, hidden 12 is 0 and nothing changes. Biting falls by 4, about
     * what food in reach gives it, so a starving creature still bites (and the
     * goal breaks then, goal.c). Walking on is hidden 2's, by the way the
     * goal lies. */
    {false, ACT_BITE, 12, -4.0f},
    {false, ACT_SLEEP, 12, -2.0f},
    {false, ACT_REST, 12, -1.0f},
    /* The wants (brain_net.c), one output each after the call. Food: 3 *
     * hidden 11. Home: 3 * hidden 5 + 1.5, so it wants home a little before
     * it is sleepy enough to sleep (sleeping is 2 * hidden 5 + 2). The herd:
     * 3 * hidden 10. */
    {false, WANT_OUT + AIM_FOOD - 1, 11, 3.0f},
    {false, WANT_OUT + AIM_HOME - 1, 5, 3.0f},
    {false, WANT_OUT + AIM_HOME - 1, NET_HIDDEN, 1.5f},
    {false, WANT_OUT + AIM_HERD - 1, 10, 3.0f},
    /* This season's place: 3 * hidden 13. */
    {false, WANT_OUT + AIM_SEASON - 1, 13, 3.0f},
    /* A quarry: 3 * hidden 14. */
    {false, WANT_OUT + AIM_QUARRY - 1, 14, 3.0f},
};

/* sizeof an array divided by the size of one element: how many it holds. It
 * works only on the array itself, where the compiler knows its size; inside a
 * function that was passed it, it would be a pointer, and the sum would be
 * wrong without any warning. */
#define INSTINCT_COUNT ((int)(sizeof(INSTINCT) / sizeof(INSTINCT[0])))
static_assert(sizeof(INSTINCT) / sizeof(INSTINCT[0]) <= INSTINCT_MAX,
              "INSTINCT_MAX holds the whole recipe");

static int instinct_index(const InstinctWeight *w)
{
    return w->into_hidden ? net_hidden_weight(w->to, w->from)
                          : net_out_weight(w->to, w->from);
}

int genome_instinct(int *index, float *value, int max)
{
    int n = INSTINCT_COUNT < max ? INSTINCT_COUNT : max;
    for (int k = 0; k < n; k++) {
        index[k] = instinct_index(&INSTINCT[k]);
        value[k] = INSTINCT[k].value;
    }
    return n;
}

void genome_clear_hidden(Genome *g, int from, int to)
{
    for (int h = from; h < to; h++) {
        for (int i = 0; i <= NET_IN; i++) {
            g->g[net_hidden_weight(h, i)] = 0.0f;
        }
        for (int o = 0; o < NET_OUT; o++) {
            g->g[net_out_weight(o, h)] = 0.0f;
        }
    }
}

void genome_add_instinct(Genome *g, const Settings *s)
{
    for (int k = 0; k < INSTINCT_COUNT; k++) {
        int at = instinct_index(&INSTINCT[k]);
        g->g[at] = clamp(g->g[at] + INSTINCT[k].value, -s->weight_limit,
                         s->weight_limit);
    }
}

/* The size of one value's whole range: the step a mutation takes is
 * mutation_spread times this, so traits and weights mutate alike. */
static float gene_range(int i, const Settings *s)
{
    return i < GENE_TRAITS ? 1.0f : 2.0f * s->weight_limit;
}

/* Brings a mutated value back into its range. */
static float gene_fix(int i, float v, float before, const Settings *s)
{
    /* NaN (not a number) or infinity would spread to every child and
     * every network output. Every comparison with NaN is false, so the
     * clamp below would let a NaN straight through: it must be caught
     * first. */
    if (!isfinite(v)) {
        return before;
    }
    if (i == GENE_HUE) {
        return wrap01(v);
    }
    if (i < GENE_TRAITS) {
        return clamp(v, 0.0f, 1.0f);
    }
    return clamp(v, -s->weight_limit, s->weight_limit);
}

static void genome_mutate(Genome *g, Rng *r, const Settings *s)
{
    for (int i = 0; i < GENOME_LEN; i++) {
        /* One draw per value whether or not it mutates, so the number of
         * draws, and with it every later random number, does not depend
         * on which values changed. */
        if (rng_unit(r) >= s->mutation_rate) {
            continue;
        }
        float before = g->g[i];
        float step = rng_normal(r) * s->mutation_spread * gene_range(i, s);
        if (i < GENE_TRAITS) {
            step *= s->trait_mutation_scale; /* times 1.0f changes no bit */
            /* 1u << i: an unsigned one moved up i places, the bit for gene
             * i. & keeps only the bits set in both, so the result is not 0
             * exactly when gene i's bit is on. */
            bool may_jump = ((unsigned)s->jump_genes & (1u << i)) != 0;
            /* && stops at a false left side, so with the bit off the right
             * side's draw never happens: defaults draw what they always did. */
            if (may_jump && rng_unit(r) < s->jump_chance) {
                g->g[i] = rng_unit(r);
                continue;
            }
        }
        g->g[i] = gene_fix(i, before + step, before, s);
    }
}

/* One draw: which parent this part comes from. */
static const Genome *pick_parent(const Genome *a, const Genome *b, Rng *r)
{
    return rng_below(r, 2) == 0 ? a : b;
}

bool genome_animal_gene(int gene)
{
    switch (gene) {
    case GENE_SWIM:
    case GENE_WINGS:  /* where it lives */
    case GENE_LEAF:
    case GENE_FRUIT:
    case GENE_MEAT:   /* what it eats */
    case GENE_ARMOUR:
    case GENE_LEGS:
    case GENE_SPEED:
    case GENE_SIGHT:
        return true;
    default:
        return false;
    }
}

void genome_cross(Genome *child, const Genome *a, const Genome *b, Rng *r,
                  const Settings *s)
{
    for (int i = 0; i < GENE_TRAITS; i++) {
        /* The draw is made even when it is not used, so that the setting moves
         * no later draw. */
        const Genome *from = pick_parent(a, b, r);
        if (s->mate_mother_body && genome_animal_gene(i)) {
            from = a; /* the mother */
        }
        child->g[i] = from->g[i];
    }
    /* A hidden value's group: its row of weights in, bias included (so <=),
     * and one weight out to each output. */
    for (int h = 0; h < NET_HIDDEN; h++) {
        const Genome *from = pick_parent(a, b, r);
        for (int i = 0; i <= NET_IN; i++) {
            int at = net_hidden_weight(h, i);
            child->g[at] = from->g[at];
        }
        for (int o = 0; o < NET_OUT; o++) {
            int at = net_out_weight(o, h);
            child->g[at] = from->g[at];
        }
    }
    /* The outputs' biases belong to no hidden value. */
    for (int o = 0; o < NET_OUT; o++) {
        int at = net_out_weight(o, NET_HIDDEN);
        child->g[at] = pick_parent(a, b, r)->g[at];
    }
    genome_mutate(child, r, s);
}

float genome_kinship(const Genome *a, const Genome *b)
{
    /* Every gene counted the plain way first, with no test of which gene it
     * is inside the loop: a loop with no branch is one the compiler can run
     * several genes at a time (SSE instructions). This is the hottest loop of
     * a crowded world, called for every neighbour every tick. */
    int matches = 0;
    for (int i = 0; i < KIN_BLOCKED; i++) {
        /* A comparison is an int in C, 1 or 0, so it adds like a count. */
        matches += fabsf(a->g[i] - b->g[i]) < KIN_TOLERANCE;
    }
    for (int i = KIN_BLOCKED; i < GENOME_LEN; i++) {
        matches += fabsf(a->g[i] - b->g[i]) < KIN_TOLERANCE;
    }
    /* Then the one gene on a wheel is put right: 0.98 and 0.01 are close.
     * Take back the plain count of it and add the count round the wheel. */
    float d = fabsf(a->g[GENE_HUE] - b->g[GENE_HUE]);
    float round = d > 0.5f ? 1.0f - d : d;
    matches += (round < KIN_TOLERANCE) - (d < KIN_TOLERANCE);
    /* Counting is symmetric because fabsf(a - b) == fabsf(b - a) exactly:
     * a - b and b - a are the same number with opposite signs. */
    return (float)matches / (float)GENOME_LEN;
}

float genome_body_likeness(const Genome *a, const Genome *b)
{
    float total = 0.0f;
    for (int i = 0; i < GENE_TRAITS; i++) {
        float d = fabsf(a->g[i] - b->g[i]);
        if (i == GENE_HUE) {
            /* Round the wheel the short way, at most 0.5; doubled, so that
             * half way round counts as fully different, as 0 and 1 do. */
            d = (d > 0.5f ? 1.0f - d : d) * 2.0f;
        }
        total += 1.0f - d;
    }
    return total / (float)GENE_TRAITS;
}

