/*
 * The map's props (props.h): where they lie (by the ground and a hash of the
 * place, the same every time, never the simulation's random numbers), where
 * they sit in their cell, their colours by ground and season, the shape of a
 * pack's table, and the scene drawing them at Normal and not at Far.
 * Passes in the public build (no props) and with a pack (make test
 * CONTENT=...), checking what each should have.
 */
#include "test.h"

#include <stdlib.h> /* malloc, free */
#include <string.h> /* memcmp, memcpy */

#include "camera.h"
#include "canvas.h"
#include "content.h"
#include "props.h"
#include "ramp.h"
#include "scene.h"
#include "settings.h"
#include "sim.h"
#include "years.h"

/* A made-up table with one 3 x 2 prop of every kind, so the tests need no
 * pack: kind k's prop is k + 1 pixels of stone, then the rest outline. */
static const uint8_t TINY_INK[6] = {PROP_STONE, PROP_STONE_LIGHT, PROP_ACCENT,
                                    PROP_OUTLINE, PROP_GREEN, PROP_OUTLINE};
static PropArt tiny[PROP_KINDS];

static void make_tiny_table(void)
{
    for (int k = 0; k < PROP_KINDS; k++) {
        tiny[k] = (PropArt){"tiny", (uint8_t)k, 3, 2, {200, 40, 40}, TINY_INK, false};
    }
}

/* A world from rows of letters: W deep water, S shallow, G soil, R rock. */
static bool make_map(World *w, const char *const *rows, int width, int height)
{
    if (!world_init(w, width, height)) {
        return false;
    }
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            char ch = rows[y][x];
            int t = ch == 'W' ? TERRAIN_WATER
                  : ch == 'S' ? TERRAIN_SHALLOW
                  : ch == 'R' ? TERRAIN_ROCK : TERRAIN_SOIL;
            w->terrain[y * width + x] = (uint8_t)t;
        }
    }
    return true;
}

/* A 40 x 40 world in bands: deep water, shallows, a strip of shore soil,
 * soil, rock. */
static bool make_bands(World *w)
{
    static char rows[40][41];
    static const char *ptrs[40];
    for (int y = 0; y < 40; y++) {
        char ch = y < 6 ? 'W' : y < 8 ? 'S' : y < 30 ? 'G' : 'R';
        memset(rows[y], ch, 40);
        rows[y][40] = '\0';
        ptrs[y] = rows[y];
    }
    return make_map(w, ptrs, 40, 40);
}

static void test_same_place_same_prop(void)
{
    make_tiny_table();
    World w;
    CHECK(make_bands(&w));
    int first[40 * 40];
    for (int i = 0; i < 40 * 40; i++) {
        first[i] = props_pick(&w, i % 40, i / 40, tiny, PROP_KINDS);
    }
    /* Everything but the terrain changed: the same props. They follow the
     * terrain and the place alone, never the plants, water or the clock. */
    for (int i = 0; i < 40 * 40; i++) {
        w.fertility[i] = (float)(i % 7) / 7.0f;
        w.water[i] = 0.9f;
        w.snow[i] = 1.0f;
        w.veg[i] = (uint8_t)(i % 5);
    }
    bool same = true;
    for (int i = 0; i < 40 * 40; i++) {
        same = same && props_pick(&w, i % 40, i / 40, tiny, PROP_KINDS) == first[i];
    }
    CHECK(same);
    world_free(&w);
}

static void test_props_follow_the_ground(void)
{
    make_tiny_table();
    World w;
    CHECK(make_bands(&w));
    int on_soil = 0, soil = 0, on_rock = 0;
    for (int y = 0; y < 40; y++) {
        for (int x = 0; x < 40; x++) {
            int p = props_pick(&w, x, y, tiny, PROP_KINDS);
            int t = w.terrain[y * 40 + x];
            if (t == TERRAIN_WATER || t == TERRAIN_SHALLOW) {
                CHECK(p == PROP_NONE); /* nothing lies on the water */
                continue;
            }
            if (p == PROP_NONE) {
                soil += t == TERRAIN_SOIL;
                continue;
            }
            int kind = tiny[p].kind;
            bool shore = y == 8;                 /* soil touching the shallows */
            bool by_rock = y == 29;              /* soil touching the rock */
            if (kind == PROP_REEDS || kind == PROP_SHORE) {
                CHECK(t == TERRAIN_SOIL && shore);
            }
            if (t == TERRAIN_ROCK) {
                CHECK(kind == PROP_ROCK);
                on_rock++;
            }
            if (kind == PROP_FLOWERS || kind == PROP_NEST || kind == PROP_MOUND) {
                CHECK(t == TERRAIN_SOIL && !shore && !by_rock);
            }
            if (t == TERRAIN_SOIL) {
                on_soil++;
                soil++;
            }
        }
    }
    /* Sparse: about one soil cell in twelve, never more than one in six. */
    CHECK(on_soil > 0);
    CHECK(on_soil * 6 < soil);
    CHECK(on_rock > 0);
    world_free(&w);
}

static void test_no_table_no_props(void)
{
    World w;
    CHECK(make_bands(&w));
    for (int i = 0; i < 40 * 40; i++) {
        CHECK(props_pick(&w, i % 40, i / 40, NULL, 0) == PROP_NONE);
    }
    /* A table without a kind: that kind's cells stay empty. */
    make_tiny_table();
    PropArt rocks_only[1] = {tiny[PROP_ROCK]};
    for (int i = 0; i < 40 * 40; i++) {
        int p = props_pick(&w, i % 40, i / 40, rocks_only, 1);
        CHECK(p == PROP_NONE || p == 0);
    }
    world_free(&w);
}

/* A prop stays inside its cell, off the cell's outer ring, wherever it is. */
static void test_placed_inside_the_cell(void)
{
    PropArt a = {"t", PROP_ROCK, 1, 1, {0, 0, 0}, TINY_INK, false};
    for (int w = 1; w <= PROP_MAX_W; w++) {
        for (int h = 1; h <= PROP_MAX_H; h++) {
            a.w = (uint8_t)w;
            a.h = (uint8_t)h;
            for (int y = 0; y < 20; y++) {
                for (int x = 0; x < 20; x++) {
                    int lx, ly;
                    props_place(&a, x, y, &lx, &ly);
                    CHECK(lx >= 1 && lx + w <= 15);
                    CHECK(ly >= 1 && ly + h <= 15);
                }
            }
        }
    }
}

static bool same_colour(Colour a, Colour b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

static void test_colours_follow_ground_and_season(void)
{
    CHECK(props_greenness(&RAMP_GRASS) > 0.9f);
    CHECK(props_greenness(&RAMP_DIRT) < 0.1f);
    PropArt flower = {"f", PROP_FLOWERS, 1, 1, {200, 40, 40}, TINY_INK, false};
    PropArt nest = {"n", PROP_NEST, 1, 1, {150, 200, 220}, TINY_INK, false};
    Colour spring[PROP_INKS], winter[PROP_INKS], dirt[PROP_INKS];
    props_colours(&RAMP_GRASS, &flower, SEASON_SPRING, spring);
    props_colours(&RAMP_GRASS, &flower, SEASON_WINTER, winter);
    props_colours(&RAMP_DIRT, &flower, SEASON_SPRING, dirt);
    /* In bloom in spring on grass: red petals. */
    CHECK(spring[PROP_ACCENT].r > spring[PROP_ACCENT].g + 60);
    /* In winter, or on dry dirt, the petals are gone to leaves. */
    CHECK(same_colour(winter[PROP_ACCENT], winter[PROP_GREEN_LIGHT]));
    CHECK(same_colour(dirt[PROP_ACCENT], dirt[PROP_GREEN_LIGHT]));
    /* Green turns to straw: winter's is less green than spring's. */
    int spring_green = spring[PROP_GREEN].g - spring[PROP_GREEN].r;
    int winter_green = winter[PROP_GREEN].g - winter[PROP_GREEN].r;
    CHECK(winter_green < spring_green);
    /* Flowers and tufts show on green ground only; a rock anywhere. */
    PropArt rock = {"r", PROP_ROCK, 1, 1, {0, 0, 0}, TINY_INK, false};
    CHECK(props_shows(&RAMP_GRASS, &flower));
    CHECK(!props_shows(&RAMP_DIRT, &flower));
    CHECK(props_shows(&RAMP_DIRT, &rock));
    /* A spiky prop marked green-only: on grass, not on dirt or rock. */
    PropArt antler = {"a", PROP_BONES, 1, 1, {0, 0, 0}, TINY_INK, true};
    CHECK(props_shows(&RAMP_GRASS, &antler));
    CHECK(!props_shows(&RAMP_DIRT, &antler));
    CHECK(!props_shows(&RAMP_ROCK, &antler));
    /* Reeds lie only at the water's edge and show there on any ground. */
    PropArt reeds = {"d", PROP_REEDS, 1, 1, {0, 0, 0}, TINY_INK, false};
    CHECK(props_shows(&RAMP_DIRT, &reeds));
    /* A nest keeps its eggs in winter. */
    Colour eggs[PROP_INKS];
    props_colours(&RAMP_GRASS, &nest, SEASON_WINTER, eggs);
    CHECK(eggs[PROP_ACCENT].b > eggs[PROP_ACCENT].r);
    /* The outline is darker than the ground under it, on snow as on grass. */
    GroundRamp snow = ramp_soil(0.5f, 0.5f, 1.0f);
    Colour on_snow[PROP_INKS];
    props_colours(&snow, &nest, SEASON_WINTER, on_snow);
    CHECK(on_snow[PROP_OUTLINE].r + 40 < snow.c[0].r);
    CHECK(spring[PROP_OUTLINE].g < RAMP_GRASS.c[0].g);
}

/* The pack's table, if this build has one: every prop fits its cell, its
 * inks are real inks and its box is inked to the edge, and every kind has
 * props. The public build has none. */
static void test_pack_props_shape(void)
{
    const Content *pack = content_get();
    CHECK((pack->props == NULL) == (pack->prop_count == 0));
    if (pack->props == NULL) {
        CHECK(pack->name[0] == '\0' || pack->prop_count == 0);
        return;
    }
    int per_kind[PROP_KINDS] = {0};
    for (int k = 0; k < pack->prop_count; k++) {
        const PropArt *a = &pack->props[k];
        CHECK(a->name != NULL && a->ink != NULL);
        CHECK(a->kind < PROP_KINDS);
        CHECK(a->w >= 1 && a->w <= PROP_MAX_W);
        CHECK(a->h >= 1 && a->h <= PROP_MAX_H);
        if (a->kind < PROP_KINDS) {
            per_kind[a->kind]++;
        }
        int n = a->w * a->h;
        bool inks_ok = true, top = false, bottom = false, left = false, right = false;
        int outline = 0;
        for (int i = 0; i < n; i++) {
            uint8_t ink = a->ink[i];
            inks_ok = inks_ok && ink < PROP_INKS;
            if (ink == PROP_INK_NONE) {
                continue;
            }
            outline += ink == PROP_OUTLINE;
            top = top || i / a->w == 0;
            bottom = bottom || i / a->w == a->h - 1;
            left = left || i % a->w == 0;
            right = right || i % a->w == a->w - 1;
        }
        CHECK(inks_ok);
        CHECK(top && bottom && left && right); /* cut to its inked box */
        CHECK(outline > 0);                    /* every prop has its rim */
    }
    for (int kind = 0; kind < PROP_KINDS; kind++) {
        CHECK(per_kind[kind] > 0);
    }
    /* Flowers drawn large enough to read on dark grass: each at least 10
     * pixels across or tall, with at least 8 petal pixels. */
    for (int k = 0; k < pack->prop_count; k++) {
        const PropArt *a = &pack->props[k];
        if (a->kind != PROP_FLOWERS) {
            continue;
        }
        int petals = 0;
        for (int i = 0; i < a->w * a->h; i++) {
            petals += a->ink[i] == PROP_ACCENT || a->ink[i] == PROP_ACCENT_DARK;
        }
        CHECK(a->w >= 10 || a->h >= 10);
        CHECK(petals >= 8);
    }
}

/* The whole frame's pixels, compared: 0 when the same. */
static int frames_differ(const Canvas *a, const Canvas *b)
{
    return memcmp(a->px, b->px, (size_t)a->w * (size_t)a->h * sizeof(uint32_t)) != 0;
}

/*
 * The scene with and without props on the same world: at Normal they show,
 * at Far (8-pixel cells) the ground is the same pixel for pixel. And drawing
 * them leaves the world as it was.
 */
static void test_scene_draws_props_at_normal_only(void)
{
    make_tiny_table();
    Settings set = settings_default();
    set.ticks_per_day = 1000000; /* full light: no night in the colours */
    Sim s;
    CHECK(sim_init(&s, &set, 7, 64, 32));
    Scene with, without;
    CHECK(scene_init(&with, &s));
    CHECK(scene_init(&without, &s));
    with.prop_art = tiny;
    with.prop_count = PROP_KINDS;
    without.prop_art = NULL;
    without.prop_count = 0;
    Canvas a, b;
    CHECK(canvas_init(&a, 320, 180));
    CHECK(canvas_init(&b, 320, 180));
    Camera cam;
    camera_init(&cam, 64, 32, 320, 180);
    scene_update(&with, &s, 10, 0);
    scene_update(&without, &s, 10, 0);
    uint64_t before = sim_checksum(&s);
    cam.zoom = CAMERA_NORMAL;
    /* The camera on the first cell with a prop: seed 7's small world is
     * mostly water, and its middle may show none. */
    for (int i = 0; i < 64 * 32; i++) {
        if (props_pick(&s.world, i % 64, i / 64, tiny, PROP_KINDS) != PROP_NONE) {
            camera_centre_on(&cam, (float)(i % 64) + 0.5f, (float)(i / 64) + 0.5f);
            break;
        }
    }
    scene_draw_world(&with, &a, &cam, &s, 0.0f, 0, 0, 0, 0);
    scene_draw_world(&without, &b, &cam, &s, 0.0f, 0, 0, 0, 0);
    CHECK(frames_differ(&a, &b));
    cam.zoom = CAMERA_FAR;
    scene_draw_world(&with, &a, &cam, &s, 0.0f, 0, 0, 0, 0);
    scene_draw_world(&without, &b, &cam, &s, 0.0f, 0, 0, 0, 0);
    CHECK(!frames_differ(&a, &b));
    CHECK(sim_checksum(&s) == before);
    canvas_free(&a);
    canvas_free(&b);
    scene_free(&with);
    scene_free(&without);
    sim_free(&s);
}

int main(void)
{
    test_same_place_same_prop();
    test_props_follow_the_ground();
    test_no_table_no_props();
    test_placed_inside_the_cell();
    test_colours_follow_ground_and_season();
    test_pack_props_shape();
    test_scene_draws_props_at_normal_only();
    TEST_SUMMARY();
}
