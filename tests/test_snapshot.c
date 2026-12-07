/*
 * The drawing snapshot (snapshot.h) must show exactly the world it was filled
 * from: the same creatures, map, notes and counts, and so the same pictures,
 * panel and notices, tick after tick, with two snapshots filled in turn as
 * the world's thread fills them.
 */
#include "test.h"

#include <string.h> /* memcmp */

#include "actions.h"
#include "family.h"
#include "levels.h"
#include "notices.h"
#include "panel.h"
#include "scene.h"
#include "settings.h"
#include "sim.h"
#include "snapshot.h"

#define VIEW_W 320
#define VIEW_H 180

static bool same_layer(const void *a, const void *b, size_t bytes)
{
    return memcmp(a, b, bytes) == 0;
}

static bool same_history(const History *a, const History *b)
{
    return a->pos == b->pos && a->len == b->len &&
           memcmp(a->values, b->values, sizeof(a->values)) == 0;
}

/* Field by field, not memcmp: a PanelFacts and its Stats have padding bytes
 * nothing writes, and the groups past n_groups are left as they were, so two
 * equal facts can still differ in those bytes (clang's sanitizers showed it). */
static bool same_facts(const PanelFacts *a, const PanelFacts *b)
{
    const Stats *x = &a->now, *y = &b->now;
    bool same = x->tick == y->tick && x->creatures == y->creatures &&
                x->lineages == y->lineages &&
                memcmp(x->by_level, y->by_level, sizeof(x->by_level)) == 0 &&
                x->oldest_age == y->oldest_age && x->planted == y->planted &&
                x->veg_total == y->veg_total &&
                x->withering == y->withering &&
                x->carrion_cells == y->carrion_cells &&
                x->carrion_total == y->carrion_total &&
                same_history(&x->hist_plant_eaters, &y->hist_plant_eaters) &&
                same_history(&x->hist_meat_eaters, &y->hist_meat_eaters) &&
                same_history(&x->hist_planted, &y->hist_planted);
    same = same && a->n_groups == b->n_groups &&
           a->ticks_per_year == b->ticks_per_year &&
           a->births_refused == b->births_refused && a->tactics == b->tactics;
    for (int i = 0; same && i < a->n_groups; i++) {
        same = a->groups[i].band == b->groups[i].band &&
               a->groups[i].hue == b->groups[i].hue &&
               a->groups[i].count == b->groups[i].count;
    }
    return same;
}

/* Everything the snapshot copies, checked against the world it came from. */
static void check_same(const Sim *s, const Snapshot *snap)
{
    const Sim *v = snapshot_sim(snap);
    CHECK(v->tick == s->tick);
    CHECK(v->seed == s->seed);
    CHECK(v->pool.count == s->pool.count);
    CHECK(v->pool.next_id == s->pool.next_id);
    CHECK(memcmp(&v->stats, &s->stats, sizeof(s->stats)) == 0);
    CHECK(memcmp(&v->records, &s->records, sizeof(s->records)) == 0);
    CHECK(memcmp(&v->weather, &s->weather, sizeof(s->weather)) == 0);
    int creatures_differ = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *a = &s->pool.items[i], *b = &v->pool.items[i];
        if (a->alive != b->alive || (a->alive && memcmp(a, b, sizeof(*a)) != 0)) {
            creatures_differ++;
        }
        if (a->alive && memcmp(&s->intents.slots[i], &v->intents.slots[i],
                               sizeof(IntentSlot)) != 0) {
            creatures_differ++;
        }
    }
    CHECK(creatures_differ == 0);
    size_t n = (size_t)s->world.w * (size_t)s->world.h;
    const World *a = &s->world, *b = &v->world;
    CHECK(same_layer(a->terrain, b->terrain, n * sizeof(*a->terrain)));
    CHECK(same_layer(a->fertility, b->fertility, n * sizeof(*a->fertility)));
    CHECK(same_layer(a->temperature, b->temperature, n * sizeof(*a->temperature)));
    CHECK(same_layer(a->veg, b->veg, n * sizeof(*a->veg)));
    CHECK(same_layer(a->veg_wither, b->veg_wither, n * sizeof(*a->veg_wither)));
    CHECK(same_layer(a->plant, b->plant, n * sizeof(*a->plant)));
    CHECK(same_layer(a->carrion, b->carrion, n * sizeof(*a->carrion)));
    CHECK(same_layer(a->water, b->water, n * sizeof(*a->water)));
    CHECK(same_layer(a->rain, b->rain, n * sizeof(*a->rain)));
    CHECK(same_layer(a->snow, b->snow, n * sizeof(*a->snow)));
    CHECK(same_layer(a->plankton, b->plankton, n * sizeof(*a->plankton)));
    CHECK(same_layer(a->fish, b->fish, n * sizeof(*a->fish)));
    CHECK(same_layer(a->occupant, b->occupant, n * sizeof(*a->occupant)));
    for (int k = 0; k < SKY_LAYERS; k++) {
        CHECK(same_layer(a->sky[k], b->sky[k], n * sizeof(*a->sky[k])));
    }
    CHECK(v->pool.falls_total == s->pool.falls_total);
    uint32_t kept = s->pool.falls_total < FALLS_KEPT ? s->pool.falls_total : FALLS_KEPT;
    for (uint32_t k = 0; k < kept; k++) {
        uint32_t at = (s->pool.falls_total - 1 - k) % FALLS_KEPT;
        CHECK(memcmp(&s->pool.falls[at], &v->pool.falls[at], sizeof(FallNote)) == 0);
    }
    CHECK(memcmp(s->chronicle.lives, v->chronicle.lives,
                 CHRONICLE_NOTABLE * sizeof(NotableLife)) == 0);
    CHECK(v->actions.count == s->actions.count);
    /* What a tick alone uses is not there to be read by mistake. */
    CHECK(v->world.veg_next == NULL && v->world.scent == NULL);
    CHECK(v->turns == NULL && v->scratch != s->scratch && v->pool.kin_cache == NULL);
}

/* Two snapshots filled in turn, each missing every other tick, over a world
 * long enough to see deaths, births and falls. */
static void test_fills_match_the_world(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 64, 32));
    Snapshot snaps[2];
    snapshot_init(&snaps[0]);
    snapshot_init(&snaps[1]);
    for (int t = 0; t < 600; t++) {
        sim_step(&s);
        Snapshot *snap = &snaps[t % 2];
        CHECK(snapshot_fill(snap, &s));
        if (t % 50 == 0 || t > 590) {
            check_same(&s, snap);
        }
    }
    CHECK(s.pool.falls_total > 0); /* deaths were in it */
    snapshot_free(&snaps[0]);
    snapshot_free(&snaps[1]);
    sim_free(&s);
}

/* A gift of a gene changes a genome mid-life: after snapshot_whole the next
 * fill copies it, where a plain fill would keep the old one. */
static void test_whole_fill_takes_a_changed_genome(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 64, 32));
    Snapshot snap;
    snapshot_init(&snap);
    sim_step(&s);
    CHECK(snapshot_fill(&snap, &s));
    int slot = -1;
    for (int i = 0; i < s.pool.capacity && slot < 0; i++) {
        slot = s.pool.items[i].alive ? i : -1;
    }
    CHECK(slot >= 0);
    if (slot >= 0) {
        Creature *c = &s.pool.items[slot];
        c->genome.g[0] = c->genome.g[0] < 0.5f ? 0.9f : 0.1f;
        snapshot_whole(&snap);
        CHECK(snapshot_fill(&snap, &s));
        check_same(&s, &snap);
    }
    snapshot_free(&snap);
    sim_free(&s);
}

/* The same through the player's way: the gift is logged and applied at the
 * start of the next tick, and a plain fill after that tick must see it. */
static void test_plain_fill_sees_a_gift_applied_in_a_tick(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 64, 32));
    Snapshot snap;
    snapshot_init(&snap);
    sim_step(&s);
    CHECK(snapshot_fill(&snap, &s));
    int given = 0;
    for (int i = 0; i < s.pool.capacity && given == 0; i++) {
        const Creature *c = &s.pool.items[i];
        for (int gene = 0; gene < GENOME_LEN && c->alive && given == 0; gene++) {
            float value = c->genome.g[gene] < 0.5f ? 0.9f : 0.1f;
            given = actions_give_trait(&s, c->id, gene, value) ? 1 : 0;
        }
    }
    CHECK(given == 1);
    sim_step(&s);
    CHECK(snapshot_fill(&snap, &s));
    check_same(&s, &snap);
    snapshot_free(&snap);
    sim_free(&s);
}

/* The drawing, the panel's facts, the families and the notices, from the
 * world and from snapshots of it: the same pixels and the same counts. */
static void test_same_pictures_and_panel(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    Snapshot snaps[2];
    snapshot_init(&snaps[0]);
    snapshot_init(&snaps[1]);
    Scene from_world, from_snap;
    CHECK(scene_init(&from_world, &s));
    CHECK(scene_init(&from_snap, &s));
    Canvas a, b;
    CHECK(canvas_init(&a, VIEW_W, VIEW_H));
    CHECK(canvas_init(&b, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    Families fa, fb;
    CHECK(family_init(&fa, s.pool.capacity));
    CHECK(family_init(&fb, s.pool.capacity));
    Notices na, nb;
    notices_reset(&na);
    notices_reset(&nb);
    int pictures_differ = 0, facts_differ = 0, notices_differ = 0;
    for (int t = 0; t < 400; t++) {
        sim_step(&s);
        Snapshot *snap = &snaps[t % 2];
        CHECK(snapshot_fill(snap, &s));
        const Sim *v = snapshot_sim(snap);
        uint64_t ms = (uint64_t)t * 33u;
        scene_update(&from_world, &s, 10, ms);
        scene_update(&from_snap, v, 10, ms);
        family_update(&fa, &s);
        family_update(&fb, v);
        notices_check(&na, &s);
        notices_check(&nb, v);
        if (t % 20 != 0) {
            continue;
        }
        cam.zoom = (t / 20) % CAMERA_ZOOMS;
        cam.level = (t / 40) % 2 == 0 ? LEVEL_SURFACE : LEVEL_UNDERWATER;
        scene_draw_world(&from_world, &a, &cam, &s, 0.5f, ms, ms, 0, 0);
        scene_draw_world(&from_snap, &b, &cam, v, 0.5f, ms, ms, 0, 0);
        pictures_differ += memcmp(a.px, b.px, (size_t)VIEW_W * VIEW_H * sizeof(*a.px)) != 0;
        PanelFacts pa, pb;
        panel_facts(&s, &pa);
        panel_facts(v, &pb);
        facts_differ += !same_facts(&pa, &pb);
        facts_differ += family_largest(&fa, &s) != family_largest(&fb, v);
        notices_differ += memcmp(&na, &nb, sizeof(na)) != 0;
    }
    CHECK(pictures_differ == 0);
    CHECK(facts_differ == 0);
    CHECK(notices_differ == 0);
    family_free(&fa);
    family_free(&fb);
    canvas_free(&a);
    canvas_free(&b);
    scene_free(&from_world);
    scene_free(&from_snap);
    snapshot_free(&snaps[0]);
    snapshot_free(&snaps[1]);
    sim_free(&s);
}

int main(void)
{
    test_fills_match_the_world();
    test_whole_fill_takes_a_changed_genome();
    test_plain_fill_sees_a_gift_applied_in_a_tick();
    test_same_pictures_and_panel();
    TEST_SUMMARY();
}
