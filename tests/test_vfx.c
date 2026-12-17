/*
 * The drawn effects (vfx.h): the pool, the frame clock, the drawing and
 * mirroring, and the shape of a content pack's effect table. Passes in the
 * public build (no table) and with a pack (make test CONTENT=...).
 */
#include "test.h"

#include "camera.h"
#include "canvas.h"
#include "content.h"
#include "vfx.h"

static Vfx pool; /* static: about 5 KB, outside the stack */

/* A made-up 3 by 2 effect of two frames, 100 ms each, anchored on its middle
 * column's bottom row. Frame 0 is a dark pixel left of the anchor and a
 * bright one on it; frame 1 a mid one right of it. */
static const uint8_t TINY_PIXELS[2 * 3 * 2] = {
    0, 0, 0, /* frame 0 */
    1, 4, 0,
    0, 0, 0, /* frame 1 */
    0, 0, 2,
};
static const VfxArt TINY = {.kind = VFX_HIT, .w = 3, .h = 2, .ox = 1, .oy = 1,
                            .frames = 2, .frame_ms = 100, .pixels = TINY_PIXELS};

static const uint32_t COLOURS[4] = {0xFF100000u, 0xFF200000u, 0xFF300000u, 0xFF400000u};

static void test_find_and_valid(void)
{
    VfxArt table[2] = {TINY, TINY};
    table[1].kind = VFX_SPLASH;
    CHECK(vfx_find(table, 2, VFX_SPLASH) == &table[1]);
    CHECK(vfx_find(table, 2, VFX_HIT) == &table[0]);
    CHECK(vfx_find(table, 2, VFX_DEATH) == NULL);
    CHECK(vfx_find(NULL, 0, VFX_HIT) == NULL);
    CHECK(vfx_art_valid(&TINY));
    VfxArt bad = TINY;
    bad.ox = 3; /* the anchor outside the frame */
    CHECK(!vfx_art_valid(&bad));
    bad = TINY;
    bad.kind = VFX_KINDS;
    CHECK(!vfx_art_valid(&bad));
    static const uint8_t wrong_ink[6] = {0, 0, 0, 0, VFX_INKS, 0};
    bad = TINY;
    bad.frames = 1;
    bad.pixels = wrong_ink;
    CHECK(!vfx_art_valid(&bad));
}

static void test_frames_by_age(void)
{
    CHECK(vfx_frame(&TINY, 0) == 0);
    CHECK(vfx_frame(&TINY, 99) == 0);
    CHECK(vfx_frame(&TINY, 100) == 1);
    CHECK(vfx_frame(&TINY, 199) == 1);
    CHECK(vfx_frame(&TINY, 200) == -1); /* over */
}

static void test_pool_full_drops(void)
{
    vfx_init(&pool);
    int refused = 0;
    for (int i = 0; i < VFX_MAX + 10; i++) {
        if (!vfx_start(&pool, &TINY, 0.0f, 0.0f, false, COLOURS)) {
            refused++;
            CHECK(i >= VFX_MAX);
        }
    }
    CHECK(pool.count == VFX_MAX);
    CHECK(refused == 10);
    CHECK(!vfx_start(&pool, NULL, 0.0f, 0.0f, false, COLOURS));
    vfx_reset(&pool);
    CHECK(pool.count == 0);
    CHECK(!vfx_start(&pool, NULL, 0.0f, 0.0f, false, COLOURS)); /* no art: nothing */
    CHECK(pool.count == 0);
}

/* The body clock ages effects, a paused clock does not, and an effect is gone
 * once its last frame has shown. */
static void test_step_ages_and_ends(void)
{
    vfx_init(&pool);
    CHECK(vfx_start(&pool, &TINY, 0.0f, 0.0f, false, COLOURS));
    vfx_step(&pool, 5000); /* only starts the clock */
    CHECK(pool.p[0].age_ms == 0);
    vfx_step(&pool, 5150);
    CHECK(pool.p[0].age_ms == 150);
    vfx_step(&pool, 5150); /* paused */
    vfx_step(&pool, 5150);
    CHECK(pool.p[0].age_ms == 150);
    vfx_step(&pool, 5199);
    CHECK(pool.count == 1);
    vfx_step(&pool, 5200);
    CHECK(pool.count == 0);
    /* A clock gone back (a new world) starts counting again. */
    CHECK(vfx_start(&pool, &TINY, 0.0f, 0.0f, false, COLOURS));
    vfx_step(&pool, 10);
    CHECK(pool.count == 1 && pool.p[0].age_ms == 0);
}

/* Drawn at Normal (an art pixel a screen pixel) with the anchor on art pixel
 * (32, 32), at the view's middle: frame 0 puts the dark pixel left of it and
 * the bright one on it; mirrored, the dark one goes right. At Far, nothing. */
static void test_draw_and_flip(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 64, 64));
    uint32_t black = canvas_rgb(0, 0, 0);
    Camera cam;
    camera_init(&cam, 8, 8, 64, 64);
    cam.zoom = CAMERA_NORMAL;
    cam.cx = 2.0f;
    cam.cy = 2.0f;
    int ax, ay;
    camera_to_screen(&cam, 2.0f, 2.0f, &ax, &ay);
    CanvasClip all = {0, 0, 64, 64};
    for (int flip = 0; flip < 2; flip++) {
        canvas_fill(&c, black);
        vfx_init(&pool);
        CHECK(vfx_start(&pool, &TINY, 32.0f, 32.0f, flip == 1, COLOURS));
        vfx_draw(&pool, &c, &cam, 0, 0, all);
        int side = flip ? 1 : -1;
        CHECK(c.px[ay * 64 + ax] == COLOURS[3]);         /* bright, on the anchor */
        CHECK(c.px[ay * 64 + ax + side] == COLOURS[0]);  /* dark, beside it */
        CHECK(c.px[ay * 64 + ax - side] == black);
        CHECK(c.px[(ay - 1) * 64 + ax] == black);        /* frame 0's top row is empty */
    }
    /* Close: each art pixel is 2 by 2. */
    canvas_fill(&c, black);
    cam.zoom = CAMERA_CLOSE;
    camera_to_screen(&cam, 2.0f, 2.0f, &ax, &ay);
    vfx_draw(&pool, &c, &cam, 0, 0, all);
    CHECK(c.px[ay * 64 + ax] == COLOURS[3] && c.px[(ay + 1) * 64 + ax + 1] == COLOURS[3]);
    /* A clip that leaves the anchor out draws nothing there. */
    canvas_fill(&c, black);
    vfx_draw(&pool, &c, &cam, 0, 0, (CanvasClip){0, 0, ax, 64});
    CHECK(c.px[ay * 64 + ax] == black);
    /* Far and World: not drawn at all. */
    cam.zoom = CAMERA_FAR;
    CHECK(!vfx_shows(&cam));
    canvas_fill(&c, black);
    vfx_draw(&pool, &c, &cam, 0, 0, all);
    int lit = 0;
    for (int i = 0; i < 64 * 64; i++) {
        lit += c.px[i] != black;
    }
    CHECK(lit == 0);
    cam.zoom = CAMERA_NORMAL;
    CHECK(vfx_shows(&cam));
    canvas_free(&c);
}

/* The pack's table: every entry sound, at most one per kind, small enough for
 * the game's scale. The public build has none. */
static void test_pack_table(void)
{
    const Content *pack = content_get();
    CHECK((pack->vfx == NULL) == (pack->vfx_count == 0));
    if (pack->name[0] == '\0') {
        CHECK(pack->vfx == NULL);
        return;
    }
    bool seen[VFX_KINDS] = {false};
    for (int k = 0; k < pack->vfx_count; k++) {
        const VfxArt *a = &pack->vfx[k];
        CHECK(vfx_art_valid(a));
        if (a->kind >= 0 && a->kind < VFX_KINDS) {
            CHECK(!seen[a->kind]);
            seen[a->kind] = true;
        }
        /* Under a second, and no larger than three cells a side. */
        CHECK(a->frames * a->frame_ms < 1000);
        CHECK(a->w <= 48 && a->h <= 48);
        /* Every frame but the last shows something. */
        for (int f = 0; f + 1 < a->frames; f++) {
            int lit = 0;
            for (int i = 0; i < a->w * a->h; i++) {
                lit += a->pixels[f * a->w * a->h + i] != VFX_INK_NONE;
            }
            CHECK(lit > 0);
        }
    }
}

int main(void)
{
    test_find_and_valid();
    test_frames_by_age();
    test_pool_full_drops();
    test_step_ages_and_ends();
    test_draw_and_flip();
    test_pack_table();
    TEST_SUMMARY();
}
