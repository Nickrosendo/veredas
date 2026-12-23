/*
 * The fight on screen (the longer fights plan, Tasks 5 and 6): falling bodies,
 * their bones held back, the exchange of a hit, the fallback clips, and the
 * camera's hold on a fall. Drawing only: nothing here may change a world.
 */
#include "test.h"

#include <stdlib.h> /* calloc, free */
#include <string.h> /* memcpy, memset */

#include "anim.h"
#include "art.h"
#include "fight.h"
#include "scene.h"
#include "levels.h"
#include "settings.h"
#include "sim.h"
#include "sprite.h"

/* A real Sim with its creatures removed, so a test can place its own. Their
 * deaths go into the falls' ring, which the first look of an Anim ignores. */
static void empty_sim(Sim *s, int w, int h)
{
    Settings set = settings_default();
    CHECK(sim_init(s, &set, 1, w, h));
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            pool_kill(&s->pool, &s->world, i, &s->set, DEATH_WOUNDS);
        }
    }
    for (int i = 0; i < w * h; i++) {
        s->world.terrain[i] = TERRAIN_SOIL;
        s->world.veg[i] = 0;
        s->world.carrion[i] = 0.0f;
    }
}

/* The ring entry of the newest death. */
static int newest(const Sim *s)
{
    return (int)((s->pool.falls_total - 1) % FALLS_KEPT);
}

/* One creature at (x, y), killed by wounds between two looks of the Anim at
 * body times 1000 and 2000. */
static void one_fall(Sim *s, Anim *a, int x, int y, DeathCause cause, int tps)
{
    int slot = pool_spawn(&s->pool, &s->world, x, y);
    CHECK(slot >= 0);
    CHECK(anim_init(a, s->pool.capacity));
    anim_update(a, s, tps, 1000);
    pool_kill(&s->pool, &s->world, slot, &s->set, cause);
    s->tick++;
    anim_update(a, s, tps, 2000);
}

/* 0.9 s falling (the fall clip, the blow's flash fading), 0.8 s lying still,
 * 0.6 s fading; the bones hidden until the fade begins. */
static void test_fall_phases(void)
{
    Sim s;
    empty_sim(&s, 32, 16);
    Anim a;
    one_fall(&s, &a, 5, 6, DEATH_WOUNDS, 2);
    int k = newest(&s);
    AnimPose p;
    float fade = -1.0f;
    const Creature *body = NULL;
    CHECK(anim_fall(&a, &s, k, 2000, &p, &fade, &body));
    CHECK(body != NULL && body->x == 5 && body->y == 6);
    CHECK(p.action == ACTION_FALL && p.frame == 0 && fade == 0.0f && p.flash > 0.0f);
    CHECK(anim_fall(&a, &s, k, 2000 + ANIM_FALL_MS - 1, &p, &fade, &body));
    CHECK(p.frame == SPRITE_FRAMES[ACTION_FALL] - 1 && p.eyes > 0.0f);
    CHECK(anim_fall(&a, &s, k, 2000 + ANIM_FALL_MS, &p, &fade, &body));
    CHECK(p.frame == SPRITE_FRAMES[ACTION_FALL] - 1 && p.eyes == 0.0f && fade == 0.0f);
    /* At 2 ticks a second it lies 8 s (ANIM_LIE_TICKS), its bones hidden
     * until it has faded. */
    CHECK(anim_lie_ms(&a) == 8000u);
    uint64_t LIE = anim_lie_ms(&a);
    CHECK(anim_bones_hidden(&a, &s, 5, 6, 2000 + ANIM_FALL_MS + LIE - 1));
    CHECK(!anim_bones_hidden(&a, &s, 5, 7, 2000)); /* another cell */
    CHECK(anim_bones_hidden(&a, &s, 5, 6, 2000 + ANIM_FALL_MS + LIE + ANIM_FADE_MS - 1));
    CHECK(!anim_bones_hidden(&a, &s, 5, 6, 2000 + ANIM_FALL_MS + LIE + ANIM_FADE_MS));
    CHECK(anim_fall(&a, &s, k, 2000 + ANIM_FALL_MS + LIE + ANIM_FADE_MS / 2,
                    &p, &fade, &body));
    CHECK(fade > 0.45f && fade < 0.55f);
    CHECK(!anim_fall(&a, &s, k, 2000 + ANIM_FALL_MS + LIE + ANIM_FADE_MS,
                     &p, &fade, &body));
    CHECK(anim_falls_showing(&a, &s, 2000) == 1);
    /* Paused: the body clock stands, and so does the fall. */
    AnimPose q;
    anim_fall(&a, &s, k, 2300, &p, &fade, &body);
    anim_fall(&a, &s, k, 2300, &q, &fade, &body);
    CHECK(p.frame == q.frame && p.flash == q.flash);
    anim_free(&a);
    sim_free(&s);
}

/* Only a death by wounds falls; none at all above 15 ticks a second, or
 * for deaths from before a reset or a load. */
static void test_no_fall(void)
{
    Sim s;
    Anim a;
    AnimPose p;
    float fade;
    const Creature *body;
    empty_sim(&s, 32, 16);
    one_fall(&s, &a, 5, 6, DEATH_HUNGER, 2);
    CHECK(!anim_fall(&a, &s, newest(&s), 2000, &p, &fade, &body));
    anim_free(&a);
    sim_free(&s);

    empty_sim(&s, 32, 16);
    one_fall(&s, &a, 5, 6, DEATH_WOUNDS, ANIM_GLIDE_MAX_SPEED + 1);
    CHECK(anim_falls_showing(&a, &s, 2000) == 0);
    anim_free(&a);
    sim_free(&s);

    empty_sim(&s, 32, 16);
    int slot = pool_spawn(&s.pool, &s.world, 5, 6);
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 2, 1000);
    pool_kill(&s.pool, &s.world, slot, &s.set, DEATH_WOUNDS);
    anim_reset(&a); /* as after a load */
    anim_update(&a, &s, 2, 2000);
    CHECK(anim_falls_showing(&a, &s, 2000) == 0);
    CHECK(!anim_bones_hidden(&a, &s, 5, 6, 2000));
    anim_free(&a);
    sim_free(&s);
}

/* The 65th death in one look takes the oldest's place: 64 show, and the
 * oldest's bones are not hidden. */
static void test_ring_of_64(void)
{
    Sim s;
    empty_sim(&s, 80, 4);
    int slots[FALLS_KEPT + 1];
    for (int i = 0; i <= FALLS_KEPT; i++) {
        slots[i] = pool_spawn(&s.pool, &s.world, i, 1);
        CHECK(slots[i] >= 0);
    }
    Anim a;
    CHECK(anim_init(&a, s.pool.capacity));
    anim_update(&a, &s, 2, 1000);
    for (int i = 0; i <= FALLS_KEPT; i++) {
        pool_kill(&s.pool, &s.world, slots[i], &s.set, DEATH_WOUNDS);
    }
    s.tick++;
    anim_update(&a, &s, 2, 2000);
    CHECK(anim_falls_showing(&a, &s, 2000) == FALLS_KEPT);
    CHECK(!anim_bones_hidden(&a, &s, 0, 1, 2000));          /* the first: gone */
    CHECK(anim_bones_hidden(&a, &s, FALLS_KEPT, 1, 2000)); /* the newest */
    anim_free(&a);
    sim_free(&s);
}

/* The ring is the drawing's: neither the world's fingerprint nor its future
 * depends on it. */
static void test_ring_not_hashed(void)
{
    Sim s;
    empty_sim(&s, 32, 16);
    uint64_t before = sim_checksum(&s);
    s.pool.falls[0].body.energy += 5.0f;
    s.pool.falls[0].cause = DEATH_AGE;
    s.pool.falls_total += 3;
    CHECK(sim_checksum(&s) == before);
    sim_free(&s);
}

/* The fight's three clips stand in for each other as section 3 says. */
static void test_fallbacks(void)
{
    CHECK(art_fallback(ACTION_STANCE) == ACTION_REST);
    CHECK(art_fallback(ACTION_HURT) == ACTION_REST);
    CHECK(art_fallback(ACTION_FALL) == ACTION_SLEEP);
    for (int a = 0; a < ACTION_DRAWN; a++) {
        CHECK(art_fallback(a) == a);
    }
    BodyTraits t = {0};
    /* A species without a fight clip falls back. The public build has none;
     * a pack with fight clips (make CONTENT=...) shows its own, or the
     * fallback where the body is drawn in parts. */
    for (int sp = 0; sp < SPECIES_COUNT; sp++) {
        if (art_clip(sp, ACTION_FALL, &t) == NULL) {
            CHECK(art_action(sp, ACTION_FALL, &t) == ACTION_SLEEP);
        } else {
            int a = art_action(sp, ACTION_FALL, &t);
            CHECK(a == ACTION_FALL || a == ACTION_SLEEP);
        }
        if (art_clip(sp, ACTION_STANCE, &t) == NULL) {
            CHECK(art_action(sp, ACTION_STANCE, &t) == ACTION_REST);
        } else {
            int a = art_action(sp, ACTION_STANCE, &t);
            CHECK(a == ACTION_STANCE || a == ACTION_REST);
        }
        CHECK(art_action(sp, ACTION_WALK, &t) == ACTION_WALK);
    }
}

/* Two engaged side by side: a at (5, 5), t east of it at (6, 5). */
static void engaged_pair(Sim *s, int *a, int *t)
{
    empty_sim(s, 32, 16);
    *a = pool_spawn(&s->pool, &s->world, 5, 5);
    *t = pool_spawn(&s->pool, &s->world, 6, 5);
    CHECK(*a >= 0 && *t >= 0);
    s->pool.now = (uint32_t)s->tick;
    fight_join(&s->pool, *a, *t);
}

/* A landed hit: the target flinches (the hurt clip, a flash, pushed away from
 * its attacker), the attacker strikes, both within ANIM_EXCHANGE_MS; between
 * hits both hold the stance, facing each other. */
static void test_exchange(void)
{
    Sim s;
    int a, t;
    engaged_pair(&s, &a, &t);
    Anim an;
    CHECK(anim_init(&an, s.pool.capacity));
    anim_update(&an, &s, 2, 1000);
    AnimPose p, q;
    anim_pose(&an, &s, a, 0.0f, 1000, &p);
    anim_pose(&an, &s, t, 0.0f, 1000, &q);
    CHECK(p.action == ACTION_STANCE && q.action == ACTION_STANCE);
    CHECK(!p.flip && q.flip); /* a faces east to t, t west to a */
    /* t is hit by a. */
    Creature *ct = &s.pool.items[t];
    ct->recent_hits[ct->hits_taken % HITS_KEPT] =
        (Hit){s.pool.items[a].id, (uint32_t)s.tick};
    ct->hits_taken++;
    anim_update(&an, &s, 2, 2000);
    anim_pose(&an, &s, a, 0.0f, 2000, &p);
    anim_pose(&an, &s, t, 0.0f, 2000, &q);
    CHECK(p.action == ACTION_ATTACK);
    CHECK(q.action == ACTION_HURT && q.flash > 0.0f && q.knock_x > 0.0f);
    anim_pose(&an, &s, a, 0.0f, 2000 + ANIM_EXCHANGE_MS, &p);
    anim_pose(&an, &s, t, 0.0f, 2000 + ANIM_EXCHANGE_MS, &q);
    CHECK(p.action == ACTION_STANCE && q.action == ACTION_STANCE);
    CHECK(q.flash == 0.0f && q.knock_x == 0.0f);
    /* Not engaged any more: no stance. */
    fight_end(&s.pool.items[a]);
    fight_end(ct);
    anim_update(&an, &s, 2, 3000);
    anim_pose(&an, &s, a, 0.0f, 3000, &p);
    CHECK(p.action != ACTION_STANCE);
    anim_free(&an);
    sim_free(&s);
}

/* The camera's hold: the fall of an animal by its id, where it lies, while it
 * shows; nothing for another id or once it is over. */
static void test_camera_finds_the_fall(void)
{
    Sim s;
    empty_sim(&s, 32, 16);
    /* calloc: a Scene is large, and only its anim and clock are used here. */
    Scene *sc = calloc(1, sizeof(*sc));
    CHECK(sc != NULL);
    if (sc == NULL) {
        sim_free(&s);
        return;
    }
    int slot = pool_spawn(&s.pool, &s.world, 9, 3);
    Creature *flyer = &s.pool.items[slot];
    uint32_t id = flyer->id;
    int cell = world_idx(&s.world, flyer->x, flyer->y);
    flyer->genome.g[GENE_WINGS] = 1.0f;
    flyer->up = 1;
    s.world.occupant[cell] = -1;
    s.world.sky[SKY_LOW][cell] = slot;
    CHECK(anim_init(&sc->anim, s.pool.capacity));
    anim_update(&sc->anim, &s, 2, 1000);
    pool_kill(&s.pool, &s.world, slot, &s.set, DEATH_WOUNDS);
    s.tick++;
    anim_update(&sc->anim, &s, 2, 2000);
    float x = -1.0f, y = -1.0f;
    sc->body_ms = 2500;
    int level = LEVEL_SKY;
    bool down = true;
    CHECK(scene_fall_of(sc, &s, id, &x, &y, &level, &down) && x == 9.0f && y == 3.0f);
    CHECK(level == LEVEL_SURFACE);
    CHECK(!down); /* half a second in, still falling */
    sc->body_ms = 2000 + ANIM_FALL_MS;
    CHECK(scene_fall_of(sc, &s, id, &x, &y, NULL, &down) && down);
    CHECK(!scene_fall_of(sc, &s, id + 1, &x, &y, NULL, NULL));
    sc->body_ms = 2000 + ANIM_FALL_MS + anim_lie_ms(&sc->anim) + ANIM_FADE_MS;
    CHECK(!scene_fall_of(sc, &s, id, &x, &y, NULL, NULL));
    anim_free(&sc->anim);
    free(sc);
    sim_free(&s);
}

/* The death card's light: the dead animal is drawn over a living one standing
 * on its very cell. Every pixel of the body is the body's own, the same over
 * the busy world as over an empty canvas, and the living one had covered some. */
static void test_fallen_on_top(void)
{
    Sim s;
    empty_sim(&s, 32, 16);
    int slot = pool_spawn(&s.pool, &s.world, 8, 8);
    CHECK(slot >= 0);
    s.pool.items[slot].genome.g[GENE_HUE] = 0.1f;
    pool_kill(&s.pool, &s.world, slot, &s.set, DEATH_HUNGER);
    Creature dead = s.pool.falls[newest(&s)].body;
    int walker = pool_spawn(&s.pool, &s.world, 8, 8);
    CHECK(walker >= 0);
    s.pool.items[walker].genome.g[GENE_HUE] = 0.6f;

    Scene sc;
    Canvas busy, empty, before;
    CHECK(scene_init(&sc, &s));
    CHECK(canvas_init(&busy, 320, 200) && canvas_init(&empty, 320, 200) &&
          canvas_init(&before, 320, 200));
    Camera cam;
    camera_init(&cam, 32, 16, 320, 200);
    cam.zoom = CAMERA_CLOSE;
    camera_centre_on(&cam, 8.5f, 8.5f);
    scene_update(&sc, &s, 2, 1000);
    scene_draw_world(&sc, &busy, &cam, &s, 0.0f, 1000, 1000, 0, 0);
    size_t n = (size_t)busy.w * (size_t)busy.h;
    memcpy(before.px, busy.px, n * sizeof(*busy.px));
    memset(empty.px, 0, n * sizeof(*empty.px));
    uint64_t sum = sim_checksum(&s);
    scene_draw_fallen(&sc, &busy, &cam, &s, &dead, 0, 0);
    scene_draw_fallen(&sc, &empty, &cam, &s, &dead, 0, 0);
    CHECK(sim_checksum(&s) == sum);
    int body = 0, wrong = 0, changed = 0;
    for (size_t i = 0; i < n; i++) {
        if (empty.px[i] == 0) {
            wrong += busy.px[i] != before.px[i]; /* nothing outside the body */
            continue;
        }
        body++;
        wrong += busy.px[i] != empty.px[i];
        changed += busy.px[i] != before.px[i];
    }
    CHECK(body > 50 && wrong == 0 && changed > 50);
    /* Nothing at the World zoom, whose bodies are squares. */
    cam.zoom = CAMERA_WORLD;
    memset(empty.px, 0, n * sizeof(*empty.px));
    scene_draw_fallen(&sc, &empty, &cam, &s, &dead, 0, 0);
    for (size_t i = 0; i < n; i++) {
        wrong += empty.px[i] != 0;
    }
    CHECK(wrong == 0);
    canvas_free(&busy);
    canvas_free(&empty);
    canvas_free(&before);
    scene_free(&sc);
    sim_free(&s);
}

int main(void)
{
    test_fallen_on_top();
    test_fall_phases();
    test_no_fall();
    test_ring_of_64();
    test_ring_not_hashed();
    test_fallbacks();
    test_exchange();
    test_camera_finds_the_fall();
    TEST_SUMMARY();
}
