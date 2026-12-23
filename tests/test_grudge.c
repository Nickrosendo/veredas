/* grudge: who takes a grudge when an animal is killed, and when it is over. */
#include "test.h"

#include <stdio.h>
#include <string.h>

#include "brain_script.h"
#include "genome.h"
#include "grudge.h"
#include "kind.h"
#include "sim.h"

/* An empty world of soil, grudges on. */
static void make_sim(Sim *sim)
{
    Settings set = settings_default();
    snprintf(set.brain_name, sizeof(set.brain_name), "script");
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    set.min_creatures = 0;
    set.grudges = 1;
    CHECK(sim_init(sim, &set, 7, 64, 64));
    for (int i = 0; i < 64 * 64; i++) {
        sim->world.terrain[i] = TERRAIN_SOIL;
        sim->world.veg[i] = 0;
    }
}

/* A grown plant-eater, or a hunter, at (x, y). Everyone of the same line has
 * the same genes (kinship 1); two lines share none of theirs. */
static int put(Sim *sim, int x, int y, float line, bool hunter)
{
    int slot = pool_spawn(&sim->pool, &sim->world, x, y);
    CHECK(slot >= 0);
    Creature *c = &sim->pool.items[slot];
    for (int g = 0; g < GENOME_LEN; g++) {
        c->genome.g[g] = line;
    }
    c->genome.g[GENE_SWIM] = 0.0f;
    c->genome.g[GENE_WINGS] = 0.0f;
    c->genome.g[GENE_LEAF] = hunter ? 0.1f : 0.8f;
    c->genome.g[GENE_FRUIT] = 0.1f;
    c->genome.g[GENE_MEAT] = hunter ? 0.8f : 0.1f;
    c->energy = 20.0f;
    c->health = creature_max_health(c, &sim->set);
    c->age = CREATURE_GROWN_AGE;
    c->heading = HEADING_EAST;
    return slot;
}

static void born_to(Sim *sim, int young, int mother, int father)
{
    Creature *c = &sim->pool.items[young];
    c->mother = sim->pool.items[mother].id;
    c->mother_slot = mother;
    c->father = sim->pool.items[father].id;
}

/* The killer in slot k kills the creature in slot v, as the Sim would have it. */
static int kill_by(Sim *sim, int v, int k)
{
    Pool *p = &sim->pool;
    Creature *c = &p->items[v];
    c->health = 0.0f;
    c->recent_hits[c->hits_taken % HITS_KEPT] = (Hit){p->items[k].id, p->now};
    c->hits_taken++;
    int taken = grudge_on_death(p, c, true, &sim->set);
    pool_kill(p, &sim->world, v, &sim->set, DEATH_WOUNDS);
    return taken;
}

/* Spends id 0, so the animals of a test have ids of their own. */
static void spend_id_zero(Sim *sim)
{
    int slot = put(sim, 60, 60, 0.5f, false);
    CHECK(sim->pool.items[slot].id == 0);
    pool_kill(&sim->pool, &sim->world, slot, &sim->set, DEATH_HUNGER);
}

static void test_young_remember(void)
{
    Sim sim;
    make_sim(&sim);
    spend_id_zero(&sim);
    int m = put(&sim, 10, 10, 0.2f, false), f = put(&sim, 12, 10, 0.2f, false);
    int a = put(&sim, 14, 10, 0.2f, false), b = put(&sim, 16, 10, 0.2f, false);
    int k = put(&sim, 11, 10, 0.9f, true);
    int k2 = put(&sim, 30, 10, 0.9f, true);
    born_to(&sim, a, m, f);
    born_to(&sim, b, m, f);
    sim.pool.items[b].age = 3; /* small ones remember too */
    int c = put(&sim, 18, 10, 0.2f, false), other = put(&sim, 20, 10, 0.2f, false);
    born_to(&sim, c, other, f);
    sim.pool.now = 500;
    CHECK(kill_by(&sim, m, k) == 2);
    const Creature *pa = &sim.pool.items[a], *pb = &sim.pool.items[b], *pc = &sim.pool.items[c];
    CHECK(pa->grudge.held == GRUDGE_MOTHER && pb->grudge.held == GRUDGE_MOTHER);
    CHECK(pa->grudge.against == sim.pool.items[k].id && pa->grudge.since == 500);
    CHECK(grudge_killer(&sim.pool, pa) == &sim.pool.items[k]);
    CHECK(pc->grudge.held == GRUDGE_NONE && sim.pool.items[f].grudge.held == GRUDGE_NONE);
    /* The father, by another: the first grudge stays, c takes its own. */
    CHECK(kill_by(&sim, f, k2) == 1);
    CHECK(pa->grudge.against == sim.pool.items[k].id);
    CHECK(pc->grudge.held == GRUDGE_FATHER && pc->grudge.against == sim.pool.items[k2].id);
    CHECK(sim.pool.grudges_taken == 3);
    sim_free(&sim);
}

/* Close family of the killer takes none; one drawn as the same animal does. */
static void test_spared_and_same_animal(void)
{
    Sim sim;
    make_sim(&sim);
    spend_id_zero(&sim);
    int m = put(&sim, 10, 10, 0.2f, false), f = put(&sim, 12, 10, 0.2f, false);
    int kin = put(&sim, 14, 10, 0.9f, true), same = put(&sim, 16, 10, 0.2f, false);
    int k = put(&sim, 11, 10, 0.9f, true);
    born_to(&sim, kin, m, f);
    born_to(&sim, same, m, f);
    /* The same body as the killer's and the same family name, another brain. */
    Creature *c = &sim.pool.items[same];
    memcpy(c->genome.g, sim.pool.items[k].genome.g, GENE_TRAITS * sizeof(float));
    c->lineage = sim.pool.items[k].lineage;
    CHECK(creature_kind(c) == creature_kind(&sim.pool.items[k]));
    CHECK(genome_kinship(&c->genome, &sim.pool.items[k].genome) < sim.set.family_peace);
    CHECK(kill_by(&sim, m, k) == 1);
    CHECK(sim.pool.items[kin].grudge.held == GRUDGE_NONE);
    CHECK(c->grudge.held == GRUDGE_MOTHER);
    sim_free(&sim);
}

/* A killer already dying leaves no grudge; one that dies later ends them, and
 * a newborn in its slot is not mistaken for it. */
static void test_killer_gone(void)
{
    Sim sim;
    make_sim(&sim);
    spend_id_zero(&sim);
    int m = put(&sim, 10, 10, 0.2f, false), f = put(&sim, 12, 10, 0.2f, false);
    int a = put(&sim, 14, 10, 0.2f, false);
    int k = put(&sim, 11, 10, 0.9f, true), k2 = put(&sim, 30, 10, 0.9f, true);
    born_to(&sim, a, m, f);
    Creature *c = &sim.pool.items[a];
    float health = sim.pool.items[k].health;
    sim.pool.items[k].health = 0.0f;
    CHECK(kill_by(&sim, m, k) == 0);
    sim.pool.items[k].health = health;
    CHECK(kill_by(&sim, f, k2) == 1);
    /* Its slot taken by another: the id tells. */
    uint32_t id = sim.pool.items[k2].id;
    sim.pool.items[k2].id = 9999;
    CHECK(grudge_killer(&sim.pool, c) == NULL);
    sim.pool.items[k2].id = id;
    /* It starves: the grudge is over, and nobody avenged anyone. */
    grudge_on_death(&sim.pool, &sim.pool.items[k2], false, &sim.set);
    CHECK(c->grudge.held == GRUDGE_NONE && sim.pool.grudges_avenged == 0);
    sim_free(&sim);
}

/* The killer may be animal number 0, and an animal with no parents, whose
 * mother and father read 0, is no young of number 0. */
static void test_founder_zero(void)
{
    Sim sim;
    make_sim(&sim);
    int k = put(&sim, 11, 10, 0.9f, true);
    CHECK(sim.pool.items[k].id == 0);
    int m = put(&sim, 10, 10, 0.2f, false), f = put(&sim, 12, 10, 0.2f, false);
    int a = put(&sim, 14, 10, 0.2f, false), k2 = put(&sim, 13, 10, 0.6f, true);
    born_to(&sim, a, m, f);
    CHECK(kill_by(&sim, m, k) == 1);
    CHECK(grudge_killer(&sim.pool, &sim.pool.items[a]) == &sim.pool.items[k]);
    CHECK(kill_by(&sim, k, k2) == 0); /* nobody is its young */
    CHECK(sim.pool.items[a].grudge.held == GRUDGE_NONE);
    sim_free(&sim);
}

/* An avenger's kill leaves grudges of its own, unless grudge_feud is off. */
static void test_feud(void)
{
    for (int feud = 0; feud <= 1; feud++) {
        Sim sim;
        make_sim(&sim);
        spend_id_zero(&sim);
        sim.set.grudge_feud = feud;
        int m = put(&sim, 10, 10, 0.2f, false), f = put(&sim, 12, 10, 0.2f, false);
        int a = put(&sim, 14, 10, 0.2f, true), k = put(&sim, 11, 10, 0.9f, true);
        int young = put(&sim, 30, 10, 0.9f, true);
        born_to(&sim, a, m, f);
        born_to(&sim, young, k, k);
        CHECK(kill_by(&sim, m, k) == 1);
        CHECK(kill_by(&sim, k, a) == feud);
        CHECK(sim.pool.grudges_avenged == 1);
        CHECK(sim.pool.items[a].grudge.held == GRUDGE_NONE);
        CHECK((sim.pool.items[young].grudge.held == GRUDGE_MOTHER) == (feud == 1));
        sim_free(&sim);
    }
}

/* Off, nobody takes one and the world is the one without the rule; on but with
 * nothing acting on them, only the fingerprint can tell. */
static void test_off(void)
{
    Sim sim;
    make_sim(&sim);
    spend_id_zero(&sim);
    sim.set.grudges = 0;
    int m = put(&sim, 10, 10, 0.2f, false), f = put(&sim, 12, 10, 0.2f, false);
    int a = put(&sim, 14, 10, 0.2f, false), k = put(&sim, 11, 10, 0.9f, true);
    born_to(&sim, a, m, f);
    CHECK(kill_by(&sim, m, k) == 0 && sim.pool.items[a].grudge.held == GRUDGE_NONE);
    sim_free(&sim);
}

int main(void)
{
    CHECK(brain_register(&BRAIN_SCRIPT));
    test_young_remember();
    test_spared_and_same_animal();
    test_killer_gone();
    test_founder_zero();
    test_feud();
    test_off();
    TEST_SUMMARY();
}
