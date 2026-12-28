/* The same-species plan's slice 4, "showing it": the pool's ring of births,
 * the life page's young by partner, the card's "no partner
 * of its kind nearby" and its steadiness, and the new-kind notice. */
#include "test.h"

#include <stdlib.h> /* abs, calloc, free */
#include <string.h> /* strstr, strcmp */

#include "chronicle.h" /* name_from_id */
#include "creature.h"
#include "kind.h"
#include "lifepage.h"
#include "notices.h"
#include "partners.h"
#include "settings.h"
#include "sim.h"

/* The ring finds a birth by its child's id, across its wrap, and forgets
 * the oldest. */
static void test_pool_birth_ring(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 64, 32));
    Pool *p = &s.pool;
    p->births_total = 0;
    CHECK(pool_birth(p, 7) == NULL);
    /* More births than the ring holds, ids 1000, 1003, 1006, ... */
    uint32_t total = BIRTHS_KEPT + 100;
    for (uint32_t k = 0; k < total; k++) {
        p->births[p->births_total % BIRTHS_KEPT] =
            (BirthNote){.child = 1000 + 3 * k, .parent_a = k, .parent_b = k + 1,
                        .how = PARTNER_SAME};
        p->births_total++;
    }
    CHECK(pool_birth(p, 1000) == NULL);        /* the oldest, gone */
    CHECK(pool_birth(p, 1000 + 3 * 99) == NULL);
    const BirthNote *b = pool_birth(p, 1000 + 3 * 100); /* the oldest kept */
    CHECK(b != NULL && b->parent_a == 100);
    b = pool_birth(p, 1000 + 3 * (total - 1)); /* the newest */
    CHECK(b != NULL && b->parent_a == total - 1);
    b = pool_birth(p, 1000 + 3 * (BIRTHS_KEPT + 3)); /* past the wrap */
    CHECK(b != NULL && b->parent_b == BIRTHS_KEPT + 4);
    CHECK(pool_birth(p, 1001) == NULL); /* never born */
    sim_free(&s);
}

static bool has_line(char lines[][LIFE_PAGE_LINE_BYTES], int n, const char *text)
{
    for (int k = 0; k < n; k++) {
        if (strstr(lines[k], text) != NULL) {
            return true;
        }
    }
    return false;
}

/* A child of the page's life born with partner, noted in the pool's ring. */
static void add_child(LifePage *p, Pool *pool, uint32_t child, uint32_t partner,
                      int how)
{
    p->events[p->n_events++] =
        (LifeEvent){.tick = 1, .kind = LIFE_CHILD, .other_id = child};
    p->events_noted++;
    p->tally.children++;
    if (how != PARTNER_UNKNOWN) {
        pool->births[pool->births_total % BIRTHS_KEPT] =
            (BirthNote){.child = child, .parent_a = partner, .parent_b = p->id,
                        .how = (uint8_t)how};
        pool->births_total++;
    }
}

static void test_page_groups_young_by_partner(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 64, 32));
    s.pool.births_total = 0;
    LifePage p = {.open = true, .id = 3, .known = true, .alive = true};
    p.tally.children = 1; /* one young before the events kept */
    add_child(&p, &s.pool, 10, 100, PARTNER_SAME);
    add_child(&p, &s.pool, 11, 200, PARTNER_FAMILY);
    add_child(&p, &s.pool, 12, 100, PARTNER_SAME);
    add_child(&p, &s.pool, 13, 0, PARTNER_UNKNOWN); /* older than the ring */
    life_page_partners(&p, &s);
    CHECK(p.n_partners == 2);
    CHECK(p.young_kept == 3);
    CHECK(p.partners[0].id == 100 && p.partners[0].young == 2 &&
          p.partners[0].how == PARTNER_SAME);
    CHECK(p.partners[1].id == 200 && p.partners[1].young == 1 &&
          p.partners[1].how == PARTNER_FAMILY);
    char lines[LIFE_PAGE_MAX_LINES][LIFE_PAGE_LINE_BYTES];
    int n = life_page_text(&p, 600, 100, lines, LIFE_PAGE_MAX_LINES);
    char a[16], b[16], want[64];
    name_from_id(100, a, sizeof(a));
    name_from_id(200, b, sizeof(b));
    CHECK(has_line(lines, n, "young by partner:"));
    snprintf(want, sizeof(want), "2 with %s, the same animal", a);
    CHECK(has_line(lines, n, want));
    snprintf(want, sizeof(want), "1 with %s, close family", b);
    CHECK(has_line(lines, n, want));
    /* 5 young in the tally, 3 with a partner kept. */
    CHECK(has_line(lines, n, "2 earlier young whose partner is not kept"));
    /* The ring emptied (a load): what was read stays. */
    s.pool.births_total = 0;
    life_page_partners(&p, &s);
    CHECK(p.n_partners == 2 && p.young_kept == 3);
    sim_free(&s);
}

static void test_page_many_partners_and_none(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 64, 32));
    s.pool.births_total = 0;
    LifePage p = {.open = true, .id = 3, .known = true, .alive = true};
    for (uint32_t k = 0; k < LIFE_PAGE_PARTNERS + 2; k++) {
        add_child(&p, &s.pool, 50 + k, 500 + k, PARTNER_OTHER);
    }
    life_page_partners(&p, &s);
    char lines[LIFE_PAGE_MAX_LINES][LIFE_PAGE_LINE_BYTES];
    int n = life_page_text(&p, 600, 100, lines, LIFE_PAGE_MAX_LINES);
    CHECK(has_line(lines, n, "another animal"));
    CHECK(has_line(lines, n, "2 with 2 other partners"));
    CHECK(!has_line(lines, n, "not kept"));
    CHECK(has_line(lines, n, "moved to new lands 0 times"));
    /* One partner past the named ones, and one move: the words follow. */
    p.n_events--;
    p.tally.moves = 1;
    life_page_partners(&p, &s);
    n = life_page_text(&p, 600, 100, lines, LIFE_PAGE_MAX_LINES);
    CHECK(has_line(lines, n, "1 with 1 other partner"));
    CHECK(!has_line(lines, n, "other partners"));
    CHECK(has_line(lines, n, "moved to new lands 1 time"));
    CHECK(!has_line(lines, n, "1 times"));
    /* No young: no part at all. */
    LifePage none = {.open = true, .id = 4, .known = true, .alive = true};
    n = life_page_text(&none, 600, 100, lines, LIFE_PAGE_MAX_LINES);
    CHECK(!has_line(lines, n, "young by partner"));
    sim_free(&s);
}

/* A world past the fade, with c grown, fed and seeing 6 cells, and the
 * nearest other animal within that as o; every other animal a newborn of
 * another family and body, so only o can count. Returns c's slot, o's in
 * *other. */
static int lonely_world(Sim *s, int *other)
{
    int c = -1, o = -1;
    for (int i = 0; i < s->pool.capacity && o < 0; i++) {
        if (!s->pool.items[i].alive) {
            continue;
        }
        for (int j = 0; j < s->pool.capacity; j++) {
            const Creature *a = &s->pool.items[i], *b = &s->pool.items[j];
            if (j == i || !b->alive || b->up > 0 || a->up > 0) {
                continue;
            }
            int dx = abs(wrapped_delta(a->x, b->x, s->world.w));
            int dy = abs(wrapped_delta(a->y, b->y, s->world.h));
            if (dx <= 6 && dy <= 6) {
                c = i;
                o = j;
                break;
            }
        }
    }
    for (int i = 0; i < s->pool.capacity; i++) {
        s->pool.items[i].age = 0;
    }
    s->tick = (uint64_t)(s->set.mate_kind_years * (float)s->set.ticks_per_year) + 1;
    Creature *me = &s->pool.items[c];
    me->age = (uint32_t)s->set.mate_age;
    me->genome.g[GENE_SIGHT] = 1.0f;
    me->energy = 2.0f * creature_mate_needs(me, &s->set);
    me->mate_wish = (uint16_t)s->set.mate_window;
    me->current.kind = ACT_MATE; /* awake, and mating */
    Creature *them = &s->pool.items[o];
    them->age = (uint32_t)s->set.mate_age;
    /* A stranger: the other end of every gene, so not kin, and most likely
     * another animal (the test checks which). */
    for (int g = 0; g < GENOME_LEN; g++) {
        them->genome.g[g] = 1.0f - me->genome.g[g];
    }
    *other = o;
    return c;
}

static void test_partners_near(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 64, 32));
    int o = -1;
    int c = lonely_world(&s, &o);
    CHECK(c >= 0 && o >= 0);
    Creature *me = &s.pool.items[c], *them = &s.pool.items[o];
    if (creature_kind(them) != creature_kind(me)) {
        CHECK(partners_near(&s, me) == PARTNERS_NONE);
    }
    /* The same genes and family: the same animal, and kin. */
    them->genome = me->genome;
    them->lineage = me->lineage;
    CHECK(partners_near(&s, me) == PARTNERS_NEAR);
    /* Close family drawn otherwise still counts: kin by the genome. */
    them->lineage = me->lineage + 1;
    while (creature_kind(them) == creature_kind(me)) {
        them->lineage += 1;
    }
    CHECK(partners_near(&s, me) == PARTNERS_NEAR);
    /* Too young a partner does not. */
    them->age = 0;
    CHECK(partners_near(&s, me) == PARTNERS_NONE);
    /* Not fed enough to mate: nothing to say about partners. */
    me->energy = 0.0f;
    CHECK(partners_near(&s, me) == PARTNERS_NOT_READY);
    /* While the rule fades in, or with it off, nothing is asked. */
    me->energy = 2.0f * creature_mate_needs(me, &s.set);
    uint64_t past = s.tick;
    s.tick = 0;
    CHECK(partners_near(&s, me) == PARTNERS_NOT_ASKED);
    s.tick = past;
    s.set.mate_same_kind = 0;
    CHECK(partners_near(&s, me) == PARTNERS_NOT_ASKED);
    sim_free(&s);
}

static void test_lonely_line_is_steady(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 64, 32));
    int o = -1;
    int c = lonely_world(&s, &o);
    Creature *me = &s.pool.items[c], *them = &s.pool.items[o];
    them->age = 0; /* nobody grown near: PARTNERS_NONE */
    CHECK(partners_near(&s, me) == PARTNERS_NONE);
    PartnersWatch w = {0};
    uint64_t t0 = s.tick;
    CHECK(!partners_lonely(&w, &s, me));
    s.tick = t0 + PARTNERS_STEADY - 1;
    CHECK(!partners_lonely(&w, &s, me));
    s.tick = t0 + PARTNERS_STEADY;
    CHECK(partners_lonely(&w, &s, me));
    CHECK(partners_lonely(&w, &s, me)); /* a second frame of the same tick */
    /* A partner grown and near: off at once, and on again only after a new
     * steady run. */
    them->age = (uint32_t)s.set.mate_age;
    them->genome = me->genome;
    s.tick++;
    CHECK(!partners_lonely(&w, &s, me));
    them->age = 0;
    s.tick++;
    CHECK(!partners_lonely(&w, &s, me));
    s.tick += PARTNERS_STEADY;
    CHECK(partners_lonely(&w, &s, me));
    /* A tick that went back (a load) starts again. */
    s.tick = t0;
    CHECK(!partners_lonely(&w, &s, me));
    sim_free(&s);
}

/* notices_check looks only at a new sample: the tick moved by hand. */
static void next_sample(Sim *s)
{
    s->tick += (uint64_t)s->set.stats_every;
    s->stats.tick = s->tick;
}

/* Three living animals of one new family and body: two parents, already
 * there at the second check, and a young born after it. */
static void test_new_kind_notice(bool rule_on)
{
    Settings set = settings_default();
    set.mate_same_kind = rule_on ? 1 : 0;
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    int slot[3], found = 0;
    for (int i = 0; i < s.pool.capacity && found < 3; i++) {
        if (s.pool.items[i].alive) {
            slot[found++] = i;
        }
    }
    CHECK(found == 3);
    Notices *n = calloc(1, sizeof(*n)); /* 36 KB: kept off the stack */
    notices_reset(n);
    notices_check(n, &s);
    CHECK(n->total == 0);
    /* The parents become a family never seen, so their kind in it is new. */
    Creature *a = &s.pool.items[slot[0]], *b = &s.pool.items[slot[1]];
    uint32_t family = 4000000u;
    a->lineage = b->lineage = family;
    b->genome = a->genome;
    next_sample(&s);
    uint32_t before = n->total;
    notices_check(n, &s);
    CHECK(n->total == before); /* a new kind, but no young yet */
    /* Their young, born since that check. */
    Creature *y = &s.pool.items[slot[2]];
    y->genome = a->genome;
    y->lineage = family;
    y->id = s.pool.next_id++;
    y->tally.flags = 0;
    y->tally.parents[0] = a->id;
    y->tally.parents[1] = b->id;
    next_sample(&s);
    before = n->total;
    notices_check(n, &s);
    if (rule_on) {
        CHECK(n->total == before + 1);
        char fam[16], want[NOTICE_TEXT];
        name_from_id(family, fam, sizeof(fam));
        snprintf(want, sizeof(want), "a new kind: %s of the %s family",
                 kind_first(creature_kind(y)), fam);
        CHECK(strstr(want, ": the first ") != NULL);
        CHECK(n->total > 0 && strncmp(notice_text(notices_newest(n)), want, strlen(want)) == 0);
        CHECK(notices_newest(n)->creature == y->id);
    } else {
        CHECK(n->total == before);
    }
    /* A second young of the same kind and family is not news again, even
     * after the gap. */
    y->id = s.pool.next_id++;
    s.tick += NOTICE_KIND_GAP;
    next_sample(&s);
    before = n->total;
    notices_check(n, &s);
    CHECK(n->total == before);
    free(n);
    sim_free(&s);
}

/* A kind already alive in a family at the first check is not new: its young
 * are no news. */
static void test_known_kind_is_quiet(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    int slot[3], found = 0;
    for (int i = 0; i < s.pool.capacity && found < 3; i++) {
        if (s.pool.items[i].alive) {
            slot[found++] = i;
        }
    }
    Creature *a = &s.pool.items[slot[0]], *b = &s.pool.items[slot[1]];
    a->lineage = b->lineage = 4000000u;
    b->genome = a->genome;
    Notices *n = calloc(1, sizeof(*n));
    notices_reset(n);
    notices_check(n, &s);
    Creature *y = &s.pool.items[slot[2]];
    y->genome = a->genome;
    y->lineage = a->lineage;
    y->id = s.pool.next_id++;
    y->tally.flags = 0;
    y->tally.parents[0] = a->id;
    y->tally.parents[1] = b->id;
    next_sample(&s);
    notices_check(n, &s);
    CHECK(n->total == 0);
    free(n);
    sim_free(&s);
}

/* Every birth goes into the ring with the child's two parents, as its
 * tally names them, and a relation; and the world is the same whether the
 * ring is read or not (it is neither saved nor hashed). */
static void test_births_noted(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 2, 64, 32));
    for (int t = 0; t < set.ticks_per_year && s.pool.births_total < 5; t++) {
        sim_step(&s);
    }
    CHECK(s.pool.births_total > 0);
    int checked = 0;
    for (int i = 0; i < s.pool.capacity; i++) {
        const Creature *c = &s.pool.items[i];
        if (!c->alive || (c->tally.flags & TALLY_FOUNDER)) {
            continue;
        }
        const BirthNote *b = pool_birth(&s.pool, c->id);
        CHECK(b != NULL);
        if (b != NULL) {
            CHECK(b->parent_a == c->tally.parents[0]);
            CHECK(b->parent_b == c->tally.parents[1]);
            CHECK(b->how >= PARTNER_SAME && b->how <= PARTNER_OTHER);
            checked++;
        }
    }
    CHECK(checked > 0);
    sim_free(&s);
}

int main(void)
{
    test_pool_birth_ring();
    test_page_groups_young_by_partner();
    test_page_many_partners_and_none();
    test_partners_near();
    test_lonely_line_is_steady();
    test_new_kind_notice(true);
    test_new_kind_notice(false);
    test_known_kind_is_quiet();
    test_births_noted();
    TEST_SUMMARY();
}
