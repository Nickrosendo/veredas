#include "kind.h"

#include "creature.h" /* creature_role, creature_kind */

/* The drawing's gfx_mix (gfx/gfx_hash.h), repeated here because the core never
 * includes drawing headers. The two must stay equal: test_kind checks it. */
static uint32_t kind_mix(uint32_t n)
{
    /* uint32_t products wrap, as JavaScript's Math.imul does. */
    n = (n ^ (n >> 13)) * 1274126177u;
    return n ^ (n >> 16);
}

/* RULES DATA (see kind.h): each animal's role, in the drawing table's order.
 * A [NAME] = value list ("designated initialisers") ties each value to its
 * name, so a reordered enum cannot shift the roles by one. */
const int KIND_ROLE[SPECIES_COUNT] = {
    [SPECIES_WOLF] = ROLE_HUNTER,        [SPECIES_LION] = ROLE_HUNTER,
    [SPECIES_TIGER] = ROLE_HUNTER,       [SPECIES_OTTER] = ROLE_SWIMMER,
    [SPECIES_BEAVER] = ROLE_SWIMMER,     [SPECIES_HIPPO] = ROLE_SWIMMER,
    [SPECIES_ELEPHANT] = ROLE_ARMOURED,  [SPECIES_RHINO] = ROLE_ARMOURED,
    [SPECIES_ARMADILLO] = ROLE_ARMOURED, [SPECIES_HARE] = ROLE_RUNNER,
    [SPECIES_GAZELLE] = ROLE_RUNNER,     [SPECIES_FOX] = ROLE_RUNNER,
    [SPECIES_FENNEC] = ROLE_WATCHER,     [SPECIES_LEMUR] = ROLE_WATCHER,
    [SPECIES_DEER] = ROLE_GRAZER,        [SPECIES_ZEBRA] = ROLE_GRAZER,
    [SPECIES_GOAT] = ROLE_GRAZER,        [SPECIES_SHARK] = ROLE_SEA_HUNTER,
    [SPECIES_DOLPHIN] = ROLE_SEA_HUNTER, [SPECIES_SEA_TURTLE] = ROLE_SEA_ARMOURED,
    [SPECIES_MANATEE] = ROLE_SEA_GRAZER, [SPECIES_EAGLE] = ROLE_AIR_HUNTER,
    [SPECIES_VULTURE] = ROLE_AIR_HUNTER, [SPECIES_PARROT] = ROLE_AIR_GRAZER,
    [SPECIES_OWL] = ROLE_AIR_WATCHER,
};

/* Words only, never read by a rule: the notices name a kind with these. */
const char *const KIND_PLURAL[SPECIES_COUNT] = {
    [SPECIES_WOLF] = "wolves",         [SPECIES_LION] = "lions",
    [SPECIES_TIGER] = "tigers",        [SPECIES_OTTER] = "otters",
    [SPECIES_BEAVER] = "beavers",      [SPECIES_HIPPO] = "hippos",
    [SPECIES_ELEPHANT] = "elephants",  [SPECIES_RHINO] = "rhinos",
    [SPECIES_ARMADILLO] = "armadillos", [SPECIES_HARE] = "hares",
    [SPECIES_GAZELLE] = "gazelles",    [SPECIES_FOX] = "foxes",
    [SPECIES_FENNEC] = "fennecs",      [SPECIES_LEMUR] = "lemurs",
    [SPECIES_DEER] = "deer",           [SPECIES_ZEBRA] = "zebras",
    [SPECIES_GOAT] = "goats",          [SPECIES_SHARK] = "sharks",
    [SPECIES_DOLPHIN] = "dolphins",    [SPECIES_SEA_TURTLE] = "sea turtles",
    [SPECIES_MANATEE] = "manatees",    [SPECIES_EAGLE] = "eagles",
    [SPECIES_VULTURE] = "vultures",    [SPECIES_PARROT] = "parrots",
    [SPECIES_OWL] = "owls",
};

BodyTraits species_traits(const Genome *g)
{
    /* The body shows whichever plant food it digests better. */
    float leaf = g->g[GENE_LEAF];
    float fruit = g->g[GENE_FRUIT];
    BodyTraits t = {g->g[GENE_SIZE], g->g[GENE_SPEED], g->g[GENE_SIGHT],
                    leaf > fruit ? leaf : fruit, g->g[GENE_MEAT],
                    g->g[GENE_ARMOUR], g->g[GENE_WEAPON], g->g[GENE_LEGS],
                    g->g[GENE_SWIM], g->g[GENE_SWIM] >= SEA_FROM ? 1.0f : 0.0f,
                    g->g[GENE_WINGS] >= AIR_FROM ? 1.0f : 0.0f, 0.0f};
    return t;
}

/* A trait cut into SPECIES_TRAIT_STEPS steps, as 0..1: 0, 1/3, 2/3 or 1. */
static float round_trait(float value)
{
    /* Before the cast below: converting a float too large for int is
     * undefined. The test also sends NaN (not a number) to the bottom step,
     * because every comparison with NaN is false. */
    if (value >= 1.0f) {
        return 1.0f;
    }
    if (!(value > 0.0f)) {
        return 0.0f;
    }
    int step = (int)(value * (float)SPECIES_TRAIT_STEPS); /* a cast drops the fraction */
    step = step > SPECIES_TRAIT_STEPS - 1 ? SPECIES_TRAIT_STEPS - 1 : step;
    return (float)step / (float)(SPECIES_TRAIT_STEPS - 1);
}

BodyTraits species_round(const BodyTraits *t)
{
    BodyTraits r = {round_trait(t->size),   round_trait(t->speed),
                    round_trait(t->sight),  round_trait(t->plant),
                    round_trait(t->meat),   round_trait(t->armour),
                    round_trait(t->weapon), round_trait(t->legs),
                    round_trait(t->swim),  t->sea,
                    t->air,                t->aloft};
    return r;
}

int species_role(const BodyTraits *t)
{
    if (t->air > 0.5f) {
        if (t->meat > t->plant && t->meat >= PART_FROM) {
            return ROLE_AIR_HUNTER;
        }
        return t->sight >= WATCHER_SIGHT ? ROLE_AIR_WATCHER : ROLE_AIR_GRAZER;
    }
    if (t->sea > 0.5f) {
        if (t->meat > t->plant && t->meat >= PART_FROM) {
            return ROLE_SEA_HUNTER;
        }
        return t->armour >= PART_FROM ? ROLE_SEA_ARMOURED : ROLE_SEA_GRAZER;
    }
    if (t->meat > t->plant && t->meat >= PART_FROM) {
        return ROLE_HUNTER;
    }
    if (t->swim >= PART_FROM) {
        return ROLE_SWIMMER;
    }
    if (t->armour >= PART_FROM) {
        return ROLE_ARMOURED;
    }
    if (t->speed >= PART_FROM || t->legs >= PART_FROM) {
        return ROLE_RUNNER;
    }
    if (t->sight >= WATCHER_SIGHT) {
        return ROLE_WATCHER;
    }
    return ROLE_GRAZER;
}

uint32_t species_hash(uint32_t lineage, int role)
{
    /* uint32_t products wrap, which is what a hash wants. */
    return kind_mix(lineage * 0x9E3779B1u ^ (uint32_t)role * 0x85EBCA77u);
}

int species_pick(uint32_t lineage, int role)
{
    int count = 0;
    for (int s = 0; s < SPECIES_COUNT; s++) {
        count += KIND_ROLE[s] == role; /* a comparison is 1 or 0, so it adds up */
    }
    if (count == 0) {
        return SPECIES_WOLF; /* a role out of range: nothing to choose from */
    }
    int index = (int)(species_hash(lineage, role) % (uint32_t)count);
    int pick = SPECIES_WOLF;
    for (int s = 0; s < SPECIES_COUNT; s++) {
        if (KIND_ROLE[s] == role && index-- == 0) {
            pick = s; /* the index-th of the role, in table order */
        }
    }
    return pick;
}

int creature_role(const Creature *c)
{
    BodyTraits t = species_traits(&c->genome);
    BodyTraits r = species_round(&t);
    return species_role(&r);
}

int creature_kind(const Creature *c)
{
    return species_pick(c->lineage, creature_role(c));
}
