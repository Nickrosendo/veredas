/*
 * genome: everything a creature inherits, as one flat array of floats.
 * The first GENE_TRAITS values are traits (size, speed, sight, leaf, fruit and
 * meat digestion, hue, ageing, armour, weapon, growth, territory);
 * the rest are the weights of the creature's neural network. A child takes
 * each part from one of its two parents, with small random changes.
 */
#ifndef VEREDAS_GENOME_H
#define VEREDAS_GENOME_H

#include "rng.h"
#include "settings.h"

/* The traits, as positions in Genome.g. Each is stored in 0..1.
 * GENE_LEAF, GENE_FRUIT and GENE_MEAT are how well the creature digests each
 * food; they are separate genes, so one can rise without the others falling,
 * and an upkeep cost (see Settings) keeps a creature from having both. */
enum {
    GENE_SIZE,
    GENE_SPEED,
    GENE_SIGHT,
    GENE_LEAF,
    GENE_FRUIT,
    GENE_MEAT,
    GENE_HUE,
    GENE_AGEING, /* 0 ages slowly, 1 ages quickly (see Settings) */
    GENE_ARMOUR, /* takes off a share of every hit; costs upkeep */
    GENE_WEAPON, /* adds to every hit landed; costs upkeep */
    GENE_GROWTH, /* the share of surplus energy that goes into body */
    GENE_TERRITORY, /* how readily an adult turns on a stranger beside it */
    GENE_LEGS, /* long legs: crosses marsh and sand free, pays on other ground */
    GENE_SWIM, /* a swimming body: crosses shallows free, pays on land */
    GENE_NIGHT_EYES, /* sees in the dark, is dazzled in full light; costs upkeep */
    GENE_LEARN, /* how fast it learns in its life from meals and pain; costs upkeep */
    /* How sure its choices are: high picks the strongest action nearly always,
     * low tries others more often (brain_net.c). No upkeep: a dithering
     * creature wastes ticks, and an over-sure one gets stuck. */
    GENE_SURE,
    /* How long it remembers where it last ate well, from nothing to
     * place_memory_max ticks (creature_place_span); costs upkeep. */
    GENE_PLACE_MEMORY,
    /* Wings (the air half). Below AIR_FROM they make a share of the hits aimed
     * at the body miss, the mirror of armour; from AIR_FROM up the body is a
     * flyer, which can go up onto the sky grid. Costs upkeep, like armour. */
    GENE_WINGS,
    /* How steady its choices are: the action it was doing gets up to
     * STEADY_MAX added to its output, so a steady creature keeps at a thing
     * until something else clearly pulls harder, and an unsteady one changes
     * its mind every tick (the meaningful lives plan, B6). No upkeep, like
     * GENE_SURE: one keeps at the wrong thing, the other finishes nothing. */
    GENE_STEADY,
    /* How firmly it holds a goal it has taken up (the goals that last plan,
     * design A; goal.h): the held goal's want gets up to RESOLVE_MAX added
     * when weighed against giving up or another goal, and its time limit
     * grows with it. No upkeep, like GENE_STEADY: a resolute animal walks past
     * food and into trouble, a fickle one never gets anywhere. */
    GENE_RESOLVE,
    /* How much keeping still hides it (the hunters that think plan, design
     * S1; stillness_hides): anyone looking sees it 1 - stealth * (1 - pace)
     * as clearly as they otherwise would, where pace is the share of its last
     * few ticks it chose to walk (Creature.pace). For hunters that creep and
     * prey that freeze alike. Costs upkeep (stealth_upkeep). */
    GENE_STEALTH,
    GENE_TRAITS
};

/* A swim gene from here up is a sea body (the water and air design, 5.1):
 * deep water and the shallows are its ground, soil is closed to it. Below it a
 * swimmer keeps its land body and only pays less in the shallows. A fixed
 * line, not a setting, so the drawing code and the simulation share it. */
#define SEA_FROM 0.8f
/* A wing gene from here up is a flyer (the water and air design, 5.1 and
 * 5.4): it can go up into the air and come down to act. Fixed like SEA_FROM. */
#define AIR_FROM 0.8f

/* The sharpness of the choice at the sure gene's two ends: an action's chance
 * is in proportion to exp(output * sharpness). At 20 an output ahead of the
 * next by 0.25 already wins more than 99 times in 100, which is close to
 * always taking the strongest; at 0.5 an output ahead by 1 wins only about
 * 1.6 times as often. */
#define SURE_MIN 0.5f
#define SURE_MAX 20.0f
/* What the steady gene adds at its top to the output of the action a creature
 * was doing, before the sharpness. Founder outputs differ by a few units, so a
 * full gene holds an action against small pulls, not against a hunter seen. */
#define STEADY_MAX 1.5f
/* What the resolve gene adds at its top to a held goal's want. The founders'
 * wants run from about -3 to 3 (genome.c), so a full gene keeps a goal through
 * a want that has fallen well below the line, or against another want up to
 * 3 stronger. */
#define RESOLVE_MAX 5.0f
/* What the resolve gene adds at its top to the output of the action that heads
 * towards the held goal (Senses.way): a resolute animal keeps to its way, a
 * fickle one wanders off it. Founders walk on by habit, an output some 3
 * above turning, and without this they kept walking past a goal to one side
 * (2026-12-12). */
#define WAY_MAX 12.0f

/* The network: NET_IN senses plus a constant 1 feed NET_HIDDEN hidden
 * values, which plus a constant 1 feed NET_OUT outputs: one per action, one
 * per memory value, the call, and one want per goal kind. NET_IN must equal
 * SENSE_COUNT and NET_OUT ACT_COUNT + MEMORY_VALUES + 1 + AIM_KINDS - 1
 * (brain.h); brain_net.c checks both when compiled. */
#define NET_IN 91
#define NET_HIDDEN 15
#define NET_OUT 17
/* The parentheses matter: a macro is pasted as text, and without them
 * "2 * NET_WEIGHTS" would multiply only the first term. */
#define NET_WEIGHTS ((NET_IN + 1) * NET_HIDDEN + (NET_HIDDEN + 1) * NET_OUT)
#define GENOME_LEN (GENE_TRAITS + NET_WEIGHTS)

/*
 * The definition brain.h left out. brain.h's "typedef struct Genome
 * Genome;" said only that a struct Genome exists; this says what is in it.
 * Repeating the typedef is allowed (since C11) because it names the same
 * type. A fixed-size array inside a struct is part of the struct: copying
 * a Genome by assignment copies all GENOME_LEN floats.
 */
typedef struct Genome {
    float g[GENOME_LEN];
} Genome;

/* Whether this trait has a say in which animal a body is drawn as: the ones
 * species_role reads (kind.c). A trait it starts to read belongs here too;
 * test_child_is_its_mothers_animal finds one that is missing. */
bool genome_animal_gene(int gene);

/* Random traits in 0..1 and random weights, normally spread with spread
 * weight_start_spread and clamped to plus or minus weight_limit. */
void genome_random(Genome *g, Rng *r, const Settings *s);
/* Writes into *child a mix of two parents. Each trait comes whole from one
 * of them; so does each hidden value, with every weight into it and out of
 * it, because a hidden value only means something together with its own
 * weights, and mixing single weights tends to break both networks; and each
 * output's bias. Then each value, with probability mutation_rate, moves by a
 * normal step of mutation_spread times the value's range. Traits are clamped
 * to 0..1, hue wraps round, weights are clamped to plus or minus
 * weight_limit. Crossing a genome with itself gives a mutated copy.
 * a is the mother: with mate_mother_body on, the traits that decide which
 * animal the child is drawn as (genome_animal_gene) all come from a. */
void genome_cross(Genome *child, const Genome *a, const Genome *b, Rng *r,
                  const Settings *s);
/* How related two genomes look: the share of values that nearly match,
 * from 1 (identical) down towards 0. The same either way round. */
float genome_kinship(const Genome *a, const Genome *b);
/* How alike two bodies look: 1 for identical traits, falling to 0 for opposite
 * ones. Only the traits count, never the network weights. Hue is a distance
 * round the colour wheel. The same either way round. */
float genome_body_likeness(const Genome *a, const Genome *b);

/* The founder instinct (the foraging design, section 8): a fixed recipe of
 * weights through the first four hidden values that makes a brain bite food in
 * reach, step towards plants ahead, turn towards plants or a remembered meal to
 * one side, and turn to look round when hungry with nothing in sight. Founders
 * get it added to their random weights when instinct is on; children inherit
 * and mutate it like any other genes, and no rule ever reads or restores it.
 * INSTINCT_MAX is room enough for the whole recipe. */
#define INSTINCT_MAX 128
/* Adds the recipe to g's weights, each kept within plus or minus weight_limit.
 * Draws no random numbers. */
void genome_add_instinct(Genome *g, const Settings *s);
/* The first of the hidden values the held goal added (10, 11 and 12), the
 * season routes (13) and the quarry (14). */
#define GOAL_HIDDEN_FIRST 10
/* Sets to 0 every weight into and out of hidden values from..to - 1, their
 * biases included: a founder's new hidden values then carry only the
 * instinct added after, not random noise into every action. */
void genome_clear_hidden(Genome *g, int from, int to);
/* Writes the recipe, at most max entries: where each weight sits in Genome.g
 * and the value the recipe adds there. Returns how many. For tests and probes
 * measuring how far evolution has moved from it. */
int genome_instinct(int *index, float *value, int max);

/* Where a weight sits in Genome.g. From input i (NET_IN for the constant
 * 1, the bias) into hidden value h; from hidden value j (NET_HIDDEN for
 * the bias) into output o. The weights start after the traits: first every
 * hidden value's NET_IN + 1 weights, one row per hidden value, then every
 * output's NET_HIDDEN + 1 weights. A matrix stored row after row in a flat
 * array, as the grid is.
 *
 * static inline in the header, not a function in genome.c: the brain looks up
 * a weight about 800 times a creature a tick, and a call into another file
 * cannot be inlined (each .c file is compiled alone), so every lookup was a
 * real call and return round one addition. Here each file that includes this
 * gets its own copy, which the compiler folds into the index it computes. */
static inline int net_hidden_weight(int h, int i)
{
    return GENE_TRAITS + h * (NET_IN + 1) + i;
}

static inline int net_out_weight(int o, int j)
{
    return GENE_TRAITS + NET_HIDDEN * (NET_IN + 1) + o * (NET_HIDDEN + 1) + j;
}

#endif
