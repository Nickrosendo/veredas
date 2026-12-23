/* grudge: who takes a grudge when an animal is killed, and when it is over. */
#include "test.h"

#include <stdio.h>
#include <string.h>

#include "brain_script.h"
#include "fight.h"
#include "genome.h"
#include "goal.h"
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
        CHECK(sim.pool.avenges_total == 1 && sim.pool.avenges[0].parent == GRUDGE_MOTHER);
        CHECK(sim.pool.avenges[0].avenger == sim.pool.items[a].id);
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

/* Three of one line, their killer east of them, the holder first. */
typedef struct { int holder, mate1, mate2, killer; } HerdScene;
static HerdScene herd_scene(Sim *sim, int killer_x)
{
    make_sim(sim);
    spend_id_zero(sim);
    HerdScene h = {.holder = put(sim, 10, 10, 0.2f, false),
                   .mate1 = put(sim, 10, 11, 0.2f, false),
                   .mate2 = put(sim, 10, 9, 0.2f, false),
                   .killer = put(sim, killer_x, 10, 0.9f, true)};
    /* The killer no larger than the three together. */
    sim->pool.items[h.killer].grown = 0.0f;
    for (int g = 0; g < 3; g++) {
        Creature *m = &sim->pool.items[(int[]){h.holder, h.mate1, h.mate2}[g]];
        m->grown = 2.0f;
        m->health = creature_max_health(m, &sim->set); /* more, being larger */
    }
    Creature *c = &sim->pool.items[h.holder];
    c->grudge = (Grudge){.held = GRUDGE_MOTHER, .against = sim->pool.items[h.killer].id,
                         .slot = h.killer};
    return h;
}

static void go_on(Sim *sim, int slot, uint8_t kind)
{
    Senses in = {0};
    Action a = {.kind = kind, .hold = 1};
    goal_update(&sim->world, &sim->pool, slot, &in, &a, &sim->set);
}

static bool charging(const Sim *sim, int slot, int killer)
{
    const Creature *c = &sim->pool.items[slot];
    return c->aim.kind == AIM_QUARRY && c->aim.grudge == CHARGE_HERD &&
           c->aim.quarry_id == sim->pool.items[killer].id;
}

/* Who counts towards a herd. */
static void test_herd_counts(void)
{
    Sim sim;
    HerdScene h = herd_scene(&sim, 16);
    int herd[GRUDGE_HERD_MAX];
    Pool *p = &sim.pool;
    CHECK(grudge_herd_round(&sim.world, p, h.holder, &sim.set, herd) == 3);
    CHECK(herd[0] == h.holder);
    /* Not from beyond grudge_herd_cells. */
    HerdScene far = {0};
    Sim other;
    far = herd_scene(&other, 17);
    CHECK(grudge_herd_round(&other.world, &other.pool, far.holder, &other.set, herd) == 0);
    sim_free(&other);
    /* Two are too few: one too young, a hunter, asleep, or the killer's kin. */
    Creature *m = &p->items[h.mate2];
    m->age = CREATURE_GROWN_AGE - 1;
    CHECK(grudge_herd_round(&sim.world, p, h.holder, &sim.set, herd) == 0);
    m->age = CREATURE_GROWN_AGE;
    m->current.kind = ACT_SLEEP;
    CHECK(grudge_herd_round(&sim.world, p, h.holder, &sim.set, herd) == 0);
    m->current.kind = ACT_REST;
    float meat = m->genome.g[GENE_MEAT];
    m->genome.g[GENE_MEAT] = 1.0f;
    CHECK(grudge_herd_round(&sim.world, p, h.holder, &sim.set, herd) == 0);
    m->genome.g[GENE_MEAT] = meat;
    CHECK(grudge_herd_round(&sim.world, p, h.holder, &sim.set, herd) == 3);
    /* Together smaller than the killer: no. */
    p->items[h.killer].grown = 50.0f;
    CHECK(grudge_herd_round(&sim.world, p, h.holder, &sim.set, herd) == 0);
    p->items[h.killer].grown = 0.0f;
    /* The killer up in the air, or driven off lately: no. */
    p->items[h.killer].up = 1;
    CHECK(grudge_herd_round(&sim.world, p, h.holder, &sim.set, herd) == 0);
    p->items[h.killer].up = 0;
    p->items[h.killer].driven = DRIVEN_RESTING;
    CHECK(grudge_herd_round(&sim.world, p, h.holder, &sim.set, herd) == 0);
    sim_free(&sim);
}

/* A herd-mate that is the killer's close family does not go along. Its looks
 * are the herd's, its brain the killer's. */
static void test_herd_killers_kin(void)
{
    Sim sim;
    HerdScene h = herd_scene(&sim, 13);
    int herd[GRUDGE_HERD_MAX];
    Creature *m = &sim.pool.items[h.mate1];
    for (int g = GENE_TRAITS; g < GENOME_LEN; g++) {
        m->genome.g[g] = 0.9f;
    }
    pool_forget_kinship(&sim.pool);
    CHECK(genome_kinship(&m->genome, &sim.pool.items[h.killer].genome) >= sim.set.family_peace);
    CHECK(grudge_herd_round(&sim.world, &sim.pool, h.holder, &sim.set, herd) == 0);
    sim_free(&sim);
}

/* They all go at it, and close enough it is driven off: no goal, no fight, no
 * health lost, nobody hunted or struck for 30 ticks, and left alone for 60. */
static void test_driven_off(void)
{
    Sim sim;
    HerdScene h = herd_scene(&sim, 13);
    Pool *p = &sim.pool;
    Creature *k = &p->items[h.killer];
    p->now = 1000;
    fight_join(p, h.killer, h.mate1);
    k->aim = (Aim){.kind = AIM_QUARRY, .quarry_id = p->items[h.mate1].id,
                   .quarry_slot = h.mate1};
    float health = k->health, mate_health = p->items[h.mate1].health;
    go_on(&sim, h.holder, ACT_REST);
    CHECK(charging(&sim, h.holder, h.killer) && charging(&sim, h.mate1, h.killer) &&
          charging(&sim, h.mate2, h.killer));
    CHECK(p->grudge_herds == 1 && k->driven == DRIVEN_NOT); /* 3 cells off */
    /* A charging animal strikes nobody it goes at. */
    sim.world.occupant[world_idx(&sim.world, 13, 10)] = -1;
    sim.world.occupant[world_idx(&sim.world, 11, 10)] = h.killer;
    k->x = 11;
    CHECK(creature_attack_target(&sim.world, p, h.holder, &sim.set) == -1);
    go_on(&sim, h.holder, ACT_REST);
    CHECK(k->driven == DRIVEN_NOW && k->driven_at == 1000 && p->grudge_driven_off == 1);
    CHECK(k->aim.kind == AIM_NONE && k->fight_slot == -1);
    CHECK(p->items[h.mate1].fight_slot == -1);
    CHECK(k->health == health && p->items[h.mate1].health == mate_health);
    CHECK(k->danger == 1.0f && k->danger_x == 10 && k->danger_y == 10);
    k->heading = HEADING_WEST; /* the holder right ahead of it */
    CHECK(creature_attack_target(&sim.world, p, h.killer, &sim.set) == -1);
    CHECK(p->items[h.holder].aim.kind == AIM_NONE && p->items[h.holder].grudge.tried == 1);
    go_on(&sim, h.mate1, ACT_REST);
    CHECK(p->items[h.mate1].aim.kind == AIM_NONE);
    /* It takes no quarry while driven, and does again after. */
    Senses sees = {0};
    sees.quarry = h.mate2 + 1;
    p->items[h.mate2].x = 20; /* far enough to be worth a chase */
    Action hunt = {.kind = ACT_MOVE, .hold = 1};
    hunt.want[AIM_QUARRY - 1] = 1.0f;
    grudge_driven_fade(k, 1029, &sim.set);
    goal_update(&sim.world, p, h.killer, &sees, &hunt, &sim.set);
    CHECK(k->driven == DRIVEN_NOW && k->aim.kind == AIM_NONE);
    grudge_driven_fade(k, 1030, &sim.set);
    CHECK(k->driven == DRIVEN_RESTING);
    CHECK(creature_attack_target(&sim.world, p, h.killer, &sim.set) == h.holder);
    k->danger = 0.0f;
    goal_update(&sim.world, p, h.killer, &sees, &hunt, &sim.set);
    CHECK(k->aim.kind == AIM_QUARRY);
    grudge_driven_fade(k, 1059, &sim.set);
    CHECK(k->driven == DRIVEN_RESTING);
    grudge_driven_fade(k, 1060, &sim.set);
    CHECK(k->driven == DRIVEN_NOT);
    sim_free(&sim);
}

/* A holder rests between tries, and one hurt below half its health turns back. */
static void test_herd_rests(void)
{
    Sim sim;
    HerdScene h = herd_scene(&sim, 15);
    Pool *p = &sim.pool;
    Creature *c = &p->items[h.holder];
    p->now = 1000;
    c->grudge.tried = 1;
    c->grudge.tried_at = 941;
    go_on(&sim, h.holder, ACT_REST);
    CHECK(c->aim.kind == AIM_NONE);
    c->grudge.tried_at = 940;
    go_on(&sim, h.holder, ACT_REST);
    CHECK(charging(&sim, h.holder, h.killer));
    CHECK(grudge_bold(c, &sim.set) && creature_unaware(c) == 0.0f);
    c->health = 0.4f * creature_max_health(c, &sim.set);
    CHECK(!grudge_bold(c, &sim.set));
    go_on(&sim, h.holder, ACT_REST);
    CHECK(c->aim.kind == AIM_NONE && c->aim.grudge == CHARGE_NONE);
    CHECK(c->grudge.tried_at == 1000);
    sim_free(&sim);
}

/* Going at the killer, it does not fear the sight of it. */
static void test_no_fear_of_the_killer(void)
{
    Sim sim;
    HerdScene h = herd_scene(&sim, 13);
    Pool *p = &sim.pool;
    Creature *c = &p->items[h.holder];
    p->light = 1.0f;
    c->genome.g[GENE_SIGHT] = 1.0f;
    Senses in;
    creature_sense(&sim.world, p, h.holder, &sim.set, &in);
    CHECK(in.v[SENSE_FEAR] > 0.0f);
    go_on(&sim, h.holder, ACT_REST);
    creature_sense(&sim.world, p, h.holder, &sim.set, &in);
    CHECK(in.v[SENSE_FEAR] == 0.0f && in.v[SENSE_GOAL_AHEAD] > 0.0f);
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
    test_herd_counts();
    test_herd_killers_kin();
    test_driven_off();
    test_herd_rests();
    test_no_fear_of_the_killer();
    TEST_SUMMARY();
}
