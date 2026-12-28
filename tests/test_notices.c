#include "test.h"

#include <string.h> /* strstr */

#include "actions.h"
#include "genome.h"
#include "creature.h" /* creature_size */
#include "grudge.h"
#include "notices.h"
#include "settings.h"
#include "sim.h"

/* notices_check only looks when a new sample has been taken. The tests move
 * the sample's tick by hand, so they can change the world between checks
 * without stepping it. */
static void next_sample(Sim *s)
{
    s->tick += (uint64_t)s->set.stats_every;
    s->stats.tick = s->tick;
}

static int first_living(const Sim *s)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            return i;
        }
    }
    return -1;
}

/* Puts every living creature's watched genes at 0.2, so no body stands out
 * until a test makes one. */
static void plain_bodies(Sim *s)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        Creature *c = &s->pool.items[i];
        for (int k = 0; k < NOTICE_GENES; k++) {
            c->genome.g[NOTICE_GENE_LIST[k]] = 0.2f;
        }
    }
}

/* Renames the first size living creatures into one family, the first one's;
 * returns that creature's slot. */
static int make_family(Sim *s, int size)
{
    int first = -1, members = 0;
    for (int i = 0; i < s->pool.capacity && members < size; i++) {
        Creature *c = &s->pool.items[i];
        if (c->alive) {
            first = first < 0 ? i : first;
            c->lineage = s->pool.items[first].lineage;
            members++;
        }
    }
    return members == size ? first : -1;
}

static bool newest_has(const Notices *n, const char *text)
{
    const Notice *x = notices_newest(n);
    return x != NULL && strstr(notice_text(x), text) != NULL;
}

/* What is already in the world at the first check is not news. */
static void test_first_check_is_quiet(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    CHECK(n.total == 0);
    sim_free(&s);
}

/* A body unlike its family is told once, not again at the next sample, and
 * again only after no such body has lived for a year. */
static void test_unlike_body_once(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    plain_bodies(&s);
    int slot = make_family(&s, 12);
    CHECK(slot >= 0);
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    Creature *c = &s.pool.items[slot];
    c->genome.g[GENE_ARMOUR] = 0.95f; /* the family's average: about 0.26 */
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    CHECK(newest_has(&n, "armour"));
    CHECK(notices_newest(&n)->what == NOTICE_OTHER);
    CHECK(notices_newest(&n)->creature == c->id);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1); /* the same body, still there: not news */
    /* Gone for less than a year, back: still not news. */
    c->genome.g[GENE_ARMOUR] = 0.2f;
    next_sample(&s);
    notices_check(&n, &s);
    c->genome.g[GENE_ARMOUR] = 0.95f;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    /* Gone for a whole year, back: news again. */
    c->genome.g[GENE_ARMOUR] = 0.2f;
    next_sample(&s);
    notices_check(&n, &s); /* the last one went at this check */
    s.tick += (uint64_t)set.ticks_per_year;
    s.stats.tick = s.tick;
    notices_check(&n, &s);
    c->genome.g[GENE_ARMOUR] = 0.95f;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 2);
    sim_free(&s);
}

/* A small family has no average worth comparing with. */
static void test_small_family_is_quiet(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    plain_bodies(&s);
    int slot = make_family(&s, NOTICE_LIKE_FAMILY - 1);
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    s.pool.items[slot].genome.g[GENE_ARMOUR] = 1.0f;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 0);
    sim_free(&s);
}

/* Many unlike bodies at once is a family splitting, not news. */
static void test_many_unlike_is_quiet(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    plain_bodies(&s);
    CHECK(make_family(&s, 20) >= 0);
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    int made = 0;
    for (int i = 0; i < s.pool.capacity && made <= NOTICE_RARE; i++) {
        if (s.pool.items[i].alive) {
            s.pool.items[i].genome.g[GENE_SIZE] = 1.0f; /* average 0.36 */
            made++;
        }
    }
    CHECK(made == NOTICE_RARE + 1);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 0);
    sim_free(&s);
}

/* The slot of the largest living body: a giant no other body beats, so the
 * record notice stays quiet until the test grows one. */
static int largest_living(const Sim *s)
{
    int best = -1;
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive &&
            (best < 0 || creature_size(&s->pool.items[i], &s->set) >
                             creature_size(&s->pool.items[best], &s->set))) {
            best = i;
        }
    }
    return best;
}

/* Makes every living creature grown (creature_grown), so the records may
 * name any of them. */
static void all_grown(Sim *s)
{
    for (int i = 0; i < s->pool.capacity; i++) {
        s->pool.items[i].age = CREATURE_GROWN_AGE;
    }
}

static void test_giant_once(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    all_grown(&s);
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    int slot = largest_living(&s);
    s.chronicle.giants++;
    s.chronicle.newest_giant = s.pool.items[slot].id;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    CHECK(newest_has(&n, "first giant"));
    CHECK(notices_newest(&n)->creature == s.pool.items[slot].id);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    /* A second giant no larger than the record: not news. */
    int other = first_living(&s) == slot ? slot + 1 : first_living(&s);
    while (!s.pool.items[other].alive) {
        other++;
    }
    s.chronicle.giants++;
    s.chronicle.newest_giant = s.pool.items[other].id;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    /* A body far larger than the record: news, once. */
    s.pool.items[other].grown += 50.0f;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 2);
    CHECK(newest_has(&n, "largest yet"));
    CHECK(notices_newest(&n)->creature == s.pool.items[other].id);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 2);
    sim_free(&s);
}

/* A young body far past the record is not the largest yet until it is grown;
 * then the notice comes once, not at every sample after (the owner's request,
 * 2026-12-22). */
static void test_record_waits_until_grown(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    all_grown(&s);
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    int slot = largest_living(&s);
    s.chronicle.giants++;
    s.chronicle.newest_giant = s.pool.items[slot].id;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1 && newest_has(&n, "first giant"));
    int calf = first_living(&s) == slot ? slot + 1 : first_living(&s);
    while (!s.pool.items[calf].alive) {
        calf++;
    }
    s.pool.items[calf].age = 0;
    s.pool.items[calf].grown += 50.0f;
    for (int k = 0; k < 3; k++) {
        next_sample(&s);
        notices_check(&n, &s);
    }
    CHECK(n.total == 1); /* young: no record */
    s.pool.items[calf].age = CREATURE_GROWN_AGE;
    for (int k = 0; k < 3; k++) {
        next_sample(&s);
        notices_check(&n, &s);
    }
    CHECK(n.total == 2);
    CHECK(newest_has(&n, "largest yet"));
    CHECK(notices_newest(&n)->creature == s.pool.items[calf].id);
    sim_free(&s);
}

static void test_tactic_once(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    s.tactics.seen |= (uint16_t)(1u << TACTIC_HUDDLE);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    CHECK(newest_has(&n, tactics_name(TACTIC_HUDDLE)));
    CHECK(notices_newest(&n)->what == NOTICE_TACTIC);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    sim_free(&s);
}

/* A family of NOTICE_FAMILY_MIN or more whose last member is gone. */
static void test_family_gone_once(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    plain_bodies(&s); /* random bodies in one family would stand out */
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    int slot = make_family(&s, NOTICE_FAMILY_MIN);
    CHECK(slot >= 0);
    uint32_t family = s.pool.items[slot].lineage;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 0); /* growing big is not news */
    /* Now none of them carries the name. */
    for (int i = 0; i < s.pool.capacity; i++) {
        if (s.pool.items[i].lineage == family) {
            s.pool.items[i].lineage = family + 100000;
        }
    }
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    CHECK(newest_has(&n, "family is gone"));
    CHECK(notices_newest(&n)->creature == NOTICE_NOBODY);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    sim_free(&s);
}

/* A given trait past NOTICE_GIFT_SPREAD carriers is told once; so is its end. */
static void test_given_trait_spread_and_gone(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    plain_bodies(&s);
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    int slot = first_living(&s);
    CHECK(actions_give_trait(&s, s.pool.items[slot].id, GENE_SWIM, 0.8f));
    sim_step(&s); /* applies it */
    /* A sea founder may have eaten fish in that step: not this test's news. */
    for (int i = 0; i < s.pool.capacity; i++) {
        s.pool.items[i].fish_fed = 0;
    }
    /* Pretend it spread: eleven more carry it, of its line (the gift is the
     * log's first entry, so its bit is bit 0), as children would. */
    int carrying = 0;
    for (int i = 0; i < s.pool.capacity && carrying < NOTICE_GIFT_SPREAD + 1; i++) {
        if (s.pool.items[i].alive) {
            s.pool.items[i].genome.g[GENE_SWIM] = 0.8f;
            s.pool.items[i].gifts |= 1u;
            carrying++;
        }
    }
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    CHECK(newest_has(&n, "swimming"));
    CHECK(notices_newest(&n)->what == NOTICE_SPREAD);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 1);
    for (int i = 0; i < s.pool.capacity; i++) {
        s.pool.items[i].genome.g[GENE_SWIM] = 0.2f;
    }
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 2);
    CHECK(newest_has(&n, "died out"));
    CHECK(notices_newest(&n)->what == NOTICE_OTHER);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 2);
    sim_free(&s);
}

/* Checking reads the world and changes nothing in it. */
static void test_checking_changes_nothing(void)
{
    Settings set = settings_default();
    Sim a, b;
    CHECK(sim_init(&a, &set, 4, 64, 32));
    CHECK(sim_init(&b, &set, 4, 64, 32));
    Notices n;
    notices_reset(&n);
    for (int t = 0; t < set.ticks_per_year; t++) {
        sim_step(&a);
        notices_check(&n, &a);
        sim_step(&b);
    }
    CHECK(sim_checksum(&a) == sim_checksum(&b));
    CHECK(sim_story_checksum(&a) == sim_story_checksum(&b));
    sim_free(&a);
    sim_free(&b);
}

/* The ring keeps the newest NOTICES_KEPT; notices_get counts back from the
 * newest. */
static void test_ring_keeps_newest(void)
{
    Notices n;
    notices_reset(&n);
    for (int i = 0; i < NOTICES_KEPT + 5; i++) {
        notices_add(&n, (uint64_t)i, (uint32_t)i, "x");
    }
    CHECK(n.total == NOTICES_KEPT + 5);
    CHECK(notices_get(&n, 0)->tick == NOTICES_KEPT + 4);
    CHECK(notices_get(&n, NOTICES_KEPT - 1)->tick == 5);
    CHECK(notices_get(&n, NOTICES_KEPT) == NULL);
}

/* ---- hunts (the livelier hunting design, 5.3) ---- */

/* Writes a hunt into the pool's ring as the rules would, at the sim's tick. */
static void fake_hunt(Sim *s, uint8_t kind, uint32_t hunter, uint32_t prey)
{
    s->pool.hunts[s->pool.hunts_total % HUNTS_KEPT] =
        (HuntNote){.tick = (uint32_t)s->tick, .hunter = hunter, .prey = prey,
                   .kind = kind, .prey_habitat = HABITAT_LAND};
    s->pool.hunts_total++;
}

/* A started Notices on a fresh world, the hunt clock past the start. */
static void started(Sim *s, Notices *n)
{
    Settings set = settings_default();
    CHECK(sim_init(s, &set, 3, 48, 32));
    plain_bodies(s);
    notices_reset(n);
    notices_check(n, s);
    next_sample(s);
}

static void test_hunt_notice_dive(void)
{
    Sim s;
    Notices n;
    started(&s, &n);
    uint32_t id = s.pool.items[first_living(&s)].id;
    fake_hunt(&s, HUNT_DIVE, id, id + 1);
    notices_check(&n, &s);
    CHECK(newest_has(&n, "flyer took a"));
    CHECK(newest_has(&n, "walker from the air"));
    CHECK(notices_newest(&n)->creature == id);
    sim_free(&s);
}

static void test_hunt_notice_sea(void)
{
    Sim s;
    Notices n;
    started(&s, &n);
    fake_hunt(&s, HUNT_SEA, 1, 2);
    notices_check(&n, &s);
    CHECK(newest_has(&n, "sea hunter caught a"));
    sim_free(&s);
}

/* Fifty dive kills at once: one notice; the next dive within the gap is not
 * told, and one after the gap is. The first sea kill still shows inside the
 * gap, being the first of its kind. */
static void test_hunt_notices_rate_limited(void)
{
    Sim s;
    Notices n;
    started(&s, &n);
    for (int k = 0; k < 50; k++) {
        fake_hunt(&s, HUNT_DIVE, 1, 2);
    }
    uint32_t before = n.total;
    notices_check(&n, &s);
    CHECK(n.total == before + 1);
    next_sample(&s);
    fake_hunt(&s, HUNT_DIVE, 1, 2);
    notices_check(&n, &s);
    CHECK(n.total == before + 1);
    next_sample(&s);
    fake_hunt(&s, HUNT_SEA, 1, 2);
    notices_check(&n, &s);
    CHECK(n.total == before + 2);
    s.tick += NOTICE_HUNT_GAP;
    next_sample(&s);
    fake_hunt(&s, HUNT_DIVE, 1, 2);
    notices_check(&n, &s);
    CHECK(n.total == before + 3);
    sim_free(&s);
}

/* A family's first fish meal is told once, and hunts already there at the
 * first check are not news. */
static void test_fish_family_notice_once(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 48, 32));
    plain_bodies(&s);
    fake_hunt(&s, HUNT_DIVE, 1, 2);
    Notices n;
    notices_reset(&n);
    notices_check(&n, &s);
    CHECK(n.total == 0);
    next_sample(&s);
    Creature *c = &s.pool.items[first_living(&s)];
    c->fish_fed = 1;
    notices_check(&n, &s);
    CHECK(newest_has(&n, "found the shoals"));
    uint32_t after = n.total;
    s.tick += NOTICE_HUNT_GAP;
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == after);
    sim_free(&s);
}

/* A parent avenged: the first is told, others at most one a year, one the
 * player follows or stars always, and never one from before the first check. */
static void test_avenged_notice(void)
{
    Sim s;
    Notices n;
    started(&s, &n);
    Pool *p = &s.pool;
#define FAKE_AVENGE(who, tick_) \
    (p->avenges[p->avenges_total++ % AVENGES_KEPT] = (AvengeNote){ \
         .tick = (tick_), .avenger = (who), .killer = 9, .parent = GRUDGE_FATHER})
    uint32_t before = n.total;
    FAKE_AVENGE(5, s.tick);
    notices_check(&n, &s);
    CHECK(n.total == before + 1 && newest_has(&n, "avenged its father, killed by"));
    CHECK(notices_newest(&n)->creature == 5);
    next_sample(&s);
    FAKE_AVENGE(6, s.tick);
    notices_check(&n, &s);
    CHECK(n.total == before + 1); /* too soon */
    next_sample(&s);
    p->followed = 7;
    n.starred[0] = 8;
    n.starred_count = 1;
    FAKE_AVENGE(7, s.tick);
    FAKE_AVENGE(8, s.tick);
    notices_check(&n, &s);
    CHECK(n.total == before + 3);
    s.tick += NOTICE_AVENGE_GAP;
    next_sample(&s);
    FAKE_AVENGE(6, s.tick);
    notices_check(&n, &s);
    CHECK(n.total == before + 4);
    notices_reset(&n);
    next_sample(&s);
    notices_check(&n, &s);
    CHECK(n.total == 0);
#undef FAKE_AVENGE
    sim_free(&s);
}

int main(void)
{
    test_hunt_notice_dive();
    test_hunt_notice_sea();
    test_hunt_notices_rate_limited();
    test_fish_family_notice_once();
    test_first_check_is_quiet();
    test_unlike_body_once();
    test_small_family_is_quiet();
    test_many_unlike_is_quiet();
    test_giant_once();
    test_record_waits_until_grown();
    test_tactic_once();
    test_family_gone_once();
    test_given_trait_spread_and_gone();
    test_checking_changes_nothing();
    test_ring_keeps_newest();
    test_avenged_notice();
    TEST_SUMMARY();
}
