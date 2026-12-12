#include "test.h"

#include <math.h> /* NAN */

#include "actions.h"
#include "genome.h"
#include "save.h"
#include "settings.h"
#include "sim.h"

#define SAVE_FILE "build/test_actions.save"

static void run_to(Sim *s, uint64_t tick)
{
    while (s->tick < tick) {
        sim_step(s);
    }
}

/* No creature has this id: ids count up from 0, and no test world gets near. */
#define NOBODY 0xFFFFFFFFu

/* The id of some living creature, or NOBODY when none lives. */
static uint32_t some_living(const Sim *s)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            return s->pool.items[i].id;
        }
    }
    return NOBODY;
}

static PlayerAction trait(uint64_t tick, uint32_t id, int gene, float value)
{
    return (PlayerAction){.tick = tick, .kind = ACTION_TRAIT,
                          .gene = (uint8_t)gene, .creature = id,
                          .value = value};
}

static void test_add_keeps_order(void)
{
    ActionLog log = {0};
    CHECK(actions_add(&log, trait(9, 1, GENE_SIZE, 0.5f)));
    CHECK(!actions_add(&log, trait(5, 1, GENE_SIZE, 0.5f)));
    CHECK(actions_add(&log, trait(9, 2, GENE_SIZE, 0.5f))); /* same tick is fine */
    /* Past the first 16 entries, so the log has to grow at least once. */
    for (int i = 0; i < 40; i++) {
        CHECK(actions_add(&log, trait(10 + (uint64_t)i, 1, GENE_SIZE, 0.1f)));
    }
    CHECK(log.count == 42);
    actions_seek(&log, 12);
    CHECK(log.items[log.next].tick == 12);
    actions_free(&log);
    CHECK(log.items == NULL && log.count == 0);
}

/* A live action and the same action pre-filled in the log of a fresh run give
 * the same world: the heart of replaying. */
static void test_replay_same_checksum(void)
{
    Settings set = settings_default();
    Sim live, replay;
    CHECK(sim_init(&live, &set, 7, 64, 32));
    CHECK(sim_init(&replay, &set, 7, 64, 32));
    run_to(&live, 100);
    uint32_t id = some_living(&live);
    CHECK(id != NOBODY);
    PlayerAction a = trait(live.tick, id, GENE_SIZE, 1.0f);
    CHECK(actions_add(&live.actions, a));
    CHECK(actions_add(&replay.actions, a));
    run_to(&live, 400);
    run_to(&replay, 400);
    CHECK(sim_checksum(&live) == sim_checksum(&replay));
    CHECK(sim_story_checksum(&live) == sim_story_checksum(&replay));

    /* And the action did something: a run without it differs. */
    Sim plain;
    CHECK(sim_init(&plain, &set, 7, 64, 32));
    run_to(&plain, 400);
    CHECK(sim_checksum(&plain) != sim_checksum(&live));
    sim_free(&live);
    sim_free(&replay);
    sim_free(&plain);
}

/* An action for a creature no one is (already dead, or never born) does
 * nothing, and the log entry stays for a replay to meet. */
static void test_dead_target_is_noop(void)
{
    Settings set = settings_default();
    Sim with, without;
    CHECK(sim_init(&with, &set, 7, 64, 32));
    CHECK(sim_init(&without, &set, 7, 64, 32));
    CHECK(actions_add(&with.actions, trait(50, NOBODY, GENE_SIZE, 1.0f)));
    run_to(&with, 200);
    run_to(&without, 200);
    CHECK(sim_checksum(&with) == sim_checksum(&without));
    CHECK(with.actions.count == 1 && with.actions.next == 1);
    sim_free(&with);
    sim_free(&without);
}

/* A save with an action still to come keeps it, and the loaded world applies
 * it on the same tick. */
static void test_save_keeps_log(void)
{
    Settings set = settings_default();
    Sim a;
    CHECK(sim_init(&a, &set, 7, 64, 32));
    run_to(&a, 50);
    uint32_t id = some_living(&a);
    CHECK(actions_add(&a.actions, trait(20, id, GENE_ARMOUR, 0.9f))); /* past */
    CHECK(actions_add(&a.actions, trait(60, id, GENE_ARMOUR, 1.0f)));
    a.actions.next = 1; /* the first already happened, as if made then */
    char err[256];
    CHECK(save_write(&a, SAVE_FILE, err, sizeof(err)));
    Sim b;
    CHECK(save_read(&b, SAVE_FILE, err, sizeof(err)));
    CHECK(b.actions.count == 2 && b.actions.next == 1);
    CHECK(b.actions.items[1].creature == id);
    CHECK(b.actions.items[1].value == 1.0f);
    run_to(&a, 80); /* the line still lives (rules 15: the gift comes at 60) */
    run_to(&b, 80);
    CHECK(sim_checksum(&a) == sim_checksum(&b));
    /* The gift's line (Creature.gifts) is saved too, for the carriers count:
     * saved now, loaded, the same. */
    CHECK(actions_carriers(&a, GENE_ARMOUR, 1.0f) > 0);
    CHECK(save_write(&a, SAVE_FILE, err, sizeof(err)));
    Sim c;
    CHECK(save_read(&c, SAVE_FILE, err, sizeof(err)));
    CHECK(actions_carriers(&c, GENE_ARMOUR, 1.0f) ==
          actions_carriers(&a, GENE_ARMOUR, 1.0f));
    for (int i = 0; i < a.pool.capacity; i++) {
        CHECK(a.pool.items[i].gifts == c.pool.items[i].gifts ||
              !a.pool.items[i].alive);
    }
    sim_free(&c);
    sim_free(&a);
    sim_free(&b);
    remove(SAVE_FILE);
}

/* Following (rules 15): recorded in the follows log, not among the gifts;
 * applied at the next tick; the followed creature pays less upkeep than the
 * same creature unfollowed in a copy of the world; a save keeps both whom and
 * the log; letting go of the dead records nothing. */
static void test_follow(void)
{
    Settings set = settings_default();
    Sim a;
    CHECK(sim_init(&a, &set, 7, 64, 32));
    run_to(&a, 50);
    uint32_t id = some_living(&a);
    CHECK(id != NOBODY);
    char err[256];
    Sim alone;
    CHECK(sim_copy(&alone, &a, err, sizeof(err)));
    CHECK(a.pool.followed == NOBODY_FOLLOWED);
    CHECK(actions_follow(&a, id));
    CHECK(!actions_follow(&a, id)); /* asked already: nothing new */
    CHECK(a.actions.count == 0 && a.follows.count == 1);
    CHECK(a.pool.followed == NOBODY_FOLLOWED); /* not before its tick */
    sim_step(&a);
    sim_step(&alone);
    CHECK(a.pool.followed == id);
    /* One tick in, the two worlds differ only by the help: the followed
     * creature has kept more energy (unless it ate or was hit, which the same
     * world does alike in both copies on the first tick). */
    const Creature *helped = NULL, *plain = NULL;
    for (int i = 0; i < a.pool.capacity; i++) {
        if (a.pool.items[i].alive && a.pool.items[i].id == id) {
            helped = &a.pool.items[i];
            plain = &alone.pool.items[i];
        }
    }
    CHECK(helped != NULL && plain->alive && plain->id == id);
    CHECK(helped->energy > plain->energy);
    CHECK(save_write(&a, SAVE_FILE, err, sizeof(err)));
    Sim b;
    CHECK(save_read(&b, SAVE_FILE, err, sizeof(err)));
    CHECK(b.pool.followed == id && b.follows.count == 1 && b.follows.next == 1);
    CHECK(sim_checksum(&a) == sim_checksum(&b));
    /* With the help off, following changes nothing but whom. */
    Settings off = settings_default();
    off.follow_help = 0.0f;
    Sim c, d;
    CHECK(sim_init(&c, &off, 7, 64, 32));
    CHECK(sim_init(&d, &off, 7, 64, 32));
    run_to(&c, 50);
    run_to(&d, 50);
    CHECK(actions_follow(&c, id));
    run_to(&c, 120);
    run_to(&d, 120);
    CHECK(c.pool.followed == id); /* followed, and still the same world */
    CHECK(sim_checksum(&c) == sim_checksum(&d));
    sim_free(&a);
    sim_free(&alone);
    sim_free(&b);
    sim_free(&c);
    sim_free(&d);
    remove(SAVE_FILE);
}

/* A new seed (the r key) starts with an empty log. */
static void test_reseed_clears(void)
{
    Settings set = settings_default();
    Sim a;
    CHECK(sim_init(&a, &set, 7, 64, 32));
    CHECK(actions_add(&a.actions, trait(5, 1, GENE_SIZE, 1.0f)));
    CHECK(sim_reseed(&a, 8));
    CHECK(a.actions.count == 0 && a.actions.next == 0);
    sim_free(&a);
}

/* Giving a trait changes that one gene and nothing else of the genome. */
static void test_trait_changes_only_that_gene(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 9, 64, 32));
    uint32_t id = some_living(&s);
    int idx = -1;
    for (int i = 0; i < s.pool.capacity; i++) {
        if (s.pool.items[i].alive && s.pool.items[i].id == id) {
            idx = i;
        }
    }
    CHECK(idx >= 0);
    Genome before = s.pool.items[idx].genome;
    CHECK(actions_give_trait(&s, id, GENE_ARMOUR, 1.0f));
    /* Applied at the start of the tick, before the creature can die. */
    actions_apply_due(&s);
    const Genome *after = &s.pool.items[idx].genome;
    int differ = 0;
    for (int i = 0; i < GENOME_LEN; i++) {
        differ += after->g[i] != before.g[i];
    }
    CHECK(differ == (before.g[GENE_ARMOUR] != 1.0f));
    CHECK(after->g[GENE_ARMOUR] == 1.0f);
    CHECK(s.pool.items[idx].health <=
          creature_max_health(&s.pool.items[idx], &s.set));
    sim_free(&s);
}

/* Brain genes, values outside 0..1, NaN and the dead are refused, and nothing
 * goes into the log for them. */
static void test_trait_refusals(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 9, 64, 32));
    uint32_t id = some_living(&s);
    CHECK(!actions_give_trait(&s, id, GENE_SURE, 0.5f));
    CHECK(!actions_give_trait(&s, id, GENE_TRAITS, 0.5f)); /* a weight */
    CHECK(!actions_give_trait(&s, id, GENE_SIZE, 1.5f));
    CHECK(!actions_give_trait(&s, id, GENE_SIZE, -0.1f));
    CHECK(!actions_give_trait(&s, id, GENE_SIZE, NAN)); /* math.h's NaN */
    CHECK(!actions_give_trait(&s, NOBODY, GENE_SIZE, 0.5f));
    CHECK(s.actions.count == 0);
    for (int i = 0; i < ACTIONS_GIVABLE_COUNT; i++) {
        CHECK(actions_give_trait(&s, id, ACTIONS_GIVABLE[i], 0.5f));
    }
    CHECK(s.actions.count == ACTIONS_GIVABLE_COUNT);
    sim_free(&s);
}

/* A given trait is inherited: every creature gets it, mutation is off and no
 * new founders are dropped in, so every child born afterwards must carry the
 * exact value, from both parents. */
static void test_trait_inherited(void)
{
    Settings set = settings_default();
    set.mutation_rate = 0.0f;
    set.min_creatures = 0; /* no restocking with random genomes */
    Sim s;
    CHECK(sim_init(&s, &set, 9, 96, 48));
    for (int i = 0; i < s.pool.capacity; i++) {
        if (s.pool.items[i].alive) {
            CHECK(actions_give_trait(&s, s.pool.items[i].id, GENE_LEGS, 0.8125f));
        }
    }
    uint32_t first_child = s.pool.next_id; /* ids after this are born later */
    run_to(&s, (uint64_t)(2 * set.ticks_per_year));
    int born = 0, carry = 0;
    for (int i = 0; i < s.pool.capacity; i++) {
        const Creature *c = &s.pool.items[i];
        if (c->alive && c->id >= first_child) {
            born++;
            carry += c->genome.g[GENE_LEGS] == 0.8125f;
        }
    }
    CHECK(born > 0);
    CHECK(carry == born);
    sim_free(&s);
}

/* A gift marks the line of the creature given it: its children inherit the
 * mark, and the carriers counted are that line still carrying the value. A
 * creature with the same gene by nature is not one of them. */
static void test_gift_line_counted(void)
{
    Settings set = settings_default();
    set.mutation_rate = 0.0f;
    set.min_creatures = 0;
    Sim s;
    CHECK(sim_init(&s, &set, 9, 96, 48));
    int given = 0, outsider = -1;
    for (int i = 0; i < s.pool.capacity; i++) {
        if (!s.pool.items[i].alive) {
            continue;
        }
        /* 24 founders: with 8 the line could die out in two years by chance,
         * which happened once the fights changed (rules 14, 2026-12-04), and
         * with 16 once the herd came (rules 16, 2026-12-11);
         * the test is about inheriting the mark, not about surviving. */
        if (given < 24) {
            CHECK(actions_give_trait(&s, s.pool.items[i].id, GENE_LEGS, 0.8125f));
            given++;
        } else if (outsider < 0) {
            outsider = i;
        }
    }
    CHECK(outsider >= 0);
    CHECK(actions_carriers(&s, GENE_LEGS, 0.8125f) == 0); /* not applied yet */
    sim_step(&s);
    CHECK(actions_carriers(&s, GENE_LEGS, 0.8125f) == given);
    /* The same value by nature, not by the gift: not counted. */
    s.pool.items[outsider].genome.g[GENE_LEGS] = 0.8125f;
    CHECK(s.pool.items[outsider].gifts == 0);
    CHECK(actions_carriers(&s, GENE_LEGS, 0.8125f) == given);
    uint32_t first_child = s.pool.next_id;
    run_to(&s, (uint64_t)(2 * set.ticks_per_year));
    uint64_t mask = actions_gift_mask(&s, GENE_LEGS, 0.8125f, NULL);
    CHECK(mask == (UINT64_C(1) << given) - 1u);
    int line = 0, line_children = 0;
    for (int i = 0; i < s.pool.capacity; i++) {
        const Creature *c = &s.pool.items[i];
        if (c->alive && (c->gifts & mask) != 0 &&
            fabsf(c->genome.g[GENE_LEGS] - 0.8125f) < ACTIONS_CARRIER_TOLERANCE) {
            line++;
            line_children += c->id >= first_child;
        }
    }
    CHECK(line_children > 0);
    CHECK(actions_carriers(&s, GENE_LEGS, 0.8125f) == line);
    /* Never given in this world: nobody, whatever their genes. */
    CHECK(actions_carriers(&s, GENE_LEGS, 0.5f) == 0);
    sim_free(&s);
}

int main(void)
{
    test_follow();
    test_add_keeps_order();
    test_replay_same_checksum();
    test_dead_target_is_noop();
    test_save_keeps_log();
    test_reseed_clears();
    test_trait_changes_only_that_gene();
    test_trait_refusals();
    test_trait_inherited();
    test_gift_line_counted();
    TEST_SUMMARY();
}
