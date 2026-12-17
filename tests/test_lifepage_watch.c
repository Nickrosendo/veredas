#include "test.h"

#include "lifepage.h"

static int spawn(Sim *s, int cell, uint32_t lineage, uint32_t age, uint32_t parent)
{
    int slot = pool_spawn(&s->pool, &s->world, cell % 16, cell / 16);
    CHECK(slot >= 0);
    if (slot >= 0) {
        Creature *c = &s->pool.items[slot];
        c->age = age;
        c->lineage = lineage;
        c->tally.parents[0] = parent;
        c->tally.parents[1] = UINT32_MAX;
    }
    return slot;
}

static void test_story_watch(void)
{
    Sim s;
    Settings set = settings_default();
    set.pool_capacity = 48;
    if (!sim_alloc(&s, &set, 16, 16)) {
        CHECK(false);
        return;
    }
    for (int i = 0; i < 16 * 16; i++) {
        s.world.terrain[i] = TERRAIN_SOIL;
    }
    int parent = spawn(&s, 0, 3, 100, UINT32_MAX);
    if (parent < 0) {
        sim_free(&s);
        return;
    }
    uint32_t id = s.pool.items[parent].id;
    CHECK(id == 0);
    s.pool.items[parent].tally.flags = TALLY_FOUNDER;
    for (int i = 1; i <= 39; i++) {
        spawn(&s, i, (uint32_t)(i % 3 + 6), (uint32_t)(80 - i), id);
    }
    int founder = spawn(&s, 40, 3, 99, id);
    if (founder < 0) {
        sim_free(&s);
        return;
    }
    s.pool.items[founder].tally.flags = TALLY_FOUNDER;
    CHECK(life_child_slot(&s, id, s.pool.items[founder].id) == -1);
    CHECK(life_child_slot(&s, id, 1) == 1);
    CHECK(s.pool.items[1].lineage != s.pool.items[parent].lineage);

    LifePage story;
    life_page_open(&story, &s, id);
    CHECK(story.open && story.known && story.alive);
    int page = 7;
    WatchChildPage last = life_children_page(&s, id, 5, &page);
    CHECK(page == 7 && last.living_count == 39 && last.count == 4);
    CHECK(last.children[0].id == 36 && !last.has_more);
    for (int i = 33; i <= 39; i++) {
        pool_kill(&s.pool, &s.world, i, &s.set, DEATH_HUNGER);
    }
    last = life_children_page(&s, id, 5, &page);
    CHECK(page == 6 && last.living_count == 32 && last.count == 2);
    CHECK(last.children[0].id == 31 && !last.has_more);
    CHECK(life_child_slot(&s, id, 36) == -1);
    int reused = spawn(&s, 41, 3, 100, 123);
    CHECK(reused >= 33 && reused <= 39 && life_child_slot(&s, id, 36) == -1);

    LifeEvent event;
    CHECK(!life_death_event(&s, id, &event));
    chronicle_note(&s.chronicle, &s.pool.items[parent],
                   (LifeEvent){.kind = LIFE_DIED, .value = DEATH_HUNGER});
    pool_kill(&s.pool, &s.world, parent, &s.set, DEATH_HUNGER);
    CHECK(life_death_event(&s, id, &event) && event.value == DEATH_HUNGER);
    chronicle_clear(&s.chronicle);
    life_page_update(&story, &s);
    CHECK(story.open && story.known && !story.alive && story.lineage == 3);
    CHECK(!life_death_event(&s, id, &event));

    for (int i = 1; i <= 32; i++) {
        pool_kill(&s.pool, &s.world, i, &s.set, DEATH_HUNGER);
    }
    last = life_children_page(&s, id, 5, &page);
    CHECK(page == 0 && last.state == WATCH_EMPTY && last.count == 0);
    sim_free(&s);
}

/* An animal followed while alive, never in the chronicle's table, keeps its
 * story at death from the copy kept while it lived. */
static void test_unrecorded_death_keeps_story(void)
{
    Sim s;
    Settings set = settings_default();
    set.pool_capacity = 8;
    if (!sim_alloc(&s, &set, 16, 16)) {
        CHECK(false);
        return;
    }
    for (int i = 0; i < 16 * 16; i++) {
        s.world.terrain[i] = TERRAIN_SOIL;
    }
    int slot = spawn(&s, 3, 5, 200, 9);
    if (slot < 0) {
        sim_free(&s);
        return;
    }
    Creature *c = &s.pool.items[slot];
    uint32_t id = c->id;
    c->tally.max_size = 4.5f;
    c->tally.fights = 2;
    c->events[0] = (LifeEvent){.kind = LIFE_ATTACKED, .tick = 10};
    c->events[1] = (LifeEvent){.kind = LIFE_ATTACKED, .tick = 20};
    c->events_noted = 2;

    LifePage kept = {0};
    life_page_keep(&kept, &s, id);
    CHECK(!kept.open && kept.known && kept.alive && kept.id == id);
    CHECK(kept.n_events == 2 && kept.lineage == 5);
    c->events[2] = (LifeEvent){.kind = LIFE_ATTACKED, .tick = 30};
    c->events_noted = 3;
    life_page_keep(&kept, &s, id);
    CHECK(kept.n_events == 3);

    pool_kill(&s.pool, &s.world, slot, &s.set, DEATH_HUNGER);
    CHECK(s.chronicle.lives == NULL || chronicle_find(&s.chronicle, id) == NULL);

    LifePage plain;
    life_page_open(&plain, &s, id);
    CHECK(plain.open && !plain.known);

    LifePage story;
    life_page_open_kept(&story, &kept, &s, id);
    CHECK(story.open && story.known && !story.alive && story.id == id);
    CHECK(story.lineage == 5 && story.n_events == 3 && story.tally.fights == 2);
    CHECK(story.size == 4.5f && story.health == 0.0f);

    /* A copy of another animal is never used. */
    LifePage other = kept;
    other.id = id + 1;
    life_page_open_kept(&story, &other, &s, id);
    CHECK(story.open && !story.known);

    /* Following another animal replaces the copy. */
    int next = spawn(&s, 4, 6, 50, 9);
    if (next >= 0) {
        life_page_keep(&kept, &s, s.pool.items[next].id);
        CHECK(kept.id == s.pool.items[next].id && kept.n_events == 0 && kept.lineage == 6);
    }
    sim_free(&s);
}

int main(void)
{
    test_story_watch();
    test_unrecorded_death_keeps_story();
    TEST_SUMMARY();
}
