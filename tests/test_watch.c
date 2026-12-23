#include "test.h"

#include "lifepage.h"
#include "watch.h"

static bool make_world(Sim *s)
{
    Settings set = settings_default();
    set.pool_capacity = 48;
    set.follow_help = 0.25f;
    if (!sim_alloc(s, &set, 16, 16)) {
        CHECK(false);
        return false;
    }
    for (int i = 0; i < 16 * 16; i++) {
        s->world.terrain[i] = TERRAIN_SOIL;
    }
    return true;
}

static int spawn(Sim *s, int cell, uint32_t lineage, uint32_t age,
                 uint32_t parent_a, uint32_t parent_b)
{
    int slot = pool_spawn(&s->pool, &s->world, cell % 16, cell / 16);
    CHECK(slot >= 0);
    if (slot >= 0) {
        Creature *c = &s->pool.items[slot];
        c->lineage = lineage;
        c->age = age;
        c->tally.parents[0] = parent_a;
        c->tally.parents[1] = parent_b;
    }
    return slot;
}

static WatchFavourite favourite(WatchFavouriteKind kind, uint32_t id,
                                uint32_t lineage)
{
    return (WatchFavourite){.key = {kind, id}, .last_lineage = lineage};
}

static bool same_action(PlayerAction a, PlayerAction b)
{
    return a.tick == b.tick && a.kind == b.kind && a.gene == b.gene &&
           a.weather == b.weather && a.creature == b.creature &&
           a.value == b.value;
}

static void test_child_and_favourite_resolution(void)
{
    Sim s;
    if (!make_world(&s)) {
        return;
    }
    int parent = spawn(&s, 0, 0, 120, 0, 0);
    int dead = spawn(&s, 1, 9, 90, 0, 0);
    int first = spawn(&s, 2, 7, 20, 0, 29);
    int oldest = spawn(&s, 3, 8, 40, 29, 0);
    int founder = spawn(&s, 4, 0, 105, 29, 0);
    int unrelated = spawn(&s, 5, 0, 100, 30, 31);
    int tied = spawn(&s, 6, 7, 20, 0, 0);
    if (parent < 0 || dead < 0 || first < 0 || oldest < 0 || founder < 0 ||
        unrelated < 0 || tied < 0) {
        sim_free(&s);
        return;
    }
    s.pool.items[parent].tally.flags = TALLY_FOUNDER;
    s.pool.items[founder].tally.flags = TALLY_FOUNDER;
    s.pool.items[oldest].genome.g[GENE_SWIM] = 1.0f;
    s.pool.items[oldest].genome.g[GENE_MEAT] = 1.0f;
    s.pool.items[dead].grown = 20.0f;
    uint32_t dead_id = s.pool.items[dead].id;
    CHECK(s.pool.items[parent].id == 0);
    CHECK(actions_follow(&s, 0));
    actions_apply_due(&s);
    CHECK(s.pool.followed == 0 && s.follows.next == 1);
    s.tick = 13;
    CHECK(actions_follow(&s, s.pool.items[oldest].id));

    chronicle_note(&s.chronicle, &s.pool.items[dead],
                   (LifeEvent){.tick = 13, .kind = LIFE_DIED, .value = DEATH_HUNGER});
    pool_kill(&s.pool, &s.world, dead, &s.set, DEATH_HUNGER);
    WatchChildPage children = watch_children(&s, 0, NULL, 2);
    CHECK(children.state == WATCH_LIVING && children.living_count == 3);
    CHECK(children.count == 2 && children.has_more);
    CHECK(children.children[0].id == s.pool.items[oldest].id);
    CHECK(children.children[1].id == s.pool.items[first].id);
    CHECK(watch_family(&s, 9).state == WATCH_EMPTY);
    CHECK(life_find_slot(&s, dead_id) == -1);

    int recycled = spawn(&s, 1, 7, 20, 30, 31);
    CHECK(recycled == dead && life_find_slot(&s, dead_id) == -1);
    if (recycled < 0) {
        sim_free(&s);
        return;
    }
    CHECK(watch_children(&s, 0, NULL, 4).living_count == 3);
    s.pool.items[recycled].tally.parents[0] = 0;
    WatchChildPage reordered = watch_children(&s, 0, NULL, 4);
    CHECK(reordered.count == 4);
    CHECK(reordered.children[1].id == s.pool.items[first].id);
    CHECK(reordered.children[2].id == s.pool.items[tied].id);
    CHECK(reordered.children[3].id == s.pool.items[recycled].id);
    s.pool.items[recycled].tally.parents[0] = 30;

    /* Family ordering by size, then stable ID even when a newer animal has
     * reused the lowest slot in the family. */
    s.pool.items[tied].grown = 1.0f;
    CHECK(watch_family(&s, 7).target_id == s.pool.items[tied].id);
    s.pool.items[tied].grown = 0.0f;
    s.pool.items[parent].grown = 1.0f;

    uint64_t checksum = sim_checksum(&s);
    uint64_t story_checksum = sim_story_checksum(&s);
    CHECK(s.follows.count == 2 && s.follows.next == 1);
    if (s.follows.count != 2) {
        sim_free(&s);
        return;
    }
    PlayerAction logged_first = s.follows.items[0], logged_second = s.follows.items[1];
    WatchChild after = children.children[1];
    children = watch_children(&s, 0, &after, 2);
    CHECK(children.living_count == 3 && children.count == 1 && !children.has_more);
    CHECK(children.children[0].id == s.pool.items[tied].id);
    CHECK(watch_children(&s, 88, NULL, 2).state == WATCH_EMPTY);

    /* One pass for many parents gives each the count watch_children gives,
     * the parent in both slots (tied) once, founders never. */
    uint32_t parents[3] = {0, 88, 29};
    int counts[3] = {-1, -1, -1};
    watch_children_counts(&s, parents, 3, counts);
    CHECK(counts[0] == 3 && counts[0] == watch_children(&s, 0, NULL, 0).living_count);
    CHECK(counts[1] == 0);
    CHECK(counts[2] == 2 && counts[2] == watch_children(&s, 29, NULL, 0).living_count);
    /* An ID asked twice (an animal and a family of the same number) gets
     * its count on both rows. */
    uint32_t twice[2] = {29, 29};
    watch_children_counts(&s, twice, 2, counts);
    CHECK(counts[0] == 2 && counts[1] == 2);
    watch_children_counts(NULL, parents, 3, counts);
    CHECK(counts[0] == 0 && counts[2] == 0);

    WatchFavourites list = {0};
    CHECK(watch_favourites_add(&list, favourite(WATCH_FAMILY, 7, 0)) ==
          WATCH_FAVOURITE_ADDED);
    CHECK(watch_favourites_add(&list, favourite(WATCH_ANIMAL, 0, 99)) ==
          WATCH_FAVOURITE_ADDED);
    CHECK(watch_favourites_add(&list, favourite(WATCH_FAMILY, 9, 0)) ==
          WATCH_FAVOURITE_ADDED);
    CHECK(watch_favourites_add(&list, favourite(WATCH_ANIMAL, dead_id, 99)) ==
          WATCH_FAVOURITE_ADDED);
    CHECK(watch_favourites_add(&list, favourite(WATCH_ANIMAL, 88, 42)) ==
          WATCH_FAVOURITE_ADDED);
    CHECK(watch_favourites_add(&list, favourite(WATCH_FAMILY, 0, 99)) ==
          WATCH_FAVOURITE_ADDED);
    WatchFavouriteResult rows[WATCH_FAVOURITE_MAX];
    watch_favourites_resolve(&s, list.entries, list.count, rows);
    CHECK(rows[0].state == WATCH_LIVING && rows[0].living_count == 3 &&
          rows[0].target_id == s.pool.items[first].id && rows[0].lineage == 7);
    CHECK(rows[1].state == WATCH_LIVING && rows[1].living_count == 1 &&
          rows[1].target_id == 0 && rows[1].lineage == 0);
    CHECK(rows[2].state == WATCH_EMPTY && rows[2].living_count == 0 &&
          rows[2].lineage == 9);
    CHECK(rows[3].state == WATCH_RETAINED_STORY && rows[3].living_count == 0 &&
          rows[3].target_id == dead_id && rows[3].lineage == 9);
    CHECK(rows[4].state == WATCH_UNAVAILABLE && rows[4].lineage == 42);
    CHECK(rows[5].state == WATCH_LIVING && rows[5].living_count == 3 &&
          rows[5].target_id == 0 && rows[5].lineage == 0);
    CHECK(watch_favourites_remove(&list, (WatchFavouriteKey){WATCH_ANIMAL, 0}));
    CHECK(watch_favourites_contains(&list, (WatchFavouriteKey){WATCH_FAMILY, 0}));

    CHECK(s.pool.followed == 0);
    CHECK(s.follows.count == 2 && s.follows.next == 1);
    CHECK(same_action(s.follows.items[0], logged_first));
    CHECK(same_action(s.follows.items[1], logged_second));
    CHECK(sim_checksum(&s) == checksum);
    CHECK(sim_story_checksum(&s) == story_checksum);
    sim_free(&s);
}

static void test_pages_without_chronicle(void)
{
    Sim s;
    if (!make_world(&s)) {
        return;
    }
    /* No living parent 99 and no chronicle. All ages tie, forcing ID order. */
    int n = WATCH_CHILD_PAGE_MAX + 3;
    for (int i = 0; i < n; i++) {
        spawn(&s, i, (uint32_t)i, 10, 99, 100);
    }
    NotableLife *lives = s.chronicle.lives;
    s.chronicle.lives = NULL;
    WatchChildPage page = watch_children(&s, 99, NULL, WATCH_CHILD_PAGE_MAX + 1);
    CHECK(page.state == WATCH_LIVING && page.living_count == n);
    CHECK(page.count == WATCH_CHILD_PAGE_MAX && page.has_more);
    for (int i = 0; i < page.count; i++) {
        CHECK(page.children[i].id == (uint32_t)i && page.children[i].age == 10);
    }
    WatchChild after = page.children[WATCH_CHILD_PAGE_MAX - 1];
    page = watch_children(&s, 99, &after, WATCH_CHILD_PAGE_MAX);
    CHECK(page.state == WATCH_LIVING && page.living_count == n);
    CHECK(page.count == 3 && !page.has_more);
    CHECK(page.children[0].id == WATCH_CHILD_PAGE_MAX);
    CHECK(page.children[2].id == WATCH_CHILD_PAGE_MAX + 2);
    after = page.children[2];
    page = watch_children(&s, 99, &after, WATCH_CHILD_PAGE_MAX);
    CHECK(page.state == WATCH_LIVING && page.living_count == n);
    CHECK(page.count == 0 && !page.has_more);
    page = watch_children(&s, 99, NULL, 0);
    CHECK(page.living_count == n && page.count == 0 && page.has_more);

    WatchFavourite animal = favourite(WATCH_ANIMAL, 99, 0);
    WatchFavouriteResult result;
    watch_favourites_resolve(&s, &animal, 1, &result);
    CHECK(result.state == WATCH_UNAVAILABLE && result.lineage == 0);
    CHECK(watch_children(NULL, 99, NULL, 1).state == WATCH_UNAVAILABLE);
    CHECK(watch_family(NULL, 0).state == WATCH_UNAVAILABLE);
    s.chronicle.lives = lives;
    sim_free(&s);
}

static void test_full_list_and_value_copy(void)
{
    WatchViewSnapshot view = {
        .selection = {.animal = {true, 0}, .origin = WATCH_FOLLOW_PLAYER},
        .pending_death = {
            .subject = {.animal = {true, 7}, .last_lineage = 8,
                        .origin = WATCH_FOLLOW_PLAYER},
            .cause_known = true, .cause = DEATH_WOUNDS,
        },
        .mode = WATCH_SANDBOX,
        .story_open = true,
        .story_subject = {true, 7},
    };
    WatchFavourites *list = &view.favourites;
    CHECK(watch_favourites_add(list, favourite(WATCH_ANIMAL, 7, 8)) ==
          WATCH_FAVOURITE_ADDED);
    CHECK(watch_favourites_add(list, favourite(WATCH_FAMILY, 7, 0)) ==
          WATCH_FAVOURITE_ADDED);
    for (uint32_t i = 2; i < WATCH_FAVOURITE_MAX; i++) {
        CHECK(watch_favourites_add(list, favourite(WATCH_FAMILY, 100 + i, 0)) ==
              WATCH_FAVOURITE_ADDED);
    }
    CHECK(watch_favourites_add(list, favourite(WATCH_ANIMAL, 7, 99)) ==
          WATCH_FAVOURITE_EXISTS);
    CHECK(watch_favourites_add(list, favourite(WATCH_ANIMAL, 0, 0)) ==
          WATCH_FAVOURITE_FULL);
    CHECK(watch_favourites_add(list, favourite((WatchFavouriteKind)99, 0, 0)) ==
          WATCH_FAVOURITE_INVALID);
    CHECK(list->count == WATCH_FAVOURITE_MAX);
    CHECK(list->entries[0].last_lineage == 8);
    CHECK(list->entries[WATCH_FAVOURITE_MAX - 1].key.id == 100 + WATCH_FAVOURITE_MAX - 1);

    WatchViewSnapshot branch = view;
    CHECK(branch.selection.animal.present && branch.selection.animal.id == 0);
    CHECK(branch.story_open && branch.story_subject.present && branch.story_subject.id == 7);
    CHECK(branch.pending_death.subject.animal.present && branch.pending_death.cause_known);
    CHECK(watch_favourites_remove(&branch.favourites, (WatchFavouriteKey){WATCH_ANIMAL, 7}));
    CHECK(!watch_favourites_remove(&branch.favourites, (WatchFavouriteKey){WATCH_ANIMAL, 7}));
    CHECK(watch_favourites_contains(list, (WatchFavouriteKey){WATCH_ANIMAL, 7}));
    CHECK(branch.favourites.entries[0].key.kind == WATCH_FAMILY &&
          branch.favourites.entries[0].key.id == 7);
    CHECK(branch.favourites.entries[1].key.id == 102);
    CHECK(watch_favourites_add(&branch.favourites, favourite(WATCH_ANIMAL, 0, 0)) ==
          WATCH_FAVOURITE_ADDED);
    CHECK(branch.favourites.entries[WATCH_FAVOURITE_MAX - 1].key.id == 0);
}

/* What one animal is to another: a parent, a brother or sister by either
 * parent, alive or not, a young one, else one of its line by the family name;
 * never itself; and a founder's parents mean nothing. */
static void test_kin(void)
{
    Creature c = {.id = 20, .lineage = 5}, other = {.id = 30, .lineage = 5};
    c.tally.parents[0] = 10;
    c.tally.parents[1] = 11;
    other.tally.parents[0] = 12;
    other.tally.parents[1] = 13;
    CHECK(watch_kin(&c, &other) == WATCH_KIN_LINE);
    other.lineage = 6;
    CHECK(watch_kin(&c, &other) == WATCH_KIN_NONE);
    CHECK(watch_kin(&c, &c) == WATCH_KIN_NONE);
    other.tally.parents[1] = 10; /* half: one parent, the other way round */
    CHECK(watch_kin(&c, &other) == WATCH_KIN_SIBLING);
    CHECK(watch_kin(&other, &c) == WATCH_KIN_SIBLING);
    other.id = 11;
    CHECK(watch_kin(&c, &other) == WATCH_KIN_PARENT); /* and a half sibling */
    CHECK(watch_kin(&other, &c) == WATCH_KIN_YOUNG);
    /* Founders: 0 and 0 as parents, and an animal with the id 0. */
    Creature first = {.id = 0, .lineage = 0}, second = {.id = 1, .lineage = 1};
    first.tally.flags = second.tally.flags = TALLY_FOUNDER;
    CHECK(watch_kin(&first, &second) == WATCH_KIN_NONE);
    CHECK(watch_kin(&second, &first) == WATCH_KIN_NONE);
    c.tally.parents[0] = 0;
    CHECK(watch_kin(&c, &first) == WATCH_KIN_PARENT);
    CHECK(watch_kin(&first, &c) == WATCH_KIN_YOUNG);
    CHECK(watch_kin(&c, &second) == WATCH_KIN_NONE);
}

/* The killer is offered for a kill by an animal alive in this world, and
 * only while that same animal lives: not a newborn in its slot, nor another
 * animal with its id (the other branch of a split world has those). */
static void test_killer(void)
{
    Sim s;
    if (!make_world(&s)) {
        return;
    }
    (void)spawn(&s, 0, 0, 50, 0, 0);
    int slot = spawn(&s, 1, 3, 40, 0, 0);
    if (slot < 0) {
        sim_free(&s);
        return;
    }
    Creature *c = &s.pool.items[slot];
    c->tally.born = 77;
    uint32_t id = c->id;
    WatchKiller killer = watch_killer(&s, DEATH_WOUNDS, id);
    CHECK(killer.present && killer.id == id && killer.born == 77);
    CHECK(watch_killer_slot(&s, killer) == slot);
    CHECK(!watch_killer(&s, DEATH_HUNGER, id).present);
    CHECK(!watch_killer(&s, DEATH_WOUNDS, 0).present); /* 0: nobody */
    CHECK(!watch_killer(&s, DEATH_WOUNDS, 9999).present);
    CHECK(!watch_killer(NULL, DEATH_WOUNDS, id).present);
    CHECK(watch_killer_slot(&s, (WatchKiller){0}) == -1);
    CHECK(watch_killer_slot(NULL, killer) == -1);
    c->tally.born = 78;
    CHECK(watch_killer_slot(&s, killer) == -1);
    c->tally.born = 77;
    c->id = id + 1;
    CHECK(watch_killer_slot(&s, killer) == -1);
    c->id = id;
    pool_kill(&s.pool, &s.world, slot, &s.set, DEATH_AGE);
    CHECK(watch_killer_slot(&s, killer) == -1);
    CHECK(!watch_killer(&s, DEATH_WOUNDS, id).present);
    sim_free(&s);
}

int main(void)
{
    test_kin();
    test_child_and_favourite_resolution();
    test_pages_without_chronicle();
    test_full_list_and_value_copy();
    test_killer();
    TEST_SUMMARY();
}
