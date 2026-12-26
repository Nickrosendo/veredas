#include "test.h"

#include <math.h>  /* fabsf */
#include <stdio.h> /* snprintf */
#include <stdlib.h> /* getenv */
#include <string.h> /* strlen, strstr */

#include "app.h"
#include "brain_script.h"
#include "climate.h"
#include "content.h"
#include "flora.h"
#include "family.h"
#include "ground_strip.h"
#include "inspect.h"
#include "levels.h"
#include "palette.h"
#include "scene.h"
#include "text.h" /* text_width, TEXT_H */
#include "settings.h"
#include "sim.h"
#include "years.h"

#define VIEW_W 320
#define VIEW_H 180

/* Everything a frame draws, at every zoom level in turn: if any of it wrote
 * to the simulation or used its random numbers, the checksums would part. */
/* The default settings with a day far longer than any test here, so every
 * picture is drawn in full light: these tests are about other things than the
 * night, and its darkening would change their colours. */
static Settings day_settings(void)
{
    Settings s = settings_default();
    s.ticks_per_day = 1000000;
    return s;
}

static void test_drawing_changes_nothing(void)
{
    Settings set = day_settings();
    Sim plain, drawn;
    /* A small world with fights in its first 2,000 ticks (rules 21,
     * 2026-12-15: seed 3's had 2 slot-ticks in a fight with the quarry off
     * and none with it on; seed 7's 117). Seed 36 since rules 25: 42
     * slot-frames; seed 7's fight is over before a frame shows it. */
    CHECK(sim_init(&plain, &set, 36, 64, 32));
    CHECK(sim_init(&drawn, &set, 36, 64, 32));
    Scene sc;
    CHECK(scene_init(&sc, &drawn));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    Families f;
    CHECK(family_init(&f, drawn.pool.capacity));
    long fights = 0; /* slot-frames with a fight on screen */
    long particles = 0; /* particles alive, frame after frame */
    for (int t = 0; t < 2000; t++) {
        sim_step(&plain);
        sim_step(&drawn);
        scene_update(&sc, &drawn, 10, (uint64_t)t * 33u);
        for (int i = 0; i < sc.anim.capacity; i++) {
            fights += sc.anim.slots[i].fight != FIGHT_NONE;
        }
        cam.zoom = t % CAMERA_ZOOMS;
        /* Both levels, a few frames each: underwater must not touch it either. */
        cam.level = (t / 7) % 2 == 0 ? LEVEL_SURFACE : LEVEL_UNDERWATER;
        scene_draw_world(&sc, &c, &cam, &drawn, 0.5f, (uint64_t)t * 33u,
                         (uint64_t)t * 33u, 0, 0);
        particles += sc.particles.count;
        /* The panel's bodies, and asking which creature was clicked on. */
        family_update(&f, &drawn);
        uint32_t largest = family_largest(&f, &drawn);
        scene_draw_strip(&sc, &c, &f, largest, 0, 0, VIEW_W);
        FamilySample samples[FAMILY_STRIP];
        int n = family_strip(&f, largest, samples);
        if (n > 0) {
            scene_draw_sample(&sc, &c, &samples[n - 1], largest, (uint64_t)t * 33u, 0, 0);
        }
        int slot = t % drawn.pool.capacity;
        if (drawn.pool.items[slot].alive) {
            scene_draw_followed(&sc, &c, &drawn, &drawn.pool.items[slot],
                                (uint64_t)t * 33u, 0, 0);
        }
    }
    CHECK(sim_checksum(&plain) == sim_checksum(&drawn));
    CHECK(fights > 0); /* the attack's drawing was in it */
    CHECK(particles > 0); /* and the particles' */
    family_free(&f);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&plain);
    sim_free(&drawn);
}

static void test_empty_view_draws_nothing(void)
{
    Settings set = day_settings();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 16, 16));
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, 0, 0));
    Camera cam;
    camera_init(&cam, 16, 16, 0, 0);
    scene_update(&sc, &s, 10, 0);
    for (int level = 0; level < CAMERA_ZOOMS; level++) {
        cam.zoom = level;
        scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    }
    /* A real view on an empty canvas, and the reverse: clipping copes. */
    camera_resize(&cam, 100, 100);
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    CHECK(c.w == 0);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

static void test_tiny_world_on_black(void)
{
    Settings set = day_settings();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 4, 3));
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    canvas_fill(&c, canvas_rgb(255, 0, 255));
    Camera cam;
    camera_init(&cam, 4, 3, VIEW_W, VIEW_H);
    cam.zoom = CAMERA_WORLD;
    scene_update(&sc, &s, 10, 0);
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    uint32_t black = canvas_rgb(0, 0, 0);
    CHECK(c.px[0] == black);
    CHECK(c.px[VIEW_W - 1] == black);
    CHECK(c.px[VIEW_W * (VIEW_H - 1)] == black);
    CHECK(c.px[VIEW_W * VIEW_H - 1] == black);
    /* The world itself is in the middle, and is not black. */
    CHECK(c.px[VIEW_W * (VIEW_H / 2) + VIEW_W / 2] != black);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* Whether a canvas pixel is near white: every channel at least 191, as a
 * colour pushed 0.75 of the way to white always is. */
static bool near_white(uint32_t px)
{
    return ((px >> 16) & 0xFFu) >= 191u && ((px >> 8) & 0xFFu) >= 191u &&
           (px & 0xFFu) >= 191u;
}

/* A 16 by 16 world of bare soil with a hunter at (8, 8) facing east, doing
 * `action`, and a plant-eater beside it at (9, 8): written to *hunter and
 * *prey. */
static void make_fight(Sim *s, int action, int *hunter, int *prey)
{
    Settings set = day_settings();
    CHECK(sim_init(s, &set, 3, 16, 16));
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive) {
            pool_kill(&s->pool, &s->world, i, &s->set, DEATH_WOUNDS);
        }
    }
    for (int i = 0; i < 16 * 16; i++) {
        s->world.terrain[i] = TERRAIN_SOIL;
        s->world.veg[i] = 0;
        s->world.carrion[i] = 0.0f;
    }
    *hunter = pool_spawn(&s->pool, &s->world, 8, 8);
    *prey = pool_spawn(&s->pool, &s->world, 9, 8);
    s->pool.items[*hunter].current.kind = (uint8_t)action;
    s->pool.items[*hunter].heading = HEADING_EAST; /* the prey is ahead */
    s->set.family_peace = 2.0f; /* near-identical genomes would be spared */
    s->set.colour_peace = 0.0f;
    s->pool.items[*hunter].genome.g[GENE_MEAT] = 1.0f;
    s->pool.items[*prey].genome.g[GENE_LEAF] = 1.0f;
    s->pool.items[*prey].energy = 10.0f;
}

/* Draws a hunter beside its prey at Normal zoom, doing `action`, after
 * `steps` frames of 33 ms, and says how many pixels are near white. With
 * attacking set, also checks the hunter is drawn attacking. */
static int near_white_count(int action, int steps)
{
    Sim s;
    int hunter, prey;
    make_fight(&s, action, &hunter, &prey);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 16, 16, VIEW_W, VIEW_H);
    uint64_t ms = 0;
    scene_update(&sc, &s, 10, ms);
    for (int i = 0; i < steps; i++) {
        ms += 33u;
        scene_update(&sc, &s, 10, ms);
    }
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, ms, 0, 0);
    if (action == ACT_ATTACK) {
        CHECK(sc.poses[hunter].action == ACTION_ATTACK);
    }
    int white = 0;
    for (int i = 0; i < VIEW_W * VIEW_H; i++) {
        white += near_white(c.px[i]);
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
    return white;
}

/* A fight is drawn as the attack itself, not a mark: no red slash any more,
 * and at the bite (28 frames in: c 0.51) the victim flashes white. Biting or
 * resting beside it, nothing flashes. */
static void test_fight_draws_an_attack(void)
{
    int resting = near_white_count(ACT_REST, 28);
    int stalking = near_white_count(ACT_ATTACK, 5);
    int biting = near_white_count(ACT_ATTACK, 28);
    CHECK(near_white_count(ACT_BITE, 28) <= resting + 4); /* a bite is only ever a meal */
    CHECK(stalking <= resting + 4);
    CHECK(biting > resting + 20); /* the victim's whole body, near white */
    if (biting <= resting + 20) {
        printf("  white pixels: resting %d, stalking %d, biting %d\n", resting,
               stalking, biting);
    }
}

/* A world of bare soil with nobody in it, for placing creatures by hand. */
static void make_empty_sim(Sim *s, int w, int h)
{
    Settings set = day_settings();
    snprintf(set.brain_name, sizeof(set.brain_name), "script");
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    set.min_creatures = 0;
    set.veg_start_chance = 0.0f;
    CHECK(sim_init(s, &set, 7, w, h));
    for (int i = 0; i < w * h; i++) {
        s->world.terrain[i] = TERRAIN_SOIL;
    }
}

static void test_click_picks_within_two_cells(void)
{
    Sim s;
    make_empty_sim(&s, 32, 32);
    int near = pool_spawn(&s.pool, &s.world, 10, 10);
    int far = pool_spawn(&s.pool, &s.world, 13, 10);
    CHECK(near >= 0 && far >= 0);
    Inspect in = {0};

    /* On it. */
    scene_click(&in, &s, 10.5f, 10.5f);
    CHECK(in.on && inspect_creature(&in, &s) == &s.pool.items[near]);
    /* Two cells away, still it: the nearest wins over the one further off. */
    scene_click(&in, &s, 12.5f, 10.5f);
    CHECK(inspect_creature(&in, &s) == &s.pool.items[far]);
    scene_click(&in, &s, 8.5f, 10.5f);
    CHECK(inspect_creature(&in, &s) == &s.pool.items[near]);
    /* Three cells away from anyone: bare ground lets go. */
    scene_click(&in, &s, 7.5f, 10.5f);
    CHECK(!in.on && !in.following);
    sim_free(&s);
}

static void test_click_finds_across_the_wrapped_edge(void)
{
    Sim s;
    make_empty_sim(&s, 32, 32);
    int slot = pool_spawn(&s.pool, &s.world, 0, 0);
    CHECK(slot >= 0);
    Inspect in = {0};
    scene_click(&in, &s, 31.5f, 31.5f);
    CHECK(inspect_creature(&in, &s) == &s.pool.items[slot]);
    sim_free(&s);
}

static void test_follow_centres_on_the_creature(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    int slot = pool_spawn(&s.pool, &s.world, 20, 30);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Camera cam;
    camera_init(&cam, 64, 64, 64, 64);
    cam.zoom = CAMERA_CLOSE;
    Inspect in = {0};
    scene_click(&in, &s, 20.5f, 30.5f);
    CHECK(scene_follow(&sc, &cam, &in, &s, 0.0f) == &s.pool.items[slot]);
    CHECK(fabsf(cam.cx - 20.0f) < 0.01f && fabsf(cam.cy - 30.0f) < 0.01f);
    scene_free(&sc);
    sim_free(&s);
}

static void test_followed_creature_dies_camera_stays(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    int slot = pool_spawn(&s.pool, &s.world, 20, 30);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Camera cam;
    camera_init(&cam, 64, 64, 64, 64);
    cam.zoom = CAMERA_CLOSE;
    Inspect in = {0};
    scene_click(&in, &s, 20.5f, 30.5f);
    CHECK(scene_follow(&sc, &cam, &in, &s, 0.0f) != NULL);

    /* It dies, and a newborn takes its slot somewhere else: a different id, so
     * the camera must not fly off after the newborn. */
    pool_kill(&s.pool, &s.world, slot, &s.set, DEATH_WOUNDS);
    int newborn = pool_spawn(&s.pool, &s.world, 50, 5);
    CHECK(newborn == slot);
    s.tick++;
    scene_update(&sc, &s, 10, 0);
    CHECK(scene_follow(&sc, &cam, &in, &s, 0.0f) == NULL);
    CHECK(!in.following);
    CHECK(fabsf(cam.cx - 20.0f) < 0.01f && fabsf(cam.cy - 30.0f) < 0.01f);
    scene_free(&sc);
    sim_free(&s);
}

/* r: ids restart from 0, so the same id can come up on a stranger. */
static void test_new_world_lets_go(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    CHECK(pool_spawn(&s.pool, &s.world, 20, 30) >= 0);
    Inspect in = {0};
    scene_click(&in, &s, 20.5f, 30.5f);
    CHECK(in.following);
    CHECK(sim_reseed(&s, 9));
    for (int i = 0; i < 64 * 64; i++) {
        s.world.terrain[i] = TERRAIN_SOIL;
    }
    int stranger = pool_spawn(&s.pool, &s.world, 40, 40);
    CHECK(stranger >= 0);
    /* The danger itself: without letting go, the old id finds a stranger. */
    CHECK(inspect_creature(&in, &s) == &s.pool.items[stranger]);
    inspect_stop(&in);
    CHECK(inspect_creature(&in, &s) == NULL);
    CHECK(!in.on);
    sim_free(&s);
}

/* A glide over the world's edge: the camera moves one cell the short way. */
static void test_follow_across_the_edge_takes_the_short_way(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    int slot = pool_spawn(&s.pool, &s.world, 63, 10);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Camera cam;
    camera_init(&cam, 64, 64, 64, 64);
    cam.zoom = CAMERA_CLOSE;
    Inspect in = {0};
    scene_click(&in, &s, 63.5f, 10.5f);
    CHECK(scene_follow(&sc, &cam, &in, &s, 0.0f) != NULL);
    /* It steps to x = 0, the other side of the array. */
    s.world.occupant[world_idx(&s.world, 63, 10)] = -1;
    s.world.occupant[world_idx(&s.world, 0, 10)] = slot;
    s.pool.items[slot].x = 0;
    s.tick++;
    scene_update(&sc, &s, 10, 0);
    float before = cam.cx;
    for (int f = 0; f <= 10; f++) {
        CHECK(scene_follow(&sc, &cam, &in, &s, (float)f / 10.0f) != NULL);
        float moved = fabsf(cam.cx - before);
        /* Wrapped: 63.9 to 0.1 is a small step, not 63.8 cells. */
        if (moved > 32.0f) {
            moved = 64.0f - moved;
        }
        CHECK(moved < 0.5f);
        before = cam.cx;
    }
    scene_free(&sc);
    sim_free(&s);
}

static void test_layout_gives_the_panel_way_first(void)
{
    Layout l;
    scene_layout(&l, 1280, 720);
    CHECK(!l.too_small && l.has_panel);
    CHECK(l.view_x == 0 && l.view_y == SCENE_BAR_H);
    CHECK(l.view_w + SCENE_PANEL_W == 1280);
    CHECK(l.panel_x == l.view_w);
    /* The top line and the bar of buttons take 24 pixels each. */
    CHECK(SCENE_BAR_H == 24);
    CHECK(l.view_w == 1120);
    CHECK(l.view_h == 720 - 2 * SCENE_BAR_H);
    CHECK(l.view_h == 672);
    CHECK(l.help_y == 720 - SCENE_BAR_H);
    CHECK(l.panel_y == SCENE_BAR_H);

    /* Too narrow for both: the world takes the width. */
    scene_layout(&l, SCENE_MIN_W + SCENE_PANEL_W - 1, 720);
    CHECK(!l.too_small && !l.has_panel);
    CHECK(l.view_w == SCENE_MIN_W + SCENE_PANEL_W - 1);

    scene_layout(&l, SCENE_MIN_W - 1, 720);
    CHECK(l.too_small);
    CHECK(l.view_w == 0 && l.view_h == 0);
    scene_layout(&l, 1280, SCENE_MIN_H - 1);
    CHECK(l.too_small);
    /* Minimised: nothing at all. */
    scene_layout(&l, 0, 0);
    CHECK(l.too_small && l.view_w == 0 && l.view_h == 0);
}

/* FNV-1a, a simple hash: each pixel's bytes are mixed into a running number. */
static uint64_t hash_canvas(const Canvas *c)
{
    uint64_t h = 14695981039346656037u;
    for (int i = 0; i < c->w * c->h; i++) {
        for (int shift = 0; shift < 32; shift += 8) {
            h ^= (c->px[i] >> shift) & 0xFFu;
            h *= 1099511628211u;
        }
    }
    return h;
}

/*
 * The look at the four zoom levels. Pinned after Nicolas approved the look on
 * 2026-11-07; a change must be looked at by eye. Like SEED_7_AFTER_500 in
 * test_sim.c, a failure means the picture changed: look at it first, and only
 * then update the numbers, saying why in the commit. It also checks what is true
 * of any look: every pixel of the view was drawn (none keeps the magenta fill),
 * and the four zoom levels give four different pictures.
 */
static void test_known_world_pixels(void)
{
    Settings set = settings_default(); /* the real world, night and all */
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    Scene sc;
    CHECK(scene_init(&sc, &s));
    for (int t = 0; t < 300; t++) {
        sim_step(&s);
        scene_update(&sc, &s, 10, 0);
    }
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    uint32_t magenta = canvas_rgb(255, 0, 255);
    uint64_t hashes[CAMERA_ZOOMS];
    for (int level = 0; level < CAMERA_ZOOMS; level++) {
        cam.zoom = level;
        canvas_fill(&c, magenta);
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        hashes[level] = hash_canvas(&c);
        const char *out = getenv("VEREDAS_WRITE_PICTURES"); /* a folder, to look at */
        if (out != NULL) {
            char path[512];
            snprintf(path, sizeof(path), "%s/known-%d.ppm", out, level);
            CHECK(canvas_write_ppm(&c, path));
        }
        /* The pinned pictures are the public build's: a pack with frames of
         * its own (make CONTENT=...) draws its species differently, so only
         * the checks after the pin apply to it (test_content.c checks that the
         * pack's frames are the ones used). */
        bool pinned = content_get()->art_set_count == 0;
#ifndef _WIN32
        /* Linux only: the water and grass use sinf, whose last bits
         * may differ on another C library. Re-pinned on 2026-11-07: Far changed because a creature in deep sleep is now
         * drawn lying down; looked at by eye in the window and the lab.
         * Re-pinned again the same day: Far changed because creatures now
         * walk, run, breathe, graze and bite in cycles (the animation stage's
         * poses); Close and Normal kept their hashes. Looked at by eye.
         * Re-pinned for the attack: Far changed because its fights are now
         * drawn as the attack's first frame (this test's body clock stands at
         * 0) instead of a bite with a red slash over the victim; the attack
         * itself was looked at in the lab, frame by frame. Re-pinned when the
         * seasons' tuned settings were merged (bigger bites of leaves, fruit and
         * meat, slower ageing): creatures stand elsewhere at the two wider
         * levels; both pictures were saved and looked at. Re-pinned for the
         * minimum sleep (a sleep lasts at least 30 ticks): creatures stand
         * elsewhere at all but the closest level; looked at again. Re-pinned
         * for naps and hibernation (a nap lasts 10 ticks): Normal is back to
         * its picture from before the minimum sleep; the two wider levels
         * were looked at. Re-pinned for the plants' birth capacity, on by
         * default (2026-11-07): births differ, so creatures stand elsewhere at
         * all but the closest level; the three pictures were saved and looked
         * at, and drawing itself is unchanged (the lab's pin holds).
         * Re-pinned for a partner two steps away, on by default (2026-11-08):
         * births differ again, the same three levels; the four pictures were
         * written out and looked at, and the lab's pin holds. Re-pinned for
         * the honest plant ray and the fed sense (2026-11-09): one more brain
         * input changes every random genome, so creatures stand elsewhere at
         * the two wider levels; both pictures were written out and looked at.
         * Re-pinned for the territory drive at 0.15 (2026-11-09): fewer fights,
         * creatures elsewhere at the same two levels; both looked at again.
         * Re-pinned for days and night eyes (2026-11-09): every random genome
         * is re-rolled and sight fails in the dark, so creatures stand
         * elsewhere at the two wider levels. Drawing is unchanged (the lab's
         * pin holds); the pictures are looked at when night is drawn.
         * Re-pinned for the fight and family senses, the same day: brains
         * re-rolled again, creatures elsewhere at all but the closest level.
         * Re-pinned for calls: brains re-rolled once more, the same three
         * levels. Re-pinned for learning within a life: the two wider levels.
         * Re-pinned for bite strikes and hits of 15 (2026-11-10): fights end
         * sooner, creatures elsewhere at the two wider levels; drawing is
         * unchanged (the lab's pin holds).
         * Re-pinned for the weighted-chance choice and the sureness gene
         * (2026-11-12): every random genome is re-rolled and choices draw,
         * creatures elsewhere at the three wider levels; drawing unchanged.
         * Re-pinned for the fading view (2026-11-12): brains re-rolled for the
         * new senses, the same three levels. Re-pinned for the remembered
         * meal place, a gene and five senses: the two wider levels.
         * Re-pinned for the founder instinct, a hidden layer of 10 and a
         * starting spread of 0.5: the three wider levels.
         * Re-pinned when the last eleven species' frames were merged in
         * (2026-11-12): animals drawn from frames at the far level; the lab's
         * pin holds.
         * Re-pinned when every body was drawn from its frames, parts or not
         * (2026-11-12): small animals with a part gene, skeleton bodies
         * before, are frames now at the two middle levels; both pictures
         * were written out and compared with the old ones.
         * Re-pinned for the first painted parts (2026-11-13): an otter with
         * plates at the far middle level; written out and looked at (a
         * small wolf's fin, pinned for an hour, was taken out the same day:
         * swimming bodies keep their own body). Re-pinned when the otter's
         * parts were generated from its frames instead of painted: the same
         * otter, its shell a darker back; looked at. Re-pinned when every
         * species got generated parts, the head found by its shape for the
         * horn and the shell kept behind it (2026-11-13): a horn tip at the
         * near middle level, shells and horns on several animals at the far
         * middle level; both pictures written out and compared with the old
         * ones. Re-pinned for medium parts the same day: one animal with a
         * medium gene at the far middle level wears a thinner shell; looked
         * at. Re-pinned for the sea (rules 2, 2026-11-18): founders drawn
         * and placed by body, sea animals on deep water; every level moves.
         * Re-pinned for the surface look of sea animals (levels step 1,
         * 2026-11-20): no shadow, no walking bob, a sway, their pixels mixed
         * with the water; the three map levels move, the World zoom does not.
         * Old and new pictures written out and compared side by side.
         * Re-pinned for the air (rules 3, 2026-11-21): the wing gene and four
         * more senses re-roll every genome, flyers go up and are drawn
         * raised over everything with a small shadow; every level moves.
         * Written out (VEREDAS_WRITE_PICTURES) and looked at. Re-pinned
         * for fish (rules 4, 2026-11-22): another world, and shoals glitter
         * on deep water; old and new written out and compared side by side.
         * Re-pinned for the strike from the air that reaches ahead (rules 5,
         * 2026-11-23): another world, the same drawing; 4 to 9 % of pixels
         * moved, old and new compared side by side. Re-pinned for a flyer
         * that sees the cell below it (rules 6, 2026-11-23): another world,
         * the same drawing; 4 to 9 % of pixels moved, old and new compared
         * side by side. Re-pinned for the water's waves fitted to the world
         * (2026-11-27): a whole number of them across its width and height,
         * so the stripes meet where the world wraps; on this 64-cell world
         * 0.07 becomes 0.0675 a pixel. Only water moved, its stripes' edges
         * by a pixel or two (the World zoom not at all); old and new written
         * out and compared side by side with the changed pixels marked.
         * Re-pinned for health that grows with the body (rules 7,
         * 2026-11-27): another world, the same drawing, every zoom moved
         * (0.5 to 3 % of pixels); old and new compared side by side.
         * Again for dives that strike harder to match (dive_strike_bonus 9,
         * 2026-11-28): another world, the same drawing; compared side by
         * side. Re-pinned for the meaningful lives drawing (A2, 2026-12-01):
         * the same world; resting bodies breathe a pixel down, a meal starts
         * at its first frame and a turn glances the other way, 0.5 to 2 % of
         * pixels; old and new written out and compared side by side.
         * Re-pinned for the steady gene (rules 8, 2026-12-01): another
         * world, the same drawing, 5 to 10 % of pixels moved; old and new
         * compared side by side. Again for the walking search (rules 9, the
         * same day): another world, the same drawing; compared side by side.
         * And for courtship (rules 10, the same day), and the new senses
         * (rules 11, the same day), and day and night (rules 12,
         * 2026-12-03), the same way. Far re-pinned again when main's every
         * third pose at Far (the smooth window) was merged in, 2026-12-03:
         * 52 of 57,600 pixels; compared side by side. Re-pinned for noticing
         * attacks (rules 13, 2026-12-04): another world, the same drawing; old
         * and new compared side by side. Re-pinned for longer fights (rules
         * 14, 2026-12-04): another world, the same drawing (no drawing code
         * changed since rules 13's pin); 7 to 11 % of pixels moved, all of
         * them animals; old and new written out and compared side by side.
         * Again the same day for the territorial warning, faster healing and the
         * stoop that grips and the sea
         * hunter's jaws:
         * another world, no drawing file changed; not compared side by side.
         * Re-pinned for the fight on screen (the longer fights plan, Tasks 5
         * and 6, 2026-12-05): the same world, drawn with falling bodies and
         * engaged animals in their stance, facing each other; a few dozen
         * pixels at zooms 0 to 2, all of them animals; old and new written out
         * and compared side by side. Rules 15 (2026-12-08, room for animals
         * 0.45): another world, under half the animals; no drawing file
         * changed; not compared side by side. Soaring (2026-12-09): flyers
         * move faster in the air, another world; no drawing file changed.
         * Movement that reads (the engaging-animals plan, step 1,
         * 2026-12-11): the same world; at Normal one small dark animal is
         * drawn a little bigger (no standing body under 8 grid pixels), 56
         * pixels; the other zooms unchanged; old and new written out and
         * compared side by side. The body tells the story (step 2,
         * 2026-12-12): the same world; hungry, hurt, old and young animals
         * in their postures, a courting pair standing to each other; 0.1 to
         * 2 % of pixels, all of them animals; old and new written out and
         * compared side by side with the changed pixels marked. The herd
         * (rules 16), merged after it: another world; no drawing file changed.
         * The leftover step on by default (rules 17, 2026-12-12): another
         * world; no drawing file changed. The held goal (rules 18,
         * 2026-12-13): another world; no drawing file changed. The season
         * routes (rules 19, 2026-12-13), and fear passed on only by a
         * relative seen running: another world; no drawing file changed.
         * Stillness hides and the surprise strike (rules 20, 2026-12-15):
         * another world; no drawing file changed. The quarry (rules 21,
         * 2026-12-15): another world; no drawing file changed. The steadier
         * facing (2026-12-17): the same world; a few animals face another
         * way (facing from their last steps, held a moment), 259 pixels at
         * Close and 22 at Detail; old and new written out and compared side
         * by side. The same-species rule on by default (rules 23,
         * 2026-12-18): another world; no drawing file changed. Every size
         * drawn as its own animal (2026-12-25): the same world; a small
         * armadillo is a small rhino or elephant, a large elephant a large
         * armadillo, 364 pixels at Far; compared side by side. The child is
         * its mother's animal (rules 25, 2026-12-25): another world; no
         * drawing file changed. */
        static const uint64_t EXPECTED[CAMERA_ZOOMS] = {
            0x74ab29337a77fec3u, 0xb55bffc459c622b1u,
            0xffed11ad9f4d5508u, 0x3bdf41f3dcf28920u,
        };
        if (pinned && hashes[level] != EXPECTED[level]) {
            printf("level %d: 0x%llxu\n", level,
                   (unsigned long long)hashes[level]);
        }
        CHECK(!pinned || hashes[level] == EXPECTED[level]);
#else
        (void)pinned;
#endif
        int left = 0;
        for (int i = 0; i < VIEW_W * VIEW_H; i++) {
            left += c.px[i] == magenta;
        }
        CHECK(left == 0);
    }
    for (int a = 0; a < CAMERA_ZOOMS; a++) {
        for (int b = a + 1; b < CAMERA_ZOOMS; b++) {
            CHECK(hashes[a] != hashes[b]);
        }
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* The ground is kept between frames: it must come back when, and only when,
 * something it shows has changed. */
static void test_ground_layer_refreshes_when_it_should(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    uint64_t first = hash_canvas(&c);

    /* Same tick, same view: not drawn again, so a change does not show yet. In
     * the real program the world cannot change without a tick. */
    for (int i = 0; i < 64 * 64; i++) {
        s.world.terrain[i] = TERRAIN_WATER;
    }
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    CHECK(hash_canvas(&c) == first);

    /* A tick shows it. */
    s.tick++;
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    uint64_t water0 = hash_canvas(&c);
    CHECK(water0 != first);
    /* The next picture of the water. */
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, SCENE_DRIFT_MS, 0, 0, 0);
    CHECK(hash_canvas(&c) != water0);
    /* Moving or zooming the camera. */
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    CHECK(hash_canvas(&c) == water0);
    cam.zoom = CAMERA_FAR;
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    CHECK(hash_canvas(&c) != water0);
    cam.zoom = CAMERA_NORMAL;
    /* A smaller view, then the frame is whatever size it is. */
    camera_resize(&cam, VIEW_W / 2, VIEW_H / 2);
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    CHECK(sc.ground.w == VIEW_W / 2);
    /* r: the same tick number on a new world. */
    camera_resize(&cam, VIEW_W, VIEW_H);
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    for (int i = 0; i < 64 * 64; i++) {
        s.world.terrain[i] = TERRAIN_ROCK;
    }
    scene_reset(&sc);
    scene_update(&sc, &s, 10, 0);
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    CHECK(hash_canvas(&c) != water0);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* When only the water's clock moves, the layer redraws only the cells with
 * water or rain: the picture must be the one a whole redraw would give. */
static void test_water_only_redraw_matches_whole(void)
{
    Settings set = day_settings();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    for (int t = 0; t < 50; t++) {
        sim_step(&s);
    }
    /* Rain on some cells, so dry land with rain is redrawn too. */
    for (int i = 0; i < 64 * 32; i += 7) {
        s.world.rain[i] = 1.0f;
    }
    Canvas a, b;
    CHECK(canvas_init(&a, VIEW_W, VIEW_H));
    CHECK(canvas_init(&b, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    for (int level = 0; level < CAMERA_ZOOMS; level++) {
        cam.zoom = level;
        Scene partly, whole_scene;
        CHECK(scene_init(&partly, &s));
        CHECK(scene_init(&whole_scene, &s));
        scene_update(&partly, &s, 10, 0);
        scene_update(&whole_scene, &s, 10, 0);
        scene_draw_world(&partly, &a, &cam, &s, 0.5f, 0, 1000, 0, 0);
        scene_draw_world(&partly, &a, &cam, &s, 0.5f, SCENE_DRIFT_MS, 1000, 0, 0);
        scene_draw_world(&whole_scene, &b, &cam, &s, 0.5f, SCENE_DRIFT_MS, 1000, 0, 0);
        CHECK(hash_canvas(&a) == hash_canvas(&b));
        scene_free(&partly);
        scene_free(&whole_scene);
    }
    canvas_free(&a);
    canvas_free(&b);
    sim_free(&s);
}

/* Counts pixels in the box (x, y, w, h) that are not `colour`. */
static int count_not(const Canvas *c, int x, int y, int w, int h, uint32_t colour)
{
    int n = 0;
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) {
            n += c->px[j * c->w + i] != colour;
        }
    }
    return n;
}

/* A sim with one recorded family, lineage 5, of one creature, sampled twice. */
static int make_one_family(Sim *s, Families *f, float size_gene, float grown)
{
    make_empty_sim(s, 32, 32);
    int slot = pool_spawn(&s->pool, &s->world, 5, 5);
    s->pool.items[slot].genome.g[GENE_SIZE] = size_gene;
    s->pool.items[slot].genome.g[GENE_HUE] = 0.3f;
    s->pool.items[slot].grown = grown;
    s->pool.items[slot].lineage = 5;
    CHECK(family_init(f, s->pool.capacity));
    family_update(f, s);
    s->tick = f->next_tick;
    family_update(f, s);
    return slot;
}

static void test_strip_and_enlarged_bodies(void)
{
    Sim s;
    Families f;
    int slot = make_one_family(&s, &f, 1.0f, 0.0f);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    uint32_t magenta = canvas_rgb(255, 0, 255);
    const int cw = SCENE_STRIP_CELL_W, ch = SCENE_STRIP_CELL_H;

    /* Two samples: two cells side by side, each a body on its ground. */
    canvas_fill(&c, magenta);
    scene_draw_strip(&sc, &c, &f, 5, 0, 0, SCENE_PANEL_W);
    CHECK(count_not(&c, 0, 0, cw, ch, magenta) == cw * ch);
    CHECK(count_not(&c, cw, 0, cw, ch, magenta) == cw * ch);
    CHECK(count_not(&c, 2 * cw, 0, cw, ch, magenta) == 0);
    CHECK(count_not(&c, 0, ch, cw, ch, magenta) == 0);
    /* A strip one cell wide puts the second body on the next row. */
    canvas_fill(&c, magenta);
    scene_draw_strip(&sc, &c, &f, 5, 0, 0, cw);
    CHECK(count_not(&c, cw, 0, cw, ch, magenta) == 0);
    CHECK(count_not(&c, 0, ch, cw, ch, magenta) == cw * ch);
    /* No record of this family: nothing drawn, no crash. */
    canvas_fill(&c, magenta);
    scene_draw_strip(&sc, &c, &f, 77, 0, 0, VIEW_W);
    scene_draw_strip(&sc, &c, &f, FAMILY_NONE, 0, 0, VIEW_W);
    CHECK(count_not(&c, 0, 0, VIEW_W, VIEW_H, magenta) == 0);

    /* Enlarged: the followed creature on its ground, filling exactly its box. */
    canvas_fill(&c, magenta);
    scene_draw_followed(&sc, &c, &s, &s.pool.items[slot], 0, 10, 10);
    CHECK(count_not(&c, 10, 10, SCENE_ENLARGED_W, SCENE_ENLARGED_H, magenta) ==
          SCENE_ENLARGED_W * SCENE_ENLARGED_H);
    CHECK(count_not(&c, 0, 0, VIEW_W, VIEW_H, magenta) ==
          SCENE_ENLARGED_W * SCENE_ENLARGED_H);
    /* Enlarged, from a family's newest sample: the same box. */
    FamilySample out[FAMILY_STRIP];
    int n = family_strip(&f, 5, out);
    CHECK(n == 2);
    canvas_fill(&c, magenta);
    scene_draw_sample(&sc, &c, &out[n - 1], 5, 0, 0, 0);
    CHECK(count_not(&c, 0, 0, VIEW_W, VIEW_H, magenta) ==
          SCENE_ENLARGED_W * SCENE_ENLARGED_H);
    /* The strip's bodies are this family's species, in its colour: some pixel
     * of the first body is one of the palette's body colours. */
    canvas_fill(&c, magenta);
    scene_draw_strip(&sc, &c, &f, 5, 0, 0, SCENE_PANEL_W);
    BodyTraits r = species_round(&out[0].traits);
    SpritePalette pal;
    sprite_palette(&pal, species_pick(5, species_role(&r)), out[0].hue);
    int coloured = 0;
    for (int j = 0; j < ch; j++) {
        for (int i = 0; i < cw; i++) {
            for (int k = INK_DEEP; k <= INK_BELLY; k++) {
                coloured += c.px[j * VIEW_W + i] == pal.ink[k];
            }
        }
    }
    CHECK(coloured > 0);
    canvas_free(&c);
    family_free(&f);
    scene_free(&sc);
    sim_free(&s);
}

/* How many pixels of the box (x, y, w, h) have one of the species' body colours
 * at this hue. */
static int species_pixels(const Canvas *c, int species, float hue, int x, int y, int w,
                          int h)
{
    SpritePalette pal;
    sprite_palette(&pal, species, hue);
    int n = 0;
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) {
            for (int k = INK_DEEP; k <= INK_BELLY; k++) {
                n += c->px[j * c->w + i] == pal.ink[k];
            }
        }
    }
    return n;
}

/* An armoured family grown large shows elephants or rhinos in the world; its
 * strip must too, not the armadillo a middling size would pick. One rule for
 * both: sprite_body's. */
static void test_strip_shows_the_family_species(void)
{
    Sim s;
    make_empty_sim(&s, 32, 32);
    int slot = pool_spawn(&s.pool, &s.world, 5, 5);
    Creature *cr = &s.pool.items[slot];
    cr->genome.g[GENE_ARMOUR] = 1.0f;
    cr->genome.g[GENE_MEAT] = 0.0f;
    cr->genome.g[GENE_SWIM] = 0.0f;
    cr->genome.g[GENE_HUE] = 0.3f;
    cr->grown = 6.0f;
    cr->lineage = 5;
    int living = sprite_body(cr, &s.set, SPRITE_BASE_NORMAL).species;
    CHECK(SPECIES[living].role == ROLE_ARMOURED);
    CHECK(living != SPECIES_ARMADILLO); /* too large for one */
    Families f;
    CHECK(family_init(&f, s.pool.capacity));
    family_update(&f, &s);
    FamilySample out[FAMILY_STRIP];
    CHECK(family_strip(&f, 5, out) == 1);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    scene_draw_strip(&sc, &c, &f, 5, 0, 0, SCENE_PANEL_W);
    int cw = SCENE_STRIP_CELL_W, ch = SCENE_STRIP_CELL_H;
    CHECK(species_pixels(&c, living, out[0].hue, 0, 0, cw, ch) > 0);
    CHECK(species_pixels(&c, SPECIES_ARMADILLO, out[0].hue, 0, 0, cw, ch) == 0);
    canvas_free(&c);
    scene_free(&sc);
    family_free(&f);
    sim_free(&s);
}

/* The enlarged view is alive: the same body at two moments breathes and
 * blinks, so its pixels differ. Followed or a family's sample, both. */
static void test_enlarged_body_moves(void)
{
    Sim s;
    Families f;
    int slot = make_one_family(&s, &f, 0.5f, 0.0f);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Canvas a, b;
    CHECK(canvas_init(&a, SCENE_ENLARGED_W, SCENE_ENLARGED_H));
    CHECK(canvas_init(&b, SCENE_ENLARGED_W, SCENE_ENLARGED_H));
    bool followed_moved = false, sample_moved = false;
    FamilySample out[FAMILY_STRIP];
    int n = family_strip(&f, 5, out);
    CHECK(n > 0);
    for (uint64_t t = 100; t < 3000; t += 100) {
        scene_draw_followed(&sc, &a, &s, &s.pool.items[slot], 0, 0, 0);
        scene_draw_followed(&sc, &b, &s, &s.pool.items[slot], t, 0, 0);
        followed_moved = followed_moved || hash_canvas(&a) != hash_canvas(&b);
        scene_draw_sample(&sc, &a, &out[n - 1], 5, 0, 0, 0);
        scene_draw_sample(&sc, &b, &out[n - 1], 5, t, 0, 0);
        sample_moved = sample_moved || hash_canvas(&a) != hash_canvas(&b);
    }
    CHECK(followed_moved);
    CHECK(sample_moved);
    canvas_free(&a);
    canvas_free(&b);
    scene_free(&sc);
    family_free(&f);
    sim_free(&s);
}

/* The largest body fits the enlarged box whole: it drops to scale 1 rather
 * than being cut, so the sky round its edges and above it stays sky. */
static void test_big_body_fits_the_enlarged_box(void)
{
    Sim s;
    make_empty_sim(&s, 32, 32);
    int slot = pool_spawn(&s.pool, &s.world, 5, 5);
    Creature *cr = &s.pool.items[slot];
    cr->genome.g[GENE_ARMOUR] = 1.0f;
    cr->genome.g[GENE_SIZE] = 1.0f;
    cr->grown = 20.0f;
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Canvas c;
    CHECK(canvas_init(&c, SCENE_ENLARGED_W, SCENE_ENLARGED_H));
    scene_draw_followed(&sc, &c, &s, cr, 0, 0, 0);
    uint32_t sky = ground_strip_sky();
    CHECK(count_not(&c, 0, 0, SCENE_ENLARGED_W, 1, sky) == 0);  /* the top row */
    /* Above the ground and a shadow's height over it, at scale 2 or 1. */
    int above_ground = SCENE_ENLARGED_H - GROUND_STRIP_ROWS * 2 - 8;
    CHECK(count_not(&c, 0, 0, 1, above_ground, sky) == 0);     /* the left column */
    CHECK(count_not(&c, SCENE_ENLARGED_W - 1, 0, 1, above_ground, sky) == 0);
    /* And it is there at all. */
    CHECK(count_not(&c, 0, 0, SCENE_ENLARGED_W, above_ground, sky) > 100);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* The panel's bottom part: the strip goes first when there is not room. */
static void test_layout_family_area(void)
{
    Layout l;
    scene_layout(&l, 1280, 720);
    CHECK(l.show_enlarged && l.show_strip);
    CHECK(l.panel_rows == (720 - 2 * SCENE_BAR_H) / FONT_H - l.family_rows);
    CHECK(l.family_y == l.panel_y + l.panel_rows * FONT_H);

    /* Lower and lower: the strip goes, then the enlarged view. */
    bool lost_strip = false, lost_enlarged = false;
    for (int h = 720; h >= SCENE_MIN_H; h -= FONT_H) {
        scene_layout(&l, 1280, h);
        CHECK(l.panel_rows >= 0);
        CHECK(l.panel_y + (l.panel_rows + l.family_rows) * FONT_H <= h - SCENE_BAR_H);
        if (!l.show_strip) {
            lost_strip = true;
        }
        if (!l.show_enlarged) {
            lost_enlarged = true;
            CHECK(lost_strip);
            CHECK(!l.show_strip);
        }
    }
    CHECK(lost_strip && lost_enlarged);
}

/* A dead world with records set by hand, so its text depends on nothing else. */
static void make_dead_world(Sim *s)
{
    make_empty_sim(s, 64, 64);
    s->seed = 0x2a;
    s->tick = 12345;
    /* The year these dates were written for, so the text does not move with
     * the default year. */
    s->set.ticks_per_year = 100;
    s->records = (WorldRecords){
        .peak_population = 1234,
        .oldest_id = 77,
        .oldest_age = 4567,
        .largest_id = 88,
        .largest_size = 1.5f,
        .ended_at = 12345,
    };
}

static bool lines_hold(char lines[][APP_OVER_COLS], int n, const char *piece)
{
    for (int i = 0; i < n; i++) {
        if (strstr(lines[i], piece) != NULL) {
            return true;
        }
    }
    return false;
}

static void test_game_over_text(void)
{
    Sim s;
    make_dead_world(&s);
    char lines[APP_OVER_LINES][APP_OVER_COLS];
    int n = app_game_over_lines(&s, lines);
    CHECK(n == APP_OVER_LINES);
    CHECK(lines_hold(lines, n, "year 123"));  /* 12,345 ticks at 100 a year */
    CHECK(lines_hold(lines, n, "0x2a"));
    CHECK(lines_hold(lines, n, "1,234"));
    CHECK(lines_hold(lines, n, "#77"));
    CHECK(lines_hold(lines, n, "45.6 y"));
    CHECK(lines_hold(lines, n, "#88"));
    CHECK(lines_hold(lines, n, "1.50"));

    /* A world where nobody ever lived has no one to name. */
    s.records = (WorldRecords){0};
    n = app_game_over_lines(&s, lines);
    CHECK(lines_hold(lines, n, "nobody"));
    CHECK(!lines_hold(lines, n, "#"));
    sim_free(&s);
}

/* The biggest numbers a record can hold still fit, whole and ended. */
static void test_game_over_text_longest(void)
{
    Sim s;
    make_dead_world(&s);
    s.seed = UINT64_MAX;
    s.tick = UINT64_MAX;
    s.records.ended_at = UINT64_MAX;
    s.records.peak_population = 2147483647;
    s.records.oldest_id = UINT32_MAX;
    s.records.oldest_age = UINT32_MAX;
    s.records.largest_id = UINT32_MAX;
    s.records.largest_size = 1e9f;
    char lines[APP_OVER_LINES][APP_OVER_COLS];
    int n = app_game_over_lines(&s, lines);
    for (int i = 0; i < n; i++) {
        CHECK(strlen(lines[i]) < APP_OVER_COLS - 1); /* nothing was cut */
    }
    sim_free(&s);
}

/* The screen's picture, pinned as test_known_world_pixels is. Re-pinned
 * 2026-11-14: the text in the new proportional font (text.h). */
static void test_scene_game_over(void)
{
    static const uint64_t EXPECTED = 0x14fc2bdfcbdeff4du;
    Sim s;
    make_dead_world(&s);
    Canvas c;
    CHECK(canvas_init(&c, 640, 360));
    canvas_fill(&c, canvas_rgb(255, 0, 255));
    scene_draw_game_over(&c, &s, "n new world | q quit", 10, 20, 620, 330);
    uint64_t h = hash_canvas(&c);
    if (h != EXPECTED) {
        printf("game over: 0x%llxu\n", (unsigned long long)h);
    }
    CHECK(h == EXPECTED);
    /* Outside the area it was given, nothing is touched. */
    CHECK(c.px[0] == canvas_rgb(255, 0, 255));
    CHECK(c.px[640 * 359 + 639] == canvas_rgb(255, 0, 255));

    /* A view too small for it: cut, and never outside. */
    canvas_fill(&c, canvas_rgb(255, 0, 255));
    scene_draw_game_over(&c, &s, "n new world", 10, 20, 40, 30);
    CHECK(c.px[640 * 20 + 9] == canvas_rgb(255, 0, 255));
    CHECK(c.px[640 * 19 + 10] == canvas_rgb(255, 0, 255));
    CHECK(c.px[640 * 20 + 50] == canvas_rgb(255, 0, 255));
    CHECK(c.px[640 * 50 + 10] == canvas_rgb(255, 0, 255));
    canvas_free(&c);
    sim_free(&s);
}

/* One soil cell's look, at the closest zoom and the furthest. */
static uint64_t soil_picture(Scene *sc, Sim *s, Canvas *c, Camera *cam, int level,
                             float water, float rain)
{
    for (int i = 0; i < 64 * 64; i++) {
        s->world.terrain[i] = TERRAIN_SOIL;
        s->world.fertility[i] = 0.5f;
        s->world.veg[i] = 0;
        s->world.carrion[i] = 0.0f;
        s->world.water[i] = water;
        s->world.rain[i] = rain;
    }
    cam->zoom = level;
    s->tick++;
    /* The soil's colours follow the world within a second of window time; a
     * reset draws the ground afresh at once. */
    scene_reset(sc);
    scene_draw_world(sc, c, cam, s, 0.0f, 0, 0, 0, 0);
    return hash_canvas(c);
}

static void test_ground_shows_water_and_rain(void)
{
    Settings set = day_settings();
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    Sim s;
    CHECK(sim_init(&s, &set, 1, 64, 64));
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    /* At every zoom, so no drawing path forgets one of them. */
    for (int level = 0; level < CAMERA_ZOOMS; level++) {
        uint64_t dry = soil_picture(&sc, &s, &c, &cam, level, 0.0f, 0.0f);
        uint64_t wet = soil_picture(&sc, &s, &c, &cam, level, 1.0f, 0.0f);
        uint64_t rainy = soil_picture(&sc, &s, &c, &cam, level, 1.0f, 1.0f);
        CHECK(dry != wet);
        CHECK(rainy != wet);
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* A world of one terrain, every cell under this much snow, at Normal zoom. */
static void snow_picture(Scene *sc, Sim *s, Canvas *c, Camera *cam, int terrain,
                         float snow)
{
    for (int i = 0; i < 64 * 64; i++) {
        s->world.terrain[i] = (uint8_t)terrain;
        s->world.fertility[i] = 0.5f;
        s->world.veg[i] = 0;
        s->world.carrion[i] = 0.0f;
        s->world.water[i] = 0.5f;
        s->world.rain[i] = 0.0f;
        s->world.snow[i] = snow;
    }
    cam->zoom = CAMERA_NORMAL;
    s->tick++;
    scene_reset(sc); /* the soil's colours at once, not within a second */
    scene_draw_world(sc, c, cam, s, 0.0f, 0, 0, 0, 0);
}

/* How many pixels have every channel at 200 or more, and the mean brightness. */
static int white_pixels(const Canvas *c, float *mean)
{
    int n = 0;
    double sum = 0.0;
    for (int i = 0; i < c->w * c->h; i++) {
        uint32_t p = c->px[i];
        uint32_t r = (p >> 16) & 0xFFu, g = (p >> 8) & 0xFFu, b = p & 0xFFu;
        n += r >= 200u && g >= 200u && b >= 200u;
        sum += (double)(r + g + b) / 3.0;
    }
    *mean = (float)(sum / (double)(c->w * c->h));
    return n;
}

static void test_snow_whitens_ground(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    /* The ground alone: a pack's props (props.h) include white daisies,
     * which would count as snow here. */
    sc.prop_art = NULL;
    sc.prop_count = 0;
    scene_update(&sc, &s, 10, 0);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    float mean_bare, mean_half, mean_full;
    /* The whole view is cells of the same soil, so the view stands for a cell. */
    snow_picture(&sc, &s, &c, &cam, TERRAIN_SOIL, 0.0f);
    CHECK(white_pixels(&c, &mean_bare) == 0);
    snow_picture(&sc, &s, &c, &cam, TERRAIN_SOIL, 1.0f);
    CHECK(white_pixels(&c, &mean_full) * 10 >= VIEW_W * VIEW_H * 9);
    snow_picture(&sc, &s, &c, &cam, TERRAIN_SOIL, 0.5f);
    white_pixels(&c, &mean_half);
    CHECK(mean_bare < mean_half && mean_half < mean_full);
    /* Snow lies on soil only. */
    const int others[2] = {TERRAIN_WATER, TERRAIN_ROCK};
    for (int k = 0; k < 2; k++) {
        snow_picture(&sc, &s, &c, &cam, others[k], 0.0f);
        uint64_t bare = hash_canvas(&c);
        snow_picture(&sc, &s, &c, &cam, others[k], 1.0f);
        CHECK(hash_canvas(&c) == bare);
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* One picture of a world of soil, every cell the same but its temperature, with
 * one creature in the middle. Says how many pixels wear the creature's colour. */
static uint64_t region_picture(Scene *sc, Sim *s, Canvas *c, Camera *cam,
                               int level, float temperature, int creature,
                               int *creature_pixels)
{
    for (int i = 0; i < 64 * 64; i++) {
        s->world.terrain[i] = TERRAIN_SOIL;
        s->world.fertility[i] = 0.5f;
        s->world.veg[i] = 0;
        s->world.carrion[i] = 0.0f;
        s->world.water[i] = 0.5f;
        s->world.rain[i] = 0.0f;
        s->world.temperature[i] = temperature;
    }
    cam->zoom = level;
    s->tick++;
    scene_reset(sc); /* the soil's colours at once, not within a second */
    scene_update(sc, s, 10, 0);
    scene_draw_world(sc, c, cam, s, 0.0f, 0, 0, 0, 0);
    const Creature *cr = &s->pool.items[creature];
    /* The World zoom's square is today's colour; the other zooms draw the body
     * in its palette, whose body colours are counted. */
    Colour colour = palette_creature(cr->genome.g[GENE_HUE],
                                     render_meat_share(cr->level));
    SpritePalette pal;
    sprite_palette(&pal, sprite_body(cr, &s->set, SPRITE_BASE_NORMAL).species,
                   cr->genome.g[GENE_HUE]);
    uint32_t body[INK_BELLY - INK_DEEP + 3];
    int kinds = 0;
    body[kinds++] = canvas_rgb(colour.r, colour.g, colour.b);
    for (int k = INK_DEEP; k <= INK_BELLY; k++) {
        body[kinds++] = pal.ink[k];
    }
    /* And its outline: a small body at Far drawn from a pack's frames (make
     * CONTENT=...), a young one most of all, is all silhouette edge. */
    body[kinds++] = pal.ink[INK_OUTLINE];
    *creature_pixels = 0;
    for (int i = 0; i < VIEW_W * VIEW_H; i++) {
        for (int k = 0; k < kinds; k++) {
            if (c->px[i] == body[k]) {
                *creature_pixels += 1;
                break;
            }
        }
    }
    return hash_canvas(c);
}

/* The same ground in two regions looks different, at every zoom, and the
 * creature standing on it is drawn exactly the same. */
static void test_region_tint(void)
{
    Settings set = day_settings();
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    Sim s;
    CHECK(sim_init(&s, &set, 1, 64, 64));
    /* Spawning refuses water and rock, so the cell must be soil first, or the
     * -1 it returns would be used as an index below. */
    s.world.terrain[world_idx(&s.world, 32, 32)] = TERRAIN_SOIL;
    int creature = pool_spawn(&s.pool, &s.world, 32, 32);
    CHECK(creature >= 0);
    if (creature < 0) {
        sim_free(&s);
        return;
    }
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    /* 0.1 is below region_cold_below; 0.45 with water 0.5 is temperate. The
     * checks after each picture make sure the test asks what it means to. */
    for (int level = 0; level < CAMERA_ZOOMS; level++) {
        int cold_pixels, mild_pixels;
        uint64_t cold = region_picture(&sc, &s, &c, &cam, level, 0.1f, creature,
                                       &cold_pixels);
        CHECK(climate_region(&s.world, 0, &s.set) == REGION_COLD);
        uint64_t mild = region_picture(&sc, &s, &c, &cam, level, 0.45f, creature,
                                       &mild_pixels);
        CHECK(climate_region(&s.world, 0, &s.set) == REGION_TEMPERATE);
        CHECK(cold != mild);
        CHECK(cold_pixels > 0);
        CHECK(cold_pixels == mild_pixels);
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* Streaks must move, or rain reads as a stain on the ground. */
static void test_rain_falls_from_frame_to_frame(void)
{
    uint16_t a[16], b[16];
    tiles_build(a, TILE_RAIN, 0, 16, 0);
    tiles_build(b, TILE_RAIN, 0, 16, 1);
    CHECK(memcmp(a, b, sizeof(a)) != 0);
    int pixels = 0;
    for (int j = 0; j < 16; j++) {
        pixels += a[j] != 0;
    }
    CHECK(pixels > 0);
}

/* A creature placed by hand on soil at (x, y), made large by growth. */
static int place_body(Sim *s, int x, int y, float grown)
{
    s->world.terrain[world_idx(&s->world, x, y)] = TERRAIN_SOIL;
    int slot = pool_spawn(&s->pool, &s->world, x, y);
    CHECK(slot >= 0);
    if (slot >= 0) {
        s->pool.items[slot].grown = grown;
        /* Nobody's child, as pool_spawn leaves it to the caller to say. */
        s->pool.items[slot].tally.flags |= TALLY_FOUNDER;
        /* Not a newborn, drawn at full size. The drawing side takes the
         * birth tick as tick - age, never below 0, so the clock must be past
         * the age too. */
        s->pool.items[slot].age = 1000;
        s->tick = s->tick > 2000 ? s->tick : 2000;
        /* Well fed and unhurt, so it stands as drawn: a hungry or hurt body
         * stands lower (the engaging-animals plan, step 2), and a giant's
         * health and energy needs grow with it. */
        Creature *c = &s->pool.items[slot];
        c->health = creature_max_health(c, &s->set);
        c->energy = 2.0f * creature_mate_needs(c, &s->set);
    }
    return slot;
}

/*
 * Draws the world with nobody in it and again with one body, into a canvas
 * with a border of `border` pixels round the view, and gives the box (in
 * canvas pixels) holding every pixel that changed. False when nothing did.
 * art false draws every body from its skeleton, as --no-art does.
 */
typedef struct {
    int left, top, right, bottom; /* right and bottom are the last pixels */
} Box;

static bool changed_box(Sim *s, int slot, Camera *cam, int border, bool art,
                        Box *out)
{
    Scene sc;
    CHECK(scene_init(&sc, s));
    sprite_cache_set_art(&sc.sprites, art);
    Canvas a, b;
    CHECK(canvas_init(&a, cam->view_w + 2 * border, cam->view_h + 2 * border));
    CHECK(canvas_init(&b, cam->view_w + 2 * border, cam->view_h + 2 * border));
    uint32_t magenta = canvas_rgb(255, 0, 255);
    canvas_fill(&a, magenta);
    canvas_fill(&b, magenta);
    /* Without: the body is taken away for the first picture, then put back. */
    s->pool.items[slot].alive = false;
    scene_update(&sc, s, 10, 0);
    scene_draw_world(&sc, &a, cam, s, 0.0f, 0, 0, border, border);
    s->pool.items[slot].alive = true;
    scene_update(&sc, s, 10, 0);
    scene_draw_world(&sc, &b, cam, s, 0.0f, 0, 0, border, border);
    *out = (Box){a.w, a.h, -1, -1};
    for (int y = 0; y < a.h; y++) {
        for (int x = 0; x < a.w; x++) {
            if (a.px[y * a.w + x] != b.px[y * a.w + x]) {
                out->left = x < out->left ? x : out->left;
                out->top = y < out->top ? y : out->top;
                out->right = x > out->right ? x : out->right;
                out->bottom = y > out->bottom ? y : out->bottom;
            }
        }
    }
    canvas_free(&a);
    canvas_free(&b);
    scene_free(&sc);
    return out->right >= 0;
}

/* Any body may reach past its cell, by no more than the widest picture and its
 * shadow; a grown one covers more than a cell. Its feet stand on its own cell.
 * Drawn from its skeleton: this checks the scene's sizing, and drawn frames
 * of a compact species are a little narrower and taller than the skeleton at
 * the same area (this test's body, a zebra, two pixels narrower at two
 * cells, so its width alone no longer passes the cell and its shadow). */
static void test_large_body_drawn_large(void)
{
    const float grown[3] = {0.0f, 2.5f, 1000000.0f};
    const int tiles[3] = {1, 2, 3};
    for (int k = 0; k < 3; k++) {
        Sim s;
        make_empty_sim(&s, 64, 64);
        int slot = place_body(&s, 32, 32, grown[k]);
        CHECK(sprite_tiles_for(creature_size(&s.pool.items[slot], &s.set)) ==
              tiles[k]);
        Camera cam;
        camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
        camera_centre_on(&cam, 32.5f, 32.5f);
        int sx, sy;
        camera_to_screen(&cam, 32.0f, 32.0f, &sx, &sy);
        int ppc = camera_ppc(&cam);
        Box box;
        CHECK(changed_box(&s, slot, &cam, 0, false, &box));
        CHECK(box.right - box.left + 1 <= SPRITE_MAX_W + 2);
        CHECK(box.bottom - box.top + 1 <= SPRITE_MAX_H + 2);
        if (tiles[k] > 1) {
            CHECK(box.right - box.left + 1 > ppc + 2);
        }
        /* Its feet are on its own cell: nothing below that cell's bottom but
         * the edge of its shadow. Its middle is over its own cell. */
        CHECK(box.bottom <= sy + ppc);
        CHECK(box.bottom >= sy + ppc * 13 / 16);
        CHECK(box.left < sx + ppc && box.right >= sx);
        sim_free(&s);
    }
}

/* One picture of the 64 by 64 world at Close on a level, centred on (32, 32),
 * with the body in slot `slot` alive or not; sea_clear as the scene's switch. */
static void level_picture(Sim *s, int slot, bool alive, bool clear, int level, Canvas *c)
{
    Scene sc;
    CHECK(scene_init(&sc, s));
    sc.sea_clear = clear;
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    cam.zoom = CAMERA_CLOSE;
    cam.level = level;
    camera_centre_on(&cam, 32.5f, 32.5f);
    s->pool.items[slot].alive = alive;
    scene_update(&sc, s, 10, 700);
    canvas_fill(c, canvas_rgb(255, 0, 255));
    scene_draw_world(&sc, c, &cam, s, 0.0f, 0, 700, 0, 0);
    s->pool.items[slot].alive = true;
    scene_free(&sc);
}

/* The same, on the surface. */
static void sea_picture(Sim *s, int slot, bool alive, bool clear, Canvas *c)
{
    level_picture(s, slot, alive, clear, LEVEL_SURFACE, c);
}

/* The sum over every pixel of how far a is from b, channel by channel. */
static long picture_distance(const Canvas *a, const Canvas *b)
{
    long sum = 0;
    for (int i = 0; i < a->w * a->h; i++) {
        for (int shift = 0; shift <= 16; shift += 8) {
            int x = (int)((a->px[i] >> shift) & 0xFFu);
            int y = (int)((b->px[i] >> shift) & 0xFFu);
            sum += x > y ? x - y : y - x;
        }
    }
    return sum;
}

/* How many pixels of `with` are exactly the old pixel of `without` darkened to
 * keep / 256. */
static int darkened_pixels(const Canvas *without, const Canvas *with, uint32_t keep)
{
    int n = 0;
    for (int i = 0; i < with->w * with->h; i++) {
        uint32_t p = without->px[i], q = with->px[i];
        if (p == q) {
            continue;
        }
        uint32_t r = (((p >> 16) & 0xFFu) * keep) >> 8;
        uint32_t g = (((p >> 8) & 0xFFu) * keep) >> 8;
        uint32_t b = ((p & 0xFFu) * keep) >> 8;
        n += q == ((p & 0xFF000000u) | (r << 16) | (g << 8) | b);
    }
    return n;
}

/* How many pixels of `with` are exactly a body shadow over `without`: the
 * old pixel darkened to 141 / 256 (scene.c's BODY_SHADOW_KEEP). */
static int shadow_pixels(const Canvas *without, const Canvas *with)
{
    int n = 0;
    for (int i = 0; i < with->w * with->h; i++) {
        uint32_t p = without->px[i], q = with->px[i];
        if (p == q) {
            continue;
        }
        uint32_t r = (((p >> 16) & 0xFFu) * 141u) >> 8;
        uint32_t g = (((p >> 8) & 0xFFu) * 141u) >> 8;
        uint32_t b = ((p & 0xFFu) * 141u) >> 8;
        n += q == ((p & 0xFF000000u) | (r << 16) | (g << 8) | b);
    }
    return n;
}

/* A sea body seen from the surface (the levels design, 5.2): no shadow, its
 * pixels mixed with the water, much in deep water and less in the shallows.
 * A land body is drawn as before, shadow and all. */
static void test_sea_body_under_the_surface(void)
{
    Canvas empty, clear, tinted;
    CHECK(canvas_init(&empty, VIEW_W, VIEW_H));
    CHECK(canvas_init(&clear, VIEW_W, VIEW_H));
    CHECK(canvas_init(&tinted, VIEW_W, VIEW_H));
    float share[2]; /* how far from the water the tinted body is, of the clear one */
    const int terrain[2] = {TERRAIN_WATER, TERRAIN_SHALLOW};
    for (int k = 0; k < 2; k++) {
        Sim s;
        make_empty_sim(&s, 64, 64);
        for (int i = 0; i < 64 * 64; i++) {
            s.world.terrain[i] = (uint8_t)terrain[k];
        }
        int slot = pool_spawn_body(&s.pool, &s.world, 32, 32, true);
        CHECK(slot >= 0);
        if (slot < 0) {
            sim_free(&s);
            continue;
        }
        s.pool.items[slot].age = 1000;
        s.pool.items[slot].genome.g[GENE_SWIM] = 1.0f; /* its genes make it a sea body */
        s.tick = 2000;
        CHECK(creature_sea_body(&s.pool.items[slot]));
        sea_picture(&s, slot, false, false, &empty);
        sea_picture(&s, slot, true, true, &clear);
        sea_picture(&s, slot, true, false, &tinted);
        CHECK(hash_canvas(&clear) != hash_canvas(&tinted));
        CHECK(hash_canvas(&empty) != hash_canvas(&tinted)); /* still seen */
        CHECK(shadow_pixels(&empty, &tinted) == 0);
        long body = picture_distance(&clear, &empty);
        CHECK(body > 0);
        share[k] = (float)picture_distance(&tinted, &empty) / (float)(body > 0 ? body : 1);
        sim_free(&s);
    }
    CHECK(share[0] < 0.7f);       /* deep water: mostly water */
    CHECK(share[1] > share[0]);   /* the shallows: clearer */
    CHECK(share[1] < 1.0f);

    /* A wolf on soil: the switch changes nothing, and it has its shadow. */
    Sim s;
    make_empty_sim(&s, 64, 64);
    int wolf = place_body(&s, 32, 32, 0.0f);
    CHECK(!creature_sea_body(&s.pool.items[wolf]));
    sea_picture(&s, wolf, false, false, &empty);
    sea_picture(&s, wolf, true, true, &clear);
    sea_picture(&s, wolf, true, false, &tinted);
    CHECK(hash_canvas(&clear) == hash_canvas(&tinted));
    CHECK(shadow_pixels(&empty, &tinted) > 0);
    sim_free(&s);
    canvas_free(&empty);
    canvas_free(&clear);
    canvas_free(&tinted);
}

/* Underwater (the levels design, 5.3): a sea body is clear, on its own level,
 * with a soft shadow on the floor; a land body is a faint dark shape with no
 * shadow and none of its own colours. */
static void test_bodies_underwater(void)
{
    Canvas empty, surface, under, empty_under;
    CHECK(canvas_init(&empty, VIEW_W, VIEW_H));
    CHECK(canvas_init(&surface, VIEW_W, VIEW_H));
    CHECK(canvas_init(&under, VIEW_W, VIEW_H));
    CHECK(canvas_init(&empty_under, VIEW_W, VIEW_H));
    Sim s;
    make_empty_sim(&s, 64, 64);
    for (int i = 0; i < 64 * 64; i++) {
        s.world.terrain[i] = TERRAIN_WATER;
    }
    int slot = pool_spawn_body(&s.pool, &s.world, 32, 32, true);
    CHECK(slot >= 0);
    if (slot >= 0) {
        s.pool.items[slot].age = 1000;
        s.pool.items[slot].genome.g[GENE_SWIM] = 1.0f;
        s.tick = 2000;
        sea_picture(&s, slot, false, false, &empty);
        sea_picture(&s, slot, true, false, &surface);
        level_picture(&s, slot, false, false, LEVEL_UNDERWATER, &empty_under);
        level_picture(&s, slot, true, false, LEVEL_UNDERWATER, &under);
        CHECK(hash_canvas(&empty) != hash_canvas(&empty_under)); /* the floor */
        CHECK(darkened_pixels(&empty, &surface, 196) == 0);
        CHECK(darkened_pixels(&empty_under, &under, 196) > 0); /* its floor shadow */
        /* Clear: further from the floor under it than the surface look is
         * from the water, by the share the surface keeps (120 of 256). */
        long below = picture_distance(&under, &empty_under);
        long above = picture_distance(&surface, &empty);
        CHECK(below > above);
    }
    sim_free(&s);

    make_empty_sim(&s, 64, 64);
    int wolf = place_body(&s, 32, 32, 0.0f);
    level_picture(&s, wolf, false, false, LEVEL_UNDERWATER, &empty_under);
    level_picture(&s, wolf, true, false, LEVEL_UNDERWATER, &under);
    int changed = 0, lighter = 0;
    for (int i = 0; i < VIEW_W * VIEW_H; i++) {
        uint32_t p = empty_under.px[i], q = under.px[i];
        if (p == q) {
            continue;
        }
        changed++;
        int was = (int)((p >> 16) & 0xFFu) + (int)((p >> 8) & 0xFFu) + (int)(p & 0xFFu);
        int now = (int)((q >> 16) & 0xFFu) + (int)((q >> 8) & 0xFFu) + (int)(q & 0xFFu);
        lighter += now > was;
    }
    CHECK(changed > 0);  /* still seen */
    CHECK(lighter == 0); /* only ever darker: a dark shape */
    CHECK(shadow_pixels(&empty_under, &under) == 0);
    sim_free(&s);
    canvas_free(&empty);
    canvas_free(&surface);
    canvas_free(&under);
    canvas_free(&empty_under);
}

/* The real world of test_known_world_pixels, underwater, centred on its first
 * sea body (found the same way every run). Pinned once, after the pictures
 * were written out and looked at (the levels design, 6): Close, Normal, Far.
 * Going down and back up again draws the surface exactly as before: the ground
 * layer kept between frames remembers which level it shows. */
static void test_underwater_pixels(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    Scene sc;
    CHECK(scene_init(&sc, &s));
    for (int t = 0; t < 300; t++) {
        sim_step(&s);
        scene_update(&sc, &s, 10, 0);
    }
    int sea = -1;
    for (int i = 0; i < s.pool.capacity && sea < 0; i++) {
        if (s.pool.items[i].alive && creature_sea_body(&s.pool.items[i])) {
            sea = i;
        }
    }
    CHECK(sea >= 0);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    if (sea >= 0) {
        camera_centre_on(&cam, (float)s.pool.items[sea].x + 0.5f,
                         (float)s.pool.items[sea].y + 0.5f);
    }
    const char *out = getenv("VEREDAS_WRITE_PICTURES"); /* a folder, to look at */
    uint64_t hashes[3];
    for (int zoom = CAMERA_CLOSE; zoom <= CAMERA_FAR; zoom++) {
        cam.zoom = zoom;
        cam.level = LEVEL_SURFACE;
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        uint64_t surface = hash_canvas(&c);
        if (out != NULL) {
            char path[512];
            snprintf(path, sizeof(path), "%s/surface-%d.ppm", out, zoom);
            CHECK(canvas_write_ppm(&c, path));
        }
        cam.level = LEVEL_UNDERWATER;
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        hashes[zoom] = hash_canvas(&c);
        CHECK(hashes[zoom] != surface);
        if (out != NULL) {
            char path[512];
            snprintf(path, sizeof(path), "%s/underwater-%d.ppm", out, zoom);
            CHECK(canvas_write_ppm(&c, path));
        }
        cam.level = LEVEL_SURFACE;
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        CHECK(hash_canvas(&c) == surface);
    }
    bool pinned = content_get()->art_set_count == 0;
#ifndef _WIN32
    /* Linux only, as test_known_world_pixels. Pinned 2026-11-20 (levels step
     * 2), after the three pictures were written out and looked at. Re-pinned
     * for the air (rules 3, 2026-11-21): another world, flyers up not drawn
     * from underwater; written out and looked at. Re-pinned for fish
     * (rules 4, 2026-11-22): another world, shoals glittering underwater;
     * old and new compared side by side. Re-pinned for the strike from the
     * air that reaches ahead (rules 5, 2026-11-23): another world, so the
     * view centres on another place; compared side by side. Re-pinned for a
     * flyer that sees the cell below it (rules 6, 2026-11-23): another world
     * and place again; compared side by side. Re-pinned for the water's
     * waves fitted to the world (2026-11-27): only the water's stripes moved;
     * compared side by side with the changed pixels marked. Re-pinned for
     * health that grows with the body (rules 7, 2026-11-27): another world,
     * so the view centres on another place; compared side by side. Again
     * for dives that strike harder to match (dive_strike_bonus 9,
     * 2026-11-28): another world, another place; compared side by side.
     * Re-pinned for the meaningful lives drawing (A2, 2026-12-01): the same
     * world, bodies breathing and glancing; compared side by side.
     * Re-pinned for the steady gene (rules 8, 2026-12-01): another world,
     * another place; compared side by side. Again for the walking search
     * (rules 9): another world, another place; compared side by side. And
     * for courtship (rules 10), the new senses (rules 11) and day and night
     * (rules 12), the same way. Far again for main's every third pose at
     * Far, merged 2026-12-03: 86 of 57,600 pixels; compared side by side.
     * Noticing attacks (rules 13) and longer fights (rules 14, 2026-12-04),
     * the same way: another world, so another first sea body and another
     * place; old and new written out and compared side by side. Again the
     * same day for the territorial warning, faster healing and the
         * stoop that grips: another world,
     * no drawing file changed; not compared side by side. Re-pinned for the
     * fight on screen (Tasks 5 and 6, 2026-12-05): the same world, with dead
     * sea animals drawn falling; compared side by side. Rules 15
     * (2026-12-08): another world, fewer animals; no drawing file changed.
     * Soaring (2026-12-09): another world; no drawing file changed. The
     * body tells the story (step 2, 2026-12-12): the same world, animals in
     * their postures; compared side by side. The herd (rules 16),
     * merged after it: another world; no drawing file changed. The leftover
     * step on by default (rules 17, 2026-12-12): another world; no drawing
     * file changed. The held goal (rules 18, 2026-12-13): another world; no
     * drawing file changed. The season routes (rules 19, 2026-12-13):
     * another world; no drawing file changed. Stillness hides and the
     * surprise strike (rules 20, 2026-12-15): another world; no drawing file
     * changed. The quarry (rules 21): another world; no drawing file changed.
     * The steadier facing (2026-12-17): the same world; at Close one animal
     * faces another way, 38 pixels; old and new written out and compared
     * side by side. The same-species rule on by default (rules 23,
     * 2026-12-18): another world; no drawing file changed. Every size drawn
     * as its own animal (2026-12-25): the same world; 117 pixels at Far, on
     * the shore; compared side by side. The child is its mother's animal
     * (rules 25, 2026-12-25): another world; no drawing file changed. */
    static const uint64_t EXPECTED[3] = {
        0x43d3fb069844e70du, 0x7e05ca68fe5bf3c2u, 0xcdb92e4ce1c28596u,
    };
    for (int zoom = 0; zoom < 3; zoom++) {
        if (pinned && hashes[zoom] != EXPECTED[zoom]) {
            printf("underwater zoom %d: 0x%llxu\n", zoom,
                   (unsigned long long)hashes[zoom]);
        }
        CHECK(!pinned || hashes[zoom] == EXPECTED[zoom]);
    }
#else
    (void)pinned;
#endif
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* A giant at the world's corners, in a world that fits the view and in one
 * that does not, at every zoom: nothing is drawn outside the view. Where the
 * whole world shows, nothing is drawn on the black round it either. */
static void test_giant_over_map_edge(void)
{
    const int sizes[2][2] = {{16, 8}, {64, 64}};
    const int corners[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
    int border = 40;
    for (int w = 0; w < 2; w++) {
        int ww = sizes[w][0], wh = sizes[w][1];
        for (int k = 0; k < 4; k++) {
            for (int level = 0; level < CAMERA_ZOOMS; level++) {
                Sim s;
                make_empty_sim(&s, ww, wh);
                int x = corners[k][0] * (ww - 1), y = corners[k][1] * (wh - 1);
                int slot = place_body(&s, x, y, 1000000.0f);
                Camera cam;
                camera_init(&cam, ww, wh, VIEW_W, VIEW_H);
                cam.zoom = level;
                /* In the large world, the giant at a corner of the view. */
                if (w == 1) {
                    camera_centre_on(&cam, (float)x + 9.0f, (float)y + 5.0f);
                }
                Box box;
                if (changed_box(&s, slot, &cam, border, true, &box)) {
                    CHECK(box.left >= border && box.top >= border);
                    CHECK(box.right < border + VIEW_W);
                    CHECK(box.bottom < border + VIEW_H);
                    if (camera_world_fits(&cam)) {
                        CameraCells v;
                        camera_cells(&cam, &v);
                        int ppc = camera_ppc(&cam);
                        CHECK(box.left >= border + v.screen_x);
                        CHECK(box.top >= border + v.screen_y);
                        CHECK(box.right < border + v.screen_x + ww * ppc);
                        CHECK(box.bottom < border + v.screen_y + wh * ppc);
                    }
                }
                sim_free(&s);
            }
        }
    }
}

/* How many pixels of the scars' colour a body at Normal zoom shows, with
 * `hits` hits taken, the newest `ago` ticks ago. */
static int scar_pixels(float grown, uint32_t hits, uint32_t ago)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    int slot = place_body(&s, 32, 32, grown);
    s.tick = 5000;
    Creature *cr = &s.pool.items[slot];
    cr->genome.g[GENE_HUE] = 0.6f; /* blue: far from the scars' pink */
    for (uint32_t h = 0; h < hits; h++) {
        cr->recent_hits[h % HITS_KEPT] = (Hit){.by = 99, .tick = 5000 - ago - h};
    }
    cr->hits_taken = hits;
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    camera_centre_on(&cam, 32.5f, 32.5f);
    scene_update(&sc, &s, 10, 0);
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    int n = 0;
    for (int i = 0; i < VIEW_W * VIEW_H; i++) {
        n += c.px[i] == canvas_rgb(255, 170, 160);
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
    return n;
}

static void test_scars_follow_recent_hits(void)
{
    for (int k = 0; k < 2; k++) {
        float grown = k == 0 ? 0.0f : 1000000.0f;
        CHECK(scar_pixels(grown, 0, 0) == 0);
        CHECK(scar_pixels(grown, 1, 5) > 0);
        CHECK(scar_pixels(grown, 3, 5) > scar_pixels(grown, 1, 5));
        /* Healed: hits older than SCENE_SCAR_TICKS leave no scar. */
        CHECK(scar_pixels(grown, 3, SCENE_SCAR_TICKS + 1) == 0);
    }
}

/* Large bodies drawn at every zoom, with the cursor on one: the world runs as
 * it would with nothing drawn. */
static void test_drawing_large_leaves_fingerprint_equal(void)
{
    Settings set = day_settings();
    Sim plain, drawn;
    CHECK(sim_init(&plain, &set, 3, 64, 32));
    CHECK(sim_init(&drawn, &set, 3, 64, 32));
    /* The same giants in both. */
    for (int i = 0; i < plain.pool.capacity; i += 3) {
        if (plain.pool.items[i].alive) {
            plain.pool.items[i].grown = (float)(i % 4) * 3.0f;
            drawn.pool.items[i].grown = (float)(i % 4) * 3.0f;
        }
    }
    CHECK(sim_checksum(&plain) == sim_checksum(&drawn));
    Scene sc;
    CHECK(scene_init(&sc, &drawn));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    for (int t = 0; t < 1000; t++) {
        sim_step(&plain);
        sim_step(&drawn);
        scene_update(&sc, &drawn, 10, (uint64_t)t * 33u);
        cam.zoom = t % CAMERA_ZOOMS;
        scene_draw_world(&sc, &c, &cam, &drawn, 0.5f, (uint64_t)t * 33u,
                         (uint64_t)t * 33u, 0, 0);
        int slot = t % drawn.pool.capacity;
        if (drawn.pool.items[slot].alive) {
            scene_draw_cursor(&sc, &c, &cam, &drawn, &drawn.pool.items[slot],
                              0.5f, 0, 0);
            scene_draw_followed(&sc, &c, &drawn, &drawn.pool.items[slot],
                                (uint64_t)t * 33u, 0, 0);
        }
    }
    CHECK(sim_checksum(&plain) == sim_checksum(&drawn));
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&plain);
    sim_free(&drawn);
}

/* How many pixels scene_draw_names changes on a magenta canvas. */
static int name_pixels(Sim *s, Camera *cam, const Creature *followed,
                       const Creature *storied)
{
    Scene sc;
    CHECK(scene_init(&sc, s));
    scene_update(&sc, s, 10, 0);
    Canvas c;
    CHECK(canvas_init(&c, cam->view_w, cam->view_h));
    uint32_t magenta = canvas_rgb(255, 0, 255);
    canvas_fill(&c, magenta);
    scene_draw_names(&sc, &c, cam, s, followed, storied, 0.0f, 0, 0);
    int changed = 0;
    for (int i = 0; i < c.w * c.h; i++) {
        changed += c.px[i] != magenta;
    }
    canvas_free(&c);
    scene_free(&sc);
    return changed;
}

/* Only two creatures are named: the followed one and the one whose life
 * story is open, at Normal zoom, not at Far. A giant gets no name for being a
 * giant. Underwater a land animal's story names nothing, unless it is
 * followed; a sea animal's does. */
static void test_names_only_followed_and_story(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    int slot = place_body(&s, 32, 32, 6.0f);
    Creature *cr = &s.pool.items[slot];
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    camera_centre_on(&cam, 32.5f, 32.5f);
    CHECK(name_pixels(&s, &cam, NULL, NULL) == 0);
    cr->tally.flags |= TALLY_GIANT;
    CHECK(name_pixels(&s, &cam, NULL, NULL) == 0); /* a giant, unnamed */
    CHECK(name_pixels(&s, &cam, cr, NULL) > 0);    /* followed */
    CHECK(name_pixels(&s, &cam, NULL, cr) > 0);    /* its story open */
    /* Followed with its story open: one name, not two. */
    CHECK(name_pixels(&s, &cam, cr, cr) == name_pixels(&s, &cam, cr, NULL));
    cam.zoom = CAMERA_FAR;
    CHECK(name_pixels(&s, &cam, cr, cr) == 0);
    cam.zoom = CAMERA_NORMAL;
    cam.level = LEVEL_UNDERWATER;
    CHECK(name_pixels(&s, &cam, NULL, cr) == 0);
    CHECK(name_pixels(&s, &cam, cr, NULL) > 0);
    cr->genome.g[GENE_SWIM] = 1.0f;
    CHECK(name_pixels(&s, &cam, NULL, cr) > 0);
    cr->genome.g[GENE_SWIM] = 0.0f;
    cam.level = LEVEL_SURFACE;
    /* A story of a life that has ended names nobody. */
    cr->alive = false;
    CHECK(name_pixels(&s, &cam, NULL, cr) == 0);
    sim_free(&s);
}

/* The names drawn on a magenta canvas, into c (made here, freed by the
 * caller), and how many pixels they changed. */
static int names_on(Sim *s, Camera *cam, const Creature *followed,
                    const Creature *storied, Canvas *c)
{
    Scene sc;
    CHECK(scene_init(&sc, s));
    scene_update(&sc, s, 10, 0);
    CHECK(canvas_init(c, cam->view_w, cam->view_h));
    uint32_t magenta = canvas_rgb(255, 0, 255);
    canvas_fill(c, magenta);
    scene_draw_names(&sc, c, cam, s, followed, storied, 0.0f, 0, 0);
    int changed = 0;
    for (int i = 0; i < c->w * c->h; i++) {
        changed += c->px[i] != magenta;
    }
    scene_free(&sc);
    return changed;
}

/* Two creatures side by side, one followed and the other's story open,
 * whose names under them would run into each other: both names show and none
 * covers the other (each name is a solid box, so the two together change
 * exactly as many pixels as each alone), and the followed one keeps its place
 * under its body, as when it is alone. */
static void test_names_never_overlap(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    int a = place_body(&s, 32, 32, 6.0f);
    int b = place_body(&s, 33, 32, 6.0f);
    const Creature *ca = &s.pool.items[a], *cb = &s.pool.items[b];
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    camera_centre_on(&cam, 32.5f, 32.5f);
    Canvas both, alone_a, alone_b;
    int count_a = names_on(&s, &cam, NULL, ca, &alone_a);
    int count_b = names_on(&s, &cam, cb, NULL, &alone_b);
    int count_both = names_on(&s, &cam, cb, ca, &both);
    CHECK(count_a > 0 && count_b > 0);
    CHECK(count_both == count_a + count_b);
    /* Followed, b's name is where it is alone, whoever stands beside it. */
    uint32_t magenta = canvas_rgb(255, 0, 255);
    int moved = 0;
    for (int i = 0; i < both.w * both.h; i++) {
        moved += alone_b.px[i] != magenta && both.px[i] != alone_b.px[i];
    }
    CHECK(moved == 0);
    canvas_free(&both);
    canvas_free(&alone_a);
    canvas_free(&alone_b);
    sim_free(&s);
}

/* Makes the animal in this slot a child of parents a and b. */
static void set_parents(Sim *s, int slot, uint32_t a, uint32_t b)
{
    LifeTally *t = &s->pool.items[slot].tally;
    t->flags &= (uint8_t)~TALLY_FOUNDER;
    t->parents[0] = a;
    t->parents[1] = b;
}

/* While an animal is followed its parents, brothers and sisters (a dead
 * parent's too), young and the rest of its family line are named, each kind in
 * a colour of its own; a stranger is not, nor anybody with nobody followed, at
 * Far, or on another level than the one shown. */
static void test_names_of_the_family(void)
{
    enum { PARENT, HALF, YOUNG, LINE, STRANGER, KINDS };
    uint32_t colour[KINDS] = {0};
    const uint32_t magenta = canvas_rgb(255, 0, 255);
    for (int kind = 0; kind < KINDS; kind++) {
        Sim s;
        make_empty_sim(&s, 64, 64);
        int f = place_body(&s, 32, 32, 6.0f);
        int other = place_body(&s, 26, 32, 6.0f);
        uint32_t fid = s.pool.items[f].id, oid = s.pool.items[other].id;
        const uint32_t dead = 900, x = 901, y = 902;
        s.pool.items[f].lineage = 7;
        s.pool.items[other].lineage = kind == LINE ? 7 : 8;
        set_parents(&s, f, kind == PARENT ? oid : dead, x);
        if (kind == HALF) {
            set_parents(&s, other, y, dead);
        } else if (kind == YOUNG) {
            set_parents(&s, other, fid, y);
        }
        const Creature *cf = &s.pool.items[f];
        Camera cam;
        camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
        camera_centre_on(&cam, 32.5f, 32.5f);
        CHECK(name_pixels(&s, &cam, NULL, NULL) == 0);
        Canvas with, alone;
        int count = names_on(&s, &cam, cf, NULL, &with);
        s.pool.items[other].alive = false;
        int count_alone = names_on(&s, &cam, cf, NULL, &alone);
        s.pool.items[other].alive = true;
        CHECK(count_alone > 0);
        CHECK((count > count_alone) == (kind != STRANGER));
        /* The followed one's own name is the same with family beside it. The
         * other's first pixel is its box, and the first unlike it its text. */
        int moved = 0;
        uint32_t box = magenta;
        for (int i = 0; i < with.w * with.h; i++) {
            if (alone.px[i] != magenta) {
                moved += with.px[i] != alone.px[i];
            } else if (with.px[i] != magenta) {
                if (box == magenta) {
                    box = with.px[i];
                } else if (with.px[i] != box && colour[kind] == 0) {
                    colour[kind] = with.px[i];
                }
            }
        }
        CHECK(moved == 0);
        canvas_free(&with);
        canvas_free(&alone);
        /* A land family is left out of the underwater level and the sky. */
        cam.level = LEVEL_UNDERWATER;
        CHECK(name_pixels(&s, &cam, cf, NULL) == count_alone);
        cam.level = LEVEL_SKY;
        CHECK(name_pixels(&s, &cam, cf, NULL) == count_alone);
        cam.level = LEVEL_SURFACE;
        cam.zoom = CAMERA_FAR;
        CHECK(name_pixels(&s, &cam, cf, NULL) == 0);
        sim_free(&s);
    }
    CHECK(colour[STRANGER] == 0);
    for (int a = 0; a < STRANGER; a++) {
        CHECK(colour[a] != 0);
        for (int b = 0; b < a; b++) {
            CHECK(colour[a] != colour[b]);
        }
    }
}

/* The pixels an animal's name covers: a box of its own width. */
static int name_area(uint32_t id)
{
    char name[16];
    name_from_id(id, name, sizeof(name));
    return (text_width(name) + 2) * TEXT_H;
}

/* How many names stand on a magenta canvas, or -1 when two touch or overlap,
 * or one is cut: names keep a pixel apart, so every patch of changed pixels
 * must be a whole box one name tall and as wide as somebody's name. Wipes
 * the canvas on the way. */
static int count_boxes(Canvas *c, const Sim *s)
{
    const uint32_t magenta = canvas_rgb(255, 0, 255);
    int boxes = 0;
    for (int i = 0; i < c->w * c->h; i++) {
        if (c->px[i] == magenta) {
            continue;
        }
        int x = i % c->w, y = i / c->w, w = 0;
        while (x + w < c->w && c->px[i + w] != magenta) {
            w++;
        }
        bool known = false;
        for (int k = 0; k < s->pool.capacity && !known; k++) {
            known = s->pool.items[k].alive && name_area(s->pool.items[k].id) == w * TEXT_H;
        }
        if (!known || y + TEXT_H > c->h) {
            return -1;
        }
        for (int row = 0; row <= TEXT_H && y + row < c->h; row++) {
            for (int col = -1; col <= w; col++) {
                if (x + col < 0 || x + col >= c->w) {
                    continue;
                }
                uint32_t *px = &c->px[(y + row) * c->w + x + col];
                bool inside = row < TEXT_H && col >= 0 && col < w;
                if ((*px != magenta) != inside) {
                    return -1;
                }
                if (inside) {
                    *px = magenta;
                }
            }
        }
        boxes++;
    }
    return boxes;
}

/* A big line round the followed animal, on a grid of 13 by 5 with it in the
 * middle: with room for all, SCENE_FAMILY_NAMES are named and the four
 * furthest, the corners, are not, though the pool holds them first. Were the
 * corners its young, they would be named before the rest of the line. Packed
 * together there is room for few, and still no two names overlap. */
static void test_family_names_cap_and_room(void)
{
    enum { COLS = 13, ROWS = 5, OTHERS = COLS * ROWS - 1, CORNERS = 4,
           WIDE_W = 1600, WIDE_H = 900 };
    CHECK(OTHERS - CORNERS == SCENE_FAMILY_NAMES);
    const int corner_x[CORNERS] = {-6, 6, -6, 6}, corner_y[CORNERS] = {-2, -2, 2, 2};
    Sim s;
    make_empty_sim(&s, 128, 64);
    int slots[OTHERS], n = 0;
    for (int k = 0; k < CORNERS; k++) {
        slots[n++] = place_body(&s, 64 + corner_x[k] * 7, 32 + corner_y[k] * 8, 0.0f);
    }
    int f = place_body(&s, 64, 32, 0.0f);
    for (int gy = -2; gy <= 2; gy++) {
        for (int gx = -6; gx <= 6; gx++) {
            bool corner = abs(gx) == 6 && abs(gy) == 2;
            if (!corner && (gx != 0 || gy != 0)) {
                slots[n++] = place_body(&s, 64 + gx * 7, 32 + gy * 8, 0.0f);
            }
        }
    }
    CHECK(n == OTHERS);
    int all = 0, corners = 0;
    const Creature *cf = &s.pool.items[f];
    s.pool.items[f].lineage = 7;
    for (int i = 0; i < OTHERS; i++) {
        s.pool.items[slots[i]].lineage = 7;
        int area = name_area(s.pool.items[slots[i]].id);
        all += area;
        corners += i < CORNERS ? area : 0;
    }
    Camera cam;
    camera_init(&cam, 128, 64, WIDE_W, WIDE_H);
    camera_centre_on(&cam, 64.5f, 32.5f);
    Canvas c;
    CHECK(names_on(&s, &cam, cf, NULL, &c) == name_area(cf->id) + all - corners);
    CHECK(count_boxes(&c, &s) == 1 + SCENE_FAMILY_NAMES);
    canvas_free(&c);
    CHECK(name_pixels(&s, &cam, NULL, NULL) == 0);

    /* With the corners its young: they, and the nearest of the rest. */
    int without = 0;
    for (int k = 0; k < CORNERS; k++) {
        set_parents(&s, slots[k], cf->id, 900);
    }
    for (int i = CORNERS; i < OTHERS; i++) {
        const Creature *o = &s.pool.items[slots[i]];
        /* The next furthest: (6, 1) and its mirrors, 42 cells across. */
        without += abs(o->x - 64) == 42 && abs(o->y - 32) == 8 ? name_area(o->id) : 0;
    }
    CHECK(name_pixels(&s, &cam, cf, NULL) == name_area(cf->id) + all - without);

    /* A knot: every other cell of a square, so a name's width holds
     * several bodies. */
    for (int i = 0; i < OTHERS; i++) {
        s.pool.items[slots[i]].x = 57 + i % 8 * 2;
        s.pool.items[slots[i]].y = 25 + i / 8 * 2;
    }
    names_on(&s, &cam, cf, NULL, &c);
    int boxes = count_boxes(&c, &s);
    CHECK(boxes > 2 && boxes < SCENE_FAMILY_NAMES);
    canvas_free(&c);
    sim_free(&s);
}

/* How much the picture changes from pixel column x to x + 1, summed over the
 * colour channels and the rows from y0 to y1. */
static long column_step(const Canvas *c, int x, int y0, int y1)
{
    long sum = 0;
    for (int y = y0; y < y1; y++) {
        uint32_t a = c->px[y * c->w + x], b = c->px[y * c->w + x + 1];
        for (int shift = 0; shift < 24; shift += 8) {
            int d = (int)((a >> shift) & 0xFF) - (int)((b >> shift) & 0xFF);
            sum += d < 0 ? -d : d;
        }
    }
    return sum;
}

/* Open water seen across the world's wrap, on every level: the water's
 * stripes meet there (their waves fit the world a whole number of times), so
 * the step from the world's last column to its first is like the step at any
 * other cell's edge in the view. Before, the stripes jumped
 * there: a line down the water (seen underwater and from the sky). */
static void test_water_meets_across_the_wrap(void)
{
    Sim s;
    make_empty_sim(&s, 64, 32);
    for (int i = 0; i < 64 * 32; i++) {
        s.world.terrain[i] = TERRAIN_WATER;
    }
    const int levels[3] = {LEVEL_SURFACE, LEVEL_UNDERWATER, LEVEL_SKY};
    for (int k = 0; k < 3; k++) {
        Scene sc;
        CHECK(scene_init(&sc, &s));
        scene_update(&sc, &s, 10, 0);
        Camera cam;
        camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
        cam.level = levels[k];
        camera_centre_on(&cam, 0.0f, 16.0f);
        Canvas c;
        CHECK(canvas_init(&c, VIEW_W, VIEW_H));
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        int wrap_x, wrap_y;
        camera_to_screen(&cam, 0.0f, 16.0f, &wrap_x, &wrap_y);
        int ppc = camera_ppc(&cam);
        long at_wrap = column_step(&c, wrap_x - 1, 0, VIEW_H);
        long most_elsewhere = 0;
        for (int x = wrap_x - 1 - ppc; x > 0; x -= ppc) {
            long step = column_step(&c, x, 0, VIEW_H);
            most_elsewhere = step > most_elsewhere ? step : most_elsewhere;
        }
        for (int x = wrap_x - 1 + ppc; x + 1 < VIEW_W; x += ppc) {
            long step = column_step(&c, x, 0, VIEW_H);
            most_elsewhere = step > most_elsewhere ? step : most_elsewhere;
        }
        CHECK(most_elsewhere > 0);
        /* Up to half as much again: an ordinary edge varies (on the surface
         * the glints add their own), and a seam was 2.5 to 8 times the
         * largest ordinary step (measured 2026-11-27: 14609 against 5095 on
         * the surface, 10600 against 4189 underwater, 5386 against 645 from
         * the sky; fitted, 5289 against 5175, 1052 against 4446, 324 against
         * 793). */
        CHECK(at_wrap * 2 <= most_elsewhere * 3);
        canvas_free(&c);
        scene_free(&sc);
    }
    sim_free(&s);
}

/* ---- Trees, overlays and drawing back to front ---- */

/* A world of bare soil with one plant of this density at (32, 32), at this
 * tick, and a camera at Normal zoom centred on it. */
static void plant_world(Sim *s, Camera *cam, Plant plant, int density,
                        uint64_t tick)
{
    make_empty_sim(s, 64, 64);
    int i = world_idx(&s->world, 32, 32);
    s->world.veg[i] = (uint8_t)density;
    s->world.plant[i] = plant;
    s->world.veg_wither[i] = 0;
    s->tick = tick;
    camera_init(cam, 64, 64, VIEW_W, VIEW_H);
    camera_centre_on(cam, 32.5f, 32.5f);
}

/* One frame of the world, drawn by a scene of its own. */
static void draw_fresh(Sim *s, Canvas *c, const Camera *cam, uint64_t water_ms)
{
    Scene sc;
    CHECK(scene_init(&sc, s));
    scene_update(&sc, s, 10, 0);
    scene_draw_world(&sc, c, cam, s, 0.0f, water_ms, 0, 0, 0);
    scene_free(&sc);
}

static uint32_t pixel_of(Colour c)
{
    return canvas_rgb(c.r, c.g, c.b);
}

/* How many pixels of the canvas, inside the box (right and bottom excluded),
 * are one of these n colours. */
static int count_colours(const Canvas *c, const uint32_t *colours, int n, int left,
                         int top, int right, int bottom)
{
    int count = 0;
    for (int y = top < 0 ? 0 : top; y < bottom && y < c->h; y++) {
        for (int x = left < 0 ? 0 : left; x < right && x < c->w; x++) {
            for (int k = 0; k < n; k++) {
                if (c->px[y * c->w + x] == colours[k]) {
                    count++;
                    break;
                }
            }
        }
    }
    return count;
}

/* The four colours of a healthy crown, as the brief gives them. */
static void crown_colours(const Plant *p, uint32_t out[4])
{
    Colour base = palette_plant(p);
    out[0] = pixel_of(ramp_shade(base, 0.22f));
    out[1] = pixel_of(base);
    out[2] = pixel_of(ramp_shade(base, -0.4f));
    out[3] = pixel_of(ramp_shade(base, -0.25f));
}

static void test_bare_in_autumn(void)
{
    Settings set = day_settings();
    int year = set.ticks_per_year;
    uint64_t summer = (uint64_t)(3 * year + year * 3 / 8);
    uint64_t autumn = (uint64_t)(3 * year + year * 5 / 8);
    uint64_t winter = (uint64_t)(3 * year + year * 7 / 8);
    CHECK(years_season_of(summer, year) == SEASON_SUMMER);
    CHECK(years_season_of(autumn, year) == SEASON_AUTUMN);
    CHECK(years_season_of(winter, year) == SEASON_WINTER);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    Sim s;
    Plant leaf = {.energy = 5.0f, .fruit_share = 0.0f, .water_need = 0.5f};
    uint32_t crown[4];
    crown_colours(&leaf, crown);
    plant_world(&s, &cam, leaf, VEG_MAX, summer);
    draw_fresh(&s, &c, &cam, 0);
    CHECK(count_colours(&c, crown, 4, 0, 0, VIEW_W, VIEW_H) > 0);
    sim_free(&s);
    plant_world(&s, &cam, leaf, VEG_MAX, autumn);
    draw_fresh(&s, &c, &cam, 0);
    CHECK(count_colours(&c, crown, 4, 0, 0, VIEW_W, VIEW_H) == 0);
    sim_free(&s);
    /* A fruit tree keeps its crown in winter, and shows its fruit. */
    uint32_t fruit = pixel_of(PALETTE_FRUIT);
    Plant laden = {.energy = 5.0f, .fruit_share = 1.0f, .fruit = 2.0f,
                   .water_need = 0.5f};
    plant_world(&s, &cam, laden, VEG_MAX, winter);
    draw_fresh(&s, &c, &cam, 0);
    CHECK(count_colours(&c, &fruit, 1, 0, 0, VIEW_W, VIEW_H) > 0);
    crown_colours(&laden, crown);
    CHECK(count_colours(&c, crown, 4, 0, 0, VIEW_W, VIEW_H) > 0);
    sim_free(&s);
    Plant picked = laden;
    picked.fruit = 0.0f;
    plant_world(&s, &cam, picked, VEG_MAX, winter);
    draw_fresh(&s, &c, &cam, 0);
    CHECK(count_colours(&c, &fruit, 1, 0, 0, VIEW_W, VIEW_H) == 0);
    sim_free(&s);
    canvas_free(&c);
}

static void test_withering_tree_turns_straw(void)
{
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    Sim s;
    Plant leaf = {.energy = 5.0f, .fruit_share = 0.0f, .water_need = 0.5f};
    plant_world(&s, &cam, leaf, VEG_MAX, 200);
    int wither = s.set.veg_wither_ticks / 2;
    s.world.veg_wither[world_idx(&s.world, 32, 32)] = (uint8_t)wither;
    draw_fresh(&s, &c, &cam, 0);
    uint32_t healthy[4];
    crown_colours(&leaf, healthy);
    CHECK(count_colours(&c, healthy, 4, 0, 0, VIEW_W, VIEW_H) == 0);
    float t = (float)palette_wither_shade(wither, s.set.veg_wither_ticks) /
              (float)PALETTE_WITHER_SHADES;
    uint32_t straw = pixel_of(palette_mix(palette_plant(&leaf), PALETTE_WITHERED, t));
    CHECK(count_colours(&c, &straw, 1, 0, 0, VIEW_W, VIEW_H) > 0);
    sim_free(&s);
    canvas_free(&c);
}

/* A big leaf tree at (32, 32) in summer. A giant one row below, tall enough
 * to reach up over the tree's cell, covers the trunk; a body one row above is
 * covered by the crown. */
static void test_trees_sort_with_bodies(void)
{
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    Sim s;
    Plant leaf = {.energy = 5.0f, .fruit_share = 0.0f, .water_need = 0.5f};
    const uint32_t trunk[2] = {canvas_rgb(96, 62, 34), canvas_rgb(70, 44, 24)};
    /* Below: trunk pixels with and without the body. */
    plant_world(&s, &cam, leaf, VEG_MAX, 2000);
    s.world.plant[world_idx(&s.world, 32, 32)].size = s.set.tree_shade_size;
    CHECK(plant_gives_shade(&s.world.plant[world_idx(&s.world, 32, 32)], &s.set));
    int below = place_body(&s, 32, 33, 1000000.0f);
    CHECK(sprite_tiles_for(creature_size(&s.pool.items[below], &s.set)) == 3);
    /* Armoured, large and plant-eating: an elephant or a rhino, tall enough. */
    Genome *g = &s.pool.items[below].genome;
    g->g[GENE_MEAT] = 0.0f;
    g->g[GENE_SWIM] = 0.0f;
    g->g[GENE_ARMOUR] = 1.0f;
    g->g[GENE_SIZE] = 1.0f;
    /* The family name picks among the armoured: the first name that gives an
     * elephant or a rhino, since an armadillo is low however large. */
    uint32_t family = 1;
    while (species_pick(family, ROLE_ARMOURED) == SPECIES_ARMADILLO) {
        family++;
    }
    s.pool.items[below].lineage = family;
    int kind = sprite_body(&s.pool.items[below], &s.set, SPRITE_BASE_NORMAL).species;
    CHECK(kind == SPECIES_ELEPHANT || kind == SPECIES_RHINO);
    s.tick = 2000; /* summer, and past the body's age */
    s.pool.items[below].alive = false;
    draw_fresh(&s, &c, &cam, 0);
    int bare_trunk = count_colours(&c, trunk, 2, 0, 0, VIEW_W, VIEW_H);
    s.pool.items[below].alive = true;
    draw_fresh(&s, &c, &cam, 0);
    int covered_trunk = count_colours(&c, trunk, 2, 0, 0, VIEW_W, VIEW_H);
    CHECK(bare_trunk > 0);
    CHECK(covered_trunk < bare_trunk);
    sim_free(&s);
    /* Above: the crown reaches into the body's cell, over it. */
    plant_world(&s, &cam, leaf, VEG_MAX, 2000);
    s.world.plant[world_idx(&s.world, 32, 32)].size = s.set.tree_shade_size;
    int above = place_body(&s, 32, 31, 0.0f);
    CHECK(above >= 0);
    s.tick = 2000;
    draw_fresh(&s, &c, &cam, 0);
    int sx, sy;
    camera_to_screen(&cam, 32.0f, 31.0f, &sx, &sy);
    int ppc = camera_ppc(&cam);
    uint32_t crown[4];
    crown_colours(&leaf, crown);
    CHECK(count_colours(&c, crown, 4, sx, sy, sx + ppc, sy + ppc) > 0);
    sim_free(&s);
    canvas_free(&c);
}

/* Paused: the body clock stops, the ambient clock does not. Two of its steps
 * apart, the water has moved and the creature has not. */
static void test_paused_ground_still_moves(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 30; x++) {
            s.world.terrain[y * 64 + x] = TERRAIN_WATER;
        }
    }
    int slot = place_body(&s, 40, 32, 0.0f);
    CHECK(slot >= 0);
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    camera_centre_on(&cam, 32.5f, 32.5f);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Canvas a, b;
    CHECK(canvas_init(&a, VIEW_W, VIEW_H));
    CHECK(canvas_init(&b, VIEW_W, VIEW_H));
    uint64_t t0 = 1000, t1 = 1000 + 2 * SCENE_AMBIENT_MS;
    CHECK(scene_ambient_frame(t0) != scene_ambient_frame(t1));
    scene_draw_world(&sc, &a, &cam, &s, 0.0f, t0, 500, 0, 0);
    scene_draw_world(&sc, &b, &cam, &s, 0.0f, t1, 500, 0, 0);
    int sx, sy;
    camera_to_screen(&cam, 40.0f, 32.0f, &sx, &sy);
    int wx, wy;
    camera_to_screen(&cam, 30.0f, 0.0f, &wx, &wy);
    int ppc = camera_ppc(&cam);
    int water_moved = 0, body_moved = 0;
    for (int y = 0; y < VIEW_H; y++) {
        for (int x = 0; x < VIEW_W; x++) {
            bool differs = a.px[y * VIEW_W + x] != b.px[y * VIEW_W + x];
            water_moved += differs && x < wx - ppc;
            body_moved += differs && x >= sx && x < sx + ppc && y >= sy && y < sy + ppc;
        }
    }
    CHECK(water_moved > 0);
    CHECK(body_moved == 0);
    canvas_free(&a);
    canvas_free(&b);
    scene_free(&sc);
    sim_free(&s);
}

/* How many pixels of a world of soil at this fertility the overlays drew: the
 * frame against the ground layer under it. Nothing else is in this world. */
static int tuft_pixels(float fertility)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    for (int i = 0; i < 64 * 64; i++) {
        s.world.fertility[i] = fertility;
        s.world.rain[i] = 0.0f; /* rain is an overlay too */
    }
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 0, 0, 0, 0);
    int n = 0;
    CHECK(sc.ground.w == VIEW_W && sc.ground.h == VIEW_H);
    for (int i = 0; i < VIEW_W * VIEW_H && sc.ground.w == VIEW_W; i++) {
        n += c.px[i] != sc.ground.px[i];
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
    return n;
}

static void test_more_tufts_on_fertile_soil(void)
{
    int none = tuft_pixels(0.0f);
    int some = tuft_pixels(0.5f);
    int many = tuft_pixels(1.0f);
    CHECK(none == 0);
    CHECK(some > 0);
    CHECK(many > some);
}

/* A tick no longer redraws the whole ground: carrion shows at once, the soil's
 * colours within a second of window time, and what is drawn then is what a
 * fresh scene draws. */
static void test_ground_follows_within_a_second(void)
{
    Settings set = day_settings();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    for (int t = 0; t < 50; t++) {
        sim_step(&s);
    }
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    Canvas a, b;
    CHECK(canvas_init(&a, VIEW_W, VIEW_H));
    CHECK(canvas_init(&b, VIEW_W, VIEW_H));
    for (int level = 0; level < CAMERA_WORLD; level++) {
        cam.zoom = level;
        Scene sc;
        CHECK(scene_init(&sc, &s));
        scene_update(&sc, &s, 10, 0);
        scene_draw_world(&sc, &a, &cam, &s, 0.0f, 0, 0, 0, 0);
        /* Carrion on some soil cells, a tick later: shown now. */
        Sim later;
        CHECK(sim_init(&later, &set, 3, 64, 32));
        for (int t = 0; t < 50; t++) {
            sim_step(&later);
        }
        for (int i = 0; i < 64 * 32; i += 5) {
            if (later.world.terrain[i] == TERRAIN_SOIL) {
                later.world.carrion[i] = 3.0f;
            }
        }
        later.tick++;
        scene_update(&sc, &later, 10, 0);
        scene_draw_world(&sc, &a, &cam, &later, 0.0f, 0, 0, 0, 0);
        draw_fresh(&later, &b, &cam, 0);
        CHECK(hash_canvas(&a) == hash_canvas(&b));
        /* The soil's fertility changes: the layer keeps its colours for now. */
        uint64_t layer = hash_canvas(&sc.ground);
        for (int i = 0; i < 64 * 32; i++) {
            later.world.fertility[i] = 1.0f - later.world.fertility[i];
        }
        later.tick++;
        scene_draw_world(&sc, &a, &cam, &later, 0.0f, 0, 0, 0, 0);
        CHECK(hash_canvas(&sc.ground) == layer);
        /* A second on, with a tick: everything shows, as a fresh scene draws it. */
        later.tick++;
        scene_draw_world(&sc, &a, &cam, &later, 0.0f, SCENE_COLOUR_MS, 0, 0, 0);
        draw_fresh(&later, &b, &cam, SCENE_COLOUR_MS);
        CHECK(hash_canvas(&a) == hash_canvas(&b));
        scene_free(&sc);
        sim_free(&later);
    }
    canvas_free(&a);
    canvas_free(&b);
    sim_free(&s);
}

/* How many pixels of two canvases of the view's size differ. */
static int pixels_differing(const Canvas *a, const Canvas *b)
{
    int n = 0;
    for (int p = 0; p < VIEW_W * VIEW_H; p++) {
        n += a->px[p] != b->px[p];
    }
    return n;
}

/* A world of soil with a small lake, every cell alike, nothing on it. */
static void lake_world(Sim *s, int w, int h)
{
    make_empty_sim(s, w, h);
    for (int i = 0; i < w * h; i++) {
        s->world.fertility[i] = 0.3f;
        s->world.water[i] = 0.3f;
        s->world.snow[i] = 0.0f;
        s->world.rain[i] = 0.0f;
    }
    for (int y = 2; y < 5; y++) {
        for (int x = 2; x < 6; x++) {
            s->world.terrain[y * w + x] = TERRAIN_WATER;
        }
    }
}

enum { CHANGE_FERTILITY, CHANGE_SNOW, CHANGE_WATER, CHANGE_CARRION, CHANGES };

/*
 * The ruling, cell by cell: a few single cells change (the world's four
 * corners among them, whose tiles wrap) on a tick. Carrion shows at once; a
 * soil colour change is not shown before a second of window time and, after
 * it, the frame is exactly what a fresh scene draws. In a world larger than
 * the view and in one smaller (whole, on black), at Close, Normal and Far.
 */
static void test_soil_colour_follows_cell_by_cell(void)
{
    const int sizes[2][2] = {{64, 32}, {12, 7}};
    Canvas a, b;
    CHECK(canvas_init(&a, VIEW_W, VIEW_H));
    CHECK(canvas_init(&b, VIEW_W, VIEW_H));
    for (int w = 0; w < 2; w++) {
        int ww = sizes[w][0], wh = sizes[w][1];
        const int cells[6] = {0, ww - 1, (wh - 1) * ww, ww * wh - 1,
                              ww * (wh / 2) + ww / 2, 37 % (ww * wh)};
        for (int change = 0; change < CHANGES; change++) {
            for (int level = 0; level < CAMERA_WORLD; level++) {
                Sim s;
                lake_world(&s, ww, wh);
                Camera cam;
                camera_init(&cam, ww, wh, VIEW_W, VIEW_H);
                cam.zoom = level;
                Scene sc;
                CHECK(scene_init(&sc, &s));
                scene_update(&sc, &s, 10, 0);
                scene_draw_world(&sc, &a, &cam, &s, 0.0f, 0, 0, 0, 0);
                for (int k = 0; k < 6; k++) {
                    int i = cells[k];
                    s.world.fertility[i] = change == CHANGE_FERTILITY ? 1.0f : 0.3f;
                    s.world.snow[i] = change == CHANGE_SNOW ? 1.0f : 0.0f;
                    s.world.water[i] = change == CHANGE_WATER ? 1.0f : 0.3f;
                    s.world.carrion[i] = change == CHANGE_CARRION ? 3.0f : 0.0f;
                }
                s.tick++;
                scene_draw_world(&sc, &a, &cam, &s, 0.0f, 400, 0, 0, 0);
                draw_fresh(&s, &b, &cam, 400);
                if (change == CHANGE_CARRION) {
                    CHECK(pixels_differing(&a, &b) == 0); /* at once */
                    for (int k = 0; k < 6; k++) {
                        s.world.carrion[cells[k]] = 0.0f;
                    }
                    s.tick++;
                    scene_draw_world(&sc, &a, &cam, &s, 0.0f, 450, 0, 0, 0);
                    draw_fresh(&s, &b, &cam, 450);
                    CHECK(pixels_differing(&a, &b) == 0); /* gone at once */
                } else {
                    CHECK(pixels_differing(&a, &b) > 0); /* not yet */
                }
                s.tick++;
                scene_draw_world(&sc, &a, &cam, &s, 0.0f, 1100, 0, 0, 0);
                draw_fresh(&s, &b, &cam, 1100);
                CHECK(pixels_differing(&a, &b) == 0);
                scene_free(&sc);
                sim_free(&s);
            }
        }
    }
    canvas_free(&a);
    canvas_free(&b);
}

/* Paused (or the world over) right after a tick that changed the soil: no
 * tick follows, and the colours must still show once the second has passed. */
static void test_paused_soil_colour_catches_up(void)
{
    Canvas a, b;
    CHECK(canvas_init(&a, VIEW_W, VIEW_H));
    CHECK(canvas_init(&b, VIEW_W, VIEW_H));
    for (int level = 0; level < CAMERA_WORLD; level++) {
        Sim s;
        lake_world(&s, 64, 32);
        Camera cam;
        camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
        cam.zoom = level;
        Scene sc;
        CHECK(scene_init(&sc, &s));
        scene_update(&sc, &s, 10, 0);
        scene_draw_world(&sc, &a, &cam, &s, 0.0f, 0, 0, 0, 0);
        for (int i = 0; i < 64 * 32; i++) {
            s.world.fertility[i] = 1.0f - s.world.fertility[i];
        }
        s.tick++;
        scene_draw_world(&sc, &a, &cam, &s, 0.0f, 300, 0, 0, 0);
        draw_fresh(&s, &b, &cam, 300);
        CHECK(pixels_differing(&a, &b) > 0); /* not yet */
        /* Paused: the window time goes on, a frame every ambient step. */
        for (uint64_t ms = 400; ms <= 1400; ms += SCENE_AMBIENT_MS) {
            scene_draw_world(&sc, &a, &cam, &s, 0.0f, ms, 0, 0, 0);
        }
        draw_fresh(&s, &b, &cam, 1400);
        CHECK(pixels_differing(&a, &b) == 0);
        scene_free(&sc);
        sim_free(&s);
    }
    canvas_free(&a);
    canvas_free(&b);
}

/* A frame of an unchanged world builds no picture: everything it needs was
 * drawn the frame before. At every zoom with bodies. */
static void test_second_frame_builds_nothing(void)
{
    Settings set = day_settings();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    for (int t = 0; t < 50; t++) {
        sim_step(&s);
    }
    Scene sc;
    CHECK(scene_init(&sc, &s));
    scene_update(&sc, &s, 10, 0);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    /* Looking at a living creature, so every zoom has a body to draw. */
    for (int i = 0; i < s.pool.capacity; i++) {
        if (s.pool.items[i].alive) {
            camera_centre_on(&cam, (float)s.pool.items[i].x + 0.5f,
                             (float)s.pool.items[i].y + 0.5f);
            break;
        }
    }
    for (int level = 0; level < CAMERA_WORLD; level++) {
        cam.zoom = level;
        long before = sc.sprites.builds;
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        long first = sc.sprites.builds;
        CHECK(first > before);
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        CHECK(sc.sprites.builds == first);
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* The pixels of the canvas that differ from the empty picture. */
static void diff_from(const Canvas *c, const Canvas *empty, bool *out)
{
    for (int i = 0; i < c->w * c->h; i++) {
        out[i] = c->px[i] != empty->px[i];
    }
}

/* Two bodies one row apart, overlapping: the lower one is drawn in front,
 * though it holds the earlier pool slot. */
static void test_bodies_sort_by_row(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    /* Giants: tall enough to reach over the row above. */
    int lower = place_body(&s, 32, 33, 1000000.0f);
    int upper = place_body(&s, 32, 32, 1000000.0f);
    CHECK(lower >= 0 && upper >= 0 && lower < upper);
    s.pool.items[lower].genome.g[GENE_HUE] = 0.0f;
    s.pool.items[upper].genome.g[GENE_HUE] = 0.6f;
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    camera_centre_on(&cam, 32.5f, 32.5f);
    Canvas empty, only_upper, only_lower, both;
    CHECK(canvas_init(&empty, VIEW_W, VIEW_H));
    CHECK(canvas_init(&only_upper, VIEW_W, VIEW_H));
    CHECK(canvas_init(&only_lower, VIEW_W, VIEW_H));
    CHECK(canvas_init(&both, VIEW_W, VIEW_H));
    s.pool.items[lower].alive = false;
    s.pool.items[upper].alive = false;
    draw_fresh(&s, &empty, &cam, 0);
    s.pool.items[upper].alive = true;
    draw_fresh(&s, &only_upper, &cam, 0);
    s.pool.items[upper].alive = false;
    s.pool.items[lower].alive = true;
    draw_fresh(&s, &only_lower, &cam, 0);
    s.pool.items[upper].alive = true;
    draw_fresh(&s, &both, &cam, 0);
    SpritePalette pal;
    sprite_palette(&pal, sprite_body(&s.pool.items[lower], &s.set, SPRITE_BASE_NORMAL).species,
                   0.0f);
    /* static: two blocks of the view's size, too large for the stack. */
    static bool by_upper[VIEW_W * VIEW_H], by_lower[VIEW_W * VIEW_H];
    diff_from(&only_upper, &empty, by_upper);
    diff_from(&only_lower, &empty, by_lower);
    int overlap = 0, wrong = 0;
    for (int i = 0; i < VIEW_W * VIEW_H; i++) {
        bool lower_body = false;
        for (int k = INK_DEEP; k < INK_COUNT; k++) {
            lower_body = lower_body || only_lower.px[i] == pal.ink[k];
        }
        if (by_upper[i] && by_lower[i] && lower_body) {
            overlap++;
            wrong += both.px[i] != only_lower.px[i];
        }
    }
    CHECK(overlap > 0);
    CHECK(wrong == 0);
    canvas_free(&empty);
    canvas_free(&only_upper);
    canvas_free(&only_lower);
    canvas_free(&both);
    sim_free(&s);
}

/* ---- Particles ---- */

/* How many particles of the pool have this colour, within `cells` cells
 * (16 art pixels each) of cell (cx, cy)'s middle; and how many have it at all. */
static int particles_near(const Scene *sc, bool (*is)(uint32_t), int cx, int cy,
                          float cells, int *all)
{
    int near = 0;
    *all = 0;
    for (int i = 0; i < sc->particles.count; i++) {
        const Particle *p = &sc->particles.p[i];
        if (!is(p->colour)) {
            continue;
        }
        (*all)++;
        float x, y;
        particle_position(p, p->age, &x, &y);
        float dx = x / 16.0f - ((float)cx + 0.5f);
        float dy = y / 16.0f - ((float)cy + 0.5f);
        near += fabsf(dx) <= cells && fabsf(dy) <= cells;
    }
    return near;
}

/* The blood's colours (v9:689): red 176..216, green 28, blue 40. */
static bool is_blood(uint32_t px)
{
    uint32_t r = (px >> 16) & 0xFFu, g = (px >> 8) & 0xFFu, b = px & 0xFFu;
    return r >= 176u && r <= 216u && g == 28u && b == 40u;
}

static bool is_dust(uint32_t px)
{
    return px == canvas_rgb(176, 160, 128);
}

static bool is_z(uint32_t px)
{
    return px == canvas_rgb(220, 230, 255);
}

/* At the bite (the attack at 0.5, 28 frames in) seven drops of blood fly from
 * the victim, and not before; they are drawn red on the canvas. */
static void test_blood_on_a_hit(void)
{
    Sim s;
    int hunter, prey;
    make_fight(&s, ACT_ATTACK, &hunter, &prey);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 16, 16, VIEW_W, VIEW_H);
    uint64_t ms = 0;
    int all = 0;
    for (int i = 0; i <= 31; i++) {
        scene_update(&sc, &s, 10, ms);
        scene_draw_world(&sc, &c, &cam, &s, 0.0f, ms, ms, 0, 0);
        if (i == 20) {
            particles_near(&sc, is_blood, 9, 8, 2.0f, &all);
            CHECK(all == 0); /* still stalking */
        }
        ms += 33u;
    }
    int near = particles_near(&sc, is_blood, 9, 8, 2.0f, &all);
    if (sc.vfx_art[VFX_BLOOD] != NULL) {
        /* A build with the pack's effects: the drawn spark and burst in
         * place of the drops, near the victim, and drawn in the burst's red. */
        CHECK(all == 0);
        int spark = 0, burst = 0;
        for (int i = 0; i < sc.vfx.count; i++) {
            const VfxPlay *v = &sc.vfx.p[i];
            bool by_victim = fabsf(v->x / 16.0f - 9.5f) <= 2.0f &&
                             fabsf(v->y / 16.0f - 8.5f) <= 2.0f;
            spark += v->art->kind == VFX_HIT && by_victim;
            burst += v->art->kind == VFX_BLOOD && by_victim;
        }
        CHECK(spark == 1);
        CHECK(burst == 1);
        int red = 0;
        for (int i = 0; i < VIEW_W * VIEW_H; i++) {
            uint32_t px = c.px[i];
            red += ((px >> 16) & 0xFFu) >= 140u && ((px >> 8) & 0xFFu) <= 50u;
        }
        CHECK(red > 0);
    } else {
        CHECK(all == 7);
        CHECK(near == 7);
        if (all != 7) {
            printf("  blood: %d particles, %d near the victim\n", all, near);
        }
        int red = 0;
        for (int i = 0; i < VIEW_W * VIEW_H; i++) {
            red += is_blood(c.px[i]);
        }
        CHECK(red > 0);
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* The window updates the bodies on the clock of the frame before the one it
 * draws (window_main.c, body_before). In that order too the bite bleeds
 * once: the seven drops, or with the pack's effects one spark and one burst.
 * Until 2026-12-16 nothing flew in that order. */
static void test_blood_in_window_order(void)
{
    Sim s;
    int hunter, prey;
    make_fight(&s, ACT_ATTACK, &hunter, &prey);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 16, 16, VIEW_W, VIEW_H);
    bool drawn = sc.vfx_art[VFX_BLOOD] != NULL;
    uint64_t ms = 0, before = 0;
    int most = 0, bursts = 0;
    for (int i = 0; i <= 40; i++) {
        scene_update(&sc, &s, 10, before);
        scene_draw_world(&sc, &c, &cam, &s, 0.0f, ms, ms, 0, 0);
        int all = 0;
        particles_near(&sc, is_blood, 9, 8, 2.0f, &all);
        most = all > most ? all : most;
        int b = 0;
        for (int k = 0; k < sc.vfx.count; k++) {
            b += sc.vfx.p[k].art->kind == VFX_BLOOD;
        }
        bursts = b > bursts ? b : bursts;
        before = ms;
        ms += 33u;
    }
    CHECK(most == (drawn ? 0 : 7));
    CHECK(bursts == (drawn ? 1 : 0));
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* How many effects of this kind are playing. */
static int vfx_playing(const Scene *sc, int kind)
{
    int n = 0;
    for (int i = 0; i < sc->vfx.count; i++) {
        n += sc->vfx.p[i].art->kind == kind;
    }
    return n;
}

/* An animal whose cell turns from soil to shallow water (as when it wades
 * in) splashes once, and once more when it is soil again; with no pack's
 * splash picture, nothing plays. */
static void test_splash_on_wading(void)
{
    Sim s;
    int hunter, prey;
    make_fight(&s, ACT_REST, &hunter, &prey);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 16, 16, VIEW_W, VIEW_H);
    bool drawn = sc.vfx_art[VFX_SPLASH] != NULL;
    uint64_t ms = 0;
    int cell = 8 * 16 + 9; /* the prey's */
    int seen[3] = {0, 0, 0};
    for (int i = 0; i < 30; i++) {
        if (i == 10) {
            s.world.terrain[cell] = TERRAIN_SHALLOW;
        }
        if (i == 20) {
            s.world.terrain[cell] = TERRAIN_SOIL;
        }
        scene_update(&sc, &s, 10, ms);
        scene_draw_world(&sc, &c, &cam, &s, 0.0f, ms, ms, 0, 0);
        int n = vfx_playing(&sc, VFX_SPLASH);
        seen[i / 10] = n > seen[i / 10] ? n : seen[i / 10];
        ms += 33u;
    }
    /* None before; one after the wade in, and a second after the wade out
     * while the first, 750 ms long, still plays. Never more: a stretch with
     * no change starts none. */
    CHECK(seen[0] == 0);
    CHECK(seen[1] == (drawn ? 1 : 0));
    CHECK(seen[2] == (drawn ? 2 : 0));
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* Hits the simulation counts in a longer fight (no bite drawn just then)
 * wound visibly with the pack's effects: a spark for every blow, but a blood
 * burst at most once in SCENE_BLOOD_GAP_MS for the same animal. Without the
 * effects nothing changes: no blood dots for them, as before. */
static void test_burst_on_a_counted_hit(void)
{
    Sim s;
    int hunter, prey;
    make_fight(&s, ACT_REST, &hunter, &prey);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 16, 16, VIEW_W, VIEW_H);
    bool drawn = sc.vfx_art[VFX_BLOOD] != NULL;
    uint64_t ms = 0;
    int dots = 0, all = 0;
    /* Blows at 0.33 s, 1.32 s and 2.97 s: the second within 2 s of the
     * first, the third after. */
    for (int i = 0; i < 110; i++) {
        if (i == 10 || i == 40 || i == 90) {
            s.pool.items[prey].hits_taken++;
        }
        scene_update(&sc, &s, 10, ms);
        scene_draw_world(&sc, &c, &cam, &s, 0.0f, ms, ms, 0, 0);
        particles_near(&sc, is_blood, 9, 8, 2.0f, &all);
        dots = all > dots ? all : dots;
        ms += 33u;
    }
    CHECK(sc.vfx.plays[VFX_HIT] == (drawn ? 3u : 0u));
    CHECK(sc.vfx.plays[VFX_BLOOD] == (drawn ? 2u : 0u));
    CHECK(dots == 0);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* A sleeper sends up a Z every 1.2 s, from above its body; a resting
 * creature none. */
static void test_zs_over_sleepers(void)
{
    Sim s;
    int sleeper, rester;
    make_fight(&s, ACT_SLEEP, &sleeper, &rester);
    s.pool.items[rester].current.kind = ACT_REST;
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 16, 16, VIEW_W, VIEW_H);
    int most = 0, above = 0;
    for (int i = 0; i < 90; i++) { /* 3 s */
        uint64_t ms = 1000u + (uint64_t)i * 33u;
        scene_update(&sc, &s, 10, ms);
        scene_draw_world(&sc, &c, &cam, &s, 0.0f, ms, ms, 0, 0);
        int count = 0;
        for (int k = 0; k < sc.particles.count; k++) {
            const Particle *p = &sc.particles.p[k];
            if (p->kind != PARTICLE_Z || !is_z(p->colour)) {
                continue;
            }
            count++;
            float x, y;
            particle_position(p, p->age, &x, &y);
            /* Over the sleeper's cell (8, 8), above its feet. */
            above += x >= 8.0f * 16.0f - 8.0f && x < 9.0f * 16.0f + 8.0f && y < 8.0f * 16.0f + 13.0f;
        }
        most = count > most ? count : most;
    }
    CHECK(most >= 1 && most <= 2); /* a 1.6 s life, one every 1.2 s */
    CHECK(above > 0);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* Dust rises behind a walker in view, and only there: a walker far off the
 * view sends up none. The walk is set in the drawing's memory by hand, a
 * glide from the next cell west that never ends. */
static void test_dust_only_in_view(void)
{
    Sim s;
    make_empty_sim(&s, 64, 64);
    int seen = pool_spawn(&s.pool, &s.world, 10, 10);
    int unseen = pool_spawn(&s.pool, &s.world, 40, 40);
    CHECK(seen >= 0 && unseen >= 0);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, 160, 96));
    Camera cam;
    camera_init(&cam, 64, 64, 160, 96);
    cam.zoom = CAMERA_NORMAL;
    camera_centre_on(&cam, 10.5f, 10.5f);
    int slots[2] = {seen, unseen};
    int sum_near = 0, sum_all = 0;
    for (int i = 0; i < 60; i++) { /* 2 s */
        uint64_t ms = 1000u + (uint64_t)i * 33u;
        scene_update(&sc, &s, 10, ms);
        for (int k = 0; k < 2; k++) {
            AnimSlot *m = &sc.anim.slots[slots[k]];
            m->from_x = m->x - 1;
            m->moved_tick = s.tick;
            m->move_ticks = 1000.0f;
        }
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, ms, ms, 0, 0);
        CHECK(sc.poses[seen].action == ACTION_WALK);
        /* A puff every 0.4 s living 0.4 s: one at a time, so count each
         * frame's. */
        int all;
        sum_near += particles_near(&sc, is_dust, 10, 10, 2.0f, &all);
        sum_all += all;
    }
    CHECK(sum_all > 20);
    CHECK(sum_near == sum_all);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* Paused, the scenery steps half as often as running: the paused step changes
 * every SCENE_PAUSED_AMBIENT_MS, and only where a running step also changes,
 * so a paused frame shows a picture a running frame would have shown. */
static void test_paused_scenery_steps_half_as_often(void)
{
    CHECK(SCENE_PAUSED_AMBIENT_MS == 2 * SCENE_AMBIENT_MS);
    int changes = 0;
    int last = scene_paused_frame(0);
    for (uint64_t ms = 1; ms <= 2000; ms++) {
        int now = scene_paused_frame(ms);
        if (now != last) {
            changes++;
            /* A paused step starts exactly where a running one does. */
            CHECK(scene_ambient_frame(ms) != scene_ambient_frame(ms - 1));
            last = now;
        }
    }
    CHECK(changes == 10); /* 2 seconds at one step per 200 ms */
    /* Within one paused step, running would have stepped once. */
    CHECK(scene_paused_frame(1000) == scene_paused_frame(1100));
    CHECK(scene_ambient_frame(1000) != scene_ambient_frame(1100));
}

/* The sum of every pixel's red, green and blue: a brighter picture has more. */
static uint64_t canvas_brightness(const Canvas *c)
{
    uint64_t sum = 0;
    for (int i = 0; i < c->w * c->h; i++) {
        sum += (c->px[i] >> 16 & 0xFFu) + (c->px[i] >> 8 & 0xFFu) + (c->px[i] & 0xFFu);
    }
    return sum;
}

/* A world of seed 3 after 300 ticks with the scene watching, and its first
 * flyer up (or -1), for the sky's tests. */
static int sky_world(Sim *s, Scene *sc)
{
    Settings set = settings_default();
    CHECK(sim_init(s, &set, 3, 64, 32));
    CHECK(scene_init(sc, s));
    for (int t = 0; t < 300; t++) {
        sim_step(s);
        scene_update(sc, s, 10, 0);
    }
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive && s->pool.items[i].up > 0) {
            return i;
        }
    }
    return -1;
}

/* The swoop (the air half's talk, 2026-11-21): a flyer half way through going
 * up is drawn differently from one fully up, on the sky and on the surface;
 * once the glide is over it is drawn exactly as fully up. Only the drawing's
 * memory is changed, never the world. */
static void test_swoop_glides_the_flyer(void)
{
    Sim s;
    Scene sc;
    int bird = sky_world(&s, &sc);
    CHECK(bird >= 0);
    if (bird < 0) {
        scene_free(&sc);
        sim_free(&s);
        return;
    }
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    camera_centre_on(&cam, (float)s.pool.items[bird].x + 0.5f,
                     (float)s.pool.items[bird].y + 0.5f);
    cam.zoom = CAMERA_CLOSE;
    uint64_t world = sim_checksum(&s);
    AnimSlot *m = &sc.anim.slots[bird];
    for (int level = LEVEL_SKY; level <= LEVEL_SURFACE; level++) {
        cam.level = level;
        m->rise_glide = false; /* simply up */
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        uint64_t up = hash_canvas(&c);
        m->rise_glide = true; /* went up this tick: half way at 0.5 */
        m->up_tick = s.tick;
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        CHECK(sc.poses[bird].rise > 0.49f && sc.poses[bird].rise < 0.51f);
        CHECK(hash_canvas(&c) != up);
        const char *out = getenv("VEREDAS_WRITE_PICTURES");
        if (out != NULL) {
            char path[512];
            snprintf(path, sizeof(path), "%s/swoop-%d.ppm", out, level);
            CHECK(canvas_write_ppm(&c, path));
        }
        m->up_tick = s.tick - 3; /* the glide long over */
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        CHECK(hash_canvas(&c) == up);
    }
    CHECK(sim_checksum(&s) == world);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* The clouds: they move with the wind as the window's clock runs (the surface
 * does not change with them), and where it rains there are more and thicker
 * ones, so the sky is brighter. */
static void test_clouds_drift_and_gather_in_rain(void)
{
    Sim s;
    Scene sc;
    (void)sky_world(&s, &sc);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    cam.zoom = CAMERA_NORMAL;
    cam.level = LEVEL_SKY;
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 1000, 1000, 0, 0);
    uint64_t early = hash_canvas(&c);
    scene_draw_world(&sc, &c, &cam, &s, 0.0f, 61000, 1000, 0, 0);
    CHECK(hash_canvas(&c) != early);
    int n = s.world.w * s.world.h;
    float *saved = malloc((size_t)n * sizeof(float));
    CHECK(saved != NULL);
    if (saved != NULL) {
        memcpy(saved, s.world.rain, (size_t)n * sizeof(float));
        for (int i = 0; i < n; i++) {
            s.world.rain[i] = 0.0f;
        }
        scene_draw_world(&sc, &c, &cam, &s, 0.0f, 1000, 1000, 0, 0);
        uint64_t dry = canvas_brightness(&c);
        const char *out = getenv("VEREDAS_WRITE_PICTURES");
        char path[512];
        if (out != NULL) {
            snprintf(path, sizeof(path), "%s/clouds-dry.ppm", out);
            CHECK(canvas_write_ppm(&c, path));
        }
        for (int i = 0; i < n; i++) {
            s.world.rain[i] = 1.0f;
        }
        scene_draw_world(&sc, &c, &cam, &s, 0.0f, 1000, 1000, 0, 0);
        CHECK(canvas_brightness(&c) > dry + dry / 50); /* at least 2 % brighter */
        if (out != NULL) {
            snprintf(path, sizeof(path), "%s/clouds-rain.ppm", out);
            CHECK(canvas_write_ppm(&c, path));
        }
        memcpy(s.world.rain, saved, (size_t)n * sizeof(float));
        free(saved);
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* The sky on a world with more cells than the pool has slots (128 x 80 is
 * 10,240 cells; the pool 8,000): nothing on the sky level may look up a
 * creature by a tree's cell number. The pushed air half did, in the particle
 * loop, and a default-size world crashed on pressing < (the address checker
 * in make test sees the read past the pool). Two frames, so particles run. */
static void test_sky_on_a_world_bigger_than_the_pool(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 5, 128, 80));
    CHECK(s.world.w * s.world.h > s.pool.capacity);
    Scene sc;
    CHECK(scene_init(&sc, &s));
    for (int t = 0; t < 20; t++) {
        sim_step(&s);
        scene_update(&sc, &s, 10, 0);
    }
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 128, 80, VIEW_W, VIEW_H);
    cam.level = LEVEL_SKY;
    for (int zoom = CAMERA_CLOSE; zoom <= CAMERA_FAR; zoom++) {
        cam.zoom = zoom;
        /* Across the whole map, so trees at high cell numbers are in view. */
        for (int y = 0; y < 80; y += 10) {
            camera_centre_on(&cam, 64.0f, (float)y + 0.5f);
            scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
            scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1100, 1100, 0, 0);
        }
    }
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* The same world from the sky, centred on its first flyer up in the air: the
 * ground hazed, walkers as faint shapes, flyers clear and raised, clouds at
 * Close and Normal (levels step 3). Going up and back down draws the surface
 * exactly as before. Pinned after the pictures were written out and looked at. */
static void test_sky_pixels(void)
{
    Settings set = settings_default();
    Sim s;
    CHECK(sim_init(&s, &set, 3, 64, 32));
    Scene sc;
    CHECK(scene_init(&sc, &s));
    for (int t = 0; t < 300; t++) {
        sim_step(&s);
        scene_update(&sc, &s, 10, 0);
    }
    int bird = -1;
    for (int i = 0; i < s.pool.capacity && bird < 0; i++) {
        if (s.pool.items[i].alive && s.pool.items[i].up > 0) {
            bird = i;
        }
    }
    CHECK(bird >= 0);
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 32, VIEW_W, VIEW_H);
    if (bird >= 0) {
        camera_centre_on(&cam, (float)s.pool.items[bird].x + 0.5f,
                         (float)s.pool.items[bird].y + 0.5f);
    }
    const char *out = getenv("VEREDAS_WRITE_PICTURES");
    uint64_t hashes[3];
    for (int zoom = CAMERA_CLOSE; zoom <= CAMERA_FAR; zoom++) {
        cam.zoom = zoom;
        cam.level = LEVEL_SURFACE;
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        uint64_t surface = hash_canvas(&c);
        cam.level = LEVEL_SKY;
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        hashes[zoom] = hash_canvas(&c);
        CHECK(hashes[zoom] != surface);
        if (out != NULL) {
            char path[512];
            snprintf(path, sizeof(path), "%s/sky-%d.ppm", out, zoom);
            CHECK(canvas_write_ppm(&c, path));
        }
        cam.level = LEVEL_SURFACE;
        scene_draw_world(&sc, &c, &cam, &s, 0.5f, 1000, 1000, 0, 0);
        CHECK(hash_canvas(&c) == surface);
    }
    bool pinned = content_get()->art_set_count == 0;
#ifndef _WIN32
    /* Pinned 2026-11-21 (levels step 3), after the three pictures were
     * written out and looked at; re-pinned the same day for the sky's
     * finish (clouds of four puffs drifting with the wind, a bird gliding
     * down drawn in the air), old and new pictures compared side by side.
     * Re-pinned for fish (rules 4, 2026-11-22): another world. Re-pinned
     * for the strike from the air that reaches ahead (rules 5, 2026-11-23):
     * another world, another place; old and new compared side by side.
     * Re-pinned for a flyer that sees the cell below it (rules 6,
     * 2026-11-23): another world, another place; compared side by side.
     * Re-pinned for the water's waves fitted to the world (2026-11-27): only
     * the water below the haze moved; compared side by side. Re-pinned for
     * health that grows with the body (rules 7, 2026-11-27): another world,
     * another place; compared side by side. Again for dives that strike
     * harder to match (dive_strike_bonus 9, 2026-11-28): another world,
     * another place; compared side by side. Re-pinned for the meaningful
     * lives drawing (A2, 2026-12-01): the same world, bodies breathing and
     * glancing; compared side by side. Re-pinned for the steady gene
     * (rules 8, 2026-12-01): another world, another place; compared side by
     * side. Again for the walking search (rules 9): another world, another
     * place; compared side by side. And for courtship (rules 10) and the new
     * senses (rules 11) and day and night (rules 12), the same way. Far
     * again for main's every third pose at Far, merged 2026-12-03: 20 of
     * 57,600 pixels; compared side by side. Noticing attacks (rules 13) and
     * longer fights (rules 14, 2026-12-04), the same way: another world, so
     * another first flyer, over land now; old and new written out and
     * compared side by side. Again the same day for the territorial warning,
     * faster healing and the stoop that grips: another world, no drawing file changed; not
     * compared side by side. Rules 15 (2026-12-08): another world, fewer
     * animals; no drawing file changed. Soaring (2026-12-09): another world;
     * no drawing file changed. The body tells the story (step 2,
     * 2026-12-12): the same world, animals in their postures; compared side
     * by side. The herd (rules 16), merged after it: another world; no
     * drawing file changed. The leftover step on by default (rules 17,
     * 2026-12-12): another world; no drawing file changed. The held goal
     * (rules 18, 2026-12-13): another world; no drawing file changed. The
     * season routes (rules 19, 2026-12-13): another world; no drawing file
     * changed. Stillness hides and the surprise strike (rules 20,
     * 2026-12-15): another world; no drawing file changed. The quarry (rules
     * 21): another world; no drawing file changed. The steadier facing
     * (2026-12-17): the same world; an elephant and a small animal face the
     * other way, 424 pixels at Normal and 158 at Close; old and new written
     * out and compared side by side. The same-species rule on by default
     * (rules 23, 2026-12-18): another world; no drawing file changed. Every
     * size drawn as its own animal (2026-12-25): the same world; the
     * armadillo below is a small rhino, 776 pixels at Close, 195 at Normal
     * and 224 at Far; compared side by side. The child is its mother's
     * animal (rules 25, 2026-12-25): another world; no drawing file changed. */
    static const uint64_t EXPECTED[3] = {
        0x6da2565db7383c9cu, 0xcac57ffe94435a0eu, 0x6bb38bfa794a8267u,
    };
    for (int zoom = 0; zoom < 3; zoom++) {
        if (pinned && hashes[zoom] != EXPECTED[zoom]) {
            printf("sky zoom %d: 0x%llxu\n", zoom, (unsigned long long)hashes[zoom]);
        }
        CHECK(!pinned || hashes[zoom] == EXPECTED[zoom]);
    }
#else
    (void)pinned;
#endif
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

/* Shoals glitter (the livelier hunting design, 5.3): on a sea full of fish
 * there are bright specks a sea without fish lacks, at every zoom with tiles,
 * on the surface and underwater; drawing them changes nothing in the world. */
static void test_fish_glitter_drawn(void)
{
    Settings set = day_settings();
    set.start_share = 0.0f;
    set.founders_per_sea_cell = 0.0f;
    Sim s;
    CHECK(sim_init(&s, &set, 1, 64, 64));
    for (int i = 0; i < 64 * 64; i++) {
        s.world.terrain[i] = TERRAIN_WATER;
        s.world.fish[i] = 0.0f;
    }
    Scene sc;
    CHECK(scene_init(&sc, &s));
    Canvas c;
    CHECK(canvas_init(&c, VIEW_W, VIEW_H));
    Camera cam;
    camera_init(&cam, 64, 64, VIEW_W, VIEW_H);
    uint64_t world = sim_checksum(&s);
    int levels[2] = {LEVEL_SURFACE, LEVEL_UNDERWATER};
    for (int l = 0; l < 2; l++) {
        cam.level = levels[l];
        for (int zoom = CAMERA_CLOSE; zoom <= CAMERA_FAR; zoom++) {
            cam.zoom = zoom;
            int bright[2];
            for (int full = 0; full <= 1; full++) {
                for (int i = 0; i < 64 * 64; i++) {
                    s.world.fish[i] = full ? 1.0f : 0.0f;
                }
                scene_reset(&sc);
                scene_draw_world(&sc, &c, &cam, &s, 0.0f, 5000, 5000, 0, 0);
                float mean;
                bright[full] = white_pixels(&c, &mean);
            }
            CHECK(bright[1] > bright[0] + 20);
        }
    }
    for (int i = 0; i < 64 * 64; i++) {
        s.world.fish[i] = 0.0f;
    }
    CHECK(sim_checksum(&s) == world);
    canvas_free(&c);
    scene_free(&sc);
    sim_free(&s);
}

int main(void)
{
    test_fish_glitter_drawn();
    /* Tests register this one themselves: the real program never has it. */
    CHECK(brain_register(&BRAIN_SCRIPT));
    test_drawing_changes_nothing();
    test_ground_shows_water_and_rain();
    test_snow_whitens_ground();
    test_rain_falls_from_frame_to_frame();
    test_region_tint();
    test_empty_view_draws_nothing();
    test_tiny_world_on_black();
    test_fight_draws_an_attack();
    test_click_picks_within_two_cells();
    test_click_finds_across_the_wrapped_edge();
    test_follow_centres_on_the_creature();
    test_followed_creature_dies_camera_stays();
    test_new_world_lets_go();
    test_follow_across_the_edge_takes_the_short_way();
    test_layout_gives_the_panel_way_first();
    test_strip_and_enlarged_bodies();
    test_strip_shows_the_family_species();
    test_enlarged_body_moves();
    test_big_body_fits_the_enlarged_box();
    test_known_world_pixels();
    test_bodies_underwater();
    test_underwater_pixels();
    test_sky_pixels();
    test_swoop_glides_the_flyer();
    test_clouds_drift_and_gather_in_rain();
    test_sky_on_a_world_bigger_than_the_pool();
    test_ground_layer_refreshes_when_it_should();
    test_water_only_redraw_matches_whole();
    test_layout_family_area();
    test_game_over_text();
    test_game_over_text_longest();
    test_scene_game_over();
    test_large_body_drawn_large();
    test_sea_body_under_the_surface();
    test_giant_over_map_edge();
    test_scars_follow_recent_hits();
    test_drawing_large_leaves_fingerprint_equal();
    test_names_only_followed_and_story();
    test_names_never_overlap();
    test_names_of_the_family();
    test_family_names_cap_and_room();
    test_water_meets_across_the_wrap();
    test_bare_in_autumn();
    test_withering_tree_turns_straw();
    test_trees_sort_with_bodies();
    test_second_frame_builds_nothing();
    test_bodies_sort_by_row();
    test_paused_ground_still_moves();
    test_more_tufts_on_fertile_soil();
    test_ground_follows_within_a_second();
    test_soil_colour_follows_cell_by_cell();
    test_paused_soil_colour_catches_up();
    test_blood_on_a_hit();
    test_blood_in_window_order();
    test_splash_on_wading();
    test_burst_on_a_counted_hit();
    test_zs_over_sleepers();
    test_dust_only_in_view();
    test_paused_scenery_steps_half_as_often();
    TEST_SUMMARY();
}
